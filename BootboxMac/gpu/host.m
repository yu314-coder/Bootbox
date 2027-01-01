/* host.m - the Mac side of the GPU line (line.h). One thread per guest program receives its commands into a copy of the
 * program's ring and heap; one thread owns the OpenGL context and runs the commands of all of them with the renderer of
 * the GPU bridge (engine/bbgpu/bbgpu_render.c); finished frames are IOSurfaces that Core Animation shows without a copy
 * to memory. SPDX-License-Identifier: MIT */
#define BB_MAC_GL_IMPL
#include <GLES3/gl3.h>
#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <OpenGL/OpenGL.h>
#import <OpenGL/CGLIOSurface.h>
#import <IOSurface/IOSurfaceObjC.h>
#import <QuartzCore/QuartzCore.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <poll.h>
#include "bbgpu_proto.h"
#include "bbgpu_render.h"
#include "line.h"
#import "host.h"
void bbr_free_mac(BBRenderer *r);

/* ---- what the renderer needs from its surroundings ---- */
volatile uint32_t bbgpu_host[4];
double bbgpu_now_ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }

void bb_TexStorage2D(GLenum target, GLsizei levels, GLenum ifmt, GLsizei w, GLsizei h)
{
    GLenum f = GL_RGBA, t = GL_UNSIGNED_BYTE;
    switch (ifmt) {
    case GL_R8: f = GL_RED; break;
    case GL_RG8: f = GL_RG; break;
    case GL_RGB565: ifmt = GL_RGBA8; break;          /* this OpenGL takes it for a texture but never draws into it */
    case GL_RGBA16F: t = GL_HALF_FLOAT; break;
    case GL_RGBA32F: t = GL_FLOAT; break;
    case GL_DEPTH_COMPONENT16: f = GL_DEPTH_COMPONENT; t = GL_UNSIGNED_SHORT; break;
    case GL_DEPTH_COMPONENT24: f = GL_DEPTH_COMPONENT; t = GL_UNSIGNED_INT; break;
    case GL_DEPTH_COMPONENT32F: f = GL_DEPTH_COMPONENT; t = GL_FLOAT; break;
    case GL_DEPTH24_STENCIL8: f = GL_DEPTH_STENCIL; t = GL_UNSIGNED_INT_24_8; break;
    }
    for (GLsizei i = 0; i < levels; i++, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1)
        glTexImage2D(target, i, (GLint)ifmt, w, h, 0, f, t, NULL);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, levels - 1);
}

/* GLSL ES 3.00 -> GLSL 4.10: the version line; the rest is common ground (precision words are accepted and ignored) */
void bb_ShaderSource(GLuint sh, GLsizei n, const GLchar *const *src, const GLint *len)
{
    const GLchar *s = src[0]; GLint l = len ? len[0] : (GLint)strlen(s);
    const GLchar *nl = l > 8 && !strncmp(s, "#version", 8) ? memchr(s, '\n', (size_t)l) : NULL;
    GLint skip = nl ? (GLint)(nl - s) : 0;
    const GLchar *v[2] = { "#version 410 core", s + skip }; GLint m[2] = { 17, l - skip };
    glShaderSource(sh, 2, v, m);
}

static CGLContextObj gl;
static NSString *glName = @"";
int bbgpu_gl_context_init(void)
{
    CGLPixelFormatAttribute a[] = { kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core, kCGLPFAAccelerated, kCGLPFAAllowOfflineRenderers, 0 };
    CGLPixelFormatObj pf; GLint n;
    if (CGLChoosePixelFormat(a, &pf, &n) || !pf) return -1;
    CGLError e = CGLCreateContext(pf, NULL, &gl);
    CGLDestroyPixelFormat(pf);
    if (e || CGLSetCurrentContext(gl)) return -1;
    glEnable(GL_PROGRAM_POINT_SIZE);     /* always on in ES */
    glEnable(GL_FRAMEBUFFER_SRGB);       /* ditto: only matters for sRGB targets */
    glName = [NSString stringWithFormat:@"%s, OpenGL %s", glGetString(GL_RENDERER), glGetString(GL_VERSION)];
    return 0;
}

