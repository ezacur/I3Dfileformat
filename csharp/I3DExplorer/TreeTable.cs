// TreeTable.cs -- una tabla que se pliega: paciente > estudio (un fichero) > stack. Un ListView
// virtual pintado a mano: sangria, triangulo (abrir / cerrar), icono y columnas; la fila elegida se ve
// tambien sin el foco. Los hijos de una fila pueden llegar tarde (Expanding los rellena).
namespace I3DExplorer;

public sealed class TTRow
{
    public object? Tag;              // Patient, FileEntry o Stack
    public TTRow? Parent;
    public List<TTRow> Kids = [];
    public bool HasKids;             // aunque Kids aun este vacio (sin leer)
    public bool Expanded;
    public int Level;
    public string Image = "";
    public string[] Cells = [];
    public Color? Fore;
    public long Stacks, Images, Bytes;   // para ordenar
    // compacta: una rama de un solo hijo es UNA fila (sin nivel intermedio que plegar)
    public bool WithParent;          // la fila lleva tambien a su madre (un paciente de un solo estudio)
    public Stack? Single;            // y a su unico hijo (un .mi3d de un solo stack)
    public string Cell(int c) => c < Cells.Length ? Cells[c] : "";
}

public sealed class TreeTable : ListView
{
    public readonly List<TTRow> Roots = [];
    readonly List<TTRow> flat = [];
    public ImageList? Icons;
    /// <summary>Antes de abrir una fila: para leer sus hijos.</summary>
    public event Action<TTRow>? Expanding;
    /// <summary>La fila elegida por el usuario (raton o teclado), no por SelectRow.</summary>
    public event Action<TTRow?>? RowSelected;
    /// <summary>null en cuanto el raton deja una fila; la fila, tras un momento quieto en ella.</summary>
    public event Action<TTRow?>? RowHover;
    public event Action<TTRow>? RowMiddleClick;
    readonly System.Windows.Forms.Timer hoverTimer = new() { Interval = 350 };
    TTRow? hoverRow;
    bool quiet;
    Font? bold;
    const int Indent = 14, Glyph = 12;
    static readonly Color HeadBack = Color.FromArgb(240, 244, 250), HoverBack = Color.FromArgb(229, 241, 251), SelNoFocus = Color.FromArgb(204, 228, 247);

    public TreeTable()
    {
        View = View.Details; FullRowSelect = true; HideSelection = false; MultiSelect = false;
        VirtualMode = true; OwnerDraw = true; DoubleBuffered = true;
        RetrieveVirtualItem += (_, e) =>
        {
            var r = e.ItemIndex < flat.Count ? flat[e.ItemIndex] : new TTRow();
            var it = new ListViewItem(r.Cell(0));
            for (int c = 1; c < Columns.Count; c++) it.SubItems.Add(r.Cell(c));
            e.Item = it;
        };
        DrawColumnHeader += (_, e) => e.DrawDefault = true;
        DrawItem += (_, _) => { };
        DrawSubItem += DrawCell;
        SelectedIndexChanged += (_, _) => { if (!quiet) RowSelected?.Invoke(Selected); };
        hoverTimer.Tick += (_, _) => { hoverTimer.Stop(); if (hoverRow != null) RowHover?.Invoke(hoverRow); };
    }

    public TTRow? Selected => SelectedIndices.Count > 0 && SelectedIndices[0] < flat.Count ? flat[SelectedIndices[0]] : null;

    public IEnumerable<TTRow> All()
    {
        var st = new System.Collections.Generic.Stack<TTRow>(Enumerable.Reverse(Roots));
        while (st.Count > 0) { var r = st.Pop(); yield return r; for (int q = r.Kids.Count - 1; q >= 0; q--) st.Push(r.Kids[q]); }
    }

