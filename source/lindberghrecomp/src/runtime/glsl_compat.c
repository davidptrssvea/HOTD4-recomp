#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "glsl_compat.h"

static int ident(unsigned char c) { return isalnum(c) || c == '_'; }
static const char *space(const char *p) { while (isspace((unsigned char)*p)) p++; return p; }
static int equal(const char *p, size_t n, const char *s) { return strlen(s) == n && !memcmp(p, s, n); }
static void copy(char **out, const char *p, size_t n) { memcpy(*out, p, n); *out += n; }
static const char *call_end(const char *p)
{
    int depth = 0;
    do { if (*p == '(') depth++; if (*p == ')') depth--; p++; } while (*p && depth);
    return depth ? NULL : p;
}
static const char *opaque(const char *p)
{
    if (*p == '#' || (p[0] == '/' && p[1] == '/')) {
        const char *end = strchr(p, '\n'); return end ? end : p + strlen(p);
    }
    if (p[0] == '/' && p[1] == '*') {
        const char *end = strstr(p + 2, "*/"); return end ? end + 2 : p + strlen(p);
    }
    return p;
}

/* Rev A std.dat1 aliases pairs of UVs to .xy / .zw. Some revisions
 * modify them for screen-space effects. Fragment varyings are read-only.
 * Keep their external names for linking, and redirect only the fragment
 * shader's aliases to per-invocation copies, including uses in helpers. */
static char *writable_uvs(char *s)
{
    const char *aliases = strstr(s, "#define nnglvTexCoord0");
    if (!aliases || !strstr(s, "gl_FragColor") || strstr(s, "hotdCopyUVs") ||
        strstr(s, "g_nnglvTexCoord23") ||
        !strstr(s, "nnglvTexCoordUser3") || !strstr(s, "nnglvTexCoord23.xy"))
        return s;
    const char *pairs[] = { "varying vec4 nnglvTexCoord01;", "varying vec4 nnglvTexCoord23;",
                            "varying vec4 nnglvTexCoord45;", "varying vec4 nnglvTexCoord67;" };
    for (int i = 0; i < 4; ++i) {
        const char *decl = strstr(s, pairs[i]);
        if (!decl || decl >= aliases) return s;
    }
    const char *main_fn = strstr(aliases, "void main");
    if (!main_fn || *space(main_fn + 9) != '(') return s;
    const char *body = strchr(main_fn, '{');
    if (!body) return s;
    ++body;
    static const char prelude[] =
        "vec4 hotdUV01, hotdUV23, hotdUV45, hotdUV67;\n"
        "void hotdCopyUVs() {\n"
        "    hotdUV01 = nnglvTexCoord01; hotdUV23 = nnglvTexCoord23;\n"
        "    hotdUV45 = nnglvTexCoord45; hotdUV67 = nnglvTexCoord67;\n"
        "}\n"
        "#define nnglvTexCoord01 hotdUV01\n#define nnglvTexCoord23 hotdUV23\n"
        "#define nnglvTexCoord45 hotdUV45\n#define nnglvTexCoord67 hotdUV67\n";
    static const char init[] = "\n    hotdCopyUVs();\n";
    char *out = malloc(strlen(s) + sizeof prelude + sizeof init);
    if (!out) return s;
    char *w = out;
    copy(&w, s, aliases - s);
    copy(&w, prelude, sizeof prelude - 1);
    copy(&w, aliases, body - aliases);
    copy(&w, init, sizeof init - 1);
    strcpy(w, body);
    free(s);
    return out;
}

static char *replace_all_str(char *s, const char *needle, const char *rep)
{
    size_t nlen = strlen(needle), rlen = strlen(rep);
    size_t count = 0;
    for (const char *p = s; (p = strstr(p, needle)) != NULL; p += nlen) count++;
    if (!count) return s;
    size_t slen = strlen(s);
    char *out = malloc(slen + count * (rlen > nlen ? rlen - nlen : 0) + 1);
    if (!out) return s;
    char *w = out;
    const char *p = s, *hit;
    while ((hit = strstr(p, needle)) != NULL) {
        copy(&w, p, (size_t)(hit - p));
        copy(&w, rep, rlen);
        p = hit + nlen;
    }
    strcpy(w, p);
    free(s);
    return out;
}

