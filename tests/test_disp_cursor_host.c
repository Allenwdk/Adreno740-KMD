/* Link with src/disp_mpo.c and src/dp.c. Exercise the production register writers. */
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "../src/disp_cursor.h"
#include "../src/dp_hw_core.h"
#include "../src/disp_flip_sync.h"

#define BIT(n) (1u << (n))
#define PA 0x90000000u
#define PANEL 0x15000u
#define DP 0x17000u
#define FLUSH 0x18u
#define FETCH 0xfcu

static uint32_t mdp[0x90000 / 4];
static unsigned writes;
static uint32_t trigger;
#define REG(off) mdp[(off) / 4]

static uint32_t rd(void *ctx, uint32_t off)
{
    (void)ctx;
    assert(!(off & 3) && off < sizeof(mdp));
    return REG(off);
}

static void wr(void *ctx, uint32_t off, uint32_t val)
{
    (void)ctx;
    assert(!(off & 3) && off < sizeof(mdp));
    ++writes;
    if (off == PANEL + FLUSH || off == DP + FLUSH) {
        trigger = val;
        REG(off) |= val; /* pending until simulated latch */
    } else {
        REG(off) = val;
    }
}

static uint32_t dp_rd(void *ctx, A740_DP_MMIO_REGION region, uint32_t off)
{
    assert(region == A740_DP_MMIO_MDP);
    return rd(ctx, off);
}

static void dp_wr(void *ctx, A740_DP_MMIO_REGION region, uint32_t off, uint32_t val)
{
    assert(region == A740_DP_MMIO_MDP);
    wr(ctx, off, val);
}

static const A740_MPO_HW_IO io = {NULL, rd, wr, NULL};
static const A740_DP_HW_IO dio = {NULL, dp_rd, dp_wr, NULL, NULL, NULL};
static A740_CURSOR_SHAPE shape;

static void formats(void)
{
    uint8_t raw[20] = {0};
    uint32_t dst[128 * 128] = {0};
    raw[1] = 0x33;
    raw[2] = 0x22;
    raw[3] = 0x11;
    raw[4] = 0x80;
    raw[14] = 0xff;
    raw[17] = 0xff;
    assert(a740_cursor_shape(&shape, 2, raw + 1, 2, 2, 9, 1, 1));
    a740_cursor_upload(dst, &shape, 1);
    assert(dst[0] == 0x80112233 && dst[129] == 0xff0000ff && !dst[1]);
    for (unsigned flags = 0; flags <= 8; ++flags) {
        if (flags == 2) continue;
        /* Includes mono AND=XOR=1 and MaskedColor. Never approximate inversion. */
        assert(!a740_cursor_shape(&shape, flags, raw + 14, 1, 1, 4, 0, 0));
        assert(!shape.w && !shape.h);
    }
    assert(!a740_cursor_shape(&shape, 2, NULL, 1, 1, 4, 0, 0));
    assert(!a740_cursor_shape(&shape, 2, raw, 2, 2, 7, 0, 0));
    assert(!a740_cursor_shape(&shape, 2, raw, 1, 2, UINT_MAX, 0, 0));
    assert(!a740_cursor_shape(&shape, 2, raw, 1, 1, 4, 1, 0));
    for (unsigned n = 0; n <= 129; n += 129) {
        assert(!a740_cursor_shape(&shape, 2, raw, n, 1, 516, 0, 0));
        assert(!a740_cursor_shape(&shape, 2, raw, 1, n, 4, 0, 0));
    }
    assert(A740_CURSOR_STRIDE == 512 && A740_CURSOR_BYTES == 65536);
    assert(!a740_cursor_pool_valid(0) && !a740_cursor_pool_valid(1));
    assert(a740_cursor_pool_valid(0x3ffc0000) && !a740_cursor_pool_valid(0x3ffc1000));
    assert(!a740_cursor_pool_valid(0x40000000) && a740_cursor_pool_valid(0x80000000));
    assert(a740_cursor_pool_valid(0xfffc0000) && !a740_cursor_pool_valid(0xfffc1000));
    assert(!a740_cursor_pool_valid(UINT64_MAX));
}

