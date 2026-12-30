// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * rootspace-linux-bridge (built for arm64 Linux, packaged as liblinuxbridge.so and copied
 * into /usr/local/bin/rootspace-linux-bridge inside the Arch Linux ARM rootfs).
 *
 * Two modes:
 *   1. --console <logfile> --title <text> --fb <path>
 *      Renders live scrolling boot / pacman output straight into /run/rootspace/fb0.raw
 *      using the built-in bitmap font, so the user watches DE installation live.
 *
 *   2. --xvfb <Xvfb_screen0> --display :0 --fb <path> --input-socket <path>
 *      Maps Xvfb's -fbdir XWD screen file (zero-copy mmap), converts pixels to RGBA8888
 *      into /run/rootspace/fb0.raw with sequence publishing, and injects Android touch/mouse/
 *      keyboard/wheel events from /run/rootspace/input.sock into X11 via dlopen'd libX11 +
 *      libXtst (zero compile-time X11 dependency).
 */

#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/futex.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include "../rootspace_linux_proto.h"
#include "font8x16.h"

static volatile sig_atomic_t g_stop = 0;
static atomic_bool g_input_dirty = false;

static void on_sig(int s) {
    (void)s;
    g_stop = 1;
}

static uint64_t monotonic_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint8_t *map_fb(const char *path, uint32_t *out_w, uint32_t *out_h, size_t *out_size) {
    int fd = -1;
    for (int i = 0; i < 500 && !g_stop; ++i) {
        fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd >= 0) break;
        usleep(10000);
    }
    if (fd < 0) {
        perror("open fb0.raw");
        return NULL;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || (size_t)st.st_size < ILFB_HEADER_SIZE) {
        close(fd);
        return NULL;
    }
    uint8_t *m = (uint8_t *)mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) {
        perror("mmap fb0.raw");
        return NULL;
    }
    struct IlfbHeader *hdr = (struct IlfbHeader *)m;
    if (hdr->magic != ILFB_MAGIC || hdr->width == 0 || hdr->height == 0) {
        munmap(m, (size_t)st.st_size);
        return NULL;
    }
    *out_w = hdr->width;
    *out_h = hdr->height;
    *out_size = (size_t)st.st_size;
    return m;
}

static inline void fill_rect(uint32_t *px, uint32_t w, uint32_t h,
                             int x0, int y0, int rw, int rh, uint32_t color) {
    if (x0 < 0) { rw += x0; x0 = 0; }
    if (y0 < 0) { rh += y0; y0 = 0; }
    if (x0 + rw > (int)w) rw = (int)w - x0;
    if (y0 + rh > (int)h) rh = (int)h - y0;
    for (int y = y0; y < y0 + rh; ++y) {
        uint32_t *row = px + (size_t)y * w + x0;
        for (int x = 0; x < rw; ++x) row[x] = color;
    }
}

static void draw_char(uint32_t *px, uint32_t w, uint32_t h,
                      int x, int y, char c, uint32_t fg, int scale) {
    uint8_t rows[7];
    glyph_5x7(c, rows);
    for (int r = 0; r < 7; ++r) {
        uint8_t bits = rows[r];
        for (int col = 0; col < 5; ++col) {
            if (bits & (1u << (4 - col))) {
                fill_rect(px, w, h, x + col * scale, y + r * scale, scale, scale, fg);
            }
        }
    }
}

static void draw_text(uint32_t *px, uint32_t w, uint32_t h,
                      int x, int y, const char *s, uint32_t fg, int scale) {
    int adv = 6 * scale;
    for (; *s && x + adv <= (int)w; ++s, x += adv) {
        draw_char(px, w, h, x, y, *s, fg, scale);
    }
}

static inline uint32_t seq_begin(_Atomic uint32_t *seq) {
    uint32_t cur = atomic_load_explicit(seq, memory_order_relaxed);
    uint32_t odd = (cur & 1u) ? cur : (cur + 1u);
    atomic_store_explicit(seq, odd, memory_order_release);
    return odd;
}

static inline void seq_end(_Atomic uint32_t *seq, uint32_t odd) {
    atomic_store_explicit(seq, odd + 1u, memory_order_release);
    syscall(SYS_futex, (int *)seq, FUTEX_WAKE, 1, NULL, NULL, 0);
}

/* Boot picture: Obsidian Terminal emblem, 3-stage cyan/aurora bar, timer, and log capsule.
 * Draws the full background once, then clears/updates only the compact animated band. */