/* Fix HOTD4 USER3/USER4 screen-space reflection shaders (std.dat0 / std.dat1):
 * 1) Support viewport origin offset in SCREEN_RECT.zw and guard zero division
 *    so scaled pbuffers, letterboxed desktop viewports, and VR eye FBOs map
 *    gl_FragCoord.xy cleanly to [0, 1].
 * 2) Guard normalize(0) on NNDA_USER_UNIFORM_USERMAP4_NORMAL (produces NaN on
 *    modern GPUs when unset).
 * 3) Replace Sega's discontinuous sign(u4nxz.z) bump-reflection bias with a
 *    continuous cross(nnglgFragNormal, u4r) expression (exact same sign & gain
 *    without cracks where nnglgFragNormal.z crosses 0 on horizontal floors). */
static char *fix_reflection_shaders(char *s)
{
    s = replace_all_str(
        s,
        "gl_FragCoord.xy / nngluUserUniform[NNDA_USER_UNIFORM_SCREEN_RECT].xy",
        "(gl_FragCoord.xy - nngluUserUniform[NNDA_USER_UNIFORM_SCREEN_RECT].zw) / "
        "max(nngluUserUniform[NNDA_USER_UNIFORM_SCREEN_RECT].xy, vec2(1.0))");
    s = replace_all_str(
        s,
        "normalize (nngluUserUniform[NNDA_USER_UNIFORM_USERMAP4_NORMAL].xyz)",
        "(dot(nngluUserUniform[NNDA_USER_UNIFORM_USERMAP4_NORMAL].xyz, "
        "nngluUserUniform[NNDA_USER_UNIFORM_USERMAP4_NORMAL].xyz) > 1e-8 ? "
        "normalize(nngluUserUniform[NNDA_USER_UNIFORM_USERMAP4_NORMAL].xyz) : gl_Normal)");
    const char *start = strstr(s, "vec3 u4nxz =");
    if (start) {
        static const char end_tok[] = "nnglvTexCoordUser4.xy += vec2 (vbiasx.y * 0.1, vbiasy.x * 0.1 );";
        const char *end = strstr(start, end_tok);
        if (end) {
            end += sizeof end_tok - 1;
            static const char rep[] =
                "vec3 u4r = dot(nnglvUser4ReflectVector, nnglvUser4ReflectVector) > 1e-8 "
                "? normalize(nnglvUser4ReflectVector) : nnglgFragNormal;\n"
                "\tvec3 u4c = cross(nnglgFragNormal, u4r);\n"
                "\tnnglvTexCoordUser4.xy += vec2(u4c.y * 0.1, u4c.x * 0.1);";
            size_t prefix = (size_t)(start - s);
            size_t suffix = strlen(end);
            char *out = malloc(prefix + (sizeof rep - 1) + suffix + 1);
            if (out) {
                char *w = out;
                copy(&w, s, prefix);
                copy(&w, rep, sizeof rep - 1);
                memcpy(w, end, suffix + 1);
                free(s);
                s = out;
            }
        }
    }
    return s;
}

/* Match only the DoF pass's raw depth fetch. The legacy call uses
 * shadow2D even with a non-comparison texture on some data sets. */
static const char *depth_fetch_end(const char *p)
{
    static const char *const tokens[] = {
        "(", "OrigDepth", ",", "vec3", "(", "texCoord", ",", "0", ")", ")"
    };
    for (size_t i = 0; i < sizeof tokens / sizeof tokens[0]; i++) {
        p = space(p);
        size_t n = strlen(tokens[i]);
        if (strncmp(p, tokens[i], n)) return NULL;
        p += n;
    }
    return p;
}