static void geometry(void)
{
    static uint32_t src[128 * 128], dst[128 * 128];
    for (unsigned i = 0; i < 128 * 128; ++i) src[i] = 0xff000001 + i;
    A740_CURSOR_POS pos = {0};
    for (unsigned n = 1; n <= 128; ++n) {
        unsigned h = n == 128 ? 128 : (n * 3u) % 128u + 1;
        assert(a740_cursor_shape(&shape, 2, (uint8_t *)src, n, h, 512, n - 1, h - 1));
        for (unsigned rot = 1; rot <= 4; ++rot) {
            unsigned sw = rot % 2 ? 3048 : 2032, sh = rot % 2 ? 2032 : 3048;
            a740_cursor_move(&pos, 3, 77, 143);
            A740_CURSOR_PLAN p = a740_cursor_plan(&shape, pos, sw, sh, 3048, 2032, rot, 0, 0);
            assert(p.mask == 1);
            A740_CURSOR_SLICE r = p.slice[0];
            assert(r.w == (rot % 2 ? n : h) && r.h == (rot % 2 ? h : n));
            a740_cursor_upload(dst, &shape, rot);
            for (unsigned y = 0; y < h; ++y)
                for (unsigned x = 0; x < n; ++x) {
                    unsigned u = 77 + x, v = 143 + y;
                    unsigned px[] = {u, v, 3047 - u, 3047 - v};
                    unsigned py[] = {v, 2031 - u, 2031 - v, u};
                    unsigned dx = px[rot - 1] - r.dx, dy = py[rot - 1] - r.dy;
                    assert(dx < r.w && dy < r.h && dst[dy * 128 + dx] == src[y * 128 + x]);
                }
            assert(!a740_rot_needs_sw_transform(rot, 3048, 2032, 3048, 2032));
        }
    }
    assert(a740_cursor_shape(&shape, 2, (uint8_t *)src, 32, 48, 512, 10, 5));
    a740_cursor_move(&pos, 1, -10, -5); /* hotspot at source origin */
    A740_CURSOR_PLAN p = a740_cursor_plan(&shape, pos, 3048, 2032, 3048, 2032, 1, 0, 0);
    assert(p.mask == 1 && p.slice[0].sx == 10 && p.slice[0].sy == 5);
    assert(!p.slice[0].dx && !p.slice[0].dy && p.slice[0].w == 22 && p.slice[0].h == 43);
    /* Same source cloned to a letterboxed DP target. */
    p = a740_cursor_plan(&shape, pos, 3048, 2032, 3840, 2160, 1, 0, 1);
    assert(p.mask == 1 && p.slice[0].dx == 300 && p.slice[0].sx == 10);
    a740_cursor_move(&pos, 0, 500, 600);
    assert(pos.x == -10 && pos.y == -5);
    assert(!a740_cursor_plan(&shape, pos, 3048, 2032, 3048, 2032, 1, 0, 0).mask);
    int xs[] = {INT_MIN, -32, 3048, INT_MAX};
    int ys[] = {INT_MIN, -48, 2032, INT_MAX};
    for (unsigned i = 0; i < 4; ++i) {
        a740_cursor_move(&pos, 1, xs[i], 20);
        assert(!a740_cursor_plan(&shape, pos, 3048, 2032, 3048, 2032, 1, 0, 0).mask);
        a740_cursor_move(&pos, 1, 20, ys[i]);
        assert(!a740_cursor_plan(&shape, pos, 3048, 2032, 3048, 2032, 1, 0, 0).mask);
    }
    a740_cursor_move(&pos, 1, 3047, 2031);
    p = a740_cursor_plan(&shape, pos, 3048, 2032, 3048, 2032, 1, 0, 0);
    assert(p.slice[0].w == 1 && p.slice[0].h == 1);
}

