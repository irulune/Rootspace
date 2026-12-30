// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * A minimal Wayland compositor that publishes to Rootspace's fb0.raw, in place of Xvfb.
 *
 * It is meant to host one fullscreen window: a nested compositor (Sway) or rootful Xwayland.
 * Android's input arrives on input.sock. Cursor images are not drawn yet.
 * Only wl_shm buffers are accepted, so it needs no /dev/dri. See docs/wayland-host.md.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <limits.h>
#include <linux/futex.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server.h>
#include <xkbcommon/xkbcommon.h>

#include "../rootspace_linux_proto.h"
#include "xdg-shell-server-protocol.h"

struct surface {
    struct wl_resource *resource, *xdg_surface, *toplevel;
    struct wl_resource *buffer;          /* attached, not yet committed */
    struct wl_listener buffer_destroy;
    struct wl_list frames;               /* callbacks requested since the last commit */
    int64_t damage_y0, damage_y1;        /* empty when y0 >= y1 */
    int configured;
};

static struct {
    struct wl_display *display;
    struct IlfbHeader *hdr;
    uint8_t *pixels;
    uint32_t width, height;
    struct surface *shown;               /* whose content fb0.raw holds */
    struct wl_list frames;               /* committed callbacks, fired by the timer */
    struct wl_event_source *timer;
    int frame_ms;

    struct surface *focus;               /* gets pointer and keyboard events */
    struct wl_list pointers, keyboards;
    struct xkb_keymap *keymap;
    struct xkb_state *xkb;
    int keymap_fd;
    uint32_t keymap_size;
    double px, py;                       /* pointer position in pixels */
    uint32_t buttons;                    /* ILIN button mask held now */
    int touching;
    const char *input_path;
    int input_fd;
    struct wl_event_source *input_source, *retry;
    uint8_t input_buf[sizeof(struct IlInputEvent)];
    size_t input_got;
} host;

static void destroy_resource(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    wl_resource_destroy(r);
}

static void unlink_resource(struct wl_resource *r) {
    wl_list_remove(wl_resource_get_link(r));
}

/* ---- publishing ---- */

/* wl_shm ARGB/XRGB8888 is B,G,R,A in memory; fb0.raw is R,G,B,A. */
static void convert_row(uint32_t *dst, const uint32_t *src, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = src[i];
        dst[i] = 0xff000000u | (p & 0x0000ff00u) | ((p >> 16) & 0xffu) | ((p & 0xffu) << 16);
    }
}

static void set_focus(struct surface *s);

