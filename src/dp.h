/*
 * dp.h - Mainline-based SM8550 DisplayPort Alt-Mode controller + QMP Combo PHY + PS5169 Retimer
 *
 * Strictly follows Linux mainline drivers:
 *   - drivers/gpu/drm/msm/dp/dp_reg.h & dp_ctrl.c & dp_aux.c (qcom,sm8550-dp @ 0x0AE90000)
 *   - drivers/phy/qualcomm/phy-qcom-qmp-combo.c (qcom,sm8550-qmp-usb3-dp-phy @ 0x088E9000)
 *   - drivers/usb/typec/mux/ps5169.c (parade,ps5169 @ QUP1 SE0 0x00A80000 I2C 0x28, RST GPIO 7)
 *
 * Host-testable pure C core (usable in both Windows ARM64 KMD and ASan/UBSan host tests).
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

/* SM8550 Hardware Base Addresses (verified from live sheng DT & sm8550.dtsi) */
#define SM8550_PA_DP_AHB            0x0AE90000ULL  /* 0x200 */
#define SM8550_PA_DP_AUX            0x0AE90200ULL  /* 0x200 */
#define SM8550_PA_DP_LINK           0x0AE90400ULL  /* 0xC00 */
#define SM8550_PA_DP_P0             0x0AE91000ULL  /* 0x400 */
#define SM8550_PA_DP_P1             0x0AE91400ULL  /* 0x400 */
#define SM8550_SZ_DP_ALL            0x00002000U

#define SM8550_DP_AUX_OFFSET        0x00000200U
#define SM8550_DP_LINK_OFFSET       0x00000400U
#define SM8550_DP_P0_OFFSET         0x00001000U
#define SM8550_DP_P1_OFFSET         0x00001400U

#define SM8550_PA_QMP_COMBO_PHY     0x088E8000ULL
#define SM8550_SZ_QMP_COMBO_PHY     0x00003000U

#define SM8550_PA_QUP1_SE0_I2C      0x00A80000ULL  /* PS5169 retimer bus */
#define SM8550_SZ_QUP1_SE0_I2C      0x00004000U
#define SHENG_PS5169_I2C_ADDR       0x28U
#define SHENG_PS5169_RST_GPIO       7U             /* Active-low TLMM GPIO 7 */

/* SM8550 DP Controller register offsets (from Linux mainline drm/msm/dp/dp_reg.h) */
#define DP_REG_HW_VERSION           0x0000U
#define DP_REG_SW_RESET             0x0010U
#define DP_REG_PHY_CTRL             0x0014U
#define DP_REG_CLK_CTRL             0x0018U
#define DP_REG_CLK_ACTIVE           0x001CU
#define DP_REG_INTR_STATUS          0x0020U
#define DP_REG_INTR_STATUS2         0x0024U
#define DP_REG_INTR_STATUS3         0x0028U
#define DP_REG_HPD_CTRL             0x0000U  /* Relative to AUX block (0x200) -> 0x200? Wait: HPD is in AUX! */
#define DP_AUX_HPD_CTRL             0x0000U  /* 0x0AE90200 + 0x000 */
#define DP_AUX_HPD_INT_STATUS       0x0004U  /* 0x0AE90204 */
#define DP_AUX_HPD_INT_ACK          0x0008U  /* 0x0AE90208 */
#define DP_AUX_HPD_INT_MASK         0x000CU  /* 0x0AE9020C */
#define DP_AUX_CTRL                 0x0030U  /* 0x0AE90230 */
#define DP_AUX_DATA                 0x0034U  /* 0x0AE90234 */
#define DP_AUX_TRANS_CTRL           0x0038U  /* 0x0AE90238 */
#define DP_AUX_TIMEOUT_COUNT        0x003CU  /* 0x0AE9023C */
#define DP_AUX_LIMITS               0x0040U  /* 0x0AE90240 */
#define DP_AUX_STATUS               0x0044U  /* 0x0AE90244 */

