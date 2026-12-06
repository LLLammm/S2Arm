// 单元测试：着色器库按低区余量保留策略（nvn_sh_policy.h）、MetalFX 时域/空间决策（nvn_fx_policy.h）、
//   指定输出分辨率解析与缩放（nvn_outres.h）、扩展帧率档位解析（nvn_fps.h / nvn_fps.c）。
// 先红后绿 + 负对照验证，不依赖 Metal/Apple 框架，Windows / macOS / Linux 均可直接用 clang 编译执行。
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../gfx/nvn/nvn_sh_policy.h"
#include "../gfx/nvn/nvn_fx_policy.h"
#include "../gfx/nvn/nvn_outres.h"
#include "../gfx/nvn/nvn_fps.h"

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); g_fail++; } \
} while (0)

static void test_sh_release_policy(void) {
    // 1. iOS 大地址设备且物理内存充裕（mem_tight=0，低区最大空洞 20 GB / 4096 MB）默认保留不放库
    CHECK(nvn_sh_release_decide(NULL, 1, 20480ull << 20, 0) == 0, "iOS 20GB hole & non-tight should keep shader libs");
    CHECK(nvn_sh_release_decide(NULL, 1, 4096ull << 20, 0) == 0, "iOS 4096MB hole boundary & non-tight should keep shader libs");
    // 2. iOS 物理内存吃紧（文件后备溢出 mem_tight=1）即使低区空洞大也要放库，防 8 GB Jetsam OOM
    CHECK(nvn_sh_release_decide(NULL, 1, 20480ull << 20, 1) == 1, "iOS mem_tight=1 must release shader libs to avoid OOM");
    // 3. iOS 低区紧张设备（< 4096 MB，或查不到=0）仍按原策略放库，防 iPad mini 6 低区耗尽
    CHECK(nvn_sh_release_decide(NULL, 1, 4095ull << 20, 0) == 1, "iOS 4095MB hole should release shader libs");
    CHECK(nvn_sh_release_decide(NULL, 1, 1024ull << 20, 0) == 1, "iOS 1GB hole should release shader libs");
    CHECK(nvn_sh_release_decide(NULL, 1, 0, 0) == 1, "iOS unknown hole (0) should release shader libs");
    // 4. macOS 默认不放库
    CHECK(nvn_sh_release_decide(NULL, 0, 0, 1) == 0, "macOS should keep shader libs by default");
    // 5. 环境变量显式覆盖
    CHECK(nvn_sh_release_decide("1", 1, 20480ull << 20, 0) == 1, "DM_NVN_SH_RELEASE=1 forces release on iOS");
    CHECK(nvn_sh_release_decide("0", 1, 512ull << 20, 1) == 0, "DM_NVN_SH_RELEASE=0 forces keep on iOS");
    CHECK(nvn_sh_release_decide("1", 0, 0, 0) == 1, "DM_NVN_SH_RELEASE=1 forces release on macOS");
}

static void test_fx_temporal_policy(void) {
    // 默认走低开销空间放大（避免 iOS 27 无 ANE 私有权限时回退 MPSGraph 导致建核卡顿、过热降频及 HUD 切换）
    CHECK(nvn_fx_temporal_decide(NULL, 1, 1.5, 3.0) == 0, "default should use spatial");
    CHECK(nvn_fx_temporal_decide(NULL, 1, 2.25, 3.0) == 0, "default 2.25x should use spatial");
    CHECK(nvn_fx_temporal_decide("", 1, 1.5, 3.0) == 0, "empty env should use spatial");
    CHECK(nvn_fx_temporal_decide("0", 1, 1.5, 3.0) == 0, "env=0 forces spatial");
    // 显式开启 DM_NVN_TENSOR_TEMPORAL=1（且设备支持、确实在放大 >1.0x、未超上限）才启用时域
    CHECK(nvn_fx_temporal_decide("1", 1, 1.5, 3.0) == 1, "env=1 enables temporal for 1.5x <= 3.0x");
    CHECK(nvn_fx_temporal_decide("1", 1, 2.25, 3.0) == 1, "env=1 enables temporal for 2.25x <= 3.0x");
    CHECK(nvn_fx_temporal_decide("1", 1, 3.0, 3.0) == 1, "env=1 boundary 3.0x <= 3.0x enables temporal");
    // 1.0x（不放大）即使设了 env=1 也不走时域放大
    CHECK(nvn_fx_temporal_decide("1", 1, 1.0, 3.0) == 0, "1.0x must skip temporal even with env=1");
    // 倍率超过设备时域上限 → 安全回退空间放大
    CHECK(nvn_fx_temporal_decide("1", 1, 3.5, 3.0) == 0, "3.5x > 3.0x must fallback to spatial");
    // 设备不支持时域放大 → 安全回退空间放大
    CHECK(nvn_fx_temporal_decide("1", 0, 1.5, 3.0) == 0, "no temporal support must fallback to spatial");
}

