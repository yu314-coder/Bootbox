/* bbgpu_render.c - Bootbox GPU bridge renderer: executes protocol v1 commands on OpenGL ES 3.0, using only
 * what WebGL2 provides (the engine runs it on WebGL2; native tests run it on Mesa GLES 3.0).
 * The caller owns the GL context (current on the calling thread). SPDX-License-Identifier: MIT */
#include <GLES3/gl3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bbgpu_proto.h"
#include "bbgpu_render.h"

enum { K_NONE, K_BUFFER, K_TEXTURE, K_RENDERBUF, K_SHADER, K_PROGRAM };
/* a texture shared between clients: one GL texture, several clients' objects (the GL context is shared) */
typedef struct Shared { uint32_t key, refs; GLuint gl; uint32_t fmt, w, h; struct Shared *next; } Shared;
static Shared *shared_list;

typedef struct {
    uint8_t kind, fmt;
    Shared *shared;                /* textures: exported/imported (the GL name belongs to the Shared) */
    GLuint gl;
    GLuint gl_index;               /* buffers: twin bound only as ELEMENT_ARRAY_BUFFER (WebGL: an index
                                      buffer can never be used for other data, nor the other way round) */
    uint8_t *shadow;               /* buffers: host copy, fills the index twin */
    uint32_t w, h, levels, bind;
    GLint loc_vc, loc_fc, loc_flip; /* programs: uniform arrays, y flip */
    GLint *loc_sw;                 /* programs: sampler swizzles bb_w<unit> (16) */
    char *src; uint32_t src_len, stage;   /* shaders: GLSL source (kept for snapshots) */
    char *vsrc, *fsrc;             /* programs: the linked sources (shaders may be deleted after linking) */
} Obj;

typedef struct { uint32_t buffer, offset, size, type, normalized, integer, divisor; } VElem;
typedef struct { uint32_t res, stride, offset; } VBuf;

struct BBRenderer {
    uint8_t *shm, *heap;
    uint32_t shm_size, heap_size;
    Obj *obj; uint32_t nobj;
    GLuint fbo, read_fbo, draw_fbo, vao, sampler[16];
    uint32_t program;
    float vc[256][4], fc[256][4]; uint32_t vc_n, fc_n; int uniforms_dirty;
    VElem ve[16]; uint32_t nve;
    VBuf vb[16]; uint32_t nvb;
    uint32_t ib_res, ib_size, ib_off;
    uint32_t fb_w, fb_h;
    int flip, front_ccw;
    char log[BBGPU_LOG_SIZE];
    uint64_t draws;
    struct { uint32_t win, w, h; int32_t dx, dy; GLuint tex; uint32_t tw, th; } pend;   /* held-back present */
    double last_present_ms;
    uint32_t ring_size;
    /* several clients share one GL context: the fixed-function state each one set is kept (as the command
       payloads) and replayed when the GPU thread switches to it (bbr_activate) */
    uint32_t st[5][20]; uint8_t st_n[5];
    uint32_t tex[16][8]; uint32_t tex_used;
    uint32_t wins[8];               /* windows this client presented (removed from the viewer on reset) */
    int sw_dirty;                   /* sampler swizzles must be (re)set before the next draw */
    uint32_t fbp[10], fbp_n;        /* last SET_FRAMEBUFFER (snapshots) */
};
enum { ST_VIEWPORT, ST_SCISSOR, ST_BLEND, ST_DS, ST_RASTER };

static uint32_t U(const uint32_t *p, int i) { return p[i]; }
static float F(const uint32_t *p, int i) { float f; memcpy(&f, &p[i], 4); return f; }

int bbgpu_gl_catch_up(void);   /* backend: bound the host GL backlog; BBGPU_ERR_GL when the context is gone */
static void logf_(BBRenderer *r, const char *fmt, const char *a, const char *b)
{
    size_t n = strlen(r->log);
    if (n + 512 < sizeof r->log) snprintf(r->log + n, sizeof r->log - n, fmt, a, b);
    if (r->heap_size > BBGPU_LOG_SIZE)   /* after the status words (slots); the legacy layout has none, harmless */
        memcpy(r->heap + r->heap_size - BBGPU_LOG_SIZE + BBGPU_SLOT_STATUS_BYTES, r->log, sizeof r->log - BBGPU_SLOT_STATUS_BYTES);
}

static Obj *obj_get(BBRenderer *r, uint32_t id, int create)
{
    if (id == 0 || id >= (1u << 20)) return NULL;
    if (id >= r->nobj) {
        if (!create) return NULL;
        uint32_t n = r->nobj ? r->nobj : 256;
        while (n <= id) n *= 2;
        r->obj = realloc(r->obj, n * sizeof(Obj));
        memset(r->obj + r->nobj, 0, (n - r->nobj) * sizeof(Obj));
        r->nobj = n;
    }
    return &r->obj[id];
}
static Obj *obj_kind(BBRenderer *r, uint32_t id, int kind) { Obj *o = obj_get(r, id, 0); return o && o->kind == kind ? o : NULL; }

/* ---- formats: internal format, upload format, type, bytes/pixel, needs RB swap (BGRA has no WebGL2 format) ---- */
typedef struct { GLenum ifmt, fmt, type; uint8_t bpp, swap_rb, depth; } FmtInfo;
static const FmtInfo fmt_info[BBGPU_FMT_COUNT] = {
    [BBGPU_FMT_RGBA8]   = { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 0, 0 },
    [BBGPU_FMT_BGRA8]   = { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 1, 0 },
    [BBGPU_FMT_RGBX8]   = { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 0, 0 },
    [BBGPU_FMT_BGRX8]   = { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 1, 0 },
    [BBGPU_FMT_R8]      = { GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1, 0, 0 },
    [BBGPU_FMT_RG8]     = { GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2, 0, 0 },
    [BBGPU_FMT_A8]      = { GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1, 0, 0 },   /* guest swizzles .r -> .a in GLSL */
    [BBGPU_FMT_RGB565]  = { GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 2, 0, 0 },
    [BBGPU_FMT_RGBA16F] = { GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8, 0, 0 },
    [BBGPU_FMT_RGBA32F] = { GL_RGBA32F, GL_RGBA, GL_FLOAT, 16, 0, 0 },
    [BBGPU_FMT_Z16]     = { GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, 2, 0, 1 },
    [BBGPU_FMT_Z24X8]   = { GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, 4, 0, 1 },
    [BBGPU_FMT_Z24S8]   = { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, 4, 0, 2 },
    [BBGPU_FMT_Z32F]    = { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, 4, 0, 1 },
    [BBGPU_FMT_SRGBA8]  = { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 0, 0 },
    [BBGPU_FMT_SBGRA8]  = { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 1, 0 },
};

static void swap_rb(uint8_t *p, uint32_t w, uint32_t h, uint32_t stride)
{
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *q = p + (size_t)y * stride;
        for (uint32_t x = 0; x < w; x++, q += 4) { uint8_t t = q[0]; q[0] = q[2]; q[2] = t; }
    }
}

/* creating and uploading textures binds them on a scratch unit: units 0-15 hold the client's sampler
 * bindings, which the guest does not re-send while they are unchanged (a create between its SET_TEXTURES and
 * its DRAW would otherwise replace what the draw samples) */
#define BBR_SCRATCH_UNIT 16
static void scratch_bind(GLuint tex)
{
    glActiveTexture(GL_TEXTURE0 + BBR_SCRATCH_UNIT);
    glBindTexture(GL_TEXTURE_2D, tex);
}

static int trace_share(void);
static int range_ok(BBRenderer *r, uint64_t off, uint64_t len) { return off + len <= r->heap_size - BBGPU_LOG_SIZE; }

/* ---- commands ---- */
static int res_create(BBRenderer *r, const uint32_t *p)
{
    Obj *o = obj_get(r, U(p, 0), 1);
    uint32_t target = U(p, 1), fmt = U(p, 2), w = U(p, 3), h = U(p, 4), levels = U(p, 6), bind = U(p, 7);
    if (!o || o->kind != K_NONE) return BBGPU_ERR_OBJECT;
    o->w = w; o->h = h; o->levels = levels ? levels : 1; o->bind = bind; o->fmt = fmt;
    if (target == BBGPU_TARGET_BUFFER) {
        o->kind = K_BUFFER;
        o->shadow = calloc(1, w ? w : 1);
        glGenBuffers(1, &o->gl);
        glBindBuffer(GL_ARRAY_BUFFER, o->gl);
        glBufferData(GL_ARRAY_BUFFER, w, NULL, GL_DYNAMIC_DRAW);
        return 0;
    }
    if (fmt == 0 || fmt >= BBGPU_FMT_COUNT || !fmt_info[fmt].ifmt) return BBGPU_ERR_RANGE;
    o->kind = K_TEXTURE;
    glGenTextures(1, &o->gl);
    scratch_bind(o->gl);
    glTexStorage2D(GL_TEXTURE_2D, o->levels, fmt_info[fmt].ifmt, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, o->levels - 1);
    return 0;
}

