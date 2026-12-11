# Apex

```text
apex/                    expanded 专项版
├── 480x384/             可选输入
│   ├── person.pt
│   ├── person.onnx
│   └── person.engine
├── 640x512/             默认输入
│   ├── person.pt
│   ├── person.onnx
│   └── person.engine
└── README.md            本说明
```

采集为 640×512，默认加载 `640x512/person.engine`。选择 `480x384/person.engine` 时，画面缩放后再送入模型。

[历史版本](../archive/apex) · [完整模型目录](../README.md)
