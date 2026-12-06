// MetalFX 超分模式决策（时域 vs 空间）：
//   优先启用 MetalFX 时域放大（MTLFXTemporalScaler / MTL4FXTemporalScaler），消除动态低分辨率
//   亚像素抖动带来的屏闪与边缘闪烁；设备不支持、放大倍数超过设备时域上限、或显式设 env="0" 时
//   自动安全回退到 MetalFX 空间放大。
#pragma once
#include <stdlib.h>

static inline int nvn_fx_temporal_decide(const char *env, int has_temporal_class, double scale, double max_scale) {
    if (env && *env && env[0] == '0' && env[1] == '\0') return 0;
    if (!has_temporal_class) return 0;
    if (scale <= 1.0 + 1e-3) return 0;
    if (max_scale > 0.0 && scale > max_scale + 1e-3) return 0;
    return 1;
}
