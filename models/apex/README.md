# Apex 模型保留记录

2026-11-12 从研究产物目录复制两套模型，每套保留 `.engine`、`.onnx`、`.pt`；六个模型均逐字节核对相同。原始文件保留，无重新训练、精度变化或重建引擎。

| 目录 | 原位置 | 当前角色 |
| --- | --- | --- |
| `expanded-20261005/` | `artifacts/apex-expanded-20261005/` | Apex Legends 和 TheFinals 保存配置当前使用 |
| `specialist-20260914/` | `artifacts/game-specialists-20260914/exports/apex/` | 旧启动入口及 Apex 初始设置使用 |

两套引擎的文件名都包含 480×384；以原生 `--inspect-engine` 实际检查结果为准。扩充版历史交付记录记载输入 `[1,3,384,480]`、输出 `[1,300,6]`，不能把历史验证当成本次重新训练或精度验收。

扩充版同时复制 `delivery.json`、`dataset-summary.json`、`training-plan.json`、`report.json`；旧版复制 `export-manifest.json`。这些 JSON 保留原始历史内容，其中路径可能指向原研究目录，不是当前配置入口。扩充版历史记录列出的数据来源包含 CC BY-NC 4.0 与 CC BY 4.0，参见 `expanded-20261005/delivery.json`。

当前 Apex 入口：`models/apex/expanded-20261005/apex_expanded_480x384.engine`。

迁移同步了桌面 JSON 中的当前/初始模型引用、旧 Apex TOML、根 config.toml 和旧启动脚本；TheFinals 原本共用这套扩充版，也同步迁移。其他参数保持原值。旧文件备份及逐文件复制检查记录在 `runs/model-preservation-20261112/`。

模型为普通独立文件，不是指向 `artifacts` 的链接。这里防止误清理研究目录造成模型丢失，不能替代跨磁盘备份。
