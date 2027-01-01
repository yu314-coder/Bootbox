/* line.h - the GPU line between a guest program and the Mac app: a vsock stream per program. SPDX-License-Identifier: MIT
 *
 * The command ring, the data heap and the objects are those of engine/bbgpu/bbgpu_proto.h. There is no shared memory:
 * both ends keep a copy of the ring and heap. The guest sends what it wrote since the last flush, then KICK; the app
 * executes, sends back what a read-back command produced, then STATUS. Nothing waits for an answer except read-backs. */
#ifndef BB_LINE_H
#define BB_LINE_H
#include <stdint.h>
#define BB_LINE_PORT    7002
#define BB_LINE_MAGIC   0x4c474242u   /* "BBGL" */
#define BB_LINE_VERSION 1
#define BB_LINE_RING    (1u << 20)
#define BB_LINE_SHM     (64u << 20)   /* ring + heap + log; only touched pages exist */
/* every message: u32 type, u32 length of the payload in bytes, payload */
enum {
    BB_L_HELLO = 1,   /* magic, version, ring size, shm size */
    BB_L_DATA,        /* offset in the shm, then the bytes */
    BB_L_KICK,        /* new ring head */
    BB_L_WINDOW,      /* window, its top-level window, x, y inside the top-level one */
    BB_L_STACK,       /* (window helper) screen w, h, then per top-level window, bottom first: id, x, y, w, h */
};
enum {
    BB_H_STATUS = 1,  /* fence done, ring tail, error, failing op, 1 = the app shows presented windows itself */
    BB_H_DATA,        /* offset in the shm, then the bytes */
};
#endif