static void publish(struct wl_shm_buffer *shm, uint32_t y0, uint32_t y1) {
    _Atomic uint32_t *seq = (_Atomic uint32_t *)&host.hdr->seq;
    uint32_t odd = atomic_load_explicit(seq, memory_order_relaxed) | 1u;
    int32_t stride = wl_shm_buffer_get_stride(shm);
    uint32_t w = (uint32_t)wl_shm_buffer_get_width(shm);
    uint32_t h = (uint32_t)wl_shm_buffer_get_height(shm);

    if (w > (uint32_t)stride / 4) w = (uint32_t)stride / 4;
    if (w > host.width) w = host.width;

    atomic_store_explicit(seq, odd, memory_order_release);
    atomic_thread_fence(memory_order_release);
    wl_shm_buffer_begin_access(shm);
    const uint8_t *src = wl_shm_buffer_get_data(shm);
    for (uint32_t y = y0; y < y1; y++) {
        uint32_t *dst = (uint32_t *)(host.pixels + (size_t)y * host.width * 4);
        uint32_t n = y < h ? w : 0;
        if (n) convert_row(dst, (const uint32_t *)(src + (size_t)y * stride), n);
        for (uint32_t x = n; x < host.width; x++) dst[x] = 0xff000000u;
    }
    wl_shm_buffer_end_access(shm);
    host.hdr->dirty_y0 = y0;
    host.hdr->dirty_y1 = y1;
    atomic_store_explicit(seq, odd + 1u, memory_order_release);
    syscall(SYS_futex, (int *)seq, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
}

/* ---- wl_surface ---- */

static void set_buffer(struct surface *s, struct wl_resource *buffer) {
    if (s->buffer) wl_list_remove(&s->buffer_destroy.link);
    s->buffer = buffer;
    if (buffer) wl_resource_add_destroy_listener(buffer, &s->buffer_destroy);
}

static void on_buffer_destroy(struct wl_listener *l, void *data) {
    (void)data;
    struct surface *s = wl_container_of(l, s, buffer_destroy);
    set_buffer(s, NULL);
}

static void surface_attach(struct wl_client *c, struct wl_resource *r,
                           struct wl_resource *buffer, int32_t x, int32_t y) {
    (void)c; (void)x; (void)y;
    set_buffer(wl_resource_get_user_data(r), buffer);
}

/* Scale is 1 and buffers are not transformed, so both damage requests use the same rows. */
static void surface_damage(struct wl_client *c, struct wl_resource *r,
                           int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c; (void)x; (void)w;
    struct surface *s = wl_resource_get_user_data(r);
    int64_t y0 = y, y1 = (int64_t)y + h;
    if (h <= 0) return;
    if (s->damage_y0 >= s->damage_y1) {
        s->damage_y0 = y0;
        s->damage_y1 = y1;
    } else {
        if (y0 < s->damage_y0) s->damage_y0 = y0;
        if (y1 > s->damage_y1) s->damage_y1 = y1;
    }
}

static void surface_frame(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct surface *s = wl_resource_get_user_data(r);
    struct wl_resource *cb = wl_resource_create(c, &wl_callback_interface, 1, id);
    if (!cb) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(cb, NULL, NULL, unlink_resource);
    wl_list_insert(s->frames.prev, wl_resource_get_link(cb));
}

static void surface_commit(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    struct surface *s = wl_resource_get_user_data(r);

    if (s->toplevel && !s->configured) {
        struct wl_array states;
        wl_array_init(&states);
        uint32_t *st = wl_array_add(&states, 2 * sizeof(uint32_t));
        if (st) {
            st[0] = XDG_TOPLEVEL_STATE_FULLSCREEN;
            st[1] = XDG_TOPLEVEL_STATE_ACTIVATED;
        }
        xdg_toplevel_send_configure(s->toplevel, (int32_t)host.width, (int32_t)host.height, &states);
        xdg_surface_send_configure(s->xdg_surface, wl_display_next_serial(host.display));
        wl_array_release(&states);
        s->configured = 1;
    }

    if (s->buffer) {
        struct wl_shm_buffer *shm = wl_shm_buffer_get(s->buffer);
        /* Cursor images and popups are not drawn. */
        if (shm && s->toplevel) {
            int64_t y0 = s->damage_y0, y1 = s->damage_y1;
            if (host.shown != s) { y0 = 0; y1 = host.height; }
            if (y0 < 0) y0 = 0;
            if (y1 > host.height) y1 = host.height;
            if (y0 < y1) publish(shm, (uint32_t)y0, (uint32_t)y1);
            host.shown = s;
            set_focus(s);
        }
        /* The pixels are copied, so the client can reuse the buffer at once. */
        wl_buffer_send_release(s->buffer);
        set_buffer(s, NULL);
    }
    s->damage_y0 = s->damage_y1 = 0;

    if (!wl_list_empty(&s->frames)) {
        if (wl_list_empty(&host.frames)) wl_event_source_timer_update(host.timer, host.frame_ms);
        wl_list_insert_list(host.frames.prev, &s->frames);
        wl_list_init(&s->frames);
    }
}

static void noop_region(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) {
    (void)c; (void)r; (void)region;
}
static void noop_int(struct wl_client *c, struct wl_resource *r, int32_t v) {
    (void)c; (void)r; (void)v;
}

static const struct wl_surface_interface surface_impl = {
    .destroy = destroy_resource,
    .attach = surface_attach,
    .damage = surface_damage,
    .frame = surface_frame,
    .set_opaque_region = noop_region,
    .set_input_region = noop_region,
    .commit = surface_commit,
    .set_buffer_transform = noop_int,
    .set_buffer_scale = noop_int,
    .damage_buffer = surface_damage,
};

static void surface_gone(struct wl_resource *r) {
    struct surface *s = wl_resource_get_user_data(r);
    struct wl_resource *cb, *tmp;
    set_buffer(s, NULL);
    wl_resource_for_each_safe(cb, tmp, &s->frames) wl_resource_destroy(cb);
    if (host.shown == s) host.shown = NULL;
    if (host.focus == s) host.focus = NULL;  /* no leave: the surface no longer exists */
    /* A disconnecting client can lose the surface before its role objects. */
    if (s->xdg_surface) wl_resource_set_user_data(s->xdg_surface, NULL);
    if (s->toplevel) wl_resource_set_user_data(s->toplevel, NULL);
    free(s);
}

/* ---- wl_region, wl_compositor ---- */

static void region_rect(struct wl_client *c, struct wl_resource *r,
                        int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c; (void)r; (void)x; (void)y; (void)w; (void)h;
}
static const struct wl_region_interface region_impl = {
    .destroy = destroy_resource, .add = region_rect, .subtract = region_rect,
};

static void create_surface(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct surface *s = calloc(1, sizeof(*s));
    if (s) s->resource = wl_resource_create(c, &wl_surface_interface, wl_resource_get_version(r), id);
    if (!s || !s->resource) { free(s); wl_client_post_no_memory(c); return; }
    wl_list_init(&s->frames);
    s->buffer_destroy.notify = on_buffer_destroy;
    wl_resource_set_implementation(s->resource, &surface_impl, s, surface_gone);
}

static void create_region(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    (void)r;
    struct wl_resource *res = wl_resource_create(c, &wl_region_interface, 1, id);
    if (!res) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(res, &region_impl, NULL, NULL);
}

static const struct wl_compositor_interface compositor_impl = {
    .create_surface = create_surface, .create_region = create_region,
};

/* ---- xdg-shell ---- */

static void pos_ii(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b) {
    (void)c; (void)r; (void)a; (void)b;
}
static void pos_rect(struct wl_client *c, struct wl_resource *r,
                     int32_t x, int32_t y, int32_t w, int32_t h) {
    region_rect(c, r, x, y, w, h);
}
static void pos_u(struct wl_client *c, struct wl_resource *r, uint32_t v) {
    (void)c; (void)r; (void)v;
}
static const struct xdg_positioner_interface positioner_impl = {
    .destroy = destroy_resource, .set_size = pos_ii, .set_anchor_rect = pos_rect,
    .set_anchor = pos_u, .set_gravity = pos_u, .set_constraint_adjustment = pos_u,
    .set_offset = pos_ii,
};

static void popup_grab(struct wl_client *c, struct wl_resource *r,
                       struct wl_resource *seat, uint32_t serial) {
    (void)c; (void)r; (void)seat; (void)serial;
}
static const struct xdg_popup_interface popup_impl = {
    .destroy = destroy_resource, .grab = popup_grab,
};

static void top_res(struct wl_client *c, struct wl_resource *r, struct wl_resource *o) {
    noop_region(c, r, o);
}
static void top_str(struct wl_client *c, struct wl_resource *r, const char *s) {
    (void)c; (void)r; (void)s;
}
static void top_menu(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat,
                     uint32_t serial, int32_t x, int32_t y) {
    (void)c; (void)r; (void)seat; (void)serial; (void)x; (void)y;
}
static void top_move(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat,
                     uint32_t serial) {
    popup_grab(c, r, seat, serial);
}
static void top_resize(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat,
                       uint32_t serial, uint32_t edges) {
    (void)c; (void)r; (void)seat; (void)serial; (void)edges;
}
static void top_void(struct wl_client *c, struct wl_resource *r) {
    (void)c; (void)r;
}
static const struct xdg_toplevel_interface toplevel_impl = {
    .destroy = destroy_resource, .set_parent = top_res, .set_title = top_str,
    .set_app_id = top_str, .show_window_menu = top_menu, .move = top_move,
    .resize = top_resize, .set_max_size = pos_ii, .set_min_size = pos_ii,
    .set_maximized = top_void, .unset_maximized = top_void, .set_fullscreen = top_res,
    .unset_fullscreen = top_void, .set_minimized = top_void,
};

static void toplevel_gone(struct wl_resource *r) {
    struct surface *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->toplevel = NULL;
    s->configured = 0;
    if (host.shown == s) host.shown = NULL;
    if (host.focus == s) set_focus(NULL);
}

static void get_toplevel(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct surface *s = wl_resource_get_user_data(r);
    struct wl_resource *t = wl_resource_create(c, &xdg_toplevel_interface,
                                               wl_resource_get_version(r), id);
    if (!t) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(t, &toplevel_impl, s, toplevel_gone);
    if (s) s->toplevel = t;
}

static void get_popup(struct wl_client *c, struct wl_resource *r, uint32_t id,
                      struct wl_resource *parent, struct wl_resource *positioner) {
    (void)parent; (void)positioner;
    struct wl_resource *p = wl_resource_create(c, &xdg_popup_interface,
                                               wl_resource_get_version(r), id);
    if (!p) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(p, &popup_impl, NULL, NULL);
    xdg_popup_send_popup_done(p);
}

static void ack_configure(struct wl_client *c, struct wl_resource *r, uint32_t serial) {
    pos_u(c, r, serial);
}

static const struct xdg_surface_interface xdg_surface_impl = {
    .destroy = destroy_resource, .get_toplevel = get_toplevel, .get_popup = get_popup,
    .set_window_geometry = pos_rect, .ack_configure = ack_configure,
};

static void xdg_surface_gone(struct wl_resource *r) {
    struct surface *s = wl_resource_get_user_data(r);
    if (s) s->xdg_surface = NULL;
}

static void create_positioner(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct wl_resource *p = wl_resource_create(c, &xdg_positioner_interface,
                                               wl_resource_get_version(r), id);
    if (!p) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(p, &positioner_impl, NULL, NULL);
}

static void get_xdg_surface(struct wl_client *c, struct wl_resource *r, uint32_t id,
                            struct wl_resource *surface) {
    struct surface *s = wl_resource_get_user_data(surface);
    struct wl_resource *x = wl_resource_create(c, &xdg_surface_interface,
                                               wl_resource_get_version(r), id);
    if (!x) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(x, &xdg_surface_impl, s, xdg_surface_gone);
    s->xdg_surface = x;
}

static const struct xdg_wm_base_interface wm_impl = {
    .destroy = destroy_resource, .create_positioner = create_positioner,
    .get_xdg_surface = get_xdg_surface, .pong = pos_u,
};

/* ---- wl_seat ---- */

#define PAGE_UNICODE 0xFF10u  /* text from Android's soft keyboard, one code point per event */

static uint32_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

#define FOR_FOCUSED(r, list) \
    wl_resource_for_each(r, list) \
        if (host.focus && wl_resource_get_client(r) == wl_resource_get_client(host.focus->resource))

static void send_pointer_frame(struct wl_resource *p) {
    if (wl_resource_get_version(p) >= WL_POINTER_FRAME_SINCE_VERSION) wl_pointer_send_frame(p);
}

static void enter_pointer(struct wl_resource *p) {
    wl_pointer_send_enter(p, wl_display_next_serial(host.display), host.focus->resource,
                          wl_fixed_from_double(host.px), wl_fixed_from_double(host.py));
    send_pointer_frame(p);
}

static void send_modifiers(struct wl_resource *k) {
    wl_keyboard_send_modifiers(k, wl_display_next_serial(host.display),
        xkb_state_serialize_mods(host.xkb, XKB_STATE_MODS_DEPRESSED),
        xkb_state_serialize_mods(host.xkb, XKB_STATE_MODS_LATCHED),
        xkb_state_serialize_mods(host.xkb, XKB_STATE_MODS_LOCKED),
        xkb_state_serialize_layout(host.xkb, XKB_STATE_LAYOUT_EFFECTIVE));
}

static void enter_keyboard(struct wl_resource *k) {
    struct wl_array keys;
    wl_array_init(&keys);
    wl_keyboard_send_enter(k, wl_display_next_serial(host.display), host.focus->resource, &keys);
    send_modifiers(k);
    wl_array_release(&keys);
}

static void set_focus(struct surface *s) {
    struct wl_resource *r;
    if (host.focus == s) return;
    FOR_FOCUSED(r, &host.pointers) {
        wl_pointer_send_leave(r, wl_display_next_serial(host.display), host.focus->resource);
        send_pointer_frame(r);
    }
    FOR_FOCUSED(r, &host.keyboards)
        wl_keyboard_send_leave(r, wl_display_next_serial(host.display), host.focus->resource);
    host.focus = s;
    FOR_FOCUSED(r, &host.pointers) enter_pointer(r);
    FOR_FOCUSED(r, &host.keyboards) enter_keyboard(r);
}

static void move_to(double x, double y) {
    struct wl_resource *r;
    host.px = x < 0 ? 0 : x > host.width - 1 ? host.width - 1 : x;
    host.py = y < 0 ? 0 : y > host.height - 1 ? host.height - 1 : y;
    FOR_FOCUSED(r, &host.pointers) {
        wl_pointer_send_motion(r, now_ms(), wl_fixed_from_double(host.px),
                               wl_fixed_from_double(host.py));
        send_pointer_frame(r);
    }
}

/* ILIN bits: 0 left, 1 right, 2 middle. */
static void set_buttons(uint32_t mask) {
    static const uint32_t code[3] = { BTN_LEFT, BTN_RIGHT, BTN_MIDDLE };
    struct wl_resource *r;
    for (int i = 0; i < 3; i++) {
        uint32_t bit = 1u << i;
        if (!((mask ^ host.buttons) & bit)) continue;
        FOR_FOCUSED(r, &host.pointers) {
            wl_pointer_send_button(r, wl_display_next_serial(host.display), now_ms(), code[i],
                                   (mask & bit) ? WL_POINTER_BUTTON_STATE_PRESSED
                                                : WL_POINTER_BUTTON_STATE_RELEASED);
            send_pointer_frame(r);
        }
    }
    host.buttons = mask;
}

/* wx/wy are in wheel notches; up and right are positive. Fractions keep scrolling smooth. */
static void scroll(float wx, float wy) {
    struct wl_resource *r;
    if (wx == 0.0f && wy == 0.0f) return;
    FOR_FOCUSED(r, &host.pointers) {
        if (wl_resource_get_version(r) >= WL_POINTER_AXIS_SOURCE_SINCE_VERSION)
            wl_pointer_send_axis_source(r, WL_POINTER_AXIS_SOURCE_CONTINUOUS);
        if (wy != 0.0f)
            wl_pointer_send_axis(r, now_ms(), WL_POINTER_AXIS_VERTICAL_SCROLL,
                                 wl_fixed_from_double(-wy * 10.0));
        if (wx != 0.0f)
            wl_pointer_send_axis(r, now_ms(), WL_POINTER_AXIS_HORIZONTAL_SCROLL,
                                 wl_fixed_from_double(wx * 10.0));
        send_pointer_frame(r);
    }
}

static void send_key(uint32_t evdev, int down) {
    struct wl_resource *r;
    xkb_state_update_key(host.xkb, evdev + 8, down ? XKB_KEY_DOWN : XKB_KEY_UP);
    FOR_FOCUSED(r, &host.keyboards) {
        wl_keyboard_send_key(r, wl_display_next_serial(host.display), now_ms(), evdev,
                             down ? WL_KEYBOARD_KEY_STATE_PRESSED
                                  : WL_KEYBOARD_KEY_STATE_RELEASED);
        send_modifiers(r);
    }
}

/* USB HID usage (page 0x07) to evdev key code. */
static uint32_t hid_to_evdev(uint32_t page, uint32_t usage) {
    static const uint8_t main_keys[] = {          /* from usage 0x04 */
        KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L,
        KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X,
        KEY_Y, KEY_Z, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0,
        KEY_ENTER, KEY_ESC, KEY_BACKSPACE, KEY_TAB, KEY_SPACE, KEY_MINUS, KEY_EQUAL,
        KEY_LEFTBRACE, KEY_RIGHTBRACE, KEY_BACKSLASH, KEY_BACKSLASH, KEY_SEMICOLON,
        KEY_APOSTROPHE, KEY_GRAVE, KEY_COMMA, KEY_DOT, KEY_SLASH, KEY_CAPSLOCK,
        KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10,
        KEY_F11, KEY_F12, KEY_SYSRQ, KEY_SCROLLLOCK, KEY_PAUSE, KEY_INSERT, KEY_HOME,
        KEY_PAGEUP, KEY_DELETE, KEY_END, KEY_PAGEDOWN, KEY_RIGHT, KEY_LEFT, KEY_DOWN, KEY_UP,
    };
    static const uint8_t mod_keys[] = {           /* from usage 0xE0 */
        KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_LEFTALT, KEY_LEFTMETA,
        KEY_RIGHTCTRL, KEY_RIGHTSHIFT, KEY_RIGHTALT, KEY_RIGHTMETA,
    };
    if (page == 0x0C) return usage == 0x40 ? KEY_LEFTMETA : 0;
    if (page != 0x07) return 0;
    if (usage >= 0x04 && usage - 0x04 < sizeof(main_keys)) return main_keys[usage - 0x04];
    if (usage >= 0xE0 && usage - 0xE0 < sizeof(mod_keys)) return mod_keys[usage - 0xE0];
    return 0;
}

/*
 * Types a code point that the US layout has, holding Shift if needed. Other characters are
 * not supported yet: they need a keymap with spare keys, sent again to the client.
 */
static void send_unicode(uint32_t cp, int down) {
    xkb_keysym_t want = cp == '\n' ? XKB_KEY_Return : xkb_utf32_to_keysym(cp);
    for (xkb_keycode_t kc = xkb_keymap_min_keycode(host.keymap);
         kc <= xkb_keymap_max_keycode(host.keymap); kc++) {
        for (xkb_level_index_t level = 0; level < 2; level++) {
            const xkb_keysym_t *syms;
            if (xkb_keymap_key_get_syms_by_level(host.keymap, kc, 0, level, &syms) != 1 ||
                syms[0] != want) continue;
            if (level && down) send_key(KEY_LEFTSHIFT, 1);
            send_key(kc - 8, down);
            if (level && !down) send_key(KEY_LEFTSHIFT, 0);
            return;
        }
    }
    if (down) fprintf(stderr, "rootspace-wlhost: cannot type U+%04X yet\n", cp);
}

static void handle_input(const struct IlInputEvent *ev) {
    if (ev->magic != ILIN_MAGIC) return;
    if (ev->type == ILIN_TOUCH && ev->a == 0) {
        /* The first finger is the left button. */
        move_to(ev->x * host.width, ev->y * host.height);
        if (ev->b == 0 && !host.touching) {
            host.touching = 1;
            set_buttons(host.buttons | 1u);
        } else if ((ev->b == 2 || ev->b == 3) && host.touching) {
            host.touching = 0;
            set_buttons(host.buttons & ~1u);
        }
    } else if (ev->type == ILIN_POINTER) {
        if (ev->b & 1u) move_to(ev->x * host.width, ev->y * host.height);
        else move_to(host.px + ev->x, host.py + ev->y);
        set_buttons(ev->a);
    } else if (ev->type == ILIN_MOUSE) {
        if (ev->x != 0.0f || ev->y != 0.0f) move_to(host.px + ev->x, host.py + ev->y);
        set_buttons(ev->a);
        scroll(ev->wx, ev->wy);
    } else if (ev->type == ILIN_WHEEL) {
        scroll(ev->wx, ev->wy);
    } else if (ev->type == ILIN_KEY) {
        if (ev->a == PAGE_UNICODE) {
            send_unicode(ev->b, ev->c != 0);
        } else {
            uint32_t code = hid_to_evdev(ev->a, ev->b);
            if (code) send_key(code, ev->c != 0);
        }
    }
}

static void drop_input(void) {
    if (host.input_source) wl_event_source_remove(host.input_source);
    if (host.input_fd >= 0) close(host.input_fd);
    host.input_source = NULL;
    host.input_fd = -1;
    host.input_got = 0;
    wl_event_source_timer_update(host.retry, 250);
}

static int on_input(int fd, uint32_t mask, void *data) {
    (void)data;
    if (mask & WL_EVENT_READABLE) {
        ssize_t n = recv(fd, host.input_buf + host.input_got,
                         sizeof(host.input_buf) - host.input_got, MSG_DONTWAIT);
        if (n <= 0) { drop_input(); return 0; }
        host.input_got += (size_t)n;
        if (host.input_got == sizeof(host.input_buf)) {
            struct IlInputEvent ev;
            memcpy(&ev, host.input_buf, sizeof(ev));
            host.input_got = 0;
            handle_input(&ev);
        }
    } else if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
        drop_input();
    }
    return 0;
}