    /// <summary>Las filas visibles otra vez (tras cambiar Roots, Kids o Expanded); la eleccion se
    /// mantiene, o pasa a su fila madre si queda dentro de una cerrada.</summary>
    public void Rebuild()
    {
        var sel = Selected;
        foreach (var r in Roots) Link(r, null, 0);
        flat.Clear();
        void Add(List<TTRow> l) { foreach (var r in l) { flat.Add(r); if (r.Expanded) Add(r.Kids); } }
        Add(Roots);
        quiet = true;
        try
        {
            SelectedIndices.Clear();
            VirtualListSize = flat.Count;
            for (var q = sel; q != null; q = q.Parent)
            {
                int i = flat.IndexOf(q);
                if (i >= 0) { SelectedIndices.Add(i); break; }
            }
        }
        finally { quiet = false; }
        Invalidate();
    }

    static void Link(TTRow r, TTRow? p, int lv) { r.Parent = p; r.Level = lv; foreach (var k in r.Kids) Link(k, r, lv + 1); }

    public void Expand(TTRow r) { if (!r.HasKids || r.Expanded) return; Expanding?.Invoke(r); r.Expanded = true; Rebuild(); }
    public void Collapse(TTRow r) { if (!r.Expanded) return; r.Expanded = false; Rebuild(); }
    public void Toggle(TTRow r) { if (r.Expanded) Collapse(r); else Expand(r); }

    /// <summary>Abre las filas madre de r (para poder verla y elegirla).</summary>
    public void Reveal(TTRow r)
    {
        bool any = false;
        foreach (var q in Roots) Link(q, null, 0);         // hijos recien puestos: aun sin madre
        for (var p = r.Parent; p != null; p = p.Parent) if (!p.Expanded) { Expanding?.Invoke(p); p.Expanded = true; any = true; }
        if (any || !flat.Contains(r)) Rebuild();
    }

    /// <summary>Elige r sin avisar (RowSelected es solo para lo que hace el usuario).</summary>
    public void SelectRow(TTRow? r)
    {
        quiet = true;
        try
        {
            int i = r != null ? flat.IndexOf(r) : -1;
            if (i >= 0 && SelectedIndices.Count == 1 && SelectedIndices[0] == i) return;
            SelectedIndices.Clear();
            if (i >= 0) { SelectedIndices.Add(i); FocusedItem = Items[i]; EnsureVisible(i); }
        }
        finally { quiet = false; }
        Invalidate();
    }

    // ---- pintar
    void DrawCell(object? sender, DrawListViewSubItemEventArgs e)
    {
        if (e.ItemIndex < 0 || e.ItemIndex >= flat.Count) return;
        var r = flat[e.ItemIndex];
        var g = e.Graphics;
        var b = e.ColumnIndex == 0 ? new Rectangle(e.Bounds.X, e.Bounds.Y, Columns[0].Width, e.Bounds.Height) : e.Bounds;
        bool sel = SelectedIndices.Count > 0 && SelectedIndices[0] == e.ItemIndex;
        var back = sel ? (Focused ? SystemColors.Highlight : SelNoFocus) : r == hoverRow ? HoverBack : r.Level == 0 && r.HasKids ? HeadBack : BackColor;
        var fore = sel && Focused ? SystemColors.HighlightText : r.Fore ?? ForeColor;
        using (var br = new SolidBrush(back)) g.FillRectangle(br, b);
        var font = r.Level == 0 && r.HasKids ? (bold ??= new Font(Font, FontStyle.Bold)) : Font;
        var flags = TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine;
        if (e.ColumnIndex == 0)
        {
            int x = b.X + 2 + r.Level * Indent;
            if (r.HasKids) DrawGlyph(g, x, b, r.Expanded, sel && Focused ? fore : Color.FromArgb(90, 90, 90));
            x += Glyph;
            int ix = Icons != null && r.Image.Length > 0 ? Icons.Images.IndexOfKey(r.Image) : -1;
            if (ix >= 0) Icons!.Draw(g, x, b.Y + (b.Height - 16) / 2, 16, 16, ix);
            x += 19;
            TextRenderer.DrawText(g, r.Cell(0), font, new Rectangle(x, b.Y, Math.Max(0, b.Right - x), b.Height), fore, flags);
        }
        else
        {
            flags |= Columns[e.ColumnIndex].TextAlign == HorizontalAlignment.Right ? TextFormatFlags.Right : TextFormatFlags.Left;
            TextRenderer.DrawText(g, r.Cell(e.ColumnIndex), font, Rectangle.Inflate(b, -4, 0), fore, flags);
        }
    }

