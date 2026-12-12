# 运行过程与状态归属

## 入口与数据

两个 VBS 入口调用 `desktop_app.gui`。手柄助手加载 `index.html`，鼠标助手通过 `--mouse` 加载 `mouse.html`。React 页面共用主题、控件和 WebView2 宿主。各自的导航、设备发现和启动流程由对应入口提供。

| 数据 | 手柄 | 鼠标 |
| --- | --- | --- |
| 已保存配置 | `profiles/library/` | `profiles/mouse/library/` |
| 偏好与保存锁 | `runs/desktop/` | `runs/desktop/mouse/` |
| 历史版本 | `runs/desktop/profile-backups/` | `runs/desktop/mouse/profile-backups/` |
| 已归档配置 | `runs/desktop/deleted-profiles/` | `runs/desktop/mouse/deleted-profiles/` |
| 运行快照 | `runs/desktop/runtime-profiles/` | `runs/desktop/mouse/runtime-profiles/` |

`WorkspaceService` 在初始化时选定 `ProfileRepository`。同名配置各自保存，切换助手不会复制或覆盖配置。`resources/curves/` 存放随源码提供的内置曲线。桌面和原生程序共用 `native/controller_native/editable_parameters.json` 中的参数元数据。

## 从编辑到生效

1. 编辑只改变当前草稿。保存时先校验内容，再在对应目录加锁，核对文件是否已被其他窗口更改。已保存的 JSON 是配置来源。
2. 启动或应用时，根据已保存版本生成 TOML 运行快照。`RuntimeManager` 核对进程 ID、创建时间和可执行文件路径。两端共用运行实例登记，防止重复启动或跨端停止。
3. 手柄版比较当前配置和已生效值。支持热更新的字段经 IPC 送到原生程序。需要更新视觉策略时，先等待对应版本的新观测。`pending` 表示等待，收到匹配请求的 `applied` 回执才确认生效。
4. 鼠标版在启动时读取快照。运行中保存的变更在下次启动鼠标控制时生效。停止操作向对应进程发送正常退出请求。

## 原生处理

原生控制循环独立于 Python。Vision 工作线程负责采集、推理和观测发布。重复读取旧帧不会刷新采集时间。控制线程区分未取得新帧、有效空帧、过期观测和策略版本变化。

- **手柄**通过 SDL 或 XInput 读取设备。每个控制周期按轴解释手动输入，按二维运动合成输出。原始输入零死区透传，手动意图权重在 15% 到 30% 之间平滑变化。相机响应使用配置中的腰射和开镜标定，运动历史以实际交付回执为准。固定压枪单独计算，旧武器识别及轨迹回放未接入。
- **鼠标**单独选择输入设备和标定参数。启动前复核所选设备是否可用。运行进程负责输入转发、退出和设备释放。界面的设备列表和启动状态分别反映枚举结果与运行就绪情况。
- **显示与预览**由独立进程承担。`canvas_preview.exe` 用于场景试算。`fusion_canvas.exe` 读取显示快照，捕获排除检查失败时隐藏。两个进程都不接管实际设备输出。

## 验证范围

改动共享代码时在两个入口分别验证配置保存、重开、历史恢复和跨端隔离。测试与回放数据保留在 dev，执行时加载 clean 的模块和原生库。关闭设备输出的启停和应用检查只能验证程序流程，实际设备交付、画面识别和游戏手感需要另行确认。