/* Keep the GPU at most three steps behind: a program that never reads back would otherwise queue without end. (With two,
 * every program waited here whenever something else on the Mac kept the GPU busy for a moment.) */
#define BEHIND 3
static GLsync behind[BEHIND];
static void step(void)
{
    if (behind[0]) { glClientWaitSync(behind[0], GL_SYNC_FLUSH_COMMANDS_BIT, 200000000ull); glDeleteSync(behind[0]); }
    memmove(behind, behind + 1, sizeof behind - sizeof *behind);
    behind[BEHIND - 1] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}
int bbgpu_gl_catch_up(void)
{
    static double last;
    double t = bbgpu_now_ms();
    if (t - last < 8) return 0;
    last = t;
    step();
    return 0;
}

/* ---- programs ---- */
typedef struct Client {
    int fd, gone, hello, dirty, helper;
    uint8_t *shm;
    uint32_t head, tail, fence, error, errop;
    BBRenderer *r;
    uint8_t *out; size_t out_n, out_cap;     /* not yet taken by the socket */
    uint64_t draws;
#ifdef DEBUG
    double at, rx; uint64_t in;
#endif
    struct Client *next;
} Client;
static Client *clients;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int state;                            /* 0 not started, 1 ready, 2 no OpenGL */
static uint64_t total_bytes, total_draws, total_read;
static __weak GpuView *theView;
static Client *current;                      /* GL thread: whose commands run */

@interface GpuView ()
- (void)put:(IOSurfaceRef)s window:(uint32_t)w of:(void *)c x:(int)x y:(int)y;
- (void)drop:(uint32_t)w of:(void *)c;
- (void)stack:(NSData *)d;
- (void)window:(uint32_t)w of:(void *)c top:(uint32_t)t x:(int)x y:(int)y;
@end

/* One set of surfaces per presented window */
typedef struct Win {
    void *client; uint32_t win, w, h;
    IOSurfaceRef s[3]; GLuint tex[3], fbo[3]; int at;
    _Atomic int waiting;                     /* frames the view has not taken yet */
    struct Win *next;
} Win;
static Win *wins;

static void win_surfaces_free(Win *w)
{
    for (int i = 0; i < 3; i++) if (w->s[i]) { glDeleteFramebuffers(1, &w->fbo[i]); glDeleteTextures(1, &w->tex[i]); CFRelease(w->s[i]); w->s[i] = NULL; }
}
static Win *win_get(void *c, uint32_t id)
{
    for (Win *w = wins; w; w = w->next) if (w->client == c && w->win == id) return w;
    return NULL;
}

int bbgpu_present_ready(void)
{
    for (Win *w = wins; w; w = w->next) if (w->client == current && w->waiting > 0) return 0;
    return 1;
}

