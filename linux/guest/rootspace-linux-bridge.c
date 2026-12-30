// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * rootspace-linux-bridge (built for arm64 Linux, packaged as liblinuxbridge.so and copied
 * into /usr/local/bin/rootspace-linux-bridge inside the Arch Linux ARM rootfs).
 *
 * Two modes:
 *   1. --console <logfile> [--console-raw] --title <text> --fb <path>
 *      Renders live scrolling boot / pacman output straight into /run/rootspace/fb0.raw
 *      using the built-in bitmap font, so the user watches boot & DE installation live.
 *      Pass --console-raw or set ROOTSPACE_NATIVE_BOOT=1 to always show the native log console.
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

/* Boot picture: Arch slate-blue field, 3-step progress bar, timer, newest log line.
 * Draws the wordmark once, then clears/updates only the compact dirty_y0..dirty_y1 band. */
static void draw_boot(uint32_t *px, uint32_t w, uint32_t h, const char *log, int tick, int secs,
                      bool full_bg, uint32_t *out_y0, uint32_t *out_y1) {
    /* RGBA little-endian (0xAABBGGRR): Arch bg #0A141C, line #243B4C,
     * accent #4CB4F0, ink #E8EEF4, muted #93A4B5. */
    const uint32_t bg = 0xFF1C140Au, line = 0xFF4C3B24u;
    const uint32_t accent = 0xFFF0B44Cu, fg = 0xFFF4EEE8u, dim = 0xFFB5A493u;
    int u = (int)h / 90 > 2 ? (int)h / 90 : 2;
    int s = u / 3 > 2 ? u / 3 : 2;
    int cx = (int)w / 2, top = (int)h / 2 - 22 * u;
    int step = strstr(log, "[3/3]") ? 3 : strstr(log, "[2/3]") ? 2 : 1;
    static const char *const names[3] = {"STARTING UP", "INSTALLING PACKAGES", "STARTING DESKTOP"};
    int bar = 62 * u, gap = 2 * u, seg = (bar - gap * 2) / 3, y = top + 29 * u;
    int text_bot = y + 9 * u + 8 * s;

    if (full_bg) {
        fill_rect(px, w, h, 0, 0, (int)w, (int)h, bg);
        draw_text(px, w, h, cx - 27 * s * 2, top + 20 * u, "ROOTSPACE", fg, s * 2);
        *out_y0 = 0;
        *out_y1 = h;
    } else {
        int band_y0 = top > 0 ? top : 0;
        int band_y1 = text_bot < (int)h ? text_bot : (int)h;
        fill_rect(px, w, h, 0, band_y0, (int)w, 16 * u, bg);
        fill_rect(px, w, h, 0, y, (int)w, band_y1 - y, bg);
        *out_y0 = (uint32_t)band_y0;
        *out_y1 = (uint32_t)band_y1;
    }

    int drawn = tick < 14 ? tick + 1 : 14;
    for (int i = 0; i < drawn; ++i) {
        int row = i < 7 ? i : 13 - i;
        fill_rect(px, w, h, cx - 12 * u + row * u, top + i * u, 4 * u, u, accent);
    }
    if (tick >= 14 && (tick / 3) % 2 == 0) {
        fill_rect(px, w, h, cx + u, top + 11 * u, 11 * u, 3 * u, fg);
    }

    for (int i = 0; i < 3; ++i) {
        int x = cx - bar / 2 + i * (seg + gap);
        fill_rect(px, w, h, x, y, seg, u + 1, i < step - 1 ? accent : line);
        if (i == step - 1) {
            fill_rect(px, w, h, x + (tick % 12) * (seg * 3 / 4) / 11, y, seg / 4, u + 1, accent);
        }
    }
    char text[96];
    snprintf(text, sizeof(text), "%s  %d:%02d", names[step - 1], secs / 60, secs % 60);
    draw_text(px, w, h, cx - (int)strlen(text) * 3 * s, y + 4 * u, text, fg, s);

    const char *end = log + strlen(log);
    while (end > log && end[-1] == '\n') --end;
    const char *start = end;
    while (start > log && start[-1] != '\n') --start;
    int max = ((int)w - 32) / (6 * s), len = (int)(end - start);
    if (max < 1) max = 1;
    if (len > max) len = max;
    if (len > 95) len = 95;
    snprintf(text, sizeof(text), "%.*s", len, start);
    draw_text(px, w, h, cx - len * 3 * s, y + 9 * u, text, dim, s);
}