static void obj_free(Obj *o)
{
    switch (o->kind) {
    case K_BUFFER: glDeleteBuffers(1, &o->gl); if (o->gl_index) glDeleteBuffers(1, &o->gl_index); free(o->shadow); break;
    case K_TEXTURE:
        if (o->shared) {
            if (--o->shared->refs == 0) {
                Shared **pp = &shared_list;
                while (*pp && *pp != o->shared) pp = &(*pp)->next;
                if (*pp) *pp = o->shared->next;
                glDeleteTextures(1, &o->shared->gl);
                free(o->shared);
            }
        } else glDeleteTextures(1, &o->gl);
        break;
    case K_SHADER: glDeleteShader(o->gl); free(o->src); break;
    case K_PROGRAM: glDeleteProgram(o->gl); free(o->loc_sw); free(o->vsrc); free(o->fsrc); break;
    }
    memset(o, 0, sizeof *o);
}

static int res_write(BBRenderer *r, const uint32_t *p)
{
    Obj *o = obj_get(r, U(p, 0), 0);
    uint32_t level = U(p, 1), x = U(p, 2), y = U(p, 3), w = U(p, 5), h = U(p, 6), off = U(p, 8), stride = U(p, 9);
    if (!o) return BBGPU_ERR_OBJECT;
    if (o->kind == K_BUFFER) {                       /* x = byte offset, w = byte size */
        if (!range_ok(r, off, w) || x + w > o->w) return BBGPU_ERR_RANGE;
        memcpy(o->shadow + x, r->heap + off, w);
        glBindBuffer(GL_ARRAY_BUFFER, o->gl);
        glBufferSubData(GL_ARRAY_BUFFER, x, w, r->heap + off);
        if (o->gl_index) { glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, o->gl_index); glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, x, w, r->heap + off); }
        return 0;
    }
    if (o->kind != K_TEXTURE) return BBGPU_ERR_OBJECT;
    const FmtInfo *f = &fmt_info[o->fmt];
    if (!stride) stride = w * f->bpp;
    if (!range_ok(r, off, (uint64_t)stride * h) || stride % f->bpp) return BBGPU_ERR_RANGE;
    if (w == 2880 && trace_share()) {
        uint32_t ck = 0; for (size_t q = 0; q < (size_t)stride * h; q += 64) ck = ck * 31 + r->heap[off + q];
        fprintf(stderr, "[ck] r%p res %u y %u n %u off %u ck %08x\n", (void *)r, U(p, 0), y, h, off, ck);
    }
    if (f->swap_rb) swap_rb(r->heap + off, w, h, stride);   /* in place: the guest no longer needs it */
    scratch_bind(o->gl);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, stride / f->bpp);
    glTexSubImage2D(GL_TEXTURE_2D, level, x, y, w, h, f->fmt, f->type, r->heap + off);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    return 0;
}

static int res_read(BBRenderer *r, const uint32_t *p)
{
    Obj *o = obj_kind(r, U(p, 0), K_TEXTURE);
    uint32_t level = U(p, 1), x = U(p, 2), y = U(p, 3), w = U(p, 4), h = U(p, 5), off = U(p, 6), stride = U(p, 7);
    if (!o) return BBGPU_ERR_OBJECT;
    const FmtInfo *f = &fmt_info[o->fmt];
    if (f->depth) return BBGPU_ERR_RANGE;                 /* WebGL2: no depth read-back */
    if (!stride) stride = w * f->bpp;
    if (!range_ok(r, off, (uint64_t)stride * h)) return BBGPU_ERR_RANGE;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r->read_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o->gl, level);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    if (f->bpp == 4 && f->type == GL_UNSIGNED_BYTE) {
        glPixelStorei(GL_PACK_ROW_LENGTH, stride / 4);
        glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, r->heap + off);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        if (f->swap_rb) swap_rb(r->heap + off, w, h, stride);
        return 0;
    }
    /* other normalized formats: RGBA8 read-back (always allowed by WebGL2), converted here */
    static uint8_t *tmp; static size_t tmp_n;
    if ((size_t)w * h * 4 > tmp_n) { tmp_n = (size_t)w * h * 4; tmp = realloc(tmp, tmp_n); }
    glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
    for (uint32_t j = 0; j < h; j++) {
        const uint8_t *s = tmp + (size_t)j * w * 4;
        uint8_t *d = r->heap + off + (size_t)j * stride;
        for (uint32_t i = 0; i < w; i++, s += 4) {
            switch (o->fmt) {
            case BBGPU_FMT_RGB565: { uint16_t v = ((s[0] >> 3) << 11) | ((s[1] >> 2) << 5) | (s[2] >> 3); memcpy(d + i * 2, &v, 2); break; }
            case BBGPU_FMT_R8: case BBGPU_FMT_A8: d[i] = s[0]; break;
            case BBGPU_FMT_RG8: d[i * 2] = s[0]; d[i * 2 + 1] = s[1]; break;
            default: return BBGPU_ERR_RANGE;
            }
        }
    }
    return 0;
}

static int shader_create(BBRenderer *r, const uint32_t *p)
{
    Obj *o = obj_get(r, U(p, 0), 1);
    uint32_t stage = U(p, 1), off = U(p, 2), len = U(p, 3);
    if (!o || o->kind != K_NONE) return BBGPU_ERR_OBJECT;
    if (!range_ok(r, off, len)) return BBGPU_ERR_RANGE;
    o->kind = K_SHADER;
    o->gl = glCreateShader(stage == BBGPU_STAGE_VS ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
    const char *src = (const char *)r->heap + off; GLint n = (GLint)len;
    o->src = malloc(len + 1); memcpy(o->src, src, len); o->src[len] = 0; o->src_len = len; o->stage = stage;
    glShaderSource(o->gl, 1, &src, &n);
    glCompileShader(o->gl);
    GLint ok = 0; glGetShaderiv(o->gl, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[2048]; glGetShaderInfoLog(o->gl, sizeof buf, NULL, buf);
        char head[161]; uint32_t k = len < 160 ? len : 160; memcpy(head, src, k); head[k] = 0;
        for (uint32_t i = 0; i < k; i++) if ((unsigned char)head[i] < 32 && head[i] != '\n') head[i] = '?';
        char where[64]; snprintf(where, sizeof where, "heap off %u len %u", off, len);
        logf_(r, "shader compile failed (%s): %s\n--- source start ---\n", where, buf);
        logf_(r, "%s\n%s", head, "");
        return BBGPU_ERR_SHADER;
    }
    return 0;
}

static int program_create(BBRenderer *r, const uint32_t *p)
{
    Obj *o = obj_get(r, U(p, 0), 1), *vs = obj_kind(r, U(p, 1), K_SHADER), *fs = obj_kind(r, U(p, 2), K_SHADER);
    if (!o || o->kind != K_NONE || !vs || !fs) return BBGPU_ERR_OBJECT;
    o->kind = K_PROGRAM;
    o->vsrc = strdup(vs->src ? vs->src : ""); o->fsrc = strdup(fs->src ? fs->src : "");
    o->gl = glCreateProgram();
    glAttachShader(o->gl, vs->gl); glAttachShader(o->gl, fs->gl);
    glLinkProgram(o->gl);
    GLint ok = 0; glGetProgramiv(o->gl, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[2048]; glGetProgramInfoLog(o->gl, sizeof buf, NULL, buf);
        logf_(r, "program link failed: %s%s\n", buf, "");
        return BBGPU_ERR_SHADER;
    }
    glUseProgram(o->gl);
    o->loc_vc = glGetUniformLocation(o->gl, "bb_vc");
    o->loc_fc = glGetUniformLocation(o->gl, "bb_fc");
    o->loc_flip = glGetUniformLocation(o->gl, "bb_flip");
    o->loc_sw = malloc(16 * sizeof(GLint));
    for (int u = 0; u < 16; u++) { char nm[8]; snprintf(nm, sizeof nm, "bb_w%d", u); o->loc_sw[u] = glGetUniformLocation(o->gl, nm); }
    for (int i = 0; i < 16; i++) {
        char name[16]; snprintf(name, sizeof name, "bb_s%d", i);
        GLint l = glGetUniformLocation(o->gl, name);
        if (l >= 0) glUniform1i(l, i);
    }
    Obj *cur = obj_kind(r, r->program, K_PROGRAM);
    glUseProgram(cur ? cur->gl : 0);
    return 0;
}

static int set_framebuffer(BBRenderer *r, const uint32_t *p, uint32_t ndw)
{
    uint32_t n = U(p, 0), zs = U(p, 1);
    if (n > 8 || ndw < 2 + n) return BBGPU_ERR_RANGE;
    memcpy(r->fbp, p, (2 + n) * 4); r->fbp_n = 2 + n;
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
    GLenum bufs[8];
    r->fb_w = r->fb_h = 0;
    for (uint32_t i = 0; i < 8; i++) {
        Obj *c = i < n ? obj_kind(r, U(p, 2 + i), K_TEXTURE) : NULL;
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, c ? c->gl : 0, 0);
        if (i < n) bufs[i] = c ? GL_COLOR_ATTACHMENT0 + i : GL_NONE;
        if (c && !r->fb_w) { r->fb_w = c->w; r->fb_h = c->h; }
    }
    Obj *z = obj_kind(r, zs, K_TEXTURE);
    GLenum zatt = z && fmt_info[z->fmt].depth == 2 ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    if (z) glFramebufferTexture2D(GL_FRAMEBUFFER, zatt, GL_TEXTURE_2D, z->gl, 0);
    if (z && !r->fb_w) { r->fb_w = z->w; r->fb_h = z->h; }
    glDrawBuffers(n, bufs);
    return 0;
}

