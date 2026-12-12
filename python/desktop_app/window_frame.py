"""Keep Windows sizing/system commands while drawing the caption in the WebView."""
import ctypes
from ctypes import wintypes as w
from pathlib import Path

FRAME_ASSEMBLY = Path(__file__).parent / "web_ui/dist/IntegratedCaption.dll"


def install(window):
    """Install on the WinForms UI thread, before the window is shown."""
    from time import perf_counter
    started = perf_counter()
    native = window.native
    native.ShowIcon = False
    original_bounds = native.Bounds
    from System.Windows.Forms import Cursor, FormBorderStyle, Screen
    # CenterScreen uses the monitor under the pointer. The requested size is
    # already DPI-scaled and can exceed its work area on a 1080p display.
    work = Screen.FromPoint(Cursor.Position).WorkingArea
    original_bounds.Width = min(original_bounds.Width, work.Width)
    original_bounds.Height = min(original_bounds.Height, work.Height)
    native.FormBorderStyle = getattr(FormBorderStyle, 'None')
    hwnd = native.Handle.ToInt64()
    user = ctypes.WinDLL('user32', use_last_error=True)
    user.GetWindowLongW.argtypes = [w.HWND, ctypes.c_int]
    user.SetWindowLongW.argtypes = [w.HWND, ctypes.c_int, ctypes.c_long]
    user.SetWindowLongW(hwnd, -16, user.GetWindowLongW(hwnd, -16) | 0x000F0000)
    # The UI build compiles the WinForms message handler. Load its bytes so
    # rebuilding the UI while the assistant is open doesn't lock the DLL.
    from System import Activator, Array, Object
    from System.IO import File
    from System.Reflection import Assembly
    assembly = Assembly.Load(File.ReadAllBytes(str(FRAME_ASSEMBLY)))
    window._integrated_caption = Activator.CreateInstance(
        assembly.GetType('IntegratedCaption', True), Array[Object]([native]))
    user.SetWindowPos.argtypes = [w.HWND, w.HWND, ctypes.c_int, ctypes.c_int,
                                 ctypes.c_int, ctypes.c_int, w.UINT]
    native.Bounds = original_bounds
    user.SetWindowPos(hwnd, None, 0, 0, 0, 0, 0x27)

    def enable_regions(*_):
        native.webview.CoreWebView2.Settings.IsNonClientRegionSupportEnabled = True

    if native.webview.CoreWebView2:
        enable_regions()
    else:
        native.webview.CoreWebView2InitializationCompleted += enable_regions
    window._frame_setup_ms = (perf_counter() - started) * 1000


def command(window, name, payload=None):
    """Only explicit window-button/edge actions cross the bridge; no polling."""
    from System import Action
    from System.Windows.Forms import FormWindowState
    if name == 'window_resize':
        edges = {'w':10, 'e':11, 'n':12, 'nw':13, 'ne':14, 's':15, 'sw':16, 'se':17}
        edge = (payload or {}).get('edge')
        if edge not in edges:
            return {'ok': False, 'error': '无效的窗口缩放边缘'}
        # Schedule on the UI thread without holding the JavaScript bridge open
        # for the duration of a native modal sizing loop.
        window.native.BeginInvoke(Action(lambda: window._integrated_caption.BeginResize(edges[edge])))
        return {'ok': True, 'data': True}
    result = {}
    def apply():
        native = window.native
        if name == 'window_minimize':
            native.WindowState = FormWindowState.Minimized
        elif name == 'window_toggle_maximize':
            native.WindowState = (FormWindowState.Normal
                if native.WindowState == FormWindowState.Maximized else FormWindowState.Maximized)
        result['maximized'] = native.WindowState == FormWindowState.Maximized
    window.native.Invoke(Action(apply))
    return {'ok': True, 'data': result}
