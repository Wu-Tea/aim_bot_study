# 新鲜 person 的定位优先权

2026-11-09，用户明确确认：**明确遮挡或者截短才保护，person 新鲜可见时保证 person 优先**。这替代 11 月 6 日“所有缩小都立即 hold”的规则；明显残框和 person 消失后的 cue 相对偏移续接仍需保留。

本次没有该局实战日志。以已推送的 `4813ee0bd90b998918673eb3e5f3bf7361590c72` 为基线构造受控输入，并使用已有录像、原始检测日志检查相邻行为；没有更换控制器算法或重新运行模型制造新的检测结果。

## 复现与根因

`probe.cpp` 固定人物框 `[295,200,345,300]`，置信度 0.95，瞄点比例 35%，正确人物瞄点始终为 y=235。让敌军 cue 从 y=185 逐渐移到 y=250：

- 原版 40 帧中 28 帧不再由当前 person 正确定位。
- 修复后 40 帧均保留当前人物瞄点和身份，干扰帧为 0。

原版在人物准入之后，仍以 cue 的空间关系和历史最大身体范围否决当前人物几何；cue 重叠检查还可能在权重判断之前拒绝当前人物。下游则不论定位依据为何，都把已配对 cue 导出为优先运动参考。

对应修正由定位证据模块统一决定优先权，分别用于准入前的配对检查、身体几何接续和运动参考输出。另有独立回归证明：两枚 cue 的配对变化不能降低完整人物的权重；当前 cue 没有定位优先权，也不等于删除此前有效的遮挡参考。

## 权重与边界

权重在 `native/vision_native/include/vision_native/person_cue_evidence.h` 中计算，表示证据优先级，不是概率、控制力度或坐标插值比例。

| 证据 | 定位权重 | 行为 |
| --- | --- | --- |
| 当前、正常准入、几何可信的 person | `0.75 + 0.25 × confidence` | 必定高于 cue，使用当前人物瞄点及人物运动证据 |
| 当前、几何可信但只有弱关联的 person | `0.25 × confidence` | 可由有效 cue 参考接续 |
| 新鲜 cue 且已有定位参考 | `0.5 × cue confidence` | person 缺失或几何不足时使用保存偏移；维持 aim-only 权限 |
| 过期 person，或明确不可信的身体几何 | 0 | 不用其残框重新解释身体百分比 |

无标识和敌军标识 person 使用同一准入与权重规则；友军仍在准入处排除。首次 cue-only 的可调向下偏移和原有权限不变。cue 本身不作为身体瞄点。

几何可信度比较当前宽高缩放比例与已校准身体形状，容差为 10%。等比例缩放保留 person 权限；明显不成比例的截短、膨胀不重新训练身体参考。原始形状不跟随每个残框递归更新，以免小幅连续截短累计成新“全身”。已有机瞄残框、顶边逐渐扩张和恢复用例继续通过。

**局限：这仍是框几何证据，不是真正的全身可见性标注。** 同比例残框、姿态变化、错误人物检测仍可能与真实完整身体难以区分。当前 person 获得优先权不自动清空历史偏移；原有身份、空间配对失效规则仍可撤销参考。

## 验证

以下构建、测试、回放和默认启动位置更新完成于 2026-11-09，记录的是本次视觉修复的验证结果。

原生完整构建后，针对最后的 Vision 改动重建该库，并重新链接 runtime、base tests、functional tests；没有混用修改前的诊断结构 ABI。

- 原生基础回归：526/526。
- 原生功能回归：101/101，含新增两个定位权重日志字段的序列化检查。
- 桌面候选构建检查：56/56。
- 更新 dev 默认位置后桌面检查：22/22，安装文件与已测候选逐字节一致，原程序已备份到 `runs/person-cue-authority-20261109/dev-update-20261109-215622/`。
- 新增 7 项回归，包括 25%/35% 瞄点、不同置信度、多组独立随机种子、40/600 帧短长序列、等比例缩放、明确残框、cue-only、回归完整人物、多个 cue，以及 selector → adapter → controller 完整链。
- 完整链场景提供固定的灰度人物纹理和移动 cue；黑底虚拟框没有人物纹理，不能用来声称验证了清晰人物的外观运动跟踪。

回放 7 个原事故窗口和 5 段相邻素材，共 **45,315 帧**。同帧、同检测框、同解码像素比较；3 帧新增目标，23 帧停止输出目标。23 帧分布为 E04 2、v07 6、q1 1、q2 14。涉及当前人物接管后旧参考被原有空间失效规则撤销、随后当前帧无合格人物证据等路径。它们不能直接计为精度改善，也不能隐去当作零回归。

共有 4,633 帧从 `cue_hold` 改由正常 person 定位。对剩余差异输出了逐帧索引、原因和可视化核对材料；录像没有逐帧目标身份和解剖点真值，最终效果仍需实战确认。HDR 相邻素材做了既有 SDR 映射，原事故窗口采用邻近视频帧，均有回放保真度边界。

输出位于 `runs/person-cue-authority-20261109/`：`probe-before/after.csv`、`cases-before/after.txt`、`base-tests.txt`、`functional-tests.txt`、`desktop-tests.txt`、`replay-review.json`、`changed-frame-review.png`。`reference-cases-before.txt` 和 `competing-cases-before.txt` 记录开发过程中先复现、再修正的相邻问题。

## 成本与复跑

新权重模块只有常数次标量运算，无新增逐帧动态分配、锁、等待或推理调用；诊断结构增加两个 float，选择日志多输出两个字段。检测频率、控制力度、手动权限和控制器算法未调整。离线耗时数据写入 `timing-summary.json`，只表示 CPU selector 阶段，不能换算成实战 FPS。

停止其他构建、回放和测试进程后单独重放 7 个事故窗口，去掉每段前 10 帧，剩余 2,357 帧：均值 0.13438 → 0.13404 ms，中位数 0.0770 → 0.0763 ms，P95 0.3460 → 0.3475 ms。没有以降低采样率换取该结果。

```powershell
# 受控回归已注册进常规 cod_native_base_tests。
# 单独前后比较依赖 runs 下冻结的 4813ee0 基线，可用 git show 重新提取；不修改工作区版本。
cmake -S tests/person_cue_authority_20261109 -B runs/person-cue-authority-20261109/build
cmake --build runs/person-cue-authority-20261109/build --config Release
python tests/november_acquisition_20261102/replay_video.py --output runs/person-cue-authority-20261109
python tests/november_acquisition_20261102/replay_adjacent.py --output runs/person-cue-authority-20261109
python tests/person_cue_authority_20261109/review.py --output runs/person-cue-authority-20261109
python tests/person_cue_authority_20261109/inspect_changes.py
```
