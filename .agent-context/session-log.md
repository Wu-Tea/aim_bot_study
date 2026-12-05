# Agent Session Log

Last compacted: 2026-09-01
Scope: native C++ FPS runtime, Vision/Controller ownership, Fusion Canvas,
capture isolation, native gates and runtime operations.

## How To Use This File

- Read the newest checkpoint and `handoff.md` first.
- August 3-18 detail: [pre-September archive](archive/session-log-2026-08-03-to-2026-08-18-pre-20260901-compaction.md).
- August 1-3 detail: [August archive](archive/session-log-2026-08-01-to-2026-08-03-pre-20260803-compaction.md).
- July 23-31 detail: [July archive](archive/session-log-2026-07-23-to-2026-07-31-pre-20260801-compaction.md).
- Earlier history: [pre-July-20 context](archive/context-through-2026-07-20-pre-compaction.md) and `session-log-full.md`.
- **User-confirmed**, **Repository evidence** and **Inferred/open** retain their
  literal meanings; do not promote an inference into a fact.

## 2026-09-01 - Native-Only Branch and Fusion Recovery

- **User-confirmed scope:** create a clean native-runtime branch, keep local
  model/config untracked, compile it, repair Fusion on clean and dev, then sync
  context and commit.
- `codex/runtime-clean` tracks only the C++ runtime, Fusion, native contracts,
  launch/build scripts and current required docs. Machine-local assets remain ignored.
- Both failed Canvas runs resolved clean-worktree paths, passed the production
  DXGI preflight, connected IPC and entered `running`; absolute repository
  paths were not the owner.
- **Root cause:** display and DWM notifications shared one invalidation flag and
  were treated as terminal proof loss instead of a request to hide and revalidate.
- **Fix:** Canvas now enters `RevalidationPending`, hides, logs the exact
  reason, refreshes geometry, reapplies/readbacks exclusion, reruns the
  production `DxgiRoiCapture` probe and resumes only on full proof. Failure,
  ambiguity or another change during proof remains terminal fail-closed.
- The recovery probe cannot post `WM_QUIT` to production; renderer resize
  reports failure and releases replaced graphics references. The launcher uses
  its current PowerShell host and verifies liveness before publishing state.
- **RED/GREEN:** the new lifecycle fixture first failed, then passed. Injected
  `WM_DISPLAYCHANGE` and `WM_DWMCOMPOSITIONCHANGED` each completed real DXGI
  revalidation while Canvas/native stayed alive.
- **Verification:** clean full Release build and `11/11` suites PASS; dev
  Fusion build, `26/26` CTest and DXGI preflight PASS. Test processes were stopped.
- Commits: clean creation `e7d8840`; repairs `62e3604`
  (`codex/runtime-clean`) and `bd462f3` (`dev`). Repaired blobs are identical.
- **Inferred/open:** the old combined log cannot prove which notification caused
  the original exits. Real MW4 mode changes and physical topology resize remain live gates.
- No subagents were used. Raw logs, PIDs, SDK paths, binaries, secrets, local
  asset details and unrelated research were excluded.
- SyncSet `sync-20260901-001`, reviewer `accept_draft`: updated handoff and the
  accepted Fusion decision; archived the prior 563-line log before compaction.
- Follow-up: run the clean launcher in normal MW4 mode and exercise one display transition.

## Current Active Checkpoints

- **Fusion:** deterministic recovery is GREEN; real MW4 presentation changes and
  physical monitor resize remain live acceptance boundaries. Never weaken capture
  isolation to improve liveness.
- **BodyLock:** the August 18 capture-aligned observer moved the frozen step from
  no response within 900 ms and `21.040884 px` growth to 23 ms and
  `2.698075 px`, with zero recovery overshoot. Live recoil/FOV/noise feel and
  the high online response estimate remain unverified.

## Durable Milestone Index

- 2026-06-25: accepted performance-first, visual-only Fusion with no gameplay authority.
- 2026-08-01 to 03: established one final output and protected the live baseline.
- 2026-08-05: accepted fixed-shape TensorRT/CUDA Graph throughput optimization.
- 2026-08-07: clarified target-first `T`; manual is evidence, not a protected force.
- 2026-08-10: retired the low-rate legacy stack and duplicate owners.
- 2026-08-11: implemented I/R/D/T ownership and incident-first validation.
- 2026-08-12: granted full ADS authority after admission and completed auto-mark.
- 2026-08-16: bounded latency test found no material controller-internal queue.
- 2026-08-17: repaired BodyLock axis reversal and retired Direct/PID production.
- 2026-08-18: implemented capture-aligned BodyLock sustaining demand; live gate open.

## Current Architecture and Maintenance

```text
Vision -> selector -> TargetCoordinator -> TargetPlan
       -> ADS acquisition OR BodyLock follow
       -> AimDynamicsShaper -> AssistControlStateMachine
       -> AutoFire -> independent recoil -> virtual gamepad

Vision -> latest-only Fusion channel -> visual-only Canvas
                                      -> fail-closed DXGI exclusion lifecycle
```

One owner per identity, lifecycle, state and final-output decision. Fusion never
owns gameplay control. Fresh Vision owns position. Aggregate benchmark scores do
not replace incident/product gates. Keep secrets, personal media, raw telemetry
and machine-local runtime assets out of project context.

## 2026-09-07 — Bounded target addressing

- User authorized geometry-only target addressing, followed by a scoped commit and documentation; another session is independently optimizing Vision.
- DesiredPointReducer now chooses a bounded upper point once on fresh ADS admission and retains its normalized position across fresh/cue updates and ADS→BodyLock. Source association and motion geometry remain Vision-owned.
- Standard-box selection is bounded to approximately 40%→36.4% height, with a central approach corridor and two arrival radii reserved for braking. Manual correction wins; replacement resets offsets.
- Frozen RED→GREEN fixture: extra downward demand 7.2→0 px. Final 10 Base/Feature suites, 365 cases PASS; current workspace launcher runtime rebuilt. An intermediate telemetry rotation test failed intermittently and passed on the final run; its cause is unresolved.
- Live feel and silhouette correctness remain unverified. No claim of neck recognition, FPS improvement, or live acceptance.
- Implementation and reproduction: `docs/project/TARGET_ADDRESSING_GEOMETRY_20260907.md`; commit subject: `fix(controller): retain bounded approach-selected target points`.
- Scope excludes Vision source/configuration, its experiment document, models, shared build changes, and other worktrees. No handoff or existing decision was rewritten.
- SyncSet reviewer: `accept_draft`; user-authorized documentation, factual results separated from unverified live outcomes; raw media, telemetry and secrets excluded.

## 2026-09-26 — Gamepad multiplayer improvement checkpoint

- **User-confirmed:** ordinary multiplayer/normal aim assist no longer showed felt jitter or oscillation after the requested build; user authorized recording, removing unimportant generated byproducts and committing.
- Retained changes: 15–30% intent/authority curve without raw deadzone, final DS4 delivery receipts and failure boundaries for camera work, detector confidence separate from ranking, and accumulation of short source intervals for high-rate observation/learning. Arbitration implementation moved out of the public header. Rejected calibration/prediction experiments were restored before the tested build.
- **Verification:** 410 product tests pass; high-rate RED→GREEN contract complete; 864 fixed opportunities show no new protected regressions against the preceding continuous-intent worktree, and 1,944 development random cases match. Existing synthetic mismatch RED remains failing; no global optimization acceptance.
- **Bounded audit:** exact runtime/config hashes match the prepared build. Two intact rotations cover 658 seconds; 61,766 unique controller samples and 142,981 delivered samples contain no delivery failure, nonfinite axes or output overflow. Event-ring repeats/out-of-order emission were handled by exact producer sample sequence, with no ambiguous cross-stream tick join.
- **Inferred/open:** one 217 ms reversal signature and one ADS-extension output jump remain saved observations; no independent motion truth proves their cause. Last log rotation has a truncated row, session did not cleanly close, game refresh/hardware profile and matched baseline are unavailable. Audit remains INSUFFICIENT_EVIDENCE for full live acceptance. Strong-AA modes are not covered by the user's normal-multiplayer confirmation.
- Removed only a superseded early scan CSV and a generated probe object (87.70 MiB); latest raw logs, RED/GREEN evidence, final matrix reports and runtime backup retained. Unrelated workspace work excluded from the commit.
- Record: `docs/benchmarks/CONTROLLER_MULTIPLAYER_CHECKPOINT_20260926.md`; source/build/audit hashes remain in its referenced local artifacts.
- SyncSet reviewer: `accept_draft`; direct user authorization covers recording, prior handoff archived, no raw telemetry/personal machine paths copied into context, no new global acceptance decision. No subagents used.


## 2026-10-04 — Isolated C++ cognition refactor completed

- User authorized completion in a new worktree without repeated questions. Branch `codex/cognition-refactor-20261004`; inherited source/doc snapshot `1251273` preserves original concurrent changes. Original workspace untouched; output media excluded from the snapshot.
- Read project-cognition method and existing coordination review; updated existing project model instead of introducing a new knowledge framework. Concentrated IPC implementation/reload transitions, Loop control versus diagnostics, shared telemetry shapes and Fusion conversion; removed repeated derived state and field mapping. Kept reasonable controller/Vision/mouse ownership boundaries and actual Python dependencies.
- RED-to-GREEN boundary fixes: malformed scalar configuration is rejected rather than silently defaulted/prefix-parsed; output disabled does not construct a virtual gamepad. No production selector/control algorithm change; one obsolete Python selector expectation aligned with the existing native flat-person identity contract.
- Fresh Release full build, CTest 50/50 groups and affected Python tests 134/134 pass. Actual output-disabled TensorRT runtime completes control-value and vision-policy reloads via Python IPC/Loop and named-event stop, with current telemetry serialized. Device receiver, gameplay, Fusion window and independent review remain unverified.
- Scope/details/source/verification: `docs/project/CURRENT_STATE.md`. Old SHA256 validation and benchmark acceptance framework remain retired; retained simulation tests do not constitute a release verdict.
- SyncSet reviewer: accept_draft (self-review); user's current one-pass authorization covers this worktree handoff/milestone update. No decision rewrite, raw telemetry, personal captures or secrets included. No subagents or cross-chat confirmation claimed.


## 2026-10-04 — Test cleanup and C++-only authorization

- User authorized deletion/consolidation of old tests, emphasizing pre-August scenarios. Removed 74 Python test modules, 29 native historical incident drivers and 14 test-only fixtures; removed 13 source-shape assertions and migrated current product authority/manual-correction assertions into native base contracts.
- Release all-target build and CTest 50/50 groups pass. Remaining Python full collection was 270 pass/1 skip before removing 13 static assertions; affected startup 18 pass and final default basic set 123 pass, full collection now 258. Old detailed fallback/research/incident coverage is intentionally retired, not equivalent coverage.
- Latest user explicitly authorizes eliminating Python runtime/build/tool participation and dependencies, with useful capabilities implemented in C++. This supersedes earlier retention boundaries. Migration is in progress; GUI/config/start-stop/hot-reload/learning display are selected useful capabilities.
- SyncSet self-review accept_draft under continuing one-pass authorization: current scope and completed checks only; no secrets/raw logs/decision rewrites. Original workspace remains untouched.

## 2026-10-04 — C++-only migration completed

- User explicitly authorized retirement of every Python path and dependency. Removed remaining Python runtime, GUI, tests, training, research/analysis tools and pybind extension. Selected desktop config edit/validate/save, verified start/stop, reload/state/learning and logs now use native C++; old graphical curve editor and preset library are retired, user assets and native curve semantics preserved.
- Native DesktopSession owns configuration bytes/conflict detection and PID+creation-time+normalized executable identity. Win32 window delegates commands; existing IPC ABI extracted into one shared header. Suspended child startup records ownership before running; shutdown uses the runtime event, no process-name force kill. SDK SDL/ViGEm inputs now come from native runtime_deps or explicit build parameters, not site-packages.
- Fresh Python-free CMake configure and full Release build pass. Final CTest 51/51 groups pass including numerical simulation and hidden window. Real output-disabled native TensorRT start/control reload/vision-policy reload/stop pass; learning preserved then cleared at appropriate commits. Standalone native vision completes three real captured/inferred frames. PowerShell AST and background start/stop/Fusion previews pass.
- Malformed config-line RED regression corrected at native loader; Windows executable-path ownership mismatch reproduced and corrected at native session normalization. No controller algorithm change. Native config editor uses current loader subset; general TOML editing is not promised.
- Physical input/output/gameplay, Canvas exclusion and full manual GUI use remain unverified. No ONNX available for real trtexec export. Automatic approval rejected recursive ignored Python/pytest cache cleanup with blocked by policy; no workaround attempted. These historical ignored outputs do not participate in current paths.
- Source model and docs updated in target worktree only. SyncSet self-review accept_draft under ongoing one-pass authorization; original workspace untouched, no decision rewrites, no external coordination confirmation claimed.

