"""WebView2 desktop shell; Python owns files/processes, native owns control/Vision."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import threading

UI_HOST = 'gamepad-assistant.example'
UI_URL = f'https://{UI_HOST}/index.html'
MOUSE_UI_URL = f'https://{UI_HOST}/mouse.html'


def _show_startup_skeleton(window):
    """Paint the first frame even while WebView2 is still opening the page."""
    from System.Drawing import Color, SolidBrush
    from System.Windows.Forms import DockStyle, Panel

    panel = Panel()
    panel.Name = 'startupSkeleton'
    panel.Dock = DockStyle.Fill
    panel.BackColor = Color.FromArgb(17, 21, 27)

    def paint(sender, event):
        scale = panel.DeviceDpi / 96
        width, height = panel.Width / scale, panel.Height / scale
        sidebar = 60 if width <= 980 else 178 if width <= 1150 else 216
        inset = 20 if width <= 1150 else 26
        workspace = min(1460, width - sidebar)
        left = sidebar + (width - sidebar - workspace) / 2 + inset + 2
        usable = workspace - 2 * inset - 15
        right_card = min(400, max(268, usable * .4)) if width > 820 else 0
        left_card = usable - right_card - (14 if right_card else 0)
        right = left + left_card + 14
        graphics = event.Graphics
        graphics.ScaleTransform(scale, scale)

        for color, rectangles in (
            ((22, 27, 34), [(0, 52, sidebar, height - 52),
                            (left, 170, left_card, 198), (right, 170, right_card, 198)]),
            ((33, 37, 42), [(sidebar + 20, 10, 192, 32), (left, 72, 96, 24),
                  (left, 112, min(360, usable), 40), (left + 16, 186, 88, 14),
                  (right + 16, 186, min(88, right_card), 14),
                  *[(left + 16, y, 124, 12) for y in (230, 276, 322)],
                  *[(left + left_card - 108, y - 8, 92, 30) for y in (230, 276, 322)],
                  *[(18 if sidebar == 60 else 24, y, 24 if sidebar == 60 else 112, 14)
                    for y in (76, 108, 140, 172, 204, 236)]]),
        ):
            brush = SolidBrush(Color.FromArgb(*color))
            try:
                for x, y, w, h in rectangles:
                    if w > 0 and h > 0:
                        graphics.FillRectangle(brush, float(x), float(y), float(w), float(h))
            finally:
                brush.Dispose()

    panel.Paint += paint
    window.native.Controls.Add(panel)
    panel.BringToFront()
    return panel


def _style_native_frame(window):
    """Install the integrated caption on the WinForms UI thread before Show."""
    import ctypes
    from ctypes import wintypes
    import logging
    import sys

    if sys.platform != 'win32':
        return
    window.native.ShowIcon = False
    from .window_frame import install
    install(window)
    # Explicit caption/text/border colors are supported from Windows 11.
    if sys.getwindowsversion().build < 22000:
        return
    set_attribute = ctypes.WinDLL('dwmapi').DwmSetWindowAttribute
    set_attribute.argtypes = [wintypes.HWND, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD]
    set_attribute.restype = ctypes.c_long
    hwnd = window.native.Handle.ToInt64()
    # COLORREF uses 0x00BBGGRR. Match the GUI background, text and subtle border.
    for attribute, color in ((35, 0x141414), (36, 0xF2F2F2), (34, 0x2B2B2B)):
        value = wintypes.DWORD(color)
        result = set_attribute(hwnd, attribute, ctypes.byref(value), ctypes.sizeof(value))
        if result < 0:
            logging.getLogger(__name__).warning(
                'Native frame attribute %s was not applied (HRESULT 0x%08X)',
                attribute, result & 0xffffffff)


def launch(root, *, hidden=False, service=None, ready=None, mouse=False):
    import webview
    from .window_frame import FRAME_ASSEMBLY
    url = MOUSE_UI_URL if mouse else UI_URL
    assets = Path(__file__).parent / 'web_ui/dist' / url.rsplit('/', 1)[1]
    if not assets.is_file() or not FRAME_ASSEMBLY.is_file():
        raise RuntimeError('界面资源尚未构建。请运行 scripts/setup_desktop.ps1 后重新打开。')
    state = {'allow_close': False, 'loaded': False}
    initial_bootstrap = None
    initial_geometry = None
    startup_panel = None
    bootstrap_lock = threading.Lock()
    class Bridge:
        def dispatch(self, command, payload=None):
            nonlocal initial_bootstrap, initial_geometry
            if command in ('window_minimize', 'window_toggle_maximize', 'window_resize'):
                from .window_frame import command as frame_command
                return frame_command(window, command, payload)
            if command == 'window_close':
                state['allow_close'] = True
                window.destroy()
                return {'ok': True, 'data': True}
            try:
                if command == 'bootstrap':
                    with bootstrap_lock:
                        if initial_bootstrap is not None:
                            pending, initial_bootstrap = initial_bootstrap, None
                            return pending.result()
                        return service_ready.result().dispatch(command, payload)
                if command == 'geometry':
                    with bootstrap_lock:
                        if initial_geometry is not None:
                            pending, initial_geometry = initial_geometry, None
                            pending.result()
                return service_ready.result().dispatch(command, payload)
            except Exception as error:
                return {'ok': False, 'error': str(error) or type(error).__name__}
    window = webview.create_window('鼠标助手' if mouse else '手柄助手', 'about:blank', js_api=Bridge(), width=1360, height=940,
        min_size=(840,640), background_color='#11151b', hidden=hidden, text_select=True)

    def before_show():
        nonlocal startup_panel
        _style_native_frame(window)
        startup_panel = _show_startup_skeleton(window)

        def route_local_ui(sender, result):
            if not result.IsSuccess:
                return
            from Microsoft.Web.WebView2.Core import CoreWebView2HostResourceAccessKind
            core = sender.CoreWebView2
            core.SetVirtualHostNameToFolderMapping(
                UI_HOST, str(assets.parent), CoreWebView2HostResourceAccessKind.Deny)
            core.Navigate(url)

        # Register the local assets before requesting the app URL. Starting
        # directly at UI_URL can race the mapping on a fresh WebView2 process.
        window.native.webview.CoreWebView2InitializationCompleted += route_local_ui

    def dialogs(mode, name, filters, directory):
        result = window.create_file_dialog(webview.FileDialog.SAVE if mode=='save' else webview.FileDialog.OPEN,
            directory=directory, save_filename=name, file_types=filters)
        return result[0] if result else None

    def prepare_service():
        workspace = service
        if workspace is None:
            from .web_service import WorkspaceService
            workspace = WorkspaceService(root, mouse=mouse)
            if not mouse:
                from .legacy_hidhide_cleanup import cleanup_if_needed
                workspace.upgrade_warning = cleanup_if_needed()
        if workspace.repo.mouse != mouse:
            raise ValueError('启动入口与配置库不匹配。')
        workspace.dialogs = dialogs
        return workspace
    def closing():
        if state['allow_close'] or not state['loaded']: return True
        # FormClosing runs synchronously on the WinForms thread. Edge executes
        # JS on that same thread: waiting for JS here would deadlock closing.
        threading.Thread(target=lambda: window.run_js(
            'if(window.requestDesktopClose){window.requestDesktopClose()}else{window.pywebview.api.dispatch("window_close")}'),
            daemon=True,name='desktop-close-request').start()
        return False
    def loaded():
        if state['loaded'] or str(window.get_current_url()) != url:
            return
        state['loaded'] = True
        from System import Action
        window.native.BeginInvoke(Action(startup_panel.Dispose))
        if ready: threading.Thread(target=lambda: ready(window, service_ready.result()), daemon=True).start()
    def window_state():
        if state['loaded']:
            from System import Action
            from System.Windows.Forms import FormWindowState
            def notify():
                if window.native.IsDisposed:
                    return
                maximized = window.native.WindowState == FormWindowState.Maximized
                window.native.webview.CoreWebView2.ExecuteScriptAsync(
                    'window.dispatchEvent(new CustomEvent("desktop-window-state",'
                    '{detail:{maximized:' + str(maximized).lower() + '}}))')
            window.native.BeginInvoke(Action(notify))
    window.events.maximized += window_state
    window.events.restored += window_state
    window.events.closing += closing
    window.events.loaded += loaded
    window.events.before_show += before_show
    def prepare_geometry(bootstrap):
        result = bootstrap.result()
        if result['ok'] and result['data']['profiles']:
            service_ready.result().prepare_geometry()

    def warm_preview():
        nonlocal initial_geometry
        # Let WebView2 finish creating the window before launching the native
        # geometry descriptor, then overlap it with page loading.
        with bootstrap_lock:
            initial_geometry = executor.submit(prepare_geometry, bootstrap)

    with ThreadPoolExecutor(max_workers=1, thread_name_prefix='desktop-bootstrap') as executor:
        service_ready = executor.submit(prepare_service)
        bootstrap = initial_bootstrap = executor.submit(
            lambda: service_ready.result().dispatch('bootstrap', {'selected_only': True}))
        if not mouse:
            window.events.shown += warm_preview
        try:
            webview.start(gui='edgechromium', private_mode=True)
        finally:
            service_ready.result().close_orbit()
            service_ready.result().close_canvas()
