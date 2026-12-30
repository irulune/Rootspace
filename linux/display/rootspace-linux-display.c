// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * rootspace-linux-display (packaged as liblinuxdisplay.so on Android arm64).
 *
 * Bridges a Linux guest's shared framebuffer (<home>/run/fb0.raw) and input socket
 * (<home>/run/input.sock) to Rootspace's existing PanelLink Unix socket protocol
 * (kernel/hostlink.h), so Arch Linux ARM desktops render straight into PanelView
 * with zero changes to PanelLink.java.
 */

#define _GNU_SOURCE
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
#include <sys/uio.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "../rootspace_linux_proto.h"
#include "audio-relay.h"

static void futex_wait_seq(_Atomic uint32_t *seq, uint32_t expected, long timeout_ms) {
    struct timespec ts = {
        .tv_sec = timeout_ms / 1000,
        .tv_nsec = (timeout_ms % 1000) * 1000000l,
    };
    long r = syscall(SYS_futex, (int *)seq, FUTEX_WAIT, (int)expected, &ts, NULL, 0);
    if (r < 0 && errno != EAGAIN && errno != EINTR && errno != ETIMEDOUT) {
        usleep((useconds_t)(timeout_ms < 20 ? 4000 : 20000));
    }
}

/* PanelLink wire magics (kernel/hostlink.h, little-endian) */
#define ID_FRAME         0x42464449u /* 'IDFB' */
#define ID_ROWS          0x57524449u /* 'IDRW': only the rows that changed, y0 | count << 16 */
#define ID_POWER         0x57504449u /* 'IDPW' */
#define ID_CLOCK_REPLY   0x53544449u /* 'IDTS' */
#define ID_TOUCH         0x43544449u /* 'IDTC' */
#define ID_TRACKPAD      0x50544449u /* 'IDTP' */
#define ID_TIME          0x4D544449u /* 'IDTM' */
#define ID_KEY           0x594B4449u /* 'IDKY' */
#define ID_KEYBOARD      0x424B4449u /* 'IDKB' */
#define ID_KEYBOARD_KEY  0x4B4B4449u /* 'IDKK' */
#define ID_MOUSE_DEVICE  0x444D4449u /* 'IDMD' */
#define ID_MOUSE_REPORT  0x524D4449u /* 'IDMR' */
#define ID_GAMEPAD_DEV   0x44474449u /* 'IDGD' */
#define ID_GAMEPAD       0x50474449u /* 'IDGP' */
#define ID_PAD_SENSOR    0x53474449u /* 'IDGS' */
#define ID_PAD_TOUCH     0x54474449u /* 'IDGT' */
#define ID_POINTER       0x54504449u /* 'IDPT' */
#define ID_WHEEL         0x52434449u /* 'IDCR' */
#define ID_SENSOR        0x4E534449u /* 'IDSN' */
#define ID_DEVICE_MOTION 0x4D444449u /* 'IDDM' */
#define ID_COMPASS       0x4D434449u /* 'IDCM' */
#define ID_STYLUS_ATTR   0x41504449u /* 'IDPA' */
#define ID_STYLUS        0x4E504449u /* 'IDPN' */
#define ID_NO_PICTURES   0x504E4449u /* 'IDNP' */
#define ID_CURSOR_OPT_IN 0x55434449u /* 'IDCU' */
#define ID_COLOR_OPT_IN  0x4F434449u /* 'IDCO' */

static volatile sig_atomic_t g_stop = 0;

static pthread_mutex_t g_input_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_input_client = -1;

static uint8_t *g_fb_map = NULL;
static size_t g_fb_map_size = 0;
static uint32_t g_width = 1280;
static uint32_t g_height = 720;
static uint32_t g_refresh_hz = 60;

static void on_signal(int sig) {
    (void)sig;
    g_stop = 1;
}

static bool write_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t off = 0;
    while (off < len && !g_stop) {
        ssize_t n = send(fd, p + off, len - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = { .fd = fd, .events = POLLOUT };
                int pr = poll(&pfd, 1, 2000);
                if (pr > 0) continue;
                return false;
            }
            return false;
        }
        if (n == 0) return false;
        off += (size_t)n;
    }
    return off == len;
}

