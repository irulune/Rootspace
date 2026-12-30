// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * Shared framebuffer and input wire protocol between Android's liblinuxdisplay.so
 * and the guest-side rootspace-linux-bridge running inside an Arch Linux ARM rootfs.
 *
 * The host binds <home>/run into the guest at /run/rootspace, exposing:
 *   - /run/rootspace/fb0.raw     mmap'd RGBA8888 framebuffer with IlfbHeader
 *   - /run/rootspace/input.sock  Unix stream socket carrying fixed-size IlInputEvent records
 */
#pragma once

#include <stdint.h>

#define ILFB_MAGIC 0x42464C49u /* 'ILFB' little-endian */
#define ILFB_VERSION 1u
#define ILFB_MAX_WIDTH 4096u
#define ILFB_MAX_HEIGHT 4096u
#define ILFB_HEADER_SIZE 64u

struct IlfbHeader {
    uint32_t magic;      /* ILFB_MAGIC */
    uint32_t version;    /* ILFB_VERSION */
    uint32_t width;      /* pixels */
    uint32_t height;     /* pixels */
    uint32_t stride;     /* bytes per row (width * 4) */
    uint32_t seq;        /* even = complete frame, odd = write in progress */
    uint32_t format;     /* 0 = RGBA8888 */
    uint32_t flags;      /* bit 0 = console active, bit 1 = X11/Wayland active */
    uint32_t dirty_y0;   /* first modified row (inclusive) */
    uint32_t dirty_y1;   /* last modified row (exclusive; 0 = full frame) */
    uint8_t reserved[24];
};

_Static_assert(sizeof(struct IlfbHeader) == ILFB_HEADER_SIZE, "IlfbHeader must be 64 bytes");

#define ILIN_MAGIC 0x4E494C49u /* 'ILIN' little-endian */

enum IlInputType {
    ILIN_KEY = 1,      /* page, usage (HID), down (0/1) */
    ILIN_TOUCH = 2,    /* finger, phase (0 down, 1 move, 2 up, 3 cancel), x/y normalized 0..1 */
    ILIN_POINTER = 3,  /* buttons mask, flags (bit 0 = abs 0..1), x, y */
    ILIN_MOUSE = 4,    /* buttons mask, dx, dy, wheel_x, wheel_y */
    ILIN_WHEEL = 5,    /* dx, dy */
};

struct IlInputEvent {
    uint32_t magic;   /* ILIN_MAGIC */
    uint32_t type;    /* enum IlInputType */
    uint32_t a;       /* key: page; touch: finger; pointer/mouse: buttons */
    uint32_t b;       /* key: usage; touch: phase; pointer: flags */
    uint32_t c;       /* key: down; mouse: slot */
    float x;          /* touch/pointer x or mouse dx */
    float y;          /* touch/pointer y or mouse dy */
    float wx;         /* scroll x */
    float wy;         /* scroll y */
    uint32_t pad;
};

_Static_assert(sizeof(struct IlInputEvent) == 40u, "IlInputEvent must be 40 bytes");
