# 模型资产目录

整理日期：2026-11-12。这里是长期模型资产，清理 `runs/` 或 `artifacts/` 时应保留。本次仅整理路径，未改变各游戏使用的模型版本。

```text
models/
├─ general/cod-body-20260604/     通用 COD 权重、ONNX 和各尺寸引擎
├─ apex/
│  ├─ expanded-20261005/          当前 Apex / THE FINALS 使用版本
│  └─ specialist-20260914/        旧专项版本及部分初始设置
├─ candidates/
│  └─ thefinals-trial-20261112/   新专项候选和原权重重导出对照，尚未启用
├─ archive/                      按原日期保存的历史资产
├─ train/                        原始与派生数据集、数据入口 YAML
├─ best_480x384.engine           旧程序兼容硬链接，不是独立模型或备份
├─ MOVED_PATHS.json              本次旧路径 → 新路径对照
└─ README.md
```

## 当前配置使用的模型

| 使用入口 | 路径（相对项目根目录） |
| --- | --- |
| 默认 / COD、MW4、高参数抖动 | `models/general/cod-body-20260604/best_480x384.engine` |
| Apex Legends、TheFinals | `models/apex/expanded-20261005/apex_expanded_480x384.engine` |
| Apex 旧启动入口、首次初始化、Apex 恢复初始设置 | `models/apex/specialist-20260914/apex_480x384.engine` |

新训练的 THE FINALS 引擎在 `models/candidates/thefinals-trial-20261112/candidate/person.engine`，**本次没有切换到它**。

桌面保存配置以 `profiles/library/*.json` 为准，恢复初始设置中的模型路径也已更新。根配置、模板、旧 TOML 侧文件、已有桌面启动投影、默认配置源码及工作区内相关离线脚本已跟进；其他工作区（包括 clean）的显式路径保持其自身布局。

## 查找与保留

| 目录 | 说明 |
| --- | --- |
| [general/cod-body-20260604](general/cod-body-20260604/README.md) | 14 个原根目录资产。当前使用480×384；其他引擎尺寸不同，不能只按文件名 `best` 替换 |
| [apex](apex/README.md) | 两个已归档版本，各自保存 `.pt`、`.onnx`、`.engine` 及原交付记录 |
| [candidates](candidates/README.md) | 独立实验候选，以及仍被底层旧默认入口引用的480×416历史引擎 |
| [archive](archive/README.md) | 三个日期目录，以及从 `train/` 整理出的两份旧权重；重复副本保留 |
| [train](train/README.md) | 数据与标签保留原路径；THE FINALS 正式派生集和未采用草稿已区分 |

## 兼容与备份

根目录 `best_480x384.engine` 和 `general/cod-body-20260604/best_480x384.engine` 是同一 NTFS 文件的两个名称，不额外占用一份模型数据。它用于兼容旧编译程序内置默认值和历史回放路径；正常配置使用新路径。**硬链接不是备份**，不要把改写其中一个入口当成保留另一份旧权重。新版本应另建版本目录，再更新配置。

25 个移动资产逐个核对内容一致；五份桌面配置解析通过、四个当前/候选引擎加载成功、603 张固定图检测结果与移动前完全一致；桌面配置与独立Profile存储的34项现有测试通过。本次没有重新编译或部署运行程序，旧二进制通过兼容入口继续可用；没有新增逐帧计算或同步。

历史实验报告、模型内部训练参数、日志及配置快照保留当时路径，可通过 [MOVED_PATHS.json](MOVED_PATHS.json) 定位现存资产。旧实验“配置必须逐字节等于当时快照”的检查可能会报告本次已授权的路径变化；本次按路径迁移映射验证其余配置完全一致，没有修改旧快照。

`.engine`、`.onnx`、`.pt` 应一起备份。模型二进制、个人配置和数据集被 Git 忽略，**提交/push 不是模型备份**。备份整个 `models/` 和 `profiles/` 到另一块盘或已有备份系统；本次没有建立异盘备份，也不表示整个 `artifacts/` 都可以删除。

迁移前配置与脚本副本、变更清单和验证结果保存在 `runs/model-layout-20261112/`。
