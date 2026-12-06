// 着色器库预热后按宿主低区余量决定是否释放（D-92BW 演进）：
//   iPad mini 6 等低区虚拟地址紧张设备（最大连续空洞 < 4 GB）预热后释放仅预热用过的库，防止宿主低区耗尽；
//   带提高内存上限权限的大地址 iPhone / iPad（如日志实测低区最大空洞 20 GB）默认保留预热库，
//   消除局内 961 次同步补回（合计 6956 ms、单次最长 776 ms）的严重卡顿。
//   DM_NVN_SH_RELEASE=1 / 0 仍可强制放 / 不放；macOS 照旧默认不放。
#pragma once
#include <stdint.h>
#include <stdlib.h>

enum { NVN_SH_KEEP_HOLE_MB = 4096 };

static inline int nvn_sh_release_decide(const char *env, int is_ios, uint64_t largest_hole_bytes, int mem_tight) {
    if (env && *env) return atoi(env) > 0;
    if (!is_ios) return 0;
    if (mem_tight) return 1;
    if (largest_hole_bytes >= ((uint64_t)NVN_SH_KEEP_HOLE_MB << 20)) return 0;
    return 1;
}
