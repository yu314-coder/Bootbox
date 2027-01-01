/* bbgpu_dev.c - the guest side of the GPU line on the Mac: the command ring and the heap live in this process, and a
 * flush sends what is new over vsock (see line.h). Replaces engine/bbgpu/mesa/bbgpu/bbgpu_dev.c, whose transport is a
 * PCI device's memory; the interface to the driver is the same. SPDX-License-Identifier: MIT */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <linux/vm_sockets.h>
#include "bbgpu_dev.h"
#include "line.h"

/* BBGPU wait profile (diagnostic): touch /dev/bbgpu/prof -> every GL process logs where it waited, every 2 s */
static int prof_on = -1;
static uint64_t prof_ns[8], prof_n[8], prof_t0, prof_kicks;
__thread int bbgpu_wait_reason;
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec; }
static bool prof_enabled(void)
{
   if (prof_on < 0) prof_on = access("/dev/bbgpu/prof", F_OK) == 0;
   return prof_on > 0;
}
static void prof_add(int why, uint64_t ns)
{
   if (!prof_enabled()) return;
   __atomic_add_fetch(&prof_ns[why & 7], ns, __ATOMIC_RELAXED);
   __atomic_add_fetch(&prof_n[why & 7], 1, __ATOMIC_RELAXED);
   uint64_t t = now_ns();
   if (!prof_t0) prof_t0 = t;
   if (t - prof_t0 > 2000000000ull) {
      static const char *nm[8] = { "other", "ring", "heap", "eof", "readback", "present", "finish", "sync" };
      char b[512]; int o = 0;
      for (int i = 0; i < 8; i++) if (prof_n[i]) { o += snprintf(b + o, sizeof b - o, " %s %llux %.1fms", nm[i], (unsigned long long)prof_n[i], prof_ns[i] / 1e6); prof_ns[i] = prof_n[i] = 0; }
      bbgpu_log("bbgpu-prof %.0fms:%s kicks %llu\n", (t - prof_t0) / 1e6, b, (unsigned long long)prof_kicks);
      prof_t0 = t; prof_kicks = 0;
   }
}

static bool null_open(struct bbgpu_dev *d)
{
   uint32_t *r = calloc(1, 4096);
   d->shm_size = 16u << 20;
   d->shm = calloc(1, d->shm_size);
   if (!r || !d->shm)
      return false;
   r[BBGPU_REG_MAGIC / 4] = BBGPU_MAGIC; r[BBGPU_REG_VERSION / 4] = BBGPU_PROTO_VERSION;
   r[BBGPU_REG_STATUS / 4] = BBGPU_STATUS_READY; r[BBGPU_REG_SHM_SIZE / 4] = d->shm_size;
   d->regs = r;
   d->null = true;
   d->bar = d->shm; d->bar_size = d->shm_size; d->ring_size = BBGPU_RING_SIZE; d->slot = -1; d->slot_fd = -1;
   d->r_kick = &r[BBGPU_REG_KICK / 4]; d->r_fence = &r[BBGPU_REG_FENCE_DONE / 4]; d->r_tail = &r[BBGPU_REG_TAIL / 4];
   d->r_error = &r[BBGPU_REG_ERROR / 4]; d->r_errop = &r[BBGPU_REG_ERR_OP / 4]; d->r_reset = &r[BBGPU_REG_RESET / 4];
   d->heap = d->shm + BBGPU_RING_SIZE;
   d->heap_size = d->shm_size - BBGPU_RING_SIZE - BBGPU_LOG_SIZE;
   d->next_id = 1;
   return true;
}


/* ---- the line: one per process ---- */
static void kick(struct bbgpu_dev *d);
static int line = -1;
static pthread_mutex_t rx_lock = PTHREAD_MUTEX_INITIALIZER;
/* heap space handed out since the last flush */
static struct { uint32_t off, len; } fresh[256];
static unsigned nfresh;

static void line_lost(struct bbgpu_dev *d)
{
   if (!*d->r_error)
      *d->r_error = BBGPU_ERR_RING;      /* every wait in the driver ends on this */
}