static void draw_boot(uint32_t *px, uint32_t w, uint32_t h, const char *log, int tick, int secs,
                      bool full_bg, uint32_t *out_y0, uint32_t *out_y1) {
    /* RGBA little-endian (0xAABBGGRR): Obsidian #070B11, Card #0F1723, Line #1F2E42,
     * Cyan #38BDF8, Aurora Mint #34D399, Text #EDF2F7, Muted #94A3B8. */
    const uint32_t bg = 0xFF110B07u, card = 0xFF23170Fu, line = 0xFF422E1Fu;
    const uint32_t accent = 0xFFF8BD38u, accent2 = 0xFF99D334u;
    const uint32_t fg = 0xFFF7F2EDu, dim = 0xFFB8A394u;
    int u = (int)h / 90 > 2 ? (int)h / 90 : 2;
    int s = u / 3 > 2 ? u / 3 : 2;
    int cx = (int)w / 2, top = (int)h / 2 - 22 * u;
    int step = strstr(log, "[3/3]") ? 3 : strstr(log, "[2/3]") ? 2 : 1;
    static const char *const names[3] = {"STARTING UP", "INSTALLING PACKAGES", "STARTING DESKTOP"};
    int bar = 66 * u, gap = 2 * u, seg = (bar - gap * 2) / 3, y = top + 30 * u;
    int box_y = y + 8 * u, box_h = 8 * s + 4 * u;
    int text_bot = box_y + box_h + u;
    int frame_sz = 18 * u, fx = cx - frame_sz / 2, fy = top - u;

    if (full_bg) {
        fill_rect(px, w, h, 0, 0, (int)w, (int)h, bg);
        draw_text(px, w, h, cx - 27 * s * 2, top + 20 * u, "ROOTSPACE", fg, s * 2);
        *out_y0 = 0;
        *out_y1 = h;
    } else {
        int band_y0 = fy > 0 ? fy : 0;
        int band_y1 = text_bot < (int)h ? text_bot : (int)h;
        /* Clear framed chevron strip above wordmark and progress/status/capsule strip below. */
        fill_rect(px, w, h, 0, band_y0, (int)w, frame_sz + u, bg);
        fill_rect(px, w, h, 0, y - u, (int)w, band_y1 - (y - u), bg);
        *out_y0 = (uint32_t)band_y0;
        *out_y1 = (uint32_t)band_y1;
    }

    /* Framed emblem badge with pulsing border. */
    uint32_t border = (tick % 6 < 3) ? accent : line;
    fill_rect(px, w, h, fx, fy, frame_sz, frame_sz, card);
    fill_rect(px, w, h, fx, fy, frame_sz, u / 2 > 1 ? u / 2 : 1, border);
    fill_rect(px, w, h, fx, fy + frame_sz - (u / 2 > 1 ? u / 2 : 1), frame_sz, u / 2 > 1 ? u / 2 : 1, border);
    fill_rect(px, w, h, fx, fy, u / 2 > 1 ? u / 2 : 1, frame_sz, border);
    fill_rect(px, w, h, fx + frame_sz - (u / 2 > 1 ? u / 2 : 1), fy, u / 2 > 1 ? u / 2 : 1, frame_sz, border);

    int drawn = tick < 12 ? tick + 1 : 12; /* chevron writes itself once */
    for (int i = 0; i < drawn; ++i) {
        int row = i < 6 ? i : 11 - i;
        fill_rect(px, w, h, cx - 5 * u + row * u, top + 2 * u + i * u, 2 * u, u, accent);
    }
    if (tick >= 12 && (tick / 3) % 2 == 0) {
        fill_rect(px, w, h, cx + 1 * u, top + 12 * u, 5 * u, 2 * u, fg);
    }

    /* 3-stage glowing bar: completed = aurora mint, active = sliding cyan pulse, pending = slate. */
    for (int i = 0; i < 3; ++i) {
        int x = cx - bar / 2 + i * (seg + gap);
        fill_rect(px, w, h, x, y, seg, u + 1, i < step - 1 ? accent2 : line);
        if (i == step - 1) {
            int pulse_w = seg * 2 / 5;
            fill_rect(px, w, h, x + (tick % 12) * (seg - pulse_w) / 11, y, pulse_w, u + 1, accent);
        }
    }

    char text[96];
    snprintf(text, sizeof(text), "%s  %d:%02d", names[step - 1], secs / 60, secs % 60);
    draw_text(px, w, h, cx - (int)strlen(text) * 3 * s, y + 3 * u, text, fg, s);

    /* Bordered live log status capsule. */
    int cap_w = bar + 12 * u;
    if (cap_w > (int)w - 24) cap_w = (int)w - 24;
    int cap_x = cx - cap_w / 2;
    fill_rect(px, w, h, cap_x, box_y, cap_w, box_h, card);
    fill_rect(px, w, h, cap_x, box_y, cap_w, 1, line);
    fill_rect(px, w, h, cap_x, box_y + box_h - 1, cap_w, 1, line);

    const char *end = log + strlen(log);
    while (end > log && end[-1] == '\n') --end;
    const char *start = end;
    while (start > log && start[-1] != '\n') --start;
    int max = (cap_w - 24) / (6 * s), len = (int)(end - start);
    if (max < 1) max = 1;
    if (len > max) len = max;
    if (len > 95) len = 95;
    snprintf(text, sizeof(text), "%.*s", len, start);
    draw_text(px, w, h, cx - len * 3 * s, box_y + 2 * u, text, dim, s);
}

