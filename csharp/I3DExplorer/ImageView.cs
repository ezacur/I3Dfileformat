// ImageView.cs -- el corte k, instante t, de un stack: ventana/nivel, zoom, desplazamiento,
// lineas de referencia de otro stack y la cruz del cursor enlazado.
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;

namespace I3DExplorer;

public sealed class ImageView : Control
{
    Stack? s;
    int k, t;
    float lo = 0, hi = 1;
    Bitmap? bmp;
    float zoom = 1;            // sobre el ajuste a la ventana
    PointF pan;                // en pixeles de pantalla
    Point drag; MouseButtons dragging; float wlo0, whi0;

    public List<(double i0, double j0, double i1, double j1)> RefLines = [];
    public (double i, double j)? Cross;
    public Color RefColor = Color.FromArgb(200, 160, 0);
    /// <summary>El indice continuo (i,j) bajo el raton, o null fuera de la imagen.</summary>
    public event Action<(double i, double j)?>? Hover;
    public event Action<int>? SliceWheel;         // +1 / -1
    public event Action? WindowChanged;

    public ImageView()
    {
        DoubleBuffered = true;
        BackColor = Color.FromArgb(24, 24, 28);
        SetStyle(ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
    }

    public Stack? Stack => s;
    public int K => k;
    public int T => t;
    public (float lo, float hi) Window => (lo, hi);
    public bool Invert;          // negativo
    public bool KeepWindow;      // la ventana no cambia al cambiar de stack

    public void Display(Stack? stack, int kk, int tt, bool resetView)
    {
        bool changed = !ReferenceEquals(stack, s);
        s = stack; k = kk; t = tt;
        if (changed && s != null && !KeepWindow) { (lo, hi) = s.Window; WindowChanged?.Invoke(); }
        if (resetView || changed) { zoom = 1; pan = PointF.Empty; }
        Rebuild();
    }

    public void SetWindow(float l, float h) { lo = l; hi = Math.Max(h, l + 1e-6f); Rebuild(); WindowChanged?.Invoke(); }
    public void Redraw() => Rebuild();

    void Rebuild()
    {
        bmp?.Dispose(); bmp = null;
        if (s?.Data == null) { Invalidate(); return; }
        int ni = s.NI, nj = s.NJ;
        bmp = new Bitmap(ni, nj, PixelFormat.Format32bppArgb);
        var bd = bmp.LockBits(new Rectangle(0, 0, ni, nj), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
        var px = new int[ni * nj];
        float sc = 255f / (hi - lo);
        bool rgb = s.NC == 3;
        for (int j = 0; j < nj; j++)
            for (int i = 0; i < ni; i++)
            {
                int a;
                if (rgb)
                {
                    int r = G(s.Value(i, j, k, t, 0)), g = G(s.Value(i, j, k, t, 1)), b = G(s.Value(i, j, k, t, 2));
                    a = unchecked((int)0xFF000000) | (r << 16) | (g << 8) | b;
                }
                else { int v = G(s.Value(i, j, k, t)); a = unchecked((int)0xFF000000) | (v << 16) | (v << 8) | v; }
                px[i + ni * j] = a;
            }
        System.Runtime.InteropServices.Marshal.Copy(px, 0, bd.Scan0, px.Length);
        bmp.UnlockBits(bd);
        Invalidate();

        int G(float v)
        {
            if (float.IsNaN(v)) return 0;
            float q = (v - lo) * sc;
            int o = q <= 0 ? 0 : q >= 255 ? 255 : (int)q;
            return Invert ? 255 - o : o;
        }
    }

    /// <summary>El corte actual, como bitmap (para pintarlo en el navegador).</summary>
    public Bitmap? Bitmap => bmp;

    // tamano fisico de un pixel (mm): el paso de la rejilla por la norma de la columna de A
    (double di, double dj) PixelSize()
    {
        if (s == null) return (1, 1);
        double ci = Math.Sqrt(s.A[0, 0] * s.A[0, 0] + s.A[1, 0] * s.A[1, 0] + s.A[2, 0] * s.A[2, 0]);
        double cj = Math.Sqrt(s.A[0, 1] * s.A[0, 1] + s.A[1, 1] * s.A[1, 1] + s.A[2, 1] * s.A[2, 1]);
        double gi = s.NI > 1 ? Math.Abs(s.X[1] - s.X[0]) : 1, gj = s.NJ > 1 ? Math.Abs(s.Y[1] - s.Y[0]) : 1;
        double di = ci * gi, dj = cj * gj;
        if (!(di > 0)) di = 1; if (!(dj > 0)) dj = 1;
        return (di, dj);
    }

    // de indice (i,j) a pantalla y vuelta: el centro del pixel i en i+0.5 de su rectangulo
    (float ox, float oy, float sx, float sy) Map()
    {
        if (s == null) return (0, 0, 1, 1);
        var (di, dj) = PixelSize();
        double w = s.NI * di, h = s.NJ * dj;
        double f = Math.Min(Width / w, Height / h) * 0.96 * zoom;
        float sx = (float)(f * di), sy = (float)(f * dj);
        float ox = (float)((Width - s.NI * sx) / 2 + pan.X), oy = (float)((Height - s.NJ * sy) / 2 + pan.Y);
        return (ox, oy, sx, sy);
    }

    PointF ToScreen(double i, double j)
    {
        var (ox, oy, sx, sy) = Map();
        return new PointF(ox + (float)((i + 0.5) * sx), oy + (float)((j + 0.5) * sy));
    }

    (double i, double j) ToIndex(Point p)
    {
        var (ox, oy, sx, sy) = Map();
        return ((p.X - ox) / sx - 0.5, (p.Y - oy) / sy - 0.5);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        if (bmp == null || s == null)
        {
            TextRenderer.DrawText(g, s == null ? "Open a .i3d or .mi3d (File > Open, or drop it here)" : "no data", Font, ClientRectangle, Color.Gray,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            return;
        }
        var (ox, oy, sx, sy) = Map();
        g.InterpolationMode = InterpolationMode.NearestNeighbor;
        g.PixelOffsetMode = PixelOffsetMode.Half;
        g.DrawImage(bmp, new RectangleF(ox, oy, s.NI * sx, s.NJ * sy));
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (var pen = new Pen(Color.FromArgb(230, RefColor), 1.6f) { DashStyle = DashStyle.Dash })
            foreach (var (i0, j0, i1, j1) in RefLines) g.DrawLine(pen, ToScreen(i0, j0), ToScreen(i1, j1));
        if (Cross is var (ci, cj))
        {
            var c = ToScreen(ci, cj);
            using var pen = new Pen(Color.Yellow, 1.5f);
            g.DrawLine(pen, c.X - 8, c.Y, c.X + 8, c.Y);
            g.DrawLine(pen, c.X, c.Y - 8, c.X, c.Y + 8);
        }
        string txt = $"k {k + 1}/{s.NK}   t {t + 1}/{(s.FirstFrameOnly ? 1 : s.NT)}   W {hi - lo:G4} L {(hi + lo) / 2:G4}" + (s.FirstFrameOnly ? "   (first instant only)" : "");
        var sz = TextRenderer.MeasureText(txt, Font);
        using (var bg = new SolidBrush(Color.FromArgb(170, 0, 0, 0))) g.FillRectangle(bg, 2, 2, sz.Width + 8, sz.Height + 4);
        TextRenderer.DrawText(g, txt, Font, new Point(6, 4), Color.FromArgb(225, 225, 225));
    }

    // el raton, como los visores DICOM: IZQUIERDO ventana/nivel, CENTRAL desplazar, DERECHO zoom
    // (arriba acerca, alrededor del punto donde se pulso); doble clic: todo a como estaba
    Point anchor;
    protected override void OnMouseDown(MouseEventArgs e)
    {
        Focus();
        drag = anchor = e.Location; dragging = e.Button; wlo0 = lo; whi0 = hi;
    }

    protected override void OnMouseUp(MouseEventArgs e) => dragging = MouseButtons.None;

    protected override void OnMouseMove(MouseEventArgs e)
    {
        if (s == null) return;
        if (dragging == MouseButtons.Left)
        {
            // horizontal: anchura de la ventana; vertical: nivel
            float w = whi0 - wlo0, c = (whi0 + wlo0) / 2;
            float w2 = Math.Max(w * (float)Math.Exp((e.X - anchor.X) / 200.0), 1e-6f);
            float c2 = c - (e.Y - anchor.Y) * w / 300f;
            SetWindow(c2 - w2 / 2, c2 + w2 / 2);
        }
        else if (dragging == MouseButtons.Middle)
        {
            pan = new PointF(pan.X + e.X - drag.X, pan.Y + e.Y - drag.Y); drag = e.Location; Invalidate();
        }
        else if (dragging == MouseButtons.Right)
        {
            ZoomAt(anchor, (float)Math.Exp(-(e.Y - drag.Y) * 0.01)); drag = e.Location;
        }
        var (i, j) = ToIndex(e.Location);
        bool inside = i >= -0.5 && j >= -0.5 && i <= s.NI - 0.5 && j <= s.NJ - 0.5;
        Hover?.Invoke(inside ? (i, j) : null);
    }

    protected override void OnMouseLeave(EventArgs e) => Hover?.Invoke(null);

    protected override void OnMouseWheel(MouseEventArgs e)
    {
        if (ModifierKeys.HasFlag(Keys.Control)) ZoomAt(e.Location, e.Delta > 0 ? 1.15f : 1 / 1.15f);
        else SliceWheel?.Invoke(e.Delta > 0 ? 1 : -1);
    }

    // el zoom por f, con el punto p de la pantalla quieto
    void ZoomAt(Point p, float f)
    {
        var c = new PointF(Width / 2f + pan.X, Height / 2f + pan.Y);
        pan = new PointF(pan.X + (p.X - c.X) * (1 - f), pan.Y + (p.Y - c.Y) * (1 - f));
        zoom *= f; Invalidate();
    }

    protected override void OnDoubleClick(EventArgs e)
    {
        zoom = 1; pan = PointF.Empty;
        if (s != null) SetWindow(s.Window.lo, s.Window.hi);
        Invalidate();
    }
}
