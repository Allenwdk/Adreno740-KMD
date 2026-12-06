/*
 * disp_rotate.h - Pure portable WDDM 2.7 display rotation helpers & L1-tiled
 * 32x32 framebuffer pixel rotator for Xiaomi Pad 6S Pro (SM8550, 3048x2032).
 *
 * Shared between disp.c (WDDM 2.7 ARM64 KMD) and tests/test_disp_rotate_host.c
 * (macOS/Linux ASan+UBSan host unit tests).
 *
 * WDDM D3DKMDT_VIDPN_PRESENT_PATH_ROTATION convention (Microsoft KMDOD bltfuncs.cxx):
 *   - D3DKMDT_VPPR_IDENTITY  (1): 0 deg   (3048x2032 -> 3048x2032)
 *   - D3DKMDT_VPPR_ROTATE90  (2): 90 CCW  (2032x3048 -> 3048x2032):
 *       physical (px, py) reads logical sx = (fb_h - 1) - py, sy = px
 *   - D3DKMDT_VPPR_ROTATE180 (3): 180 deg (3048x2032 -> 3048x2032):
 *       physical (px, py) reads logical sx = (fb_w - 1) - px, sy = (fb_h - 1) - py
 *   - D3DKMDT_VPPR_ROTATE270 (4): 270 CCW (2032x3048 -> 3048x2032):
 *       physical (px, py) reads logical sx = py, sy = (fb_w - 1) - px
 */
#ifndef A740_DISP_ROTATE_H
#define A740_DISP_ROTATE_H

#include <stdint.h>
#include <stddef.h>

#define A740_ROT_UNINITIALIZED 0u
#define A740_ROT_IDENTITY      1u
#define A740_ROT_90            2u
#define A740_ROT_180           3u
#define A740_ROT_270           4u
#define A740_ROT_UNPINNED      255u

/* Bitmasks for cofunctional VidPN source modes */
#define A740_SRC_MODE_LANDSCAPE 1u
#define A740_SRC_MODE_PORTRAIT  2u
#define A740_SRC_MODE_BOTH      (A740_SRC_MODE_LANDSCAPE | A740_SRC_MODE_PORTRAIT)

/* Bitmasks for cofunctional D3DKMDT_VIDPN_PRESENT_PATH_ROTATION_SUPPORT */
#define A740_ROT_SUP_IDENTITY   1u
#define A740_ROT_SUP_90         2u
#define A740_ROT_SUP_180        4u
#define A740_ROT_SUP_270        8u
#define A740_ROT_SUP_ALL        (A740_ROT_SUP_IDENTITY | A740_ROT_SUP_90 | A740_ROT_SUP_180 | A740_ROT_SUP_270)

/*
 * Normalize D3DKMDT_VIDPN_PRESENT_PATH_ROTATION (including path-independent
 * offset enum values 5..16) to content rotation 1..4.
 * Uninitialized / unpinned / out-of-range values return A740_ROT_IDENTITY (1).
 */
static inline uint32_t a740_rot_normalize(uint32_t vppr)
{
    if (vppr >= 1u && vppr <= 16u) {
        return ((vppr - 1u) & 3u) + 1u;
    }
    return A740_ROT_IDENTITY;
}

static inline int a740_rot_is_pinned(uint32_t vppr)
{
    return (vppr >= 1u && vppr <= 16u) ? 1 : 0;
}

static inline int a740_rot_is_portrait(uint32_t vppr)
{
    uint32_t r = a740_rot_normalize(vppr);
    return (r == A740_ROT_90 || r == A740_ROT_270) ? 1 : 0;
}

/*
 * Determine which source mode orientations are cofunctional with PathRot.
 * Per Microsoft WDDM KMDOD (bdd_dmm.cxx) and WDDM 1.2+ Smooth Rotation spec,
 * VidPN source modes stay in native panel dimensions (3048x2032) across all
 * path rotations (0/90/180/270) while dxgkrnl/Win32 exposes rotated 2032x3048
 * modes automatically via RotationSupport.{Identity,Rotate90,Rotate180,Rotate270}.
 */
static inline uint32_t a740_rot_source_mode_mask(uint32_t path_rot)
{
    (void)path_rot;
    return A740_SRC_MODE_LANDSCAPE;
}

