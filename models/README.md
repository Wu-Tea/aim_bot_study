# 模型目录

```text
models/
├── base/
│   └── best.pt                6 月 4 日通用底模，继续训练从这里开始
├── cod/
│   ├── 480x384/               可选，11 月优化引擎
│   │   ├── person.pt
│   │   ├── person.onnx
│   │   └── person.engine
│   └── 640x512/               默认，6 月底模直接导出
│       ├── person.pt
│       ├── person.onnx
│       └── person.engine
├── apex/                      expanded 专项版
│   ├── 480x384/               可选
│   │   ├── person.pt
│   │   ├── person.onnx
│   │   └── person.engine
│   ├── 640x512/               默认
│   │   ├── person.pt
│   │   ├── person.onnx
│   │   └── person.engine
│   └── README.md              Apex 模型说明
├── the-finals/                12 月 11 日专项版
│   ├── 480x384/               可选
│   │   ├── person.pt
│   │   ├── person.onnx
│   │   └── person.engine
│   ├── 640x512/               默认
│   │   ├── person.pt
│   │   ├── person.onnx
│   │   └── person.engine
│   └── comparison.json        两种尺寸与 6 月 COD 的同图实测
├── archive/                   历史版本与实验模型
│   ├── apex/                  Apex 历代版本，含 expanded 480×384
│   ├── general/               6 月底模的原始目录与多尺寸引擎
│   ├── candidates/            各游戏专项、对照实验、同图成绩及 480 版本
│   │   └── cod-body-native-640x512-20261129/
│   │       └── person.engine  Deadlock 配置使用，640×512
│   ├── legacy-cod/
│   │   └── cod-body-480x384-optimized-20261117.engine  100% 配置使用，480×384
│   ├── 2026-05-24/
│   ├── 2026-06-14/
│   ├── 2026-07-22/
│   ├── README.md              归档说明
│   └── MODEL-INDEX-20261211.md 整理前的完整目录树
├── train/                     训练数据
├── MOVED_PATHS.json           旧路径与归档位置对照
└── README.md                  本索引
```

COD（默认配置、BO3、MW4）、Apex Legends 和 THE FINALS 默认使用各自目录的 `640x512/person.engine`。采集为 640×512。选择 `480x384/person.engine` 时，采集画面缩放到 480×384 后送入模型。

Deadlock 和 100% 配置直接使用目录树中标注的归档引擎。`base/best.pt` 留作后续训练，其余归档版本供复测和对照。旧记录里的模型位置可通过 `MOVED_PATHS.json` 查找。

[COD 与 Apex 的同图对比](archive/candidates/june-base-replay-20261211/README.md) · [THE FINALS 的同图对比](the-finals/comparison.json)
