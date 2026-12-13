// 出图补帧的逐帧判定（nvn_present_fi.inc 用，单测 graphics/nvn/tests/t_nvn_fi_rule.c）。
// 只给游戏自己按 30 帧档（交换间隔 2）或更低档推进、并且这一帧跑满了自己节拍的帧补到显示刷新率；游戏声明 60 帧档（交换间隔 1）的一律不补：
//   60 帧档实际跑不满（掉到 30–40）时补出来是更顺滑的慢动作，游戏节拍是错的。档位默认只看游戏声明的节拍（交换间隔折成的出图周期）；
//   唯一的例外是「声明 60 帧档、实测稳定按整数个自己的节拍交帧」（dm_fi_rate_eff，12-13 加），那时按实测的整数倍当有效节拍判档；
//   「跑满」看这一帧与上一帧游戏交帧的间隔是否在声明周期的 1.25 倍以内，跑不满的那一帧原图直接上屏、不补
// declared_period：游戏声明的出图节拍（秒，hle_nvn.c present_period：交换间隔 × 刷新周期）；gap：这一帧与上一帧游戏交帧的间隔（秒，第一帧给 0）
#pragma once
#include <stdint.h>

static inline int dm_fi_tier(double declared_period) { return declared_period >= 1.0 / 45.0 - 1e-4; }   // 60 帧档（16.7 ms）及以上不补；45 帧档（22.2 ms → 90）、40 帧档（25 ms → 80）、30 帧档（33.3 ms → 60）、20 帧档（50 ms）补
static inline int dm_fi_should_interp(double declared_period, double gap) {
    if (!dm_fi_tier(declared_period)) return 0;
    return gap > 0 && gap <= declared_period * 1.25;
}

// 实测节拍（12-13 iPhone 实机，引擎 3d8384321，两局）：补帧开着时每 300 帧的报告全是 interpolated 2 / declined 296，挡在「60 帧档一律不补」上。
//   声明交换间隔 1、实际长期只按整数个自己的节拍交帧的游戏（不少游戏的引擎内部锁 30 / 20，交换间隔照样声明 1）在这条规则下永远补不了，
//   玩家局中开关补帧也看不到任何变化。这里按实测交帧间隔认档：稳定落在声明节拍的整数倍（2 / 3 拍）时，把 k × 声明节拍当有效周期
//   （deltaTime / 补出帧与真帧的间隔 / GPU 预算同一口径）。
//   只认「稳定」整数拍：声明 60 帧档、多数帧仍是 1 拍、偶发 2 拍的重场景（本机两局实测就是这种：p50 16.7 ms、p95 25–50 ms）判 1 拍 → 不补，
//   与旧行为逐字一致（「60 帧档跑不满补出来是慢动作」那条理由仍然生效）。只对声明 60 帧档生效：其它档位（45 / 40 / 30 / 20）本来就在补帧档里，原规则不变。
// 稳定性：间隔取 EMA（每次 0.2，约 5 帧）；上 2 拍门槛 1.75 倍、回落 1.45 倍，上 3 拍 2.7、回落 2.45（迟滞）。
//   1 拍与 2 拍交替（16.7 / 33.3，EMA ≈ 25 ms）判 1 拍 → 不补；只有稳定掉到 2 拍才补。
//   断流（切后台、刚打开补帧、HDR 旁路若干帧）超过 6 倍声明节拍 → 从 1 拍重新起算，不拿停走前的老读数补。
typedef struct { uint32_t k; double ema; } dm_fi_rate_t;
static inline double dm_fi_rate_step(dm_fi_rate_t *r, double declared_period, double gap) {
    if (declared_period <= 0) { r->k = 1; r->ema = 0; return declared_period; }
    if (!r->k) r->k = 1;
    if (gap <= 0 || gap > declared_period * 6) { r->k = 1; r->ema = 0; return declared_period; }
    r->ema = r->ema > 0 ? r->ema * 0.8 + gap * 0.2 : gap;
    double ratio = r->ema / declared_period;
    if (r->k == 3 && ratio < 2.45) r->k = 2;
    else if (r->k >= 2 && ratio < 1.45) r->k = 1;
    else if (ratio >= 2.7) r->k = 3;
    else if (ratio >= 1.75) r->k = 2;
    if (dm_fi_tier(declared_period)) r->k = 1;   // 声明就是低档：实测只用于诊断，不把它的周期改小 / 改大
    return r->k * declared_period;
}
// 有效节拍：声明 60 帧档时按实测整数拍放大，其它档位原样返回
static inline double dm_fi_rate_eff(dm_fi_rate_t *r, double declared_period, double gap) {
    double eff = dm_fi_rate_step(r, declared_period, gap);
    return dm_fi_tier(declared_period) ? declared_period : eff;
}
// 按有效节拍判这一帧补不补：k > 1 时还要求这一帧真的按放大后的整数拍交（间隔不小于有效周期的 0.75 倍），
//   否则游戏刚提速、k 还没回落的那几帧会按放大后的周期出图，真帧比补出帧来得快，画面上多一帧旧画面（k == 1 时与原规则逐字一致）
static inline int dm_fi_should_interp_rate(double eff_period, double gap, uint32_t k) {
    if (!dm_fi_should_interp(eff_period, gap)) return 0;
    return k <= 1 || gap >= eff_period * 0.75;
}

