/* swrender.h — is a GL_RENDERER string a software renderer (Mesa's llvmpipe, softpipe, swrast, SwiftShader…)?
 * Case-insensitive, anywhere in the string: a VM's virgl names the host's renderer in brackets, and the host may itself
 * be software ("virgl (LLVMPIPE (LLVM 19.1.7, 256 bits))"). Pure, header-only: the cube (main.c cube_software) and
 * lord-bench use it; tests/cube_qa_test.c checks it. */
#ifndef LORD_GPU_SWRENDER_H
#define LORD_GPU_SWRENDER_H

#include <ctype.h>
#include <stddef.h>

static inline int swrender_has(const char *s, const char *needle) {
    for (; *s; s++) {
        size_t i = 0;
        while (needle[i] && s[i] && tolower((unsigned char)s[i]) == needle[i]) i++;
        if (!needle[i]) return 1;
    }
    return 0;
}

/* 1 for a software renderer, and for NULL (nothing known: not a GPU to count on) */
static inline int gpu_renderer_software(const char *r) {
    static const char *const sw[] = { "llvmpipe", "softpipe", "swrast", "software", "swiftshader" };
    if (!r) return 1;
    for (size_t i = 0; i < sizeof sw / sizeof *sw; i++) if (swrender_has(r, sw[i])) return 1;
    return 0;
}

#endif
