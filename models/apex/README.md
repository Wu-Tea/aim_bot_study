# Apex 模型目录

```text
models/
├── apex/
│   ├── expanded-native-640x512-20261129/          # 现用专项同权重，原生 640×512
│   │   ├── apex_expanded_640x512.engine
│   │   ├── apex_expanded_640x512.onnx
│   │   └── apex_expanded_640x512.pt
│   ├── expanded-20261005/                         # Apex 现用 480×384
│   │   ├── apex_expanded_480x384.engine
│   │   ├── apex_expanded_480x384.onnx
│   │   └── apex_expanded.pt
│   └── specialist-20260914/                       # 初版 480×384，旧入口和恢复初始设置用
│       ├── apex_480x384.engine
│       ├── apex_specialist.onnx
│       └── apex_specialist.pt
└── candidates/
    └── apex-more-640x512-20261130-with_negatives/   # 加量＋负样本，实机反馈弱于之前版本
        ├── apex_more_640x512.engine
        ├── apex_more_640x512.onnx
        └── apex_more_640x512.pt
```

[模型总目录](../README.md) · [640 导出日志](../../runs/apex-native640-20261129/export.log) · [480 专项交付记录](expanded-20261005/delivery.json)
