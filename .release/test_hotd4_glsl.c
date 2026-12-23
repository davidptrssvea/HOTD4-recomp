/* Build with glsl_compat.c. Synthetic inputs, no game data required. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../source/lindberghrecomp/src/runtime/glsl_compat.h"

#define UV_INPUTS "varying vec4 nnglvTexCoord01;\n" \
                  "varying vec4 nnglvTexCoord23;\n" \
                  "varying vec4 nnglvTexCoord45;\n" \
                  "varying vec4 nnglvTexCoord67;\n"
#define UV_ALIASES "#define nnglvTexCoord0 nnglvTexCoord01.xy\n" \
                   "#define nnglvTexCoordUser3 nnglvTexCoord23.xy\n"

int main(void)
{
    char *s = glsl_compat("#version 120\n" UV_INPUTS UV_ALIASES
        "void tweak(){nnglvTexCoordUser3 += vec2(0.5);}\n"
        "void main ( void ) { tweak(); gl_FragColor=vec4(nnglvTexCoordUser3,0.,1.); }");
    assert(s);
    const char *decl = strstr(s, "varying vec4 nnglvTexCoord23;");
    const char *copy = strstr(s, "hotdUV23 = nnglvTexCoord23;");
    const char *alias = strstr(s, "#define nnglvTexCoord23 hotdUV23");
    const char *init = strstr(s, "hotdCopyUVs();");
    const char *use = strstr(s, "tweak();");
    assert(decl && copy && alias && init && use);
    assert(decl < copy && copy < alias && alias < init && init < use);
    char *twice = glsl_compat(s);
    assert(twice && !strcmp(twice, s));
    free(twice);
    free(s);

    const char *vs = UV_INPUTS UV_ALIASES "void main(){nnglvTexCoord23=gl_Vertex;}";
    s = glsl_compat(vs);
    assert(s && !strcmp(vs, s));
    free(s);
    const char *patched = UV_INPUTS "vec4 g_nnglvTexCoord23 = nnglvTexCoord23;\n"
        UV_ALIASES "void main(){gl_FragColor=g_nnglvTexCoord23;}";
    s = glsl_compat(patched);
    assert(s && !strcmp(s, patched));
    free(s);

    s = glsl_compat("sampler2D OrigDepth;\nvoid main(){float d = shadow2D( OrigDepth, vec3(texCoord, 0) );}");
    assert(s && strstr(s, "texture2D(OrigDepth,texCoord).r;"));
    free(s);
    s = glsl_compat("uniform sampler2D OrigDepth;void main(){float d=shadow2D(OrigDepth,vec3(texCoord,0)).r;}");
    assert(s && strstr(s, "texture2D(OrigDepth,texCoord).r;"));
    free(s);
    s = glsl_compat("uniform sampler2DShadow OrigDepth;void main(){float d=shadow2D(OrigDepth,vec3(texCoord,0));}");
    assert(s && strstr(s, "shadow2D(OrigDepth,vec3(texCoord,0)).r;"));
    free(s);
    s = glsl_compat(UV_INPUTS "#if (!NNGLD_OPT_TWOSIDED_LIGHTING) && 0\nvarying half4 detourColor;\n#endif\n");
    assert(s && strstr(s, "(!NNGLD_OPT_TWOSIDED_LIGHTING) && 1\n"));
    free(s);
    s = glsl_compat("attribute ivec4 nnglaMtxIdx;\nvoid main(){weight(nnglaMtxIdx.w, 1.0);}");
    assert(s && strstr(s, "attribute vec4 nnglaMtxIdx;") && strstr(s, "weight(int(nnglaMtxIdx.w),"));
    free(s);
    s = glsl_compat("void f(){float litpos;litpos = vec3( gl_LightSource[0].position );}");
    assert(s && strstr(s, "vec3 litpos;"));
    free(s);
    puts("PASS UV inputs, vertex output, existing fix, raw and comparison depth");
}