void bbgpu_present_frame(uint32_t id, uint32_t sx, uint32_t sy, uint32_t w, uint32_t h, int32_t dx, int32_t dy)
{
    Win *p = win_get(current, id);
    if (!p) { p = calloc(1, sizeof *p); p->client = current; p->win = id; p->next = wins; wins = p; }
    if (p->w != w || p->h != h) { win_surfaces_free(p); p->w = w; p->h = h; }
    int i = p->at;
    for (int k = 1; k <= 3; k++) { i = (p->at + k) % 3; if (!p->s[i] || !IOSurfaceIsInUse(p->s[i])) break; }
    p->at = i;
    GLint read = 0; glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    if (!p->s[i]) {
        NSDictionary *d = [NSDictionary dictionaryWithObjectsAndKeys:@(w), IOSurfacePropertyKeyWidth, @(h), IOSurfacePropertyKeyHeight,
                            @4, IOSurfacePropertyKeyBytesPerElement, @((uint32_t)'BGRA'), IOSurfacePropertyKeyPixelFormat, nil];
        p->s[i] = (IOSurfaceRef)CFBridgingRetain([[IOSurface alloc] initWithProperties:d]);
        if (!p->s[i]) return;
        IOSurfaceSetValue(p->s[i], CFSTR("IOSurfaceColorSpace"), kCGColorSpaceSRGB);
        GLint old = 0; glActiveTexture(GL_TEXTURE0 + 17); glGetIntegerv(GL_TEXTURE_BINDING_RECTANGLE, &old);
        glGenTextures(1, &p->tex[i]); glBindTexture(GL_TEXTURE_RECTANGLE, p->tex[i]);
        CGLTexImageIOSurface2D(gl, GL_TEXTURE_RECTANGLE, GL_RGBA8, (GLsizei)w, (GLsizei)h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, p->s[i], 0);
        glBindTexture(GL_TEXTURE_RECTANGLE, (GLuint)old); glActiveTexture(GL_TEXTURE0);
        glGenFramebuffers(1, &p->fbo[i]); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, p->fbo[i]);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, p->tex[i], 0);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, p->fbo[i]);
    /* rows run downwards in both: no flip. The frame is opaque whatever the program left in its alpha. */
    glBlitFramebuffer((GLint)sx, (GLint)sy, (GLint)(sx + w), (GLint)(sy + h), 0, 0, (GLint)w, (GLint)h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    GLboolean m[4]; GLfloat c[4]; glGetBooleanv(GL_COLOR_WRITEMASK, m); glGetFloatv(GL_COLOR_CLEAR_VALUE, c);
    glColorMask(0, 0, 0, 1); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); glColorMask(m[0], m[1], m[2], m[3]); glClearColor(c[0], c[1], c[2], c[3]);
    step();
    glFlush();
    p->waiting++;
    IOSurfaceRef s = (IOSurfaceRef)CFRetain(p->s[i]); void *cl = current;
    dispatch_async(dispatch_get_main_queue(), ^{ p->waiting--; [theView put:s window:id of:cl x:dx y:dy]; CFRelease(s); });
}

void bbgpu_present_remove(uint32_t id)
{
    void *c = current;
    for (Win *w = wins; w; w = w->next) if (w->client == c && (!id || w->win == id)) { win_surfaces_free(w); w->w = w->h = 0; }
    dispatch_async(dispatch_get_main_queue(), ^{ [theView drop:id of:c]; });
}

/* the GL thread never waits for a program that does not read */
static void out_flush(Client *c)
{
    size_t at = 0;
    while (at < c->out_n) {
        ssize_t n = send(c->fd, c->out + at, c->out_n - at, MSG_DONTWAIT);
        if (n <= 0) { if (n < 0 && errno != EAGAIN && errno != EINTR && errno != ENOBUFS) at = c->out_n; break; }
        at += (size_t)n;
    }
    if (at) { memmove(c->out, c->out + at, c->out_n - at); c->out_n -= at; }
}
static void out_add(Client *c, const void *p, size_t n)
{
    if (c->out_n + n > c->out_cap) { c->out_cap = (c->out_n + n) * 2; c->out = realloc(c->out, c->out_cap); }
    memcpy(c->out + c->out_n, p, n); c->out_n += n;
}
static void send_status(Client *c)
{
    uint32_t m[7] = { BB_H_STATUS, 20, c->fence, c->tail, c->error, c->errop, 1 };
    /* an unsent status is replaced, not followed by the next one */
    if (c->out_n >= 28 && ((uint32_t *)(c->out + c->out_n - 28))[0] == BB_H_STATUS && ((uint32_t *)(c->out + c->out_n - 28))[1] == 20 && c->out_n > 28) c->out_n -= 28;
    out_add(c, m, sizeof m); out_flush(c);
}

