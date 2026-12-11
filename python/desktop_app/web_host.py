"""WebView2 desktop shell; Python owns files/processes, native owns control/Vision."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import threading

UI_HOST = 'gamepad-assistant.example'
UI_URL = f'https://{UI_HOST}/index.html'


def _show_startup_skeleton(window):
    """Paint the first frame even while WebView2 is still opening the page."""
    from System.Drawing import Color, SolidBrush
    from System.Windows.Forms import DockStyle, Panel

    panel = Panel()
    panel.Name = 'startupSkeleton'
    panel.Dock = DockStyle.Fill
    panel.BackColor = Color.FromArgb(20, 20, 20)

    def paint(sender, event):
        scale = panel.DeviceDpi / 96
        width, height = panel.Width / scale, panel.Height / scale
        sidebar = 60 if width <= 900 else 176 if width <= 1150 else 224
        inset = 28 if width <= 1150 else 36
        left = sidebar + inset
        usable = width - left - inset
        right_card = min(400, max(260, usable * .44)) if width > 720 else 0
        left_card = usable - right_card - (16 if right_card else 0)
        right = left + left_card + 16
        graphics = event.Graphics
        graphics.ScaleTransform(scale, scale)

        for gray, rectangles in (
            (16, [(0, 56, sidebar, height - 56)]),
            (30, [(left, 138, left_card, 199),
                  (right, 138, right_card, 199)]),
            (37, [(sidebar + 24, 10, 184, 36), (left, 78, 100, 24),
                  (left, 110, min(332, usable), 18), (left + 16, 154, 82, 14),
                  (right + 16, 154, min(82, right_card), 14),
                  *[(left + 16, y, 124, 12) for y in (198, 244, 290)],
                  *[(left + left_card - 104, y - 8, 88, 28) for y in (198, 244, 290)],
                  *[(19 if sidebar == 60 else 32, y, 20 if sidebar == 60 else 82, 12)
                    for y in (88, 122, 156, 190)]]),
        ):
            brush = SolidBrush(Color.FromArgb(gray, gray, gray))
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


def launch(root, *, hidden=False, service=None, ready=None):
    import webview
    assets = Path(__file__).parent / 'web_ui/dist/index.html'
    if not assets.is_file():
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
    window = webview.create_window('手柄助手', 'about:blank', js_api=Bridge(), width=1360, height=940,
        min_size=(840,640), background_color='#141414', hidden=hidden, text_select=True)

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
            core.Navigate(UI_URL)

        # Register the local assets before requesting the app URL. Starting
        # directly at UI_URL can race the mapping on a fresh WebView2 process.
        window.native.webview.CoreWebView2InitializationCompleted += route_local_ui

    def dialogs(mode, name, filters):
        result = window.create_file_dialog(webview.FileDialog.SAVE if mode=='save' else webview.FileDialog.OPEN,
            save_filename=name, file_types=filters)
        return result[0] if result else None

    def prepare_service():
        workspace = service
        if workspace is None:
            from .web_service import WorkspaceService
            workspace = WorkspaceService(root)
            from .legacy_hidhide_cleanup import cleanup_if_needed
            workspace.upgrade_warning = cleanup_if_needed()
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
        if state['loaded'] or str(window.get_current_url()) != UI_URL:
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
        window.events.shown += warm_preview
        try:
            webview.start(gui='edgechromium', private_mode=True)
        finally:
            service_ready.result().close_orbit()
            service_ready.result().close_canvas()
