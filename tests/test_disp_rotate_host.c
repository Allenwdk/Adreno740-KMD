/*
 * Host unit test (ASan + UBSan) for WDDM 2.7 display rotation helpers & 32x32 tiled rotator.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/disp_rotate.h"

static uint32_t g_tile[32][32];

static uint32_t make_px(uint32_t x, uint32_t y)
{
    return 0xFF000000u | ((y & 0xFFFu) << 12) | (x & 0xFFFu);
}

static void test_enum_and_cofunc(void)
{
    /* Base values */
    assert(a740_rot_normalize(0u) == A740_ROT_IDENTITY);
    assert(a740_rot_normalize(1u) == A740_ROT_IDENTITY);
    assert(a740_rot_normalize(2u) == A740_ROT_90);
    assert(a740_rot_normalize(3u) == A740_ROT_180);
    assert(a740_rot_normalize(4u) == A740_ROT_270);
    assert(a740_rot_normalize(255u) == A740_ROT_IDENTITY);
    /* Offset variants (5..16) */
    assert(a740_rot_normalize(5u) == A740_ROT_IDENTITY);
    assert(a740_rot_normalize(6u) == A740_ROT_90);
    assert(a740_rot_normalize(7u) == A740_ROT_180);
    assert(a740_rot_normalize(8u) == A740_ROT_270);

    /* Cofunctional source mode masks (bdd_dmm.cxx: native landscape source mode across all rotations) */
    assert(a740_rot_source_mode_mask(A740_ROT_UNPINNED) == A740_SRC_MODE_LANDSCAPE);
    assert(a740_rot_source_mode_mask(A740_ROT_UNINITIALIZED) == A740_SRC_MODE_LANDSCAPE);
    assert(a740_rot_source_mode_mask(A740_ROT_IDENTITY) == A740_SRC_MODE_LANDSCAPE);
    assert(a740_rot_source_mode_mask(A740_ROT_180) == A740_SRC_MODE_LANDSCAPE);
    assert(a740_rot_source_mode_mask(A740_ROT_90) == A740_SRC_MODE_LANDSCAPE);
    assert(a740_rot_source_mode_mask(A740_ROT_270) == A740_SRC_MODE_LANDSCAPE);

    /* Cofunctional rotation support masks (all 4 rotations cofunctional with native panel mode) */
    assert(a740_rot_support_mask(0, 0, 0) == A740_ROT_SUP_ALL);
    assert(a740_rot_support_mask(1, 3048, 2032) == A740_ROT_SUP_ALL);
    assert(a740_rot_support_mask(1, 2032, 3048) == A740_ROT_SUP_ALL);

    /* Pre-rotated vs unrotated detection */
    assert(a740_rot_needs_sw_transform(A740_ROT_IDENTITY, 3048, 2032, 3048, 2032) == 0u);
    assert(a740_rot_needs_sw_transform(A740_ROT_90, 2032, 3048, 3048, 2032) == A740_ROT_90);
    assert(a740_rot_needs_sw_transform(A740_ROT_270, 2032, 3048, 3048, 2032) == A740_ROT_270);
    /* DWM pre-rotated into panel landscape dimensions -> zero-copy direct flip for all 4 angles */
    assert(a740_rot_needs_sw_transform(A740_ROT_90, 3048, 2032, 3048, 2032) == 0u);
    assert(a740_rot_needs_sw_transform(A740_ROT_180, 3048, 2032, 3048, 2032) == 0u);
    assert(a740_rot_needs_sw_transform(A740_ROT_270, 3048, 2032, 3048, 2032) == 0u);
}