/* run up to `head`, answering each read-back as soon as its pixels are there */
static void run(Client *c, uint32_t head)
{
    while (c->tail != head) {
        uint32_t stop = head, off = 0, len = 0, t = c->tail;
        while (t != head) {
            uint32_t at = t % BB_LINE_RING;
            if (at + 8 > BB_LINE_RING) { t += BB_LINE_RING - at; continue; }
            const uint32_t *w = (const uint32_t *)(c->shm + at);
            uint32_t dw = w[1];
            if (w[0] == BBGPU_OP_WRAP) { t += BB_LINE_RING - at; continue; }
            if (dw < 2 || at + dw * 4 > BB_LINE_RING) break;
            t += dw * 4;
            if (w[0] == BBGPU_OP_RES_READ && dw >= 10) { off = w[8]; len = w[9] * w[7]; stop = t; break; }
        }
        for (;;) {
            uint32_t op = 0, e = bbr_execute(c->r, &c->tail, stop, &c->fence, &op);
            if (e && !c->error) {
                c->error = e; c->errop = op;
                uint32_t h[3] = { BB_H_DATA, 4 + 4096, BB_LINE_SHM - BBGPU_LOG_SIZE + BBGPU_SLOT_STATUS_BYTES };
                out_add(c, h, 12); out_add(c, c->shm + h[2], 4096);
                NSLog(@"GPU: command %u failed with %u: %.600s", op, e, bbr_log(c->r));
            }
            if (e == BBGPU_ERR_RING) { c->tail = head; break; }
            if (!e) break;
        }
        if (len && (uint64_t)off + len <= BB_LINE_SHM - BB_LINE_RING) {
            uint32_t h[3] = { BB_H_DATA, 4 + len, BB_LINE_RING + off };
            out_add(c, h, 12); out_add(c, c->shm + h[2], len); total_read += len;
        }
        if (c->tail != head && !len) break;
    }
    send_status(c);
}

static void *gl_thread(void *x)
{
    pthread_setname_np("Bootbox GPU"); pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    int ok = bbgpu_gl_context_init() == 0;
    pthread_mutex_lock(&lock); state = ok ? 1 : 2; pthread_cond_broadcast(&cond); pthread_mutex_unlock(&lock);
    if (!ok) return NULL;

    Client *bound = NULL;
    for (;;) @autoreleasepool {
        pthread_mutex_lock(&lock);
        Client *w = NULL; int later = 0;
        for (Client *c = clients; c; c = c->next) {
            if (c->gone == 1 || c->dirty) { w = c; break; }
            if (c->out_n || (c->r && bbr_present_pending(c->r))) later = 1;
        }
        if (!w) {
            if (!later) { pthread_cond_wait(&cond, &lock); pthread_mutex_unlock(&lock); continue; }
            struct timespec ts = { 0, 2000000 };
            pthread_cond_timedwait_relative_np(&cond, &lock, &ts);
            int work = 0; for (Client *c = clients; c; c = c->next) work |= c->gone == 1 || c->dirty;
            Client *list[256]; int n = 0;
            if (!work) for (Client *c = clients; c && n < 256; c = c->next) if (c->out_n || (c->r && bbr_present_pending(c->r))) list[n++] = c;
            pthread_mutex_unlock(&lock);
            for (int i = 0; i < n; i++) {
                if (list[i]->out_n) out_flush(list[i]);
                if (list[i]->r && bbr_present_pending(list[i]->r)) { current = list[i]; if (!bbgpu_present_ready()) continue; if (bound != current) { bbr_activate(current->r); bound = current; } bbr_present_retry(current->r); }
            }
            continue;
        }
        /* the next round starts with somebody else */
        if (w->next) { Client **p = &clients; while (*p != w) p = &(*p)->next; *p = w->next; while (*p) p = &(*p)->next; *p = w; w->next = NULL; }
        int gone = w->gone == 1; uint32_t head = w->head; w->dirty = 0;
        if (gone) { Client **p = &clients; while (*p != w) p = &(*p)->next; *p = w->next; }
        pthread_mutex_unlock(&lock);
        current = w;
        if (gone) {
            if (w->r) {
                if (bound != w) bbr_activate(w->r);
                total_draws += bbr_draws(w->r) - w->draws;
                bbr_reset(w->r); bbgpu_present_remove(0); bound = NULL;
                for (Win **p = &wins; *p; ) { Win *d = *p; if (d->client != w) { p = &d->next; continue; } *p = d->next; dispatch_async(dispatch_get_main_queue(), ^{ free(d); }); }
                bbr_free_mac(w->r);
            }
            if (w->shm) munmap(w->shm, BB_LINE_SHM);
            close(w->fd); free(w->out); free(w);
            continue;
        }
        if (!w->r) w->r = bbr_create(w->shm, BB_LINE_SHM, BB_LINE_RING), bound = NULL;
        if (bound != w) { bbr_activate(w->r); bound = w; }
#ifdef DEBUG
        static int trace = -1; if (trace < 0) trace = getenv("BOOTBOX_GPU_TRACE") != NULL;
        uint32_t t0 = w->tail; double a = bbgpu_now_ms(); uint64_t k0 = total_read;
        run(w, head);
        if (trace) fprintf(stderr, "T %.1f c%d cmds %u ran %.2f ms, waited %.2f, read %llu, in %llu, recv %.1f ms\n", a, w->fd, head - t0, bbgpu_now_ms() - a, a - w->at, total_read - k0, w->in, w->rx);
        w->in = 0; w->rx = 0;
#else
        run(w, head);
#endif
        uint64_t d = bbr_draws(w->r); total_draws += d - w->draws; w->draws = d;
    }
    return NULL;
}