static int set_textures(BBRenderer *r, const uint32_t *p, uint32_t ndw)
{
    uint32_t first = U(p, 0), n = U(p, 1);
    uint32_t per = ndw >= 2 + n * 8 ? 8 : 6;
    if (first + n > 16 || ndw < 2 + n * per) return BBGPU_ERR_RANGE;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t *t = p + 2 + i * per;
        Obj *o = obj_kind(r, U(t, 0), K_TEXTURE);
        GLuint s = r->sampler[first + i];
        memset(r->tex[first + i], 0, sizeof r->tex[0]);
        memcpy(r->tex[first + i], t, per * 4);
        r->tex_used |= 1u << (first + i);
        r->sw_dirty = 1;
        glActiveTexture(GL_TEXTURE0 + first + i);
        glBindTexture(GL_TEXTURE_2D, o ? o->gl : 0);
        glBindSampler(first + i, s);
        glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, U(t, 1));
        glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, U(t, 2));
        glSamplerParameteri(s, GL_TEXTURE_WRAP_S, U(t, 3));
        glSamplerParameteri(s, GL_TEXTURE_WRAP_T, U(t, 4));
        uint32_t cmp = per == 8 ? U(t, 6) : 0;
        glSamplerParameteri(s, GL_TEXTURE_COMPARE_MODE, cmp ? GL_COMPARE_REF_TO_TEXTURE : GL_NONE);
        if (cmp) glSamplerParameteri(s, GL_TEXTURE_COMPARE_FUNC, cmp);
    }
    glActiveTexture(GL_TEXTURE0);
    return 0;
}

static void apply_vertex_state(BBRenderer *r, int32_t index_bias)
{
    for (uint32_t i = 0; i < 16; i++) {
        if (i >= r->nve) { glDisableVertexAttribArray(i); continue; }
        VElem *e = &r->ve[i];
        VBuf *b = e->buffer < r->nvb ? &r->vb[e->buffer] : NULL;
        Obj *o = b ? obj_kind(r, b->res, K_BUFFER) : NULL;
        if (!o) { glDisableVertexAttribArray(i); continue; }
        glBindBuffer(GL_ARRAY_BUFFER, o->gl);
        /* WebGL2 has no base-vertex draws: apply the index bias to the attribute offsets */
        intptr_t off = (intptr_t)b->offset + e->offset + (e->divisor ? 0 : (intptr_t)index_bias * b->stride);
        if (e->integer) glVertexAttribIPointer(i, e->size, e->type, b->stride, (const void *)off);
        else glVertexAttribPointer(i, e->size, e->type, e->normalized ? GL_TRUE : GL_FALSE, b->stride, (const void *)off);
        glVertexAttribDivisor(i, e->divisor);
        glEnableVertexAttribArray(i);
    }
}

static int draw(BBRenderer *r, const uint32_t *p)
{
    uint32_t mode = U(p, 0), start = U(p, 1), count = U(p, 2), inst = U(p, 3), indexed = U(p, 5);
    int32_t bias = (int32_t)U(p, 4);
    Obj *prog = obj_kind(r, r->program, K_PROGRAM);
    if (!prog) return BBGPU_ERR_OBJECT;
    if (r->uniforms_dirty) {
        if (prog->loc_vc >= 0 && r->vc_n) glUniform4fv(prog->loc_vc, r->vc_n, &r->vc[0][0]);
        if (prog->loc_fc >= 0 && r->fc_n) glUniform4fv(prog->loc_fc, r->fc_n, &r->fc[0][0]);
        r->uniforms_dirty = 0;
    }
    if (prog->loc_flip >= 0) glUniform1f(prog->loc_flip, r->flip ? -1.0f : 1.0f);
    if (r->sw_dirty && prog->loc_sw) {
        for (int u = 0; u < 16; u++) {
            if (prog->loc_sw[u] < 0) continue;
            uint32_t w = (r->tex_used & (1u << u)) ? r->tex[u][5] : 0x03020100;
            glUniform4i(prog->loc_sw[u], (int)(w & 0xff), (int)((w >> 8) & 0xff) - 1, (int)((w >> 16) & 0xff) - 2,
                        (int)(w >> 24) - 3);
        }
        r->sw_dirty = 0;
    }
    /* Mesa has already turned front_ccw around for a target it does not flip (a texture), so the flip is
     * not applied again here: doing so culled every face-culled draw into a texture */
    glFrontFace(r->front_ccw ? GL_CW : GL_CCW);
    apply_vertex_state(r, indexed ? bias : 0);
    if (!inst) inst = 1;
    if (indexed) {
        Obj *ib = obj_kind(r, r->ib_res, K_BUFFER);
        if (!ib) return BBGPU_ERR_OBJECT;
        GLenum t = r->ib_size == 1 ? GL_UNSIGNED_BYTE : r->ib_size == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
        if (!ib->gl_index) {
            glGenBuffers(1, &ib->gl_index);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ib->gl_index);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, ib->w, ib->shadow, GL_DYNAMIC_DRAW);
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ib->gl_index);
        glDrawElementsInstanced(mode, count, t, (const void *)(uintptr_t)(r->ib_off + start * r->ib_size), inst);
    } else {
        glDrawArraysInstanced(mode, start, count, inst);
    }
    r->draws++;
    return 0;
}

static int copy_res(BBRenderer *r, const uint32_t *p)
{
    Obj *d = obj_kind(r, U(p, 0), K_TEXTURE), *s = obj_kind(r, U(p, 2), K_TEXTURE);
    if (!d || !s) return BBGPU_ERR_OBJECT;
    int depth = fmt_info[s->fmt].depth;
    GLbitfield mask = depth ? (GL_DEPTH_BUFFER_BIT | (depth == 2 ? GL_STENCIL_BUFFER_BIT : 0)) : GL_COLOR_BUFFER_BIT;
    GLenum att = depth == 2 ? GL_DEPTH_STENCIL_ATTACHMENT : depth ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r->read_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, att, GL_TEXTURE_2D, s->gl, U(p, 3));
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, r->draw_fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, att, GL_TEXTURE_2D, d->gl, U(p, 1));
    int scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor) glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer((GLint)U(p, 4), (GLint)U(p, 5), (GLint)U(p, 6), (GLint)U(p, 7),
                      (GLint)U(p, 8), (GLint)U(p, 9), (GLint)U(p, 10), (GLint)U(p, 11), mask,
                      (U(p, 12) && !depth) ? GL_LINEAR : GL_NEAREST);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, att, GL_TEXTURE_2D, 0, 0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, att, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
    return 0;
}

/* ---- sharing between clients ---- */
static Shared *shared_find(uint32_t key)
{
    for (Shared *x = shared_list; x; x = x->next) if (x->key == key) return x;
    return NULL;
}

static int trace_share(void)
{
#ifdef __EMSCRIPTEN__
    return 0;
#else
    static int t = -1;
    if (t < 0) { const char *e = getenv("BBGPU_TRACE_SHARE"); t = e && *e == '1'; }
    return t;
#endif
}

