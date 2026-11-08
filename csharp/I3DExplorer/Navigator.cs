// Navigator.cs -- los stacks en el espacio del paciente (LPS, mm), en 3-D: la CAJA de cada
// volumen (no sus planos), en el color de su plano (AX, COR, SAG, sa, hla...; Planes.cs), la elegida
// gruesa y con su corte pintado, la senalada en negro, el punto del cursor enlazado, la leyenda de
// los planos y un MANIQUI que gira con la vista (L y R en sus manos; un clic en un lado suyo mira
// desde ese lado). Proyeccion ortografica: un rectangulo del espacio es un paralelogramo en
// pantalla, y GDI+ pinta una imagen en uno.
using System.Drawing.Drawing2D;

namespace I3DExplorer;

public sealed class Navigator : Control
{
    List<Stack> stacks = [];
    public int Selected = -1, Hovered = -1;
    public Bitmap? Image;              // el corte mostrado
    public Stack? ImageStack;          // de que stack
    public double ImageK;              // y que corte
    public V3? Dot;                    // el punto del cursor enlazado
    double yaw, pitch, zoom = 1;       // la vista
    PointF pan;
    Point drag, down; MouseButtons dragging;
    V3 center; double radius = 1;

    /// <summary>El indice continuo (i,j) del corte mostrado bajo el raton, o null.</summary>
    public event Action<(double i, double j)?>? PlaneHover;
    public event Action<int>? StackHover;      // -1: ninguno
    public event Action<int>? StackClick;

    public Navigator()
    {
        DoubleBuffered = true;
        BackColor = Color.White;
        SetStyle(ControlStyles.ResizeRedraw, true);
    }

    public IReadOnlyList<Stack> Stacks => stacks;

    public void SetStacks(List<Stack> list)
    {
        bool same = list.Count == stacks.Count && list.Zip(stacks).All(p => ReferenceEquals(p.First, p.Second));
        bool sameScene = stacks.Count > 0 && list.Count > 0 && list[0].Path == stacks[0].Path;
        stacks = list;
        if (!same) { Hovered = -1; Fit(keepView: sameScene); }
        Invalidate();
    }

    /// <summary>La vista, en grados: giro alrededor de la cabeza-pies y cabeceo.</summary>
    public void SetView(double yawDeg, double pitchDeg) { yaw = yawDeg * Math.PI / 180; pitch = pitchDeg * Math.PI / 180; Invalidate(); }

    // la vista de partida: de frente, algo girada hacia su izquierda y desde algo arriba (un plano
    // axial no se ve de canto)
    const double DefaultYaw = -30 * Math.PI / 180, DefaultPitch = -20 * Math.PI / 180;

    public void Reset() => Fit(false);

    void Fit(bool keepView)
    {
        if (!keepView) { yaw = DefaultYaw; pitch = DefaultPitch; zoom = 1; pan = PointF.Empty; }
        var pts = stacks.SelectMany(s => s.BoxCorners()).ToList();
        if (pts.Count == 0) { center = new V3(0, 0, 0); radius = 1; Invalidate(); return; }
        center = new V3(pts.Average(p => p.X), pts.Average(p => p.Y), pts.Average(p => p.Z));
        radius = Math.Max(1e-6, pts.Max(p => (p - center).Norm));
        Invalidate();
    }

    // vista: con yaw = pitch = 0 se mira al paciente DE FRENTE (desde anterior): a la derecha
    // de la pantalla su izquierda (+X, L), arriba su cabeza (+Z, H), al fondo posterior (+Y, P)
    (double x, double up, double depth) Rot(V3 q)
    {
        double cy = Math.Cos(yaw), sy = Math.Sin(yaw), cp = Math.Cos(pitch), sp = Math.Sin(pitch);
        double x1 = cy * q.X - sy * q.Y, y1 = sy * q.X + cy * q.Y, z1 = q.Z;       // yaw: alrededor de Z
        return (x1, cp * z1 - sp * y1, sp * z1 + cp * y1);                          // pitch: alrededor del eje x de pantalla
    }

    (double x, double y, double d) Cam(V3 p) => Rot(p - center);

    V3 FromCam(double x, double up, double depth)
    {
        double cy = Math.Cos(yaw), sy = Math.Sin(yaw), cp = Math.Cos(pitch), sp = Math.Sin(pitch);
        double z1 = cp * up + sp * depth, y1 = -sp * up + cp * depth;
        double qx = cy * x + sy * y1, qy = -sy * x + cy * y1;
        return center + new V3(qx, qy, z1);
    }