static int run_console(const char *fb_path, const char *log_path, const char *title) {
    uint32_t w = 0, h = 0;
    size_t sz = 0;
    uint8_t *m = map_fb(fb_path, &w, &h, &sz);
    if (!m) return 1;
    struct IlfbHeader *hdr = (struct IlfbHeader *)m;
    uint32_t *px = (uint32_t *)(m + ILFB_HEADER_SIZE);

    const uint32_t bg = 0xFF110B07u;      /* Obsidian bg #070B11 (RGBA LE) */
    const uint32_t bar = 0xFF23170Fu;     /* Card #0F1723 */
    const uint32_t accent = 0xFFF8BD38u;  /* Cyan #38BDF8 */
    const uint32_t fg = 0xFFF7F2EDu;      /* Primary #EDF2F7 */
    const uint32_t dim = 0xFFB8A394u;     /* Muted #94A3B8 */

    const int scale = (w >= 1400) ? 3 : 2;
    const int line_h = 9 * scale;
    const int pad_x = 16;
    const int header_h = 16 * scale + 24;
    const int max_cols = ((int)w - pad_x * 2) / (6 * scale);
    const int max_lines = ((int)h - header_h - 16) / line_h;
    const char spin[4] = { '|', '/', '-', '\\' };
    int tick = 0;
    off_t last_size = -1;
    time_t last_mtime_sec = 0;
    long last_mtime_nsec = -1;
    bool first = true;
    bool boot_bg_drawn = false;

    char *file_buf = (char *)malloc(65536);
    if (!file_buf) { munmap(m, sz); return 1; }
    file_buf[0] = '\0';

    /* Boot shows the picture; errors and ended sessions show the log. */
    const bool boot = title && strncmp(title, "ARCH LINUX", 10) == 0;
    struct timespec began;
    clock_gettime(CLOCK_MONOTONIC, &began);

    hdr->flags = 1u;
    while (!g_stop) {
        struct stat lst;
        bool log_changed = first;
        bool have_stat = (stat(log_path, &lst) == 0);
        if (have_stat) {
            if (lst.st_size != last_size ||
                lst.st_mtim.tv_sec != last_mtime_sec ||
                lst.st_mtim.tv_nsec != last_mtime_nsec) {
                log_changed = true;
                last_size = lst.st_size;
                last_mtime_sec = lst.st_mtim.tv_sec;
                last_mtime_nsec = lst.st_mtim.tv_nsec;
            }
        }

        if (boot) {
            if (log_changed) {
                size_t n = 0;
                int lfd = open(log_path, O_RDONLY | O_CLOEXEC);
                if (lfd >= 0) {
                    off_t size = lseek(lfd, 0, SEEK_END);
                    lseek(lfd, size > 65535 ? size - 65535 : 0, SEEK_SET);
                    ssize_t got = read(lfd, file_buf, 65535);
                    if (got > 0) n = (size_t)got;
                    close(lfd);
                }
                file_buf[n] = '\0';
            }
            if (!strstr(file_buf, "ERROR:") && !strstr(file_buf, "error: failed")) {
                struct timespec now;
                clock_gettime(CLOCK_MONOTONIC, &now);
                uint32_t dy0 = 0, dy1 = h;
                uint32_t frame = seq_begin((_Atomic uint32_t *)&hdr->seq);
                draw_boot(px, w, h, file_buf, tick++, (int)(now.tv_sec - began.tv_sec),
                          !boot_bg_drawn, &dy0, &dy1);
                hdr->dirty_y0 = dy0;
                hdr->dirty_y1 = dy1;
                seq_end((_Atomic uint32_t *)&hdr->seq, frame);
                boot_bg_drawn = true;
                first = false;
                usleep(200000);
                continue;
            }
            /* Switching from boot splash to error log requires a full redraw. */
            boot_bg_drawn = false;
            log_changed = true;
        }

        uint32_t odd = seq_begin((_Atomic uint32_t *)&hdr->seq);
        if (log_changed) {
            fill_rect(px, w, h, 0, 0, (int)w, (int)h, bg);
            fill_rect(px, w, h, 0, 0, (int)w, header_h, bar);
            fill_rect(px, w, h, 0, header_h - 3, (int)w, 3, accent);

            char hdr_line[160];
            snprintf(hdr_line, sizeof(hdr_line), "[%c] %s", spin[tick & 3], title ? title : "ARCH LINUX ARM");
            draw_text(px, w, h, pad_x, 12, hdr_line, accent, scale);

            /* Read tail of log file */
            int lfd = open(log_path, O_RDONLY | O_CLOEXEC);
            size_t nread = 0;
            if (lfd >= 0) {
                struct stat rst;
                if (fstat(lfd, &rst) == 0 && rst.st_size > 0) {
                    off_t start = rst.st_size > 65535 ? rst.st_size - 65535 : 0;
                    lseek(lfd, start, SEEK_SET);
                    ssize_t n = read(lfd, file_buf, 65535);
                    if (n > 0) nread = (size_t)n;
                }
                close(lfd);
            }
            file_buf[nread] = '\0';

            /* Split into last max_lines lines */
            const char *lines[128];
            int count = 0;
            int cap = max_lines < 128 ? max_lines : 128;
            char *p = file_buf;
            while (*p && count < 128) {
                lines[count++] = p;
                char *nl = strchr(p, '\n');
                if (!nl) break;
                *nl = '\0';
                p = nl + 1;
            }
            int start_idx = count > cap ? count - cap : 0;
            int y = header_h + 12;
            for (int i = start_idx; i < count; ++i) {
                char clipped[256];
                int len = max_cols < 255 ? max_cols : 255;
                snprintf(clipped, (size_t)len + 1, "%s", lines[i]);
                draw_text(px, w, h, pad_x, y, clipped, (i == count - 1) ? fg : dim, scale);
                y += line_h;
            }
            hdr->dirty_y0 = 0;
            hdr->dirty_y1 = h;
            first = false;
        } else {
            /* Update only the spinner glyph inside the header bar when log is idle. */
            int sx = pad_x + 6 * scale;
            fill_rect(px, w, h, sx, 12, 5 * scale, 7 * scale, bar);
            draw_char(px, w, h, sx, 12, spin[tick & 3], accent, scale);
            hdr->dirty_y0 = 12;
            hdr->dirty_y1 = (uint32_t)(12 + 7 * scale);
        }
        seq_end((_Atomic uint32_t *)&hdr->seq, odd);
        ++tick;
        usleep(250000);
    }

    free(file_buf);
    munmap(m, sz);
    return 0;
}