/* Strip ANSI escape sequences (CSI/OSC/2-byte) and control chars so raw logs render cleanly. */
static size_t strip_ansi_and_ctrl(const char *src, char *dst, size_t dst_cap) {
    if (dst_cap == 0) return 0;
    size_t out = 0;
    const unsigned char *p = (const unsigned char *)src;
    while (*p && out + 1 < dst_cap) {
        unsigned char c = *p++;
        if (c == 0x1Bu) {
            if (*p == '[') {
                ++p;
                /* CSI: params 0x30-0x3F, intermediates 0x20-0x2F, final 0x40-0x7E */
                while (*p >= 0x20u && *p <= 0x3Fu) ++p;
                if (*p >= 0x40u && *p <= 0x7Eu) ++p;
            } else if (*p == ']') {
                ++p;
                /* OSC: terminated by BEL (0x07) or ST (ESC \) */
                while (*p) {
                    if (*p == 0x07u) { ++p; break; }
                    if (*p == 0x1Bu && p[1] == '\\') { p += 2; break; }
                    ++p;
                }
            } else if (*p) {
                ++p;
            }
            continue;
        }
        if (c == '\r') {
            /* Carriage return in pacman/progress lines overwrites from column 0. */
            if (*p && *p != '\n') out = 0;
            continue;
        }
        if (c == '\t') {
            size_t next = (out + 4u) & ~(size_t)3u;
            if (next >= dst_cap) next = dst_cap - 1u;
            while (out < next) dst[out++] = ' ';
            continue;
        }
        if (c < 0x20u || c == 0x7Fu) continue;
        dst[out++] = (char)c;
    }
    dst[out] = '\0';
    return out;
}

static void classify_boot_line(const char *line, bool is_last,
                               const char **out_badge, uint32_t *out_badge_col,
                               uint32_t *out_text_col) {
    /* RGBA little-endian (0xAABBGGRR) */
    const uint32_t col_ok   = 0xFFB7E76Eu; /* #6EE7B7 */
    const uint32_t col_warn = 0xFF4CC9F5u; /* #F5C94C */
    const uint32_t col_fail = 0xFF6B6BFFu; /* #FF6B6B */
    const uint32_t col_info = 0xFFF0B44Cu; /* #4CB4F0 */
    const uint32_t col_fg   = 0xFFF4EEE8u; /* #E8EEF4 */
    const uint32_t col_dim  = 0xFFB5A493u; /* #93A4B5 */

    if (strstr(line, "ERROR:") || strstr(line, "error: failed") ||
        strstr(line, "FATAL:") || strncmp(line, "error:", 6) == 0) {
        *out_badge = "[ FAIL ] ";
        *out_badge_col = col_fail;
        *out_text_col = col_fail;
    } else if (strstr(line, "WARN") || strstr(line, "warning:")) {
        *out_badge = "[ WARN ] ";
        *out_badge_col = col_warn;
        *out_text_col = col_warn;
    } else if (strncmp(line, "TIMING:", 7) == 0) {
        *out_badge = "[  OK  ] ";
        *out_badge_col = col_ok;
        *out_text_col = col_fg;
    } else if (strncmp(line, "[1/3]", 5) == 0 ||
               strncmp(line, "[2/3]", 5) == 0 ||
               strncmp(line, "[3/3]", 5) == 0) {
        *out_badge = "[ INFO ] ";
        *out_badge_col = col_info;
        *out_text_col = col_fg;
    } else if (strncmp(line, "NOTE:", 5) == 0) {
        *out_badge = "[ INFO ] ";
        *out_badge_col = col_info;
        *out_text_col = col_dim;
    } else if (strncmp(line, "===", 3) == 0) {
        *out_badge = "";
        *out_badge_col = col_info;
        *out_text_col = col_info;
    } else {
        *out_badge = "";
        *out_badge_col = col_dim;
        *out_text_col = is_last ? col_fg : col_dim;
    }
}

