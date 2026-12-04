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