/* Verify each clipped pixel at the seam against forward rotation, including
 * nonzero hotspots. Test both global panel and local DP coordinates. */
static void seam_pixels(void)
{
    for (unsigned rot = 1; rot <= 4; ++rot) {
        for (int split = 0; split <= 1; ++split) {
            unsigned sw = rot % 2 ? 100 : 60, sh = rot % 2 ? 60 : 100;
            A740_CURSOR_POS pos = {rot % 2 ? 39 : -7, rot % 2 ? -7 : 31, 1};
            A740_CURSOR_PLAN plan = a740_cursor_plan(&shape, pos, sw, sh, 100, 60, rot, 0, split);
            assert(plan.mask == (split ? 3u : 1u));
            unsigned covered = 0;
            for (unsigned y = 0; y < shape.h; ++y)
                for (unsigned x = 0; x < shape.w; ++x) {
                    int u = pos.x + (int)x, v = pos.y + (int)y;
                    if (u < 0 || v < 0 || u >= (int)sw || v >= (int)sh) continue;
                    int px[] = {u, v, 99 - u, 99 - v};
                    int py[] = {v, 59 - u, 59 - v, u};
                    unsigned sx[] = {x, y, shape.w - 1 - x, shape.h - 1 - y};
                    unsigned sy[] = {y, shape.w - 1 - x, shape.h - 1 - y, x};
                    int i = split && px[rot-1] >= 50;
                    A740_CURSOR_SLICE r = plan.slice[i];
                    unsigned dx = px[rot-1] - 50 * i - r.dx, dy = py[rot-1] - r.dy;
                    assert(dx < r.w && dy < r.h);
                    assert(r.sx + dx == sx[rot-1] && r.sy + dy == sy[rot-1]);
                    ++covered;
                }
            assert(covered == plan.slice[0].w * plan.slice[0].h + plan.slice[1].w * plan.slice[1].h);
        }
    }
}

static A740_MPO_PLANE_IN plane(unsigned layer, unsigned w, int ubwc)
{
    A740_MPO_PLANE_IN p = {0};
    p.enabled = p.rotation = 1;
    p.layer_index = layer;
    p.format = A740_MPO_FMT_A8R8G8B8;
    p.src_r = p.dst_r = p.surf_w = w;
    p.src_b = p.dst_b = p.surf_h = 2032;
    p.pitch_bytes = w * 4;
    p.bo_size = p.pitch_bytes * 2032;
    p.iova_base = 0x40000000u + layer * 0x04000000u;
    if (ubwc) {
        A740_DPU9_UBWC_LAYOUT l;
        assert(a740_dpu9_compute_ubwc4_rgb8888(w, 2032, &l));
        p.is_optimal = p.ubwc_active = 1;
        p.ubwc_pixel_offset = l.pixel_offset;
        p.pitch_bytes = p.ubwc_pixel_pitch = l.pixel_pitch;
        p.ubwc_flag_pitch = l.flag_pitch;
        p.bo_size = p.ubwc_total_bytes = l.total_bytes;
    }
    return p;
}

