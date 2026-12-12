# Windows x64 设备依赖

在构建前把对应的 DLL 放进仓库的 `runtime_deps/windows-x64/`。构建脚本会将可用的运行库复制到程序旁边。

| 用途 | DLL | 设备条件 |
| --- | --- | --- |
| 手柄读取 | `SDL2.dll` | 也可通过构建参数 `-SDL2Dll` 指定路径 |
| 虚拟手柄输出 | `ViGEmClient.dll` | 需要 ViGEmBus，可通过 `-ViGEmClientDll` 指定 DLL 路径 |
| 鼠标代理 | `interception.dll` | 需要 Interception 和 FakerInput 驱动就绪 |

构建不会安装驱动。能打开界面或检查配置，只说明该步骤的依赖可用。实际启动前请在对应助手刷新设备并核对就绪状态。

DLL 和驱动都不随源码分发。其余依赖见[构建与运行](../docs/BUILD_AND_RUN.md)。
