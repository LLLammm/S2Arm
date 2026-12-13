#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 S2Arm contributors
"""下载 GitHub Actions 产物：先取签名地址，再走国内镜像（12-13 维护者：GitHub 下载一律先套镜像，别干等）。

为什么不能直接用 gh api / curl 拉：
  - `gh api .../artifacts/<id>/zip` 的直连在国内经常只有几十 KB/s（376 MB 要两小时），而镜像能到几百 KB/s；
  - 签名地址在 api.github.com 上要鉴权，镜像不转 Authorization，所以先本地取 Location，再把那条
    Azure 签名地址整个套镜像前缀（镜像只提速内容、不改字节）。
  - 签名有效期约 10 分钟：取到就下，别中途长时间停。

用法：
  python -X utf8 tools/gh_artifact_pull.py --id 16656747517 --dest out/pkg.zip
  python -X utf8 tools/gh_artifact_pull.py --run 49065467901 --name S2Arm-win-x64-direct-install --dest out/pkg.zip
镜像：S2A_GH_MIRROR 换第一个前缀（缺省 gh-proxy.com），失败依次换 ghproxy.net / gh-proxy.net；S2A_MIRROR=0 直连。
"""
import argparse
import json
import os
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "pack" / "jobs"))
import core   # noqa: E402  取件（超时 / 整份核长 / 重试）与镜像口径同一份


def gh(*args):
    r = subprocess.run(["gh", *args], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit("gh %s 失败：%s" % (" ".join(args), (r.stderr or r.stdout).strip()[-300:]))
    return r.stdout


def repo_slug():
    return json.loads(gh("repo", "view", "--json", "nameWithOwner"))["nameWithOwner"]


def artifact_id(run, name):
    data = json.loads(gh("api", "repos/%s/actions/runs/%s/artifacts" % (repo_slug(), run)))
    for a in data.get("artifacts", []):
        if a["name"] == name:
            return a["id"]
    raise SystemExit("run %s 里没有产物 %s（有：%s）" % (run, name, ", ".join(a["name"] for a in data.get("artifacts", []))))


def signed_url(aid, timeout=60):
    """api.github.com 的 302 Location（Azure 签名地址，约 10 分钟有效）。不吃镜像：这一步要鉴权。"""
    api = "https://api.github.com/repos/%s/actions/artifacts/%s/zip" % (repo_slug(), aid)
    tok = gh("auth", "token").strip()
    req = urllib.request.Request(api, headers={"Authorization": "Bearer " + tok, "Accept": "application/vnd.github+json", "User-Agent": "S2Arm-build"})

    class NoRedirect(urllib.request.HTTPRedirectHandler):
        def redirect_request(self, *a, **k):
            return None
    try:
        urllib.request.build_opener(NoRedirect).open(req, timeout=timeout)
    except urllib.error.HTTPError as e:
        loc = e.headers.get("Location")
        if e.code in (301, 302, 303, 307, 308) and loc:
            return loc
        raise SystemExit("取签名地址失败：HTTP %s %s" % (e.code, (e.read() or b"")[:200]))
    raise SystemExit("api.github.com 没有给重定向（产物不存在 / 权限不足）")


def mirrors():
    if os.environ.get("S2A_MIRROR", "1") == "0":
        return [""]
    first = os.environ.get("S2A_GH_MIRROR") or "https://gh-proxy.com/"
    if not first.endswith("/"):
        first += "/"
    return [first, "https://ghproxy.net/", "https://gh-proxy.net/"]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--id", type=int, help="产物 id（Actions API 的 artifacts[].id）")
    g.add_argument("--run", type=int, help="运行 id（配合 --name）")
    ap.add_argument("--name", help="--run 时的产物名")
    ap.add_argument("--dest", required=True)
    a = ap.parse_args(argv)
    aid = a.id if a.id else artifact_id(a.run, a.name)
    loc = signed_url(aid)
    dest = Path(a.dest)
    dest.parent.mkdir(parents=True, exist_ok=True)
    last = None
    for m in mirrors():
        url = m + loc
        print("[pull] %s" % (m or "direct"), flush=True)
        try:
            core.download(url, dest)
            print("[pull] %s（%.1f MB）" % (dest, dest.stat().st_size / 1048576.0), flush=True)
            return 0
        except OSError as e:
            last = e
            print("[pull] 没下全，换下一个镜像：%s" % e, flush=True)
    raise SystemExit("[pull] 所有镜像都没下全：%s" % last)


if __name__ == "__main__":
    sys.exit(main())