static int res_export(BBRenderer *r, const uint32_t *p)
{
    Obj *o = obj_kind(r, U(p, 0), K_TEXTURE);
    uint32_t key = U(p, 1);
    if (!o || !key) return BBGPU_ERR_OBJECT;
    if (trace_share()) fprintf(stderr, "[share] r%p export id %u key %u %ux%u fmt %u%s\n", (void *)r, U(p, 0), key, o->w, o->h, o->fmt, o->shared ? " (already)" : "");
    if (o->shared) return 0;                         /* already shared */
    Shared *x = shared_find(key);
    if (x) {                                         /* the key was reused (old buffer gone in a dying client) */
        glDeleteTextures(1, &o->gl);
        o->gl = x->gl; x->refs++; o->shared = x;
        return 0;
    }
    x = calloc(1, sizeof *x);
    x->key = key; x->refs = 1; x->gl = o->gl; x->fmt = o->fmt; x->w = o->w; x->h = o->h;
    x->next = shared_list; shared_list = x;
    o->shared = x;
    return 0;
}

static int res_import(BBRenderer *r, const uint32_t *p)
{
    uint32_t id = U(p, 0), key = U(p, 1), fmt = U(p, 2), w = U(p, 3), h = U(p, 4), off = U(p, 5), stride = U(p, 6);
    Shared *x = key ? shared_find(key) : NULL;
    if (trace_share()) fprintf(stderr, "[share] r%p import id %u key %u %ux%u fmt %u stride %u -> %s gl %u\n", (void *)r, id, key, w, h, fmt, stride, x ? "alias" : "new", x ? x->gl : 0);
    if (x) {
        Obj *o = obj_get(r, id, 1);
        if (!o || o->kind != K_NONE) return BBGPU_ERR_OBJECT;
        o->kind = K_TEXTURE; o->fmt = fmt; o->w = w; o->h = h; o->levels = 1;
        o->gl = x->gl; o->shared = x; x->refs++;
        return 0;
    }
    uint32_t c[8] = { id, BBGPU_TARGET_2D, fmt, w, h, 1, 1, 0 };
    int e = res_create(r, c);
    if (e) return e;
    if (stride) {
        uint32_t wr[11] = { id, 0, 0, 0, 0, w, h, 1, off, stride, 0 };
        e = res_write(r, wr);
        if (e) return e;
    }
    if (key) {
        uint32_t ex[2] = { id, key };
        return res_export(r, ex);
    }
    return 0;
}

/* ---- direct present ---- */
/*
 * A frame handed to the viewer costs a blit to the canvas, an ImageBitmap and a message to the page - and the
 * page shows one per screen refresh at most. An app that draws faster than the screen (glmark2: both scenes
 * read exactly 200 FPS on the iPad, 62 in headless Chrome - the hand-off rate, not the drawing rate) had every
 * one of its frames handed over. Frames closer together than this are rendered as before but only the newest
 * is handed over, when the interval has passed (the held-frame path below): what a GPU does without vsync.
 */
#define BB_PRESENT_MIN_MS 7.0
double bbgpu_now_ms(void);
static int present_due(BBRenderer *r, uint32_t win)
{
    if (!bbgpu_present_ready()) return 0;
    /* Only ordinary app windows are paced. The Android compositor's output (BBGPU_WIN_OPAQUE) is published at
     * every flush of a frame, several within a few ms, and each one has to reach the viewer: with pacing the
     * screen stayed black and apps took 15-20 s to open (Nov 19). */
    if (win & BBGPU_WIN_OPAQUE) return 1;
    return bbgpu_now_ms() - r->last_present_ms >= BB_PRESENT_MIN_MS;
}

static void present_now(BBRenderer *r, GLuint tex, uint32_t win, uint32_t sx, uint32_t sy, uint32_t w, uint32_t h, int32_t dx, int32_t dy)
{
    r->last_present_ms = bbgpu_now_ms();
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r->read_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    int scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor) glDisable(GL_SCISSOR_TEST);
    bbgpu_present_frame(win, sx, sy, w, h, dx, dy);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
}

static int present(BBRenderer *r, const uint32_t *p)
{
    uint32_t win = U(p, 0), res = U(p, 1), sx = U(p, 2), sy = U(p, 3), w = U(p, 4), h = U(p, 5);
    int32_t dx = (int32_t)U(p, 6), dy = (int32_t)U(p, 7);
    if (!res) {
        if (r->pend.win == win) r->pend.win = 0;
        for (int i = 0; i < 8; i++) if (r->wins[i] == win) r->wins[i] = 0;
        bbgpu_present_remove(win);
        return 0;
    }
    {
        int i, free_i = -1;
        for (i = 0; i < 8 && r->wins[i] != win; i++) if (!r->wins[i] && free_i < 0) free_i = i;
        if (i == 8 && free_i >= 0) r->wins[free_i] = win;
    }
    Obj *o = obj_kind(r, res, K_TEXTURE);
    if (!o || fmt_info[o->fmt].depth) return BBGPU_ERR_OBJECT;
    if (!w || !h || sx + w > o->w || sy + h > o->h || w > 8192 || h > 8192) return BBGPU_ERR_RANGE;
    if (r->pend.win && r->pend.win != win)       /* another window waits: show it first (two at most in flight) */
        bbr_present_retry(r);
    if (present_due(r, win)) {
        if (r->pend.win == win) r->pend.win = 0;
        present_now(r, o->gl, win, sx, sy, w, h, dx, dy);
        return 0;
    }
    /* the viewer is behind (or this frame comes too soon after the last one): keep a copy of this frame (the app will draw its next one into the same
       texture) and offer it again when the viewer has caught up; older held frames are replaced */
    if (!r->pend.tex || r->pend.tw < w || r->pend.th < h) {
        if (r->pend.tex) glDeleteTextures(1, &r->pend.tex);
        r->pend.tw = w > r->pend.tw ? w : r->pend.tw; r->pend.th = h > r->pend.th ? h : r->pend.th;
        glGenTextures(1, &r->pend.tex);
        scratch_bind(r->pend.tex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, r->pend.tw, r->pend.th);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r->read_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o->gl, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, r->draw_fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, r->pend.tex, 0);
    int scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor) glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(sx, sy, sx + w, sy + h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
    r->pend.win = win; r->pend.w = w; r->pend.h = h; r->pend.dx = dx; r->pend.dy = dy;
    return 0;
}

int bbr_present_pending(BBRenderer *r) { return r->pend.win != 0; }

void bbr_present_retry(BBRenderer *r)
{
    if (!r->pend.win || !present_due(r, r->pend.win)) return;
    uint32_t win = r->pend.win;
    r->pend.win = 0;
    present_now(r, r->pend.tex, win, 0, 0, r->pend.w, r->pend.h, r->pend.dx, r->pend.dy);
}

static int exec_state(BBRenderer *r, uint32_t op, const uint32_t *p, uint32_t ndw, uint32_t *fence_done);

static int exec_one(BBRenderer *r, uint32_t op, const uint32_t *p, uint32_t ndw, uint32_t *fence_done)
{
    int slot = op == BBGPU_OP_SET_VIEWPORT ? ST_VIEWPORT : op == BBGPU_OP_SET_SCISSOR ? ST_SCISSOR :
               op == BBGPU_OP_SET_BLEND ? ST_BLEND : op == BBGPU_OP_SET_DEPTH_STENCIL ? ST_DS :
               op == BBGPU_OP_SET_RASTER ? ST_RASTER : -1;
    if (slot >= 0) {
        if (ndw > 20) ndw = 20;
        memcpy(r->st[slot], p, ndw * 4); r->st_n[slot] = (uint8_t)ndw;
    }
    return exec_state(r, op, p, ndw, fence_done);
}