/* ---- Dynamic X11 + XTest input injection (zero compile-time deps) ---- */

typedef void Display;
typedef unsigned long KeySym;
typedef unsigned char KeyCode;

struct X11Api {
    void *libx11;
    void *libxtst;
    Display *dpy;
    Display *(*XOpenDisplay)(const char *);
    int (*XCloseDisplay)(Display *);
    int (*XFlush)(Display *);
    KeyCode (*XKeysymToKeycode)(Display *, KeySym);
    int (*XTestFakeMotionEvent)(Display *, int, int, int, unsigned long);
    int (*XTestFakeRelativeMotionEvent)(Display *, int, int, unsigned long);
    int (*XTestFakeButtonEvent)(Display *, unsigned int, int, unsigned long);
    int (*XTestFakeKeyEvent)(Display *, unsigned int, int, unsigned long);
    int (*XSync)(Display *, int);
    int (*XDisplayKeycodes)(Display *, int *, int *);
    KeySym *(*XGetKeyboardMapping)(Display *, KeyCode, int, int *);
    int (*XChangeKeyboardMapping)(Display *, int, int, KeySym *, int);
    int (*XFree)(void *);
};

static bool load_x11(struct X11Api *api, const char *display_name) {
    memset(api, 0, sizeof(*api));
    api->libx11 = dlopen("libX11.so.6", RTLD_LAZY);
    api->libxtst = dlopen("libXtst.so.6", RTLD_LAZY);
    if (!api->libx11 || !api->libxtst) return false;

    api->XOpenDisplay = dlsym(api->libx11, "XOpenDisplay");
    api->XCloseDisplay = dlsym(api->libx11, "XCloseDisplay");
    api->XFlush = dlsym(api->libx11, "XFlush");
    api->XKeysymToKeycode = dlsym(api->libx11, "XKeysymToKeycode");
    api->XTestFakeMotionEvent = dlsym(api->libxtst, "XTestFakeMotionEvent");
    api->XTestFakeRelativeMotionEvent = dlsym(api->libxtst, "XTestFakeRelativeMotionEvent");
    api->XTestFakeButtonEvent = dlsym(api->libxtst, "XTestFakeButtonEvent");
    api->XTestFakeKeyEvent = dlsym(api->libxtst, "XTestFakeKeyEvent");

    api->XSync = dlsym(api->libx11, "XSync");
    api->XDisplayKeycodes = dlsym(api->libx11, "XDisplayKeycodes");
    api->XGetKeyboardMapping = dlsym(api->libx11, "XGetKeyboardMapping");
    api->XChangeKeyboardMapping = dlsym(api->libx11, "XChangeKeyboardMapping");
    api->XFree = dlsym(api->libx11, "XFree");

    if (!api->XOpenDisplay || !api->XFlush || !api->XKeysymToKeycode ||
        !api->XTestFakeMotionEvent || !api->XTestFakeButtonEvent || !api->XTestFakeKeyEvent) {
        return false;
    }

    for (int i = 0; i < 250 && !g_stop; ++i) {
        api->dpy = api->XOpenDisplay(display_name);
        if (api->dpy) return true;
        usleep(20000);
    }
    return false;
}

#define PAGE_UNICODE 0xFF10u
#define SPARE_KEYS 8

/*
 * A keycode that types code point cp: an unused one is bound to it. Several are kept, so a
 * client that reads the new mapping late does not find the next character there.
 */
static KeyCode unicode_keycode(struct X11Api *x11, uint32_t cp) {
    static KeyCode codes[SPARE_KEYS];
    static uint32_t bound[SPARE_KEYS];
    static int count = -1, next = 0;
    if (!x11->XSync || !x11->XDisplayKeycodes || !x11->XGetKeyboardMapping ||
        !x11->XChangeKeyboardMapping || !x11->XFree) return 0;
    if (count < 0) {
        int lo = 0, hi = 0, per = 0;
        x11->XDisplayKeycodes(x11->dpy, &lo, &hi);
        KeySym *map = x11->XGetKeyboardMapping(x11->dpy, (KeyCode)lo, hi - lo + 1, &per);
        if (!map) return 0;
        count = 0;
        for (int k = hi; k >= lo && count < SPARE_KEYS; --k) {
            int used = 0;
            for (int i = 0; i < per; ++i) used |= map[(k - lo) * per + i] != 0;
            if (!used) codes[count++] = (KeyCode)k;
        }
        x11->XFree(map);
    }
    if (count == 0) return 0;
    for (int i = 0; i < count; ++i) if (bound[i] == cp) return codes[i];
    int slot = next++ % count;
    KeySym syms[2] = {0x01000000u | cp, 0x01000000u | cp};
    x11->XChangeKeyboardMapping(x11->dpy, codes[slot], 2, syms, 1);
    x11->XSync(x11->dpy, 0);
    usleep(10000);
    bound[slot] = cp;
    return codes[slot];
}