static bool write_frame_iov(int fd, const void *hdr, size_t hdr_len,
                            const void *px, size_t px_len) {
    struct iovec iov[2] = {
        { .iov_base = (void *)hdr, .iov_len = hdr_len },
        { .iov_base = (void *)px,  .iov_len = px_len  },
    };
    int idx = 0;
    while (idx < 2 && !g_stop) {
        struct msghdr msg;
        memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov[idx];
        msg.msg_iovlen = (size_t)(2 - idx);
        ssize_t n = sendmsg(fd, &msg, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = { .fd = fd, .events = POLLOUT };
                int pr = poll(&pfd, 1, 2000);
                if (pr > 0) continue;
                return false;
            }
            return false;
        }
        if (n == 0) return false;
        size_t rem = (size_t)n;
        while (idx < 2 && rem >= iov[idx].iov_len) {
            rem -= iov[idx].iov_len;
            idx++;
        }
        if (idx < 2 && rem > 0) {
            iov[idx].iov_base = (uint8_t *)iov[idx].iov_base + rem;
            iov[idx].iov_len -= rem;
        }
    }
    return idx == 2;
}

static bool read_all(int fd, void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    size_t off = 0;
    while (off < len && !g_stop) {
        ssize_t n = recv(fd, p + off, len - off, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        off += (size_t)n;
    }
    return off == len;
}

static bool skip_bytes(int fd, size_t len) {
    uint8_t tmp[256];
    while (len > 0) {
        size_t chunk = len > sizeof(tmp) ? sizeof(tmp) : len;
        if (!read_all(fd, tmp, chunk)) return false;
        len -= chunk;
    }
    return true;
}

static bool check_peer_uid(int fd) {
    struct ucred cred;
    socklen_t len = sizeof(cred);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) return false;
    return cred.uid == geteuid();
}

static int listen_unix(const char *path) {
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        fprintf(stderr, "rootspace-linux-display: socket path too long: %s\n", path);
        close(fd);
        return -1;
    }
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        perror("bind");
        close(fd);
        return -1;
    }
    chmod(path, 0600);
    if (listen(fd, 4) != 0) {
        perror("listen");
        close(fd);
        return -1;
    }
    return fd;
}

static void forward_input(const struct IlInputEvent *ev) {
    pthread_mutex_lock(&g_input_mu);
    if (g_input_client >= 0) {
        ssize_t n = send(g_input_client, ev, sizeof(*ev), MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            close(g_input_client);
            g_input_client = -1;
        }
    }
    pthread_mutex_unlock(&g_input_mu);
}

static void *input_accept_thread(void *arg) {
    const char *path = (const char *)arg;
    int ls = listen_unix(path);
    if (ls < 0) return NULL;
    while (!g_stop) {
        struct pollfd pfd = { .fd = ls, .events = POLLIN };
        int r = poll(&pfd, 1, 250);
        if (r <= 0) continue;
        int cfd = accept4(ls, NULL, NULL, SOCK_CLOEXEC);
        if (cfd < 0) continue;
        if (!check_peer_uid(cfd)) {
            close(cfd);
            continue;
        }
        pthread_mutex_lock(&g_input_mu);
        if (g_input_client >= 0) close(g_input_client);
        g_input_client = cfd;
        pthread_mutex_unlock(&g_input_mu);
        fprintf(stderr, "rootspace-linux-display: guest input bridge connected\n");
    }
    pthread_mutex_lock(&g_input_mu);
    if (g_input_client >= 0) {
        close(g_input_client);
        g_input_client = -1;
    }
    pthread_mutex_unlock(&g_input_mu);
    close(ls);
    unlink(path);
    return NULL;
}

