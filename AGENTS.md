# Workspace AimLab rules

## 简单设计与复杂度边界

用户于 2026-11-02 确认；适用于项目设计、实现与精简：

实时识别和控制本身有不可消除的复杂度，不能靠削弱跟踪、降低频率或牺牲手动权限制造“简单”。但完全可以要求：每一份复杂度都有明确用途，而且不会扩散到整个系统。

## Performance before changes

User-confirmed on 2026-10-23; apply to all project changes:

- Consider frame rate, latency, per-frame work, allocations and synchronization
  before choosing an implementation, especially on capture/Vision/control paths.
- Proactively explain likely added costs and performance tradeoffs to the user;
  do not wait for the user to notice a regression. Present measurements and
  alternatives when available so the user can contribute algorithmic ideas.
- Validate relevant stage timings and behavior on representative existing inputs.
  Do not equate an offline stage speedup with live-game FPS or acceptance, and
  do not silently reduce detection frequency, acquisition or tracking quality.

## Default controller optimization boundaries

User-confirmed on 2026-09-26; apply to controller fixes and optimization:

- Prefer correcting the algorithm and ownership logic; preserve or reduce
  logical gates instead of layering symptom-specific switches and delays.
- Do not sacrifice target search, acquisition, identity, or handover performance.
- Minimize overshoot and repeated oscillation while preserving manual authority,
  zero-deadzone native passthrough, and the user-defined AI intent curve.
- The user replaced the hard 25% AI intent threshold with a smooth 15%-30%
  authority band: no manual intent weight at/below 15%, full weight at/above
  30%, and continuous interpolation between. Raw passthrough stays untouched.
  Legacy 25% admission/full-direction tests are superseded; explicit exit and
  strong manual authority remain protected.
- Validate with many deterministic randomized short and long scenarios and
  independent validation seeds. Passing a few selected examples is insufficient.
- Keep scenario inputs and simulation assumptions explicit; report per-case
  behavior and fidelity gaps. Simulation success is not live-game acceptance.

## Controller intent and motion ownership

User withdrew the passive Off-state enemy slowdown experiment on 2026-10-23.
Restore normal manual passthrough while assistance is Off. Do not reintroduce
the experiment without a new request; any renewed exploration must address
high-speed camera turns and their interaction boundaries, not only slow crossing.

User-confirmed on 2026-10-14; keep this architectural boundary stable:

- Interpret manual onset, reversal, release, correction purpose and authority
  independently on X and Y. A change on one axis must not reclassify or revoke
  the other axis's held input. Do not alternate between whole-stick attenuation
  and axis ownership as a tuning technique.
- Estimate target/camera motion, solve tracking and enforce the final physical
  output envelope in two dimensions. Per-axis authority supports arbitrary
  diagonal corrections; it does not mean two unrelated target trackers.
- Preserve raw passthrough, explicit manual exit, ADS Snap, Body Lock, existing
  manual authority weights, Profile values and force limits unless separately
  authorized. Opposing AI does not by itself prove the user is wrong.
- User superseded aim-point retention on 2026-10-14: gamepad manual input
  affects actual output through per-axis authority, never the AI anatomical
  reference. Keep the source-selected chest estimate during hold and release;
  do not integrate either light or strong input into a new aim point.
- Preserve sustained manual exit/handover gesture recognition separately from
  anatomical point ownership. Mouse/legacy semantics are outside this change.
- Do not add chest-to-head switching without reliable anatomical visibility
  evidence. Current body-box geometry is an estimate, not a visibility label.
- Cover source-point invariance, per-axis manual authority, explicit exit,
  gaps and release in regressions and full-chain simulations. Simulation
  success is not live-game acceptance.

## Validation tooling cleanup

User-authorized on 2026-10-04: retire the old SHA256 provenance/checking and
benchmark acceptance framework. Numerical simulations and ordinary functional
unit tests remain available. Do not restore removed comparison gates, audit
skills, hash manifests, or release verdicts without a new user request.

Use simulations to inspect behavior and numerical invariants. Scores and
successful execution do not establish live-game acceptance. Preserve the fixed
target schedule (1575 ms slot + 50 ms gap by default), controller lifecycle,
manual authority, and production control algorithm during tooling maintenance.

The accepted runtime keeps the complete controller chain in lockstep. Retired
`ai_proposal_mode`, `ai_proposal_hz`, and `ai_proposal_update_stage` knobs remain
unknown/inert; deleting validation tooling does not authorize reintroducing them.

## Native runtime and current desktop GUI