static bool send_all(struct bbgpu_dev *d, struct iovec *v, int n)
{
   while (n) {
      ssize_t r = writev(line, v, n > 64 ? 64 : n);
      if (r < 0 && errno == EINTR) continue;
      if (r <= 0) { line_lost(d); return false; }
      while (n && (size_t)r >= v->iov_len) { r -= v->iov_len; v++; n--; }
      if (n) { v->iov_base = (char *)v->iov_base + r; v->iov_len -= r; }
   }
   return true;
}

/* Take what the app sent. With wait, until a message came after `seen` (the count read before the caller looked at the
 * state it waits for: a message another thread takes in between must not be waited for again). */
static uint32_t rx_count;
#define RX_COUNT() __atomic_load_n(&rx_count, __ATOMIC_ACQUIRE)
static uint8_t rx[16384];
static uint32_t rx_at, rx_n;
static bool rx_bytes(struct bbgpu_dev *d, void *to, uint32_t n)
{
   uint8_t *p = to;
   while (n) {
      if (rx_at < rx_n) {
         uint32_t k = rx_n - rx_at < n ? rx_n - rx_at : n;
         memcpy(p, rx + rx_at, k); rx_at += k; p += k; n -= k;
         continue;
      }
      bool direct = n >= sizeof rx;
      ssize_t r = recv(line, direct ? p : rx, direct ? n : sizeof rx, 0);
      if (r < 0 && errno == EINTR) continue;
      if (r <= 0) { line_lost(d); return false; }
      if (direct) { p += r; n -= r; } else { rx_at = 0; rx_n = r; }
   }
   return true;
}
static void pump(struct bbgpu_dev *d, bool wait, uint32_t seen)
{
   if (d->null) return;
   if (wait) pthread_mutex_lock(&rx_lock); else if (pthread_mutex_trylock(&rx_lock)) return;
   if (rx_count != seen) wait = false;
   while (!*d->r_error || *d->r_error != BBGPU_ERR_RING) {
      if (rx_at == rx_n) {
         ssize_t r = recv(line, rx, sizeof rx, wait ? 0 : MSG_DONTWAIT);
         if (r < 0 && errno == EINTR) continue;
         if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
         if (r <= 0) { line_lost(d); break; }
         rx_at = 0; rx_n = r;
      }
      uint32_t h[2], off;
      if (!rx_bytes(d, h, 8)) break;
      if (h[0] == BB_H_DATA && h[1] >= 4) {
         if (!rx_bytes(d, &off, 4)) break;
         if (off > d->shm_size || h[1] - 4 > d->shm_size - off) { line_lost(d); break; }
         if (!rx_bytes(d, d->shm + off, h[1] - 4)) break;
      } else {
         uint32_t s[16];
         if (h[1] > sizeof s) { line_lost(d); break; }
         if (!rx_bytes(d, s, h[1])) break;
         if (h[0] == BB_H_STATUS && h[1] >= 20) {
            uint32_t *R = (uint32_t *)d->regs;
            __atomic_store_n(&R[BBGPU_REG_PRESENT / 4], s[4], __ATOMIC_RELAXED);
            *d->r_errop = s[3];
            if (s[2]) *d->r_error = s[2];
            __atomic_store_n(d->r_tail, s[1], __ATOMIC_RELEASE);
            __atomic_store_n(d->r_fence, s[0], __ATOMIC_RELEASE);
         }
      }
      __atomic_add_fetch(&rx_count, 1, __ATOMIC_RELEASE);
      wait = false;
   }
   pthread_mutex_unlock(&rx_lock);
}

static void note_write(struct bbgpu_dev *d, uint32_t off, uint32_t len)
{
   if (nfresh && fresh[nfresh - 1].off + fresh[nfresh - 1].len == off && fresh[nfresh - 1].len) { fresh[nfresh - 1].len += len; return; }
   if (nfresh == 256) kick(d);
   fresh[nfresh].off = off; fresh[nfresh++].len = len;
}
/* the space at off takes pixels from the app: nothing to send (it is the newest piece; the caller holds the lock) */
static void note_read(uint32_t off)
{
   if (!nfresh) return;
   unsigned i = nfresh - 1;
   if (off >= fresh[i].off && off < fresh[i].off + fresh[i].len) fresh[i].len = off - fresh[i].off;
   if (!fresh[i].len) nfresh--;
}

