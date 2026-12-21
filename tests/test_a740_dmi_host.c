#include <assert.h>
#include <string.h>
#include "../src/a740_dmi.h"

int main(void)
{
    unsigned char b[128] = {0};
    A740_DDR_INFO d = {0};
    const char strings[] = "DIMM0\0Micron\0";
    const char board[] = "Xiaomi\0";
    const char memory[] = "Memory: LPDDR5X, 64-bit, onboard\0";
    unsigned int n = 8;
    b[n] = 2; b[n+1] = 5; b[n+4] = 1; n += 5;
    memcpy(b+n,board,sizeof(board)); n += sizeof(board);
    b[n] = 11; b[n+1] = 5; b[n+4] = 1; n += 5;
    memcpy(b+n,memory,sizeof(memory)); n += sizeof(memory);
    b[n] = 17; b[n+1] = 24; b[n+10] = 64; b[n+13] = 48;
    b[n+18] = 35; b[n+23] = 2; n += 24;
    memcpy(b+n,strings,sizeof(strings)); n += sizeof(strings);
    b[4] = (unsigned char)(n-8);
    assert(A740ReadDmi(b,n,&d));
    assert(d.vendor == 1 && d.width == 64 && d.family == 35 && d.platform5x);
    assert(!A740ReadDmi(NULL,n,&d));
    assert(!A740ReadDmi(b,n,NULL));
    for (unsigned int i = 8; i < n; i++) {
        b[4] = (unsigned char)(i-8);
        assert(!A740ReadDmi(b,i,&d));
    }
    b[4] = (unsigned char)(n-8);
    b[n-8] = 'X';
    assert(A740ReadDmi(b,n,&d) && !d.vendor);
    b[9] = 255;
    assert(!A740ReadDmi(b,n,&d));
    return 0;
}