enum {
    DM_FI_ACT_SKIP = 0,     // 持续跑不满或 60 帧档：跳过槽 1 整段缩拷 / 光流 / MetalFX，只上真帧
    DM_FI_ACT_CAPTURE = 1,  // 仅缩拷与亮度下采样（首帧或恢复第 1 帧），不跑 MetalFX、不上补帧
    DM_FI_ACT_PRIME = 2,    // 静默预热历史（孤立单帧迟到或恢复第 2 帧）：跑光流 + MetalFX 保持历史连续，不上补帧
    DM_FI_ACT_INTERP = 3,   // 正常补帧并上屏
};

typedef struct {
    uint32_t consec_declined;
    uint32_t resume_ok;
    uint8_t paused;
} dm_fi_pace_t;

// 持续跑不满时停掉白算的 prime，并用迟滞恢复避免 120 Hz ProMotion 屏逐帧开关补帧导致频闪：
//   - 非补帧档（60 帧档）：重置状态、跳过；
//   - 孤立单帧迟到（consec_declined == 1）：保留单次 prime 维持历史连续（对齐 t_fi_link ⑤ 第 3 遍）；
//   - 连续 >=2 帧迟到：进入暂停，整段跳过槽 1（省下 4.5–6 ms GPU 负载与发热）；
//   - 暂停后恢复：需连续 3 帧达标——第 1 帧 CAPTURE、第 2 帧 PRIME（静默重置历史）、第 3 帧起恢复 INTERP；中途迟到立刻回零。
static inline int dm_fi_pace_step(dm_fi_pace_t *p, int tier_ok, int allow) {
    if (!tier_ok) {
        p->consec_declined = 0;
        p->resume_ok = 0;
        p->paused = 0;
        return DM_FI_ACT_SKIP;
    }
    if (!allow) {
        p->resume_ok = 0;
        if (p->paused) return DM_FI_ACT_SKIP;
        if (++p->consec_declined >= 2) {
            p->paused = 1;
            return DM_FI_ACT_SKIP;
        }
        return DM_FI_ACT_PRIME;
    }
    p->consec_declined = 0;
    if (!p->paused) return DM_FI_ACT_INTERP;
    p->resume_ok++;
    if (p->resume_ok == 1) return DM_FI_ACT_CAPTURE;
    if (p->resume_ok == 2) return DM_FI_ACT_PRIME;
    p->paused = 0;
    p->resume_ok = 0;
    return DM_FI_ACT_INTERP;
}
// GPU 预算（12-06 #2622 D-2ANW）：插值和游戏画面共用一块 GPU，一帧里「游戏画面 GPU + 一次插值 GPU」要装得进声明周期，否则补帧本身把游戏拖到跑不满
//   （iPad Air M4 30 帧档：游戏 27 ms + 插值 8.3 ms ≈ 35.3 ms > 33.3 ms，帧时 p50 35.2–36.0 ms、25–28 帧，游戏按帧推进 = 慢动作；间隔在 1.25 倍内，上面的跑满规则照补）。
//   超过周期的 FI_BUDGET_HI 就不补（也不为维持历史白编插值），回到 FI_BUDGET_LO 以下才恢复（迟滞：恢复后合计会再加上插值那一份，不来回跳）。
//   was_ok：上一帧是否在预算内；game_s / fi_s：游戏画面每帧 GPU / 每次插值 GPU 的近期均值（秒），任一还没有读数（≤ 0）就照补
#define FI_BUDGET_HI 0.95
#define FI_BUDGET_LO 0.85
static inline int dm_fi_budget_ok(int was_ok, double declared_period, double game_s, double fi_s) {
    if (declared_period <= 0 || game_s <= 0 || fi_s <= 0) return 1;
    return game_s + fi_s <= declared_period * (was_ok ? FI_BUDGET_HI : FI_BUDGET_LO);
}