static int connect_input(void *data) {
    (void)data;
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    strncpy(addr.sun_path, host.input_path, sizeof(addr.sun_path) - 1);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        if (fd >= 0) close(fd);
        wl_event_source_timer_update(host.retry, 250);
        return 0;
    }
    host.input_fd = fd;
    host.input_source = wl_event_loop_add_fd(wl_display_get_event_loop(host.display), fd,
                                             WL_EVENT_READABLE, on_input, NULL);
    return 0;
}

static void set_cursor(struct wl_client *c, struct wl_resource *r, uint32_t serial,
                       struct wl_resource *surface, int32_t x, int32_t y) {
    (void)c; (void)r; (void)serial; (void)surface; (void)x; (void)y;
}
static const struct wl_pointer_interface pointer_impl = {
    .set_cursor = set_cursor, .release = destroy_resource,
};
static const struct wl_keyboard_interface keyboard_impl = { .release = destroy_resource };
static const struct wl_touch_interface touch_impl = { .release = destroy_resource };

static struct wl_resource *seat_child(struct wl_client *c, struct wl_resource *seat,
                                      const struct wl_interface *iface, const void *impl,
                                      struct wl_list *list, uint32_t id) {
    struct wl_resource *r = wl_resource_create(c, iface, wl_resource_get_version(seat), id);
    if (!r) { wl_client_post_no_memory(c); return NULL; }
    wl_resource_set_implementation(r, impl, NULL, list ? unlink_resource : NULL);
    if (list) wl_list_insert(list, wl_resource_get_link(r));
    return r;
}