static int get(int fd, void *p, size_t n)
{
    uint8_t *b = p;
    while (n) { ssize_t r = recv(fd, b, n, 0); if (r < 0 && errno == EINTR) continue; if (r <= 0) return 0; b += r; n -= (size_t)r; }
    return 1;
}
static void wake(Client *c, int gone, uint32_t head)
{
    pthread_mutex_lock(&lock);
    if (gone) c->gone = 1; else {
        c->head = head; c->dirty = 1;
#ifdef DEBUG
        c->at = bbgpu_now_ms();
#endif
    }
    pthread_cond_signal(&cond); pthread_mutex_unlock(&lock);
}
static void *reader(void *x)
{
    Client *c = x; uint32_t h[2], a[4];
    pthread_setname_np("Bootbox GPU line"); pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    while (get(c->fd, h, 8)) {
        total_bytes += h[1];
        if (h[0] == BB_L_HELLO && h[1] == 16 && !c->hello) {
            if (!get(c->fd, a, 16) || a[0] != BB_LINE_MAGIC || a[1] != BB_LINE_VERSION) break;
            c->helper = !a[3]; c->hello = 1;
            if (!c->helper && (a[2] != BB_LINE_RING || a[3] != BB_LINE_SHM)) break;
            if (!c->helper) { c->shm = mmap(NULL, BB_LINE_SHM, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0); if (c->shm == MAP_FAILED) { c->shm = NULL; break; } }
            uint32_t m[7] = { BB_H_STATUS, 20, 0, 0, 0, 0, 1 };
            if (send(c->fd, m, sizeof m, 0) != sizeof m) break;
        } else if (h[0] == BB_L_DATA && h[1] >= 4 && c->shm) {
            if (!get(c->fd, a, 4)) break;
            uint32_t n = h[1] - 4;
#ifdef DEBUG
            double t = bbgpu_now_ms();
#endif
            if (a[0] > BB_LINE_SHM || n > BB_LINE_SHM - a[0] || !get(c->fd, c->shm + a[0], n)) break;
#ifdef DEBUG
            c->in += n; c->rx += bbgpu_now_ms() - t;
#endif
        } else if (h[0] == BB_L_KICK && h[1] == 4 && c->shm) {
            if (!get(c->fd, a, 4)) break;
            wake(c, 0, a[0]);
        } else if (h[0] == BB_L_WINDOW && h[1] == 16) {
            if (!get(c->fd, a, 16)) break;
            uint32_t w = a[0], t = a[1]; int px = (int)a[2], py = (int)a[3];
            dispatch_async(dispatch_get_main_queue(), ^{ [theView window:w of:c top:t x:px y:py]; });
        } else if (h[0] == BB_L_STACK && h[1] <= 8 + 20 * 1024 && h[1] >= 8) {
            NSMutableData *d = [NSMutableData dataWithLength:h[1]];
            if (!get(c->fd, d.mutableBytes, h[1])) break;
            dispatch_async(dispatch_get_main_queue(), ^{ [theView stack:d]; });
        } else break;
    }
    if (c->helper) dispatch_async(dispatch_get_main_queue(), ^{ [theView stack:nil]; });
    wake(c, 1, 0);
    return NULL;
}

BOOL gpu_start(void)
{
    pthread_mutex_lock(&lock);
    if (!state) {
        pthread_t t; state = -1; pthread_create(&t, NULL, gl_thread, NULL); pthread_detach(t);
    }
    while (state == -1) pthread_cond_wait(&cond, &lock);
    BOOL ok = state == 1;
    pthread_mutex_unlock(&lock);
    return ok;
}

