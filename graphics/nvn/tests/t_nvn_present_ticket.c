// 上屏票号环（graphics/nvn/gfx/nvn/nvn_present_ticket.h）：窗口序号 → 后端票号。
// 按真实时序跑：每次 presents 先记票号，读的是 8 / 9 次之前那两帧（hle_nvn.c 的上屏统计与 fstep 判据）。
// 负对照同时跑旧写法（直接拿序号当票号）：第一个窗口里两者必须逐字等价，第二个窗口里旧写法必须查错。
#include <stdio.h>
#include "../gfx/nvn/nvn_present_ticket.h"

#define N 4096
static double g_pres_t[N];   // 后端：票号 → 上屏时间（秒），0 = 没记（同 nvn_be_presented_time）
static double presented_time(uint64_t n) { return n && n < N ? g_pres_t[n] : 0; }
static void backend_reset(uint64_t first, uint64_t last, uint64_t tbase) {
    for (uint64_t k = 0; k < N; k++) g_pres_t[k] = 0;
    for (uint64_t k = first; k <= last; k++) g_pres_t[k] = (double)(k - first + 1) * 0.001 + (double)tbase;
}

int main(void) {
    int bad = 0, n = 0;
    // 两个 guest：后端票号 1..40 / 41..80（不重起），窗口自己的 presents 各从 1 起
    static nvn_present_tickets r1 = {{0}}, r2 = {{0}};
    double expected1[41] = {0}, expected2[41] = {0};
    backend_reset(1, 40, 0);
    for (uint64_t s = 1; s <= 40; s++) expected1[s] = g_pres_t[s];
    backend_reset(41, 80, 0);
    for (uint64_t s = 1; s <= 40; s++) expected2[s] = g_pres_t[40 + s];

    // 1) 第一个窗口：新写法与旧写法逐字等价（读 presents-8 / -9）
    backend_reset(1, 40, 0);
    for (uint64_t s = 1; s <= 40; s++) {
        nvn_present_ticket_put(&r1, s, s);
        if (s <= 9) continue;
        uint64_t pn = s - 8;
        double olda = presented_time(pn), oldb = presented_time(pn - 1);
        double newa = presented_time(nvn_present_ticket_at(&r1, pn)), newb = presented_time(nvn_present_ticket_at(&r1, pn - 1));
        n++;
        if (olda != expected1[pn] || oldb != expected1[pn - 1] || olda != newa || oldb != newb) {
            bad++; printf("FAIL 首窗 presents=%llu：期望 %f/%f → 旧 %f/%f 新 %f/%f\n", (unsigned long long)s,
                          expected1[pn], expected1[pn - 1], olda, oldb, newa, newb);
        }
    }
    printf("%s 首窗：旧写法与票号环逐字等价（31 帧）\n", bad ? "FAIL" : "PASS");

    // 2) 第二个窗口：新写法读的是本窗口第 pn 帧的票号
    backend_reset(41, 80, 0);
    int bad2 = 0, neg_old_ok = -1, neg_new_ok = 0;
    for (uint64_t s = 1; s <= 40; s++) {
        nvn_present_ticket_put(&r2, s, 40 + s);
        if (s <= 9) continue;
        uint64_t pn = s - 8;
        double a = presented_time(nvn_present_ticket_at(&r2, pn)), b = presented_time(nvn_present_ticket_at(&r2, pn - 1));
        n++;
        if (a != expected2[pn] || b != expected2[pn - 1]) { bad2++; bad++; }
        if (s == 20) {   // 3) 负对照（在第 20 次 presents 的当拍取，环里是最近 16 帧）
            double old_a = presented_time(pn);
            neg_old_ok = old_a == expected2[pn]; neg_new_ok = a == expected2[pn];
        }
    }
    printf("%s 次窗：票号环取到本窗口的票号（31 帧）\n", bad2 ? "FAIL" : "PASS");
    printf("%s 负对照 presents=20：旧票号 12（%s）→ 新票号 52（%s）\n",
           (neg_old_ok == 0 && neg_new_ok) ? "PASS" : "FAIL", neg_old_ok ? "碰巧对" : "错窗", neg_new_ok ? "本窗" : "错");
    n++; bad += (neg_old_ok == 0 && neg_new_ok) ? 0 : 1;

    // 4) 环回绕：连续 64 次 presents，每次仍取到 8 / 9 次之前的票号
    {
        static nvn_present_tickets r = {{0}};
        backend_reset(1000, 1064, 0);
        int badw = 0;
        for (uint64_t s = 1; s <= 64; s++) {
            nvn_present_ticket_put(&r, s, 1000 + s);
            if (s <= 9) continue;
            uint64_t pn = s - 8;
            double wanta = g_pres_t[1000 + pn], wantb = g_pres_t[1000 + pn - 1];
            double a = presented_time(nvn_present_ticket_at(&r, pn)), b = presented_time(nvn_present_ticket_at(&r, pn - 1));
            n++;
            if (a != wanta || b != wantb) { badw++; bad++; }
        }
        printf("%s 回绕：16 项环连续 64 帧仍取到 8 / 9 次之前的票号\n", badw ? "FAIL" : "PASS");
    }

    printf("%d 项，失败 %d\n", n, bad);
    return bad ? 1 : 0;
}
