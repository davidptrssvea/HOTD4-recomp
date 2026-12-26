/* HOTD4 #55. Only the known damaged Windows dump needs this read filter. */
#pragma once
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#endif

static int chapter2_match(FILE *file, const char *path, const char *mode)
{
#ifdef _WIN32
    static const BYTE expected[] = {
        0x5c,0x7b,0xe9,0xd6,0x7f,0x2c,0x97,0x11,0x18,0x89,0x03,0x84,
        0x42,0xdc,0x5d,0xa1,0x48,0x6c,0x45,0x7d,0x90,0xf9,0x9d,0xd5,
        0xed,0x23,0xe8,0x7f,0xb1,0xa7,0x6e,0x26
    };
    if (!file || strcmp(mode, "rb")) return 0;
    const char *name = path;
    for (; *path; ++path)
        if (*path == '/' || *path == '\\') name = path + 1;
    if (_stricmp(name, "stage2_s03_c01.sfd")) return 0;

    /* Hash this open stream, never reopen the name or write a cache. */
    HCRYPTPROV provider = 0;
    HCRYPTHASH hash = 0;
    BYTE digest[32], buffer[16384];
    DWORD size = sizeof digest;
    int match = 0;
    if (fseek(file, 0, SEEK_END) || ftell(file) != 51605504 ||
        fseek(file, 0, SEEK_SET)) goto done;
    if (!CryptAcquireContextW(&provider, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) ||
        !CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash)) goto done;
    size_t n;
    while ((n = fread(buffer, 1, sizeof buffer, file)) != 0)
        if (!CryptHashData(hash, buffer, (DWORD)n, 0)) goto done;
    match = !ferror(file) && CryptGetHashParam(hash, HP_HASHVAL, digest, &size, 0)
         && size == sizeof expected && !memcmp(digest, expected, size);
done:
    if (hash) CryptDestroyHash(hash);
    if (provider) CryptReleaseContext(provider, 0);
    rewind(file);
    return match;
#else
    (void)file; (void)path; (void)mode;
    return 0;
#endif
}

/* Nine intra macroblocks reconstructed from adjacent I-pictures at 13.5 s.
 * XOR only the intersection with this read, including after arbitrary seeks. */
static void chapter2_filter(unsigned char *dst, long pos, size_t count)
{
    static const unsigned char delta[] = {
        0x06,0x37,0xba,0x0a,0x75,0xbb,0xd9,0x55,0xe3,0x82,0xc4,0xe0,
        0x8f,0x73,0xb4,0xd7,0x98,0x38,0x2d,0x4d,0xdf,0x29,0xec,0x4e,
        0xa3,0x57,0xb3,0x38,0x6f,0x25,0x5d,0xdd,0xd4,0x39,0xaa,0xad,
        0xf4,0x4c,0x9a,0xf4,0xa5,0xa2,0x41,0x3b,0xf1,0x64,0xc0,0x56,
        0x9e,0x4e,0xbf,0xe0,0x95,0xfc,0x06,0x19,0x6c,0x67,0x13,0x6b,
        0xe0
    };
    const long start = 31439307, end = start + (long)sizeof delta;
    if (pos < 0 || pos >= end) return;
    size_t i = pos < start ? (size_t)(start - pos) : 0;
    for (; i < count && i < (size_t)(end - pos); ++i)
        dst[i] ^= delta[pos + (long)i - start];
}
