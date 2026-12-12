# 构建与运行

## 准备本机环境

- Windows x64、Visual Studio 2022 Professional 的 C++ 桌面开发组件、Windows SDK 和 CMake 3.26 或更新版本。原生脚本默认使用 Visual Studio 自带的 CMake。
- CUDA Toolkit 和 TensorRT SDK。可用 `-CudaPath`、`-TensorRTRoot` 指定安装目录，用 `-CudaArchitectures` 指定适合本机 GPU 的架构编号。
- Python 3.11 或更新版本、Windows WebView2 Runtime 和 Node.js/npm。桌面脚本根据 `python/desktop_app/requirements.txt` 安装 pywebview 等依赖。
- 按[设备依赖](../runtime_deps/README.md)准备本机 DLL。启用画面识别前，按[模型目录](../models/README.md)准备与 GPU 和 TensorRT 匹配的 `.engine` 文件。

## 从源码构建

在仓库根目录打开 PowerShell，执行以下两条命令。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/setup_desktop.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build_native_runtime.ps1
```

桌面资源位于 `python/desktop_app/web_ui/dist/`，包含手柄页 `index.html`、鼠标页 `mouse.html`、公共资源和 `IntegratedCaption.dll`。原生程序位于 `native/build/Release/`。

| 文件 | 用途 |
| --- | --- |
| `cod_native_runtime.exe` | 手柄运行、配置校验及模型检查 |
| `cod_native_mouse_runtime.exe` | 鼠标运行和设备枚举 |
| `canvas_preview.exe` | 场景试算 |
| `fusion_canvas.exe` | 可选的 Fusion 叠加显示 |

## 启动与排查

根目录的 `启动助手.vbs` 和 `启动鼠标助手.vbs` 默认使用 `D:\env\python\pythonw.exe`。如使用其他 Python 环境，请确保已安装桌面依赖，在仓库根目录设置导入路径，再按需运行其中一个入口。

```powershell
$env:PYTHONPATH = "$PWD/python"
python -m desktop_app.gui --root .
python -m desktop_app.gui --root . --mouse
```

以下命令仅校验示例配置，在接管设备前退出。启动时仍需选择可用的设备和模型。

```powershell
native/build/Release/cod_native_runtime.exe --config config.native.example.toml --dump-effective-config
native/build/Release/cod_native_mouse_runtime.exe --config config.native.example.toml --check-config
```

运行日志可在 `runs/desktop/sessions/` 查看。性能采集默认关闭，开启后通过 `tools/long_capture/` 使用本机的 `nvidia-smi` 和 PresentMon，结果写入 `output/`。迁移时请保留个人配置和模型，跳过旧进程的 PID 和会话状态文件。

手柄版的敌人和友军标识默认分别为 `#FF00FF` 和 `#00FFFF`。可填写六位十六进制颜色，保持与游戏设置一致。两者色相重叠、过暗或无彩色时会提示修正。调整颜色和「自动标记敌人」后，以「保存并应用」的实际回执为准。