## 2026-10-04 — Merge into dev while preserving dev GUI

- User requested direct dev merge, excluding new GUI and retaining current dev version. Saved existing uncommitted cleanup/source state as 05d1c83, then merged refactor ancestry. Kept dev GUI/config workspace/curves/runtime/IPC, VBS, GUI docs/tests and background start/stop/Fusion scripts exactly unchanged. Excluded all new native desktop sources/target/tests. Retained native independent-game profile support from dev.
- Runtime/diagnostics/state ownership refactor, historical test reduction, native DLL build inputs and non-GUI Python/pybind retirement are integrated. Python UI exception supersedes blanket retirement; native control/Vision/build still have no Python participation. User configs/models/profiles and original untracked output artifacts untouched.
- Full merged Release build passes; CTest 50/50 groups and GUI unittest 66/66 pass. Actual retained Python RuntimeManager/ControlChannel starts merged TensorRT runtime with output disabled, applies control reload revision 0→1, and gracefully stops exit=0. GUI source/launch scripts have zero diff from pre-merge dev. No controller algorithm change or new live gameplay acceptance.
- SyncSet accept_draft self-review under direct merge and ongoing one-pass authorization. Updated current entry/model/handoff to reflect Python GUI exception; no new decisions, raw logs, secrets or writes to project-cognition.


## 2026-10-06 — Desktop, parameter semantics and tracking checkpoint

- User authorized redesign across GUI/config/native semantics, independent caps and response times, all editable values matching actual accepted ranges, 3% AI-only deadzone, and up to 32 ms same-target miss continuity. Later authorized autonomous curve tuning and recording/committing the entire workspace.
- Redesigned retained Tk workspace and curve/range examples; generated numeric parameter catalog; stable SDL device identity/reconnect checks, input activation/release handling, reload boundaries and frame-rate reporting included in the workspace checkpoint.
- Removed hidden recoil floor and numeric mismatches; strict configuration boundaries and explicit old-key migration preserve user assets. Config output end markers reject incomplete IPC output; the intermittent truncation origin remains unproven.
- COD timed-wait scheduling defect corrected; sustained-ADS measured capture/inference roughly 66–69 → 166–167 FPS at configured 180. Game rendering FPS was not the reported issue.
- Supersedes today's intermediate hard point-stop/floor design: continuous position braking (nominal 25 ms), independent sustaining motion, five capture intervals / maximum 25 ms displacement-based velocity estimate. GUI now labels arrival radius as 近点收尾半径; preview protocol v3. No optical-flow or new trajectory extrapolator claimed.
- Final Release + 50 CTest groups + 111 desktop tests pass. 192 simulated scenarios / 1,344,000 steps; 90/96 paired configured-floor cases reduce mean error. Six stationary residual-error regressions explicitly retained. Latest Apex live acceptance still pending.
- Navigation/evidence: `docs/project/CONFIGURATION_AND_CHECKS.md`, `output/README.md`, `decisions/DEC-2026-10-06-001-assist-parameter-and-continuity-semantics.md`. Prior handoff archived. Output includes historical intermediate failures, not all final verdicts.
- SyncSet reviewer accept_draft under explicit user authorization. No personal profiles/models or ignored build/raw telemetry force-added; no subagents or external push requested.


## 2026-10-12 — DSE directional notifications and WebView2-only GUI

- **User-confirmed:** accepted left/both/right DSE pulse feel, requested notification enable/strength controls, authorized deletion of old Tk GUI, and finally requested recording and committing this conversation's decisions/changes.
- **Implemented:** native USB DSE WASAPI worker and fresh-person occupancy policy; default off, 24% strength, 100 ms directional pulses, hot reload without resetting controller learning. Actual WebView2 参数调校 → 目标与识别 contains settings. Tk window/widgets/dedicated tools/tests removed; shared Python services and user assets preserved.
- **Verified before commit preparation:** frontend/native builds, four Feature suites, 79 desktop tests, actual WebView2 persistence/close protection and default/minimum layout. DSE worker playback/disable/shutdown passed. Full live-game automatic notification behavior remains unverified; obsolete Tk tests are not claimed as equivalent replacement coverage.
- **Commit isolation:** only the haptics hunks in shared runtime-loop files are staged. A HEAD-based native source snapshot with exactly the staged native/config changes independently builds Release runtime and functional tests; all four Feature suites pass. This establishes build independence from concurrent controller/relay/telemetry work.
- [Decision and implementation boundaries](decisions/DEC-2026-10-12-001-dse-haptics-and-webview-gui.md). Other concurrent controller/Vision/telemetry changes are outside this commit; raw output and personal files remain local.
- SyncSet `sync-20261012-002`: accept_draft self-review under explicit record/commit authorization. No inferred user acceptance, secrets, raw personal data, subagents or external writes. Historical log retained; separate compaction remains suggested.

## 2026-10-16 — DEV checkpoint and clean optimization sync

- User paused clean deletion and requested DEV checkpoint first, then optimization synchronization. `6496f84` preserves long capture/GUI/Vision diagnostics; the separate sync uses deletion-before archive `5eb02ff` and retains DEV tools/tests/mouse/React GUI.
- Before 50/50 and after 51/51 CTest groups pass; original DEV replay records match for 192 scenarios / 676,544 ticks, as do clean's detailed replay records. Full build, 80 desktop tests, 10 capture tests, actual WebView2 and output-disabled engine smoke pass. Gameplay acceptance remains unverified; see [configuration and checks](../docs/project/CONFIGURATION_AND_CHECKS.md).
- Clean's uncommitted cleanup stays paused. No output recordings committed and no remote push. Default DEV runtime rebuilt after user stopped the running process.

## 2026-10-16 — Recreated clean from DEV with the complete GUI

- **User-confirmed:** archive old clean first; rebuild from current DEV; retain full desktop GUI/runtime/fixed recoil/dependencies; keep tests and experiments in DEV. Old clean is `ca0ea11` / `codex/runtime-clean-archive-20261016` with a separate worktree and copied/verified local assets. New clean is `ba679ce`, tag `codex/clean-baseline-20261016`, based on DEV `aa0f918`.
- **Verified:** fresh native/frontend builds; 448 native cases linked to clean libraries, 80 desktop and 10 capture cases; seven replay tables identical to DEV; real GUI start/engine load/Applied hot reload/normal stop; Fusion attach/close without stopping runtime. Output and haptics disabled during live smoke; no gameplay claim. Evidence/harness in `runs/clean-recreate-20261016/`, not in clean.
- **Boundaries:** 232 tracked product files, no test/experiment tree; all retained native/GUI source files match DEV. GUI means React/WebView2, not Fusion. Local profiles/models retained and missing referenced engine copied; no remote push. Future major changes use a temporary branch from the baseline.

## 2026-10-16 — clean 身体框与短缺帧修复，等待实机复测

- **用户授权：** 从 clean 临时分支修复两个问题，保留手动权与观测时效，完成场景回归和独立种子短长仿真后合回；随后明确要求同步上下文，准备实机复测。
- **产品事实：** `739bc3d` 从 `codex/clean-incident-fix-20261016` 快进合入 `codex/runtime-clean`，native/React 已重建。去除身体框高宽比 0.65–0.85 准入空档；身份保留与预测时限分离。DEV `07ae3e8` 仅保存夹具，生产修复没有同步到 DEV 生产代码。
- **边界：** 原 capture 年龄不续期；预测最多 32 ms，超过 32 ms 且未到 40 ms 仅保留身份/未完成 ADS，辅助瞄准与开火权为零，达到 40 ms 释放。手动权、原始透传、源瞄点、曲线和输出上限保留。见[决策](decisions/DEC-2026-10-16-001-clean-gap-identity-and-prediction.md)。
- **验证：** 原版 3 组回归失败、修复版通过；448 原生、80 GUI 均通过；4 种子、128 个 2/20 秒场景、1,408,000 tick 通过。开发 20261016/730201，独立验证 982451/416103。真实 GUI 启动/Applied 热更新/IPC/停止在临时和最终 clean 均通过，输出/震动关闭。
- **证据与限制：** 会话 `20261016T123101Z_39880_1`、最后视频 `Replay 2026-10-16 20-35-04.mp4` 的框尺寸和状态时序进入回归，没有重新对视频逐帧推理。记录在 `runs/clean-incident-fix-20261016/RESULTS.md`，假设在 `tests/clean_incident_20261016/README.md`。完全漏检、尺寸不足和手动反向保护仍可能产生相似观感；实机验收待用户反馈。
- SyncSet `sync-20261016-001` 审阅通过（accept_draft），依据明确写入授权；无推断验收、无原始视频/日志复制、无外部写入。历史保留，日志压缩另行建议。

## 2026-10-18 — clean 同步 DEV 与闭环检查

- 用户要求同步到 DEV、做闭环检查并探索优化方向；`b0269f0` 同步 clean `739bc3d` 的四个生产文件，DEV 测试直接拥有 32 ms 预测/来源硬时限断言，移除生成副本替换步骤。
- 构建、51 CTest 组、80 GUI、10 采集测试及关闭输出的真实 GUI/runtime 启停热更新通过；4 新种子、128 场景的 DEV/clean CSV 记录一致，7 份既有回放一致。0/6/12 ms 三档共 384 场景、4,224,000 tick 边界检查通过。
- 探针发现固定框高度 64.8→65.2 px（宽 100）跨 0.65 时源瞄点跳 29.08 px、Y 输出反向；+12 ms 延迟使 93/128 合成案例误差变大。均为待研究线索，不是实机根因或已实施优化。详见 `docs/project/DEV_CLEAN_SYNC_20261018.md`、`runs/dev-clean-sync-20261018/`。
- SyncSet `sync-20261018-001`：accept_draft，沿用用户对本次修复/验证的上下文写入授权；修正 DEV 未同步的陈旧状态，不推断实机验收。历史日志保留，后续建议单独压缩归档。

## 2026-10-18 — 0.65 胸部参考连续性修复并同步 clean

- 用户要求先在 DEV 修复、回归和独立种子短长闭环验证，再同步 clean 编译，保留胸部/手动权/32–40 ms 且不用延迟开关。DEV `d10dc97`，临时 clean 分支 `codex/geometry-continuity-20261018` 提交 `866bd9c` 已快进合入产品。
- 源几何空间 smoothstep 混合已有胸部与区域参考，GUI 预览 v4；固定框探针跳变 29.08→0.081 px。旧版连续性回归失败；DEV 51 CTest 组、clean 449 原生、双方 81 GUI 通过；每分支 640 个 2/20 秒场景、7,040,000 tick，20 份 CSV 一致。开发种子 2026101801/179424673、独立验证 86028121/67867967。
- 明确敌方证据且无手动的 128 例均改善（8.524→1.772 px）；其余组有变差，轨迹解释为稳定源点让 ADS 正常完成并受既有 BodyLock 证据/范围规则降权，没有调整权限掩盖。仿真假设、全部差异见 `docs/project/GEOMETRY_CONTINUITY_20261018.md`。
- clean 实际 Release/React 构建、最终 exe 提交与 v4 核验、合并后的关闭输出真实 GUI 初始化/Applied 热更/IPC/停止通过。首次最终链接受旧实机进程占用失败；用户授权正常停止，执行前重查已退出，重编译通过。个人配置/模型/日志保持，等待实机反馈。
- SyncSet `sync-20261018-002`：accept_draft，沿用用户的修复/验证上下文记录授权；新增[几何决策](decisions/DEC-2026-10-18-001-continuous-source-chest-geometry.md)，更新两端交接和旧决策的几何条款说明。无原始日志/视频或秘密写入，无实机验收推断；历史日志保留，建议单独压缩归档。

## 2026-10-18 — 最低追赶参考与 ADS 刹车组合修复