static void panel(void)
{
    A740_MPO_FRAME_PLAN frame;
    A740_MPO_PLANE_IN planes[4];
    A740_MPO_COMMIT_RESULT result;
    for (unsigned count = 1; count <= 4; ++count) {
        for (unsigned wide = 0; wide < BIT(count - 1); ++wide) {
            unsigned demand = count - 1;
            for (unsigned i = 0; i < count; ++i) {
                int full = (wide & BIT(i)) != 0;
                demand += full;
                planes[i] = plane(i, full || i == count - 1 ? 3048 : 640, i % 2);
            }
            for (unsigned set = 0; set < 2; ++set) {
                unsigned fail = UINT_MAX;
                int ok = a740_mpo_plan_frame_ex(planes, count, 3048, 2032, 1, 0, 0, set,
                                                set ? &frame : NULL, &fail, 1);
                assert(ok == (demand <= 3));
                if (!ok) assert(fail < count);
                if (!ok || !set) continue;
                assert(frame.pipe_count == 2 + demand);
                assert(!(frame.fetch_pipe_active & 0x38));
                assert(!(frame.sspp_flush_mask & (BIT(13) | BIT(14) | BIT(25))));
                for (unsigned j = 0; j < frame.pipe_count; ++j) {
                    assert(frame.pipes[j].pipe_id <= A740_PIPE_DMA2);
                    assert(frame.pipes[j].stage_idx < 4);
                }
            }
        }
    }
    assert(a740_mpo_plan_frame(planes, 4, 3048, 2032, 1, 0, 0, 1, &frame, NULL));
    assert((frame.fetch_pipe_active & 0x3f) == 0x3f); /* original PR would collide */

    A740_CURSOR_POS pos = {1510, 100, 1};
    A740_CURSOR_PLAN p = a740_cursor_plan(&shape, pos, 3048, 2032, 3048, 2032, 1, 0, 0);
    assert(p.mask == 1 && p.slice[0].w == 32); /* global source split */
    REG(PANEL + FETCH) = 3u << 16;
    REG(PANEL + FLUSH) = 3;
    assert(a740_cursor_commit(&io, 0, 1, &p, 0, PA));
    assert(trigger == (BIT(13) | BIT(6) | BIT(7) | BIT(17)));
    assert(!a740_dpu_is_flip_latched(REG(PANEL + FLUSH), 3, 2, 1, 1));
    assert(REG(0x2c010) == (100u << 16 | 1510));
    assert(REG(0x2c030) == 0x237ff && REG(0x2c034) == 0x03020001);
    assert(REG(0x2c024) == 512 && REG(0x2c004) == 0x00800080);
    assert(a740_cursor_pending_mask(0, 1) == trigger);
    unsigned before = writes;
    assert(!a740_cursor_commit(&io, 0, 1, &p, 1, PA + 65536));
    assert(writes == before && REG(0x2c014) == PA);
    REG(PANEL + FLUSH) = 0;
    pos.x = 1700;
    p = a740_cursor_plan(&shape, pos, 3048, 2032, 3048, 2032, 1, 0, 0);
    assert(a740_cursor_commit(&io, 0, 1, &p, 1, PA + 65536));
    assert(trigger == BIT(13) && REG(0x2c014) == PA + 65536);
    for (unsigned i = 0; i < 3; ++i) planes[i] = plane(i, 640, i % 2);
    assert(a740_mpo_plan_frame_ex(planes, 4, 3048, 2032, 1, 0, 0, 1, &frame, NULL, 1));
    a740_mpo_commit_plan_ex(&io, &frame, NULL, 0, 0, &result, 1);
    assert(result.full_reconfig && !(result.flush_written & BIT(13)));
    assert(REG(PANEL + FETCH) == (frame.fetch_pipe_active | BIT(4)));
    assert(REG(PANEL + 0xb8) == 6 && REG(PANEL + 0xbc) == 6);
    assert(REG(0x44080) == 0x600 && REG(0x45080) == 0x600);
    assert(REG(0x44084) == 0xff0000 && REG(0x45000) == (BIT(31) | 0x3e));
    assert(REG(0x2c014) == PA + 65536);
    REG(PANEL + FLUSH) = 0;
    A740_CURSOR_PLAN hide = {0};
    assert(a740_cursor_commit(&io, 0, 1, &hide, 1, 0));
    assert(REG(PANEL + FETCH) == frame.fetch_pipe_active && !REG(PANEL + 0xb8));
    assert(REG(0x45000) == (BIT(31) | 0x1e));
    assert(trigger == (BIT(6) | BIT(7) | BIT(17)));
    assert(REG(PANEL + FLUSH) & a740_cursor_pending_mask(0, 1));
    before = writes;
    assert(!a740_cursor_commit(&io, 0, 1, &p, 0, PA));
    assert(writes == before);
}