void gpu_accept(int fd)
{
    int fl = fcntl(fd, F_GETFL); fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    int on = 1, z = 4 << 20; setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &z, sizeof z); setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &z, sizeof z);
    Client *c = calloc(1, sizeof *c); c->fd = fd;
    pthread_mutex_lock(&lock); c->next = clients; clients = c; pthread_mutex_unlock(&lock);
    pthread_t t; if (pthread_create(&t, NULL, reader, c)) wake(c, 1, 0); else pthread_detach(t);
}

void gpu_reset(void)
{
    pthread_mutex_lock(&lock);
    for (Client *c = clients; c; c = c->next) shutdown(c->fd, SHUT_RDWR);
    pthread_mutex_unlock(&lock);
}
NSString *gpu_name(void) { return glName; }
void gpu_stats(uint32_t *n, uint64_t *draws, uint64_t *bytes)
{
    *n = 0; pthread_mutex_lock(&lock); for (Client *c = clients; c; c = c->next) *n += !c->helper; pthread_mutex_unlock(&lock);
    *draws = total_draws; *bytes = total_bytes;
}

/* ---- showing ---- */
@interface GpuWindow : NSObject
@property CALayer *layer;
@property (nonatomic) void *client; @property uint32_t win, top; @property int x, y, dx, dy, w, h; @property BOOL placed;
@end
@implementation GpuWindow
@end

/* What is known of the guest's windows outlives a view: SwiftUI may replace it at any time. */
static NSMutableArray<GpuWindow *> *_list;
static NSData *_stack;
@implementation GpuView
- (instancetype)initWithFrame:(NSRect)f { if ((self = [super initWithFrame:f])) { self.wantsLayer = YES; self.layer.masksToBounds = YES; } return self; }
- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    if (!self.window) return;
    theView = self;
    for (GpuWindow *g in _list) [self.layer addSublayer:g.layer];
    [self place];
}
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)p { return nil; }
- (void)layout { [super layout]; [self place]; }
- (void)setTurn:(int)t { _turn = t; [self place]; }
- (GpuWindow *)find:(uint32_t)w of:(void *)c { for (GpuWindow *g in _list) if (g.win == w && g.client == c) return g; return nil; }
- (GpuWindow *)make:(uint32_t)w of:(void *)c
{
    GpuWindow *g = [self find:w of:c];
    if (g) return g;
    if (!_list) _list = [NSMutableArray new];
    g = [GpuWindow new]; g.win = w; g.client = c; g.layer = [CALayer layer]; g.layer.opaque = YES; g.layer.contentsGravity = kCAGravityResize;
    g.layer.minificationFilter = kCAFilterTrilinear; g.layer.magnificationFilter = kCAFilterLinear; g.layer.hidden = YES;
    [_list addObject:g]; [self.layer addSublayer:g.layer];
    return g;
}
- (void)put:(IOSurfaceRef)s window:(uint32_t)w of:(void *)c x:(int)x y:(int)y
{
    GpuWindow *g = [self make:w of:c]; int nw = (int)IOSurfaceGetWidth(s), nh = (int)IOSurfaceGetHeight(s);
    [CATransaction begin]; [CATransaction setDisableActions:YES];
    g.layer.contents = (__bridge id)s;
    _frames++;
    if (nw != g.w || nh != g.h || x != g.dx || y != g.dy || g.layer.hidden) {
        g.w = nw; g.h = nh; g.dx = x; g.dy = y;
        if (w & BBGPU_WIN_OPAQUE) { _screenSize = NSMakeSize(nw, nh); if (self.onScreenSize) self.onScreenSize(_screenSize); }
        [self place];
    }
    [CATransaction commit];
}
- (void)drop:(uint32_t)w of:(void *)c
{
    for (GpuWindow *g in [_list copy]) if (g.client == c && (!w || g.win == w)) { [g.layer removeFromSuperlayer]; [_list removeObject:g]; }
}
- (void)window:(uint32_t)w of:(void *)c top:(uint32_t)t x:(int)x y:(int)y
{
    GpuWindow *g = [self make:w of:c];
    if (g.placed && g.top == t && g.x == x && g.y == y) return;
    g.top = t; g.x = x; g.y = y; g.placed = YES; [self place];
}
- (void)stack:(NSData *)d { _stack = d; [self place]; }