- 用户明确最低速度仍要克服人物框内过度减速，所有阶段最终服务于稳定到点；授权修复、日志/求解器回归、独立种子短长闭环、同步 clean 编译和上下文更新。
- DEV `3a5d5ec`；临时 `codex/ads-braking-20261018` 提交 `e08cb92` 已快进合入 clean。后置最低值将刹车残余重新放大并转移正交轴需求；修复先建立未刹车追赶增益，再组合运动项，后续仅施加上界。保留最低参考、远距离饱和追赶、胸部、手动权、BodyLock 和 32/40 ms，无新延迟/开关。
- 原版两项核心回归失败、修复后通过；50 对新日志观测构成 92 生产 solver 反例。DEV 51 CTest 组、clean 453 原生、双方 81 GUI 通过。开发种子 2026101819/32452867，最终独立 104395303/67867979；每端 384 个 2/20 秒场景、4,224,000 tick，8 份 CSV 相同。不变量通过不代表所有行为改善。
- 静止组后段 4 px 内比例 54.1%→70.1%、均值误差 10.711→8.217 px；首次到 20 px 晚约 2.3 ms、到 2 px 晚约 18.3 ms。移动组 12.913→13.596 px 退化，未加强弱证据 BodyLock 权限；高响应/长延迟个别例仍不稳定。记录几何缺内部速度/响应，非完整实机重演，详情见 `docs/project/ADS_BRAKING_20261018.md`。
- 实际两端 Release、clean React 构建成功，exe 内嵌提交核对通过；合并后真实 clean GUI 初始化/模型加载/Applied 热更/IPC/正常停止通过（独立配置，关闭输出/震动）。个人配置/模型/日志保持，等待实机慢开镜和移动目标复测。
- SyncSet `sync-20261018-003`：accept_draft，明确写入授权；更新两端交接、[新决策](decisions/DEC-2026-10-18-002-pursuit-reference-before-braking.md) 与旧最低参考条款。无实机验收推断、秘密或原始视频复制；历史日志保留，归档另行建议。

## 2026-10-18 — 整体停稳职责修复、验证并同步 clean

- 用户明确按整体停稳目标修复，不针对单个片段堆补丁，保留最低追赶/胸部/手动/32–40 ms，不加权限、控制等待或开关。
- DEV 实现 `f443913`、说明/轨迹 `2793694`；临时 clean `codex/settling-chain-20261018` 的 `86b34ea` 快进合入。分离真实接近速度与开火扰动分类，位置预算计入已交付工作和整形余量；物理相机跨阶段连续，响应/时差同区间辨识、目标运动单位连续。细节见 [决策](decisions/DEC-2026-10-18-003-whole-chain-settling-ownership.md) 和 `docs/project/SETTLING_CHAIN_20261018.md`。
- 93 个日志 capture 的生产回归旧版失败、新版通过，前轮 92 个 solver 反例通过；DEV 51 CTest、clean 458 原生、两端 81 GUI/WebView2 通过。GUI 测试异步保存竞态在测试侧修正，产品 UI 未改。
- 开发种子 2026101829/49979693、独立 86028157/104395337；每端 384 例、4,224,000 tick，8 份 CSV 相同。静止均值 7.404→4.264 px、后段 4 px 内时间 69.1%→94.7%；移动 15.337→11.261、开火/遮挡 20.718→10.977；独立种子方向同样改善。
- 静止/移动首次进 20 px 晚约 10/11.5 ms；静止 8/64 首周期未进 2 px，后段约 2.24–3.30 px。逐 tick 证明 solver 有微小请求，但既有 3% AI 输入过滤清零；不改 Profile、不补最低输出、不伪造 ADS 完成。手动组贴点比例下降，有限权限和大机动仍有残差，不能说全例改善。
- 实际两端 Release、clean React 构建成功，exe 对应各自 HEAD；18 份生产源文本一致。合并后实际 clean 的独立配置真实模型初始化/Applied 热更/IPC/正常停止通过，关闭设备输出与震动。模型/个人配置/日志未覆盖，仿真不代表实机验收。
- SyncSet `sync-20261018-004`：accept_draft，用户明确授权更新；两端交接、新决策及前轮决策补充已写入。根因和行为解释标记工程证据，不伪称用户实机认可；无秘密、原始视频或外部写入。长历史保持，建议后续单独归档。


## 2026-10-18 — 3% 观测降噪候选，暂不发布

- 用户授权修复3%过滤，保留降噪/最低追赶/胸部/手动/32–40 ms，开发与独立短长闭环通过才合clean。
- 生产DEV `f9f42d3`，clean候选`1cb9a12`（`codex/evidence-noise-20261018`）已编译；实际clean仍`86b34ea`。最终输出死区移至capture位置证据，相机对齐、当前时刻拟合、不改变源点或配置数值；BodyLock速度累计保持。详见新决策004与报告。
- DEV51CTest；候选446Base+14开火；各656场景/7,216,000 tick，12份CSV一致。开发2026101841/32452897，独立49979711/104395367。小偏差/慢移明显改善，测量噪声RMS0.286→0.262 px；纯噪声最终输出比旧硬死区活跃，未宣称全例改善。
- 前轮高速弱证据后段15.721→21.976 px，明确敌人1.557→1.505。反例旧ADS卡住而保留更高权限，新版到点正常交接后7.36%BodyLock不足以维持峰值0.0942需求。故未满足整体行为发布条件，不提高权限、不延迟交接，实际clean未合入。等待用户明确接受边界或给出下一步取舍。
- 候选GUI首次预览JSON截断未稳定复现，保存原始失败；后续81项正常。WebView2测试另发现异步保存时目录扫描暂空而索引失败，修正测试既有轮询，最终通过；产品UI未增加重试或延时。
- SyncSet `sync-20261018-005`：accept_draft，用户明确授权记录；更新两端handoff、追加历史、新决策proposed。用户目标与工程推断分开，未把候选当成已发布/实机认可；无敏感数据、原始视频或外部消息。历史保留，归档另行建议。

- 收尾：DEV文档/诊断`a11f221`，生产仍`f9f42d3`；DEV/候选/实际clean三份exe内嵌版本均匹配各自HEAD，8份候选生产文件文本相同。候选真实模型初始化/Applied热更/IPC/正常停止通过（独立配置、输出与震动关闭）。实际clean没有合入；发布取舍待用户确认。


## 2026-10-18 — BodyLock权重/预算分责分析，纠正主要归因为预算不足

- 用户明确不接受弱证据移动退步、暂不合clean；要求保留手动/32–40ms，不加权限、不延迟交接，先定位根因与可行方案。本轮生产文件和版本不变。
- 7.36%=0.92可靠度×0.08未确认敌人近区系数；solver把它同时用作位置/总运动的增益和最终物理预算。不是a²；BodyLock入口min不重复乘，无手动仲裁也不二次衰减。原case8的1000个BodyLock tick仅21个限幅，平均使用预算49.25%，前轮解释过早。
- 生产反例：零误差、响应1000、恒速60px/s，需求0.06<预算0.0736，却输出0.004416。外置180点上组合、24个理想短长闭环共264000tick；只取消运动项缩放、原预算保持的反事实将20秒后段误差70.192降至0.0024px，峰值0.06174。该实验不含完整估计/噪声/手动/开火/交接，不能当作产品修复。
- 同一身份/证据的69.9与70.1px在生产coordinator产生0.0736与0.2208，需独立审查距离/权限职责；未修改规则。峰值超预算仍真实存在，但不是预算内低输出的理由。
- 推荐分开证据与运动估计、总运动需求、最终预算与手动仲裁；先查有效维持运动的重复缩放，再单独验证位置增益语义。不得照抄夹具反事实中的除法补偿，不提高上限/加最低值/延迟ADS。详见`docs/project/BODYLOCK_AUTHORITY_20261018.md`与`tests/bodylock_authority_20261018/README.md`。
- SyncSet `sync-20261018-006`：accept_draft；沿用用户上下文写入授权，记录明确拒绝发布和工程证据，纠正前轮结论；方案仍待验证。无生产/clean合并、敏感数据或外部写入。历史未删，归档另议。


## 2026-10-18 — 有效维持速度单次消费，dev候选及未通过行为

- 用户授权dev修复有效总目标速度重复缩小，预算、最低追赶、胸部、手动和32/40ms保持；位置增益与70px仅分析，明确不合clean。生产/验证提交15a292d，实际clean仍86b34ea，旧3%候选仍1cb9a12。
- 先红后绿的生产反例：R1000、60px/s、误差0、预算.0736，旧.004416→新.06。solver只把canonical有效总速度从身份增益中分离，保留位置增益和曲线后最终二维预算；无除法补偿/权限/时效/配置改变。
- dev Release、51 CTest（447 Base）、93capture与92solver反例通过。开发2026101853/32452909、独立49979731/104395409；每版本928例2/20秒、10,208,000tick。正式.0736夹具v3明确cue已检查但缺失；v1/v2的ADS/权限适用性问题已记录并排除。另两颗探索种子不计最终统计。
- 独立预算内到点二维恒速30.683→.226px，20秒38.142→.105；原高速弱证据23.848→6.623。原预算/源点/手动/时效约束和阶段互斥断言通过。
- **整体停稳未通过，不能接受退步**：.0736噪声RMS .0421→.2941px、峰值.897；明确敌人开火8.246→8.603；随机慢移2.281→3.075。测量降噪仍.2847→.2622，但运动入口原始位移率仍带噪；不能将旧宽松上界的PASS当作无退步。
- 独立生产探针证明非线性压枪/跟踪合成坐标不一致：残余相机响应逆曲线再加压枪杆量不等于合成总响应后逆曲线；预算.3325/.92零误差反例过补.138603，.0736则欠.028211响应。只定位未修改。位置增益局部时间344/115/27.5ms与70px三倍权限跳变也仅记录未改。
- 新报告docs/project/SUSTAINING_MOTION_20261018.md，复跑tests/sustaining_motion_20261018；原始/逐例比较runs/sustaining-motion-20261018。仿真浮点FIFO、实际量化/检测/枪械/latest-only调度有保真缺口，无实机验收。
- SyncSet sync-20261018-007：accept_draft，用户明确授权更新；handoff、本文、新决策005。用户确认范围与工程证据、候选未通过分开记录，无秘密、外部写入、clean变更。旧历史保留，建议后续单独归档。


## 2026-10-18 — 用户接受本轮小幅退步，先编译dev

- 用户明确：“这种小退步可以接受，在dev先编译”。以本轮已报告的数据为范围，更新交接与决策005；保留全部测量和待优化问题，不扩展为接受未来退步或实机验收。
- 生产仍15a292d，dev HEAD 89449f8；本轮仅重新编译，不更改算法、权限或个人配置，不合clean。
- SyncSet sync-20261018-008：accept_draft，沿用上下文写入授权；handoff、决策005、session-log。旧历史保留，后续可单独归档；无敏感内容或外部写入。
- 编译完成：dev Release退出码0，cod_native_runtime.exe内嵌版本核对为89449f8；日志runs/sustaining-motion-20261018/build-dev-accepted.log。未启动实机输出。

## 2026-10-18 — 23:14 dev实机持续跟随与摆荡分析

- 用户要求分析最新日志与23.14.39.03视频，暂不合clean。会话20261018T151434Z_39832_1版本89449f8，确含15a292d；controller按sample_ns去重后2485条。视频约16.422秒，以枪声和背景运动对齐session_s≈video_s+5.105，时间标签保留约20–40ms误差。
- 有辅助时间ADS约4.804秒、BodyLock约.632秒；5次ADS均未正常完成。末段水平约±18px、RMS10.91px、往返约7.6Hz；fresh到点最多连续1帧。第一组摆荡在本场首次BodyLock之前，主摆荡不能归因于新增维持运动分支。
- 全部camera_alignment_valid=false，在线延迟9ms、摆荡响应中位约900；三个capture窗口离线拟合响应1802/1735/1693、延迟19/20/20ms。105个末段请求104个吻合现有ADS公式。相机模型/停车余量失配是强证据方向，尚非完成的生产根因证明；开火后75ms辨识排除可能参与，缺拒绝诊断，不能直接写回拟合值或移除保护。
- 主要BodyLock约半秒63样本，误差30–41px未到点，全部用满原预算，新公式与实录吻合。预算饱和不证明恒速需求超预算；没有长时间居中BodyLock和修复前同条件A/B，无法量化本次持续跟随收益。
- 胸部源点未移动、手动很轻，观测新鲜时仍摆荡；一次丢观测超过32ms停瞄准、40.63ms释放身份，重新选择后BodyLock承接大偏差，非正常到点交接。本次配置降噪1%，此前仿真3%，没有改参数。
- 详细报告docs/project/LIVE_SUSTAINING_20261018_2314.md，脚本/图/逐样本证据runs/live-sustaining-20261018-2314/。本轮只分析，无算法/配置/编译/clean变更，clean仍86b34ea。用户此前接受小幅仿真退步不代表接受此实机摆荡。
- SyncSet sync-20261018-009：accept_draft，沿用上下文记录授权；更新handoff与本文，事实/推断分开，旧历史保留，无秘密或外部写入；建议历史另行归档。