static int exec_state(BBRenderer *r, uint32_t op, const uint32_t *p, uint32_t ndw, uint32_t *fence_done)
{
    switch (op) {
    case BBGPU_OP_NOP: return 0;
    case BBGPU_OP_ECHO: {
        uint64_t s = U(p, 0), d = U(p, 1), n = U(p, 2);
        if (!range_ok(r, s, n) || !range_ok(r, d, n)) return BBGPU_ERR_RANGE;
        memmove(r->heap + d, r->heap + s, n); return 0;
    }
    case BBGPU_OP_FENCE: *fence_done = U(p, 0);
        return bbgpu_gl_catch_up();
    case BBGPU_OP_RES_CREATE: return res_create(r, p);
    case BBGPU_OP_RES_DESTROY: case BBGPU_OP_OBJ_DESTROY: {
        Obj *o = obj_get(r, U(p, 0), 0); if (!o || !o->kind) return BBGPU_ERR_OBJECT;
        if (U(p, 0) == r->program) r->program = 0;
        obj_free(o); return 0;
    }
    case BBGPU_OP_RES_WRITE: return res_write(r, p);
    case BBGPU_OP_RES_READ: return res_read(r, p);
    case BBGPU_OP_SHADER_CREATE: return shader_create(r, p);
    case BBGPU_OP_PROGRAM_CREATE: return program_create(r, p);
    case BBGPU_OP_SET_FRAMEBUFFER: return set_framebuffer(r, p, ndw);
    case BBGPU_OP_SET_VIEWPORT:
        glViewport((GLint)F(p, 0), (GLint)F(p, 1), (GLsizei)F(p, 2), (GLsizei)F(p, 3));
        glDepthRangef(F(p, 4), F(p, 5)); r->flip = ndw > 6 && U(p, 6); return 0;
    case BBGPU_OP_SET_SCISSOR:
        if (U(p, 0)) { glEnable(GL_SCISSOR_TEST); glScissor(U(p, 1), U(p, 2), U(p, 3), U(p, 4)); }
        else glDisable(GL_SCISSOR_TEST);
        return 0;
    case BBGPU_OP_SET_BLEND:
        if (U(p, 0)) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        glBlendEquationSeparate(U(p, 1), U(p, 4));
        glBlendFuncSeparate(U(p, 2), U(p, 3), U(p, 5), U(p, 6));
        glColorMask(U(p, 7) & 1, (U(p, 7) >> 1) & 1, (U(p, 7) >> 2) & 1, (U(p, 7) >> 3) & 1);
        glBlendColor(F(p, 8), F(p, 9), F(p, 10), F(p, 11));
        return 0;
    case BBGPU_OP_SET_DEPTH_STENCIL:
        if (U(p, 0)) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        glDepthMask(U(p, 1) ? GL_TRUE : GL_FALSE);
        glDepthFunc(U(p, 2));
        if (U(p, 3)) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
        {
            int two = ndw >= 18;   /* separate back-face state */
            glStencilFuncSeparate(two ? GL_FRONT : GL_FRONT_AND_BACK, U(p, 4), U(p, 5), U(p, 6));
            glStencilOpSeparate(two ? GL_FRONT : GL_FRONT_AND_BACK, U(p, 7), U(p, 8), U(p, 9));
            glStencilMaskSeparate(two ? GL_FRONT : GL_FRONT_AND_BACK, U(p, 10));
            if (two) {
                glStencilFuncSeparate(GL_BACK, U(p, 11), U(p, 12), U(p, 13));
                glStencilOpSeparate(GL_BACK, U(p, 14), U(p, 15), U(p, 16));
                glStencilMaskSeparate(GL_BACK, U(p, 17));
            }
        }
        return 0;
    case BBGPU_OP_SET_RASTER:
        if (U(p, 0)) { glEnable(GL_CULL_FACE); glCullFace(U(p, 0)); } else glDisable(GL_CULL_FACE);
        r->front_ccw = U(p, 1) != 0;
        if (U(p, 2)) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(F(p, 3), F(p, 4)); } else glDisable(GL_POLYGON_OFFSET_FILL);
        return 0;
    case BBGPU_OP_USE_PROGRAM: {
        Obj *o = obj_kind(r, U(p, 0), K_PROGRAM); if (!o) return BBGPU_ERR_OBJECT;
        r->program = U(p, 0); glUseProgram(o->gl); r->uniforms_dirty = 1; r->sw_dirty = 1; return 0;
    }
    case BBGPU_OP_SET_UNIFORMS: {
        uint32_t stage = U(p, 0), first = U(p, 1), n = U(p, 2);
        if (first + n > 256 || ndw < 3 + n * 4) return BBGPU_ERR_RANGE;
        float (*dst)[4] = stage == BBGPU_STAGE_VS ? r->vc : r->fc;
        memcpy(dst[first], p + 3, n * 16);
        uint32_t *cnt = stage == BBGPU_STAGE_VS ? &r->vc_n : &r->fc_n;
        if (first + n > *cnt) *cnt = first + n;
        r->uniforms_dirty = 1; return 0;
    }
    case BBGPU_OP_SET_VERTEX_ELEMENTS: {
        uint32_t n = U(p, 0); if (n > 16 || ndw < 1 + n * 7) return BBGPU_ERR_RANGE;
        memcpy(r->ve, p + 1, n * sizeof(VElem)); r->nve = n; return 0;
    }
    case BBGPU_OP_SET_VERTEX_BUFFERS: {
        uint32_t n = U(p, 0); if (n > 16 || ndw < 1 + n * 3) return BBGPU_ERR_RANGE;
        memcpy(r->vb, p + 1, n * sizeof(VBuf)); r->nvb = n; return 0;
    }
    case BBGPU_OP_SET_INDEX_BUFFER: r->ib_res = U(p, 0); r->ib_size = U(p, 1); r->ib_off = U(p, 2); return 0;
    case BBGPU_OP_SET_TEXTURES: return set_textures(r, p, ndw);
    case BBGPU_OP_CLEAR: {
        GLbitfield b = U(p, 0);
        glClearColor(F(p, 1), F(p, 2), F(p, 3), F(p, 4)); glClearDepthf(F(p, 5)); glClearStencil(U(p, 6));
        glClear(b); return 0;
    }
    case BBGPU_OP_DRAW: {
        /* a client that never presents (off-screen loops) can issue frames faster than the host's GL takes
         * them; the backlog then grows until the browser drops the context. Let the host catch up: at draws,
         * because such a client may send a fence only every few thousand frames. */
        int e = draw(r, p);
        return e ? e : bbgpu_gl_catch_up();
    }
    case BBGPU_OP_COPY_RES: return copy_res(r, p);
    case BBGPU_OP_PRESENT: return ndw < 8 ? BBGPU_ERR_RANGE : present(r, p);
    case BBGPU_OP_RES_EXPORT: return ndw < 2 ? BBGPU_ERR_RANGE : res_export(r, p);
    case BBGPU_OP_RES_IMPORT: return ndw < 7 ? BBGPU_ERR_RANGE : res_import(r, p);
    }
    return BBGPU_ERR_OP;
}

void bbr_layout(BBRenderer *r, uint8_t *shm, uint32_t shm_size, uint32_t ring_size)
{
    r->shm = shm; r->shm_size = shm_size; r->ring_size = ring_size;
    r->heap = shm + ring_size; r->heap_size = shm_size - ring_size;
}

/* this client's turn on the shared GL context: bind its objects and replay its fixed-function state */
void bbr_activate(BBRenderer *r)
{
    static const uint32_t ops[5] = { BBGPU_OP_SET_VIEWPORT, BBGPU_OP_SET_SCISSOR, BBGPU_OP_SET_BLEND,
                                     BBGPU_OP_SET_DEPTH_STENCIL, BBGPU_OP_SET_RASTER };
    uint32_t f = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
    glBindVertexArray(r->vao);
    for (int i = 0; i < 5; i++)
        if (r->st_n[i]) exec_state(r, ops[i], r->st[i], r->st_n[i], &f);
    if (!r->st_n[ST_SCISSOR]) glDisable(GL_SCISSOR_TEST);
    if (!r->st_n[ST_BLEND]) { glDisable(GL_BLEND); glColorMask(1, 1, 1, 1); }
    if (!r->st_n[ST_DS]) { glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDepthMask(GL_TRUE); }
    if (!r->st_n[ST_RASTER]) { glDisable(GL_CULL_FACE); glDisable(GL_POLYGON_OFFSET_FILL); }
    for (uint32_t u = 0; u < 16; u++) {
        if (r->tex_used & (1u << u)) {
            uint32_t pl[2 + 8] = { u, 1 };
            memcpy(pl + 2, r->tex[u], 32);
            set_textures(r, pl, 10);
        } else {
            glActiveTexture(GL_TEXTURE0 + u); glBindTexture(GL_TEXTURE_2D, 0);
        }
    }
    glActiveTexture(GL_TEXTURE0);
    Obj *prog = obj_kind(r, r->program, K_PROGRAM);
    glUseProgram(prog ? prog->gl : 0);
    r->uniforms_dirty = 1;
    r->sw_dirty = 1;
}

BBRenderer *bbr_create(uint8_t *shm, uint32_t shm_size, uint32_t ring_size)
{
    BBRenderer *r = calloc(1, sizeof *r);
    bbr_layout(r, shm, shm_size, ring_size);
    glGenFramebuffers(1, &r->fbo); glGenFramebuffers(1, &r->read_fbo); glGenFramebuffers(1, &r->draw_fbo);
    glGenVertexArrays(1, &r->vao); glBindVertexArray(r->vao);
    glGenSamplers(16, r->sampler);
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
    return r;
}

