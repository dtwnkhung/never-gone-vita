#ifndef NG_EGL_SHIM_H
#define NG_EGL_SHIM_H

#include <stdint.h>
#include <vitaGL.h>

#ifdef __arm__
#define NG_EGL_SOFTFP __attribute__((pcs("aapcs")))
#else
#define NG_EGL_SOFTFP
#endif

#ifdef __cplusplus
extern "C" {
#endif

void     egl_shim_ensure_vgl_init(void);
int      egl_shim_is_initialized(void);
int      egl_shim_get_display_width(void);
int      egl_shim_get_display_height(void);
void     egl_shim_swap_buffers(void);
uint32_t egl_shim_get_swap_count(void);
void     egl_shim_get_shader_stats(uint32_t *compiled_ok, uint32_t *compile_fail, uint32_t *preprocessed);

/* ALL 7 mandatory pcs("aapcs") softfp wrappers for libGLESv2 functions taking float by value.
 * MUST be registered in dynlib.c BEFORE vglGetProcAddress() fallback! */
NG_EGL_SOFTFP void sfp_glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha);
NG_EGL_SOFTFP void sfp_glClearDepthf(GLclampf depth);
NG_EGL_SOFTFP void sfp_glLineWidth(GLfloat width);
NG_EGL_SOFTFP void sfp_glUniform1f(GLint location, GLfloat x);
NG_EGL_SOFTFP void sfp_glUniform2f(GLint location, GLfloat x, GLfloat y);
NG_EGL_SOFTFP void sfp_glUniform3f(GLint location, GLfloat x, GLfloat y, GLfloat z);
NG_EGL_SOFTFP void sfp_glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w);

/* GLES2 compatibility & shader diagnostic wrappers */
void           gl_shim_ShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length);
void           gl_shim_CompileShader(GLuint shader);
void           gl_shim_DeleteProgram(GLuint program);
void           gl_shim_GetIntegerv(GLenum pname, GLint *params);
const GLubyte *gl_shim_GetString(GLenum name);

#ifdef __cplusplus
}
#endif

#endif /* NG_EGL_SHIM_H */