/* Every window's place, without what lies over it */
- (void)place
{
    [CATransaction begin]; [CATransaction setDisableActions:YES];
    const uint32_t *m = _stack.bytes; NSUInteger n = _stack.length >= 8 ? (_stack.length - 8) / 20 : 0;
    NSSize v = self.bounds.size;
    for (GpuWindow *g in _list) {
        if (g.win & BBGPU_WIN_OPAQUE) {
            /* Android's screen: all of the view, in its own proportions. Android draws its panel's way round; the
             * picture is turned here. */
            BOOL side = self.turn & 1; double w = side ? g.h : g.w, h = side ? g.w : g.h, k = w && h ? MIN(v.width / w, v.height / h) : 0;
            g.layer.transform = CATransform3DIdentity;
            g.layer.bounds = CGRectMake(0, 0, g.w * k, g.h * k); g.layer.position = CGPointMake(v.width / 2, v.height / 2);
            g.layer.transform = CATransform3DMakeRotation(-self.turn * M_PI_2, 0, 0, 1);
            g.layer.hidden = !g.w; g.layer.mask = nil;
            continue;
        }
        NSUInteger at = n;
        for (NSUInteger i = 0; i < n; i++) if (m[2 + 5 * i] == g.top) at = i;
        if (at == n || !g.placed || !g.w || !m[0] || !m[1]) { g.layer.hidden = YES; continue; }
        const uint32_t *t = m + 2 + 5 * at;
        /* the guest's screen fills the view in its proportions */
        double k = MIN(v.width / m[0], v.height / m[1]), ox = (v.width - m[0] * k) / 2, oy = (v.height - m[1] * k) / 2;
        CGRect r = CGRectMake((int)t[1] + g.x, (int)t[2] + g.y, g.w, g.h);
        g.layer.frame = CGRectMake(ox + r.origin.x * k, oy + r.origin.y * k, r.size.width * k, r.size.height * k);
        g.layer.hidden = NO;
        NSMutableArray<NSValue *> *free = [NSMutableArray arrayWithObject:[NSValue valueWithRect:CGRectIntersection(r, CGRectMake((int)t[1], (int)t[2], t[3], t[4]))]];
        BOOL cut = NO;
        for (NSUInteger i = at + 1; i < n; i++) {
            const uint32_t *o = m + 2 + 5 * i; CGRect q = CGRectMake((int)o[1], (int)o[2], o[3], o[4]);
            if (!CGRectIntersectsRect(q, r)) continue;
            cut = YES;
            NSMutableArray *next = [NSMutableArray new];
            for (NSValue *x in free) {
                CGRect a = x.rectValue, b = CGRectIntersection(a, q);
                if (CGRectIsEmpty(b)) { [next addObject:x]; continue; }
                CGRect p[4] = { { a.origin, { a.size.width, CGRectGetMinY(b) - CGRectGetMinY(a) } },
                                { { a.origin.x, CGRectGetMaxY(b) }, { a.size.width, CGRectGetMaxY(a) - CGRectGetMaxY(b) } },
                                { { a.origin.x, b.origin.y }, { CGRectGetMinX(b) - CGRectGetMinX(a), b.size.height } },
                                { { CGRectGetMaxX(b), b.origin.y }, { CGRectGetMaxX(a) - CGRectGetMaxX(b), b.size.height } } };
                for (int j = 0; j < 4; j++) if (p[j].size.width > 0 && p[j].size.height > 0) [next addObject:[NSValue valueWithRect:p[j]]];
            }
            free = next;
        }
        if (!cut) { g.layer.mask = nil; continue; }
        CAShapeLayer *mask = [CAShapeLayer layer]; CGMutablePathRef path = CGPathCreateMutable();
        for (NSValue *x in free) { CGRect a = x.rectValue; CGPathAddRect(path, NULL, CGRectMake((a.origin.x - r.origin.x) * k, (a.origin.y - r.origin.y) * k, a.size.width * k, a.size.height * k)); }
        mask.path = path; CGPathRelease(path); g.layer.mask = mask;
    }
    [CATransaction commit];
}
@end
