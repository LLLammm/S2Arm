// 出图补帧的逐帧判定（nvn_present_fi.inc 用，单测 graphics/nvn/tests/t_nvn_fi_rule.c）。
// 只给游戏自己按 30 帧档（交换间隔 2）或更低档推进、并且这一帧跑满了自己节拍的帧补到显示刷新率；游戏声明 60 帧档（交换间隔 1）的默认不补：
//   60 帧档跑满时补出来是多余的（60 → 120 只多烧 GPU），所以 1 拍的帧原图直接上屏。
//   唯一的例外是重场景掉拍（12-13 加，dm_fi_heavy_*）：这一帧真的晚了一拍以上时，按实测间隔补一帧，把 60/30 的锯齿补回均匀一拍；
//   「跑满」看这一帧与上一帧游戏交帧的间隔是否在声明周期的 1.25 倍以内，跑不满的那一帧原图直接上屏、不补
// declared_period：游戏声明的出图节拍（秒，hle_nvn.c present_period：交换间隔 × 刷新周期）；gap：这一帧与上一帧游戏交帧的间隔（秒，第一帧给 0）
#pragma once
#include <stdint.h>

static inline int dm_fi_tier(double declared_period) { return declared_period >= 1.0 / 45.0 - 1e-4; }   // 60 帧档（16.7 ms）及以上不补；45 帧档（22.2 ms → 90）、40 帧档（25 ms → 80）、30 帧档（33.3 ms → 60）、20 帧档（50 ms）补
static inline int dm_fi_should_interp(double declared_period, double gap) {
    if (!dm_fi_tier(declared_period)) return 0;
    return gap > 0 && gap <= declared_period * 1.25;
}

// 实测掉拍（12-13 iPhone 实机，引擎 3d8384321，两局）：补帧开着时每 300 帧的报告全是 interpolated 2 / declined 296，挡在「60 帧档一律不补」上。
//   这款游戏声明交换间隔 1（60 帧档），但重场景里一半帧按 1 拍交、一半按 2 拍（p50 16.7 ms、p95 30–50 ms）——屏幕上就是 60/30 交替的锯齿。
//   只在「这一帧确实晚了」时补，并且用实测间隔当这一帧的有效周期（deltaTime / 补出帧与真帧的间隔 / GPU 预算同一口径）：
//   晚了的那一拍里放一帧补出的画面，两帧按实际间隔各占一半，屏幕上回到均匀的一拍；1 拍（跑满）的帧照旧不补。
// 进出（迟滞）：把「这一帧间隔超过声明周期 1.75 倍」当作一次掉拍，取 EMA（步长 1/16，约 16 帧）；
//   >= 0.25 进入重场景补帧，< 0.10 退出（退出后不缩拷、不跑 MetalFX，回到 60 帧档原样）。断流（> 6 × 声明周期）清零。
//   1.75 倍门槛（29.2 ms）：45 / 40 帧的抖动仍按原样放过，只为真掉到 2 拍（33 ms）的帧付缩拷成本。
// 只对声明 60 帧档生效：其它档位（45 / 40 / 30 / 20）本来就在补帧档里，原规则逐字不变。
typedef struct { double late_ema; uint8_t on; } dm_fi_heavy_t;
static inline int dm_fi_heavy_step(dm_fi_heavy_t *h, double declared_period, double gap) {
    if (declared_period <= 0) { h->late_ema = 0; h->on = 0; return 0; }
    if (gap <= 0 || gap > declared_period * 6) { h->late_ema = 0; h->on = 0; return 0; }   // 断流：不拿停走前的老读数补
    double late = gap > declared_period * 1.75 ? 1.0 : 0.0;
    h->late_ema += (late - h->late_ema) / 16.0;
    if (h->late_ema >= 0.25) h->on = 1;
    else if (h->late_ema < 0.10) h->on = 0;
    return h->on;
}
// 这一帧的有效周期：重场景只认实测间隔，夹在声明周期的 1–4 倍之间（超出 = 卡顿 / 加载，不补）
static inline double dm_fi_heavy_period(double declared_period, double gap) {
    if (gap < declared_period) return declared_period;
    if (gap > declared_period * 4) return declared_period * 4;
    return gap;
}
// 这一帧补不补：重场景里只在真的掉拍（> 1.75 倍）且不超过 4 拍时才补
static inline int dm_fi_heavy_allow(double declared_period, double gap, int on) {
    return on && gap > declared_period * 1.75 && gap <= declared_period * 4;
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
