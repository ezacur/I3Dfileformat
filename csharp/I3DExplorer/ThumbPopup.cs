// ThumbPopup.cs -- la miniatura flotante: el thumbnail que ya lleva cada .i3d (SPEC 7: uint8
// {filas cols 1|3 frames}, orden columna), animado si tiene varios frames.
namespace I3DExplorer;

public sealed class ThumbPopup : Form
{
    readonly List<Bitmap> frames = [];
    int f;
    readonly System.Windows.Forms.Timer timer = new() { Interval = 80 };
    string caption = "";

    public ThumbPopup()
    {
        FormBorderStyle = FormBorderStyle.None;
        ShowInTaskbar = false;
        StartPosition = FormStartPosition.Manual;
        BackColor = Color.Black;
        DoubleBuffered = true;
        TopMost = true;
        timer.Tick += (_, _) => { if (frames.Count > 1) { f = (f + 1) % frames.Count; Invalidate(); } };
    }

    protected override bool ShowWithoutActivation => true;
    protected override CreateParams CreateParams
    {
        get { var cp = base.CreateParams; cp.ExStyle |= 0x08000000 | 0x80; cp.ClassStyle |= 0x20000; return cp; }   // NOACTIVATE, TOOLWINDOW, DROPSHADOW
    }

    /// <summary>Muestra el thumbnail junto a screen (o lo esconde si no hay).</summary>
    public void ShowFor((byte[] data, long[] shape)? th, string text, Point screen)
    {
        Clear();
        if (th is not var (d, s) || s.Length < 2) { Hide(); return; }
        int r = (int)s[0], c = (int)s[1], nch = s.Length > 2 ? (int)s[2] : 1, nf = s.Length > 3 ? (int)s[3] : 1;
        for (int q = 0; q < nf; q++)
        {
            var b = new Bitmap(c, r, System.Drawing.Imaging.PixelFormat.Format32bppArgb);
            var bd = b.LockBits(new Rectangle(0, 0, c, r), System.Drawing.Imaging.ImageLockMode.WriteOnly, b.PixelFormat);
            var px = new int[r * c];
            for (int y = 0; y < r; y++)
                for (int x = 0; x < c; x++)
                {
                    int R, G, B;
                    if (nch == 3) { R = d[y + r * (x + c * (0 + 3 * q))]; G = d[y + r * (x + c * (1 + 3 * q))]; B = d[y + r * (x + c * (2 + 3 * q))]; }
                    else R = G = B = d[y + r * (x + c * q)];
                    px[x + c * y] = unchecked((int)0xFF000000) | (R << 16) | (G << 8) | B;
                }
            System.Runtime.InteropServices.Marshal.Copy(px, 0, bd.Scan0, px.Length);
            b.UnlockBits(bd);
            frames.Add(b);
        }
        caption = text;
        double z = Math.Min(2.0, 220.0 / Math.Max(r, c));
        Size = new Size((int)(c * z) + 8, (int)(r * z) + 26);
        var wa = Screen.FromPoint(screen).WorkingArea;
        Location = new Point(Math.Min(screen.X + 18, wa.Right - Width), Math.Min(screen.Y + 18, wa.Bottom - Height));
        f = 0;
        if (!Visible) Show();
        Invalidate();
        timer.Enabled = frames.Count > 1;
    }

    public void Clear()
    {
        timer.Enabled = false;
        foreach (var b in frames) b.Dispose();
        frames.Clear();
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        if (frames.Count == 0) return;
        var g = e.Graphics;
        g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
        g.DrawImage(frames[f], new Rectangle(4, 4, Width - 8, Height - 26));
        TextRenderer.DrawText(g, caption + (frames.Count > 1 ? $"   {f + 1}/{frames.Count}" : ""), Font, new Rectangle(4, Height - 21, Width - 8, 18), Color.Gainsboro, TextFormatFlags.EndEllipsis);
    }

    protected override void Dispose(bool disposing) { if (disposing) { Clear(); timer.Dispose(); } base.Dispose(disposing); }
}
