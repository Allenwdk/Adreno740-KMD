#include <assert.h>
#include "../src/a740_memory.h"

int main(void)
{
    assert(A740_DDR_REPORTED_HZ == 8448000000ULL);
    assert(A740_DDR_MAX_HZ == 8448000000ULL);
    assert(A740_DDR_CLOCK_HZ * 2ULL / 1000000ULL == 8448ULL);
    assert(A740_DDR_PEAK_BYTES_PER_SEC == 67584000000ULL);
    return 0;
}
