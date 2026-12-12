// 上屏票号环（hle_nvn.c 用，单测 graphics/nvn/tests/t_nvn_present_ticket.c）。
// 后端的上屏时间表（nvn_mtl.m 的 g_pres）按后端全局票号索引；票号由 present_enqueue 的 ++g_pq_in 发，
//   从进程启动起连续递增，换局 / 新建窗口都不重起（nvn_session.inc 的会话重置清 g_pq[]、g_pq_* 计数之外的量，不清 g_pq_in）。
// 窗口自己的 presents 是逐窗口序号：新窗口从 0 起。第一个窗口里序号与票号一一相等，第二个 guest 起就错位，
//   拿序号查 g_pres 全部落空（presented_time 返回 0）→ 上屏统计断流、fstep 的 on-screen 判据失效。
// 所以每个窗口记一张「序号 → 票号」的 16 项环；查上屏时间先用本条上屏的票号，再查后端。
#pragma once
#include <stdint.h>

#define NVN_PRESENT_TICKETS 16
typedef struct { uint64_t t[NVN_PRESENT_TICKETS]; } nvn_present_tickets;

static inline void nvn_present_ticket_put(nvn_present_tickets *r, uint64_t seq, uint64_t ticket) {
    r->t[seq % NVN_PRESENT_TICKETS] = ticket;
}
static inline uint64_t nvn_present_ticket_at(const nvn_present_tickets *r, uint64_t seq) {
    return r->t[seq % NVN_PRESENT_TICKETS];
}
