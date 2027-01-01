/* The renderer (engine/bbgpu/bbgpu_render.c) is written for OpenGL ES 3.0; here it runs on the Mac's OpenGL 4.1 core.
 * What differs is small: immutable textures and the shaders' version line (host.m). SPDX-License-Identifier: MIT */
#ifndef BB_MAC_GL_H
#define BB_MAC_GL_H
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/gl3.h>
void bb_TexStorage2D(GLenum target, GLsizei levels, GLenum ifmt, GLsizei w, GLsizei h);
void bb_ShaderSource(GLuint sh, GLsizei n, const GLchar *const *src, const GLint *len);
#define glTexStorage2D bb_TexStorage2D
#ifndef BB_MAC_GL_IMPL
#define glShaderSource(s, n, p, l) bb_ShaderSource(s, n, (const GLchar *const *)(p), l)
#endif
#endif