    /// <summary>Mirar desde donde apunta n (LPS): (0,-1,0) de frente, (0,0,1) desde arriba...</summary>
    public void LookFrom(V3 n)
    {
        n = n.Unit;
        pitch = Math.Asin(Math.Clamp(-n.Z, -1, 1));
        yaw = Math.Abs(n.Z) < 0.999 ? Math.Atan2(-n.X, -n.Y) : 0;
        Invalidate();
    }

    double PxPerMm => Math.Min(Width, Height) * 0.42 / radius * zoom;

    PointF P(V3 p)
    {
        var (x, y, _) = Cam(p);
        return new PointF((float)(Width / 2.0 + pan.X + x * PxPerMm), (float)(Height / 2.0 + pan.Y - y * PxPerMm));
    }

    static readonly int[,] Edges = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        if (stacks.Count == 0)
        {
            TextRenderer.DrawText(g, "navigator: the boxes of the stacks of the file chosen", Font, ClientRectangle, Color.Gray, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            Figure(g);
            return;
        }
        // la imagen, en su plano (debajo de las cajas)
        if (Image != null && ImageStack != null && stacks.Contains(ImageStack))
        {
            var c = ImageStack.PlaneCorners(ImageK);
            g.InterpolationMode = InterpolationMode.NearestNeighbor;
            g.PixelOffsetMode = PixelOffsetMode.Half;
            g.DrawImage(Image, new[] { P(c[0]), P(c[1]), P(c[3]) });
            g.PixelOffsetMode = PixelOffsetMode.Default;
            using var pen = new Pen(Planes.ColorOf(ImageStack.Plane), 1.5f);
            g.DrawPolygon(pen, c.Select(P).ToArray());
        }
        for (int s = 0; s < stacks.Count; s++)
        {
            if (s == Selected || s == Hovered) continue;
            DrawBox(g, stacks[s], Color.FromArgb(150, Planes.ColorOf(stacks[s].Plane)), 1.2f);
        }
        if (Selected >= 0 && Selected < stacks.Count) DrawBox(g, stacks[Selected], Planes.ColorOf(stacks[Selected].Plane), 3f);
        if (Hovered >= 0 && Hovered < stacks.Count) DrawBox(g, stacks[Hovered], Color.Black, 2f, Hovered == Selected ? DashStyle.Dash : DashStyle.Solid);
        if (Dot is V3 d)
        {
            var p = P(d);
            g.FillEllipse(Brushes.Gold, p.X - 4, p.Y - 4, 8, 8);
            g.DrawEllipse(Pens.Black, p.X - 4, p.Y - 4, 8, 8);
        }
        Legend(g);
        Figure(g);
        if (Hovered >= 0 && Hovered < stacks.Count)
        {
            var s = stacks[Hovered];
            string t = $"{(s.Member > 0 ? s.Member + ": " : "")}{s.Tag}   {s.Plane}   [{s.NI}×{s.NJ}×{s.NK}{(s.NT > 1 ? "×" + s.NT : "")}]";
            var sz = TextRenderer.MeasureText(t, Font);
            using var bg = new SolidBrush(Color.FromArgb(225, 255, 255, 255));
            g.FillRectangle(bg, 4, 4, sz.Width + 6, sz.Height + 2);
            TextRenderer.DrawText(g, t, Font, new Point(7, 5), Color.Black);
        }
    }

    void DrawBox(Graphics g, Stack s, Color col, float w, DashStyle dash = DashStyle.Solid)
    {
        var c = s.BoxCorners().Select(P).ToArray();
        using var pen = new Pen(col, w) { DashStyle = dash };
        for (int e = 0; e < 12; e++) g.DrawLine(pen, c[Edges[e, 0]], c[Edges[e, 1]]);
    }

    // la leyenda: los planos que hay, con cuantos stacks
    void Legend(Graphics g)
    {
        var groups = stacks.GroupBy(s => s.Plane).OrderBy(q => Array.IndexOf(Planes.Order, q.Key)).ToList();
        int y = Height - 8 - groups.Count * 17, x = Width - 150;
        foreach (var q in groups)
        {
            using var br = new SolidBrush(Planes.ColorOf(q.Key));
            g.FillRectangle(br, x, y + 3, 12, 10);
            TextRenderer.DrawText(g, $"{q.Key}  {Planes.Meaning(q.Key)}  ({q.Count()})", Font, new Point(x + 16, y), Color.FromArgb(60, 60, 60));
            y += 17;
        }
    }

