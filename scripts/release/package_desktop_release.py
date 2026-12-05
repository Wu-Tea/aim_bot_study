"""Package the current Windows desktop Release, including local profiles and their engines."""

import argparse
import filecmp
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import tomllib
import zipfile


ROOT = Path(__file__).resolve().parents[2]
RELEASE = Path("native/build/Release")
TENSORRT_DLLS = ("nvinfer_10.dll", "nvinfer_plugin_10.dll")


def package(output, shared_bin=None):
    if output.suffix.lower() != ".zip":
        raise ValueError("Use a .zip output path")
    if output.exists():
        raise FileExistsError(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    if shared_bin:
        shared_bin = shared_bin.resolve(strict=True)
        for name in TENSORRT_DLLS:
            if not filecmp.cmp(ROOT / RELEASE / name, shared_bin / name, shallow=False):
                raise ValueError(f"Installed TensorRT DLL differs from this Release: {name}")

    sys.path.insert(0, str(ROOT / "python"))
    from desktop_app.workspace import toml_text

    with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
        stage = Path(temporary) / output.stem

        def copy(relative):
            dest = stage / relative
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / relative, dest)

        for relative in (
            "启动助手.vbs", "python/project_paths.py", "native/controller_native/editable_parameters.json",
            "scripts/launch/gamepad_fusion_background_start.ps1",
            "scripts/launch/gamepad_fusion_background_stop.ps1", "scripts/launch/gamepad_native_background_start.ps1",
            "tools/long_capture/arm.ps1", "tools/long_capture/stop.ps1", "tools/long_capture/monitor.ps1",
            "tools/long_capture/validate.ps1", "tools/long_capture/README.txt",
        ):
            copy(relative)
        for name in ("cod_native_runtime.exe", "canvas_preview.exe", "fusion_canvas.exe", "SDL2.dll", "ViGEmClient.dll"):
            copy(RELEASE / name)
        if shared_bin:
            marker = stage / "runtime_deps/tensorrt-bin.txt"
            marker.parent.mkdir()
            marker.write_text(str(shared_bin) + "\n", encoding="utf-16")
        else:
            for name in TENSORRT_DLLS:
                copy(RELEASE / name)

        # Include the Vite output as one unit: lazy-loaded components also have assets.
        copy("python/desktop_app/web_ui/dist/index.html")
        for pattern in ("python/desktop_app/*.py", "python/desktop_app/web_ui/dist/assets/**/*",
                        "resources/curves/*.json", "profiles/curves/*.json"):
            for p in ROOT.glob(pattern):
                if p.is_file() and not p.name.startswith("test_"):
                    copy(p.relative_to(ROOT))
        if (ROOT / "runs/desktop/ui.json").is_file():
            copy("runs/desktop/ui.json")

        engines = {}

        def include_engine(config):
            vision = config.get("runtime", {}).get("vision", {})
            ref = vision.get("model_path")
            if not ref:
                return False
            source = (ROOT / ref).resolve(strict=True)
            if source not in engines:
                models = ROOT / "models"
                if source.is_relative_to(models):
                    relative = source.relative_to(ROOT)
                else:
                    relative = Path("models/imported") / str(len(engines)) / source.name
                    while (ROOT / relative).exists() or (stage / relative).exists():
                        relative = relative.parent.with_name(relative.parent.name + "_") / source.name
                dest = stage / relative
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, dest)
                engines[source] = relative.as_posix()
            vision["model_path"] = engines[source]
            return ref != vision["model_path"]

        for p in (ROOT / "profiles/library").glob("p_*.json"):
            profile = json.loads(p.read_text(encoding="utf-8-sig"))
            current_changed = include_engine(profile["config"])
            initial_changed = include_engine(profile["initial"]["config"])
            if current_changed or initial_changed:
                dest = stage / p.relative_to(ROOT)
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_text(json.dumps(profile, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            else:
                copy(p.relative_to(ROOT))
        for name in ("config.toml", "config.bo3.toml"):
            source = ROOT / name
            if name == "config.bo3.toml" and not source.exists():
                continue
            config = tomllib.loads(source.read_text(encoding="utf-8-sig"))
            changed = [include_engine(c) for c in (config, *config.get("games", {}).values())]
            if any(changed):
                (stage / name).write_text(toml_text(config), encoding="utf-8")
            else:
                copy(name)

        dependency = f"本机 TensorRT 目录：{shared_bin}" if shared_bin else "本包带有原生程序使用的 TensorRT DLL。"
        (stage / "试用说明.txt").write_text(
            "解压到新目录，双击「启动助手.vbs」。本包包含打包时的个人 Profile 和曲线。\n"
            + dependency + "\n"
            "同步录制时先在「运行反馈 → 诊断记录」打开「性能采集」，再启动助手。\n"
            "录完先停止助手，再关闭采集。将本目录 output/long-play-* 的相应会话与游戏录像一同保留。\n",
            encoding="utf-8-sig",
        )
        archive = Path(temporary) / output.name
        with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for path in sorted(stage.rglob("*")):
                if path.is_file():
                    z.write(path, path.relative_to(stage.parent))
        # On Windows rename publishes the completed ZIP and rejects an existing destination.
        os.rename(archive, output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="New ZIP path")
    parser.add_argument("--shared-tensorrt-bin", type=Path,
                        help="Reuse this machine's matching TensorRT DLLs through the desktop launcher")
    args = parser.parse_args()
    package(args.output.resolve(), args.shared_tensorrt_bin)