static int run_console(const char *fb_path, const char *log_path, const char *title,
                       bool console_raw) {
    uint32_t w = 0, h = 0;
    size_t sz = 0;
    uint8_t *m = map_fb(fb_path, &w, &h, &sz);
    if (!m) return 1;
    struct IlfbHeader *hdr = (struct IlfbHeader *)m;
    uint32_t *px = (uint32_t *)(m + ILFB_HEADER_SIZE);

    const uint32_t bg = 0xFF1C140Au;      /* Arch bg #0A141C (RGBA LE) */
    const uint32_t bar = 0xFF2E2212u;     /* Card #12222E */
    const uint32_t accent = 0xFFF0B44Cu;  /* Accent #4CB4F0 */
    const uint32_t dim = 0xFFB5A493u;

    const int scale = (w >= 1400) ? 3 : 2;
    const int cell_w = 6 * scale;
    const int line_h = 9 * scale;
    const int pad_x = 16;
    const int header_h = 16 * scale + 24;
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

    /* Boot shows the splash picture unless --console-raw or ROOTSPACE_NATIVE_BOOT=1 is set;
     * errors and ended sessions always show the live log console. */
    const char *env_native = getenv("ROOTSPACE_NATIVE_BOOT");
    const bool native_env = env_native &&
                            (strcmp(env_native, "1") == 0 || strcmp(env_native, "true") == 0);
    const bool force_raw = console_raw || native_env;
    const bool boot = !force_raw && title && strncmp(title, "ARCH LINUX", 10) == 0;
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
                    if (size > 0) {
                        lseek(lfd, size > 65535 ? size - 65535 : 0, SEEK_SET);
                        ssize_t got = read(lfd, file_buf, 65535);
                        if (got > 0) n = (size_t)got;
                    }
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

        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        long long elapsed_ms = (long long)(now.tv_sec - began.tv_sec) * 1000LL
                             + (long long)(now.tv_nsec - began.tv_nsec) / 1000000LL;
        if (elapsed_ms < 0) elapsed_ms = 0;
        char clk[32];
        int clk_len = snprintf(clk, sizeof(clk), "T+%02lld.%llds",
                               elapsed_ms / 1000LL, (elapsed_ms % 1000LL) / 100LL);
        if (clk_len < 0) clk_len = 0;
        if (clk_len >= (int)sizeof(clk)) clk_len = (int)sizeof(clk) - 1;
        int clk_x = (int)w - pad_x - clk_len * cell_w;
        if (clk_x < pad_x) clk_x = pad_x;

        uint32_t odd = seq_begin((_Atomic uint32_t *)&hdr->seq);
        if (log_changed) {
            fill_rect(px, w, h, 0, 0, (int)w, (int)h, bg);
            fill_rect(px, w, h, 0, 0, (int)w, header_h, bar);
            fill_rect(px, w, h, 0, header_h - 3, (int)w, 3, accent);

            int max_hdr_cols = (clk_x - pad_x) / cell_w - 1;
            if (max_hdr_cols < 4) max_hdr_cols = 4;
            if (max_hdr_cols > 159) max_hdr_cols = 159;
            char hdr_line[160];
            snprintf(hdr_line, (size_t)max_hdr_cols + 1u, "[%c] %s",
                     spin[tick & 3], title ? title : "ARCH LINUX ARM");
            draw_text(px, w, h, pad_x, 12, hdr_line, accent, scale);
            draw_text(px, w, h, clk_x, 12, clk, dim, scale);

            /* Read tail of log file */
            int lfd = open(log_path, O_RDONLY | O_CLOEXEC);
            size_t nread = 0;
            off_t start = 0;
            if (lfd >= 0) {
                struct stat rst;
                if (fstat(lfd, &rst) == 0 && rst.st_size > 0) {
                    start = rst.st_size > 65535 ? rst.st_size - 65535 : 0;
                    lseek(lfd, start, SEEK_SET);
                    ssize_t n = read(lfd, file_buf, 65535);
                    if (n > 0) nread = (size_t)n;
                }
                close(lfd);
            }
            file_buf[nread] = '\0';

            /* Ring-buffer the newest lines so >128 lines in the tail still scroll properly. */
            const int ring = 128;
            const char *lines[128];
            int total = 0;
            int cap = max_lines > 0 ? (max_lines < ring ? max_lines : ring) : 0;
            char *p = file_buf;
            if (start > 0) {
                char *first_nl = strchr(p, '\n');
                if (first_nl) p = first_nl + 1;
            }
            while (*p) {
                lines[total % ring] = p;
                ++total;
                char *nl = strchr(p, '\n');
                if (!nl) break;
                *nl = '\0';
                p = nl + 1;
            }
            int avail = total < ring ? total : ring;
            int show = avail < cap ? avail : cap;
            int start_idx = total - show;
            int y = header_h + 12;
            char clean[512];
            char clipped[256];
            for (int i = start_idx; i < total; ++i) {
                strip_ansi_and_ctrl(lines[i % ring], clean, sizeof(clean));
                const char *badge = "";
                uint32_t badge_col = dim;
                uint32_t text_col = dim;
                classify_boot_line(clean, i == total - 1, &badge, &badge_col, &text_col);

                int cur_x = pad_x;
                if (badge[0] != '\0') {
                    draw_text(px, w, h, cur_x, y, badge, badge_col, scale);
                    cur_x += (int)strlen(badge) * cell_w;
                }
                int rem_cols = ((int)w - pad_x - cur_x) / cell_w;
                if (rem_cols > 0) {
                    if (rem_cols > 255) rem_cols = 255;
                    size_t clen = strlen(clean);
                    if (clen > (size_t)rem_cols) clen = (size_t)rem_cols;
                    memcpy(clipped, clean, clen);
                    clipped[clen] = '\0';
                    draw_text(px, w, h, cur_x, y, clipped, text_col, scale);
                }
                y += line_h;
            }
            hdr->dirty_y0 = 0;
            hdr->dirty_y1 = h;
            first = false;
        } else {
            /* Update only the spinner glyph and elapsed clock inside the header bar. */
            int sx = pad_x + cell_w;
            fill_rect(px, w, h, sx, 12, 5 * scale, 7 * scale, bar);
            draw_char(px, w, h, sx, 12, spin[tick & 3], accent, scale);
            fill_rect(px, w, h, clk_x, 12, (int)w - pad_x - clk_x, 7 * scale, bar);
            draw_text(px, w, h, clk_x, 12, clk, dim, scale);
            uint32_t dy1 = (uint32_t)(12 + 7 * scale);
            hdr->dirty_y0 = 12;
            hdr->dirty_y1 = dy1 < h ? dy1 : h;
        }
        seq_end((_Atomic uint32_t *)&hdr->seq, odd);
        ++tick;
        usleep(force_raw ? 100000 : 250000);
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

static void emit_wheel_clicks(struct X11Api *x11, unsigned int btn, float magnitude) {
    if (magnitude <= 0.1f) return;
    int steps = (int)(magnitude + 0.5f);
    if (steps < 1) steps = 1;
    if (steps > 8) steps = 8;
    for (int i = 0; i < steps; ++i) {
        x11->XTestFakeButtonEvent(x11->dpy, btn, 1, 0);
        x11->XTestFakeButtonEvent(x11->dpy, btn, 0, 0);
    }
}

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
                    if (x < 0) x = 0;
                    if (y < 0) y = 0;
                    if (x >= (int)ctx->width) x = (int)ctx->width - 1;
                    if (y >= (int)ctx->height) y = (int)ctx->height - 1;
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
                emit_wheel_clicks(&x11, 4, ev.wy);
                emit_wheel_clicks(&x11, 5, -ev.wy);
                emit_wheel_clicks(&x11, 7, ev.wx);
                emit_wheel_clicks(&x11, 6, -ev.wx);
                x11.XFlush(x11.dpy);
            } else if (ev.type == ILIN_WHEEL) {
                /* X11 buttons: 4=up (wy>0), 5=down (wy<0), 6=left (wx<0), 7=right (wx>0). */
                emit_wheel_clicks(&x11, 4, ev.wy);
                emit_wheel_clicks(&x11, 5, -ev.wy);
                emit_wheel_clicks(&x11, 7, ev.wx);
                emit_wheel_clicks(&x11, 6, -ev.wx);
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

/* Fused single-pass diff + snapshot (prev_raw = BGRX) + BGRX -> RGBA8888 (LE 0xAABBGGRR) conversion.
 * Eliminates the separate memcmp() scan that previously read every dirty row twice from DRAM.
 * Returns true if any pixel in the row changed (or force == true). */
static inline bool diff_and_convert_bgrx_to_rgba_row(uint32_t *dst, uint8_t *prev,
                                                    const uint8_t *src, uint32_t count,
                                                    bool force) {
    uint32_t x = 0;
    bool row_dirty = force;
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
                row_dirty = true;
                vst1q_u8(prev + off, v);
                vst1q_u8((uint8_t *)(dst + x), vorrq_u8(vqtbl1q_u8(v, perm), alpha));
            }
        }
    }