/* DP LINK block (0x0AE90400) */
#define DP_LINK_MAINLINK_CTRL       0x0000U
#define DP_LINK_STATE_CTRL          0x0004U
#define DP_LINK_CONFIGURATION_CTRL  0x0008U
#define DP_LINK_SOFTWARE_MVID       0x0010U
#define DP_LINK_ACTIVE_HOR_VER      0x0030U
#define DP_LINK_TOTAL_HOR_VER       0x0034U
#define DP_LINK_START_HOR_VER_SYNC  0x0038U
#define DP_LINK_HSYNC_VSYNC_WIDTH   0x003CU
#define DP_LINK_MISC1_MISC0         0x002CU
#define DP_LINK_SOFTWARE_NVID       0x0018U
#define DP_LINK_MAINLINK_READY      0x0040U
#define DP_LINK_MAINLINK_LEVELS     0x0044U

/*
 * SM8550 DP0 Audio / SDP / ACR Registers (relative to SM8550_PA_DP_LINK = 0x0AE90400)
 * Verified verbatim against mainline Linux drivers/gpu/drm/msm/dp/dp_reg.h & dp_audio.c
 */
#define REG_DP_MAINLINK_LEVELS          0x0044U
#define REG_DP_AUDIO_TIMING_GEN         0x0080U
#define REG_DP_AUDIO_TIMING_RBR_32      0x0084U
#define REG_DP_AUDIO_TIMING_HBR_32      0x0088U
#define REG_DP_AUDIO_TIMING_RBR_44      0x008CU
#define REG_DP_AUDIO_TIMING_HBR_44      0x0090U
#define REG_DP_AUDIO_TIMING_RBR_48      0x0094U
#define REG_DP_AUDIO_TIMING_HBR_48      0x0098U

#define REG_DP_AUDIO_CFG                0x0200U
#define DP_AUDIO_CFG_ENABLE             0x00000001U
#define REG_DP_AUDIO_STATUS             0x0204U
#define REG_DP_AUDIO_PKT_CTRL           0x0208U
#define REG_DP_AUDIO_PKT_CTRL2          0x020CU
#define REG_DP_AUDIO_ACR_CTRL           0x0210U
#define DP_AUDIO_ACR_CTRL_LINK_SHIFT    4U
#define DP_AUDIO_ACR_CTRL_GTC_EN        (1U << 8)
#define DP_AUDIO_ACR_CTRL_N_MULT_EN     (1U << 14)
#define DP_AUDIO_ACR_CTRL_ENABLE        (1U << 31)
#define REG_DP_AUDIO_CTRL_RESET         0x0214U

#define REG_DP_SDP_CFG                  0x0228U
#define DP_SDP_CFG_AUDIO_TIMESTAMP_EN   (1U << 1)
#define DP_SDP_CFG_AUDIO_STREAM_EN      (1U << 2)
#define DP_SDP_CFG_AUDIO_COPYMGMT_EN    (1U << 5)
#define DP_SDP_CFG_AUDIO_ISRC_EN        (1U << 6)
#define DP_SDP_CFG_GEN0_SDP_EN          0x00020000U
#define DP_SDP_CFG_AUDIO_INFOFRAME_EN   (1U << 20)

#define REG_DP_SDP_CFG2                 0x022CU
#define DP_SDP_CFG2_IFRM_REGSRC         (1U << 0)
#define DP_SDP_CFG2_STREAM_HB3_REGSRC   (1U << 1)
#define DP_SDP_CFG2_GEN0_SDPSIZE_VALID  0x00010000U

#define REG_DP_AUDIO_TIMESTAMP_0        0x0230U
#define REG_DP_AUDIO_TIMESTAMP_1        0x0234U
#define REG_DP_AUDIO_STREAM_0           0x0240U
#define REG_DP_AUDIO_STREAM_1           0x0244U
#define REG_DP_SDP_CFG3                 0x024CU
#define DP_SDP_CFG3_UPDATE_SDP          0x00000001U

