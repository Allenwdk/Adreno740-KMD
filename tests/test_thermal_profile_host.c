#include <assert.h>
#include <stdio.h>
#include "../src/a740_sched.h"

static void test_profile(uint32_t id, int32_t trip0, int32_t trip1, int32_t hyst, uint32_t cap)
{
    const A740_GPU_THERMAL_PROFILE *p = A740GpuThermalGetProfile(id);
    assert(p->trip0_mc == trip0 && p->trip1_mc == trip1 && p->trip1_mc <= 100000);
    assert(p->hyst_mc == hyst && p->trip0_max_cool == cap);

    A740_GPU_THERMAL_STATE st;
    uint32_t cool;
    A740GpuThermalReset(&st);
    assert(!A740GpuThermalStepProfile(&st, trip0 - 1, 0, id, &cool));
    assert(!st.trip0_active && cool == 0);
    for (uint32_t i = 0; i < 9; ++i) {
        assert(A740GpuThermalStepProfile(&st, trip0 + (int32_t)i * 500, (i + 1) * 100, id, &cool));
        assert(st.trip0_active && !st.trip1_active && cool == (i < cap ? i + 1 : cap));
    }
    A740GpuThermalStepProfile(&st, trip0 - hyst, 901, id, &cool);
    assert(st.trip0_active && cool == cap);
    A740GpuThermalStepProfile(&st, trip0 - hyst - 1, 902, id, &cool);
    assert(!st.trip0_active && cool == cap);

    A740GpuThermalReset(&st);
    A740GpuThermalStepProfile(&st, trip1 - 1, 0, id, &cool);
    assert(!st.trip1_active && cool == 1);
    A740GpuThermalStepProfile(&st, trip1, 99, id, &cool);
    assert(st.trip1_active && cool == 1);
    for (uint32_t i = 1; i <= 8; ++i) {
        A740GpuThermalStepProfile(&st, trip1, i * 100, id, &cool);
        assert(st.trip1_active && cool == (i < 7 ? i + 1 : 7));
    }
    assert(cool == A740_GPU_MAX_COOL_STATE && cool == 7);
    A740GpuThermalStepProfile(&st, trip1 - hyst, 801, id, &cool);
    assert(st.trip1_active);
    A740GpuThermalStepProfile(&st, trip1 - hyst - 1, 802, id, &cool);
    assert(!st.trip1_active && st.trip0_active);
}

static void test_switch(void)
{
    A740_GPU_THERMAL_STATE st;
    uint32_t cool;
    A740GpuThermalReset(&st);
    for (unsigned i = 0; i < 7; ++i)
        A740GpuThermalStep(&st, 102000, i * 100, &cool);
    assert(cool == 7);
    A740GpuThermalStepProfile(&st, 100000, 700, 2, &cool);
    assert(st.trip1_active && cool == 7);
    A740GpuThermalStepProfile(&st, 99000, 701, 1, &cool);
    assert(st.trip1_active && cool == 7);
    /* Switch within 100 ms, inside the new hot trip's hysteresis band. */
    A740GpuThermalStepProfile(&st, 99000, 702, 2, &cool);
    assert(st.trip0_active && !st.trip1_active && cool == 2);
    A740GpuThermalStep(&st, 93000, 703, &cool);
    assert(st.profile == 0 && st.trip1_active && cool == 2);
    A740GpuThermalStepProfile(&st, 93000, 704, 2, &cool);
    assert(!st.trip0_active && !st.trip1_active && cool == 2);
    A740GpuThermalStepProfile(&st, 93000, 800, 2, &cool);
    assert(cool == 1);
    A740GpuThermalStepProfile(&st, 93000, 900, 2, &cool);
    assert(cool == 0);
    A740GpuThermalStepProfile(&st, 93000, 901, UINT32_MAX, &cool);
    assert(st.profile == 0 && st.trip1_active && cool == 1);

    /* A cold-to-hot switch after a long idle still takes just one step. */
    A740GpuThermalReset(&st);
    A740GpuThermalStepProfile(&st, 93000, 0, 2, &cool);
    A740GpuThermalStepProfile(&st, 93000, 500, 0, &cool);
    assert(st.trip1_active && cool == 1);
    A740GpuThermalStepProfile(&st, 93000, 599, 0, &cool);
    assert(cool == 1);
    A740GpuThermalStepProfile(&st, 93000, 600, 0, &cool);
    assert(cool == 2);
}

int main(void)
{
    test_profile(0, 85000, 90000, 2000, 4);
    test_profile(1, 90000, 95000, 3000, 3);
    test_profile(2, 95000, 100000, 4000, 2);
    test_profile(3, 85000, 90000, 2000, 4);
    test_profile(UINT32_MAX, 85000, 90000, 2000, 4);
    test_switch();
    puts("GPU thermal profiles passed");
    return 0;
}
