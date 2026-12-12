#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 S2Arm contributors
"""Windows 直装包快路径（12-12）：复用已组装的基包，只换每提交要变的部分。

bundle_win.py 全量跑从零组装一切（引擎快照 + 预编件 + 随包运行时 + 壳 + 补丁，~10 分钟）；每提交包真正变的只有
Engine（源码快照 + 预编件身份 + seal）与 Shell（每提交壳号）。本路：基包原样拷来（Runtime / ThirdParty / Fonts /
skill / 补丁库等不变件不动），只重建 Engine、放新壳、smoke、dotnet publish。分钟级。
基包缺了 / 第一次用：先跑一次 bundle_win.py 全量组装。
依据：out\\S2Arm-win-x64-b9264cd4b 的 Runtime / ThirdParty / Fonts 全是 12-10 旧件、Engine 与 Shell 是 12-12 换的——
之前就是这条在位复用路在出每提交包。
用法：
  python -X utf8 tools/bundle_win_fast.py <基包目录> <目标目录> --shell <预编壳目录> [--tzdata <时区目录>] [--skip-dotnet]
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
for _p in (ROOT / "launchers/windows", ROOT / "launchers/macos", ROOT / "pack/jobs", ROOT / "tools", ROOT):
    sys.path.insert(0, str(_p))
import bundle_engine          # noqa: E402  快照 / 指纹 / seal 与 bundle_win 同一份
import bundle_prepare_win     # noqa: E402
import bundle_win             # noqa: E402  snapshot / check_shells / copy_shells / smoke_reader


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("base"); ap.add_argument("target"); ap.add_argument("--shell", required=True)
    ap.add_argument("--tzdata", help="时区目录（非空 output/）；缺省 ci-inputs/tzdata")
    ap.add_argument("--skip-dotnet", action="store_true")
    a = ap.parse_args(argv)
    base, target = Path(a.base).resolve(), Path(a.target).resolve()
    if base == target:
        raise SystemExit("【红】base 与 target 同目录")
    if not (base / "Engine/engine.json").is_file():
        raise SystemExit(f"【红】{base} 不是组装好的基包（没有 Engine/engine.json）：先跑一次 bundle_win.py")
    if target.exists():
        shutil.rmtree(target)   # 不混旧件（同 bundle_win 的口径）
    rc = subprocess.run(["robocopy", str(base), str(target), "/MIR", "/NFL", "/NDL", "/NJH", "/NJS", "/R:1", "/W:1"]).returncode
    if rc >= 8:
        raise SystemExit(f"【红】robocopy 回 {rc}")
    engine = target / "Engine"
    shutil.rmtree(engine, ignore_errors=True)
    print(f"[fast] 引擎快照：{bundle_win.snapshot(engine)} 个文件", flush=True)
    bundle_prepare_win.bundle(engine)
    tz = Path(a.tzdata).resolve() if a.tzdata else (ROOT / "ci-inputs" / "tzdata").resolve()
    if not (tz / "output").is_dir():
        raise SystemExit(f"【红】时区 {tz} 没有 output/")
    shutil.copytree(tz, engine / "Binaries/Prepare/Tzdata")
    identity = bundle_engine.seal_snapshot(engine, bundle_engine.source_fingerprint(ROOT))
    print(f"[fast] engine.json：{identity[:16]}", flush=True)
    shell = Path(a.shell).resolve()
    bundle_win.check_shells(shell)
    # 基包拷来的旧壳先删：copy_shells 的 copytree 不覆盖已存在目录（dirs_exist_ok=False），首跑红在 FileExistsError
    for stale in (target / "Shell", target / "Shell-tvOS"):
        shutil.rmtree(stale, ignore_errors=True)
    bundle_win.copy_shells(target, shell)
    bundle_win.smoke_reader(target / "Runtime", engine)
    if not a.skip_dotnet:
        r = subprocess.run(["dotnet", "publish", str(ROOT / "launchers/windows/launcher/App/S2Arm.csproj"),
                            "-c", "Release", "-r", "win-x64", "--self-contained", "true", "-o", str(target)], cwd=str(ROOT))
        if r.returncode:
            raise SystemExit(f"【红】dotnet publish 回 {r.returncode}")
    for p in ("S2Arm.exe", "Engine/engine.json", "Shell/manifest.json", "Runtime/python/python.exe", "ThirdParty/Impactor"):
        if not (target / p).exists():
            raise SystemExit(f"【红】缺 {p}")
    size = sum(q.stat().st_size for q in target.rglob("*") if q.is_file())
    print(f"🟢 快包 → {target}（{size / 2**30:.2f} GB）", flush=True)


if __name__ == "__main__":
    main()