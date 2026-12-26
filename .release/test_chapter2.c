#include <assert.h>
#include "../source/lindberghrecomp/src/runtime/chapter2_movie.h"

int main(int argc, char **argv)
{
    unsigned char whole[100] = {0}, parts[100];
    const long base = 31439300;
    chapter2_filter(whole, base, sizeof whole);
    assert(whole[6] == 0 && whole[7] == 6 && whole[67] == 0xe0 && whole[68] == 0);
    for (size_t split = 0; split <= sizeof parts; ++split) {
        memset(parts, 0, sizeof parts);
        chapter2_filter(parts + split, base + (long)split, sizeof parts - split);
        chapter2_filter(parts, base, split);
        assert(!memcmp(parts, whole, sizeof parts));
    }
    chapter2_filter(whole, base, sizeof whole);
    for (size_t i = 0; i < sizeof whole; ++i) assert(!whole[i]);
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        assert(f);
        assert(!chapter2_match(f, "other.sfd", "rb"));
        assert(!chapter2_match(f, "stage2_s03_c01.sfd", "rb+"));
        assert(chapter2_match(f, "../fs/sfd/stage2_s03_c01.sfd", "rb") == (argc == 3));
        assert(ftell(f) == 0);
        if (argc == 3) {
            assert(!fopen(argv[2], "rb"));
            FILE *out = fopen(argv[2], "wb");
            assert(out);
            unsigned char buf[4093];
            size_t n;
            while ((n = fread(buf, 1, sizeof buf, f))) {
                chapter2_filter(buf, ftell(f) - (long)n, n);
                assert(fwrite(buf, 1, n, out) == n);
            }
            assert(!ferror(f));
            assert(!fclose(out));
        }
        fclose(f);
    }
    return 0;
}
