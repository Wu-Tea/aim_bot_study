using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;
public sealed class IntegratedCaption : NativeWindow {
    [DllImport("user32.dll")] static extern bool ReleaseCapture();
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, int message, IntPtr wparam, IntPtr lparam);
    [StructLayout(LayoutKind.Sequential)] struct PointI { public int x, y; }
    [StructLayout(LayoutKind.Sequential)] struct MinMax {
        public PointI reserved, maxSize, maxPosition, minTrack, maxTrack;
    }
    readonly Form form;
    int Border { get { return Math.Max(4, (int)Math.Round(6 * form.DeviceDpi / 96.0)); } }
    public IntegratedCaption(Form owner) {
        form = owner;
        AssignHandle(owner.Handle);
        // The WebView paints to the edge. Its transparent edge grips initiate
        // native sizing once; Windows owns the entire subsequent drag loop.
        form.Padding = Padding.Empty;
    }
    public void BeginResize(int hit) {
        if (form.WindowState != FormWindowState.Normal || hit < 10 || hit > 17) return;
        ReleaseCapture();
        Point p = Cursor.Position;
        SendMessage(Handle, 0xA1, new IntPtr(hit), new IntPtr((p.Y << 16) | (p.X & 65535)));
    }
    protected override void WndProc(ref Message m) {
        // FormBorderStyle.None and a full client rectangle agree on restore geometry.
        // WS_THICKFRAME keeps Windows sizing/snap; the WebView covers the client.
        if (m.Msg == 0x83 && m.WParam != IntPtr.Zero) { m.Result = IntPtr.Zero; return; }
        // The entire rectangle belongs to our client, including its resize edges.
        // Default non-client painting can still draw a light WS_THICKFRAME over it.
        if (m.Msg == 0x85) { m.Result = IntPtr.Zero; return; } // WM_NCPAINT
        // Preserve activation processing without repainting the system frame.
        if (m.Msg == 0x86) m.LParam = new IntPtr(-1); // WM_NCACTIVATE
        base.WndProc(ref m);
        if (m.Msg == 0x24) {
            MinMax bounds = (MinMax)Marshal.PtrToStructure(m.LParam, typeof(MinMax));
            Screen screen = Screen.FromHandle(Handle);
            bounds.maxPosition.x = screen.WorkingArea.Left - screen.Bounds.Left;
            bounds.maxPosition.y = screen.WorkingArea.Top - screen.Bounds.Top;
            bounds.maxSize.x = screen.WorkingArea.Width;
            bounds.maxSize.y = screen.WorkingArea.Height;
            Marshal.StructureToPtr(bounds, m.LParam, false);
        }
        if (m.Msg == 0x84) {
            long pos = m.LParam.ToInt64();
            Point p = form.PointToClient(new Point((short)(pos & 65535), (short)((pos >> 16) & 65535)));
            int hit = 1;
            if (form.WindowState == FormWindowState.Normal) {
                bool left = p.X < Border, right = p.X >= form.ClientSize.Width - Border;
                bool top = p.Y < Border, bottom = p.Y >= form.ClientSize.Height - Border;
                hit = top ? (left ? 13 : right ? 14 : 12) :
                    bottom ? (left ? 16 : right ? 17 : 15) : left ? 10 : right ? 11 : 1;
            }
            m.Result = new IntPtr(hit);
        }
    }
}