/* USB HID usage (page 0x07) to X11 KeySym mapping */
static KeySym hid_to_keysym(uint32_t page, uint32_t usage) {
    if (page == 0x07) {
        if (usage >= 0x04 && usage <= 0x1D) return 'a' + (usage - 0x04);
        if (usage >= 0x1E && usage <= 0x26) return '1' + (usage - 0x1E);
        if (usage == 0x27) return '0';
        if (usage >= 0x3A && usage <= 0x45) return 0xFFBEu + (usage - 0x3A); /* F1-F12 */
        switch (usage) {
            case 0x28: return 0xFF0Du; /* Return */
            case 0x29: return 0xFF1Bu; /* Escape */
            case 0x2A: return 0xFF08u; /* BackSpace */
            case 0x2B: return 0xFF09u; /* Tab */
            case 0x2C: return ' ';
            case 0x2D: return '-';
            case 0x2E: return '=';
            case 0x2F: return '[';
            case 0x30: return ']';
            case 0x31: return '\\';
            case 0x33: return ';';
            case 0x34: return '\'';
            case 0x35: return '`';
            case 0x36: return ',';
            case 0x37: return '.';
            case 0x38: return '/';
            case 0x39: return 0xFFE5u; /* Caps_Lock */
            case 0x4A: return 0xFF50u; /* Home */
            case 0x4B: return 0xFF55u; /* Prior (PgUp) */
            case 0x4C: return 0xFFFFu; /* Delete */
            case 0x4D: return 0xFF57u; /* End */
            case 0x4E: return 0xFF56u; /* Next (PgDn) */
            case 0x4F: return 0xFF53u; /* Right */
            case 0x50: return 0xFF51u; /* Left */
            case 0x51: return 0xFF54u; /* Down */
            case 0x52: return 0xFF52u; /* Up */
            case 0xE0: return 0xFFE3u; /* Control_L */
            case 0xE1: return 0xFFE1u; /* Shift_L */
            case 0xE2: return 0xFFE9u; /* Alt_L */
            case 0xE3: return 0xFFEBu; /* Super_L */
            case 0xE4: return 0xFFE4u; /* Control_R */
            case 0xE5: return 0xFFE2u; /* Shift_R */
            case 0xE6: return 0xFFEBu; /* Alt_R / Meta */
            case 0xE7: return 0xFFECu; /* Super_R */
            default: return 0;
        }
    }
    if (page == 0x0C) {
        switch (usage) {
            case 0x40: return 0xFFEBu; /* Home -> Super_L */
            default: return 0;
        }
    }
    return 0;
}

struct InputCtx {
    const char *socket_path;
    const char *display_name;
    uint32_t width;
    uint32_t height;
};