## 2026-10-18 — 用户纠正：23:30第一个瞄具遮挡案例

- 第一案例是用户最关注的问题：小幅横移/镜框遮挡、cue维持失效、约30%协作手动可能突然全量透传。前轮翻窗越界分析不能代替本案。23:24启动关闭telemetry，无本次逐帧实机控制证据。
- 重建现有离线vision_cue_video_review，原模型/生产预处理/颜色ROI/选择器，中央640×512、60fps回放197帧。1.633s置信度.837，1.683s .346，1.733s .247；1.750s及2.000s等cue匹配成功，主要窗口代际不变。录像压缩和60fps无法还原200Hz实机事件，未当作实机遥测。
- 确认生产接口缺陷：Vision已授权cue_hold但detections留有未选中残框，adapter保留该框；controller仅count==0合成cue观测，coordinator因普通框非零id拒绝。2.017s回放正有cue+.342残框组合。生产controller反例证明持续组合会变缺帧、32ms边界停辅助、40ms后释放；单次残框后新鲜cue可恢复，未把一帧夸成整段超时。
- 固定手动+.30/AI-.10的生产BodyLock仲裁：直接观测权限.84→输出+.0568，权限.35→+.30；相同.84改cue→+.243；无权限→+.30。ADS固定AI+.08也可在失权时变+.30。属于机制反例而非本次输入；第一案例当时阶段未知，不能把BodyLock权重变化套到所有ADS。
- 报告docs/project/FIRST_CASE_CUE_20261018.md、产物runs/live-escape-20261018-2330/。本轮没有生产修复、用户配置改变、运行程序重编译或clean合并，只重建离线诊断工具和原生探针。
- SyncSet sync-20261018-010：accept_draft，沿用上下文写入授权；handoff与本文记录用户重点、确认缺陷、机制与保真边界；无新架构决策或秘密/外部写入，历史保留，归档另议。


## 2026-10-19 — dev修复cue被未选中残框阻断

- 用户授权窄范围修复，保留原权限、胸部、最低追赶、手动和32/40ms，暂不合clean。生产仅改observation_batch_from：cue帧构造唯一cue控制观测，不把原始诊断残框混入；其余链路/配置不变。
- 原生反例先红后绿，1/3/40残框；无身份/错代际/过期/坏几何/无权限均不绕过coordinator。真实缺帧超过32ms停止辅助、40ms释放身份，+.30手动完整透传，不延续旧抑制。Base449/449、CTest51/51、dev Release编译成功；未启动输出。
- 第一案例197帧9个cue，受控生产探针接收7/9→9/9，修复0.333和2.017秒的残框组合，其余7帧不变。视频没有实际输入/阶段日志，不能将探针说成实机控制重放。
- 开发2026101901/32452937，独立49979807/104395489，2/20秒；开发3%降噪，独立3%和实机1%。每版本384配对场景、768世界、8,448,000tick；前后16,896,000tick。强/弱/cue/缺帧、30%手动/二维/退出、移动/静止/开火/交接均覆盖。修复后的残框与参考逐tick输出一致；无残框参考前后不变。
- 独立3%：101改善/22变差/5平，18426cue全接收；1%：104/19/5，18389cue全接收。最坏104395489 case1长仿真1%后段189.956→262.144px，修复前无残框参考已262.144px；3%对应189.924→261.218px。旧缺陷改变ADS生命周期，恢复正常cue暴露既有持续手动/交接问题。不是本轮全部行为通过，也不是用户接受的退步。
- 生产未增权/延迟/改solver，较大差异保留。实机ADS模型失配、证据类型/可靠度手动仲裁、非线性开火合成仍独立待查。浮点FIFO仿真缺量化/枪械/真实检测/latest-only调度，不能替代实机验收。
- 产物docs/project/CUE_CLUTTER_FIX_20261019.md、tests/cue_clutter_20261019/、runs/cue-clutter-20261019/（逐例/轨迹/原始日志）。dev HEAD89449f8但本轮未提交，二进制包含工作区修复；clean仍86b34ea，未同步。
- SyncSet sync-20261019-001：accept_draft，用户明确授权；更新handoff、追加本文、新建决策2026-10-19-001（仅接受修复范围），[旧交接原样归档](archive/handoff-20261019-before-cue-fix.md)。无subagent/平台记忆/敏感信息/外部写入；旧历史保留，长session-log建议另行归档。


## 2026-10-19 — 用户接受本轮结果，提交并同步clean

- 用户明确“没问题了，先整理一下提交然后同步到clean”，接受本轮已报告结果并授权同步，取代之前暂不合clean；剩余问题与数值保留，不宣称所有实机缺陷已解决。
- dev生产112e4d9；clean生产a3c2b3f，同步降噪f9f42d3、维持速度15a292d和cue修复共9个文件。clean保持无测试/历史的产品范围，209个共有生产文件与dev一致，4个构建文件保留分支区别。配置/模型/日志不改。
- clean原生Release及React构建通过；DEV夹具链接clean生产库：Base449/449、开火14/14。独立49979807/104395489、1%/3%、2/20秒共256配对场景/512世界/5,632,000tick，所有CSV数值与dev一致。
- 81桌面测试、隔离桌面WebView2、隐藏真实窗口启动/真实模型初始化/IPC/热更Applied/正常停止通过。临时配置关闭设备输出和震动，不影响用户配置。
- 失败记录保留：受限环境WebView2初始化失败，正常权限重跑通过；夹具混用dev与clean头文件，改为构建目录单独helper并统一生产include后通过；首次Base缺exe旁SDL2导致7项失败，补依赖重跑449全过。均未更改生产算法。
- 用户dev程序运行中，本轮不停止/覆盖其exe；clean最终记录提交后重编译runtime并检查内嵌版本。DEV整理相关历史决策/报告/夹具，不提交output、runs、二进制或个人数据。
- SyncSet sync-20261019-002：accept_draft；用户授权同步，更新两端交接、本文及相关决策/报告。原clean交接归档archive/clean-handoff-20261019-before-sync.md；保留全部未解决问题。长session-log建议另行归档，无平台记忆/外部消息/秘密。

最终核对：clean HEAD60f0e49；Release内嵌runtime.provenance.build_commit与完整HEAD一致，工作区干净。首个版本检查误用了不存在的git_commit字段，改按实际build_commit字段读取后核对通过；程序无改动。DEV运行程序保持原状态。

## 2026-10-19 — dev ADS持续协作与高速跟随候选

- 用户授权在dev修复，保留原权限/胸部/最低追赶/逐轴手动/32/40ms，不增权、不延迟交接、不取更大输出，暂不合clean，更新上下文。用户补充目标移动和自己左右走位时都有拖住准星的体感。
- dev基线998275a；生产工作区修复ADS遗漏有效维持速度、carried手动缺少可行工作入口、物理拟合误把已知强手动当未知扰动。原ADS位置/最低追赶/刹车策略保留；未知开火扰动继续禁止标定。未改变个人配置、权限或阶段交接条件。
- 生产中心恒速反例先红后绿；旧小输出夹具改为显式报告零实际运动，不放宽断言。Base452/452、CTest51/51，dev Release编译通过，未启动设备输出。
- 实录20261019T124949Z_27452_1两窗32样本：前dev6496f84与修复前998275a都重现横向输出，新26样本接纳可行手动贡献。这是局部仲裁重放，不是完整实机反事实。重构本身对上一轮96同参场景/短轨迹无变化，不能把旧职责问题说成重构新增。
- 首版补维持速度出现强手动长时摆荡：因manual>=.35阻断物理标定，真实R1524而使用初值900。曾试改ADS速度反馈分支，未解决且破坏刹车测试，已撤回；最终修复已知手动/未知扰动分类，保留原拟合门槛和旧局部估计器规则。
- 最终独立49980167/104396113，每版本192场景、2/20秒、2,112,000tick，三版本6,336,000tick。24高速项全改善，后段20.9465→.1953px；72普通跟随9.1931→1.1423；静止.1961→.1968；左右走位3.4950→3.4761，改善有限。历史代码独立重建及去设备profile复跑576行一致。
- 不标记全面验收：开火24项15好/8差/1平，最差104396113 case37长时4.36903→8.01649px，具体BodyLock/压枪根因尚待隔离。固定偏置/反向压力96项54好/40差/2平，最坏case47短时28.418→600.899px；目标变向但固定手动继续，正常早交接后原BodyLock carried保护可带离目标。不能压手动或延迟交接掩盖，用户未接受这些差异。
- 32/40、胸部、退出/透传、cue无开火、单阶段断言均通过。首轮profile缺tracker时用了50ms默认，引发时效断言；夹具显式固定40ms后复验，未改生产/个人配置。仿真缺真实量化/动画/视觉错框，走位为屏幕外扰、开火为恒定外扰，不等于实机验收。
- 报告docs/project/ADS_COOPERATION_20261019.md，夹具tests/ads_cooperation_20261019/，产物runs/ads-cooperation-20261019/。修改未提交/推送，clean仍60f0e49且tracked干净，未同步。
- SyncSet sync-20261019-003：accept_draft；沿用明确更新授权。旧交接归档archive/handoff-20261019-before-ads-cooperation.md；更新handoff、追加本文、创建DEC-2026-10-19-002（实现范围已授权，效果待验收）。无subagent/平台记忆/秘密/外部消息；长session-log保留，建议后续单独归档。

补充核实：runtime_app/live_control_policy.h的live_control_config在main、runtime loop及热更新入口将源时效封顶40ms。上述50ms只涉及直接加载profile、绕过实机策略的首轮离线夹具，不是实机边界放宽；本轮夹具已对齐40ms，实机策略未改。

## 2026-10-20 — person OR cue 与同帧身体参考，dev 待实机反馈