#define REG_DP_AUDIO_COPYMANAGEMENT_0   0x0278U
#define REG_DP_AUDIO_COPYMANAGEMENT_1   0x027CU
#define REG_DP_AUDIO_ISRC_0             0x0290U
#define REG_DP_AUDIO_ISRC_1             0x0294U
#define REG_DP_AUDIO_INFOFRAME_0        0x02A8U
#define REG_DP_AUDIO_INFOFRAME_1        0x02ACU
#define REG_DP_AUDIO_INFOFRAME_2        0x02B0U

#define REG_DP_GENERIC0_0               0x0300U
#define REG_DP_GENERIC0_1               0x0304U
#define REG_DP_GENERIC0_2               0x0308U
#define REG_DP_GENERIC0_3               0x030CU
#define REG_DP_GENERIC0_4               0x0310U
#define REG_DP_GENERIC0_5               0x0314U
#define REG_DP_GENERIC0_6               0x0318U
#define REG_DP_GENERIC0_7               0x031CU
#define REG_DP_GENERIC0_8               0x0320U
#define REG_DP_GENERIC0_9               0x0324U

/* DisplayPort Audio Clock Regeneration standard Naud (DP 1.4 Table 2-104) */
#define DP_AUDIO_ACR_NAUD_DEFAULT       32768U

/* DisplayPort Audio SDP Header Type IDs (DP 1.4 / CTA-861) */
#define DP_SDP_TYPE_AUDIO_TIMESTAMP     0x01U
#define DP_SDP_TYPE_AUDIO_STREAM        0x02U
#define DP_SDP_TYPE_AUDIO_COPYMGMT      0x05U
#define DP_SDP_TYPE_AUDIO_ISRC          0x06U
#define DP_SDP_TYPE_AUDIO_INFOFRAME     0x84U

/* CTA-861 EDID Audio Capability Constants */
#define A740_DP_SAD_MAX                 8U
#define A740_DP_EDID_EXT_CTA            0x02U
#define A740_DP_CTA_BASIC_AUDIO_BIT     0x40U
#define A740_DP_CTA_TAG_AUDIO           0x01U
#define A740_DP_CTA_TAG_SPEAKER         0x04U

#define A740_DP_AUD_FMT_LPCM            1U
#define A740_DP_AUD_FMT_AC3             2U
#define A740_DP_AUD_FMT_MPEG1           3U
#define A740_DP_AUD_FMT_MP3             4U
#define A740_DP_AUD_FMT_MPEG2           5U
#define A740_DP_AUD_FMT_AAC             6U
#define A740_DP_AUD_FMT_DTS             7U
#define A740_DP_AUD_FMT_EAC3            10U
#define A740_DP_AUD_FMT_TRUEHD          12U

#define A740_DP_AUD_RATE_32K            (1U << 0)
#define A740_DP_AUD_RATE_44K1           (1U << 1)
#define A740_DP_AUD_RATE_48K            (1U << 2)
#define A740_DP_AUD_RATE_88K2           (1U << 3)
#define A740_DP_AUD_RATE_96K            (1U << 4)
#define A740_DP_AUD_RATE_176K4          (1U << 5)
#define A740_DP_AUD_RATE_192K           (1U << 6)

#define A740_DP_AUD_BITS_16             (1U << 0)
#define A740_DP_AUD_BITS_20             (1U << 1)
#define A740_DP_AUD_BITS_24             (1U << 2)

/* Parade PS5169 Type-C USB3+DP Alt-Mode Retimer Registers (Linux mainline ps5169.c) */
#define PS5169_REG_USB_MODE         0x40U
#define PS5169_REG_AUX_ENABLE       0xA0U
#define PS5169_REG_HPD_PLUG         0xA1U
#define PS5169_REG_CHIP_ID_L        0xACU
#define PS5169_REG_CHIP_ID_H        0xADU
#define PS5169_REG_CHIP_REV_L       0xAEU
#define PS5169_REG_CHIP_REV_H       0xAFU