static void get_pointer(struct wl_client *c, struct wl_resource *seat, uint32_t id) {
    struct wl_resource *p = seat_child(c, seat, &wl_pointer_interface, &pointer_impl,
                                       &host.pointers, id);
    if (p && host.focus && wl_resource_get_client(host.focus->resource) == c) enter_pointer(p);
}

static void get_keyboard(struct wl_client *c, struct wl_resource *seat, uint32_t id) {
    struct wl_resource *k = seat_child(c, seat, &wl_keyboard_interface, &keyboard_impl,
                                       &host.keyboards, id);
    if (!k) return;
    wl_keyboard_send_keymap(k, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, host.keymap_fd,
                            host.keymap_size);
    if (wl_resource_get_version(k) >= WL_KEYBOARD_REPEAT_INFO_SINCE_VERSION)
        wl_keyboard_send_repeat_info(k, 25, 600);
    if (host.focus && wl_resource_get_client(host.focus->resource) == c) enter_keyboard(k);
}

static void get_touch(struct wl_client *c, struct wl_resource *seat, uint32_t id) {
    seat_child(c, seat, &wl_touch_interface, &touch_impl, NULL, id);
}

static const struct wl_seat_interface seat_impl = {
    .get_pointer = get_pointer, .get_keyboard = get_keyboard, .get_touch = get_touch,
    .release = destroy_resource,
};