static void *input_thread(void *arg) {
    struct InputCtx *ctx = (struct InputCtx *)arg;
    struct X11Api x11;
    if (!load_x11(&x11, ctx->display_name)) {
        fprintf(stderr, "rootspace-linux-bridge: X11/XTest unavailable; input disabled\n");
        return NULL;
    }

    uint32_t last_buttons = 0;
    bool touch_down = false;

    while (!g_stop) {
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) { sleep(1); continue; }
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, ctx->socket_path, sizeof(addr.sun_path) - 1);
        if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            close(fd);
            usleep(250000);
            continue;
        }
        fprintf(stderr, "rootspace-linux-bridge: connected to input socket\n");

        while (!g_stop) {
            struct IlInputEvent ev;
            uint8_t *p = (uint8_t *)&ev;
            size_t got = 0;
            while (got < sizeof(ev) && !g_stop) {
                ssize_t n = recv(fd, p + got, sizeof(ev) - got, 0);
                if (n <= 0) { got = 0; break; }
                got += (size_t)n;
            }
            if (got != sizeof(ev)) break;
            if (ev.magic != ILIN_MAGIC) continue;

            if (ev.type == ILIN_TOUCH && ev.a == 0) {
                int x = (int)(ev.x * (float)ctx->width);
                int y = (int)(ev.y * (float)ctx->height);
                if (x < 0) x = 0;
                if (y < 0) y = 0;
                if (x >= (int)ctx->width) x = (int)ctx->width - 1;
                if (y >= (int)ctx->height) y = (int)ctx->height - 1;
                x11.XTestFakeMotionEvent(x11.dpy, -1, x, y, 0);
                if (ev.b == 0 && !touch_down) {
                    x11.XTestFakeButtonEvent(x11.dpy, 1, 1, 0);
                    touch_down = true;
                } else if ((ev.b == 2 || ev.b == 3) && touch_down) {
                    x11.XTestFakeButtonEvent(x11.dpy, 1, 0, 0);
                    touch_down = false;
                }
                x11.XFlush(x11.dpy);
            } else if (ev.type == ILIN_POINTER) {
                if (ev.b & 1u) {
                    int x = (int)(ev.x * (float)ctx->width);
                    int y = (int)(ev.y * (float)ctx->height);
                    x11.XTestFakeMotionEvent(x11.dpy, -1, x, y, 0);
                } else if (x11.XTestFakeRelativeMotionEvent) {
                    x11.XTestFakeRelativeMotionEvent(x11.dpy, (int)ev.x, (int)ev.y, 0);
                }
                for (uint32_t bit = 0; bit < 3; ++bit) {
                    uint32_t mask = 1u << bit;
                    bool now = (ev.a & mask) != 0;
                    bool was = (last_buttons & mask) != 0;
                    if (now != was) {
                        unsigned int xbtn = (bit == 1) ? 3u : (bit == 2) ? 2u : 1u;
                        x11.XTestFakeButtonEvent(x11.dpy, xbtn, now ? 1 : 0, 0);
                    }
                }
                last_buttons = ev.a;
                x11.XFlush(x11.dpy);
            } else if (ev.type == ILIN_MOUSE) {
                if ((ev.x != 0.0f || ev.y != 0.0f) && x11.XTestFakeRelativeMotionEvent) {
                    x11.XTestFakeRelativeMotionEvent(x11.dpy, (int)ev.x, (int)ev.y, 0);
                }
                for (uint32_t bit = 0; bit < 3; ++bit) {
                    uint32_t mask = 1u << bit;
                    bool now = (ev.a & mask) != 0;
                    bool was = (last_buttons & mask) != 0;
                    if (now != was) {
                        unsigned int xbtn = (bit == 1) ? 3u : (bit == 2) ? 2u : 1u;
                        x11.XTestFakeButtonEvent(x11.dpy, xbtn, now ? 1 : 0, 0);
                    }
                }
                last_buttons = ev.a;
                if (ev.wy > 0.1f) {
                    x11.XTestFakeButtonEvent(x11.dpy, 4, 1, 0);
                    x11.XTestFakeButtonEvent(x11.dpy, 4, 0, 0);
                } else if (ev.wy < -0.1f) {
                    x11.XTestFakeButtonEvent(x11.dpy, 5, 1, 0);
                    x11.XTestFakeButtonEvent(x11.dpy, 5, 0, 0);
                }
                if (ev.wx > 0.1f) {
                    x11.XTestFakeButtonEvent(x11.dpy, 7, 1, 0);
                    x11.XTestFakeButtonEvent(x11.dpy, 7, 0, 0);
                } else if (ev.wx < -0.1f) {
                    x11.XTestFakeButtonEvent(x11.dpy, 6, 1, 0);
                    x11.XTestFakeButtonEvent(x11.dpy, 6, 0, 0);
                }
                x11.XFlush(x11.dpy);
            } else if (ev.type == ILIN_WHEEL) {
                if (ev.wy > 0.1f) {
                    x11.XTestFakeButtonEvent(x11.dpy, 4, 1, 0);
                    x11.XTestFakeButtonEvent(x11.dpy, 4, 0, 0);
                } else if (ev.wy < -0.1f) {
                    x11.XTestFakeButtonEvent(x11.dpy, 5, 1, 0);
                    x11.XTestFakeButtonEvent(x11.dpy, 5, 0, 0);
                }
                x11.XFlush(x11.dpy);
            } else if (ev.type == ILIN_KEY) {
                KeyCode kc = 0;
                if (ev.a == PAGE_UNICODE) {
                    kc = unicode_keycode(&x11, ev.b);
                } else {
                    KeySym ks = hid_to_keysym(ev.a, ev.b);
                    if (ks != 0) kc = x11.XKeysymToKeycode(x11.dpy, ks);
                }
                if (kc != 0) {
                    x11.XTestFakeKeyEvent(x11.dpy, kc, ev.c ? 1 : 0, 0);
                    x11.XFlush(x11.dpy);
                }
            }
            atomic_store_explicit(&g_input_dirty, true, memory_order_release);
        }
        close(fd);
    }
    return NULL;
}

/* Logs how long after the app's boot (ROOTSPACE_T0, epoch ms) the first picture appeared. */
static void log_first_paint(void) {
    const char *t0 = getenv("ROOTSPACE_T0");
    struct timespec now;
    if (!t0 || clock_gettime(CLOCK_REALTIME, &now) != 0) return;
    long long ms = (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000 - strtoll(t0, NULL, 10);
    fprintf(stderr, "TIMING: first picture %lld ms after boot\n", ms);
}

/* Big-endian u32 read for XWD header fields */
static inline uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | ((uint32_t)p[3]);
}

/* Fused single-pass snapshot (prev_raw = BGRX) + BGRX -> RGBA8888 (LE 0xAABBGGRR) conversion.
 * On arm64 uses contiguous NEON vld1q_u8 + vqtbl1q_u8 byte-shuffle (full L2/DRAM bandwidth). */