static void test_rot_exact(uint32_t fb_w, uint32_t fb_h, uint32_t rot)
{
    uint32_t src_w = (rot == A740_ROT_180) ? fb_w : fb_h;
    uint32_t src_h = (rot == A740_ROT_180) ? fb_h : fb_w;
    uint32_t src_pitch = (src_w + 5u) * 4u; /* non-trivial stride padding */
    uint32_t fb_pitch  = (fb_w + 3u) * 4u;

    uint8_t *src = (uint8_t *)calloc((size_t)src_h, src_pitch);
    uint8_t *dst = (uint8_t *)calloc((size_t)fb_h, fb_pitch);
    uint8_t *sh  = (uint8_t *)calloc((size_t)fb_h, fb_pitch);
    assert(src && dst && sh);

    for (uint32_t sy = 0; sy < src_h; sy++) {
        uint32_t *row = (uint32_t *)(src + (size_t)sy * src_pitch);
        for (uint32_t sx = 0; sx < src_w; sx++) {
            row[sx] = make_px(sx, sy);
        }
    }

    uint32_t spans1 = a740_rot_blit_32x32(
        rot, src, src_w, src_h, src_pitch,
        dst, sh, fb_w, fb_h, fb_pitch,
        1, 0, 0, NULL, NULL, NULL, g_tile);
    assert(spans1 > 0u);

    /* Second identical pass with force_all=0 must skip every tile row */
    uint32_t spans2 = a740_rot_blit_32x32(
        rot, src, src_w, src_h, src_pitch,
        dst, sh, fb_w, fb_h, fb_pitch,
        0, 0, 0, NULL, NULL, NULL, g_tile);
    assert(spans2 == 0u);

    /* Verify every single pixel matches Microsoft KMDOD rotation equations */
    for (uint32_t py = 0; py < fb_h; py++) {
        const uint32_t *drow = (const uint32_t *)(dst + (size_t)py * fb_pitch);
        for (uint32_t px = 0; px < fb_w; px++) {
            uint32_t sx, sy;
            if (rot == A740_ROT_90) {
                sx = (fb_h - 1u) - py;
                sy = px;
            } else if (rot == A740_ROT_270) {
                sx = py;
                sy = (fb_w - 1u) - px;
            } else {
                sx = (fb_w - 1u) - px;
                sy = (fb_h - 1u) - py;
            }
            assert(drow[px] == make_px(sx, sy));
        }
    }

    /* Modify 1 pixel and verify only 1 tile-row is rewritten */
    ((uint32_t *)(src + (size_t)7u * src_pitch))[11u] = 0xFF123456u;
    uint32_t spans3 = a740_rot_blit_32x32(
        rot, src, src_w, src_h, src_pitch,
        dst, sh, fb_w, fb_h, fb_pitch,
        0, 0, 0, NULL, NULL, NULL, g_tile);
    assert(spans3 == 1u);

    free(src);
    free(dst);
    free(sh);
}

static void test_rgba_and_lut(void)
{
    uint32_t lut_r[256], lut_g[256], lut_b[256];
    for (uint32_t i = 0; i < 256u; i++) {
        lut_r[i] = (255u - i) << 16;
        lut_g[i] = i << 8;
        lut_b[i] = (i >> 1);
    }
    uint32_t src_px[4] = { 0xFF112233u, 0xFF445566u, 0xFF778899u, 0xFFAABBCCu }; /* 2x2 RGBA: R=0x33,G=0x22,B=0x11 */
    uint32_t dst_px[4] = { 0 };
    a740_rot_blit_32x32(
        A740_ROT_90, (const uint8_t *)src_px, 2u, 2u, 8u,
        (uint8_t *)dst_px, NULL, 2u, 2u, 8u,
        1, 1, 1, lut_r, lut_g, lut_b, g_tile);
    /* Logical (0,0) = 0xFF112233 (R=0x33,G=0x22,B=0x11) -> physical (px=0, py=1) = dst_px[2] */
    uint32_t expected = 0xFF000000u | ((255u - 0x33u) << 16) | (0x22u << 8) | (0x11u >> 1);
    assert(dst_px[2] == expected);
}

int main(void)
{
    test_enum_and_cofunc();
    /* Odd non-multiple-of-32 dimensions */
    test_rot_exact(73u, 45u, A740_ROT_90);
    test_rot_exact(73u, 45u, A740_ROT_180);
    test_rot_exact(73u, 45u, A740_ROT_270);
    /* Full Xiaomi Pad 6S Pro resolution (3048x2032) */
    test_rot_exact(3048u, 2032u, A740_ROT_90);
    test_rot_exact(3048u, 2032u, A740_ROT_180);
    test_rot_exact(3048u, 2032u, A740_ROT_270);
    test_rgba_and_lut();
    printf("PASS: test_disp_rotate_host (all orientations, 3048x2032, dirty-tile, RGBA+LUT)\n");
    return 0;
}