static void bind_seat(struct wl_client *c, void *d, uint32_t version, uint32_t id) {
    (void)d;
    struct wl_resource *r = wl_resource_create(c, &wl_seat_interface, (int)version, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &seat_impl, NULL, NULL);
    wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
    if (version >= WL_SEAT_NAME_SINCE_VERSION) wl_seat_send_name(r, "rootspace");
}

static int init_keymap(void) {
    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_rule_names names = { .layout = "us" };
    if (ctx) host.keymap = xkb_keymap_new_from_names(ctx, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!host.keymap) return -1;
    host.xkb = xkb_state_new(host.keymap);
    char *text = xkb_keymap_get_as_string(host.keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    if (!host.xkb || !text) return -1;
    host.keymap_size = (uint32_t)strlen(text) + 1;
    host.keymap_fd = memfd_create("keymap", MFD_CLOEXEC);
    int ok = host.keymap_fd >= 0 &&
             write(host.keymap_fd, text, host.keymap_size) == (ssize_t)host.keymap_size;
    free(text);
    return ok ? 0 : -1;
}

/* ---- globals ---- */

static const struct wl_output_interface output_impl = { .release = destroy_resource };

static void bind_compositor(struct wl_client *c, void *d, uint32_t version, uint32_t id) {
    (void)d;
    struct wl_resource *r = wl_resource_create(c, &wl_compositor_interface, (int)version, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &compositor_impl, NULL, NULL);
}

static void bind_wm(struct wl_client *c, void *d, uint32_t version, uint32_t id) {
    (void)d;
    struct wl_resource *r = wl_resource_create(c, &xdg_wm_base_interface, (int)version, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &wm_impl, NULL, NULL);
}

static void bind_output(struct wl_client *c, void *d, uint32_t version, uint32_t id) {
    (void)d;
    struct wl_resource *r = wl_resource_create(c, &wl_output_interface, (int)version, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &output_impl, NULL, NULL);
    wl_output_send_geometry(r, 0, 0, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN, "Rootspace", "Android",
                            WL_OUTPUT_TRANSFORM_NORMAL);
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                        (int32_t)host.width, (int32_t)host.height, 1000000 / host.frame_ms);
    if (version >= 2) {
        wl_output_send_scale(r, 1);
        wl_output_send_done(r);
    }
}