static void test_output_resolution(void) {
    uint32_t w = 99, h = 99;
    CHECK(nvn_outres_parse(NULL, &w, &h) == 0 && w == 0 && h == 0, "NULL is auto");
    CHECK(nvn_outres_parse("", &w, &h) == 0 && w == 0 && h == 0, "empty is auto");
    CHECK(nvn_outres_parse("auto", &w, &h) == 0 && w == 0 && h == 0, "auto is auto");
    CHECK(nvn_outres_parse("0", &w, &h) == 0 && w == 0 && h == 0, "0 is auto");

    CHECK(nvn_outres_parse("540p", &w, &h) == 1 && w == 960 && h == 540, "540p");
    CHECK(nvn_outres_parse("720p", &w, &h) == 1 && w == 1280 && h == 720, "720p");
    CHECK(nvn_outres_parse("900p", &w, &h) == 1 && w == 1600 && h == 900, "900p");
    CHECK(nvn_outres_parse("1080p", &w, &h) == 1 && w == 1920 && h == 1080, "1080p");
    CHECK(nvn_outres_parse("1440p", &w, &h) == 1 && w == 2560 && h == 1440, "1440p");
    CHECK(nvn_outres_parse("2160p", &w, &h) == 1 && w == 3840 && h == 2160, "2160p");
    CHECK(nvn_outres_parse("4k", &w, &h) == 1 && w == 3840 && h == 2160, "4k");
    CHECK(nvn_outres_parse("1600x900", &w, &h) == 1 && w == 1600 && h == 900, "1600x900");
    CHECK(nvn_outres_parse("1280X720", &w, &h) == 1 && w == 1280 && h == 720, "1280X720");

    // 非法输入
    CHECK(nvn_outres_parse("bogus", &w, &h) == -1, "invalid string rejected");
    CHECK(nvn_outres_parse("100x100", &w, &h) == -1, "too small rejected");
    CHECK(nvn_outres_parse("99999x1080", &w, &h) == -1, "too large rejected");
    CHECK(nvn_outres_parse("1920x", &w, &h) == -1, "missing height rejected");

    // 等效缩放比例计算
    CHECK(fabs(nvn_outres_scale(1920, 1080, 2560, 1440) - 0.75) < 1e-6, "1440p -> 1080p = 0.75x");
    CHECK(fabs(nvn_outres_scale(1280, 720, 2560, 1440) - 0.5) < 1e-6, "1440p -> 720p = 0.5x");
    CHECK(fabs(nvn_outres_scale(1920, 1080, 1280, 720) - 1.5) < 1e-6, "720p -> 1080p = 1.5x");
    CHECK(fabs(nvn_outres_scale(2560, 1440, 1280, 720) - 2.0) < 1e-6, "720p -> 1440p = 2.0x");
    CHECK(fabs(nvn_outres_scale(0, 0, 1920, 1080) - 1.0) < 1e-6, "auto target = 1.0x");
    CHECK(fabs(nvn_outres_scale(320, 180, 2560, 1440) - 0.25) < 1e-6, "clamp min 0.25x");

    // 视口上限钳制
    uint32_t vw = 2853, vh = 1605;
    nvn_outres_clamp_vp(1920, 1080, &vw, &vh);
    CHECK(vw == 1920 && vh == 1080, "clamp 2853x1605 to 1920x1080");
    vw = 1280; vh = 720;
    nvn_outres_clamp_vp(1920, 1080, &vw, &vh);
    CHECK(vw == 1280 && vh == 720, "do not upscale smaller vp");
}

static void test_fps_tiers(void) {
    CHECK(nvn_fps_parse_inline("0") == 0, "0 fps = unlimited");
    CHECK(nvn_fps_parse_inline("30") == 30, "30 fps");
    CHECK(nvn_fps_parse_inline("40") == 40, "40 fps (120Hz 1/3)");
    CHECK(nvn_fps_parse_inline("45") == 45, "45 fps");
    CHECK(nvn_fps_parse_inline("60") == 60, "60 fps");
    CHECK(nvn_fps_parse_inline("90") == 90, "90 fps");
    CHECK(nvn_fps_parse_inline("120") == 120, "120 fps");
    CHECK(nvn_fps_parse_inline("10") == -1, "10 fps below min");
    CHECK(nvn_fps_parse_inline("-30") == -1, "negative rejected");
    CHECK(nvn_fps_parse_inline("abc") == -1, "non-digit rejected");
}

int main(void) {
    test_sh_release_policy();
    test_fx_temporal_policy();
    test_output_resolution();
    test_fps_tiers();
    if (g_fail) { fprintf(stderr, "TOTAL FAILURES: %d\n", g_fail); return 1; }
    printf("t_nvn_perf_fx_policy: ALL PASS (sh_release + fx_temporal + outres + fps_tiers)\n");
    return 0;
}
