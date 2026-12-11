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
    if (bad) { printf("✗ t_nvn_fi_rule：%d 项里 %d 项不符\n", n, bad); return 1; }
    printf("✓ t_nvn_fi_rule：%d 项全过\n", n); return 0;
}
