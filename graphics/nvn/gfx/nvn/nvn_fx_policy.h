// MetalFX 超分模式决策（时域 vs 空间）：
//   iOS 27 / Metal 4 侧载进程无 com.apple.aned.private.allow 私有权限，MTL4FXTemporalScaler 触发
//   ANE Code=2 回退到 GPU MPSGraph：实测建核阻塞 20.7 s、2 笔绘制标题页 GPU 17.4–26.3 ms、30 s 内
//   thermal 2 触发 CPU 降频 3.23→1.44 GHz，且与上屏空间放大同帧混跑导致 HUD 时序/空间来回切换。
//   因此张量核顶替默认走低开销 MetalFX 空间放大（<1 ms/帧），仅显式设 DM_NVN_TENSOR_TEMPORAL=1 时启用时域。
#pragma once
#include <stdlib.h>

static inline int nvn_fx_temporal_decide(const char *env, int has_temporal_class, double scale, double max_scale) {
    if (!env || env[0] != '1' || env[1] != '\0') return 0;
    if (!has_temporal_class) return 0;
    if (scale <= 1.0 + 1e-3) return 0;
    if (max_scale > 0.0 && scale > max_scale + 1e-3) return 0;
    return 1;
}