static bool init_fb(const char *path, uint32_t w, uint32_t h) {
    if (w == 0 || h == 0 || w > ILFB_MAX_WIDTH || h > ILFB_MAX_HEIGHT) return false;
    size_t px_bytes = (size_t)w * (size_t)h * 4u;
    size_t total = ILFB_HEADER_SIZE + px_bytes;
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        perror("open fb");
        return false;
    }
    if (ftruncate(fd, (off_t)total) != 0) {
        perror("ftruncate fb");
        close(fd);
        return false;
    }
    uint8_t *m = (uint8_t *)mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) {
        perror("mmap fb");
        return false;
    }
    struct IlfbHeader *hdr = (struct IlfbHeader *)m;
    hdr->magic = ILFB_MAGIC;
    hdr->version = ILFB_VERSION;
    hdr->width = w;
    hdr->height = h;
    hdr->stride = w * 4u;
    hdr->format = 0u;
    hdr->flags = 0u;
    hdr->dirty_y0 = 0u;
    hdr->dirty_y1 = h;
    /* Fill background with dark slate (#0F172A) RGBA8888 so screen is visibly alive on start */
    uint32_t *px = (uint32_t *)(m + ILFB_HEADER_SIZE);
    const uint32_t bg = 0xFF2A170Fu; /* little-endian R=0F G=17 B=2A A=FF */
    size_t count = (size_t)w * (size_t)h;
    for (size_t i = 0; i < count; ++i) px[i] = bg;
    atomic_store_explicit((_Atomic uint32_t *)&hdr->seq, 2u, memory_order_release);
    g_fb_map = m;
    g_fb_map_size = total;
    return true;
}

static size_t extra_payload_len(uint32_t magic) {
    switch (magic) {
        case ID_KEYBOARD:
        case ID_MOUSE_DEVICE:
        case ID_GAMEPAD_DEV:
            return 184u; /* 188 total - 4 magic */
        case ID_GAMEPAD:
        case ID_MOUSE_REPORT:
            return 28u; /* 32 total */
        case ID_PAD_TOUCH:
            return 20u; /* 24 total */
        case ID_DEVICE_MOTION:
            return 44u; /* 48 total */
        case ID_COMPASS:
            return 76u; /* 80 total */
        default:
            return 16u; /* 20 total */
    }
}

static uint64_t monotonic_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

struct ClientCtx {
    int fd;
    atomic_bool alive;
};

static void *panel_reader_thread(void *arg) {
    struct ClientCtx *ctx = (struct ClientCtx *)arg;
    int fd = ctx->fd;
    while (!g_stop && atomic_load(&ctx->alive)) {
        uint32_t magic = 0;
        if (!read_all(fd, &magic, sizeof(magic))) break;
        size_t rest = extra_payload_len(magic);
        uint8_t buf[192];
        if (rest > sizeof(buf)) {
            if (!skip_bytes(fd, rest)) break;
            continue;
        }
        if (!read_all(fd, buf, rest)) break;

        struct IlInputEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.magic = ILIN_MAGIC;

        if (magic == ID_TOUCH) {
            uint32_t finger, phase;
            float x, y;
            memcpy(&finger, buf + 0, 4);
            memcpy(&phase, buf + 4, 4);
            memcpy(&x, buf + 8, 4);
            memcpy(&y, buf + 12, 4);
            ev.type = ILIN_TOUCH;
            ev.a = finger;
            ev.b = phase;
            ev.x = x;
            ev.y = y;
            forward_input(&ev);
        } else if (magic == ID_POINTER) {
            uint32_t buttons, flags;
            float x, y;
            memcpy(&buttons, buf + 0, 4);
            memcpy(&flags, buf + 4, 4);
            memcpy(&x, buf + 8, 4);
            memcpy(&y, buf + 12, 4);
            ev.type = ILIN_POINTER;
            ev.a = buttons;
            ev.b = flags;
            ev.x = x;
            ev.y = y;
            forward_input(&ev);
        } else if (magic == ID_KEY) {
            uint32_t page, usage, down;
            memcpy(&page, buf + 0, 4);
            memcpy(&usage, buf + 4, 4);
            memcpy(&down, buf + 8, 4);
            ev.type = ILIN_KEY;
            ev.a = page;
            ev.b = usage;
            ev.c = down;
            forward_input(&ev);
        } else if (magic == ID_KEYBOARD_KEY) {
            uint32_t page, usage, down;
            memcpy(&page, buf + 4, 4);
            memcpy(&usage, buf + 8, 4);
            memcpy(&down, buf + 12, 4);
            ev.type = ILIN_KEY;
            ev.a = page;
            ev.b = usage;
            ev.c = down;
            forward_input(&ev);
        } else if (magic == ID_MOUSE_REPORT) {
            uint32_t slot, buttons;
            float dx, dy, wx, wy;
            memcpy(&slot, buf + 0, 4);
            memcpy(&buttons, buf + 4, 4);
            memcpy(&dx, buf + 8, 4);
            memcpy(&dy, buf + 12, 4);
            memcpy(&wx, buf + 16, 4);
            memcpy(&wy, buf + 20, 4);
            ev.type = ILIN_MOUSE;
            ev.a = buttons;
            ev.c = slot;
            ev.x = dx;
            ev.y = dy;
            ev.wx = wx;
            ev.wy = wy;
            forward_input(&ev);
        } else if (magic == ID_WHEEL) {
            float dy, dx;
            memcpy(&dy, buf + 0, 4);
            memcpy(&dx, buf + 4, 4);
            ev.type = ILIN_WHEEL;
            ev.wx = dx;
            ev.wy = dy;
            forward_input(&ev);
        } else if (magic == ID_CLOCK_REPLY) {
            uint32_t reply[4];
            uint64_t now = monotonic_ns();
            reply[0] = ID_CLOCK_REPLY;
            memcpy(&reply[1], &now, sizeof(now));
            reply[3] = 0;
            if (!write_all(fd, reply, sizeof(reply))) break;
        }
        /* Ignore IDNP (no-pictures), IDCU, IDCO, IDTM, device inventories, sensors */
    }
    atomic_store(&ctx->alive, false);
    return NULL;
}

