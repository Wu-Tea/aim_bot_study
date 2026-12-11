# 历史模型保留区

只整理位置，不删除、去重或推断旧版本失效。

| 目录 | 原位置 / 内容 |
| --- | --- |
| 2026-05-24/ | 原 `models/2026-05-24/`，best/last权重、ONNX、引擎 |
| 2026-05-24/from-train/ | 原 `models/train/best.pt`、`models/train/last.pt`；分别与上一级同名文件逐字节一致，仍保留两份原资产 |
| 2026-06-14/ | 原 `models/2026-06-14/`，权重、ONNX、引擎 |
| 2026-07-22/ | 原 `models/2026-07-22/`，FP16 workspace4调整前的引擎 |

目录沿用历史保存日期，不代表每份文件同日训练。`from-train/best.pt` checkpoint日期为2026-05-24，`last.pt`为2026-04-15；它们不是本次THE FINALS试训的产物。

Deadlock 和 `100%` 配置直接引用归档里的原引擎。旧报告里的路径可查[迁移对照](../MOVED_PATHS.json)。

2026-12-11 整理后，旧专项版本集中在 apex/，通用模型集中在 general/，专项实验集中在 candidates/，COD 的旧优化引擎在 legacy-cod/。整理前的目录树见 [历史索引](MODEL-INDEX-20261211.md)。