User-confirmed on 2026-10-12: keep only the React/WebView2 desktop GUI launched
by `启动助手.vbs`; remove the old Tk GUI and its dedicated widgets/test tools.
This supersedes the October 4 requirement to retain dev's Tk workspace.
`python/desktop_app/gui.py` remains the thin launcher and command-action entry;
its filename does not mean the old GUI is retained. UI changes belong in
`python/desktop_app/web_ui/`, with `web_host.py` and `web_service.py` as the host
and bridge. Do not restore the Tk or excluded C++ GUI without a new request.
Python remains for the desktop host, configuration/curves, process management,
IPC and GUI checks. Native build/control/Vision stay Python-free; retired
Python fallback, training and analysis paths must not be restored from history.
Preserve user models, datasets, profiles and configuration.

## 桌面 GUI 开发与验收约定

本节适用于桌面界面的新增功能、重排和精简，也适用于改变界面数据或状态的宿主与桥接改动。动手前从实际入口走一遍，明确用户在操作哪个对象、靠什么反馈作决定、返回后如何继续。可用时，用 `ux-flow` 审阅这条路径，用 `modern-web-guidance` 核对涉及的 Web 实现；本节可独立执行。

### 入口、操作与反馈

- 用用户熟悉的词命名功能。用户只看名称就应能判断它做什么：按钮写明动作和作用对象，模式和选项写明行为差异。把需要读源码或打开帮助才能理解的内部代号、缩写和自造术语换成实际用途。
- 同一功能在入口、设置、帮助、运行反馈和错误提示中使用同一名称。操作或状态可以加动词，功能名保持一致。改名时沿实际路径核对所有出现位置，同步更新无障碍名称和按界面文字定位的测试，并搜索旧称确认用户可见文案已更新。
- 按用户任务和数据归属组织栏目。顶部切换当前配置；曲线库管理可复用曲线，配置曲线负责当前配置的绑定与预览。常用的一步操作就近提供，例如在运行反馈中直接选择和刷新手柄。主按钮从“启动配置”变为“保存并应用”时保留原位，停止放在左侧。
- 精简前指出这项内容支持哪个决定。删除重复标题、同义入口和界面已经表达的说明，保留运行反馈、底栏 FPS 和可操作的错误提示。区分未取得样本、有效零值和连接中断；断线时清除过期读数，恢复后显示新值。可重试的读取错误在提示旁提供重试。
- 配置、曲线及模型引用的变更要验证新增或导入、查看、修改、删除或归档。模型引用通过绑定、替换和解绑管理，保留用户的模型文件。重开后核对持久化结果，并检查引用处；界面区分草稿、已保存和运行中已生效。快捷键归当前操作区域，主题弹窗中的 Ctrl+S 只保存主题。
- 把调整、预览和直接结果放在一起。紧凑范围预览保留拖动人物和力度反馈，详细条件与决策放入场景试算。所有参数说明（含折叠项和弹层）直接说明当前值在什么条件下产生什么效果，数值、精度和单位与控件一致。

### 布局、材质与动效

- 对齐同类标签基线、数值列和控件边缘，让卡片随内容增高。检查长名称、窄窗口及展开状态下的间距、拉伸与溢出。保留标题栏空白处拖窗，窗口按钮贴边并保留点击面积；菜单文字避免误选，输入、日志和错误详情可按需选择复制。
- 复用现有材质库的底板、卡片、浮层。默认斑驳底板配轻磨砂卡片，浅蓝、青绿少量点缀。主题编辑通过事件总线更新整个窗口，取消恢复已保存外观。在 Windows/WebView2 上核对字号、字重、文字层级和小字号 FPS，留意高光或阴影造成的重影。
- 动效跟随触发位置，只作用于变化的层级。切主导航时固定侧栏，切二级标签时固定标签栏；列表进入编辑从选中行展开，返回时恢复该行、滚动位置与焦点。较大位移复用 `scene-motion.js` 的 `spatialTransition`：前约三分之一轻动，中段加速，末段收稳。按钮、开关即时反馈。验证快速往返、动画中断和系统减弱动效，检查中间帧有无旧页残影或整页闪动。

### 验证方式

- 启动优化从 `启动助手.vbs` 的实际冷启动路径区分“首屏可见”和“可以操作”。若配置读取阻塞，先定位耗时，再评估当前配置快照和后台补读；使用骨架屏时确认等待数据期间确实能先绘制。
- 大范围视觉改版先查错并保留可单独回退的基线，提交时排除其他 session 的改动。交付前构建前端，按改动选择 `python/tools/benchmarks/desktop_*` 里的流程、布局或动效检查；桌面宿主与桥接可用 `python python/tools/check_app.py --scope gui` 验证。使用临时数据走成功、失败恢复和返回路径，布局至少看常用和窄窗口。报告实际验证范围。