/* Execute every complete command from *tail to head. Returns 0 or the first error (stops there). */
uint32_t bbr_execute(BBRenderer *r, uint32_t *tail, uint32_t head, uint32_t *fence_done, uint32_t *err_op)
{
    while (*tail != head) {
        uint32_t at = *tail % r->ring_size;
        /* fewer than 8 bytes before the end: no command fits there, the writer wrapped (older guest
           drivers wrote a WRAP marker into those 4 bytes and 4 past the ring; skip them either way) */
        if (at + 8 > r->ring_size) { *tail += r->ring_size - at; continue; }
        const uint32_t *c = (const uint32_t *)(r->shm + at);
        uint32_t op = c[0], dw = c[1];
        if (dw < 2 || at + dw * 4 > r->ring_size) return BBGPU_ERR_RING;
        if (op == BBGPU_OP_WRAP) { *tail += r->ring_size - at; continue; }
        uint32_t e = exec_one(r, op, c + 2, dw - 2, fence_done);
#ifndef __EMSCRIPTEN__
        static int trace = -1;
        if (trace < 0) { const char *t = getenv("BBGPU_TRACE"); trace = t && *t == '1'; }
        if (trace) {
            const uint32_t *q = c + 2; GLenum ge = glGetError();
            fprintf(stderr, "[bbr] op %2u dw %4u  %08x %08x %08x %08x %08x %08x  e=%u gl=0x%x\n", op, dw,
                    dw > 2 ? q[0] : 0, dw > 3 ? q[1] : 0, dw > 4 ? q[2] : 0, dw > 5 ? q[3] : 0, dw > 6 ? q[4] : 0, dw > 7 ? q[5] : 0, e, ge);
            if (op == BBGPU_OP_SET_UNIFORMS && dw > 6) fprintf(stderr, "[bbr]   uniforms[0] %g %g %g %g\n", F(q, 3), F(q, 4), F(q, 5), F(q, 6));
            if (op == BBGPU_OP_DRAW) {
                for (uint32_t i = 0; i < r->nve; i++) {
                    VElem *ve = &r->ve[i]; VBuf *vb = ve->buffer < r->nvb ? &r->vb[ve->buffer] : NULL;
                    Obj *o = vb ? obj_kind(r, vb->res, K_BUFFER) : NULL;
                    float f[4] = {0}; if (o && vb->offset + ve->offset + 16 <= o->w) memcpy(f, o->shadow + vb->offset + ve->offset, 16);
                    fprintf(stderr, "[bbr]   attr%u buf%u res%u stride %u off %u size %u type 0x%x: %g %g %g %g\n", i, ve->buffer,
                            vb ? vb->res : 0, vb ? vb->stride : 0, vb ? vb->offset + ve->offset : 0, ve->size, ve->type, f[0], f[1], f[2], f[3]);
                }
                GLint vp[4]; glGetIntegerv(GL_VIEWPORT, vp);
                static int dumps;
                const char *dfb = getenv("BBGPU_DUMPFB"), *dtx = getenv("BBGPU_DUMPTEX");
                int samples_it = 0;
                for (int u = 0; dtx && u < 16; u++)
                    if (r->tex_used & (1u << u)) { Obj *t = obj_kind(r, r->tex[u][0], K_TEXTURE); if (t && (int)t->w == atoi(dtx)) {
                        samples_it = 1;
                        GLuint rf; glGenFramebuffers(1, &rf); glBindFramebuffer(GL_READ_FRAMEBUFFER, rf);
                        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->gl, 0);
                        uint8_t px[4] = {0}; glReadPixels(t->w / 2, t->h / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
                        for (int yy = 939; yy < 946 && yy < (int)t->h; yy++) {
                            uint8_t a[4], b[4]; glReadPixels(100, yy, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, a); glReadPixels(2000, yy, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, b);
                            fprintf(stderr, "[bbr]   row %d: x100 %02x%02x%02x x2000 %02x%02x%02x\n", yy, a[0], a[1], a[2], b[0], b[1], b[2]);
                        }
                        fprintf(stderr, "[bbr]   unit %d tex id %u gl %u shared %p: center %02x%02x%02x%02x fbstatus 0x%x\n", u, r->tex[u][0], t->gl, (void *)t->shared, px[0], px[1], px[2], px[3], glCheckFramebufferStatus(GL_READ_FRAMEBUFFER));
                        glBindFramebuffer(GL_READ_FRAMEBUFFER, r->read_fbo); glDeleteFramebuffers(1, &rf);
                        glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
                        GLint sp[8]; GLuint smp = r->sampler[u];
                        glGetSamplerParameteriv(smp, GL_TEXTURE_MIN_FILTER, &sp[0]); glGetSamplerParameteriv(smp, GL_TEXTURE_WRAP_S, &sp[1]);
                        fprintf(stderr, "[bbr]   sampler min 0x%x wrap 0x%x set[%x %x %x %x]\n", sp[0], sp[1], r->tex[u][1], r->tex[u][2], r->tex[u][3], r->tex[u][4]);
                    } }
                if (samples_it) {
                    GLint att = 0; glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &att);
                    uint8_t tc[4] = {0}; glReadPixels(r->fb_w / 2, r->fb_h / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, tc);
                    if (r->fb_w == 2880) for (int yy = 0; yy < (int)r->fb_h; yy++) {
                        uint8_t a[4], b[4]; glReadPixels(100, yy, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, a); glReadPixels(2000, yy, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, b);
                        static uint8_t pa[4], pb[4];
                        if (yy && (abs(a[0] - pa[0]) > 12 || abs(b[0] - pb[0]) > 12)) fprintf(stderr, "[bbr]   target jump at row %d: x100 %02x%02x%02x (prev %02x) x2000 %02x%02x%02x (prev %02x)\n", yy, a[0], a[1], a[2], pa[0], b[0], b[1], b[2], pb[0]);
                        memcpy(pa, a, 4); memcpy(pb, b, 4);
                    }
                    for (uint32_t i = 0; i < r->nve && i < 2; i++) {
                        VElem *ve = &r->ve[i]; VBuf *vb = ve->buffer < r->nvb ? &r->vb[ve->buffer] : NULL;
                        Obj *o = vb ? obj_kind(r, vb->res, K_BUFFER) : NULL;
                        float g[12] = {0};
                        if (o) { glBindBuffer(GL_ARRAY_BUFFER, o->gl); void *m = glMapBufferRange(GL_ARRAY_BUFFER, vb->offset + ve->offset, 48, GL_MAP_READ_BIT); if (m) { memcpy(g, m, 48); glUnmapBuffer(GL_ARRAY_BUFFER); } }
                        GLint en = 0, bb = 0; void *ptr = 0; glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &en); glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &bb); glGetVertexAttribPointerv(i, GL_VERTEX_ATTRIB_ARRAY_POINTER, &ptr);
                        fprintf(stderr, "[bbr]   GL attr%u en %d buf %d ptr %ld: %g %g %g %g %g %g %g %g %g %g %g %g\n", i, en, bb, (long)(intptr_t)ptr, g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7], g[8], g[9], g[10], g[11]);
                    }
                    { Obj *pg = obj_kind(r, r->program, K_PROGRAM); GLint t0 = 0, sm = 0, au = 0, s0 = -9, fl = 0; GLint w0[4] = {0}; float flv = 0, fc[4] = {0};
                      glGetIntegerv(GL_ACTIVE_TEXTURE, &au); glActiveTexture(GL_TEXTURE0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &t0); glGetIntegerv(GL_SAMPLER_BINDING, &sm); glActiveTexture(au);
                      GLint ls = glGetUniformLocation(pg->gl, "bb_s0"); if (ls >= 0) glGetUniformiv(pg->gl, ls, &s0);
                      if (pg->loc_sw && pg->loc_sw[0] >= 0) glGetUniformiv(pg->gl, pg->loc_sw[0], w0);
                      if (pg->loc_flip >= 0) glGetUniformfv(pg->gl, pg->loc_flip, &flv);
                      if (pg->loc_fc >= 0) glGetUniformfv(pg->gl, pg->loc_fc, fc);
                      GLint cur = 0; glGetIntegerv(GL_CURRENT_PROGRAM, &cur); (void)fl;
                      fprintf(stderr, "[bbr]   unit0 tex %d sampler %d (r %u) bb_s0=%d bb_w0=%d,%d,%d,%d flip %g fc0 %g %g %g %g curprog %d (%u)\n", t0, sm, r->sampler[0], s0, w0[0], w0[1], w0[2], w0[3], flv, fc[0], fc[1], fc[2], fc[3], cur, pg->gl); }
                    { GLint lp = glGetAttribLocation(obj_kind(r, r->program, K_PROGRAM)->gl, "bb_a0"), lp1 = glGetAttribLocation(obj_kind(r, r->program, K_PROGRAM)->gl, "bb_a1"); GLint vao = 0; glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao); fprintf(stderr, "[bbr]   attrib locs a0 %d a1 %d vao %d (r->vao %u)\n", lp, lp1, vao, r->vao); }
                    GLboolean cm[4]; glGetBooleanv(GL_COLOR_WRITEMASK, cm);
                    fprintf(stderr, "[bbr]   draw samples the %s-wide texture: prog %u fb %ux%u target gl %d -> center %02x%02x%02x%02x mask %d%d%d%d\n", dtx, r->program, r->fb_w, r->fb_h, att, tc[0], tc[1], tc[2], tc[3], cm[0], cm[1], cm[2], cm[3]);
                    GLint p2 = 0; glGetIntegerv(GL_CURRENT_PROGRAM, &p2);
                    Obj *pg = obj_kind(r, r->program, K_PROGRAM);
                    if (pg && pg->loc_sw) for (int u = 0; u < 4; u++) if (pg->loc_sw[u] >= 0) { GLint v[4]; glGetUniformiv(pg->gl, pg->loc_sw[u], v); fprintf(stderr, "[bbr]   swz%d %d %d %d %d\n", u, v[0], v[1], v[2], v[3]); }
                }
                if (((dfb && (int)r->fb_w == atoi(dfb)) || samples_it) && dumps < 4) {   /* debug: the target after this draw, 1/8 size */
                    glFinish();
                    uint32_t w = r->fb_w, h = r->fb_h; uint8_t *px = malloc((size_t)w * h * 4);
                    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
                    char fn[64]; snprintf(fn, sizeof fn, "/tmp/fb%d.ppm", dumps++);
                    FILE *f = fopen(fn, "wb");
                    fprintf(f, "P6 %u %u 255\n", w / 8, h / 8);
                    for (uint32_t y = 0; y < h; y += 8) for (uint32_t x = 0; x < w; x += 8) fwrite(px + ((size_t)y * w + x) * 4, 3, 1, f);
                    fclose(f); free(px);
                }
                fprintf(stderr, "[bbr]   viewport %d %d %d %d flip %d prog %u fb %ux%u\n", vp[0], vp[1], vp[2], vp[3], r->flip, r->program, r->fb_w, r->fb_h);
            }
        }