/*
 * Determine which RotationSupport flags are cofunctional with a (possibly pinned) source mode.
 * Always advertise all 4 rotations (0/90/180/270) for native panel source modes per bdd_dmm.cxx.
 */
static inline uint32_t a740_rot_support_mask(int has_pinned_src, uint32_t src_w, uint32_t src_h)
{
    (void)has_pinned_src;
    (void)src_w;
    (void)src_h;
    return A740_ROT_SUP_ALL;
}

/*
 * Decide whether KMD must apply software pixel rotation before scanning out to the
 * native landscape panel framebuffer (panel_w x panel_h, e.g. 3048x2032).
 *
 * Returns 0 if no rotation is needed (either IDENTITY, or DWM already pre-rotated
 * a 90/270 desktop into a panel_w x panel_h landscape primary surface).
 * Otherwise returns A740_ROT_90 / A740_ROT_180 / A740_ROT_270.
 */
static inline uint32_t a740_rot_needs_sw_transform(
    uint32_t active_rot,
    uint32_t src_w,
    uint32_t src_h,
    uint32_t panel_w,
    uint32_t panel_h
)
{
    uint32_t r = a740_rot_normalize(active_rot);
    if (r == A740_ROT_IDENTITY) {
        return 0u;
    }
    if (r == A740_ROT_90 || r == A740_ROT_270) {
        /* If primary dimensions already match native landscape panel (and panel is non-square),
         * DWM pre-rotated into panel orientation: scan out directly without double-rotating. */
        if (panel_w != panel_h && src_w == panel_w && src_h == panel_h) {
            return 0u;
        }
        return r;
    }
    /* A740_ROT_180 */
    return A740_ROT_180;
}

static inline uint32_t a740_rot_map_pixel(
    uint32_t px_val,
    int is_rgba,
    int lut_active,
    const uint32_t *lut_r,
    const uint32_t *lut_g,
    const uint32_t *lut_b
)
{
    if (is_rgba) {
        if (!lut_active) {
            return (px_val & 0xFF00FF00u) | ((px_val & 0x00FF0000u) >> 16) | ((px_val & 0x000000FFu) << 16);
        }
        return (px_val & 0xFF000000u) |
               lut_r[px_val & 0xFFu] |
               lut_g[(px_val >> 8) & 0xFFu] |
               lut_b[(px_val >> 16) & 0xFFu];
    }
    if (!lut_active) {
        return px_val;
    }
    return (px_val & 0xFF000000u) |
           lut_r[(px_val >> 16) & 0xFFu] |
           lut_g[(px_val >> 8) & 0xFFu] |
           lut_b[px_val & 0xFFu];
}

/*
 * Cache-blocked 32x32 tiled rotator: transforms logical source buffer (src_w x src_h)
 * into physical landscape framebuffer (fb_w x fb_h) with sequential 128-byte WC writes
 * per tile row and optional shadow-buffer dirty-tile skipping.
 *
 * Caller provides tile_buf[32][32] (4 KiB scratch, e.g. static buffer under g_ScanLock)
 * so this uses near-zero kernel stack.
 *
 * Returns number of dirty tile-rows written to dst_fb.
 */
