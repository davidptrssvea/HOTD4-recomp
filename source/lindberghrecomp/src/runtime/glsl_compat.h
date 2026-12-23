#ifndef GLSL_COMPAT_H
#define GLSL_COMPAT_H
/* NVIDIA's legacy scalar/vector and half syntax -> portable GLSL.
 * The caller owns the returned string. Includes Rev A fragment shader compatibility. */
char *glsl_compat(const char *source);
#endif