#endif
        *tail += dw * 4;
        if (e) { *err_op = op; return e; }
    }
    return 0;
}

/* a new client (device reset): drop every object of the previous one */
void bbr_reset(BBRenderer *r)
{
    for (uint32_t i = 0; i < r->nobj; i++)
        if (r->obj[i].kind) obj_free(&r->obj[i]);
    r->program = 0; r->nve = r->nvb = 0; r->ib_res = 0; r->vc_n = r->fc_n = 0; r->flip = 0; r->log[0] = 0;
    r->pend.win = 0;
    for (int i = 0; i < 8; i++) if (r->wins[i]) { bbgpu_present_remove(r->wins[i]); r->wins[i] = 0; }
    memset(r->st_n, 0, sizeof r->st_n); r->tex_used = 0;
    bbr_activate(r);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
}

const char *bbr_log(BBRenderer *r) { return r->log; }
uint64_t bbr_draws(BBRenderer *r) { return r->draws; }

/* ======================= snapshots =======================
 * A warm snapshot (QEMU migration) must carry what lives only on the host GPU: every client's objects (buffers
 * from their host copies, texture pixels read back, shaders and programs as GLSL source), its fixed-function
 * state and the textures shared between clients. Saved on one GL (native GLES 3.0), restored on another
 * (WebGL2): only portable data goes into the stream. Depth/float texture contents are not kept (WebGL2 cannot
 * read them; render targets are redrawn every frame anyway). */
#define BBR_SNAP_MAGIC 0x53524242u   /* "BBRS" */
#define BBR_SNAP_VERSION 1

static void put32(bbr_put_fn put, void *f, uint32_t v) { put(f, &v, 4); }
static int get32(bbr_get_fn get, void *f, uint32_t *v) { return get(f, v, 4); }

/* RGBA8 copy of a colour texture level (0 bytes for depth/float formats) */
static uint8_t *tex_read(BBRenderer *r, const Obj *o, GLuint gl, uint32_t level, uint32_t *w, uint32_t *h)
{
    const FmtInfo *fi = &fmt_info[o->fmt];
    *w = o->w >> level; *h = o->h >> level;
    if (!*w) *w = 1;
    if (!*h) *h = 1;
    if (fi->depth || fi->type == GL_FLOAT || fi->type == GL_HALF_FLOAT) return NULL;
    uint8_t *px = malloc((size_t)*w * *h * 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r->read_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gl, level);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, *w, *h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, r->fbo);
    return px;
}

/* upload an RGBA8 copy back into a texture of format fmt */
static void tex_write(GLuint gl, uint32_t fmt, uint32_t level, uint32_t w, uint32_t h, uint8_t *px)
{
    scratch_bind(gl);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    size_t n = (size_t)w * h;
    switch (fmt) {
    case BBGPU_FMT_RGB565:
        for (size_t i = 0; i < n; i++) { px[i * 3] = px[i * 4]; px[i * 3 + 1] = px[i * 4 + 1]; px[i * 3 + 2] = px[i * 4 + 2]; }
        glTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px); break;
    case BBGPU_FMT_R8: case BBGPU_FMT_A8:
        for (size_t i = 0; i < n; i++) px[i] = px[i * 4];
        glTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, w, h, GL_RED, GL_UNSIGNED_BYTE, px); break;
    case BBGPU_FMT_RG8:
        for (size_t i = 0; i < n; i++) { px[i * 2] = px[i * 4]; px[i * 2 + 1] = px[i * 4 + 1]; }
        glTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, w, h, GL_RG, GL_UNSIGNED_BYTE, px); break;
    default:   /* RGBA8 storage (BGRA formats are kept swapped as RGBA) */
        glTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px); break;
    }
}

static void put_tex_levels(BBRenderer *r, const Obj *o, GLuint gl, bbr_put_fn put, void *f)
{
    for (uint32_t l = 0; l < o->levels; l++) {
        uint32_t w, h;
        uint8_t *px = tex_read(r, o, gl, l, &w, &h);
        put32(put, f, px ? (uint32_t)((size_t)w * h * 4) : 0);
        if (px) { put(f, px, (size_t)w * h * 4); free(px); }
    }
}

static int get_tex_levels(const Obj *o, GLuint gl, bbr_get_fn get, void *f)
{
    for (uint32_t l = 0; l < o->levels; l++) {
        uint32_t n, w = o->w >> l, h = o->h >> l;
        if (!w) w = 1;
        if (!h) h = 1;
        if (!get32(get, f, &n)) return -1;
        if (!n) continue;
        if (n != w * h * 4) return -1;
        uint8_t *px = malloc(n);
        if (!get(f, px, n)) { free(px); return -1; }
        tex_write(gl, o->fmt, l, w, h, px);
        free(px);
    }
    return 0;
}

static void put_str(bbr_put_fn put, void *f, const char *s)
{
    uint32_t n = s ? (uint32_t)strlen(s) : 0;
    put32(put, f, n);
    if (n) put(f, s, n);
}

static char *get_str(bbr_get_fn get, void *f)
{
    uint32_t n;
    if (!get32(get, f, &n) || n > (16u << 20)) return NULL;
    char *s = malloc(n + 1);
    if (n && !get(f, s, n)) { free(s); return NULL; }
    s[n] = 0;
    return s;
}

/* the textures shared between clients: saved once, before the clients (they refer to them by index) */
void bbr_save_shared(BBRenderer *any, bbr_put_fn put, void *f)
{
    uint32_t n = 0;
    for (Shared *x = shared_list; x; x = x->next) n++;
    put32(put, f, n);
    uint32_t idx = 0;
    for (Shared *x = shared_list; x; x = x->next, idx++) {
        /* find an object of any client describing it: the device passes the first renderer, which may not
           own it, so the size/format travel with the entry (recorded on the Shared at export) */
        put32(put, f, x->key); put32(put, f, x->fmt); put32(put, f, x->w); put32(put, f, x->h);
        Obj tmp = { .kind = K_TEXTURE, .fmt = (uint8_t)x->fmt, .w = x->w, .h = x->h, .levels = 1 };
        put_tex_levels(any, &tmp, x->gl, put, f);
    }
}

static Shared **shared_by_index;
static uint32_t shared_count;

