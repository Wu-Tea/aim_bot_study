# 模型目录

```text
models/
├── apex/
│   ├── expanded-native-640x512-20261129/               # 现用专项同权重，原生 640×512，PT / ONNX / engine
│   ├── expanded-20261005/                              # Apex 现用 480×384
│   └── specialist-20260914/                            # Apex 初版 480×384，旧入口和恢复初始设置用
├── general/
│   └── cod-body-20260604/                              # 通用 COD 权重和多尺寸引擎
│       ├── best.pt
│       └── best_480x384.engine                         # 根配置用
├── candidates/
│   ├── june-base-replay-20261211/                      # 6 月通用权重保留原素材，再做专项微调
│   │   ├── apex/                                      # 480x384/ 和 640x512/ 各含 PT、ONNX、engine；现用 Apex 召回更高
│   │   ├── cod/                                       # 同样两个尺寸；480 微调版可试，640 另有未微调底模作对照
│   │   ├── README.md                                  # 正常人物、小目标、空帧误报与耗时
│   │   └── scores.json                                # 分组成绩、逐目标得失、原生回放耗时
│   ├── fps-20261211/                                   # 各游戏根目录是 640×512，480x384/ 是同权重的小尺寸版，两处均同放 PT、ONNX、engine
│   │   ├── apex/                                      # 阈值 0.25，小目标 1/71，仍会把队友当敌人
│   │   ├── bf6/                                       # 优先试，复测含窗内半身人物与空景
│   │   ├── cod/                                       # 试用阈值 0.35，独立 Warzone 背景误报 5/22 帧
│   │   ├── cs2/                                       # 双方人物合为一类
│   │   ├── deadlock/                                  # 实验版，远处英雄漏检多
│   │   ├── delta-force/                               # 优先试，小目标 11/15
│   │   ├── fortnite/                                  # 空帧仅 2 张
│   │   ├── marathon/                                  # 实验版，仅测到 7 个人物
│   │   ├── overwatch2/                                # 技能演示小样本
│   │   ├── pubg/                                      # 实验版，人物命中 2/6
│   │   ├── r6/                                        # 空帧误报减少，人物召回下降
│   │   ├── tarkov/                                    # 优先试，测试集缺少小目标
│   │   ├── the-finals/                                # 按完整时段对照，另测实际对局空帧
│   │   ├── valorant/                                  # 优先试，空帧误报 9/138
│   │   ├── resolution-comparison.md                    # 除 COD 外 13 款游戏的双尺寸同图成绩
│   │   ├── resolution-comparison.json                  # 双尺寸分组明细与耗时分位数
│   │   └── scores.json                                # 640 版与旧模型对照、试用阈值与素材来源
│   ├── apex-expanded-native-640x512-20261129/          # Apex 原生 640 的原实验路径
│   ├── apex-more-640x512-20261130-with_negatives/       # Apex 加量＋负样本，实机反馈弱于之前版本
│   ├── cod-body-native-640x512-20261129/                # 通用 COD 权重重导出，640×512
│   ├── thefinals-trial-20261112/
│   │   ├── candidate/                                 # TheFinals 现用 480×384
│   │   └── base/                                      # 通用权重对照
│   └── body_union_manual_core_x2_neg_e6_480x416.engine  # 底层 Vision 兼容入口
├── archive/                                           # 历史模型
├── train/                                             # 数据集与训练入口
├── cod-body-480x384-optimized-20261117.engine           # COD / MW4 / BO3 / 100% 现用，手头只有 engine
├── best_480x384.engine                                 # 通用 COD 480×384 的兼容硬链接
└── MOVED_PATHS.json                                    # 旧路径对照
```

[Apex 三件套](apex/README.md) · [通用 COD 各尺寸](general/cod-body-20260604/README.md)