static void external(A740_DP_TIMING timing, int dual)
{
    uint32_t w = timing.h_active, h = timing.v_active;
    assert(a740_dpu9_dp_needs_dual_lm(&timing) == dual);
    assert(!a740_dpu9_dp_setup_pipeline(&dio, &timing, 0xb0000000, w * 4));
    uint32_t primary = REG(DP + FETCH);
    assert(primary == (BIT(18) | (dual ? BIT(19) : 0)));
    REG(DP + FLUSH) = 0;
    A740_CURSOR_POS pos = {(int)w / 2 - 13, -7, 1};
    A740_CURSOR_PLAN p = a740_cursor_plan(&shape, pos, w, h, w, h, 1, 0, dual);
    assert(p.mask == (dual ? 3u : 1u));
    assert(a740_cursor_commit(&io, 1, dual, &p, 0, PA));
    assert(trigger == (BIT(8) | BIT(17) | BIT(14) | (dual ? BIT(9) | BIT(25) : 0)));
    assert(trigger == a740_cursor_pending_mask(1, dual));
    assert(REG(DP + FETCH) == (primary | BIT(5) | (dual ? BIT(3) : 0)));
    assert(REG(DP + 0xc0) == 0x20 && REG(0x46020) == 0x600);
    assert(REG(0x2e008) == (7u << 16));
    assert(REG(0x2e000) == ((41u << 16) | (dual ? 13 : 32)));
    if (dual) {
        assert(REG(DP + 0x7c) == 0x20 && REG(0x47020) == 0x600);
        assert(REG(0x2a008) == ((7u << 16) | 13) && REG(0x2a010) == 0);
        assert(REG(0x2a000) == ((41u << 16) | 19));
        assert(REG(0x2a014) == PA);
    }
    A740_DPU9_UBWC_LAYOUT l;
    assert(a740_dpu9_compute_ubwc4_rgb8888(w, h, &l));
    a740_dpu9_dp_flip_dual_ubwc(&dio, 0x40000000, l.pixel_offset, l.pixel_pitch,
        l.flag_pitch, w, h, a740_dpu9_src_format_for_d3d(22, 0, 1), 16, dual, 1);
    assert(trigger == (BIT(2) | (dual ? BIT(18) : 0)));
    assert(REG(0x2e014) == PA && REG(0x2c014) == PA + 65536);
    REG(DP + FLUSH) = 0;
    pos.x = (int)w - 1;
    A740_CURSOR_PLAN right = a740_cursor_plan(&shape, pos, w, h, w, h, 1, 0, dual);
    assert(a740_cursor_commit(&io, 1, dual, &right, p.mask, PA));
    assert(REG(DP + FETCH) == (primary | (dual ? BIT(3) : BIT(5))));
    assert(REG(dual ? 0x2a010 : 0x2e010) == (dual ? w / 2 : w) - 1);
    REG(DP + FLUSH) = 0;
    A740_CURSOR_PLAN hide = {0};
    assert(a740_cursor_commit(&io, 1, dual, &hide, right.mask, 0));
    assert(REG(DP + FETCH) == primary && !REG(DP + 0xc0) && !REG(DP + 0x7c));
    unsigned before = writes;
    assert(a740_cursor_commit(&io, 1, dual, &hide, 0, 0) && writes == before);
}

int main(void)
{
    formats();
    geometry();
    seam_pixels();
    panel();
    external((A740_DP_TIMING){1920,280,88,44,1080,45,4,5,148500,60,1,1}, 0);
    external((A740_DP_TIMING){3840,560,176,88,2160,90,8,10,594000,60,1,1}, 1);
    external((A740_DP_TIMING){1920,280,88,44,1080,45,4,5,594000,240,1,1}, 1);
    puts("PASS: DPU9 cursor geometry, formats, MPO reservations, DP/DSI routing and flushes");
    return 0;
}