#define PS5169_MODE_USB_ONLY_NORM   0xC0U
#define PS5169_MODE_USB_ONLY_FLIP   0xD0U
#define PS5169_MODE_DP_4LANE_NORM   0xA0U
#define PS5169_MODE_DP_4LANE_FLIP   0xB0U
#define PS5169_MODE_DP_2LANE_NORM   0xE0U
#define PS5169_MODE_DP_2LANE_FLIP   0xF0U

/* DPCD standard addresses */
#define DPCD_REV                    0x00000U
#define DPCD_MAX_LINK_RATE          0x00001U
#define DPCD_MAX_LANE_COUNT         0x00002U
#define DPCD_LINK_BW_SET            0x00100U
#define DPCD_LANE_COUNT_SET         0x00101U
#define DPCD_TRAINING_PATTERN_SET   0x00102U
#define DPCD_LANE0_1_STATUS         0x00202U
#define DPCD_LANE2_3_STATUS         0x00203U
#define DPCD_LANE_ALIGN_STATUS      0x00204U

#define DP_AUX_NATIVE_WRITE         0x08U
#define DP_AUX_NATIVE_READ          0x09U
#define DP_AUX_I2C_WRITE            0x00U
#define DP_AUX_I2C_READ             0x01U
#define DP_AUX_I2C_MOT              0x04U

#define DP_LINK_RATE_RBR            0x06U  /* 1.62 Gbps */
#define DP_LINK_RATE_HBR            0x0AU  /* 2.70 Gbps */
#define DP_LINK_RATE_HBR2           0x14U  /* 5.40 Gbps */
#define DP_LINK_RATE_HBR3           0x1EU  /* 8.10 Gbps */

typedef enum _A740_DP_ORIENTATION {
    A740_DP_ORIENT_NONE = 0,
    A740_DP_ORIENT_NORMAL = 1,
    A740_DP_ORIENT_REVERSE = 2
} A740_DP_ORIENTATION;

typedef enum _A740_DP_PIN_ASSIGN {
    A740_DP_PIN_NONE = 0,
    A740_DP_PIN_C_4LANE = 1,
    A740_DP_PIN_D_2LANE = 2
} A740_DP_PIN_ASSIGN;

typedef struct _A740_DP_TIMING {
    uint32_t h_active;
    uint32_t h_blank;
    uint32_t h_front_porch;
    uint32_t h_sync_width;
    uint32_t v_active;
    uint32_t v_blank;
    uint32_t v_front_porch;
    uint32_t v_sync_width;
    uint32_t pixel_clk_khz;
    uint32_t refresh_hz;
    uint8_t  hsync_pos;
    uint8_t  vsync_pos;
} A740_DP_TIMING;

typedef struct _A740_DP_LINK_CAPS {
    uint8_t  dpcd_rev;
    uint8_t  max_link_rate;   /* 0x06, 0x0A, 0x14, 0x1E */
    uint8_t  max_lane_count;  /* 1, 2, or 4 */
    uint8_t  enhanced_framing;
} A740_DP_LINK_CAPS;

typedef struct _A740_DP_AUDIO_SAD {
    uint8_t format_code;
    uint8_t max_channels;
    uint8_t rate_mask;
    uint8_t bit_depth_mask;
} A740_DP_AUDIO_SAD;

typedef struct _A740_DP_AUDIO_CAPS {
    uint8_t has_cta_ext;
    uint8_t basic_audio;
    uint8_t sad_count;
    uint8_t max_lpcm_channels;
    uint8_t lpcm_rate_mask;
    uint8_t lpcm_bits_mask;
    uint8_t speaker_alloc;
    A740_DP_AUDIO_SAD sads[A740_DP_SAD_MAX];
} A740_DP_AUDIO_CAPS;