    // ------------------------------------------------------------------ el maniqui
    // en sus coordenadas (LPS, ~unidades de cabeza): bloques {centro, semilados, color}
    static readonly (V3 c, V3 h, Color col)[] Body =
    [
        (new V3(0, 0, 8.1), new V3(1.0, 1.1, 1.2), Color.FromArgb(236, 196, 164)),       // cabeza
        (new V3(0, -1.3, 7.9), new V3(0.22, 0.3, 0.35), Color.FromArgb(214, 160, 128)),  // nariz (anterior: -Y)
        (new V3(0, 0, 4.1), new V3(2.0, 1.0, 2.6), Color.FromArgb(90, 140, 210)),        // tronco
        (new V3(2.65, 0, 4.4), new V3(0.6, 0.6, 2.3), Color.FromArgb(90, 140, 210)),     // brazo izquierdo (+X)
        (new V3(-2.65, 0, 4.4), new V3(0.6, 0.6, 2.3), Color.FromArgb(90, 140, 210)),    // brazo derecho
        (new V3(0.95, 0, -1.6), new V3(0.8, 0.8, 3.0), Color.FromArgb(70, 80, 110)),     // pierna izquierda
        (new V3(-0.95, 0, -1.6), new V3(0.8, 0.8, 3.0), Color.FromArgb(70, 80, 110)),    // pierna derecha
    ];
    readonly List<(PointF[] p, V3 n)> figure = [];   // los lados dibujados, del fondo al frente

    void Figure(Graphics g)
    {
        const double middle = 2.2;    // (de -4.6 a 9.3 de alto)
        int size = Math.Max(48, Math.Min(130, Math.Min(Width, Height) / 3));
        double k = size / 14.0;
        var o = new PointF(10 + size / 2f, Height - 10 - size / 2f);
        PointF At(V3 v)
        {
            var (x, up, _) = Rot(new V3(v.X, v.Y, v.Z - middle));
            return new PointF(o.X + (float)(x * k), o.Y - (float)(up * k));
        }
        var drawn = new List<(PointF[] p, V3 n, double depth, Color col)>();
        foreach (var (c, h, col) in Body)
            for (int axis = 0; axis < 3; axis++)
                foreach (int sign in new[] { -1, 1 })
                {
                    var n = axis == 0 ? new V3(sign, 0, 0) : axis == 1 ? new V3(0, sign, 0) : new V3(0, 0, sign);
                    double facing = -Rot(n).depth;
                    if (facing <= 1e-6) continue;          // (su espalda)
                    var hc = new[] { h.X, h.Y, h.Z };
                    var cc = new[] { c.X, c.Y, c.Z };
                    cc[axis] += sign * hc[axis];
                    int u = (axis + 1) % 3, v = (axis + 2) % 3;
                    var pts = new PointF[4];
                    int[,] sq = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
                    for (int q = 0; q < 4; q++)
                    {
                        var pp = (double[])cc.Clone();
                        pp[u] += sq[q, 0] * hc[u]; pp[v] += sq[q, 1] * hc[v];
                        pts[q] = At(new V3(pp[0], pp[1], pp[2]));
                    }
                    double depth = Rot(new V3(cc[0], cc[1], cc[2] - middle)).depth;
                    double light = 0.55 + 0.45 * facing;
                    drawn.Add((pts, n, depth, Color.FromArgb((int)(col.R * light), (int)(col.G * light), (int)(col.B * light))));
                }
        figure.Clear();
        using var edge = new Pen(Color.FromArgb(60, 60, 60), 1f);
        foreach (var d in drawn.OrderByDescending(d => d.depth))      // del fondo (depth mayor) al frente
        {
            using var br = new SolidBrush(d.col);
            g.FillPolygon(br, d.p);
            g.DrawPolygon(edge, d.p);
            figure.Add((d.p, d.n));
        }
        using var f = new Font(Font, FontStyle.Bold);
        foreach (int s in new[] { 1, -1 })
        {
            if (Rot(new V3(s, 0, 0)).depth > 0.5) continue;      // la mano del otro lado, tapada
            var p = At(new V3(s * 3.9, 0, 2.0));
            TextRenderer.DrawText(g, s > 0 ? "L" : "R", f, new Point((int)p.X - 5, (int)p.Y - 8), Color.FromArgb(170, 0, 0));
        }
    }