    static void DrawGlyph(Graphics g, int x, Rectangle b, bool open, Color c)
    {
        int cy = b.Y + b.Height / 2;
        Point[] p = open ? [new(x + 1, cy - 3), new(x + 10, cy - 3), new(x + 5, cy + 3)] : [new(x + 3, cy - 5), new(x + 3, cy + 4), new(x + 8, cy)];
        var m = g.SmoothingMode;
        g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
        using (var br = new SolidBrush(c)) g.FillPolygon(br, p);
        g.SmoothingMode = m;
    }

    protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }
    protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }

    // ---- raton y teclado
    int IndexAt(Point p) { var it = HitTest(p).Item; return it != null && it.Index < flat.Count ? it.Index : -1; }

    // el triangulo y el boton central, antes que el ListView (que eligiria la fila y arrastraria)
    protected override void WndProc(ref Message m)
    {
        const int LDOWN = 0x201, LDBL = 0x203, MDOWN = 0x207;
        if (m.Msg is LDOWN or LDBL or MDOWN)
        {
            long lp = m.LParam.ToInt64();
            var p = new Point((short)(lp & 0xFFFF), (short)((lp >> 16) & 0xFFFF));
            int i = IndexAt(p);
            if (i >= 0)
            {
                var r = flat[i];
                if (m.Msg == MDOWN) { Focus(); RowMiddleClick?.Invoke(r); return; }
                int x0 = GetItemRect(i).X + 2 + r.Level * Indent;
                if (r.HasKids && p.X >= x0 - 3 && p.X < x0 + Glyph + 2) { Focus(); Toggle(r); return; }
                if (m.Msg == LDBL && r.HasKids) { base.WndProc(ref m); Toggle(r); return; }
            }
        }
        base.WndProc(ref m);
    }

    protected override void OnKeyDown(KeyEventArgs e)
    {
        var r = Selected;
        if (r != null && (e.KeyCode == Keys.Right || e.KeyCode == Keys.Add) && r.HasKids && !r.Expanded) { Expand(r); e.Handled = true; return; }
        if (r != null && (e.KeyCode == Keys.Left || e.KeyCode == Keys.Subtract))
        {
            if (r.Expanded) Collapse(r);
            else if (r.Parent != null) { int i = flat.IndexOf(r.Parent); SelectedIndices.Clear(); SelectedIndices.Add(i); FocusedItem = Items[i]; EnsureVisible(i); }
            e.Handled = true; return;
        }
        base.OnKeyDown(e);
    }

    void InvalidateRow(TTRow r) { int i = flat.IndexOf(r); if (i >= 0) Invalidate(GetItemRect(i)); }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        int i = IndexAt(e.Location);
        var r = i >= 0 ? flat[i] : null;
        if (r == hoverRow) return;
        if (hoverRow != null) InvalidateRow(hoverRow);
        bool had = hoverRow != null;
        hoverRow = r;
        if (r != null) InvalidateRow(r);
        hoverTimer.Stop();
        if (had) RowHover?.Invoke(null);
        if (r != null) hoverTimer.Start();
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        hoverTimer.Stop();
        if (hoverRow != null) { InvalidateRow(hoverRow); hoverRow = null; }
        RowHover?.Invoke(null);
    }

    protected override void Dispose(bool disposing) { if (disposing) { hoverTimer.Dispose(); bold?.Dispose(); } base.Dispose(disposing); }
}