static int on_frame_timer(void *data) {
    (void)data;
    struct wl_resource *cb, *tmp;
    uint32_t ms = now_ms();
    wl_resource_for_each_safe(cb, tmp, &host.frames) {
        wl_callback_send_done(cb, ms);
        wl_resource_destroy(cb);
    }
    return 0;
}

static int map_fb(const char *path) {
    struct stat st;
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &st) != 0 || st.st_size < (off_t)ILFB_HEADER_SIZE) {
        fprintf(stderr, "rootspace-wlhost: cannot open %s\n", path);
        return -1;
    }
    uint8_t *m = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) { perror("rootspace-wlhost: mmap"); return -1; }
    struct IlfbHeader *hdr = (struct IlfbHeader *)m;
    if (hdr->magic != ILFB_MAGIC || !hdr->width || !hdr->height ||
        hdr->width > ILFB_MAX_WIDTH || hdr->height > ILFB_MAX_HEIGHT ||
        (size_t)st.st_size < ILFB_HEADER_SIZE + (size_t)hdr->width * hdr->height * 4) {
        fprintf(stderr, "rootspace-wlhost: %s is not a Rootspace framebuffer\n", path);
        return -1;
    }
    host.hdr = hdr;
    host.pixels = m + ILFB_HEADER_SIZE;
    host.width = hdr->width;
    host.height = hdr->height;
    return 0;
}