char *glsl_compat(const char *source)
{
    size_t len = strlen(source);
    if (len > (SIZE_MAX - 64) / 4) return NULL;
    char *half = malloc(2 * len + 1), *result = malloc(4 * len + 64);
    if (!half || !result) { free(half); free(result); return NULL; }
    char *w = half;
    for (const char *p = source; *p;) {
        const char *end = opaque(p);
        if (end != p) { copy(&w, p, end - p); p = end; continue; }
        if (isalpha((unsigned char)*p) || *p == '_') {
            end = p + 1; while (ident((unsigned char)*end)) end++;
            size_t n = end - p;
            const char *replace = equal(p, n, "half") ? "float" :
                                  equal(p, n, "half2") ? "vec2" :
                                  equal(p, n, "half3") ? "vec3" :
                                  equal(p, n, "half4") ? "vec4" : NULL;
            if (replace) copy(&w, replace, strlen(replace)); else copy(&w, p, n);
            p = end;
        } else *w++ = *p++;
    }
    *w = 0; w = result;
    int scope = 0, parens = 0;
    int raw_depth = 0, legacy_indices = 0;
    int legacy_light = strstr(half, "litpos = vec3( gl_LightSource[") != NULL;
    for (const char *p = half; *p;) {
        const char *end = opaque(p);
        if (end != p) { copy(&w, p, end - p); p = end; continue; }
        if (!isalpha((unsigned char)*p) && *p != '_') {
            if (*p == '{') scope++; else if (*p == '}') scope--;
            else if (*p == '(') parens++; else if (*p == ')') parens--;
            *w++ = *p++; continue;
        }
        end = p + 1; while (ident((unsigned char)*end)) end++;
        size_t n = end - p;
        /* GLSL 1.20 exposes the legacy bone indices as floats. Keep
         * the attribute name for glBindAttribLocation and convert the
         * individual weight function arguments back to integers. */
        if (!scope && !parens && equal(p, n, "ivec4") &&
            !strncmp(space(end), "nnglaMtxIdx;", 12)) {
            legacy_indices = 1;
            copy(&w, "vec4", 4); p = end; continue;
        }
        if (legacy_indices && equal(p, n, "nnglaMtxIdx") && end[0] == '.' &&
            end[1] && strchr("xyzw", end[1]) && *space(end + 2) == ',') {
            copy(&w, "int(", 4); copy(&w, p, n + 2); *w++ = ')';
            p = end + 2; continue;
        }
        if (legacy_light && equal(p, n, "float") && !strncmp(space(end), "litpos;", 7)) {
            copy(&w, "vec3", 4); p = end; continue;
        }
        if (!scope && !parens && n > 7 && !memcmp(p, "sampler", 7)) {
            if (equal(p, n, "sampler2D")) {
                const char *id = space(end);
                if (!strncmp(id, "OrigDepth", 9) && *space(id + 9) == ';') raw_depth = 1;
            }
            const char *prev_end = p;
            while (prev_end > half && isspace((unsigned char)prev_end[-1])) prev_end--;
            const char *prev = prev_end;
            while (prev > half && ident((unsigned char)prev[-1])) prev--;
            if (!equal(prev, prev_end - prev, "uniform")) copy(&w, "uniform ", 8);
        }
        /* Cg/NVIDIA accepts a numeric tuple as dot's vector operand, and
         * truncates the other vector to that width. Standard GLSL treats
         * the tuple as a scalar comma expression instead. */
        if (equal(p, n, "dot") && *space(end) == '(') {
            const char *lhs = space(space(end) + 1), *comma = lhs;
            while (ident((unsigned char)*comma) || *comma == '.') comma++;
            const char *sep = space(comma);
            if (*sep == ',' && *space(sep + 1) == '(') {
                const char *tuple = space(sep + 1), *at = tuple + 1;
                int lanes = 0;
                while (lanes < 4) {
                    char *e; strtod(space(at), &e);
                    if (e == space(at)) break;
                    lanes++; at = space(e);
                    if (*at != ',') break;
                    at++;
                }
                if (lanes >= 2 && *at == ')' && *space(at + 1) == ')') {
                    char type[] = "vec2"; type[3] = (char)('0' + lanes);
                    copy(&w, "dot(", 4); copy(&w, type, 4); *w++ = '(';
                    copy(&w, lhs, comma - lhs); copy(&w, "),", 2);
                    copy(&w, type, 4); *w++ = '(';
                    copy(&w, tuple + 1, at - tuple - 1); copy(&w, "))", 2);
                    p = space(at + 1) + 1; continue;
                }
            }
        }
        /* A scalar dot result assigned to a vector swizzle is broadcast. */
        if (*end == '.') {
            const char *sw = end + 1, *se = sw;
            while (*se && strchr("rgbaxyzw", *se)) se++;
            const char *eq = space(se);
            const char *rhs = *eq == '=' && eq[1] != '=' ? space(eq + 1) : eq;
            if (se - sw >= 2 && se - sw <= 4 && !strncmp(rhs, "dot", 3) && *space(rhs + 3) == '(') {
                const char *ce = call_end(space(rhs + 3));
                if (ce && *space(ce) == ';') {
                    char type[] = "vec2"; type[3] = (char)('0' + (se - sw));
                    copy(&w, p, rhs - p); copy(&w, type, 4); *w++ = '(';
                    copy(&w, rhs, ce - rhs); *w++ = ')'; p = ce; continue;
                }
            }
        }
        int vector = n == 4 && !memcmp(p, "vec", 3) && p[3] >= '2' && p[3] <= '4';
        int scalar = equal(p, n, "float");
        int matrix = n == 4 && !memcmp(p, "mat", 3) && p[3] >= '2' && p[3] <= '4';
        const char *name = space(end), *eq = name;
        if (isalpha((unsigned char)*eq) || *eq == '_') {
            while (ident((unsigned char)*eq)) eq++;
            eq = space(eq);
            if ((vector || scalar || matrix) && *eq == '=' && eq[1] != '=') {
                const char *rhs = space(eq + 1);
                if (matrix && *rhs == '{') {
                    const char *me = rhs; int depth = 0;
                    do { if (*me == '{') depth++; if (*me == '}') depth--; me++; } while (*me && depth);
                    if (!depth && *space(me) == ';') {
                        copy(&w, p, rhs - p); copy(&w, p, n); *w++ = '(';
                        for (const char *v = rhs + 1; v < me - 1; v++) *w++ = (*v == '{' || *v == '}') ? ' ' : *v;
                        *w++ = ')'; p = me; continue;
                    }
                } else if (vector) {
                    char *number_end;
                    strtod(rhs, &number_end);
                    if (number_end != rhs) {
                        if (*number_end == 'f' || *number_end == 'F') number_end++;
                        if (*space(number_end) == ';') {
                            copy(&w, p, rhs - p); copy(&w, p, n); *w++ = '(';
                            copy(&w, rhs, number_end - rhs); *w++ = ')';
                            p = number_end; continue;
                        }
                    }
                } else if (!strncmp(rhs, "shadow2D", 8) && *space(rhs + 8) == '(') {
                    const char *fetch = raw_depth ? depth_fetch_end(rhs + 8) : NULL;
                    if (fetch) {
                        static const char sample[] = "texture2D(OrigDepth,texCoord)";
                        copy(&w, p, rhs - p);
                        copy(&w, sample, sizeof sample - 1);
                        if (*space(fetch) == ';') copy(&w, ".r", 2);
                        p = fetch; continue;
                    }
                    const char *ce = call_end(space(rhs + 8));
                    if (ce && *space(ce) == ';') {
                        copy(&w, p, ce - p); copy(&w, ".r", 2);
                        p = ce; continue;
                    }
                }
            }
        }
        copy(&w, p, n); p = end;
    }
    *w = 0; free(half);
    /* The 6629 shaders force the fixed-function color path off the
     * detourColor varying. Mixed 6629/8164 stages then link successfully
     * but read undefined color. Use the same interface in both stages. */
    if (strstr(result, "vec4 detourColor;") && strstr(result, "nnglvTexCoord23")) {
        static const char guard[] = "(!NNGLD_OPT_TWOSIDED_LIGHTING) && 0";
        char *at = strstr(result, guard);
        if (at && isspace((unsigned char)at[sizeof guard - 1]))
            at[sizeof guard - 2] = '1';
    }
    return fix_reflection_shaders(writable_uvs(result));
}