- 用户先要求 cue/person 独立检测离线实验，随后明确 cue 主导索敌、死敌骷髅也有效，并推进 dev 试用。新录像反馈后修正为 OR、新建/关联目标时记录两者位置，明确“持续可靠的 cue 可以继续跟踪”，允许超过原 180 ms 人体几何期限。用户现在去试用并要求同步上下文；尚未接受实机效果。
- 较早 00-25-46 录像为 dev（193.325 秒），较晚 00-29-16 为 clean（129.775 秒）；问题时间由“两分三十”纠正为“两分后”。上一版没有降低 person 模型/胸部权重；可复现问题是 cue 必需门槛阻断人体，以及人体漏检后参考过期。全部 ADS 手感退步的原因未证明，dev 会话无控制遥测且有此前 ADS 修改。
- dev 手柄入口改为可信 person 独立取得/维持目标；同帧 person+唯一关联 cue 记录身体、胸部/瞄准区域、cue 与 generation。当前 cue 平移参考，不递归积分，不学习弱框；强人体返回后校正。未配对 cue 不猜胸部；缺 cue/歧义当帧停 cue 输出，50 ms 匹配记忆过期、换目标/reset 清参考。cue aim-only 和下游 32/40 ms、手动退出/逐轴权限/透传保持；个人配置/模型和已有 ADS 算法未改。
- 同输入原生重放：clean 122.20–122.60 秒 48 帧中 35 帧无人框，旧 person 与上版 cue 均 0 帧有目标，新 OR 47 帧。dev 前 60 秒 7200 帧输出 2426/1317/2518，clean 尾段 2372 帧输出 1281/715/1551（旧 person/上版 cue/新 OR）。新方案仍少覆盖旧方案 186/53 帧，新增 278/323 帧；同人体框的胸部差异为 0。以上是可用输出计数，不是准确率或实机闭环改善。
- clean 遥测支持人体丢失、短 cue_hold 后停权；UTC 视频映射经框序列校正约 -.89 秒，非精确同步。开火看 final_fire_button（RB），不能以 right trigger 为零当作未开火。此前 ADS 开火走位/固定偏置退步仍保留，未因本轮 Vision 回归通过而关闭。
- dev 全部 Release 构建完成；最终 CTest 51/51（Vision 58/58，完整链 50/50）；cue 身份随机 168960 tick，同帧参考 4 种子 2/20 秒共 4400 帧，完整链 800 ms cue 延续及退出通过。首轮两项旧 cue 首帧建目标断言改为沿用原 person 多目标确认流程，随后通过；旧 LastTestsFailed.log 不代表最终结果。
- dev 基线998275a，改动未提交/推送；clean 60f0e49 tracked 干净，未同步。运行日志 person_or_cue=1 cue_body_reference=1；用户重启助手加载新 exe。颜色/枪口误识别、错误关联、参考随姿态/尺度变化失准仍待实机验证。
- [报告](../docs/project/CUE_PERSON_OR_20261020.md)、[复跑说明](../tests/cue_identity_offline_20261019/README.md)、产物 runs/cue-review-20261020/。旧 cue 工具冻结 cue-owned-before.exe，当前 exe 不可冒充旧基线；旧 cue 必需报告已标记历史。
- SyncSet sync-20261020-001：accept_draft，用户明确授权；更新 handoff、追加本文、新建 accepted 方案决策 DEC-2026-10-20-001，并仅对旧 DEC-2026-08-11-002 的 dev cue 180 ms 条款标注部分取代。[更新前交接原样归档](archive/handoff-20261020-before-person-cue-or.md)，保留 ADS 未解决证据。无 subagent brief、平台记忆、外部写入或秘密；session-log 历史保留，长日志建议后续独立压缩。下一步等待用户实机反馈。

## 2026-10-20 — 用户接受当前迭代，提交并同步 clean

- 用户明确“没什么问题，允许提交。同步到clean”，同步范围为当前 dev 的 ADS 修复及 person OR cue 身体参考。dev a93dbaa / 642dc26，clean 生产同步 91b116a；没有新增算法/权限/时效修改。未推送远端。
- clean Release 构建完成；clean 库 Base 462/462、开火 14/14。独立种子49980167/104396113，192个2/20秒场景、2,112,000 tick，不变量通过且所有统计字段与dev verified-validation/after一致。212个共有文件一致，4个产品/测试构建差异保留。产物 runs/clean-incident-fix-20261016/suite-sync-20261020/。
- 当前 dev 运行未停止，没有自动启动 clean 设备输出。个人配置、模型、历史 output 保留。上下文最终提交后重编译 clean runtime 使内嵌版本对应最终 HEAD。
- 保留旧 ADS 开火走位/固定偏置压力反例，以及 cue 颜色/错关联/姿态变化风险；用户接受当前迭代不等于这些现象已有修复证据。原 CTest 51/51、Vision 58/58、完整链50/50和像素仿真证据继续有效。
- SyncSet sync-20261020-002：accept_draft，沿用明确上下文更新授权；归档两边旧handoff，更新当前handoff、两项决策状态和报告状态；无subagent、平台记忆、外部写入或秘密。session-log较长，建议后续独立归档，现保留历史。

同步验证补充：本聊天用户原话“提升很大，允许提交，同步到clean”。clean React构建、桌面81项、隔离WebView2和隐藏真实GUI模型初始化/IPC/热更新Applied/正常停止通过，临时配置关闭输出/震动。clean Base462/462、开火14/14；独立种子两组 cases.csv 和 trace.csv 四份文件与 dev final-validation/after 完全一致。产物 runs/person-cue-sync-20261020/，详细报告 docs/project/PERSON_CUE_CLEAN_SYNC_20261020.md。180个共有native文件相同，另外4个是既有构建职责差异；该计数只含native，与上文更广的共有文件统计口径不同。

## 2026-10-23 — cue运动参考/弱框修复提交并同步clean

- 用户明确授权提交、push、同步clean；dev实现3e2ab8d与clean生产9aad8f8已推送。包含前五项跟踪修复及本次两项根因修复，13生产文件经临时分支验证后快进合回，测试/轨迹/实验报告留dev，个人资产保持。
- clean Base473项、开火14项通过（7项初始SDL测试依赖缺失，补齐后所属套件67/67）；独立128个短长场景1,408,000tick通过；两片段665帧Vision、固定录像控制、近似闭环CSV均与dev一致。桌面81项、隔离WebView2、关闭输出的隐藏GUI初始化/IPC/热更新/停止通过。dev原完整CTest51/51。
- 发布授权不是实机验收；固定录像另一时刻下拉峰值增大、近似闭环第一段平均误差退步及旧ADS压力反例仍保留。[完整同步记录](../docs/project/DOWNPULL_CLEAN_SYNC_20261023.md)。下一步用户重启clean试用，不应为掩盖残留改变手动权限、压枪量或全局增益。
- SyncSet sync-20261023-001，沿用上下文维护授权，accept_draft；更新两边handoff，原文归档到archive/handoff-20261023-before-motion-sync.md与archive/clean-handoff-20261023-before-motion-sync.md，追加本文。没有新决策、平台记忆、外部应用写入或秘密。长会话日志保留，建议后续独立归档压缩。

## 2026-10-23 — cue检测等价提速，仅dev

- 用户要求保持频率/跟踪效果，探索减少像素搜索，并用三段视频验证。实现必要颜色条件整数预筛选及每4行种子、全分辨率连通区域展开，按最早像素恢复原候选顺序。未修改selector/controller规则，未提交/push，clean9aad8f8保持。
- 39,435帧、116,885个cue及最终selector输出全部一致；cue平均耗时降低76.5%–78.8%（约4.1→0.9ms）。全色域两格式、4800随机/构造图9095cue等价；专项小标记相位回归及最终CTest51/51通过，dev Release已构建。报告docs/project/CUE_DETECTION_OPTIMIZATION_20261023.md，产物runs/cue-opt-20261023/。
- 阶段提速不等于实机FPS已恢复，也不解决既有识别/下拉问题；等待用户重启dev试用。SyncSet sync-20261023-002已审阅并沿用授权，归档优化前handoff、更新当前handoff和本文，无新增决策/外部记忆/秘密。

## 2026-10-23 — 保留第一版，进一步优化cue行段搜索

- 用户授权验证通过后保留版本并探索更贪心方案。第一版保存为本地f4b9cbe，未push；第二版同色行段展开、超大区域形状存储裁剪及整数内部颜色分类已构建到dev，未提交，clean9aad8f8保持干净。
- 第二版对第一版完整39,435帧/116,885cue及selector输出全部一致；cue平均再降11.4%–16.9%，P95显著改善，但中位数增加约0.02–0.05ms。全RGB两格式、4800随机/构造图等价及CTest51/51通过。每4行再每2列采样漏5像素圆环，负对照已证实并排除。
- 报告docs/project/CUE_GREEDY_EXPLORATION_20261023.md，产物runs/cue-greedy-20261023/；离线阶段提速仍不代表实机FPS恢复。SyncSet sync-20261023-003已审阅，更新dev handoff及本文，上版handoff由f4b9cbe保留；无新增决策、clean写入、平台记忆或秘密。

## 2026-10-23 — 直接跳过无关区域的离线探索

- 用户明确此前更像计算优化，期望忽略整片区域，例如底部。完成固定底部12.5/25/37.5/43.75%与按现有关联/续跟范围跳搜两组完整三录像实验；仅新增工具/报告，未改助手生产源码/二进制，clean保持。
- 底部12.5%输出一致、约省10%；25%档相对基线少目标22帧，抽查含疑似枪身/手部及倒下角色，不当作真实敌人漏检或准确率结论。关联/活动cue/命中标记区域剪枝39,435帧selector零差异，cue均值再降88.95%–91.15%，4800构造图20,350必需cue均保留。该方案需随消费者几何规则更新，无person无身体参考的陌生cue冷启动不在当前语义内。
- 报告docs/project/CUE_REGION_PRUNING_20261023.md，产物runs/cue-region-20261023/及runs/cue-relevance-20261023/。推荐候选未获用户实机接受、未移植生产；不宣称修复原误识别或提高游戏FPS。SyncSet sync-20261023-004已审阅并沿用上下文授权，仅更新handoff和本文，无新决策/外部记忆/秘密，长历史建议以后单独归档。

## 2026-10-23 — 区域跳搜接入、push并同步clean

- 用户授权先push再同步clean；dev实现1efe8f7先推送，clean从9aad8f8建临时分支，验证后提交5b7a693并快进合回codex/runtime-clean、push。同步四个生产文件及规则/交接，测试和研究留dev；没有固定底部屏蔽或降频。
- 生产API显式传搜索区域，关联与搜索共用几何，身份匹配和范围共用42像素常量，detector维护最大形状及完整命中标记范围；复用缓冲，无消费者跳过搜索。dev CTest51/51、4800构造图及39,435帧完整输出等价；selector均值约0.74–0.78→0.13–0.15ms，不等于游戏FPS。
- clean Release/React、Base477/477、开火14/14、4800构造图与三录像39,435帧全部通过。桌面81项、隔离WebView2、关闭输出的隐藏真实GUI初始化/IPC/热更新/停止通过。套件首次并行构建未完成，单进程重跑成功；没有改代码掩盖。
- 用户要求项目改动先考虑性能，主动说明开销、实测及替代方案，已写入两边AGENTS.md。发布授权不等于所有实机缺陷验收；原误识别/下拉及ADS压力限制保持。产物runs/cue-region-sync-20261023/，报告docs/project/CUE_REGION_CLEAN_SYNC_20261023.md。
- SyncSet sync-20261023-005已审阅，归档两边旧交接、更新当前handoff及本文；无外部记忆、秘密或新增subagent。个人资产及现有会话保持。dev交接收尾另行提交，最终提交后重构建两边runtime以刷新内嵌版本。

## 2026-10-23 — clean腰射甩枪日志分析

- 用户要求分析今日大日志并思考近身滑铲后甩枪过冲优化。扫描三场5.055GiB，原474,666条controller去重后458,520条，历史事件补写导致16,146重复，除drain tick外无冲突；保存八个原始窗口约17.5MB、两图及复算脚本。
- 16:20:00同目标1664/cue持续/腰射开火，13.935ms最终+.302→-.550，而AI提议基本-.55。重建既定15%–30%权限混合误差<1.7e-6，四条独立delivery一致；此混合在AI平滑之后。随后ADS倍率0.7→1也在平滑后，4.518ms最终-.548→-.780。已定位两处输出变化机制，未证明整段游戏过冲或用户所指滑铲场景的唯一根因。
- 建议在原权限/透传边界内研究最终AI接管连续性与倍率动态约束，勿改全局灵敏度或加整杆低通；跨腰射/ADS共享镜头响应校准仅列待验证。报告docs/project/HIPFIRE_FLICK_LOG_ANALYSIS_20261023.md，工具tests/hipfire_flick_20261023/，本地产物runs/hipfire-flick-20261023/；未改生产、未提交/push。
- SyncSet sync-20261023-006沿用上下文维护授权，reviewer=accept_draft：仅dev handoff更新和本文简短追加；无新决策/brief/外部写入/秘密，推测标为待验证；长会话历史保留，建议独立归档。四点算式/交付及倍率复算通过，不是全链路重放或闭环验收。

## 2026-10-23 — 腰射接管与ADS倍率动态优化，dev

- 用户授权先dev实施两处、日志拟真与性能验证。新增AI接管份额动态约束，保留原仲裁/即时手动收回；canonical腰射倍率在平滑前应用。三生产文件，未改个人Profile、Vision或clean，未提交/push。
- 八段1358样本固定fixture、32原生轨迹条件获取/覆盖一致；主案例接管1ms最大步长减少36.3%（.121991→.077648），同输出晚2ms；原生ADS旧.300失败、新.064通过。双种子192个短长场景、每版211.2万tick不变量通过；最终Release全构建、CTest51/51、Base480/480。
- 压力条件非零代价明确保留：日志模型两窗口均值+1.38–1.47px，随机最差+1.258px；无手动跟踪基本一致。三轮controller计算旧2.13–2.39μs、新1.96–2.12μs，未测出新增开销，不代表游戏FPS。报告docs/project/HIPFIRE_HANDOFF_DEV_FIX_20261023.md，产物runs/hipfire-flick-20261023/；等待用户实机试用。
- SyncSet sync-20261023-007沿用维护授权，reviewer=accept_draft：dev handoff与本文简短追加，旧分析标后续链接；无新增决策/brief/外部记忆/秘密，已知局限不升级为用户验收；长历史仍建议以后独立归档。