static inline uint32_t a740_rot_blit_32x32(
    uint32_t rot,
    const uint8_t *src,
    uint32_t src_w,
    uint32_t src_h,
    uint32_t src_pitch,
    uint8_t *dst_fb,
    uint8_t *shadow,
    uint32_t fb_w,
    uint32_t fb_h,
    uint32_t fb_pitch,
    int force_all,
    int is_rgba,
    int lut_active,
    const uint32_t *lut_r,
    const uint32_t *lut_g,
    const uint32_t *lut_b,
    uint32_t tile_buf[32][32]
)
{
    uint32_t dirty_spans = 0u;
    uint32_t ty, tx;
    int need_xform = (is_rgba || lut_active) ? 1 : 0;

    if (src == NULL || dst_fb == NULL || src_pitch < 4u || fb_pitch < 4u || fb_w == 0u || fb_h == 0u) {
        return 0u;
    }
    if (rot != A740_ROT_90 && rot != A740_ROT_180 && rot != A740_ROT_270) {
        return 0u;
    }

    for (ty = 0u; ty < fb_h; ty += 32u) {
        uint32_t th = (fb_h - ty < 32u) ? (fb_h - ty) : 32u;
        for (tx = 0u; tx < fb_w; tx += 32u) {
            uint32_t tw = (fb_w - tx < 32u) ? (fb_w - tx) : 32u;
            uint32_t r, c;

            if (rot == A740_ROT_90) {
                /* Physical (px, py) <- Logical (sx = (fb_h - 1) - py, sy = px).
                 * Outer loop over c (px -> sy) keeps source row pointer fixed for all r in tile! */
                for (c = 0u; c < tw; c++) {
                    uint32_t sy = tx + c;
                    if (sy >= src_h) {
                        for (r = 0u; r < th; r++) tile_buf[r][c] = 0u;
                        continue;
                    }
                    const uint32_t *srow = (const uint32_t *)(src + (size_t)sy * src_pitch);
                    for (r = 0u; r < th; r++) {
                        uint32_t sx = (fb_h - 1u) - (ty + r);
                        uint32_t v = (sx < src_w) ? srow[sx] : 0u;
                        if (need_xform) {
                            v = a740_rot_map_pixel(v, is_rgba, lut_active, lut_r, lut_g, lut_b);
                        }
                        tile_buf[r][c] = v;
                    }
                }
            } else if (rot == A740_ROT_270) {
                /* Physical (px, py) <- Logical (sx = py, sy = (fb_w - 1) - px). */
                for (c = 0u; c < tw; c++) {
                    uint32_t sy = (fb_w - 1u) - (tx + c);
                    if (sy >= src_h) {
                        for (r = 0u; r < th; r++) tile_buf[r][c] = 0u;
                        continue;
                    }
                    const uint32_t *srow = (const uint32_t *)(src + (size_t)sy * src_pitch);
                    for (r = 0u; r < th; r++) {
                        uint32_t sx = ty + r;
                        uint32_t v = (sx < src_w) ? srow[sx] : 0u;
                        if (need_xform) {
                            v = a740_rot_map_pixel(v, is_rgba, lut_active, lut_r, lut_g, lut_b);
                        }
                        tile_buf[r][c] = v;
                    }
                }
            } else {
                /* A740_ROT_180: Physical (px, py) <- Logical (sx = (fb_w - 1) - px, sy = (fb_h - 1) - py). */
                for (r = 0u; r < th; r++) {
                    uint32_t sy = (fb_h - 1u) - (ty + r);
                    if (sy >= src_h) {
                        for (c = 0u; c < tw; c++) tile_buf[r][c] = 0u;
                        continue;
                    }
                    const uint32_t *srow = (const uint32_t *)(src + (size_t)sy * src_pitch);
                    for (c = 0u; c < tw; c++) {
                        uint32_t sx = (fb_w - 1u) - (tx + c);
                        uint32_t v = (sx < src_w) ? srow[sx] : 0u;
                        if (need_xform) {
                            v = a740_rot_map_pixel(v, is_rgba, lut_active, lut_r, lut_g, lut_b);
                        }
                        tile_buf[r][c] = v;
                    }
                }
            }

            /* Flush tile rows sequentially (128-byte WC bursts) with optional shadow dirty-check */
            for (r = 0u; r < th; r++) {
                size_t row_off = (size_t)(ty + r) * fb_pitch + (size_t)tx * 4u;
                const uint32_t *trow = tile_buf[r];
                if (shadow != NULL) {
                    uint32_t *sh_ptr = (uint32_t *)(shadow + row_off);
                    if (!force_all) {
                        uint32_t eq = 1u;
                        for (c = 0u; c < tw; c++) {
                            if (sh_ptr[c] != trow[c]) {
                                eq = 0u;
                                break;
                            }
                        }
                        if (eq) {
                            continue;
                        }
                    }
                    for (c = 0u; c < tw; c++) {
                        sh_ptr[c] = trow[c];
                    }
                }
                {
                    uint32_t *fb_ptr = (uint32_t *)(dst_fb + row_off);
                    for (c = 0u; c < tw; c++) {
                        fb_ptr[c] = trow[c];
                    }
                }
                dirty_spans++;
            }
        }
    }
    return dirty_spans;
}

#endif /* A740_DISP_ROTATE_H */