static void serve_panel_client(int fd) {
    /* Enlarge Unix socket send buffer so full 720p/1080p frames avoid repeated stalls. */
    int sndbuf = 4 * 1024 * 1024;
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));

    uint32_t power[4] = { ID_POWER, 1u, g_refresh_hz, 0u };
    if (!write_all(fd, power, sizeof(power))) return;

    struct ClientCtx ctx = { .fd = fd, .alive = true };
    pthread_t rt;
    if (pthread_create(&rt, NULL, panel_reader_thread, &ctx) != 0) return;

    uint32_t last_seq = 0;
    uint64_t last_frame_ns = monotonic_ns();
    uint64_t odd_since_ns = 0;

    struct IlfbHeader *hdr = (struct IlfbHeader *)g_fb_map;
    uint8_t *px_copy = (uint8_t *)malloc((size_t)g_width * (size_t)g_height * 4u);
    bool sent = false; /* a new client needs a whole frame first */
    if (!px_copy) {
        atomic_store(&ctx.alive, false);
        shutdown(fd, SHUT_RDWR);
        pthread_join(rt, NULL);
        return;
    }

    while (!g_stop && atomic_load(&ctx.alive)) {
        uint64_t now_ns = monotonic_ns();
        uint32_t seq1 = atomic_load_explicit((_Atomic uint32_t *)&hdr->seq, memory_order_acquire);
        bool seq_odd = (seq1 & 1u) != 0u;
        bool stuck_odd = false;
        if (seq_odd) {
            if (odd_since_ns == 0) odd_since_ns = now_ns;
            else if ((now_ns - odd_since_ns) > 300000000ull) stuck_odd = true;
        } else {
            odd_since_ns = 0;
        }
        if (seq1 != last_seq && (!seq_odd || stuck_odd) && hdr->magic == ILFB_MAGIC) {
            uint32_t w = hdr->width;
            uint32_t h = hdr->height;
            if (w == g_width && h == g_height) {
                uint32_t dy0 = hdr->dirty_y0;
                uint32_t dy1 = hdr->dirty_y1;
                /* Use producer's dirty row span when no frame was skipped; otherwise send full frame. */
                bool partial = sent && !stuck_odd && (seq1 == last_seq + 2u)
                        && (dy1 > dy0) && (dy1 <= h);
                uint32_t y0 = partial ? dy0 : 0u;
                uint32_t y1 = partial ? dy1 : h;
                size_t row = (size_t)w * 4u;
                size_t bytes = (size_t)(y1 - y0) * row;
                memcpy(px_copy, g_fb_map + ILFB_HEADER_SIZE + (size_t)y0 * row, bytes);
                atomic_thread_fence(memory_order_acquire);
                uint32_t seq2 = atomic_load_explicit((_Atomic uint32_t *)&hdr->seq, memory_order_acquire);
                if (seq2 == seq1) {
                    uint32_t fh[4] = {
                        (y1 - y0 < h) ? ID_ROWS : ID_FRAME,
                        w,
                        h,
                        (y1 - y0 < h) ? (y0 | ((y1 - y0) << 16)) : seq1
                    };
                    if (!write_frame_iov(fd, fh, sizeof(fh), px_copy, bytes)) {
                        break;
                    }
                    sent = true;
                    last_seq = seq1;
                    last_frame_ns = now_ns;
                    odd_since_ns = 0;
                    continue;
                }
                continue;
            }
        }
        bool active = (now_ns - last_frame_ns) < 500000000ull;
        long wait_ms = seq_odd ? 16 : (active ? 50 : 250);
        futex_wait_seq((_Atomic uint32_t *)&hdr->seq, seq1, wait_ms);
    }

    free(px_copy);
    atomic_store(&ctx.alive, false);
    shutdown(fd, SHUT_RDWR);
    pthread_join(rt, NULL);
}