static int on_signal(int sig, void *data) {
    (void)sig; (void)data;
    wl_display_terminate(host.display);
    return 0;
}

int main(int argc, char **argv) {
    host.input_path = "/run/rootspace/input.sock";
    host.input_fd = -1;
    const char *fb = "/run/rootspace/fb0.raw", *name = "wayland-rootspace";
    int fps = 60;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--fb")) fb = argv[i + 1];
        else if (!strcmp(argv[i], "--socket")) name = argv[i + 1];
        else if (!strcmp(argv[i], "--input-socket")) host.input_path = argv[i + 1];
        else if (!strcmp(argv[i], "--fps")) fps = atoi(argv[i + 1]);
    }
    host.frame_ms = 1000 / (fps > 0 && fps <= 240 ? fps : 60);
    if (map_fb(fb) != 0) return 1;

    wl_list_init(&host.frames);
    wl_list_init(&host.pointers);
    wl_list_init(&host.keyboards);
    if (init_keymap() != 0) {
        fprintf(stderr, "rootspace-wlhost: cannot build the keymap (is xkeyboard-config installed?)\n");
        return 1;
    }
    host.display = wl_display_create();
    if (!host.display || wl_display_add_socket(host.display, name) != 0) {
        fprintf(stderr, "rootspace-wlhost: cannot listen on %s (is XDG_RUNTIME_DIR set?)\n", name);
        return 1;
    }
    struct wl_event_loop *loop = wl_display_get_event_loop(host.display);
    host.timer = wl_event_loop_add_timer(loop, on_frame_timer, NULL);
    wl_event_loop_add_signal(loop, SIGINT, on_signal, NULL);
    wl_event_loop_add_signal(loop, SIGTERM, on_signal, NULL);

    host.retry = wl_event_loop_add_timer(loop, connect_input, NULL);
    connect_input(NULL);

    wl_display_init_shm(host.display);
    wl_global_create(host.display, &wl_seat_interface, 5, NULL, bind_seat);
    wl_global_create(host.display, &wl_compositor_interface, 4, NULL, bind_compositor);
    wl_global_create(host.display, &wl_output_interface, 3, NULL, bind_output);
    wl_global_create(host.display, &xdg_wm_base_interface, 1, NULL, bind_wm);

    host.hdr->flags = 2u;
    fprintf(stderr, "rootspace-wlhost: %ux%u on %s\n", host.width, host.height, name);
    wl_display_run(host.display);
    wl_display_destroy_clients(host.display);
    wl_display_destroy(host.display);
    return 0;
}