#endif
    if (x < count) {
        uint32_t rem = count - x;
        const uint8_t *s_tail = src + (size_t)x * 4u;
        uint8_t *p_tail = prev + (size_t)x * 4u;
        if (force || memcmp(s_tail, p_tail, (size_t)rem * 4u) != 0) {
            row_dirty = true;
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
    return row_dirty;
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
    fprintf(stderr, "rootspace-linux-bridge: mirroring Xvfb %ux%u -> %ux%u (fused-NEON+dirty-span+futex)\n",
            src_w, src_h, dst_w, dst_h);

    const uint8_t *src_base = xmap + pixel_off;
    bool first_frame = true;
    bool painted = false; /* the root window is black until the desktop draws over it */
    uint64_t last_active_ns = monotonic_ns();
    const char *cap_env = getenv("ROOTSPACE_FPS");
    const int cap = cap_env ? atoi(cap_env) : 0;
    const uint64_t active_interval_us = (cap >= 10 && cap < 60) ? 1000000ull / (unsigned)cap : 16666ull;
    const uint64_t idle_interval_us = 40000ull;   /* 25 Hz idle probe for snappier wake */

    while (!g_stop) {
        uint64_t t0_ns = monotonic_ns();
        bool changed = false;
        uint32_t odd = 0;
        uint32_t dy0 = copy_h;
        uint32_t dy1 = 0;

        for (uint32_t y = 0; y < copy_h; ++y) {
            const uint8_t *srow = src_base + (size_t)y * bpl;
            uint8_t *prow = prev_raw + (size_t)y * row_stride;
            if (!diff_and_convert_bgrx_to_rgba_row(dst_px + (size_t)y * dst_w, prow, srow, copy_w, first_frame)) {
                continue;
            }
            if (!changed) {
                odd = seq_begin((_Atomic uint32_t *)&hdr->seq);
                dy0 = y;
                changed = true;
            }
            dy1 = y + 1u;
        }

        if (changed) {
            if (!first_frame && (dy1 - dy0) < (copy_h * 3u) / 4u) {
                /* Xvfb paints asynchronously top-to-bottom; settle 3 ms and merge the rest
                 * of the in-flight frame into this single seqlock publish to stop rolling tears. */
                usleep(3000);
                for (uint32_t y = 0; y < copy_h; ++y) {
                    const uint8_t *srow = src_base + (size_t)y * bpl;
                    uint8_t *prow = prev_raw + (size_t)y * row_stride;
                    if (!diff_and_convert_bgrx_to_rgba_row(dst_px + (size_t)y * dst_w, prow, srow, copy_w, false)) {
                        continue;
                    }
                    if (y < dy0) dy0 = y;
                    if (y + 1u > dy1) dy1 = y + 1u;
                }
            }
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
    bool console_raw = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--fb") == 0 && i + 1 < argc) fb_path = argv[++i];
        else if (strcmp(argv[i], "--console") == 0 && i + 1 < argc) log_path = argv[++i];
        else if (strcmp(argv[i], "--console-raw") == 0) console_raw = true;
        else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc) title = argv[++i];
        else if (strcmp(argv[i], "--xvfb") == 0 && i + 1 < argc) xvfb_path = argv[++i];
        else if (strcmp(argv[i], "--input-socket") == 0 && i + 1 < argc) input_socket = argv[++i];
        else if (strcmp(argv[i], "--display") == 0 && i + 1 < argc) display_name = argv[++i];
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);

    if (log_path) return run_console(fb_path, log_path, title, console_raw);
    if (xvfb_path) return run_xvfb(fb_path, xvfb_path, input_socket, display_name);

    fprintf(stderr, "Usage:\n"
                    "  %s --console LOG [--console-raw] [--title STR] [--fb PATH]\n"
                    "  %s --xvfb Xvfb_screen0 [--display :0] [--fb PATH] [--input-socket PATH]\n",
            argv[0], argv[0]);
    return 2;
}
