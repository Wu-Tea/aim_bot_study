# 通用 COD 人体模型

从原 `models/` 根目录整理而来，内容未变。名称中的日期来自 `best.pt` 的训练记录，不是所有引擎的导出日期。

历史引擎 `best_480x384.engine` 的输入为 480×384。当前桌面配置见[模型总索引](../../../README.md)。`best.pt` 是通用训练基底，`last.pt` 保留历史末轮权重。`best.onnx` 对应480×416输入。

| 引擎 | 输入宽×高 |
| --- | --- |
| best.engine | 480×416 |
| best_320x256.engine | 320×256 |
| best_352x288.engine | 352×288 |
| best_384x352.engine | 384×352 |
| best_416x320.engine | 416×320 |
| best_448x352.engine | 448×352 |
| best_448x384.engine | 448×384 |
| best_480x352.engine | 480×352 |
| best_480x384.engine | 480×384 |
| best_512x352.engine | 512×352 |
| best_512x384.engine | 512×384 |

尺寸来自引擎导出元数据。不同尺寸不能只替换路径，捕获/张量几何必须匹配。整理未选择其他尺寸或改变性能配置。

来源元数据均指向 `training_data/assembled/body_union_20260604/old_body_neg_manual_core_x2.yaml`。本轮已对当前480×384引擎做原生加载及603帧结果一致性验证；未将所有历史尺寸重新实机验收。

备份模型资产时请包含整个 models 目录。
