#include <assert.h>
#include <stdio.h>
#include "../src/a740_vram.h"

int main(int argc, char **argv)
{
    unsigned char t[] = {
        'S','G','V','R',52,0,0,0,1,0x05,'X','I','A','O','M','I',
        'S','H','N','G','V','R','0','1',1,0,0,0,'S','H','N','G',1,0,0,0,
        0,0,0,0x40,10,0,0,0, 0,0,0,0x08,0,0,0,0
    };
    if (argc == 2) {
        FILE *f = fopen(argv[1], "rb");
        assert(f && fread(t, 1, sizeof(t), f) == sizeof(t) && fgetc(f) == EOF);
        fclose(f);
    }
    assert(A740ReservationBase(t, sizeof(t)));
    assert(!A740ReservationBase(NULL, 52) && !A740ReservationBase(t, 51) && !A740ReservationBase(t, 53));
    for (unsigned sku = 8; sku <= 16; sku += 4) {
        unsigned long long base = sku == 8 ? 0x940000000ULL : 0xa40000000ULL;
        unsigned long long top = 0x800000000ULL + ((unsigned long long)sku << 30);
        t[40] = sku == 8 ? 9 : 10;
        t[9] = sku == 8 ? 6 : 5;
        assert(A740ReservationBase(t, sizeof(t)) == base);
        for (unsigned i = 0; i < sizeof(t); ++i) {
            t[i]++;
            assert(!A740ReservationBase(t, sizeof(t)));
            if (i != 9 && !(i >= 10 && i <= 35) && !(sku == 8 && i == 40)) {
                t[9]--;
                assert(!A740ReservationBase(t, sizeof(t)));
                t[9]++;
            }
            t[i]--;
        }
        assert(base >= 0x8c0000000ULL && base + A740_VRAM_SIZE < top);
        assert(!A740OutsideRam(base, 0, 0) && !A740OutsideRam(base, ~0ULL-1, 2));
        assert(!A740OutsideRam(base, 0x8c0000000ULL, top - 0x8c0000000ULL));
        assert(A740OutsideRam(base, 0x8c0000000ULL, base - 0x8c0000000ULL));
        assert(A740OutsideRam(base, base + A740_VRAM_SIZE, top - base - A740_VRAM_SIZE));
        assert(!A740OutsideRam(base, base-1, 2));
        assert(!A740OutsideRam(base, base+A740_VRAM_SIZE-1, 2));
        assert(!A740OutsideRam(base, base, A740_VRAM_SIZE));
    }
    /* Reject a checksummed previous 1 GiB record. */
    t[47] = 0x40;
    t[9] = 0xcd;
    assert(!A740ReservationBase(t, sizeof(t)));
    puts("VRAM reservation checks passed for 8/12/16 GiB");
    return 0;
}
