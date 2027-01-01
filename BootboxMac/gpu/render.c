/* render.c - the GPU bridge's renderer, unchanged, on the Mac's OpenGL (GLES3/gl3.h here). SPDX-License-Identifier: MIT */
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#pragma clang diagnostic ignored "-Wshorten-64-to-32"
#include "../../engine/bbgpu/bbgpu_render.c"
/* after bbr_reset, for a program that ended */
void bbr_free_mac(BBRenderer *r)
{
    glDeleteFramebuffers(1, &r->fbo); glDeleteFramebuffers(1, &r->read_fbo); glDeleteFramebuffers(1, &r->draw_fbo);
    glBindVertexArray(0); glDeleteVertexArrays(1, &r->vao); glDeleteSamplers(16, r->sampler);
    if (r->pend.tex) glDeleteTextures(1, &r->pend.tex);
    free(r->obj); free(r);
}
