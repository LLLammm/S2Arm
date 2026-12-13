// 出图补帧逐帧判定（graphics/nvn/gfx/nvn/nvn_fi_rule.h）。期望按规则手写（维护者 11-13：只给按 30 帧档或更低档推进、并且跑满的帧补；60 帧档一律不补）：
#include <stdio.h>
#include "../gfx/nvn/nvn_fi_rule.h"
int main(void) {
    static const struct { const char *name; double period, gap; int want; } c[] = {
        {"45 帧档跑满（22.2 ms → 补到 90）→ 补", 1.0 / 45, 1.0 / 45, 1},
        {"45 帧档略有抖动（25 ms，在 1.25 倍内）→ 补", 1.0 / 45, 0.025, 1},
        {"45 帧档跑不满（30 ms）→ 不补", 1.0 / 45, 0.030, 0},
        {"30 帧档跑满（间隔 33.3 ms）→ 补", 1.0 / 30, 1.0 / 30, 1},
        {"30 帧档略有抖动（36 ms，在 1.25 倍内）→ 补", 1.0 / 30, 0.036, 1},
        {"30 帧档跑不满（50 ms）→ 不补", 1.0 / 30, 0.050, 0},
        {"20 帧档跑满（50 ms）→ 补", 1.0 / 20, 0.050, 1},
        {"60 帧档跑不满（实际 33 ms，掉到 30 帧）→ 不补", 1.0 / 60, 1.0 / 30, 0},
        {"60 帧档跑不满（实际 25 ms，40 帧）→ 不补", 1.0 / 60, 0.025, 0},
        {"60 帧档跑满（16.7 ms）→ 不补", 1.0 / 60, 1.0 / 60, 0},
        {"第一帧（没有上一帧）→ 不补", 1.0 / 30, 0, 0},
    };
    int bad = 0, n = (int)(sizeof c / sizeof *c);
    for (int i = 0; i < n; i++) {
        int got = dm_fi_should_interp(c[i].period, c[i].gap);
        printf("%s %s：期望 %d → 真结果 %d\n", got == c[i].want ? "PASS" : "FAIL", c[i].name, c[i].want, got); bad += got != c[i].want;
    }
    // GPU 预算（dm_fi_budget_ok）：30 帧档周期 33.3 ms，出界线 0.95 × 33.3 = 31.67 ms，回界线 0.85 × 33.3 = 28.33 ms
    static const struct { const char *name; int was; double game, fi; int want; } b[] = {
        {"#2622 实测：游戏 27 + 插值 8.3 = 35.3 > 31.67 → 不补", 1, 0.027, 0.0083, 0},
        {"游戏 20 + 插值 8.3 = 28.3 ≤ 31.67 → 补", 1, 0.020, 0.0083, 1},
        {"在预算内、合计 31.5（贴近出界线）→ 补", 1, 0.0232, 0.0083, 1},
        {"已超预算、合计 30（在两线之间）→ 仍不补（迟滞）", 0, 0.0217, 0.0083, 0},
        {"已超预算、合计 28（低于回界线 28.33）→ 恢复", 0, 0.0197, 0.0083, 1},
        {"游戏还没有 GPU 读数 → 照补", 1, 0, 0.0083, 1},
        {"插值还没有 GPU 读数 → 照补", 0, 0.040, 0, 1},
    };
    int nb = (int)(sizeof b / sizeof *b);
    for (int i = 0; i < nb; i++) {
        int got = dm_fi_budget_ok(b[i].was, 1.0 / 30, b[i].game, b[i].fi);
        printf("%s %s：期望 %d → 真结果 %d\n", got == b[i].want ? "PASS" : "FAIL", b[i].name, b[i].want, got); bad += got != b[i].want;
    }
    n += nb;
    // 持续跑不满停掉白算的 prime + 迟滞恢复状态机（dm_fi_pace_step）
    {
        dm_fi_pace_t p = {0};
        static const struct { const char *name; int tier, allow, want; } seq[] = {
            {"正常补帧", 1, 1, DM_FI_ACT_INTERP},
            {"孤立单帧迟到：保留单次 prime 维持历史连续", 1, 0, DM_FI_ACT_PRIME},
            {"次帧恢复：立刻继续补帧", 1, 1, DM_FI_ACT_INTERP},
            {"连续迟到第 1 帧：prime", 1, 0, DM_FI_ACT_PRIME},
            {"连续迟到第 2 帧：进入暂停跳过整段 GPU", 1, 0, DM_FI_ACT_SKIP},
            {"连续迟到第 3 帧：保持跳过", 1, 0, DM_FI_ACT_SKIP},
            {"暂停中单帧达标：只采输入图不抖动上屏", 1, 1, DM_FI_ACT_CAPTURE},
            {"恢复中断再次迟到：回零并继续跳过", 1, 0, DM_FI_ACT_SKIP},
            {"持续达标第 1 帧：CAPTURE", 1, 1, DM_FI_ACT_CAPTURE},
            {"持续达标第 2 帧：静默 PRIME 预热历史", 1, 1, DM_FI_ACT_PRIME},
            {"持续达标第 3 帧：正式恢复 INTERP", 1, 1, DM_FI_ACT_INTERP},
            {"切到 60 帧档：重置并跳过", 0, 0, DM_FI_ACT_SKIP},
            {"切回 45 帧档达标：直接补帧", 1, 1, DM_FI_ACT_INTERP},
        };
        int m = (int)(sizeof seq / sizeof *seq);
        for (int i = 0; i < m; i++) {
            int got = dm_fi_pace_step(&p, seq[i].tier, seq[i].allow);
            printf("%s [pace] %s：期望 %d → 真结果 %d\n", got == seq[i].want ? "PASS" : "FAIL", seq[i].name, seq[i].want, got);
            bad += got != seq[i].want;
        }
        n += m;
    }
    // 实测掉拍（dm_fi_heavy_*，12-13）：声明 60 帧档、重场景一半帧掉到 2 拍（本机实测 p50 16.7 / p95 30–50）时，
    //   按实测间隔补掉拍的那几帧；1 拍的帧照旧不补，轻场景一帧不碰
    {
        // 稳定 2 拍：进入重场景补帧，掉拍帧按 33.3 ms 补
        dm_fi_heavy_t h = {0}; int on = 0;
        for (int f = 0; f < 40; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, 1.0 / 30);
        int ok = on && dm_fi_heavy_allow(1.0 / 60, 1.0 / 30, on) && (int)(dm_fi_heavy_period(1.0 / 60, 1.0 / 30) * 1e6 + 0.5) == 33333;
        printf("%s 稳定 33.3 ms（每 2 拍）→ 进重场景、按 33.3 ms 补：真结果 on=%d 判 %d\n", ok ? "PASS" : "FAIL", on, dm_fi_heavy_allow(1.0 / 60, 1.0 / 30, on));
        bad += !ok; n++;
        // 1 拍与 2 拍交替（锯齿）：进重场景，但只补 2 拍那几帧，1 拍的照旧不补
        h = (dm_fi_heavy_t){0}; on = 0;
        for (int f = 0; f < 40; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, (f & 1) ? 1.0 / 30 : 1.0 / 60);
        int a1 = dm_fi_heavy_allow(1.0 / 60, 1.0 / 30, on), a2 = dm_fi_heavy_allow(1.0 / 60, 1.0 / 60, on);
        ok = on && a1 == 1 && a2 == 0;
        printf("%s 1 拍 / 2 拍交替（锯齿）→ 进重场景、只补掉拍帧：真结果 on=%d 判 2 拍 %d / 1 拍 %d\n", ok ? "PASS" : "FAIL", on, a1, a2);
        bad += !ok; n++;
        // 一直跑满 60 帧：不进重场景（一帧也不缩拷）
        h = (dm_fi_heavy_t){0}; on = 0;
        for (int f = 0; f < 120; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, 1.0 / 60);
        ok = !on && h.late_ema == 0;
        printf("%s 一直 16.7 ms（60 帧跑满）→ 不进重场景：真结果 on=%d late=%.2f\n", ok ? "PASS" : "FAIL", on, h.late_ema);
        bad += !ok; n++;
        // 偶发掉拍（20 帧里 1 帧 33.3，约 5%）：不进重场景，不为它白付缩拷成本
        h = (dm_fi_heavy_t){0};
        for (int f = 0; f < 20; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, f == 7 ? 1.0 / 30 : 1.0 / 60);
        ok = !on;
        printf("%s 20 帧里掉 1 帧（5%%）→ 不进重场景：真结果 on=%d late=%.2f\n", ok ? "PASS" : "FAIL", on, h.late_ema);
        bad += !ok; n++;
        // 40 帧（25 ms，1.5 倍）不算掉拍：45 / 40 帧的抖动按原样放过
        h = (dm_fi_heavy_t){0};
        for (int f = 0; f < 120; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, 0.025);
        int al = dm_fi_heavy_allow(1.0 / 60, 0.025, 1);
        ok = !on && al == 0;
        printf("%s 稳定 25 ms（40 帧）→ 不算掉拍、不补：真结果 on=%d allow=%d\n", ok ? "PASS" : "FAIL", on, al);
        bad += !ok; n++;
        // 稳定 3 拍（50 ms）→ 进重场景，按实测 50 ms 补
        h = (dm_fi_heavy_t){0};
        for (int f = 0; f < 40; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, 0.050);
        ok = on && dm_fi_heavy_allow(1.0 / 60, 0.050, on) && (int)(dm_fi_heavy_period(1.0 / 60, 0.050) * 1e6 + 0.5) == 50000;
        printf("%s 稳定 50 ms（每 3 拍）→ 按 50 ms 补：真结果 on=%d eff=%d us\n", ok ? "PASS" : "FAIL", on, (int)(dm_fi_heavy_period(1.0 / 60, 0.050) * 1e6 + 0.5));
        bad += !ok; n++;
        // 超过 4 拍（70 ms）：不补（卡顿 / 加载），周期夹到 4 拍
        h = (dm_fi_heavy_t){0};
        for (int f = 0; f < 40; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, 1.0 / 60 * 5);
        ok = on && dm_fi_heavy_allow(1.0 / 60, 1.0 / 60 * 5, on) == 0 && (int)(dm_fi_heavy_period(1.0 / 60, 1.0 / 60 * 5) * 1e6 + 0.5) == 66667;
        printf("%s 80 ms（5 拍）→ 不补、周期夹到 4 拍：真结果 on=%d allow=%d eff=%d us\n", ok ? "PASS" : "FAIL", on,
               dm_fi_heavy_allow(1.0 / 60, 1.0 / 60 * 5, on), (int)(dm_fi_heavy_period(1.0 / 60, 1.0 / 60 * 5) * 1e6 + 0.5));
        bad += !ok; n++;
        // 断流（切后台 / 刚打开补帧）540 ms（> 6 拍）→ 清零，不拿停走前的老读数补
        h = (dm_fi_heavy_t){0};
        for (int f = 0; f < 40; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, 1.0 / 30);
        on = dm_fi_heavy_step(&h, 1.0 / 60, 0.540);
        ok = !on && h.late_ema == 0;
        printf("%s 断流 540 ms → 清零、不补：真结果 on=%d late=%.2f\n", ok ? "PASS" : "FAIL", on, h.late_ema);
        bad += !ok; n++;
        // 重场景回到 60 帧：迟滞后退出（EMA 从 ~0.5 降到 <0.10，约 30 帧）
        h = (dm_fi_heavy_t){0};
        for (int f = 0; f < 40; f++) on = dm_fi_heavy_step(&h, 1.0 / 60, 1.0 / 30);
        int was = on, frames = 0;
        while (on && frames < 200) { on = dm_fi_heavy_step(&h, 1.0 / 60, 1.0 / 60); frames++; }
        ok = was && !on && frames > 10 && frames < 120;
        printf("%s 回到 60 帧 → 约 %d 帧后退出重场景（迟滞）：真结果 on=%d\n", ok ? "PASS" : "FAIL", frames, on);
        bad += !ok; n++;
        // 第一帧（gap 0）→ 不进重场景
        h = (dm_fi_heavy_t){0}; on = dm_fi_heavy_step(&h, 1.0 / 60, 0);
        ok = !on && !dm_fi_heavy_allow(1.0 / 60, 0, 1);
        printf("%s 第一帧（gap 0）→ 不补：真结果 on=%d\n", ok ? "PASS" : "FAIL", on);
        bad += !ok; n++;
        // 45 帧档（22.2 ms）等低档不走重场景：fi_frame 只对声明 60 帧档调用；这里核一下门槛函数本身
        ok = dm_fi_tier(1.0 / 30) && !dm_fi_tier(1.0 / 60);
        printf("%s 档位划分：30 帧档算补帧档、60 帧档不算：真结果 %d / %d\n", ok ? "PASS" : "FAIL", dm_fi_tier(1.0 / 30), dm_fi_tier(1.0 / 60));
        bad += !ok; n++;
    }
    if (bad) { printf("✗ t_nvn_fi_rule：%d 项里 %d 项不符\n", n, bad); return 1; }
    printf("✓ t_nvn_fi_rule：%d 项全过\n", n); return 0;
}
