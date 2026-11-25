# 游戏行为案例题库

每个版本接受同一道题的输入，输出逐题判定和可定位的观测。题号、问题、判据及已有原生用例在 [cases.json](cases.json)。每次比较使用不同输出目录，保留各版本的 `results.json`、原生日志和回放轨迹。

```powershell
python tests/behavior_bank/run.py --list
python tests/behavior_bank/run.py --suite portable --native native/build/Release/cod_native_base_tests.exe --label local --out runs/bank-portable
python tests/behavior_bank/run.py --case HAND-01 --out runs/bank-handover
```

**可移植题**调用真实原生控制器和选择器等组件的既有测试，用 Release 产品测试程序运行。TIME-01/02 覆盖旧观测和缺帧，ADS-01 同时核对真实反向。PAD-01/02 覆盖手动曲线和纯转译，物理手柄到虚拟设备的实测延迟仍需设备采样。相应的完整验收或 CPU 检查沿用原入口。**实录题**需要指定素材和用候选版本构建的回放程序。BO7 的四题使用同一段录像。第一题对照历史版本，第二题检验控制请求对前后配一帧是否敏感，第三题给出现场采样和缺少的真值，第四题以人工核对的人物身份评价候选选择器。第四题固定检测框、中性手动意图，将选人行为与推理和主动换人分开。ID-02 与 HAND-02 分别防止扩大续接后误选邻人、锁死主动换人。

### 重跑 BO7 第一组

素材要求为 22:28:40 的原视频、同一次会话的 JSONL、`runs/bo7-222840/video-boxes.jsonl`，以及 `runs/history-1117-jitter` 中的同输入轨迹、配置、候选框、视频帧映射和背景运动表。录像与历史产物保存在采集机。离线 Python 使用 PyAV、OpenCV 和 NumPy。以下命令以仓库根目录为工作目录，`$video`、`$log` 分别指向原始 MP4 与 JSONL。

```powershell
python tests/bo7_l2_timeline_20261125/analyze.py --video $video --log $log --out runs/bo7-l2-timeline-20261125
cmake -S tests/bo7_l2_timeline_20261125 -B runs/bo7-l2-timeline-20261125/build -A x64
cmake --build runs/bo7-l2-timeline-20261125/build --config Release
python tests/behavior_bank/run.py --suite recorded --video $video --label local --out runs/bank-recorded
```

构建时默认链接本工作区原生 Release 库。对比其他候选，用 `-DCONTROL_SOURCE=候选的native目录` 和 `-DCONTROL_BUILD=对应构建目录` 指向同一版本，再传 `--bo7-build` 和 `--native` 选择相应程序。`--label` 是人工填写的运行标签。

### 主视角运动、滑铲起身和移动获取

上面的 CMake 工程也构建 `motion_benchmark.exe`。模拟题只需候选库和程序，不依赖私有录像。

```powershell
python tests/behavior_bank/run.py --suite simulation --out runs/bank-motion
python tests/behavior_bank/run.py --suite machine --trace $pipelineCsv --motion-labels $labelsCsv --out runs/bank-machine
```

- **CAM-01/02** 固定目标身份、杆量和屏幕轨迹，分别模拟背景与人一起动、背景静止而人动。以 1 ms 控制 tick、6/10 ms 采样和固定 2 ms 的交付延迟运行。开镜获取时从中心旁起步，已进入持杆跟随模式时从中心起步，两个方向分别跑。位移斜坡持续 40 ms，然后用原速度返回 40 ms。每阶段与同一历史的对照相减，起步对照保持原位，返回对照停在最高点。以预期方向连续 3 tick 相差至少 0.01 杆量的首 tick 计时；无响应保留空值。逐 tick 的 CSV 可查看实际幅度。虚拟设备反馈固定为零，衡量的是给定相同画面时软件何时改变请求和最终杆量。水平场景量由夹具直接给定，绕过图像估计。当前接口只有水平背景变换，竖直两组给 Control 的输入完全相同。CAM-02 是竖直位移的近似，未模拟遮挡、模糊或游戏姿态动画。
- **ACQ-01** 单独闭环运行。固定初距 55 px，以静止、切向或径向远离 90 px/s 三种轨迹在同一线性相机（500 px/满杆秒，6 ms 执行延迟）下比较。记录 575 ms 内首次进入 5 px 圈、再次出圈次数和未进圈数。真实游戏相机标定到位前只报告测量。
- **CAM-03** 使用同一会话的录像与带设备交付记录的 `pipeline.csv`。选两段方向、目标屏幕位移/速度、初始偏差、开镜和控制模式相近的动作：本人滑铲起身、目标在固定主视角下移动。核对纹理背景和同一人的身体，排除手动反向、换人及开火。保留动作前后画面，标注按可见位移起算。视频帧先对齐到采集帧号。配帧前后偏一帧会改变结论时分别保留结果，不判哪一方更慢。

  人工标注 CSV 表头为 `kind,visible_frame,selected_frame,delivery_tick,settled_frame`。两行的 kind 分别为 `slide_rise`、`target_motion`。其余列依次是首个可见偏移的采集帧号、首个选中原人且反映新位置的采集帧号、相对动作前杆量出现同向纠偏且设备交付成功的首个 tick、录像里误差开始持续回收的采集帧号。无法辨认的标记留空。工具按实际帧号、tick 和源时间戳关联，并核对交付身份和顺序。报告提供每段观测耗时。起身动画本身也会回摆，归因于辅助前还需同动作的纯手动录像作参照。
- **PERF-01** 读取指定的一份性能日志，按新帧汇总取帧、Copy 提交、Flush、ReleaseFrame 及取帧到结果就绪的 P95/P99，并列出端到端最慢帧的同帧明细。硬件计时用同机器、同设置的会话比较。画面质量另需有标注的同素材回放。

### 怎样读结果、怎样加题

| 状态 | 含义 |
|---|---|
| `pass` / `fail` | 有预先写明的行为判据，有完整输入，可以给出对错。真实缺陷可先作为公开失败样例保留 |
| `measured` | 可以复算候选输出，但真实画面闭环收益尚无独立真值 |
| `insufficient_evidence` | 缺少判定所需的标注，或在合理对齐误差内结论会翻转 |
| `missing_input` / `error` | 缺少本机资产或执行异常，与产品行为分开计数 |

进程返回 1 表示至少一道有判据的题失败，2 表示运行或输入不完整，0 表示此次已执行的可判题无失败。阅读 JSON 时逐题保留未判定状态。不要把退出码 0 换算成全部题目通过。

新增题先固定场景、输入、观察时钟与窗口、判据和成对反例，再给候选运行。可移植题优先引用已有测试。新游戏、新瞄具或独立种子用于留出验证；已经用来改算法的公开录像只能作为回归题。提升为合入门槛前，要求干净候选可复跑、已知坏候选能在正确位置失败、邻近正常行为有独立检查。比较时保留相同题号和素材；输入或判据发生实质变化就标注新版本并保留旧结果。
