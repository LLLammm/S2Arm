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
    // 停补期间退避试恢复（dm_fi_gate_step，#3041 D-NA43）：30 帧档，每帧 1/30 s；插值耗时均值按真实实现的语义喂——停补期间没有新样本、冻在停补时的值，
    //   试恢复开头（trial_start）清掉、之后几帧用当时的真实值。期望按规则手算：
    //   ① 开局尖峰（游戏 26.9 + 插值 26，第 0–29 帧）后稳态游戏 18 + 插值 8 = 26 ≤ 28.33 → 停补在第 1 帧（第 0 帧均值还没读数照补），第 2 秒（第 60 帧）试恢复、试满 6 帧重判恢复，
    //      3 秒内恢复且之后一直补；负对照（只用 dm_fi_budget_ok、均值冻住）→ 永不恢复
    //   ② 稳态游戏 26.9 + 插值 20 = 46.9 > 28.33 → 一直停补，60 秒内试恢复次数 = 2,4,8,16,16,16… 间隔的次数（2+4+8+16+16 = 46 s 内 5 次，第 62 s 才第 6 次）→ 5 次，不来回抖
    {
        dm_fi_gate g = {0}; double ema = 0, P = 1.0 / 30; int resumed_at = -1, paused_after = 0, ever_paused = 0;
        for (int fr = 0; fr < 30 * 30; fr++) {
            double t = fr * P, real_game = fr < 30 ? 0.0269 : 0.018, real_fi = fr < 30 ? 0.026 : 0.008;
            int ts = 0, ok = dm_fi_gate_step(&g, t, P, real_game, ema, &ts);
            if (ts) ema = 0;
            if (ok) ema = ema > 0 ? ema * 0.9 + real_fi * 0.1 : real_fi;   // 这一帧补了：真实实现在补完回调里更新均值
            if (!ok) ever_paused = 1;
            if (ever_paused && !g.over && resumed_at < 0) resumed_at = fr;
            if (resumed_at >= 0 && !ok) paused_after++;
        }
        int okA = ever_paused && resumed_at >= 0 && resumed_at <= 90 && paused_after == 0;
        printf("%s 停补退避① 开局尖峰后稳态 8 ms：停补后第 %d 帧恢复（期望 ≤ 90 帧 = 3 秒），恢复后又停 %d 帧（期望 0）\n", okA ? "PASS" : "FAIL", resumed_at, paused_after); bad += !okA; n++;
        int neg_ever = 0, neg_resumed = 0, was_ok = 1; double nema = 0;   // 负对照：旧逻辑（dm_fi_budget_ok + 冻住的均值）
        for (int fr = 0; fr < 30 * 30; fr++) {
            double real_game = fr < 30 ? 0.0269 : 0.018, real_fi = fr < 30 ? 0.026 : 0.008;
            int ok = dm_fi_budget_ok(was_ok, P, real_game, nema); was_ok = ok;
            if (ok) nema = nema > 0 ? nema * 0.9 + real_fi * 0.1 : real_fi; else neg_ever = 1;
            if (neg_ever && ok) neg_resumed = 1;
        }
        int okN = neg_ever && !neg_resumed;
        printf("%s 停补退避负对照：旧逻辑尖峰后停补（%d）且 30 秒内永不恢复（恢复过 %d，期望 0）\n", okN ? "PASS" : "FAIL", neg_ever, neg_resumed); bad += !okN; n++;
    }
    {
        dm_fi_gate g = {0}; double ema = 0.020, P = 1.0 / 30; int interp_frames = 0, resumes = 0;
        for (int fr = 0; fr < 30 * 60; fr++) {
            int ts = 0, was = g.over, ok = dm_fi_gate_step(&g, fr * P, P, 0.0269, ema, &ts);
            if (ts) ema = 0;
            if (ok) { ema = ema > 0 ? ema * 0.9 + 0.020 * 0.1 : 0.020; interp_frames++; }
            if (was && !g.over) resumes++;
        }
        int okB = g.trials == 5 && resumes == 0 && interp_frames <= 1 + 5 * FI_TRIAL_FRAMES;
        printf("%s 停补退避② 稳态超预算（26.9 + 20）：60 秒试恢复 %u 次（期望 5）、恢复 %d 次（期望 0）、补帧 %d 帧（期望 ≤ %d）\n", okB ? "PASS" : "FAIL", g.trials, resumes, interp_frames, 1 + 5 * FI_TRIAL_FRAMES); bad += !okB; n++;
    }
    {   // ③ 负载贴着预算线（12-12 真机来回抖）：试恢复的头几帧轻（游戏 18 + 插值 5 = 23 ≤ 28.33 → 恢复），恢复 3 秒后负载回到 22 + 11 = 33 > 31.67 → 又停。
        //   期望：恢复后 16 秒内又停 → 退避直接到 16 s 封顶：第 0 s 停、2 s 试恢复（恢复）、5 s 又停，之后每 16 s 一来一回（21/24、40/43、59 恢复）→ 60 秒切换 ≤ 8 次；
        //   负对照：恢复即把退避归位 2 s（cd637ab0d 的逻辑）→ 约每 5 秒一轮，60 秒切换超过 8 次
        for (int variant = 0; variant < 2; variant++) {
            dm_fi_gate g = {0}; double P = 1.0 / 30, ema = 0.011, since = -1; int switches = 0;
            for (int fr = 0; fr < 30 * 60; fr++) {
                double t = fr * P; int light = since >= 0 && t - since < 3.0;   // 刚恢复 / 正在试恢复的 3 秒内负载轻
                double game = light ? 0.018 : 0.022, fi = light ? 0.005 : 0.011;
                int ts = 0, was = g.over, ok = dm_fi_gate_step(&g, t, P, game, ema, &ts);
                if (ts) { ema = 0; since = t; }
                if (ok) ema = ema > 0 ? ema * 0.5 + fi * 0.5 : fi;
                if (was != g.over) { switches++; if (!g.over) since = t; if (variant == 1 && !g.over) { g.backoff = FI_RETRY_FIRST; g.resumed_at = 0; } }   // variant 1 = 负对照：恢复即归位（= cd637ab0d：再停时按 2 s 起）
            }
            int okC = variant == 0 ? switches <= 8 : switches > 8;
            printf("%s 停补退避③%s 负载贴线：60 秒切换 %d 次（期望 %s 8）\n", okC ? "PASS" : "FAIL", variant ? "负对照（恢复即归位）" : "", switches, variant ? ">" : "≤"); bad += !okC; n++;
        }
    }
    }
    if (bad) { printf("✗ t_nvn_fi_rule：%d 项里 %d 项不符\n", n, bad); return 1; }
    printf("✓ t_nvn_fi_rule：%d 项全过\n", n); return 0;
}
