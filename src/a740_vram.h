#pragma once
/* SGVR v1 firmware-owned reservation. Never map it in this driver. */
#define A740_VRAM_BASE_8GB 0x940000000ULL
#define A740_VRAM_BASE_LARGE 0xA40000000ULL
#define A740_VRAM_SIZE 0x08000000ULL
#define A740_RESERVATION_RECORD_LENGTH 52U

static unsigned long long A740ReservationBase(const unsigned char *p, unsigned int n)
{
    /* SGVR record: fixed format, version, checksum and address/size. */
    static const unsigned char header[] = {
        'S','G','V','R',52,0,0,0,1,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,'V','R','A','M',1,0,0,0
    };
    unsigned long long base = 0;
    unsigned int i, sum = 0;
    if (!p || n != A740_RESERVATION_RECORD_LENGTH) return 0;
    for (i = 0; i < sizeof(header); i++) {
        if (i < 9 && p[i] != header[i]) return 0;
    }
    for (i = 0; i < 8; i++) {
        base |= (unsigned long long)p[36+i] << (8*i);
        if (p[44+i] != (unsigned char)(A740_VRAM_SIZE >> (8*i))) return 0;
    }
    for (i = 0; i < n; i++) sum += p[i];
    if ((sum & 255u) || (base != A740_VRAM_BASE_8GB && base != A740_VRAM_BASE_LARGE)) return 0;
    return base;
}

static int A740OutsideRam(unsigned long long base, unsigned long long start, unsigned long long bytes)
{
    if (!bytes || start > ~0ULL - bytes) return 0;
    return start >= base + A740_VRAM_SIZE || start + bytes <= base;
}