## 2026-10-23 — Off 状态被动目标减速，dev 实验

- 用户明确授权未触发AI时经过敌人减速、离开恢复，重点保护大转身/换目标并检查ADS。最大8%，45%–75%推杆淡出，逐轴朝内才减速；ADS/开火/Application不进入。复用可靠selector身体与当前cue/所选person，不加检测/锁/分配，发送前≤32ms撤权。AGENTS记录Off透传局部例外；参数为实现选择，未记为用户调参偏好。
- 8日志×5状态×4相机条件共160场景，持续ADS/95%转身完全一致，获取/覆盖无变化。原状态均值−.079～+.015px；先减速后激活历史输出差异最大.001760。强制Off最差+4.465px，保留此局限。27定点刹停，40%推杆9条件最终偏差都改善；12%导致低响应提前停偏多，最终降8%。两独立种子128个2/20秒场景、每版1,408,128tick通过，随机Off/循环状态最差均值分别+3.3585/+0.9445px。
- Release成功，CTest51/51、Base482/482含40,000边界检查及真实输出过期撤权。三轮控制均值旧1.70–2.11μs、新1.63–2.13μs，无超噪声开销证据；频率未改。dev未提交/push，clean未改。报告docs/project/PASSIVE_AIM_FRICTION_DEV_20261023.md、工具tests/passive_friction_20261023/、产物runs/passive-friction-20261023/。
- SyncSet sync-20261023-008沿用上下文维护授权，reviewer=accept_draft；更新handoff并追加本文，无新正式decision/brief、外部记忆或秘密。模拟不含真实Vision随视角再检测和人的反应，不是实机验收；历史较长，建议独立压缩归档，本次未重写。

## 2026-10-23 — 用户要求峰值提高到50%

- 用户实机反馈8%没有感觉，授权调50%再逐步衰减试试。仅改强度，沿用位置与45%–75%推杆渐弱，未加时间计时器；ADS/开火/Application与大转身边界保持。峰值.4→.2的真实原生测试通过。
- 160日志组合、27定点和两种子128短长场景通过，持续ADS/大转身输出一致、获取覆盖不变，CTest51/51、Base482/482。全程Off最差均值+21.298px，定点低响应提前14.179px停住，保留强版本供手感试验；均值旧1.96–2.16μs、新2.01–2.09μs。产物runs/passive-friction-50-20261023/，8%二进制保留。
- 初次完整构建因运行中dev锁EXE失败，先构建独立候选并完成验证；用户明确同意停止dev并替换。普通权限停止被Windows拒绝，提升权限仅停止已核对dev路径PID41088，成功覆盖正常EXE。随后检测到正常路径新dev进程PID34404于18:22:14启动，非本次主动启动；未提交/push，clean未改。
- SyncSet sync-20261023-009沿用维护授权，reviewer=accept_draft：handoff/本文/报告更新，AGENTS记录用户指定50%试验。无外部记忆/秘密/brief；强度授权不记作效果验收，长历史压缩仍延期。

## 2026-10-23 — 50%无感觉的实机根因：闲时权限冲突

- 用户提供18:23录像并要求检查操作日志。会话20261023T102306Z_41560_1的2801去重controller样本只有3条Y减速、没有X减速。实际VisionService在Idle/DetectionOnly清AI权限，而被动减速错误地要求该权限；此前模拟闲时保留权限，绕过真实边界。置信度最初仅为怀疑，本轮未改。
- 仅删除被动减速对aim_authority的依赖，保持50%、可靠身份/几何/时效/手动状态条件，服务继续清AI/fire权限。新增真实服务→交付→适配→controller回归，修复前失败、之后通过，含person/cue_hold/ADS/过期；纠正旧模拟闲时权限。180个可重建direct Off样本按真实闲时契约旧0、新47条触发，强推杆15条一致；部分证据回放不是游戏闭环。
- 正常dev Release成功，CTest51/51、Base483/483；160日志组合/27定点/双种子128短长场景通过。持续ADS/95%转身一致、获取覆盖不变，50%压力误差及先减速后激活的历史影响保留。控制均值旧1.259–1.292μs、新1.259–1.273μs，未增加频率/同步/分配。
- 报告docs/project/PASSIVE_FRICTION_IDLE_AUTHORITY_FIX_20261023.md；工具及180条固定fixture在tests/passive_friction_live_20261023/，产物runs/passive-friction-live-20261023/。仅dev，未提交/push，clean未改；结束检查无runtime运行，未主动启动输出。用户尚未验收修复后手感。
- SyncSet sync-20261023-010沿用上下文维护授权，reviewer=accept_draft，更新handoff并追加本文、纠正旧报告推断；无新正式decision/brief、外部写入或秘密。长历史建议独立归档压缩，本次保留。

## 2026-10-23 — 用户撤回被动目标减速

- 用户明确要求rollback整个功能：反馈没生效，实际需要高速转镜头时减速，边界和测试工作较大，暂缓。已移除被动减速生产入口/成员状态/交付期限特例/专用回归，并恢复Off原始透传断言；此前腰射接管连续性、ADS倍率修复及其回归保留。AGENTS撤销试验例外并记录用户暂缓要求。
- 专用头文件和两套实验工具归档runs/passive-friction-rollback-20261023/archived-experiment/，原日志/数值产物保留，两份报告标为历史已撤回。只回退本功能，未动配置、模型或其他用户数据；没有新增检测或每帧计算。
- 沿用用户此前停止dev并替换的授权，按完整EXE路径停止dev PID42072，完整Release构建成功，正常启动路径已更新；未主动启动输出。CTest51/51、Base480/480通过，包含恢复的手动透传场景和保留的ADS回归。构建/测试日志在runs/passive-friction-rollback-20261023/。
- 未提交/push，clean无跟踪文件改动。SyncSet sync-20261023-011沿用维护授权，reviewer=accept_draft：handoff和本文更新，无新brief/外部记忆/未确认推断；历史归档压缩另行处理。若未来重启探索需用户新请求，并覆盖高速转镜头边界，不能把旧拟真作为实机验收。

## 2026-10-23 — 小菱形验证与自动标记开关

- 用户提供20:17剪辑，最终明确范围为适配敌人小菱形、空心双菱形由自动标记产生不做专门适配，新增开关自行关闭绕开。友军确认标准#00FF00，自己紫色，不修改友军颜色。
- 当前native离线1945帧确认小菱形已通过黄色与紧凑形状规则，无需放宽阈值。保存两张原像素24×24样本并新增RGB/BGRA/种子相位/区域搜索和关联续跟回归；关联部分显式关闭友军过滤隔离背景问题。Vision69/69及自动标记套件通过。帧969自动标记内层干扰关联；帧120/864小cue检出但绿色背景触发friendly_color，后者未修复，不能声称全链路无漏检。
- 桌面目标与识别新增“自动标记敌人”，复用gamepad.enemy_mark.enabled，保留原Profile值，默认true、重启生效；没有热更新扩围或自动改用户配置。桌面81项及临时Profile开关往返/原生解析校验通过。没有新增Vision成本或算法修改，不需替换runtime/重打包React；重开助手窗口可见。
- docs/project/DIAMOND_CUE_AND_MARK_SWITCH_20261023.md记录范围和证据；runs/cue-appearance-20261023/保存回放、截图与验证。仅dev，未提交/push，clean未改，被动减速仍撤回。SyncSet012沿用维护授权，reviewer=accept_draft，无外部记忆/brief/秘密；已知限制不记为实机验收，历史压缩另行处理。

## 2026-10-23 — 22:52近身错身录像与敌我配色调查

- 当前native重放2038帧，排除用户指明网络异常的第二人1.4–4.1秒。用户确认4.75秒近身角色是大转向索敌场景。同身份人体框顶扩张146px、框底仅变2.67px，瞄点上跳116.6px；后续7.42–7.51秒直接person与旧cue身体参考交替，跳57–59px。分析定位observed框的身份可信度不能代表身体尺寸可信度，现有弱框保护及cue参考重写不能覆盖此例；尚未修生产。
- BEST PLAY不是原始实时捕获，没有对应原始手柄遥测。六窗口四种子288场景、316.8万tick数值不变量通过；仅纠正3帧身体高度的诊断对照，在假设+0.95横向转身时约4.78秒Y输出0.640468→0.398313，不能当作实战输出重建或补丁验收。工具补齐motion_cue序列化与模拟平移，实际生产路径未改。
- 用户考虑敌我一起换色。当前黄/红敌人、绿友军规则不能直接支持新HEX；本段中心图抽样黄色1.257%、青2像素、洋红0像素，非误检率。建议候选敌人#FF00FF、友军#00FFFF、自身可选白色，未被用户选定或授权实施。换色减轻背景干扰，不能修人体几何突变。
- 详细报告docs/project/NEAR_PASS_VIDEO_DIAGNOSTIC_20261023.md，证据runs/video-225240-20261023/。仅分析与离线工具改动，无生产性能新增成本，无个人配置/clean更改，无提交。SyncSet013沿用维护授权，reviewer=accept_draft，无正式decision/brief/外部记忆/秘密，推断与用户确认分开；建议旧历史独立归档。

## 2026-10-24 — 洋红/青色配色模块与 dev 交付

- 用户确认敌人FF00FF、友军00FFFF，要求先dev、重视性能、用现有素材验证，并追加模块化/配置化。实现pipeline_contract/marker_palette.h，HEX在加载时编译，独立cue/人物颜色分类/模板采样及续跟共用；runtime.vision.enemy_marker_color/friendly_marker_color接入Profile、原生有效配置输出和桌面目标与识别。默认新配色，用户旧Profile缺字段仍可用；重启生效，不扩展热更新。启动前拒绝非法HEX、过暗/无彩色、敌我色相范围重叠。
- 初版通用色相路径有额外开销，最终加载时为洋红/青色选择整数快速判定；其他HEX保留定点通用路径。无新增扫描/锁/逐帧解析，原稀疏种子与语义搜索区域、检测频率保持。没有改控制算法/人体几何规则。
- 两段现有视频3983帧，旧代码与新生产库交错计时，三轮完整序列：菱形selector均值0.1347–0.1398→0.1314–0.1356ms，近身0.1903–0.1960→0.1825–0.1863ms。独立全图cue菱形约多0.03ms，生产区域搜索总体未测出回退；不是实机FPS。旧录像用原person框和明确的合成掩码换色，不冒充新配色实机数据或重新神经网络推理。
- 两处已知绿色树叶干扰帧120/864，只改真实菱形像素、保留背景：洋红可关联person并续跟，青色正确友军拒绝。全片对照仍有978帧青色范围背景触发友军规则，不能声称换色消除所有背景误判。人体框突变/自动标记形状限制仍未改。
- 全RGB16777216色与独立浮点参考吻合；自定义颜色/红色跨零点/重启边界/旧身份失效回归通过。Release全构建、CTest51/51、Base483/483（Vision71）、桌面82/82通过。当前Profile只读dump确认默认#FF00FF/#00FFFF，未改用户配置。正常dev EXE已更新，未主动开启输出，未提交push，clean未改。报告docs/project/MARKER_PALETTE_DEV_20261024.md，工具tests/palette_20261023/，产物runs/palette-20261023/。
- SyncSet014沿用上下文维护授权，reviewer=accept_draft；用户已确认颜色及实施范围，测试结论/局限单独记录，无外部记忆/正式decision/brief/秘密。旧长历史建议独立归档。

## 2026-10-24 — 配色与腰射接管版本发布到 clean