int main(int argc, char **argv) {
    const char *panel_socket = NULL;
    const char *fb_path = NULL;
    const char *audio_socket = NULL, *audio_fifo = NULL;
    const char *input_socket = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--panel-socket") == 0 && i + 1 < argc) {
            panel_socket = argv[++i];
        } else if (strcmp(argv[i], "--fb") == 0 && i + 1 < argc) {
            fb_path = argv[++i];
        } else if (strcmp(argv[i], "--input-socket") == 0 && i + 1 < argc) {
            input_socket = argv[++i];
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            g_width = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            g_height = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--audio-socket") == 0 && i + 1 < argc) {
            audio_socket = argv[++i];
        } else if (strcmp(argv[i], "--audio-fifo") == 0 && i + 1 < argc) {
            audio_fifo = argv[++i];
        } else if (strcmp(argv[i], "--refresh") == 0 && i + 1 < argc) {
            g_refresh_hz = (uint32_t)strtoul(argv[++i], NULL, 10);
        }
    }

    if (!panel_socket || !fb_path || !input_socket) {
        fprintf(stderr, "Usage: %s --panel-socket PATH --fb PATH --input-socket PATH "
                        "[--width W] [--height H] [--refresh HZ]\n", argv[0]);
        return 2;
    }
    if (audio_socket && audio_fifo) audio_relay_start(audio_socket, audio_fifo);

    if (g_refresh_hz == 0 || g_refresh_hz > 240) g_refresh_hz = 60;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    if (!init_fb(fb_path, g_width, g_height)) return 1;

    pthread_t input_th;
    if (pthread_create(&input_th, NULL, input_accept_thread, (void *)input_socket) != 0) {
        perror("pthread_create input");
        return 1;
    }

    int ls = listen_unix(panel_socket);
    if (ls < 0) {
        g_stop = 1;
        pthread_join(input_th, NULL);
        return 1;
    }

    fprintf(stderr, "rootspace-linux-display: ready %ux%u@%uHz on %s\n",
            g_width, g_height, g_refresh_hz, panel_socket);

    while (!g_stop) {
        struct pollfd pfd = { .fd = ls, .events = POLLIN };
        int r = poll(&pfd, 1, 250);
        if (r <= 0) continue;
        int cfd = accept4(ls, NULL, NULL, SOCK_CLOEXEC);
        if (cfd < 0) continue;
        if (!check_peer_uid(cfd)) {
            close(cfd);
            continue;
        }
        fprintf(stderr, "rootspace-linux-display: panel client connected\n");
        serve_panel_client(cfd);
        close(cfd);
        fprintf(stderr, "rootspace-linux-display: panel client disconnected\n");
    }

    close(ls);
    unlink(panel_socket);
    g_stop = 1;
    pthread_join(input_th, NULL);
    if (g_fb_map) munmap(g_fb_map, g_fb_map_size);
    return 0;
}