static inline void copy_and_convert_bgrx_to_rgba_row(uint32_t *dst, uint8_t *prev,
                                                     const uint8_t *src, uint32_t count,
                                                     bool force) {
    uint32_t x = 0;
#if defined(__aarch64__)
    static const uint8_t perm_bytes[16] = {
        2, 1, 0, 3,  6, 5, 4, 7,  10, 9, 8, 11,  14, 13, 12, 15
    };
    const uint8x16_t perm = vld1q_u8(perm_bytes);
    const uint8x16_t alpha = vreinterpretq_u8_u32(vdupq_n_u32(0xFF000000u));
    if (force) {
        for (; x + 4u <= count; x += 4u) {
            size_t off = (size_t)x * 4u;
            uint8x16_t v = vld1q_u8(src + off);
            vst1q_u8(prev + off, v);
            vst1q_u8((uint8_t *)(dst + x), vorrq_u8(vqtbl1q_u8(v, perm), alpha));
        }
    } else {
        for (; x + 4u <= count; x += 4u) {
            size_t off = (size_t)x * 4u;
            uint8x16_t v = vld1q_u8(src + off);
            uint8x16_t p = vld1q_u8(prev + off);
            if (vminvq_u8(vceqq_u8(v, p)) != 0xFFu) {
                vst1q_u8(prev + off, v);
                vst1q_u8((uint8_t *)(dst + x), vorrq_u8(vqtbl1q_u8(v, perm), alpha));
            }
        }
    }
#else
    (void)force;
#endif
    if (x < count) {
        uint32_t rem = count - x;
        const uint8_t *s_tail = src + (size_t)x * 4u;
        uint8_t *p_tail = prev + (size_t)x * 4u;
        memcpy(p_tail, s_tail, (size_t)rem * 4u);
        uint32_t *d_tail = dst + x;
        const uint32_t *psrc = (const uint32_t *)p_tail;
        uint32_t i = 0;
        if ((((uintptr_t)d_tail | (uintptr_t)psrc) & 7u) == 0u) {
            const uint64_t *s64 = (const uint64_t *)psrc;
            uint64_t *d64 = (uint64_t *)d_tail;
            uint32_t pairs = rem >> 1;
            for (uint32_t k = 0; k < pairs; ++k) {
                uint64_t v = s64[k];
                d64[k] = 0xFF000000FF000000ull |
                         ((v & 0x00FF000000FF0000ull) >> 16) |
                         (v & 0x0000FF000000FF00ull) |
                         ((v & 0x000000FF000000FFull) << 16);
            }
            i = pairs << 1;
        }
        for (; i < rem; ++i) {
            uint32_t v = psrc[i];
            d_tail[i] = 0xFF000000u |
                        ((v & 0x00FF0000u) >> 16) |
                        (v & 0x0000FF00u) |
                        ((v & 0x000000FFu) << 16);
        }
    }
}