int bbr_load_shared(BBRenderer *any, bbr_get_fn get, void *f)
{
    uint32_t n;
    if (!get32(get, f, &n) || n > 65536) return -1;
    free(shared_by_index);
    shared_by_index = calloc(n ? n : 1, sizeof *shared_by_index);
    shared_count = n;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t key, fmt, w, h;
        if (!get32(get, f, &key) || !get32(get, f, &fmt) || !get32(get, f, &w) || !get32(get, f, &h)) return -1;
        if (fmt == 0 || fmt >= BBGPU_FMT_COUNT || !w || !h || w > 16384 || h > 16384) return -1;
        Shared *x = calloc(1, sizeof *x);
        x->key = key; x->fmt = fmt; x->w = w; x->h = h; x->refs = 0;
        glGenTextures(1, &x->gl);
        scratch_bind(x->gl);
        glTexStorage2D(GL_TEXTURE_2D, 1, fmt_info[fmt].ifmt, w, h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        Obj tmp = { .kind = K_TEXTURE, .fmt = (uint8_t)fmt, .w = w, .h = h, .levels = 1 };
        if (get_tex_levels(&tmp, x->gl, get, f)) return -1;
        x->next = shared_list; shared_list = x;
        shared_by_index[i] = x;
    }
    (void)any;
    return 0;
}

static uint32_t shared_index(const Shared *s)
{
    uint32_t i = 0;
    for (Shared *x = shared_list; x; x = x->next, i++) if (x == s) return i;
    return 0xffffffffu;
}

void bbr_save(BBRenderer *r, bbr_put_fn put, void *f)
{
    put32(put, f, BBR_SNAP_MAGIC); put32(put, f, BBR_SNAP_VERSION);
    uint32_t used = 0;
    for (uint32_t i = 0; i < r->nobj; i++) if (r->obj[i].kind) used++;
    put32(put, f, used);
    for (uint32_t i = 0; i < r->nobj; i++) {
        Obj *o = &r->obj[i];
        if (!o->kind) continue;
        put32(put, f, i); put32(put, f, o->kind); put32(put, f, o->fmt);
        put32(put, f, o->w); put32(put, f, o->h); put32(put, f, o->levels); put32(put, f, o->bind);
        switch (o->kind) {
        case K_BUFFER: put(f, o->shadow, o->w ? o->w : 1); break;
        case K_TEXTURE:
            put32(put, f, o->shared ? shared_index(o->shared) : 0xffffffffu);
            if (!o->shared) put_tex_levels(r, o, o->gl, put, f);
            break;
        case K_SHADER: put32(put, f, o->stage); put_str(put, f, o->src); break;
        case K_PROGRAM: put_str(put, f, o->vsrc); put_str(put, f, o->fsrc); break;
        }
    }
    put32(put, f, r->program);
    put32(put, f, r->vc_n); put(f, r->vc, sizeof r->vc);
    put32(put, f, r->fc_n); put(f, r->fc, sizeof r->fc);
    put32(put, f, r->nve); put(f, r->ve, sizeof r->ve);
    put32(put, f, r->nvb); put(f, r->vb, sizeof r->vb);
    put32(put, f, r->ib_res); put32(put, f, r->ib_size); put32(put, f, r->ib_off);
    put32(put, f, (uint32_t)r->flip); put32(put, f, (uint32_t)r->front_ccw);
    put(f, r->st, sizeof r->st); put(f, r->st_n, sizeof r->st_n);
    put32(put, f, r->tex_used); put(f, r->tex, sizeof r->tex);
    put(f, r->wins, sizeof r->wins);
    put32(put, f, r->fbp_n); put(f, r->fbp, sizeof r->fbp);
}

static int link_program(BBRenderer *r, Obj *o)
{
    GLuint sh[2];
    const char *src[2] = { o->vsrc, o->fsrc };
    for (int k = 0; k < 2; k++) {
        sh[k] = glCreateShader(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(sh[k], 1, &src[k], NULL);
        glCompileShader(sh[k]);
    }
    o->gl = glCreateProgram();
    glAttachShader(o->gl, sh[0]); glAttachShader(o->gl, sh[1]);
    glLinkProgram(o->gl);
    glDeleteShader(sh[0]); glDeleteShader(sh[1]);
    GLint ok = 0; glGetProgramiv(o->gl, GL_LINK_STATUS, &ok);
    if (!ok) { logf_(r, "snapshot: program relink failed%s%s\n", "", ""); return -1; }
    glUseProgram(o->gl);
    o->loc_vc = glGetUniformLocation(o->gl, "bb_vc");
    o->loc_fc = glGetUniformLocation(o->gl, "bb_fc");
    o->loc_flip = glGetUniformLocation(o->gl, "bb_flip");
    o->loc_sw = malloc(16 * sizeof(GLint));
    for (int u = 0; u < 16; u++) {
        char nm[8]; snprintf(nm, sizeof nm, "bb_w%d", u); o->loc_sw[u] = glGetUniformLocation(o->gl, nm);
        snprintf(nm, sizeof nm, "bb_s%d", u);
        GLint l = glGetUniformLocation(o->gl, nm);
        if (l >= 0) glUniform1i(l, u);
    }
    return 0;
}

int bbr_load(BBRenderer *r, bbr_get_fn get, void *f)
{
    uint32_t magic, ver, used;
    if (!get32(get, f, &magic) || !get32(get, f, &ver) || magic != BBR_SNAP_MAGIC || ver != BBR_SNAP_VERSION) return -1;
    bbr_reset(r);
    if (!get32(get, f, &used)) return -1;
    for (uint32_t n = 0; n < used; n++) {
        uint32_t id, kind, fmt, w, h, levels, bind;
        if (!get32(get, f, &id) || !get32(get, f, &kind) || !get32(get, f, &fmt) || !get32(get, f, &w) ||
            !get32(get, f, &h) || !get32(get, f, &levels) || !get32(get, f, &bind)) return -1;
        Obj *o = obj_get(r, id, 1);
        if (!o || o->kind) return -1;
        switch (kind) {
        case K_BUFFER: {
            uint32_t c[8] = { id, BBGPU_TARGET_BUFFER, 0, w, 1, 1, 1, bind };
            if (res_create(r, c)) return -1;
            if (!get(f, o->shadow, w ? w : 1)) return -1;
            glBindBuffer(GL_ARRAY_BUFFER, o->gl);
            glBufferSubData(GL_ARRAY_BUFFER, 0, w, o->shadow);
            break;
        }
        case K_TEXTURE: {
            uint32_t si;
            if (!get32(get, f, &si)) return -1;
            if (si != 0xffffffffu) {
                if (si >= shared_count || !shared_by_index[si]) return -1;
                Shared *x = shared_by_index[si];
                o->kind = K_TEXTURE; o->fmt = fmt; o->w = w; o->h = h; o->levels = levels ? levels : 1; o->bind = bind;
                o->gl = x->gl; o->shared = x; x->refs++;
                break;
            }
            uint32_t c[8] = { id, BBGPU_TARGET_2D, fmt, w, h, 1, levels, bind };
            if (res_create(r, c)) return -1;
            if (get_tex_levels(o, o->gl, get, f)) return -1;
            break;
        }
        case K_SHADER: {
            uint32_t stage;
            if (!get32(get, f, &stage)) return -1;
            char *src = get_str(get, f);
            if (!src) return -1;
            o->kind = K_SHADER; o->stage = stage; o->src = src; o->src_len = (uint32_t)strlen(src);
            o->gl = glCreateShader(stage == BBGPU_STAGE_VS ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
            glShaderSource(o->gl, 1, (const char *const *)&o->src, NULL);
            glCompileShader(o->gl);
            break;
        }
        case K_PROGRAM:
            o->kind = K_PROGRAM;
            o->vsrc = get_str(get, f); o->fsrc = get_str(get, f);
            if (!o->vsrc || !o->fsrc || link_program(r, o)) return -1;
            break;
        default:
            return -1;
        }
    }
    uint32_t v;
    if (!get32(get, f, &r->program) ||
        !get32(get, f, &r->vc_n) || !get(f, r->vc, sizeof r->vc) ||
        !get32(get, f, &r->fc_n) || !get(f, r->fc, sizeof r->fc) ||
        !get32(get, f, &r->nve) || !get(f, r->ve, sizeof r->ve) ||
        !get32(get, f, &r->nvb) || !get(f, r->vb, sizeof r->vb) ||
        !get32(get, f, &r->ib_res) || !get32(get, f, &r->ib_size) || !get32(get, f, &r->ib_off)) return -1;
    if (!get32(get, f, &v)) return -1;
    r->flip = (int)v;
    if (!get32(get, f, &v)) return -1;
    r->front_ccw = (int)v;
    if (!get(f, r->st, sizeof r->st) || !get(f, r->st_n, sizeof r->st_n) ||
        !get32(get, f, &r->tex_used) || !get(f, r->tex, sizeof r->tex) ||
        !get(f, r->wins, sizeof r->wins) ||
        !get32(get, f, &r->fbp_n) || !get(f, r->fbp, sizeof r->fbp)) return -1;
    if (r->fbp_n > 10) return -1;
    if (r->fbp_n) set_framebuffer(r, r->fbp, r->fbp_n);
    r->uniforms_dirty = 1;
    bbr_activate(r);
    return 0;
}
