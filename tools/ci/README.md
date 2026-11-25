# 合入 dev

开发时继续用 `python python/tools/check_app.py --changed`。将候选推到独立分支，向 dev 发起 PR，即可在 GitHub Actions 里查看 Dev behavior。每次提交会取消该 PR 已过时的运行。

1. 托管 Windows 运行器从 PR 合并结果编译生产 Control 和 Vision 选择器，并执行基础行为清单。候选和 dev 的清单取并集，旧用例消失会报错。
2. Control、Vision、运行时或曲线改动会额外编译 dev，用同机相同输入运行长短模拟。逐场报告首次进圈、过冲、末段误差、首次选中 B 到输出生效及跟随误差。两组 CSV 随任务保留七天。基础开发机无需安装 Git hook。
3. 完整 SDK 验收从干净源码构建带 ViGEm、OpenCV 的 Release、两个原生测试程序和 GUI，再跑产品边界索引及隔离 WebView2。完整验收还会核对 dev 原有的产品用例是否仍在索引中。

具备 Git、已授权的 GitHub CLI、PowerShell 7 和 SDK 的可信验证机，在仓库目录运行 `python tools/ci/merge_dev.py 123 --merge`，其中 123 是 PR 编号。省略 `--merge` 可仅验证。此入口检查同一 PR、同一 dev 和候选提交的远端结果，在完整验收后重新核对版本，再用普通快进推送发布实际验证的合并提交。失败时保留 SDK 验证目录以便查日志。通过专用 SDK runner 验证的同一版本可省去本机重建。

SDK 验证机需要 VS 2022 x64、CUDA、TensorRT、支持私有桌面的 Windows/WebView2、Node/npm 和已安装 `python/desktop_app/requirements.txt` 的 Python。设置 `CUDA_PATH`、`TensorRT_ROOT`、`NATIVE_OPENCV_ROOT`、`SDL2_DLL`、`VIGEM_CLIENT_DLL`、`AIM_CI_OPENCV_DLL`，最后三项指向实际 DLL。自动执行完整作业时，使用专用的 `self-hosted, Windows, X64, dev-release` runner，并设置仓库变量 `DEV_SDK_RUNNER=enabled`。仅在信任该仓库候选代码的隔离机器上运行 SDK 作业。

本版本给模拟首次进圈时间留 8 ms 波动，过冲、末段误差、平均跟踪误差各留 1 px，换人和首次镜头响应留该输入频率的一帧。原来能完成的动作变为未完成会直接失败。控制和选择器的单阶段耗时按场景中位数比较；同项增加超过 20% 且超过 0.1 微秒时交替顺序复测，连续三轮都超过才失败。这些是确定性夹具和 CPU 成本的首版门槛。实机取帧、GPU 推理和游戏镜头响应需要对应设备和录制。

截至 2026-11-25，这个私有仓库的套餐不支持服务端必需检查。团队使用上述合入入口时，检查失败会在推送前退出。有写权限的账号仍能直接 push 或通过网页绕过入口。启用支持私有仓库保护的套餐后，应在 dev 要求 PR 及 Dev behavior 检查；启用 SDK runner 后同时要求 Full SDK release。