static void kick(struct bbgpu_dev *d)
{
   prof_kicks++;
   if (d->null) {                       /* everything "executes" at once */
      d->kicked = d->head;
      (*d->r_tail) = d->head;
      (*d->r_fence) = d->next_fence;
      nfresh = 0;
      return;
   }
   static struct iovec v[2 * 256 + 8];
   static uint32_t h[256 + 3][3];
   int n = 0, k = 0;
#define PIECE(at, bytes) do { h[k][0] = BB_L_DATA; h[k][1] = 4 + (bytes); h[k][2] = (at); \
      v[n++] = (struct iovec){ h[k++], 12 }; v[n++] = (struct iovec){ d->shm + (at), (bytes) }; } while (0)
   for (unsigned i = 0; i < nfresh; i++)
      PIECE(d->ring_size + fresh[i].off, fresh[i].len);
   nfresh = 0;
   uint32_t at = d->kicked % d->ring_size, len = d->head - d->kicked;
   if (at + len > d->ring_size) { PIECE(at, d->ring_size - at); len -= d->ring_size - at; at = 0; }
   if (len) PIECE(at, len);
   h[k][0] = BB_L_KICK; h[k][1] = 4; h[k][2] = d->head;
   v[n++] = (struct iovec){ h[k++], 12 };
   d->kicked = d->head;
   send_all(d, v, n);
}

