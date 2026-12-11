# THE FINALS / MW4 素材调查与模型归档

核对日期：2026-11-12。用户要求搜索专项训练素材，并将 Apex 当前使用模型从 artifacts 保存到 models、整理资产目录。本次完成公开页面筛选和本地资产迁移；没有下载数据集、检查原始标注、启动训练或做新一轮游戏精度测试。

## 素材调查

| 游戏与来源 | 页面提供的信息 | 判断与限制 |
| --- | --- | --- |
| THE FINALS：[House](https://universe.roboflow.com/house-lkgxs/the-finals-rtrc6-abey4) / [v2](https://universe.roboflow.com/house-lkgxs/the-finals-rtrc6-abey4/dataset/2) | 2,537 张，5 类，CC BY 4.0；v2 为 320×320 拉伸，训练/验证/测试为 1777/507/253 | 优先检查的候选；类别只有数字 0–4，语义未说明。必须确认哪些是人物、头部或其他目标，不能直接全部并为 person。应寻找原图或保留比例的导出，拉伸版本无法恢复细节。 |
| THE FINALS：[xDefiant](https://universe.roboflow.com/xdefiant-zaybl/thefinals-mx4px) | 3,556 张，4 类，CC BY 4.0；v1 为 320×320 拉伸 | 页面类别名包含分隔线、版本标题及“此数据集由 Roboflow 导出”的说明文字，疑似导入错误。未经原始标注检查与修复，不适合直接训练。 |
| MW4：[Weight Training / bo7v1](https://universe.roboflow.com/bo7v1/mw4-is3t6) | 当日页面显示 4,764 张、9 个版本、单类 enemy，CC BY 4.0 | 可作为优先检查候选。搜索缓存中的图片数更少，以当日打开页面为准；最新版本的导出预处理、序列划分和实际画面归属尚未验证。 |
| MW4：Acuity MW4 Take2 | [作者模型说明](https://poweraim.de/models/trained-models/)声称使用 MW4 / Acuity 数据训练约 10K 规模的模型 | 说明中的[数据集链接](https://universe.roboflow.com/ai-model-yhlik/acuity-mw4-take-2)本次打开为 404，不能视为已获取的素材。作者自报精度不是本项目实测，也不能直接套用其更大模型的性能结论。 |

许可证来自公开项目页面，实际下载时仍须检查所选版本及上游素材要求。上述数量不代表已去重、已确认标注正确或可独立评估的样本量。

## 是否做专项训练

- **THE FINALS 优先做基线比较，再决定训练。** 保存配置实际使用 Apex 扩充版，并非 THE FINALS 专项权重。先在同一批游戏录像上比较当前 Apex 与现有 COD 模型，确认问题是否发生在 person 原始检测层。跨游戏差异是值得检查的理由，不是已证明需要训练的结论。
- **MW4 先评估现有模型。** 当前仍使用 `models/archive/general/cod-body-20260604/best_480x384.engine`，本地已有 COD / Warzone / BO7 历史数据。只有观察到稳定的人体漏检、框不完整或低置信度，且排除 cue 分类、关联、遮挡几何和控制逻辑后，才考虑补样微调。
- 评估样本应覆盖远距离、小目标、跳跃/滑铲、机瞄遮挡、特效和复杂背景；按录像或场次分开训练/测试，避免相邻帧泄漏造成高分假象。检查完整人体、可见残框、头部等标注规则是否一致。
- person 检测与敌我 cue 识别的职责保持现状。公开数据的 `enemy` 标签不自动等于本项目所需的通用人物标签；人物标注与友军样本处理需单独核对。
- 若进入训练，先保持当前输入尺寸和模型规模，记录原始检测结果、跟踪行为及捕获/Vision/后处理耗时。换权重不等于没有性能影响；候选数量仍可能影响后处理。不能用第三方 mAP 或离线阶段耗时宣称实时 FPS、实战效果合格。

这些是下一步建议，尚未执行专项训练，也未认定任何游戏当前模型不合格。

## 资产整理结果

- 当前 Apex：`models/archive/apex/expanded-20261005/`，包含 engine、ONNX、PT 和四份原始说明。
- 原 Apex 专项版：`models/archive/apex/specialist-20260914/`，包含 engine、ONNX、PT 和原导出清单，用于旧入口及恢复初始配置。
- 共复制 11 个文件，逐字节核对与源文件一致；保留 artifacts 原文件，没有重新导出模型或执行 PT 内容。
- Apex 与 TheFinals 当前 JSON 配置改指向同一扩充版的新位置；Apex 初始配置、旧 TOML、根配置的 Apex 覆盖及旧启动脚本改指向同一旧版的新位置。其余参数保持不变。
- 保留已有根目录模型、历史日期目录、候选目录和训练素材的路径，避免移动破坏引用；用 `models/README.md` 与 `models/apex/README.md` 明确用途和备份边界。

## 验证及边界

- 桌面真实 ProfileRepository 加载全部五份配置，无校验错误；所有当前及非空初始模型路径存在，均不再位于 artifacts。
- 五份桌面投影配置均通过原生 `--dump-effective-config` 检查；两个新位置的引擎均通过 `--inspect-engine` 实际加载，输入均为 480×384。
- 路径修改与迁移前备份对比，仅替换模型位置；二进制相同，不涉及控制/Vision 算法或逐帧新增工作。未重启正在运行的程序，未测新的实战 FPS。
- 本地过程记录、原配置备份和配置校验输出位于 `runs/model-preservation-20261112/`。
- **Git push 不会保存被忽略的模型和个人配置。** 应将 models 与 profiles 另做独立备份。本次消除了这五份已保存配置的模型对 artifacts 的依赖，不代表历史工具、其他工作区或训练素材均已脱离 artifacts，也未授权整体删除它。