- 用户授权先push再同步clean；dev实现84fc8b8已先推送，clean从5b7a693建立临时分支。同步15个生产文件及clean自己的规则/使用说明/交接，保留构建裁剪；包含新配色模块、HEX配置、自动标记开关及此前保留的两处腰射/ADS修复，Off被动减速未恢复。
- clean Release/React构建成功；DEV夹具链接clean生产库Base483/483、开火14/14，桌面82/82、隔离WebView2和真实关闭输出的模型初始化/IPC热更新/停止通过。首次7个SDL测试因临时目录缺DLL失败，补齐依赖后完整通过，未改生产代码。
- 两录像3983帧合成换色对照全部行为字段与dev一致；15文件逐字节一致、180原有共有native文件一致、4处构建职责差异保留。测试/研究留dev，无个人配置/模型/曲线/素材覆盖，没有停止用户会话。
- 报告docs/project/PALETTE_CLEAN_SYNC_20261024.md，产物runs/palette-clean-sync-20261024/。最终提交/远端状态以Git为准；阶段耗时/合成换色不代表实机验收，已知青色背景友军误判和人体框几何跳变保留。
- SyncSet015沿用维护及发布授权，reviewer=accept_draft；dev/clean旧交接原文归档dev .agent-context/archive/*palette*20261024.md，交接页精简为当前状态。无新decision/brief/外部记忆/秘密；长会话历史另行压缩。


## 2026-10-25 — 大机瞄遮挡导致 cue 身体偏移逐步塌缩

- 用户提供03:00录像裁剪并报告静止目标准星逐渐拉向cue。原视频2479帧、120fps；当前Profile640×512、目标高度0.2、洋红/青色只读核对。原生推理复现：框高87.33→44.33→39px但框顶距cue约27px，高置信0.69–0.81仍被observed接纳；另有框顶扩展到cue上方背景，错误偏移随后被cue_hold继承。根因是person身份可信度被当作完整身体几何可信度。
- dev在提交同一可靠cue的person之前验证标定宽高比及cue到框顶间距；不可靠几何复用既有aim-only cue_hold，禁止反复重训参考比例。独立恢复的更完整person可清除已被否定的旧残框参考，独立收缩框不能清除完整参考。没有控制器调参、新扫描、同步锁、逐帧分配或降频。
- 新片约10.17s瞄点距cue 4.33→43.70px、14.07s 4.93→44.47px；235帧保护。原始像素/模型推理与固定检测三轮回放通过，旧22:52近身2038帧显式合成换色补测53帧保护；两片目标存在/身份序列均无变化。旧片570帧跨cue关联/117px跳变仍未修，不宣称修复全部几何问题。
- 录制尺寸回归在旧代码失败；新增四种子短长整体缩放/运动5280tick、渐进收缩、独立恢复/收缩边界、400tick静止Vision→Controller输出测试。Release全构建、Base487/487、CTest51/51通过。selector三轮均值旧0.0953–0.0982ms、新0.0867–0.0888ms；P95旧0.2329–0.2379、新0.2301–0.2345ms。阶段计时不是实机FPS，固定录像不是闭环输出复原。
- 正常dev EXE已更新，未启动硬件输出，未提交/push，clean工作区未改。报告docs/project/IRONSIGHT_CUE_EXTENT_20261025.md；工具tests/ironsight_cue_20261025/；产物runs/ironsight-cue-drift-20261025/，最终以verified-round1..3/recovered-nearpass/summary-verified.json及verified-base/ctest为准。
- 几何一致性是推断，不是人体关键点或可见性标签。首次就只有残框、显著非等比姿态变化、持续遮挡时的真实尺度改变仍有限制；待用户实机反馈。SyncSet016沿用维护授权，reviewer=accept_draft，更新handoff/追加本文/链接报告，不新增正式decision、brief、外部记忆或秘密；长历史建议独立压缩。

## 2026-10-25 — 新录像全面回放与算法缺陷研究

- 用户睡前要求自行分析NVIDIA/Content及Call of Duty Black Ops 7的新素材。筛出10/24–25八段，原始像素/PTS/120fps/中央640×512，生产GPU Vision共43825帧约365.2秒。当前dev含上次未提交机瞄修复，本轮不改生产算法/Profile/模型/clean，不启动硬件输出。工作区另有GUI改动未触碰。
- 确认新缺陷：v07约181秒框顶缓慢扩入背景，参考cue间距因逐帧覆盖而累计漂移，正常框返回反被拒绝。原生独立探针真实框和cue固定，仅检测框顶每帧上扩1px，瞄点上移29.6px；恢复原框20帧仍cue_hold错误偏移。此前机瞄修复只固定宽高比，未固定间距标定，覆盖不完整，尚未修新问题。
- v01 12.16秒青色友军圆点被ROI裁边，占比1.56%→2.26%跨2%阈值；同一远敌cue可同时配近友军/远敌，成本0.4617/0.2646，选人变换131.67px身份不变。v06换弹枪身及v07雕像/背景模型误检可接管原身份；v07头框未配cue绕过同cue几何保护，跳107.90px。v08 18.73秒边缘膨胀框写入296.5px横向cue偏移，恢复框跳219.84px。方向为参考完整性、cue反向唯一归属、友军标识及独立person接管证据，不退回AND/减弱person/Off被动减速。
- 当前原生Controller+生产adapter跑24组全片开放回放、576组四种子2/20秒近似闭环（12窗口、6输入模式），共7432476个1ms周期，不变量违规0。错误目标可得到正权限；不能把数值通过当选人正确。无对应手柄日志、Vision缺原手动intent、录制屏幕已含镜头运动，简化闭环未重渲染，不能复原实战输出或解释开放回放运动峰值。BEST PLAY/KILLCAM语义、倒地动画、长cue_hold及已知机瞄后段没有冒充新缺陷。
- 单次八片推理均值0.702–0.754ms，含颜色回读同步的selector均值0.210–0.261ms，不是实机FPS或旧CPU-only基准对照。每帧最多5框3cue，可考虑小型成本表/复用颜色扫描，无生产性能改善声明。
- 报告docs/project/NEW_VIDEO_ALGORITHM_STUDY_20261025.md；工具tests/new_video_study_20261025/；已保存12条2882帧约655KB可复用原生轨迹，验证只变帧号/时间起点。完整记录、截图、探针、曲线、计时、controller trace在runs/new-video-study-20261025/。SyncSet017 reviewer=accept_draft，沿用维护授权，更新交接/追加本文；所有新修复方向均未实施/未获实机验收，无新正式decision/brief/外部记忆/秘密，长历史建议独立压缩。

## 2026-10-25 — 新录像缺陷落地 dev 修复

- 用户明确要求“修啊”，本轮直接实现并更新正常dev EXE，未提交/push、同步clean或开启设备输出。当前HEAD e38e8b0含另行GUI提交，本轮未触碰GUI。生产变更集中target_selector.h、target_selector.cpp、target_selector_fusion.cpp及cue_identity_tests.cpp。
- 固定初始cue/身体框标定，消除逐帧间距污染；cue双向唯一归属；友军ROI顶边用紧凑局部组件恢复；同身份无cue残框/背景不能绕过身体完整性；过期身份不再无限保留，仍允许50ms真实person缺口；侧边小框不借大框身份。横向cue支撑同时约束宽高，保留侧身头靠肩膀，拒绝巨大边缘错误偏移。保留OR索敌、可靠cue长期续跟、显式换目标、原手动权限/ADS/controller参数及频率。
- 全8片43825帧原始像素/PTS/生产GPU前后原始检测逐帧相同。友军跳变131.67→1.18px、雕像105.97→1.80、头框107.90→2、背景177.57→1.41。正常身体返回首帧恢复；侧边小物体旧身份被拒，边缘296.5px错误参考不记录。原探针y266→236.4不恢复，修后最低254.8且原框首帧回266。真实边缘缺口32/32、侧身遮挡14/14保留；机瞄偏移44.90/44.47px。
- 中间版本“未配cue相似框清参考”和“横向仅按窄框宽度限制”回退在录像复核抓到并修复，均新增测试；侧身回归明确先失败后通过。最终Base498/498、CTest51/51，Python语法与diff检查通过。最终600组7432476tick数值/权限不变量违规0；合成输入/简化闭环无重渲染，不等于实机验收。
- 三轮固定检测CPU selector均值v01 0.1464–0.1518→0.1303–0.1340ms，v06 0.1991–0.2061→0.1461–0.1508ms，v08 0.1260–0.1314→0.1260–0.1289ms基本持平。新增小量几何比较及至多37×37局部友军扫描，无新全图扫描/GPU回读/锁/降频；计时非实机FPS。28599帧CPU回放行为与最终GPU导出一致。
- 枪身高置信度模型误检仍可独立新建person，不宣称全部解决；没有用拒绝近身大框或AND掩盖。重点减少帧复核包含友军/尸体/枪/背景，但无全片真值。报告docs/project/NEW_VIDEO_DEV_FIX_20261025.md，最终产物runs/new-video-fix-20261025/{final,performance-final,controller-final}/、behavior-final.json；recovered等为中间版本，不当交付证据。工具README已更新，旧fixtures保留修改前观察。
- SyncSet018沿用维护授权，reviewer=accept_draft；更新handoff并追加本文，不新增正式decision/brief/外部记忆或秘密；离线验证不记为用户验收。长历史保留并建议独立压缩。

## 2026-10-25 — HDR 录像与 cue 短暂遮挡恢复

- 用户提供 QQNT 12:19 / 12:20 两片，指出跳跃、滑铲和机瞄遮挡仍影响跟踪，并用截图指出临时遮挡后跟丢。用户确认是直接录制，发灰来自 HDR，授权自行处理。元数据 PQ/BT.2020/Main10；离线线性解码、BT.709/Mobius/SDR，不改原视频或生产颜色门槛。直接当普通 BGRA 解码 cue 为零不是生产检测证据。
- 复现 q1 cue 先真实消失，人体短暂遮挡后标定也被清，cue 回来无完整 person 就接不上；q2 背景假人与敌人合成高框，框顶吞到 cue 上方，被错误当作完整身体恢复反证。修复到 dev：真实 person 后180ms内保留休眠几何，当前唯一 cue 返回才恢复 aim-only；无观测不输出，身份原释放/弱框规则不延长。身体恢复须从 cue 下方接近头部，独立 person 移出旧 cue 仍可接管。
- 中途横向长期固定偏移实验导致旧素材锁住初始偏差，已撤下；配对框任意重标定同样撤下，保留旧正常身体即时接回。没有 controller 调参、Off 减速、降频或新全图扫描。新增局部恢复区域与常数几何比较；正常 dev EXE 更新，无设备输出、提交/push或clean同步，GUI未触碰。
- 最终 Base501/501、CTest51/51、Python语法/diff检查通过。两片10072帧原始模型框/置信度/类别及PTS相同。q1 796–857帧(6.634–7.142s) 0/62→62/62；q2 1596–1639帧(13.301–13.659s) 0/44→44/44，均cue_hold且fire权限为false。全片新增84/52目标帧、无新增丢失；不是准确率。三轮30216对CPU/GPU行为一致。
- 八旧片43825帧无新增丢失，v07恢复10帧，其余七片存在序列不变；v07第21803帧正常身体首帧observed，y165.566666。两新片三轮加八旧片一轮，每版74041帧CPU对照。q1均值0.1856–0.1990→0.1806–0.1927ms，P95 0.4838–0.5051→0.4852–0.4999；q2均值0.2547–0.2660→0.2389–0.2508ms，P95 0.4478–0.4636→0.4448–0.4620。非实机FPS，不宣称每轮均加速。
- 最终390组控制拟真(6开放+384近似闭环，四种子/2与20秒/六输入)4475994个1ms周期，不变量违规0；没有真实手柄轨迹，录像镜头固定、闭环不重渲染。cue不能单独证明姿态/完整胸部，首次残框、长期共同不可见和模型误检仍有局限，不能称全部跳跃滑铲问题已解决。
- 报告 docs/project/CUE_OCCLUSION_RECOVERY_20261025.md，工具 tests/cue_motion_20261025/；最终 runs/cue-motion-20261025/{release-hdr,validation-release,controller-release}/、behavior-release.json。before-hdr为有效基线；before无HDR转换及after/pose/final/stable/delivery-hdr是诊断/中间版本，不当最终证据。
- SyncSet019沿用上下文维护授权，reviewer=accept_draft，更新handoff/追加本文/链接报告，不写用户实机验收，无新正式decision/brief/外部记忆/秘密。长历史继续保留，建议独立压缩。


## 2026-10-26 全部改动分类发布（sync-20261026-020）

用户授权当前所有改动分类、同步clean并push。dev生产提交958f69c（cue标定/身份/遮挡恢复及原生回归）、22f70a7（GUI配置交互、状态与预览重复工作、单次配置读取、首次预览及测试）。研究工具、固定检测夹具、报告归dev；output生成日志、截图、构建与采集数据留本地并加入.gitignore；没有删除资产或覆盖个人Profile。

clean从43f0a92创建codex/all-sync-20261026，11个生产文件与dev一致，前端JS/CSS一致；185个共有native文件中仅4处原有构建职责差异。dev Release/CTest51通过，clean Release/React构建通过；DEV夹具编译并链接clean库Base501/501、Fire14/14，桌面85/85与真实隔离WebView2通过。隐藏窗口关闭输出/震动的真实初始化、GUI保存热更新、正常停止通过。

两段HDR固定检测/原像素回放10072帧，clean与dev最终逐帧目标/身份/瞄点/开火权限/原因一致。当前clean controller+adapter在6组开放回放、4个新的独立种子384组短长近似闭环共4475994tick，不变量违规0。保留已有模拟与录像限制，不写成游戏实机验收。产物runs/all-sync-20261026/；提交/远端以Git为准。

启动与GUI测量见handoff和output/playwright。首次资源、配置加载及几何错误提示/恢复通过，未改检测频率或控制链。构建中MSBuild工作进程写入问题以独立工作进程完成；外部测试夹具补齐SDL2加载路径，全部通过后再发布。SyncSet020沿用上下文维护授权，reviewer=accept_draft。

## 2026-11-03 — 暂停内存方案（sync-20261103-001）

- 用户明确要求记录：现有视觉方案已很强，暂时停止内存读取、透视及 UAV 逆向探索。决定见 decisions/DEC-2026-11-03-001-defer-memory-research.md；没有新请求不自行恢复。
- 本次研究只在线读取公开说明与源码，未运行外挂、加载驱动、读取游戏进程或修改应用。此前策略自动化/模块化话题也已关闭；音频 fusion 提示为独立讨论，本次不实施。
- SyncSet：更新 handoff、追加本条、新建 accepted 决定各一项；无子代理 brief、推断、秘密、外部记忆或待确认项。用户“mark一下”已授权记录，reviewer=accept_draft。历史日志较长，建议后续独立归档；本次不压缩或重写历史。

## 2026-11-19 — 登记 6.2 Astra 性能排查和重构（sync-20261119-001）

用户要求先登记项目级性能排查和重构。已更新 handoff；登记时本地 dev 为 `b95c87c`，工作区有未提交改动。本轮仅核对上下文和 Git 状态，性能测量及重构待启动。

同日补记：按用户要求停在登记。明日额度重置后接续历史算法变化复盘和开工提示词，调查入口已写入 handoff。今天仅初查压缩包目录、历史交接和 Git 提交摘要，具体退化归因待核对。

## 2026-11-19 — 复盘、基线与手动曲线（sync-20261119-002）

基线为 dev 的 096e3f1b。已核对 10 月 31 日整套试用的交付证据，完成当前工作区录像及桌面基线，按用户确认修正临时切回手动时的曲线，另修正关闭设备输出时的轻量摘要。原生 A/B 均通过 52 项 CTest。导出的逐帧记录及模拟行为对照相同。详见 [当前测量](../docs/project/ASTRA_PERFORMANCE_BASELINE_20261119.md)。具体归因边界和实机缺口随报告保留。

## 2026-12-04 — 桌面主题配色与材质

Gemini 更新了桌面主题编辑器。20 个配色预设改用 CSS 渐变绘制；背景材质可跟随配色，也可独立选择纯净柔雾、细颗粒磨砂、斜纹丝绸、细拉丝质感、编织暗纹或微点矩阵。主题设置保存所选材质。卡片、控件和触摸板序列编辑区同步调整了底色、边缘与阴影。

前端生产构建通过，3 项主题持久化测试通过。使用隔离配置在 Edge 中确认 20 种预设产生不同背景，6 种材质均可选择，824 × 600 窗口能保存主题，重开恢复所选材质，取消预览恢复已保存外观。现有 desktop_select_smoke.py 中仍有一项按 WebP 文件名检查预设的旧断言；本次用实际渲染的 CSS 背景验证了配色切换。

## 2026-12-05 — 桌面界面重写与场景试算

从 dev 的 09a67e5a 建立 codex/config-workbench-ui 分支。agy 负责整套桌面界面的设计和前端重写。Codex 完成宿主集成、窗口边缘缩放、场景布局、主题兼容和回归验证。

场景试算在同一张画布展示捕捉窗口、抓取半径、目标和准星，支持拖动、目标巡航、准星移动演示与复位。算法逻辑面板包含当前配置的判定步骤、姿态、高度和精确位置。准星在浏览器内按现有几何试算的摇杆输出和标定速度移动。单独验证横轴输出上限为零时只有纵轴移动。演示沿用 30 FPS 的绘制上限，实机识别帧率仍在运行反馈和底栏显示。

20 套背景配色可搭配液态玻璃、轻结构或经典磨砂。界面通透度可独立调节。在 1360 × 940 和 824 × 600 的 Edge 窗口核对了预览、保存、重开和取消还原。生产构建与 10 组浏览器回归通过，覆盖场景、导航、配置与模型、曲线、主题、控件和参数帮助。检查使用隔离配置，本次没有测量实机游戏帧率。截图在 runs/agy-ui-preview 中。
桌面宿主单独复验通过 118 项测试及 WebView2 五个页面。并行运行浏览器与宿主测试时曾有一次原生配置读取失败，单独复跑没有复现。

## 2026-12-05 — 主题预设一致性复验

agy 将 3 套原有预设与 20 套背景配色接入同一个色板入口，表单控件、菜单和导航从当前配色派生。Codex 逐个点选预设，发现并跟进了旧自定义磨砂与透明度被覆盖的问题。实际点击还复现了色块拦截底部取消按钮，已将滚动限定在操作栏上方。同步修复减少透明度模式下的卡片底色，提升次要文字对比度。

生产构建通过。Edge 在 1360 × 940 和 824 × 600 下验证预览、保存、重开和取消，覆盖 23 个预设、6 种表面纹理和旧自定义字段。导航、材质和选择器流程通过，118 项桌面测试及真实 WebView2 宿主五页检查通过。FPS 验证覆盖呈现，未测实机游戏帧率。运行反馈对照截图在 runs/agy-ui-preview/consistency-after。

## 2026-12-05 — 三种界面材质的区分

液态玻璃去掉了卡片上叠加的白色面光和默认颗粒，反光收至边缘，默认设置的底色不透明度由 60% 降至 28.2%。轻结构卡片平铺并保留背景细节，经典磨砂以细颗粒和更高的不透明度柔化底纹。菜单跟随所选质感。自定义磨砂、透明度、高光可独立调整。

在隔离 Edge 窗口以 1360 × 940、824 × 600 两种尺寸切换默认和鸟居配色，检查目标规则、菜单与 FPS。生产构建、主题选择器与材质回归通过。三种材质的同页对照图保存在 runs/agy-ui-preview/finishes-after。未采集游戏运行帧率。

## 2026-12-05 — 场景试算当前位置与连续调速

准星演示从当前目标和准星坐标开始，可暂停并原位继续；目标巡航独立开关。目标速度支持 1–400 px/s，默认 100 px/s，播放中调节会保留方向。轨迹仍使用原生导出的策略、宿主静态响应试算和浏览器积分，不接手柄输出或原生逐帧控制器。

Edge 中确认原演示位置更新中位间隔为 33.3 ms，且目标越过准星时可能继续等待旧方向样本。绘制上限调整至 60 Hz，并在跨轴换向时及时取样。一次 7.5 秒的隔离巡航复测中，中位间隔为 16.7 ms，开始移动后最大约 50 ms。场景与材质回归覆盖当前目标、暂停续播、非整档速度、姿态、拖动、关闭与窄窗口。没有测量或调整实机跟踪性能。

## 2026-12-05 — 原生画布试算和界面文案

场景试算通过独立 canvas_preview.exe 读取当前配置草稿及其曲线，向原生手柄控制器提供画布中的模拟人物框。控制器输出按标定速度换算为画布准星位移。试算控制频率取配置目标识别帧率的 80%，绘制按 60 Hz，四个显示帧共用一次桥接请求。试算进程不加载手柄驱动，不启动实机识别。隔离测试覆盖 120 FPS 对应 96 Hz、137 FPS 对应 109.6 Hz、草稿曲线生效、关闭辅助、暂停和从当前位置恢复。试算没有模拟游戏的完整镜头响应和画面延迟。

agy 改写行为设置与场景试算字段和问号说明。复审核对了普通与宽矮人物框的瞄点定义、手动摇杆权限、响应时间与字段单位，同步校验提示和界面定位测试。浏览器检查覆盖 71 个字段的帮助定义、45 个实际打开的说明、两种窗口尺寸、配置操作、目标拖动和 125% 显示缩放下的 1:1 画布。已修复边框占用两个显示像素。生产前端构建、119 项桌面测试及真实 WebView2 五页验证通过。

## 2026-12-05 — 场景试算应用当前配置的开镜标定

修复画布按固定 500 px/s 线性积分最终摇杆值的问题。试算现按原生控制器记录的实际输出响应和当前镜头标定计算准星速度，保留原运行控制逻辑、80% 试算频率与仅手柄转译模式。用 BO3 配置的内存副本、右侧 140 px 的静止目标和 160 Hz 控制频率复测：启用辅助后，100 ms 移动 76.55 px，1 s 到达 140 px；两个阶段横向上限设为零时横向位移为零。生产配置未作修改。原生试算程序已重建，桌面桥接和隔离 Edge 实际编辑草稿后的演示均已验证。

## 2026-12-05 — 修正试算目标缺失的敌方标识状态

用已保存的“100%”配置复现跟枪横向推杆固定封顶 35%。画布合成人物只携带人物框，与原生控制器收到的“敌方标识未检查”状态一致。画布现按当前设置生成模拟敌方标识的检查与身份状态，算法详情显示该假设，HUD 标注横纵推杆。真实采集、运行控制策略及用户配置均未修改。固定目标横向偏离 140 px、160 Hz 控制时，按 60 Hz 画布帧测得跟枪峰值从 35.0% 变为 80.6%。桌面桥接回归和隔离 Edge 场景流程通过。

## 2026-12-05 — 场景试算的随机方向巡航

Gemini 增加水平和随机方向两种画布目标巡航。随机模式按当前速度在二维平面移动，间歇转向，在边界折返。单独播放时复用一次二维采样，并行演示准星时使用原生画布的目标运动。已构建前端与原生试算程序。49 项桌面服务测试及隔离 Edge 场景回归通过，包含实际选择方向、移动与暂停、播放中切换到准星演示，以及随机巡航期间的几何请求数量检查。

## 2026-12-05 — 场景试算输出上限读数

BO3 的跟枪轴向上限设为 30%，旧 HUD 显示的是曲线映射后的手柄行程。现主读数展示受配置上限约束的原生辅助请求，算法详情同时展示交付后的镜头响应与推杆行程。准星位移及向量仍依据实际镜头响应。以 BO3 32 Hz、400 px/s 随机巡航验证，辅助请求峰值为 30.0%，手柄行程峰值约 63.8%。镜头响应在部分变向或阶段交接样本中可以短暂高于 30%。Edge 回归验证播放中切换配置会重置画布，下一次播放提交新配置的草稿。50 项服务测试、场景和参数帮助浏览器回归通过。

## 2026-12-05 — 原生控制器平滑后的输出上限

定位与跟枪共用原生控制器。旧代码在求解器中按镜头响应限幅，后续按轴平滑仍可把旧配置或旧阶段的摇杆量带入当前帧。现把平滑状态投影回当前配置的双轴镜头响应上限，在纯 AI 的仲裁输出方向发生变化时再检查。手动摇杆和压枪各自参与合成。HUD 展示实际镜头响应，算法详情保留辅助请求与推杆行程。热更新回归在旧代码上观察到撤销横轴后首帧仍输出 41.8%，修复后归零，手动输入通过。118 项原生行为检查、Edge 场景与参数帮助验证通过。用两组独立种子共生成 48 个限幅回放，并另运行 48 个 BO3 32 Hz、400 px/s 随机巡航，跟枪镜头响应峰值约 30.0%。