bool bbgpu_dev_open(struct bbgpu_dev *d)
{
   memset(d, 0, sizeof *d);
   if (getenv("BBGPU_NULL"))
      return null_open(d);
   struct sockaddr_vm a = { .svm_family = AF_VSOCK, .svm_cid = VMADDR_CID_HOST, .svm_port = BB_LINE_PORT };
   int s = socket(AF_VSOCK, SOCK_STREAM | SOCK_CLOEXEC, 0);
   if (s < 0)
      return false;
   unsigned long long room = 4u << 20;
   setsockopt(s, AF_VSOCK, SO_VM_SOCKETS_BUFFER_MAX_SIZE, &room, sizeof room);
   setsockopt(s, AF_VSOCK, SO_VM_SOCKETS_BUFFER_SIZE, &room, sizeof room);
   uint32_t hello[6] = { BB_L_HELLO, 16, BB_LINE_MAGIC, BB_LINE_VERSION, BB_LINE_RING, BB_LINE_SHM };
   if (connect(s, (struct sockaddr *)&a, sizeof a) || write(s, hello, sizeof hello) != sizeof hello) { close(s); return false; }
   struct pollfd p = { s, POLLIN, 0 };
   uint32_t *r = calloc(1, 4096);
   void *m = mmap(NULL, BB_LINE_SHM, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
   if (!r || m == MAP_FAILED || poll(&p, 1, 5000) != 1) {       /* the app answers at once, or has no renderer */
      free(r); if (m != MAP_FAILED) munmap(m, BB_LINE_SHM); close(s);
      return false;
   }
   line = s; rx_at = rx_n = 0; nfresh = 0;
   d->regs = r; d->shm = d->bar = m; d->shm_size = d->bar_size = BB_LINE_SHM; d->ring_size = BB_LINE_RING;
   d->slot = 0; d->slot_fd = -1; d->mirror = true;
   d->r_kick = &r[BBGPU_REG_KICK / 4]; d->r_fence = &r[BBGPU_REG_FENCE_DONE / 4]; d->r_tail = &r[BBGPU_REG_TAIL / 4];
   d->r_error = &r[BBGPU_REG_ERROR / 4]; d->r_errop = &r[BBGPU_REG_ERR_OP / 4]; d->r_reset = &r[BBGPU_REG_RESET / 4];
   d->heap = d->shm + d->ring_size;
   d->heap_size = d->shm_size - d->ring_size - BBGPU_LOG_SIZE;
   d->next_id = 1;
   pump(d, true, RX_COUNT());
   if (*d->r_error) { bbgpu_dev_close(d); return false; }
   return true;
}

void bbgpu_dev_close(struct bbgpu_dev *d)
{
   if (d->null)
      free(d->shm);
   else {
      if (d->shm) munmap(d->shm, d->shm_size);
      if (line >= 0) close(line);
      line = -1;
   }
   free((void *)d->regs);
   memset(d, 0, sizeof *d);
}

static struct bbgpu_dev *the_dev;
static int the_dev_refs;
static pthread_mutex_t the_dev_lock = PTHREAD_MUTEX_INITIALIZER;

struct bbgpu_dev *bbgpu_dev_get(void)
{
   pthread_mutex_lock(&the_dev_lock);
   if (!the_dev) {
      struct bbgpu_dev *d = calloc(1, sizeof *d);
      if (d && bbgpu_dev_open(d)) {
         pthread_mutexattr_t a;   /* recursive: callers hold it across heap_alloc -> copy -> command */
         pthread_mutexattr_init(&a);
         pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
         pthread_mutex_init(&d->mtx, &a);
         pthread_mutexattr_destroy(&a);
         the_dev = d;
      } else free(d);
   }
   if (the_dev) the_dev_refs++;
   struct bbgpu_dev *r = the_dev;
   pthread_mutex_unlock(&the_dev_lock);
   return r;
}

void bbgpu_dev_put(struct bbgpu_dev *d)
{
   pthread_mutex_lock(&the_dev_lock);
   if (d == the_dev && --the_dev_refs == 0) {
      bbgpu_dev_close(the_dev);
      free(the_dev);
      the_dev = NULL;
   }
   pthread_mutex_unlock(&the_dev_lock);
}

void bbgpu_line_window(uint32_t win, uint32_t top, int x, int y);
/* where an X window is: inside which top-level one (the window helper reports where those are) */
void bbgpu_line_window(uint32_t win, uint32_t top, int x, int y)
{
   struct bbgpu_dev *d = the_dev;
   if (!d || d->null) return;
   uint32_t m[6] = { BB_L_WINDOW, 16, win, top, (uint32_t)x, (uint32_t)y };
   struct iovec v = { m, sizeof m };
   bbgpu_dev_lock(d);
   send_all(d, &v, 1);
   bbgpu_dev_unlock(d);
}

uint32_t bbgpu_new_id(struct bbgpu_dev *d)
{
   bbgpu_dev_lock(d);
   uint32_t id = d->next_id++;
   bbgpu_dev_unlock(d);
   return id;
}
void bbgpu_dev_lock(struct bbgpu_dev *d) { pthread_mutex_lock(&d->mtx); }
void bbgpu_dev_unlock(struct bbgpu_dev *d) { pthread_mutex_unlock(&d->mtx); }
uint32_t bbgpu_dev_error(struct bbgpu_dev *d) { return (*d->r_error); }
const char *bbgpu_dev_log(struct bbgpu_dev *d)
{
   return (const char *)d->shm + d->shm_size - BBGPU_LOG_SIZE + (d->mirror ? BBGPU_SLOT_STATUS_BYTES : 0);
}

bool bbgpu_fence_done(struct bbgpu_dev *d, uint32_t fence)
{
   if ((int32_t)((*d->r_fence) - fence) >= 0) return true;
   pump(d, false, 0);
   return (int32_t)((*d->r_fence) - fence) >= 0;
}

void bbgpu_fence_wait(struct bbgpu_dev *d, uint32_t fence)
{
   if (bbgpu_fence_done(d, fence)) return;
   bbgpu_dev_lock(d);
   if ((int32_t)(d->next_fence - fence) >= 0 && d->kicked != d->head) kick(d);     /* a fence written by bbgpu_dev_fence */
   bbgpu_dev_unlock(d);
   uint64_t t0 = prof_enabled() ? now_ns() : 0;
   for (;;) {
      uint32_t seen = RX_COUNT();
      if (bbgpu_fence_done(d, fence))
         break;
      if ((*d->r_error) == BBGPU_ERR_GL || (*d->r_error) == BBGPU_ERR_RING)
         return;                       /* the renderer stopped: do not hang the app */
      pump(d, true, seen);
   }
   if (t0) prof_add(bbgpu_wait_reason, now_ns() - t0);
}

/* ring space: the renderer's tail must not be lapped */
static void ring_wait(struct bbgpu_dev *d, uint32_t bytes)
{
   if (d->head + bytes - (*d->r_tail) <= d->ring_size - 64)
      return;
   uint64_t t0 = prof_enabled() ? now_ns() : 0;
   for (;;) {
      uint32_t seen = RX_COUNT();
      if (d->head + bytes - (*d->r_tail) <= d->ring_size - 64)
         break;
      if (d->kicked != d->head)
         kick(d);
      if ((*d->r_error) == BBGPU_ERR_GL || (*d->r_error) == BBGPU_ERR_RING)
         return;
      pump(d, !d->null, seen);
   }
   if (t0) prof_add(1, now_ns() - t0);
}

void bbgpu_cmd(struct bbgpu_dev *d, uint32_t op, const uint32_t *payload, uint32_t n)
{
   bbgpu_dev_lock(d);
   uint32_t dw = 2 + n, at = d->head % d->ring_size;
   ring_wait(d, dw * 4 + 8);
   if (at + dw * 4 > d->ring_size) {
      /* a WRAP marker where it fits; with only 4 bytes left the reader wraps by itself (writing 8 bytes
         there would run into the heap) */
      if (at + 8 <= d->ring_size) {
         uint32_t pad[2] = { BBGPU_OP_WRAP, (d->ring_size - at) / 4 };
         memcpy(d->shm + at, pad, 8);
      }
      d->head += d->ring_size - at;
      at = 0;
      ring_wait(d, dw * 4 + 8);
   }
   uint32_t h[2] = { op, dw };
   memcpy(d->shm + at, h, 8);
   if (n)
      memcpy(d->shm + at + 8, payload, n * 4);
   if (op == BBGPU_OP_RES_READ)
      note_read(payload[6]);
   d->head += dw * 4;
   d->stat_cmds++;
   if (d->head - d->kicked > d->ring_size / 4)      /* long frames: let the Mac start on them */
      kick(d);
   bbgpu_dev_unlock(d);
}

static uint32_t dev_fence(struct bbgpu_dev *d, bool do_kick)
{
   bbgpu_dev_lock(d);
   uint32_t id = ++d->next_fence;
   bbgpu_cmd(d, BBGPU_OP_FENCE, &id, 1);
   if (do_kick) kick(d);
   d->last_submitted_fence = id;
   /* chunks allocated since the previous flush are released by this fence */
   for (int i = (int)d->nchunks - 1; i >= 0 && d->chunks[i].fence == 0; i--)
      d->chunks[i].fence = id;
   bbgpu_dev_unlock(d);
   return id;
}

uint32_t bbgpu_dev_flush(struct bbgpu_dev *d) { return dev_fence(d, true); }
uint32_t bbgpu_dev_fence(struct bbgpu_dev *d) { return dev_fence(d, false); }

static void heap_reclaim(struct bbgpu_dev *d)
{
   uint32_t k = 0;
   while (k < d->nchunks && d->chunks[k].fence && bbgpu_fence_done(d, d->chunks[k].fence))
      k++;
   if (k) {
      d->heap_tail = d->chunks[k - 1].end;
      memmove(d->chunks, d->chunks + k, (d->nchunks - k) * sizeof d->chunks[0]);
      d->nchunks -= k;
   }
   if (!d->nchunks)
      d->heap_head = d->heap_tail = 0;
}

uint32_t bbgpu_heap_alloc(struct bbgpu_dev *d, uint32_t size)
{
   bbgpu_dev_lock(d);
   size = (size + 255) & ~255u;
   if (size > d->heap_size / 2) {
      bbgpu_log("bbgpu: transfer of %u bytes exceeds the heap\n", size);
      size = d->heap_size / 2;
   }
   for (;;) {
      heap_reclaim(d);
      uint32_t at = d->heap_head % d->heap_size;
      uint32_t need = size + (at + size > d->heap_size ? d->heap_size - at : 0);   /* skip the wrap gap */
      if (d->heap_head + need - d->heap_tail <= d->heap_size && d->nchunks < 1024) {
         d->heap_head += need;
         d->chunks[d->nchunks].end = d->heap_head;
         d->chunks[d->nchunks].fence = 0;
         d->nchunks++;
         uint32_t off = (d->heap_head - size) % d->heap_size;
         note_write(d, off, size);
         bbgpu_dev_unlock(d);
         return off;
      }
      /* full: everything outstanding must finish first */
      uint32_t f = d->chunks[d->nchunks - 1].fence ? d->last_submitted_fence : bbgpu_dev_flush(d);
      int why = bbgpu_wait_reason; bbgpu_wait_reason = 2;
      bbgpu_fence_wait(d, f);
      bbgpu_wait_reason = why;
      if ((*d->r_error) == BBGPU_ERR_GL || (*d->r_error) == BBGPU_ERR_RING) {
         bbgpu_dev_unlock(d);
         return 0;
      }
   }
}