typedef struct _A740_DP_STATE {
    uint8_t  hw_present;
    uint8_t  clocks_active;
    uint8_t  ps5169_present;
    uint16_t ps5169_chip_id;
    uint16_t ps5169_chip_rev;
    uint32_t dp_hw_version;
    uint8_t  connected;
    uint8_t  link_trained;
    A740_DP_ORIENTATION orientation;
    A740_DP_PIN_ASSIGN  pin_assign;
    A740_DP_LINK_CAPS   caps;
    uint8_t  edid[256];
    uint32_t edid_len;
    A740_DP_TIMING active_timing;
    A740_DP_AUDIO_CAPS audio_caps;
    uint8_t  active_link_rate;
    uint8_t  active_lanes;
    uint8_t  audio_enabled;
    uint32_t audio_sample_rate_hz;
    uint32_t audio_channels;
    uint32_t audio_bits;
    uint32_t audio_maud;
    uint32_t audio_naud;
} A740_DP_STATE;

/* Pure mainline protocol/calculation helpers (ASan/UBSan host-testable) */
uint8_t a740_ps5169_mode_byte(A740_DP_ORIENTATION orient, A740_DP_PIN_ASSIGN pin);
uint32_t a740_dp_pack_aux_header(uint8_t cmd, uint32_t addr, uint8_t len);
int a740_dp_parse_dpcd_caps(const uint8_t dpcd[16], A740_DP_LINK_CAPS *out);
int a740_dp_select_link_config(const A740_DP_LINK_CAPS *caps, const A740_DP_TIMING *t,
                               uint8_t *out_rate, uint8_t *out_lanes);
void a740_dp_compute_mvid_nvid(uint32_t pixel_clk_khz, uint8_t link_rate_code,
                               uint32_t *out_mvid, uint32_t *out_nvid);
int a740_dp_parse_edid_preferred(const uint8_t *edid, size_t len, A740_DP_TIMING *out);
int a740_dp_check_cr_done(const uint8_t link_status[6], uint8_t lanes);
int a740_dp_check_eq_done(const uint8_t link_status[6], uint8_t lanes);

/* DisplayPort Audio (CTA-861 EDID SAD, ACR M/N, SDP parity & Audio InfoFrame) */
int a740_dp_parse_edid_audio(const uint8_t *edid, size_t len, A740_DP_AUDIO_CAPS *out);
int a740_dp_calc_audio_acr(uint8_t link_rate_code, uint32_t sample_rate_hz,
                           uint32_t *out_m, uint32_t *out_n);
uint32_t a740_dp_audio_acr_ctrl_reg(uint8_t link_rate_code);
uint8_t a740_dp_sdp_parity(uint32_t data);
void a740_dp_pack_sdp_header(uint8_t hb0, uint8_t hb1, uint8_t hb2, uint8_t hb3,
                             uint32_t out_hdr[2]);
int a740_dp_build_audio_infoframe(uint32_t channels, uint32_t sample_rate_hz,
                                  uint32_t bits, uint32_t out_sdp[4]);
uint32_t a740_dp_audio_safe_to_exit_level(uint8_t lanes);

#ifdef _KERNEL_MODE
/* Kernel hardware probe & lifecycle hooks called by disp.c */
VOID DpInitAndProbe(VOID);
VOID DpStop(VOID);
BOOLEAN DpIsConnected(VOID);
BOOLEAN DpGetEdid(PUCHAR OutBuf, ULONG BufLen, PULONG OutLen);
BOOLEAN DpGetPreferredTiming(A740_DP_TIMING *OutTiming);
const A740_DP_STATE *DpGetState(VOID);
NTSTATUS DpAudioConfigure(uint32_t sample_rate_hz, uint32_t channels,
                          uint32_t bits, BOOLEAN enable);
#endif