    // el lado del maniqui bajo un punto (el de mas al frente), o null
    V3? SideAt(Point pt)
    {
        for (int i = figure.Count - 1; i >= 0; i--)
        {
            var p = figure[i].p; bool inside = false;
            for (int a = 0, b = 3; a < 4; b = a++)
                if ((p[a].Y > pt.Y) != (p[b].Y > pt.Y) && pt.X < (p[b].X - p[a].X) * (pt.Y - p[a].Y) / (p[b].Y - p[a].Y) + p[a].X) inside = !inside;
            if (inside) return figure[i].n;
        }
        return null;
    }

    // ------------------------------------------------------------------ raton
    protected override void OnMouseDown(MouseEventArgs e) { drag = down = e.Location; dragging = e.Button; Focus(); }
    protected override void OnMouseUp(MouseEventArgs e)
    {
        bool click = Math.Abs(e.X - down.X) + Math.Abs(e.Y - down.Y) < 3;
        if (dragging == MouseButtons.Left && click)
        {
            if (SideAt(e.Location) is V3 n) LookFrom(n);
            else { int s = Pick(e.Location); if (s >= 0) StackClick?.Invoke(s); }
        }
        dragging = MouseButtons.None;
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        if (dragging == MouseButtons.Left && !ModifierKeys.HasFlag(Keys.Shift))
        {
            yaw += (e.X - drag.X) * 0.01; pitch = Math.Clamp(pitch + (e.Y - drag.Y) * 0.01, -Math.PI / 2, Math.PI / 2);
            drag = e.Location; Invalidate(); return;
        }
        if (dragging == MouseButtons.Middle || (dragging == MouseButtons.Left && ModifierKeys.HasFlag(Keys.Shift)))
        {
            pan = new PointF(pan.X + e.X - drag.X, pan.Y + e.Y - drag.Y); drag = e.Location; Invalidate(); return;
        }
        if (dragging == MouseButtons.Right)
        {
            zoom *= Math.Exp(-(e.Y - drag.Y) * 0.01); drag = e.Location; Invalidate(); return;
        }
        Cursor = SideAt(e.Location) != null ? Cursors.Hand : Cursors.SizeAll;
        int h = Pick(e.Location);
        if (h != Hovered) { Hovered = h; Invalidate(); StackHover?.Invoke(h); }
        PlaneHover?.Invoke(HitPlane(e.Location));
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        if (Hovered != -1) { Hovered = -1; Invalidate(); StackHover?.Invoke(-1); }
        PlaneHover?.Invoke(null);
    }

    protected override void OnMouseWheel(MouseEventArgs e) { zoom *= e.Delta > 0 ? 1.15 : 1 / 1.15; Invalidate(); }
    protected override void OnDoubleClick(EventArgs e) => Reset();

    // el stack bajo el raton: el de la arista mas cercana (a menos de 6 px)
    int Pick(Point m)
    {
        if (SideAt(m) != null) return -1;
        int best = -1; double bd = 6;
        for (int s = 0; s < stacks.Count; s++)
        {
            var c = stacks[s].BoxCorners().Select(P).ToArray();
            for (int e = 0; e < 12; e++)
            {
                double d = SegDist(m, c[Edges[e, 0]], c[Edges[e, 1]]);
                if (d < bd) { bd = d; best = s; }
            }
        }
        return best;
    }

    static double SegDist(Point p, PointF a, PointF b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y, L = dx * dx + dy * dy;
        double t = L > 0 ? Math.Clamp(((p.X - a.X) * dx + (p.Y - a.Y) * dy) / L, 0, 1) : 0;
        double x = a.X + t * dx - p.X, y = a.Y + t * dy - p.Y;
        return Math.Sqrt(x * x + y * y);
    }

    // el punto del corte mostrado bajo el raton: el rayo de la vista contra su plano
    (double i, double j)? HitPlane(Point m)
    {
        if (ImageStack == null || !stacks.Contains(ImageStack)) return null;
        double x = (m.X - Width / 2.0 - pan.X) / PxPerMm, up = -(m.Y - Height / 2.0 - pan.Y) / PxPerMm;
        V3 o = FromCam(x, up, 0), dir = FromCam(x, up, 1) - o;
        var c = ImageStack.PlaneCorners(ImageK);
        V3 n = (c[1] - c[0]).Cross(c[3] - c[0]);
        double den = dir.Dot(n);
        if (Math.Abs(den) < 1e-12) return null;
        V3 hit = o + ((c[0] - o).Dot(n) / den) * dir;
        var (i, j, _) = ImageStack.Index(hit);
        if (i < -0.5 || j < -0.5 || i > ImageStack.NI - 0.5 || j > ImageStack.NJ - 0.5) return null;
        return (i, j);
    }
}