static int run_xvfb(const char *fb_path, const char *xvfb_path,
                    const char *input_socket, const char *display_name) {
    uint32_t dst_w = 0, dst_h = 0;
    size_t dst_sz = 0;
    uint8_t *dst_map = map_fb(fb_path, &dst_w, &dst_h, &dst_sz);
    if (!dst_map) return 1;
    struct IlfbHeader *hdr = (struct IlfbHeader *)dst_map;
    uint32_t *dst_px = (uint32_t *)(dst_map + ILFB_HEADER_SIZE);

    /* Xvfb creates the file before it writes the XWD header: wait until the header is complete
     * (up to 30 s), or a large screen loses the race and nothing is ever mirrored. */
    struct stat xst;
    memset(&xst, 0, sizeof(xst));
    uint8_t *xmap = NULL;
    uint32_t src_w = 0, src_h = 0, bpp = 0, bpl = 0;
    size_t pixel_off = 0;
    for (int i = 0; i < 3000 && !g_stop; ++i) {
        int xfd = open(xvfb_path, O_RDONLY | O_CLOEXEC);
        if (xfd >= 0 && fstat(xfd, &xst) == 0 && xst.st_size >= 100) {
            uint8_t *m = (uint8_t *)mmap(NULL, (size_t)xst.st_size, PROT_READ, MAP_SHARED, xfd, 0);
            if (m != MAP_FAILED) {
                src_w = read_be32(m + 16);
                src_h = read_be32(m + 20);
                bpp = read_be32(m + 44);
                bpl = read_be32(m + 48);
                pixel_off = (size_t)read_be32(m + 0) + (size_t)read_be32(m + 76) * 12u;
                if (src_w != 0 && src_h != 0 && bpp == 32 && bpl >= src_w * 4u && pixel_off >= 100
                        && pixel_off + (size_t)bpl * src_h <= (size_t)xst.st_size) {
                    xmap = m;
                } else {
                    munmap(m, (size_t)xst.st_size);
                }
            }
        }
        if (xfd >= 0) close(xfd);
        if (xmap) break;
        usleep(10000);
    }
    if (!xmap) {
        fprintf(stderr, "rootspace-linux-bridge: unsupported Xvfb XWD %ux%u bpp=%u\n", src_w, src_h, bpp);
        munmap(dst_map, dst_sz);
        return 1;
    }

    pthread_t in_th;
    struct InputCtx ictx = {
        .socket_path = input_socket,
        .display_name = display_name,
        .width = src_w,
        .height = src_h,
    };
    bool have_in = false;
    if (input_socket && pthread_create(&in_th, NULL, input_thread, &ictx) == 0) {
        have_in = true;
    }

    const uint32_t copy_w = src_w < dst_w ? src_w : dst_w;
    const uint32_t copy_h = src_h < dst_h ? src_h : dst_h;
    const size_t row_bytes = (size_t)copy_w * 4u;
    const size_t row_stride = (row_bytes + 15u) & ~(size_t)15u; /* 16-byte aligned for NEON/SWAR */
    uint8_t *prev_raw = (uint8_t *)malloc(row_stride * (size_t)copy_h);
    if (!prev_raw) {
        g_stop = 1;
        if (have_in) pthread_join(in_th, NULL);
        munmap(xmap, (size_t)xst.st_size);
        munmap(dst_map, dst_sz);
        return 1;
    }

    hdr->flags = 2u;
    fprintf(stderr, "rootspace-linux-bridge: mirroring Xvfb %ux%u -> %ux%u (NEON+dirty-span+futex)\n",
            src_w, src_h, dst_w, dst_h);

    const uint8_t *src_base = xmap + pixel_off;
    bool first_frame = true;
    bool painted = false; /* the root window is black until the desktop draws over it */
    uint64_t last_active_ns = monotonic_ns();
    const char *cap_env = getenv("ROOTSPACE_FPS");
    const int cap = cap_env ? atoi(cap_env) : 0;
    const uint64_t active_interval_us = (cap >= 10 && cap < 60) ? 1000000ull / (unsigned)cap : 16666ull;
    const uint64_t idle_interval_us = 50000ull;   /* 20 Hz */

    while (!g_stop) {
        uint64_t t0_ns = monotonic_ns();
        bool changed = false;
        uint32_t odd = 0;
        uint32_t dy0 = copy_h;
        uint32_t dy1 = 0;

        for (uint32_t y = 0; y < copy_h; ++y) {
            const uint8_t *srow = src_base + (size_t)y * bpl;
            uint8_t *prow = prev_raw + (size_t)y * row_stride;
            if (!first_frame && memcmp(srow, prow, row_bytes) == 0) {
                continue;
            }
            if (!changed) {
                odd = seq_begin((_Atomic uint32_t *)&hdr->seq);
                dy0 = y;
                changed = true;
            }
            dy1 = y + 1u;
            copy_and_convert_bgrx_to_rgba_row(dst_px + (size_t)y * dst_w, prow, srow, copy_w, first_frame);
        }

        if (changed) {
            hdr->dirty_y0 = dy0;
            hdr->dirty_y1 = dy1;
            seq_end((_Atomic uint32_t *)&hdr->seq, odd);
            first_frame = false;
            last_active_ns = t0_ns;
            const uint32_t *mid = (const uint32_t *)(prev_raw + (size_t)(copy_h / 2) * row_stride);
            if (!painted && (mid[copy_w / 2] & 0x00FFFFFFu) != 0) {
                painted = true;
                log_first_paint();
            }
        }
        if (atomic_exchange_explicit(&g_input_dirty, false, memory_order_acq_rel)) {
            last_active_ns = t0_ns;
        }

        uint64_t elapsed_us = (monotonic_ns() - t0_ns) / 1000ull;
        uint64_t target_us = ((t0_ns - last_active_ns) < 500000000ull)
                ? active_interval_us
                : idle_interval_us;
        if (elapsed_us < target_us) {
            usleep((useconds_t)(target_us - elapsed_us));
        }
    }

    free(prev_raw);
    if (have_in) pthread_join(in_th, NULL);
    munmap(xmap, (size_t)xst.st_size);
    munmap(dst_map, dst_sz);
    return 0;
}

int run_logind(const char *power_path);

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--logind") == 0) return run_logind("/run/rootspace/power");
    const char *fb_path = "/run/rootspace/fb0.raw";
    const char *log_path = NULL;
    const char *title = "ARCH LINUX ARM";
    const char *xvfb_path = NULL;
    const char *input_socket = "/run/rootspace/input.sock";
    const char *display_name = ":0";

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--fb") == 0 && i + 1 < argc) fb_path = argv[++i];
        else if (strcmp(argv[i], "--console") == 0 && i + 1 < argc) log_path = argv[++i];
        else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc) title = argv[++i];
        else if (strcmp(argv[i], "--xvfb") == 0 && i + 1 < argc) xvfb_path = argv[++i];
        else if (strcmp(argv[i], "--input-socket") == 0 && i + 1 < argc) input_socket = argv[++i];
        else if (strcmp(argv[i], "--display") == 0 && i + 1 < argc) display_name = argv[++i];
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);

    if (log_path) return run_console(fb_path, log_path, title);
    if (xvfb_path) return run_xvfb(fb_path, xvfb_path, input_socket, display_name);

    fprintf(stderr, "Usage:\n"
                    "  %s --console LOG [--title STR] [--fb PATH]\n"
                    "  %s --xvfb Xvfb_screen0 [--display :0] [--fb PATH] [--input-socket PATH]\n",
            argv[0], argv[0]);
    return 2;
}
