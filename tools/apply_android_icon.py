#!/usr/bin/env python3
"""把 res/ 里的 launcher 图标补进 loppe-cli 打好的 APK。

为什么要这一步：loppe-cli 的安卓打包**不支持资源目录**（aapt2 link 不带 -S，build.lpj 里
也没有 res 字段 —— 实测写了会被忽略），而 launcher 图标必须是资源（`android:icon` 只能指
资源 id）。源清单里如果直接写 `@mipmap/ic_launcher`，loppe-cli 自己的 aapt2 就会报
"resource not found"，连 APK 都打不出来。

所以图标在 build 之后单独贴：
  1. 复制清单，往 <application> 注入 android:icon（**源清单保持干净**，loppe-cli 才能正常链）
  2. aapt2 compile/link 出「只有清单 + 资源」的壳 APK（min/target sdk 从 build.lpj 读）
  3. 把壳里的 AndroidManifest.xml / resources.arsc / res/** 覆盖进真 APK，其余条目原样搬
  4. zipalign + apksigner，用工具链自带的 debug.keystore —— 与 loppe-cli 同一把钥匙，
     证书指纹一致，所以 `adb install -r` 能直接覆盖，不用先卸载

用法：
  python tools/make_icon.py                 # 先出图（改了设计才需要）
  python tools/apply_android_icon.py        # 贴进构建产物（Debug；加 Release 参数打 Release）

等 loppe-cli 支持 res 之后，这个脚本和源清单里的注入都可以删掉。
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ANDROID = ROOT / "lopperelay-android"
RES = ANDROID / "res"


def find_toolchain() -> Path:
    """loppe 安装根：LOPPE_HOME > %LOCALAPPDATA%\\Programs\\Loppe > 常见默认位置。"""
    candidates = []
    if os.environ.get("LOPPE_HOME"):
        candidates.append(Path(os.environ["LOPPE_HOME"]))
    if os.environ.get("LOCALAPPDATA"):
        candidates.append(Path(os.environ["LOCALAPPDATA"]) / "Programs" / "Loppe")
    candidates.append(Path.home() / "AppData" / "Local" / "Programs" / "Loppe")
    for path in candidates:
        if (path / "toolchain" / "android" / "build-tools" / "aapt2.exe").exists():
            return path
    raise SystemExit("找不到 loppe 安装目录（设 LOPPE_HOME 指过去）")


def read_sdk_levels() -> tuple[int, int]:
    """min/target sdk 以 build.lpj 为准：链壳 APK 时要用同一个值，否则清单里会缺 uses-sdk。"""
    text = (ANDROID / "build.lpj").read_text(encoding="utf-8")

    def pick(key: str, default: int) -> int:
        found = re.search(rf"^\s*{key}\s*=\s*(\d+)", text, re.MULTILINE)
        return int(found.group(1)) if found else default

    return pick("min_api", 21), pick("target_sdk", 33)


def run(cmd: list[str], **kwargs) -> None:
    result = subprocess.run(cmd, capture_output=True, text=True, **kwargs)
    if result.returncode != 0:
        sys.stderr.write(" ".join(str(c) for c in cmd) + "\n")
        sys.stderr.write(result.stdout + result.stderr)
        raise SystemExit(f"命令失败（退出码 {result.returncode}）")
    return result


def manifest_with_icon(stage: Path) -> Path:
    """源清单 + android:icon。只在暂存区改，源文件不动（动了 loppe-cli 就链不过）。"""
    source = (ANDROID / "AndroidManifest.xml").read_text(encoding="utf-8")
    if 'android:icon=' in source:
        return Path(ANDROID / "AndroidManifest.xml")
    patched = source.replace(
        "<application",
        '<application\n        android:icon="@mipmap/ic_launcher"\n        android:roundIcon="@mipmap/ic_launcher"',
        1,
    )
    target = stage / "AndroidManifest.xml"
    target.write_text(patched, encoding="utf-8")
    return target


def build_shell(loppe: Path, stage: Path, manifest: Path) -> Path:
    """只有「清单 + 资源」的壳 APK。"""
    tools = loppe / "toolchain" / "android" / "build-tools"
    android_jar = loppe / "toolchain" / "android" / "platforms" / "android-33" / "android.jar"
    min_sdk, target_sdk = read_sdk_levels()

    res_zip = stage / "res.zip"
    run([str(tools / "aapt2.exe"), "compile", "--dir", str(stage / "res"), "-o", str(res_zip)])

    shell = stage / "shell.apk"
    run([
        str(tools / "aapt2.exe"), "link",
        "-o", str(shell),
        "-I", str(android_jar),
        "--manifest", str(manifest),
        "--min-sdk-version", str(min_sdk),
        "--target-sdk-version", str(target_sdk),
        "--auto-add-overlay",
        str(res_zip),   # 编译产物按位置参数传（这版 aapt2 没有 -S）
    ])
    return shell


def merge(apk: Path, shell: Path, stage: Path) -> Path:
    """把壳里的清单与资源覆盖进真 APK；其余条目（dex / .so / assets）原样搬。"""
    with zipfile.ZipFile(shell) as zf:
        shell_names = set(zf.namelist())
        resource_entries = {
            name: zf.read(name)
            for name in shell_names
            if name in ("AndroidManifest.xml", "resources.arsc") or name.startswith("res/")
        }

    merged = stage / "merged.apk"
    with zipfile.ZipFile(apk) as src, zipfile.ZipFile(merged, "w", zipfile.ZIP_DEFLATED) as dst:
        for item in src.infolist():
            name = item.filename
            # 旧签名要丢掉（重签会生成新的）；资源相关条目整段用壳里的替换
            if name.startswith("META-INF/") and name.upper().endswith((".SF", ".RSA", ".DSA", ".MF")):
                continue
            if name in resource_entries or name.startswith("res/"):
                continue
            info = zipfile.ZipInfo(name, date_time=item.date_time)
            info.compress_type = item.compress_type
            info.external_attr = item.external_attr
            dst.writestr(info, src.read(name))

        for name, data in sorted(resource_entries.items()):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            # resources.arsc 必须**不压缩**且 4 字节对齐，否则 targetSdk 30+ 直接装不上
            # （installPackageLI: requires the resources.arsc ... stored uncompressed and aligned）
            info.compress_type = (
                zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
            )
            dst.writestr(info, data)
    return merged


def sign(loppe: Path, merged: Path, stage: Path) -> Path:
    tools = loppe / "toolchain" / "android" / "build-tools"
    keystore = loppe / "toolchain" / "android" / "debug.keystore"
    aligned = stage / "aligned.apk"
    signed = stage / "signed.apk"
    run([str(tools / "zipalign.exe"), "-f", "-p", "4", str(merged), str(aligned)])
    run([
        str(tools / "apksigner.bat"), "sign",
        "--ks", str(keystore),
        "--ks-key-alias", "androiddebugkey",
        "--ks-pass", "pass:android",
        "--key-pass", "pass:android",
        "--out", str(signed),
        str(aligned),
    ])
    return signed


def main() -> None:
    config = sys.argv[1] if len(sys.argv) > 1 else "Debug"
    apk = ANDROID / "build" / config / "lopperelay_android.apk"
    if not apk.exists():
        raise SystemExit(f"没有构建产物：{apk}（先跑 loppe-cli build）")
    if config.lower().startswith("release"):
        raise SystemExit("Release 用的是自己的 keystore，这里不代签 —— 用 .loppe/release_signing.conf 那套")

    loppe = find_toolchain()
    # aapt2 / zipalign 是原生程序，命令行按本机 ANSI 解释：工程路径里有中文（05_新项目）时
    # 直接传进去会 "failed to open directory"。所以全部在 ASCII 临时目录里干活，最后拷回去。
    stage = Path(tempfile.mkdtemp(prefix="lopperelay_icon_"))
    try:
        local_apk = stage / "in.apk"
        shutil.copyfile(apk, local_apk)
        shutil.copytree(RES, stage / "res")

        manifest = manifest_with_icon(stage)
        shell = build_shell(loppe, stage, manifest)
        merged = merge(local_apk, shell, stage)
        signed = sign(loppe, merged, stage)
        shutil.copyfile(signed, apk)
    finally:
        shutil.rmtree(stage, ignore_errors=True)
    print(f"图标已贴进 {apk.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
