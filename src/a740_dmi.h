#pragma once
/* Parse the bounded RawSMBIOSData payload. Accept one populated onboard
 * onboard device. Never copy arbitrary firmware strings to PnP. */
typedef struct {
    unsigned int vendor, width, family, platform5x;
} A740_DDR_INFO;

static int A740StringMatch(const unsigned char *p, unsigned int n, const char *s)
{
    unsigned int i;
    for (i = 0; i < n; i++) if (!s[i] || p[i] != (unsigned char)s[i]) return 0;
    return !s[n];
}

static int A740ReadDmi(const unsigned char *p, unsigned int n, A740_DDR_INFO *out)
{
    A740_DDR_INFO info = {0};
    unsigned int pos = 8, devices = 0;
    if (!p || !out || n < 12 || n > 65536 || p[6] || p[7] ||
        (unsigned int)p[4] + 256u * p[5] != n-8) return 0;
    while (pos + 4 <= n) {
        const unsigned char *r = p + pos;
        unsigned int end = pos + r[1], i, index = 1, mem = 0;
        if (r[1] < 4 || end + 2 > n) return 0;
        if (r[0] == 17 && r[1] >= 24 && (r[12] || r[13])) {
            if (++devices > 1) return 0;
            mem = 1;
            info.width = r[10] + 256u*r[11];
            if (info.width == 65535) info.width = 0;
            info.family = r[18];
        }
        i = end;
        while (end+1 < n && (p[end] || p[end+1])) ++end;
        if (end+1 >= n) return 0;
        while (i < end) {
            unsigned int start = i, len;
            while (i < end && p[i]) ++i;
            len = i - start;
            if (r[0] == 11 && A740StringMatch(p+start, len, "Memory: LPDDR5X, 64-bit, onboard"))
                info.platform5x = 1;
            if (mem && index == r[23]) {
                if (A740StringMatch(p+start, len, "Micron")) info.vendor = 1;
                if (A740StringMatch(p+start, len, "Samsung")) info.vendor = 2;
                if (A740StringMatch(p+start, len, "SK hynix")) info.vendor = 3;
                if (A740StringMatch(p+start, len, "CXMT")) info.vendor = 4;
            }
            ++index;
            ++i;
        }
        pos = end + 2;
        if (r[0] == 127) break;
    }
    if (!devices) return 0;
    *out = info;
    return 1;
}
