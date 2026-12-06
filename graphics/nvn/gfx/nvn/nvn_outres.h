// 指定游戏输出分辨率（S2A_OUTPUT_RES）：
//   支持 auto / 0（跟随游戏）、预设档位（540p / 720p / 900p / 1080p / 1440p / 2160p / 4k）
//   以及自定义 WxH（320..7680 x 180..4320）。
//   用法：
//   - 当未显式设置非 1 的 S2A_RES_SCALE 时，按目标高度与游戏窗口基准高度推算等效内部分辨率倍率（夹在 [0.25, 4.0]）；
//   - 上屏超分视口按目标分辨率上限等比钳制，避免超额填充与带宽开销。
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

enum {
    NVN_OUTRES_MIN_W = 320,
    NVN_OUTRES_MAX_W = 7680,
    NVN_OUTRES_MIN_H = 180,
    NVN_OUTRES_MAX_H = 4320,
};

static inline int nvn_outres_eqi(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}

// 返回 0 = 自动不覆盖（*w = *h = 0）；1 = 解析成功；-1 = 无效字符串
static inline int nvn_outres_parse(const char *s, uint32_t *w, uint32_t *h) {
    if (w) *w = 0;
    if (h) *h = 0;
    if (!s || !*s || nvn_outres_eqi(s, "auto") || nvn_outres_eqi(s, "native") || strcmp(s, "0") == 0) return 0;
    uint32_t rw = 0, rh = 0;
    if (nvn_outres_eqi(s, "540p"))       { rw = 960;  rh = 540;  }
    else if (nvn_outres_eqi(s, "720p"))  { rw = 1280; rh = 720;  }
    else if (nvn_outres_eqi(s, "900p"))  { rw = 1600; rh = 900;  }
    else if (nvn_outres_eqi(s, "1080p")) { rw = 1920; rh = 1080; }
    else if (nvn_outres_eqi(s, "1440p")) { rw = 2560; rh = 1440; }
    else if (nvn_outres_eqi(s, "2160p") || nvn_outres_eqi(s, "4k")) { rw = 3840; rh = 2160; }
    else {
        const char *p = s;
        uint64_t vw = 0, vh = 0;
        if (*p < '0' || *p > '9') return -1;
        while (*p >= '0' && *p <= '9') { vw = vw * 10 + (uint64_t)(*p - '0'); if (vw > NVN_OUTRES_MAX_W) return -1; p++; }
        if (*p != 'x' && *p != 'X') return -1;
        p++;
        if (*p < '0' || *p > '9') return -1;
        while (*p >= '0' && *p <= '9') { vh = vh * 10 + (uint64_t)(*p - '0'); if (vh > NVN_OUTRES_MAX_H) return -1; p++; }
        if (*p != '\0') return -1;
        rw = (uint32_t)vw; rh = (uint32_t)vh;
    }
    if (rw < NVN_OUTRES_MIN_W || rw > NVN_OUTRES_MAX_W || rh < NVN_OUTRES_MIN_H || rh > NVN_OUTRES_MAX_H) return -1;
    if (w) *w = rw;
    if (h) *h = rh;
    return 1;
}

// 按高度比推算等效内部分辨率倍率（保留宽屏/原始宽高比，夹在 [0.25, 4.0]）
static inline double nvn_outres_scale(uint32_t target_w, uint32_t target_h, uint32_t game_w, uint32_t game_h) {
    (void)target_w; (void)game_w;
    if (!target_h || !game_h) return 1.0;
    double s = (double)target_h / (double)game_h;
    if (s < 0.25) s = 0.25;
    if (s > 4.0) s = 4.0;
    return s;
}

// 若上屏视口超过指定目标分辨率，则按等比缩小到不超过目标分辨率
static inline void nvn_outres_clamp_vp(uint32_t target_w, uint32_t target_h, uint32_t *vp_w, uint32_t *vp_h) {
    if (!target_w || !target_h || !vp_w || !vp_h || !*vp_w || !*vp_h) return;
    if (*vp_w <= target_w && *vp_h <= target_h) return;
    double rw = (double)target_w / (double)*vp_w;
    double rh = (double)target_h / (double)*vp_h;
    double s = rw < rh ? rw : rh;
    uint32_t nw = (uint32_t)llround((double)*vp_w * s);
    uint32_t nh = (uint32_t)llround((double)*vp_h * s);
    *vp_w = nw > 0 ? nw : 1;
    *vp_h = nh > 0 ? nh : 1;
}
