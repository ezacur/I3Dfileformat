// MainForm.cs -- el explorador (2.0):
//   a la izquierda, UNA tabla que se pliega: paciente > estudio (un .mi3d, o un .i3d suelto) >
//   stacks, con sus columnas (sexo, edad, fecha, estudio, modalidad, plano, tamano, stacks, imagenes,
//   bytes; cada stack con el color de su plano), COMPACTA (una rama de un solo hijo es una fila:
//   paciente › estudio, estudio › stack), y debajo la de UNUSED, igual (lo que estorba: boton
//   central, Supr o clic derecho lo pasa de una a otra; no se dibuja en el navegador; no se guarda);
//   a la derecha, la imagen (corte y tiempo, con su barra de VENTANA / NIVEL), el navegador 3-D (las
//   cajas de los stacks del fichero, en el color de su plano, con el maniqui) y la informacion del
//   stack, con los info.* VISIBLES (los que se leen en la cabecera) separados de los de la parte
//   OCULTA; miniaturas flotantes, lineas de referencia y cursor enlazado.
using System.Globalization;
using System.Text.RegularExpressions;

namespace I3DExplorer;

public sealed class MainForm : Form
{
    readonly ImageList icons = Planes.Icons();
    readonly TreeTable table = new() { Dock = DockStyle.Fill };
    readonly TreeTable unused = new() { Dock = DockStyle.Fill, BackColor = Color.FromArgb(246, 246, 246) };
    readonly ImageView image = new() { Dock = DockStyle.Fill };
    readonly Navigator nav = new() { Dock = DockStyle.Fill };
    readonly ListView info = new() { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true, HeaderStyle = ColumnHeaderStyle.Nonclickable };
    readonly TextBox filter = new() { Dock = DockStyle.Top, PlaceholderText = "filter: key or value (text or regex)" };
    readonly TrackBar kBar = new() { Dock = DockStyle.Fill, Minimum = 0, Maximum = 0, TickStyle = TickStyle.None };
    readonly TrackBar tBar = new() { Dock = DockStyle.Fill, Minimum = 0, Maximum = 0, TickStyle = TickStyle.None };
    readonly Label kLab = new() { Text = "slice", AutoSize = false, Width = 76, Dock = DockStyle.Left, TextAlign = ContentAlignment.MiddleLeft };
    readonly Label tLab = new() { Text = "time", AutoSize = false, Width = 76, Dock = DockStyle.Left, TextAlign = ContentAlignment.MiddleLeft };
    readonly Button play = new() { Text = "▶", Width = 40, Dock = DockStyle.Right };
    readonly ToolStripStatusLabel status = new() { Spring = true, TextAlign = ContentAlignment.MiddleLeft };
    readonly ToolStripStatusLabel progress = new() { TextAlign = ContentAlignment.MiddleRight };
    readonly System.Windows.Forms.Timer cine = new() { Interval = 90 };
    readonly ThumbPopup popup = new();
    readonly ToolStripMenuItem hideId = new("Hide patient identity") { Checked = true, CheckOnClick = true };
    readonly ToolStripMenuItem refOn = new("Reference lines") { Checked = true, CheckOnClick = true };
    readonly ToolStripMenuItem thumbOn = new("Hover thumbnails") { Checked = true, CheckOnClick = true };
    // ventana / nivel
    readonly ToolStripTextBox wBox = new() { Width = 70, ToolTipText = "window width (Enter)" };
    readonly ToolStripTextBox lBox = new() { Width = 70, ToolTipText = "window level, its center (Enter)" };
    readonly ToolStripComboBox preset = new() { DropDownStyle = ComboBoxStyle.DropDownList, AutoSize = false, Size = new Size(240, 23), ToolTipText = "window presets" };
    readonly ToolStripButton invert = new("Invert") { CheckOnClick = true, ToolTipText = "negative" };
    readonly ToolStripButton keepWl = new("Keep") { CheckOnClick = true, ToolTipText = "keep this window when another stack is chosen" };

    readonly List<FileEntry> files = [];
    readonly List<Patient> patients = [];
    bool freshTables;               // recien abierto: plegada a pacientes (salvo uno solo)
    DateTime opened;
    FileEntry? curFile;
    Stack? cur;
    Stack? hoverStack;

    // las columnas de las dos tablas
    static readonly (string h, int w)[] Cols =
    [
        ("Patient › study › stack", 250), ("Sex", 34), ("Age", 46), ("Date", 100), ("Study", 110), ("Mod", 50),
        ("Plane  I×J×K×T", 130), ("Stacks", 50), ("Images", 64), ("Size", 66),
    ];
    const int cName = 0, cSex = 1, cAge = 2, cDate = 3, cStudy = 4, cMod = 5, cPlane = 6, cStacks = 7, cImages = 8, cSize = 9;
    CancellationTokenSource? scan;
    Task? scanTask;
    bool updatingWl;

    static readonly (string name, double w, double l)[] Presets =
    [
        ("Auto (2nd–98th percentile)", double.NaN, 0), ("Full range (min–max)", double.NaN, 1), ("Header (WindowCenter / Width)", double.NaN, 2),
        ("CT soft tissue  400 / 40", 400, 40), ("CT mediastinum  350 / 50", 350, 50), ("CT lung  1500 / −600", 1500, -600),
        ("CT bone  2000 / 300", 2000, 300), ("CT brain  80 / 40", 80, 40), ("CT abdomen  350 / 40", 350, 40),
    ];

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr h, int msg, IntPtr w, IntPtr l);

    public MainForm(string[] args)
    {
        Text = "I3D explorer 2.0";
        Width = 1700; Height = 1000;
        Icon = SystemIcons.Application;
        AllowDrop = true;
        KeyPreview = true;

        // ---- menu
        var menu = new MenuStrip();
        var file = new ToolStripMenuItem("&File");
        file.DropDownItems.Add("Open &file...", null, (_, _) => OpenFileDialog_());
        file.DropDownItems.Add("Open f&older...", null, (_, _) => OpenFolderDialog_());
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add("E&xit", null, (_, _) => Close());
        var view = new ToolStripMenuItem("&View");
        view.DropDownItems.AddRange([hideId, refOn, thumbOn, new ToolStripSeparator()]);
        view.DropDownItems.Add("Reset navigator", null, (_, _) => nav.Reset());
        var look = new ToolStripMenuItem("Look from");
        foreach (var (n, v) in LookSides) look.DropDownItems.Add(n, null, (_, _) => nav.LookFrom(v));
        view.DropDownItems.Add(look);
        menu.Items.AddRange([file, view]);
        hideId.CheckedChanged += (_, _) => FillInfo();
        refOn.CheckedChanged += (_, _) => { if (!refOn.Checked) { image.RefLines.Clear(); image.Invalidate(); } };

        // ---- izquierda: la tabla (paciente > estudio > stack) y la de unused
        var treeMenu = new ContextMenuStrip();
        treeMenu.Opening += (_, e) => TreeMenu(treeMenu, e);
        foreach (var t in new[] { table, unused })
        {
            foreach (var (h, w) in Cols) t.Columns.Add(h, w, h is "Stacks" or "Images" or "Size" ? HorizontalAlignment.Right : HorizontalAlignment.Left);
            t.Icons = icons; t.SmallImageList = icons;
            t.ContextMenuStrip = treeMenu;
        }
        var left = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal };
        left.Panel1.Controls.AddRange([table, Caption("Patients › studies › stacks   (▸ or double click opens; middle button or Delete: move to unused)")]);
        left.Panel2.Controls.AddRange([unused, Caption("Unused   (not drawn in the navigator; middle button or Delete: back to the table)")]);

        // ---- la imagen: barra de ventana/nivel arriba, corte y tiempo abajo
        var wl = new ToolStrip { GripStyle = ToolStripGripStyle.Hidden, Dock = DockStyle.Top };
        foreach (var p in Presets) preset.Items.Add(p.name);
        wl.Items.AddRange([new ToolStripLabel("W"), wBox, new ToolStripLabel("L"), lBox, new ToolStripSeparator(), preset, new ToolStripSeparator(), invert, keepWl]);
        wl.Items.Add(new ToolStripLabel("   left-drag: window (← → width, ↑ ↓ level) · middle: pan · right: zoom · double click: reset") { ForeColor = Color.Gray });
        var bars = new TableLayoutPanel { Dock = DockStyle.Bottom, Height = 70, ColumnCount = 1, RowCount = 2 };
        bars.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
        bars.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
        bars.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        var row1 = new Panel { Dock = DockStyle.Fill }; row1.Controls.AddRange([kBar, kLab]);
        var row2 = new Panel { Dock = DockStyle.Fill }; row2.Controls.AddRange([tBar, play, tLab]);
        bars.Controls.Add(row1, 0, 0); bars.Controls.Add(row2, 0, 1);
        var imgPanel = new Panel { Dock = DockStyle.Fill };
        imgPanel.Controls.AddRange([image, bars, wl]);

        var top = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };
        top.Panel1.Controls.Add(imgPanel);
        top.Panel2.Controls.Add(nav);
        var infoPanel = new Panel { Dock = DockStyle.Fill };
        info.Columns.Add("key", 260); info.Columns.Add("value", 900);
        infoPanel.Controls.AddRange([info, filter]);
        var right = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal };
        right.Panel1.Controls.Add(top);
        right.Panel2.Controls.Add(infoPanel);
        var main = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };
        main.Panel1.Controls.Add(left);
        main.Panel2.Controls.Add(right);
        var strip = new StatusStrip(); strip.Items.AddRange([status, progress]);
        Controls.AddRange([main, strip, menu]);
        MainMenuStrip = menu;
        Load += (_, _) =>
        {
            main.SplitterDistance = 910; left.SplitterDistance = (int)(left.Height * 0.74);
            right.SplitterDistance = (int)(right.Height * 0.62); top.SplitterDistance = (int)(top.Width * 0.55);
        };

        // ---- eventos
        foreach (var t in new[] { table, unused })
        {
            var tt = t;
            t.Expanding += r => FillKids(r, tt == unused);
            t.RowSelected += r => { if (r != null) Select(r); };
            t.RowHover += RowHover;
            t.RowMiddleClick += r => Move_(r, tt);
            t.KeyDown += (_, e) => { if (e.KeyCode == Keys.Delete && tt.Selected is TTRow r) { Move_(r, tt); e.Handled = true; } };
            t.ColumnClick += (_, e) => SortBy(e.Column);
        }
        SortHeaders();
        kBar.Scroll += (_, _) => ShowSlice();
        tBar.Scroll += (_, _) => ShowSlice();
        play.Click += (_, _) => { cine.Enabled = !cine.Enabled && tBar.Maximum > 0; play.Text = cine.Enabled ? "❚❚" : "▶"; };
        cine.Tick += (_, _) => { tBar.Value = tBar.Value == tBar.Maximum ? 0 : tBar.Value + 1; ShowSlice(); };
        image.SliceWheel += d =>
        {
            var b = kBar.Maximum > 0 ? kBar : tBar;
            b.Value = Math.Clamp(b.Value + d, b.Minimum, b.Maximum); ShowSlice();
        };
        image.Hover += ImageHover;
        image.WindowChanged += () => { nav.Image = image.Bitmap; nav.Invalidate(); ShowWl(); };
        wBox.KeyDown += (_, e) => { if (e.KeyCode == Keys.Enter) { ApplyWl(); e.SuppressKeyPress = true; } };
        lBox.KeyDown += (_, e) => { if (e.KeyCode == Keys.Enter) { ApplyWl(); e.SuppressKeyPress = true; } };
        preset.SelectedIndexChanged += (_, _) => { if (!updatingWl) ApplyPreset(preset.SelectedIndex); };
        invert.CheckedChanged += (_, _) => { image.Invert = invert.Checked; image.Redraw(); nav.Image = image.Bitmap; nav.Invalidate(); };
        keepWl.CheckedChanged += (_, _) => image.KeepWindow = keepWl.Checked;
        nav.PlaneHover += ij => { image.Cross = ij; image.Invalidate(); };
        nav.StackHover += s => RefLinesFor(s >= 0 && s < nav.Stacks.Count ? nav.Stacks[s] : null);
        nav.StackClick += s => { if (s < nav.Stacks.Count) SelectStack(nav.Stacks[s]); };
        filter.TextChanged += (_, _) => FillInfo();
        EnableDrop(this);
        KeyDown += OnKey;
        FormClosed += (_, _) => { scan?.Cancel(); popup.Dispose(); };

        string? script = null;
        for (int a = 0; a < args.Length; a++)
            if (args[a] == "--script" && a + 1 < args.Length) { script = args[a + 1]; args = args.Where((_, i) => i != a && i != a + 1).ToArray(); break; }
        if (args.Length > 0) Shown += (_, _) => OpenPaths(args);
        if (script != null) Shown += (_, _) => BeginInvoke(() => RunScript(script));
    }

    static readonly (string, V3)[] LookSides =
    [
        ("Front (anterior)", new V3(0, -1, 0)), ("Back (posterior)", new V3(0, 1, 0)), ("Left", new V3(1, 0, 0)),
        ("Right", new V3(-1, 0, 0)), ("Head", new V3(0, 0, 1)), ("Feet", new V3(0, 0, -1)),
    ];

    static Label Caption(string t) => new() { Text = t, Dock = DockStyle.Top, Height = 20, TextAlign = ContentAlignment.MiddleLeft, BackColor = Color.FromArgb(232, 236, 242), ForeColor = Color.FromArgb(50, 60, 80) };

    // ------------------------------------------------------------------ --script (pruebas, capturas)
    // una orden por linea:  open RUTA | wait | study N | select N | slice K | time T | hover N |
    //   cursor I J | view YAW PITCH | look front|back|left|right|head|feet | unused N | wl W L |
    //   preset N | invert | filter TEXT | expand N|all | collapse | sort COL | shot FICHERO.png |
    //   popupshot FICHERO.png | quit
    // N: el stack N del fichero abierto (1-based, en el orden del fichero); study N: el fichero N de la
    // tabla (en su orden); expand N: el paciente N; COL: la columna, 0-based; K, T, I, J: 1-based
    void RunScript(string path)
    {

        var ci = CultureInfo.InvariantCulture;
        foreach (var raw in File.ReadAllLines(path))
        {
            var w = raw.Trim().Split(' ', 2, StringSplitOptions.RemoveEmptyEntries);
            if (w.Length == 0 || w[0].StartsWith('#')) continue;
            string arg = w.Length > 1 ? w[1] : "";
            var fe = curFile ?? files.FirstOrDefault();
            fe?.Load();
            Stack? Nth() => fe?.Stacks is { } l && int.Parse(arg.Split(' ')[0]) - 1 is int q && q >= 0 && q < l.Count ? l[q] : null;
            try
            {
            switch (w[0])
            {
                case "open": OpenPath(arg); break;
                case "wait": while (scanTask is { IsCompleted: false }) { Application.DoEvents(); Thread.Sleep(20); } Application.DoEvents(); break;
                case "study": { var fl = FileRows(table).Select(r => (FileEntry)r.Tag!).ToList(); int q = int.Parse(arg) - 1; if (q >= 0 && q < fl.Count) GoToFile(fl[q]); break; }
                case "expand":
                    if (arg == "all") foreach (var r in table.Roots) r.Expanded = true;
                    else if (int.Parse(arg) - 1 is int q2 && q2 >= 0 && q2 < table.Roots.Count) table.Roots[q2].Expanded = true;
                    table.Rebuild(); break;
                case "collapse": foreach (var r in table.All()) r.Expanded = false; table.Rebuild(); break;
                case "sort": SortBy(int.Parse(arg)); break;
                case "select": if (Nth() is Stack s1) SelectStack(s1); break;
                case "slice": kBar.Value = Math.Clamp(int.Parse(arg) - 1, 0, kBar.Maximum); ShowSlice(); break;
                case "time": tBar.Value = Math.Clamp(int.Parse(arg) - 1, 0, tBar.Maximum); ShowSlice(); break;
                case "hover":
                    {
                        var s = Nth();
                        RefLinesFor(s); SetNavHover(s);
                        if (s != null && thumbOn.Checked) popup.ShowFor(s.GetThumbnail(), StackText(s), PointToScreen(new Point(table.Right - 40, 300)));
                        break;
                    }
                case "cursor":
                    {
                        var p = arg.Split(' ');
                        double i = double.Parse(p[0], ci) - 1, j = double.Parse(p[1], ci) - 1;
                        ImageHover((i, j)); image.Cross = (i, j); image.Invalidate(); break;
                    }
                case "view": { var p = arg.Split(' '); nav.SetView(double.Parse(p[0], ci), double.Parse(p[1], ci)); break; }
                case "look": { var v = LookSides.FirstOrDefault(x => x.Item1.StartsWith(arg, StringComparison.OrdinalIgnoreCase)); nav.LookFrom(v.Item2); break; }
                case "unused": if (Nth() is Stack s2) { s2.Unused = !s2.Unused; RebuildTables(); RefreshNav(); } break;
                case "wl": { var p = arg.Split(' '); wBox.Text = p[0]; lBox.Text = p[1]; ApplyWl(); break; }
                case "preset": preset.SelectedIndex = int.Parse(arg) - 1; break;
                case "invert": invert.Checked = !invert.Checked; break;
                case "filter": filter.Text = arg; break;
                case "shot": Shot(this, arg); break;
                case "popupshot": if (popup.Visible) Shot(popup, arg); break;
                case "dump": File.AppendAllText(arg, $"table.Selected={table.Selected?.Cell(0)} unused.Selected={unused.Selected?.Cell(0)} cur={cur?.Tag} rows={table.VirtualListSize} unusedRows={unused.VirtualListSize}\n"); break;
                case "stats":      // solo cuentas (para datos reales: ningun nombre)
                    File.AppendAllText(arg, $"files {files.Count} patients {patients.Count} rows {table.VirtualListSize} stacks {files.Sum(f => f.Stacks?.Count ?? 0)} images {files.Sum(f => f.Frames)} errors {files.Count(f => f.Error != null)} ms {(DateTime.Now - opened).TotalMilliseconds:F0} planes " +
                        string.Join(" ", files.Where(f => f.Stacks != null).SelectMany(f => f.Stacks!).GroupBy(s => s.Plane).OrderBy(g => g.Key).Select(g => $"{g.Key}:{g.Count()}")) + $" withPerson {files.Count(f => f.Person.Length > 0)} planeAgree {files.Where(f => f.Stacks != null).SelectMany(f => f.Stacks!).Count(s => s.Info != null && Stack.Text(s.Info, "PlaneName") == s.Plane)} planeDisagree {files.Where(f => f.Stacks != null).SelectMany(f => f.Stacks!).Count(s => s.Info != null && Stack.Text(s.Info, "PlaneName") is { Length: > 0 } p && p != s.Plane)} disagreePairs {string.Join(",", files.Where(f => f.Stacks != null).SelectMany(f => f.Stacks!).Where(s => s.Info != null && Stack.Text(s.Info, "PlaneName") is { Length: > 0 } p && p != s.Plane).GroupBy(s => Stack.Text(s.Info!, "PlaneName") + ">" + s.Plane).Select(g => g.Key + ":" + g.Count()))}\n");
                    break;
                case "quit": Close(); return;
            }
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                // una orden mala del guion no para el explorador (ni abre el dialogo de excepcion)
                status.Text = $"script: {w[0]}: {e.Message}";
                Console.Error.WriteLine(status.Text);
            }
            Application.DoEvents();
        }

    }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);

    // la ventana tal cual se ve (PrintWindow con PW_RENDERFULLCONTENT; DrawToBitmap no pinta la
    // seleccion de un TreeView)
    static void Shot(Control c, string file)
    {
        for (int q = 0; q < 5; q++) { Application.DoEvents(); Thread.Sleep(30); }
        using var b = new Bitmap(c.Width, c.Height);
        if (c is Form f && f.TopLevel && !(c is ThumbPopup))
        {
            // lo que hay en pantalla (PrintWindow no repite el dibujo propio de los nodos del arbol)
            f.TopMost = true; f.Activate(); for (int q = 0; q < 5; q++) { Application.DoEvents(); Thread.Sleep(30); }
            using (var g = Graphics.FromImage(b)) g.CopyFromScreen(f.Location, Point.Empty, f.Size);
            f.TopMost = false;
            b.Save(file, System.Drawing.Imaging.ImageFormat.Png);
            return;
        }
        using (var g = Graphics.FromImage(b))
        {
            IntPtr dc = g.GetHdc();
            bool ok = PrintWindow(c.Handle, dc, 2);
            g.ReleaseHdc(dc);
            if (!ok) c.DrawToBitmap(b, new Rectangle(0, 0, c.Width, c.Height));
        }
        b.Save(file, System.Drawing.Imaging.ImageFormat.Png);
    }

    // ------------------------------------------------------------------ abrir
    void OpenFileDialog_()
    {
        using var d = new OpenFileDialog { Filter = "I3D files (*.i3d;*.mi3d)|*.i3d;*.mi3d|All files|*.*" };
        if (d.ShowDialog(this) == DialogResult.OK) OpenPath(d.FileName);
    }

    void OpenFolderDialog_()
    {
        using var d = new FolderBrowserDialog();
        if (d.ShowDialog(this) == DialogResult.OK) OpenPath(d.SelectedPath);
    }

    public void OpenPath(string p) => OpenPaths([p]);

    static bool IsI3D(string f) => f.EndsWith(".i3d", StringComparison.OrdinalIgnoreCase) || f.EndsWith(".mi3d", StringComparison.OrdinalIgnoreCase);

    /// <summary>Uno o varios ficheros y carpetas (las carpetas, con sus subcarpetas).</summary>
    public void OpenPaths(IReadOnlyList<string> paths)
    {
        scan?.Cancel();
        files.Clear(); patients.Clear();
        curFile = null; cur = null;
        opened = DateTime.Now;
        var all = new List<string>();
        foreach (var p in paths)
        {
            if (Directory.Exists(p))
                all.AddRange(Directory.EnumerateFiles(p, "*.*", new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true }).Where(IsI3D));
            else if (File.Exists(p) && IsI3D(p)) all.Add(p);
        }
        files.AddRange(all.Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(f => f, StringComparer.OrdinalIgnoreCase)
                          .Select(f => new FileEntry { Path = f, IsContainer = f.EndsWith(".mi3d", StringComparison.OrdinalIgnoreCase), Person = FileEntry.PersonOf(f) }));
        // el paciente, del nombre del fichero (se sabe ya, sin leer nada)
        patients.AddRange(files.GroupBy(f => f.Person, StringComparer.OrdinalIgnoreCase).Select(g => new Patient { Person = g.Key, Files = g.ToList() }));
        status.Text = files.Count == 0 ? "no .i3d / .mi3d there" : $"{files.Count} .i3d / .mi3d files, {patients.Count} patients";
        freshTables = true;
        RebuildTables();
        Text = $"I3D explorer 2.0 — {(paths.Count == 1 ? paths[0] : $"{paths.Count} items")}";
        if (files.Count == 1) GoToFile(files[0]);
        Summarize();
    }

    // arrastrar y soltar: en TODA la ventana (cada control tapa al formulario; sin esto solo
    // valdria el borde). Ficheros .i3d / .mi3d y carpetas; varios a la vez
    void EnableDrop(Control c)
    {
        c.AllowDrop = true;
        c.DragEnter += OnDragOver;
        c.DragOver += OnDragOver;
        c.DragDrop += OnDrop;
        foreach (Control k in c.Controls) EnableDrop(k);
    }

    static void OnDragOver(object? sender, DragEventArgs e)
    {
        e.Effect = e.Data?.GetData(DataFormats.FileDrop) is string[] p && p.Any(x => Directory.Exists(x) || IsI3D(x)) ? DragDropEffects.Copy : DragDropEffects.None;
    }

    void OnDrop(object? sender, DragEventArgs e)
    {
        if (e.Data?.GetData(DataFormats.FileDrop) is not string[] p || p.Length == 0) return;
        // fuera del manejador: el Explorador espera a que acabe el drop
        BeginInvoke(() => OpenPaths(p.Where(x => Directory.Exists(x) || IsI3D(x)).ToList()));
    }

    // la tabla de estudios, en otro hilo: cada fichero, su geometria y el info.* de su primer stack
    void Summarize()
    {
        var cts = scan = new CancellationTokenSource();
        var list = files.ToList();
        int done = 0;
        progress.Text = list.Count > 0 ? $"reading 0/{list.Count}" : "";
        scanTask = Task.Run(() =>
        {
            try
            {
                Parallel.ForEach(list, new ParallelOptions { MaxDegreeOfParallelism = 4, CancellationToken = cts.Token }, fe =>
                {
                    fe.Summarize();
                    int d = Interlocked.Increment(ref done);
                    if (IsDisposed || cts.IsCancellationRequested) return;
                    try { BeginInvoke(() =>
                    {
                        if (cts.IsCancellationRequested) return;
                        UpdateFile(fe);
                        if (d == list.Count) RebuildTables();     // ordenada otra vez, con todo leido
                        progress.Text = d == list.Count ? $"{list.Count} files, {list.Sum(f => f.Stacks?.Count ?? 0)} stacks, {list.Sum(f => f.Frames)} images, {list.Sum(f => f.Bytes) / 1e9:F2} GB" : $"reading {d}/{list.Count}";
                    }); } catch (InvalidOperationException) { }
                });
            }
            catch (OperationCanceledException) { }
        });
    }

    static string Size_(long b) => b >= 1L << 30 ? $"{b / (double)(1L << 30):F2} GB" : b >= 1L << 20 ? $"{b / (double)(1L << 20):F1} MB" : $"{b / 1024.0:F0} kB";

    // ------------------------------------------------------------------ las dos tablas
    // paciente > estudio (fichero) > stacks; en la de unused, solo los stacks unused (y sus ficheros y
    // pacientes). Los stacks de un fichero se leen al abrir su fila.
    void RebuildTables()
    {
        foreach (var (t, isUnused) in new[] { (table, false), (unused, true) })
        {
            var open = t.All().Where(r => r.Expanded && r.Tag != null).Select(r => r.Tag!).ToHashSet();
            var sel = t.Selected?.Tag;
            t.Roots.Clear();
            foreach (var p in patients)
            {
                var pr = new TTRow { Tag = p, Image = "patient", HasKids = true };
                foreach (var fe in p.Files)
                {
                    var mine = Mine(fe, isUnused);
                    if (isUnused && (mine == null || mine.Count == 0)) continue;
                    if (!isUnused && mine is { Count: 0 } && fe.Error == null) continue;
                    var fr = new TTRow { Tag = fe };
                    FileCells(fr, fe, mine);
                    fr.Expanded = fr.HasKids && (open.Contains(fe) || isUnused || freshTables && files.Count == 1);
                    if (fr.Expanded) FillKids(fr, isUnused);
                    pr.Kids.Add(fr);
                }
                if (pr.Kids.Count == 0) continue;
                if (pr.Kids.Count == 1)
                {
                    // compacta: el paciente de un solo estudio y su estudio, en una fila
                    var only = pr.Kids[0];
                    only.WithParent = true;
                    FileCells(only, (FileEntry)only.Tag!, Mine((FileEntry)only.Tag!, isUnused));
                    if (only.HasKids && freshTables && patients.Count == 1 && !only.Expanded) { only.Expanded = true; FillKids(only, isUnused); }
                    t.Roots.Add(only);
                    continue;
                }
                PatientCells(pr);
                pr.Expanded = open.Contains(p) || isUnused || freshTables && patients.Count == 1;
                t.Roots.Add(pr);
            }
            SortRows(t.Roots);
            t.Rebuild();
            if (sel != null && t.All().FirstOrDefault(r => ReferenceEquals(r.Tag, sel) || ReferenceEquals(r.Single, sel)) is TTRow back) { t.Reveal(back); t.SelectRow(back); }
        }
        freshTables = false;
    }

    static List<Stack>? Mine(FileEntry fe, bool isUnused) => fe.Stacks?.Where(s => s.Unused == isUnused).ToList();

    // las filas de fichero, en el orden de la tabla (las de un paciente de un solo estudio estan arriba)
    static IEnumerable<TTRow> FileRows(TreeTable t) => t.Roots.SelectMany(p => p.Tag is Patient ? p.Kids : [p]);
    static TTRow? FileRow(TreeTable t, FileEntry fe) => FileRows(t).FirstOrDefault(r => ReferenceEquals(r.Tag, fe));

    // los stacks de una fila de fichero (leyendolo si hace falta; uno solo va en la misma fila)
    static void FillKids(TTRow r, bool isUnused)
    {
        if (r.Tag is not FileEntry fe || r.Kids.Count > 0) return;
        fe.Load();
        var mine = Mine(fe, isUnused)!;
        FileCells(r, fe, mine);
        if (r.HasKids) r.Kids.AddRange(mine.Select(StackRow));
        else r.Expanded = false;
    }

    // el nombre del fichero sin el paciente delante (ya esta en su fila madre)
    static string StudyName(FileEntry fe)
    {
        string n = Path.GetFileName(fe.Path);
        return fe.Person.Length > 0 && n.StartsWith(fe.Person + ".", StringComparison.OrdinalIgnoreCase) ? n[(fe.Person.Length + 1)..] : n;
    }

    static void FileCells(TTRow r, FileEntry fe, List<Stack>? mine)
    {
        // un .mi3d de un solo stack (en esta tabla): compacto, la fila es tambien el stack
        r.Single = fe.Error == null && fe.IsContainer && mine is { Count: 1 } ? mine[0] : null;
        var s0 = !fe.IsContainer && fe.Stacks is { Count: > 0 } l ? l[0] : r.Single;     // un .i3d suelto: la fila es su stack
        r.HasKids = fe.Error == null && fe.IsContainer && r.Single == null && (mine == null || mine.Count > 0);
        r.Image = fe.Error != null ? "warn" : r.HasKids ? "mi3d" : s0?.Plane ?? (fe.IsContainer ? "mi3d" : "i3d");
        string name = (r.WithParent ? (fe.Person.Length > 0 ? fe.Person : "(no patient in the file name)") + "  ›  " : "") + StudyName(fe) +
                      (r.Single != null ? "  ›  " + StackLabel(r.Single) : "");
        r.Stacks = mine?.Count ?? 0;
        r.Images = mine != null ? mine.Sum(s => s.Frames) : fe.Frames;
        r.Bytes = fe.Bytes;
        r.Cells =
        [
            name, fe.Sex, fe.Age, fe.StudyDate, fe.Error != null ? "⚠ " + fe.Error : fe.StudyDescription, fe.Modality,
            s0 != null ? PlaneDims(s0) : "",
            mine == null ? "" : mine.Count != fe.Stacks!.Count ? $"{mine.Count} of {fe.Stacks.Count}" : mine.Count.ToString(),
            r.Images > 0 ? r.Images.ToString() : "", fe.Bytes > 0 ? Size_(fe.Bytes) : "",
        ];
        r.Fore = fe.Error != null ? Color.DarkOrange : null;
    }

    // lo del paciente: lo de sus estudios, junto
    static void PatientCells(TTRow r)
    {
        var p = (Patient)r.Tag!;
        var fs = r.Kids.Select(k => (FileEntry)k.Tag!).ToList();
        var sum = fs.Where(f => f.Summarized).ToList();
        var dates = sum.Select(f => f.StudyDate).Where(d => d.Length > 0).Distinct().Order().ToList();
        static string One(IEnumerable<string> v) { var d = v.Where(x => x.Length > 0).Distinct().ToList(); return d.Count == 1 ? d[0] : d.Count > 1 ? string.Join("/", d) : ""; }
        r.Stacks = r.Kids.Sum(k => k.Stacks); r.Images = r.Kids.Sum(k => k.Images); r.Bytes = r.Kids.Sum(k => k.Bytes);
        r.Cells =
        [
            p.Person.Length > 0 ? p.Person : "(no patient in the file name)", One(sum.Select(f => f.Sex)), One(sum.Select(f => f.Age)),
            dates.Count == 0 ? "" : dates.Count == 1 ? dates[0] : $"{dates[0]} +{dates.Count - 1}",
            fs.Count == 1 ? "1 study" : $"{fs.Count} studies", string.Join(" ", sum.Select(f => f.Modality).Where(m => m.Length > 0).Distinct()),
            "", r.Stacks > 0 ? r.Stacks.ToString() : "", r.Images > 0 ? r.Images.ToString() : "", r.Bytes > 0 ? Size_(r.Bytes) : "",
        ];
        r.Fore = fs.Any(f => f.Error != null) ? Color.DarkOrange : null;
    }

    static TTRow StackRow(Stack s) => new()
    {
        Tag = s, Image = s.Plane, Images = s.Frames,
        Cells = [StackLabel(s), "", "", "", s.Note.Split('\n')[0], "", PlaneDims(s), "", s.Frames.ToString(), ""],
    };

    // un fichero recien leido (en segundo plano): sus celdas y las de su paciente
    void UpdateFile(FileEntry fe)
    {
        foreach (var t in new[] { table, unused })
        {
            if (FileRow(t, fe) is not TTRow fr) continue;
            FileCells(fr, fe, Mine(fe, t == unused));
            if (fr.Parent?.Tag is Patient) PatientCells(fr.Parent);
            t.Invalidate();
        }
    }

    // ordenar: pacientes y estudios por la columna; los stacks, en el orden del fichero salvo por
    // plano, tamano, imagenes o nota
    int sortCol = cName; bool sortAsc = true;
    void SortBy(int col)
    {
        sortAsc = col == sortCol ? !sortAsc : true; sortCol = col;
        SortHeaders();
        RebuildTables();
    }

    void SortHeaders()
    {
        foreach (var t in new[] { table, unused })
            for (int c = 0; c < Cols.Length && c < t.Columns.Count; c++)
                t.Columns[c].Text = Cols[c].h + (c == sortCol ? (sortAsc ? " ▲" : " ▼") : "");
    }

    void SortRows(List<TTRow> l)
    {
        bool stacks = l.Count > 0 && l[0].Tag is Stack;
        if (!stacks || sortCol is cStudy or cPlane or cImages)
        {
            var cmp = Comparer<TTRow>.Create((a, b) => sortCol switch
            {
                cStacks => a.Stacks.CompareTo(b.Stacks),
                cImages => a.Images.CompareTo(b.Images),
                cSize => a.Bytes.CompareTo(b.Bytes),
                _ => string.Compare(a.Cell(sortCol), b.Cell(sortCol), StringComparison.OrdinalIgnoreCase),
            });
            var s = (sortAsc ? l.OrderBy(x => x, cmp) : l.OrderByDescending(x => x, cmp)).ToList();     // estable
            l.Clear(); l.AddRange(s);
        }
        foreach (var r in l) SortRows(r.Kids);
    }

    static string Dims(Stack s) => $"{s.NI}×{s.NJ}×{s.NK}{(s.NT > 1 ? "×" + s.NT : "")}";
    static string StackLabel(Stack s) => (s.Member > 0 ? s.Member + ": " : "") + s.Tag;
    static string PlaneDims(Stack s) => $"{s.Plane,-4}  {Dims(s)}";
    static string StackText(Stack s) => $"{(s.Member > 0 ? s.Member + ": " : "")}{s.Tag}   {s.Plane}  [{Dims(s)}]";

    // de una tabla a la otra: un stack, todos los de un fichero o todos los de un paciente
    void Move_(TTRow? r, TreeTable from)
    {
        if (r == null) return;
        bool toUnused = from == table;
        var fs = r.Tag switch { Patient p => p.Files, FileEntry fe => [fe], _ => new List<FileEntry>() };
        var which = new List<Stack>();
        if (r.Tag is Stack s) which.Add(s);
        foreach (var fe in fs) { fe.Load(); which.AddRange(fe.Stacks!); }
        if (which.Count == 0) return;
        foreach (var q in which) q.Unused = toUnused;
        RebuildTables();
        RefreshNav();
        status.Text = (toUnused ? "moved to unused: " : "moved back to the table: ") + (which.Count == 1 ? "1 stack" : $"{which.Count} stacks");
    }

    void TreeMenu(ContextMenuStrip m, System.ComponentModel.CancelEventArgs e)
    {
        m.Items.Clear();
        var t = m.SourceControl as TreeTable;
        var r = t?.Selected;
        if (t == null || r == null) { e.Cancel = true; return; }
        m.Items.Add(t == table ? "Move to unused" : "Move back to the table", null, (_, _) => Move_(r, t));
        m.Items.Add(new ToolStripSeparator());
        m.Items.Add("Open all patients", null, (_, _) => { foreach (var q in t.Roots) q.Expanded = true; t.Rebuild(); });
        m.Items.Add("Close all (patients only)", null, (_, _) => { foreach (var q in t.All()) q.Expanded = false; t.Rebuild(); });
        string? path = r.Tag is Stack s ? s.Path : r.Tag is FileEntry fe ? fe.Path : null;
        if (path == null) return;
        m.Items.Add(new ToolStripSeparator());
        m.Items.Add("Copy the path", null, (_, _) => Clipboard.SetText(path));
        m.Items.Add("Show in Explorer", null, (_, _) => System.Diagnostics.Process.Start("explorer.exe", $"/select,\"{path}\""));
    }

    // el stack de una fila (y su fichero): un miembro, o el unico de un .i3d
    static (FileEntry?, Stack?) StackOf(TTRow? r)
    {
        if (r?.Tag is Stack s && r.Parent?.Tag is FileEntry pf) return (pf, s);
        if (r?.Tag is FileEntry fs && r.Single != null) return (fs, r.Single);
        if (r?.Tag is FileEntry fe && !fe.IsContainer)
        {
            fe.Load();
            return (fe, fe.Stacks is { Count: > 0 } l ? l[0] : null);
        }
        return (null, null);
    }

    FileEntry? FileOf(Stack s) => files.FirstOrDefault(f => f.Stacks != null && f.Stacks.Contains(s));

    /// <summary>Elige un stack en la tabla en que este (abriendo su paciente y su fichero).</summary>
    void SelectStack(Stack s)
    {
        var fe = FileOf(s);
        var t = s.Unused ? unused : table;
        TTRow? row = null;
        if (fe != null && FileRow(t, fe) is TTRow fr)
        {
            if (!fe.IsContainer || ReferenceEquals(fr.Single, s)) row = fr;
            else { FillKids(fr, t == unused); row = fr.Kids.FirstOrDefault(k => ReferenceEquals(k.Tag, s)); }
        }
        if (row != null) { t.Reveal(row); t.SelectRow(row); }
        if (fe != null && cur != s) Select(fe, s);
    }

    void GoToFile(FileEntry fe)
    {
        fe.Load();
        var first = fe.Stacks?.FirstOrDefault(s => !s.Unused) ?? fe.Stacks?.FirstOrDefault();
        if (first != null) SelectStack(first);
        else if (FileRow(table, fe) is TTRow r) { table.Reveal(r); table.SelectRow(r); }
    }

    // ------------------------------------------------------------------ elegir
    // una fila: un stack lo muestra; un estudio (.mi3d), su primer stack (y la fila sigue en el
    // estudio); un paciente, nada
    void Select(TTRow r)
    {
        var (fe, s) = StackOf(r);
        if (r.Tag is FileEntry f && f.IsContainer && r.Single == null)
        {
            fe = f; f.Load();
            s = f.Stacks?.FirstOrDefault(q => !q.Unused) ?? f.Stacks?.FirstOrDefault();
        }
        if (fe?.Error != null) { status.Text = "⚠ " + fe.Error; return; }
        if (s != null && fe != null && s != cur) Select(fe, s);
    }

    void Select(FileEntry fe, Stack s)
    {
        UseWaitCursor = true;
        try { s.LoadData(); s.GetInfo(); }
        catch (Exception e) { status.Text = "⚠ " + e.Message; UseWaitCursor = false; return; }
        UseWaitCursor = false;
        cine.Enabled = false; play.Text = "▶";
        if (!ReferenceEquals(fe, curFile)) hoverStack = null;
        curFile = fe; cur = s;
        kBar.Maximum = Math.Max(0, s.NK - 1); kBar.Value = (s.NK - 1) / 2; kBar.Enabled = s.NK > 1;
        int nt = s.FirstFrameOnly ? 1 : s.NT;
        tBar.Maximum = Math.Max(0, nt - 1); tBar.Value = 0; tBar.Enabled = nt > 1; play.Enabled = nt > 1;
        RefreshNav();
        image.RefLines.Clear(); image.Cross = null;
        ShowSlice(true);
        if (!keepWl.Checked) { updatingWl = true; preset.SelectedIndex = 0; updatingWl = false; }
        ShowWl();
        FillInfo();
    }

    // el navegador: los stacks no unused del fichero elegido
    void RefreshNav()
    {
        if (curFile?.Stacks == null) { nav.SetStacks([]); return; }
        var list = curFile.Stacks.Where(s => !s.Unused).ToList();
        nav.SetStacks(list);
        nav.Selected = cur != null ? list.IndexOf(cur) : -1;
        nav.Invalidate();
    }

    void ShowSlice(bool reset = false)
    {
        if (cur == null) return;
        kLab.Text = $"slice {kBar.Value + 1}/{cur.NK}";
        tLab.Text = $"time {tBar.Value + 1}/{(cur.FirstFrameOnly ? 1 : cur.NT)}";
        image.Display(cur, kBar.Value, tBar.Value, reset);
        nav.Image = image.Bitmap; nav.ImageStack = cur; nav.ImageK = kBar.Value;
        nav.Invalidate();
        if (hoverStack != null) RefLinesFor(hoverStack);
    }

    void OnKey(object? sender, KeyEventArgs e)
    {
        if (cur == null || table.Focused || unused.Focused || filter.Focused || wBox.Focused || lBox.Focused) return;
        if (e.KeyCode == Keys.Up || e.KeyCode == Keys.Down) { var b = kBar.Maximum > 0 ? kBar : tBar; b.Value = Math.Clamp(b.Value + (e.KeyCode == Keys.Up ? 1 : -1), 0, b.Maximum); ShowSlice(); e.Handled = true; }
        if (e.KeyCode == Keys.Left || e.KeyCode == Keys.Right) { tBar.Value = Math.Clamp(tBar.Value + (e.KeyCode == Keys.Right ? 1 : -1), 0, tBar.Maximum); ShowSlice(); e.Handled = true; }
        if (e.KeyCode == Keys.Space) { play.PerformClick(); e.Handled = true; }
    }

    // ------------------------------------------------------------------ ventana / nivel
    void ShowWl()
    {
        var (lo, hi) = image.Window;
        updatingWl = true;
        wBox.Text = (hi - lo).ToString("G5", CultureInfo.InvariantCulture);
        lBox.Text = ((hi + lo) / 2).ToString("G5", CultureInfo.InvariantCulture);
        updatingWl = false;
    }

    void ApplyWl()
    {
        if (!double.TryParse(wBox.Text.Replace(',', '.'), NumberStyles.Float, CultureInfo.InvariantCulture, out double w) ||
            !double.TryParse(lBox.Text.Replace(',', '.'), NumberStyles.Float, CultureInfo.InvariantCulture, out double l) || !(w > 0))
        { status.Text = "W and L: numbers, W > 0"; ShowWl(); return; }
        image.SetWindow((float)(l - w / 2), (float)(l + w / 2));
    }

    void ApplyPreset(int q)
    {
        if (cur?.Data == null || q < 0) return;
        var (_, w, l) = Presets[q];
        if (!double.IsNaN(w)) { image.SetWindow((float)(l - w / 2), (float)(l + w / 2)); return; }
        switch ((int)l)
        {
            case 0: image.SetWindow(cur.Window.lo, cur.Window.hi); break;
            case 1: { var (a, b) = Stack.Percentiles(cur.Data, 0, 1); image.SetWindow(a, b); break; }
            case 2:
                {
                    var i = cur.GetInfo();
                    if (double.TryParse(Stack.Text(i, "WindowCenter"), NumberStyles.Float, CultureInfo.InvariantCulture, out double c) &&
                        double.TryParse(Stack.Text(i, "WindowWidth"), NumberStyles.Float, CultureInfo.InvariantCulture, out double ww) && ww > 0)
                        image.SetWindow((float)(c - ww / 2), (float)(c + ww / 2));
                    else status.Text = "this stack has no info.WindowCenter / WindowWidth";
                    break;
                }
        }
    }

    // ------------------------------------------------------------------ enlazados
    void ImageHover((double i, double j)? ij)
    {
        if (cur == null) return;
        if (ij is not var (i, j)) { nav.Dot = null; nav.Invalidate(); return; }
        var w = cur.World(i, j, kBar.Value);
        nav.Dot = w; nav.Invalidate();
        int ii = (int)Math.Round(i), jj = (int)Math.Round(j);
        string v = "";
        if (ii >= 0 && jj >= 0 && ii < cur.NI && jj < cur.NJ)
            v = cur.NC == 3 ? $"({cur.Value(ii, jj, kBar.Value, tBar.Value, 0):G5}, {cur.Value(ii, jj, kBar.Value, tBar.Value, 1):G5}, {cur.Value(ii, jj, kBar.Value, tBar.Value, 2):G5})"
                            : cur.Value(ii, jj, kBar.Value, tBar.Value).ToString("G6");
        status.Text = $"i {ii + 1}  j {jj + 1}  k {kBar.Value + 1}  t {tBar.Value + 1}    value {v}    patient (LPS) {w.X:F1}, {w.Y:F1}, {w.Z:F1} mm";
    }

    void RowHover(TTRow? n)
    {
        var (_, s) = StackOf(n);
        if (s == null) { popup.Hide(); popup.Clear(); RefLinesFor(null); SetNavHover(null); return; }
        RefLinesFor(s);
        SetNavHover(s);
        if (thumbOn.Checked) popup.ShowFor(s.GetThumbnail(), StackText(s), Cursor.Position);
    }

    void SetNavHover(Stack? s)
    {
        int h = -1;
        if (s != null) for (int q = 0; q < nav.Stacks.Count; q++) if (ReferenceEquals(nav.Stacks[q], s)) h = q;
        if (nav.Hovered != h) { nav.Hovered = h; nav.Invalidate(); }
    }

    // donde cortan el corte mostrado los planos de otro stack (hasta 40 de ellos)
    void RefLinesFor(Stack? other)
    {
        hoverStack = other;
        image.RefLines.Clear();
        if (refOn.Checked && cur != null && other != null && !ReferenceEquals(other, cur) && other.Path == cur.Path)   // del mismo fichero: el mismo estudio
        {
            var c = cur.PlaneCorners(kBar.Value);
            V3 n = (c[1] - c[0]).Cross(c[3] - c[0]).Unit, p0 = c[0];
            int nk = other.NK, step = Math.Max(1, (nk + 39) / 40);
            for (int k = 0; k < nk; k += step)
            {
                var q = other.PlaneCorners(k);
                var pts = new List<V3>();
                for (int e = 0; e < 4; e++)
                {
                    V3 a = q[e], b = q[(e + 1) % 4];
                    double da = (a - p0).Dot(n), db = (b - p0).Dot(n);
                    if ((da <= 0 && db > 0) || (da > 0 && db <= 0)) pts.Add(a + (da / (da - db)) * (b - a));
                }
                if (pts.Count < 2) continue;
                var (i0, j0, _) = cur.Index(pts[0]);
                var (i1, j1, _) = cur.Index(pts[1]);
                if (Clip(ref i0, ref j0, ref i1, ref j1, -0.5, -0.5, cur.NI - 0.5, cur.NJ - 0.5)) image.RefLines.Add((i0, j0, i1, j1));
            }
            image.RefColor = Planes.ColorOf(other.Plane);
        }
        image.Invalidate();
    }

    // Liang-Barsky: el segmento dentro del rectangulo
    static bool Clip(ref double x0, ref double y0, ref double x1, ref double y1, double xmin, double ymin, double xmax, double ymax)
    {
        double t0 = 0, t1 = 1, dx = x1 - x0, dy = y1 - y0;
        foreach (var (p, q) in new[] { (-dx, x0 - xmin), (dx, xmax - x0), (-dy, y0 - ymin), (dy, ymax - y0) })
        {
            if (p == 0) { if (q < 0) return false; continue; }
            double r = q / p;
            if (p < 0) { if (r > t1) return false; if (r > t0) t0 = r; }
            else { if (r < t0) return false; if (r < t1) t1 = r; }
        }
        double nx0 = x0 + t0 * dx, ny0 = y0 + t0 * dy, nx1 = x0 + t1 * dx, ny1 = y0 + t1 * dy;
        x0 = nx0; y0 = ny0; x1 = nx1; y1 = ny1;
        return true;
    }

    // ------------------------------------------------------------------ informacion
    static readonly Regex Identity = new(
        @"^(PatientName|PatientID|OtherPatientIDs\w*|IssuerOfPatientID|xPerson|xPersonHash|OtherPatientNames|PatientBirthName|PatientMotherBirthName|PatientBirthDate|PatientBirthTime|xPatientBirthDatenum|PatientAddress|PatientTelephoneNumbers|InstitutionAddress|\w*Physician\w*|OperatorsName|\w*PerformingPhysician\w*|PersonName)$",
        RegexOptions.IgnoreCase);

    void FillInfo()
    {
        info.BeginUpdate();
        info.Items.Clear(); info.Groups.Clear();
        if (cur == null) { info.EndUpdate(); return; }
        var s = cur;
        var all = s.GetInfo();
        int nv = all.Keys.Count(k => s.VisibleKeys.Contains(k) && !s.IsI3Db), nh = all.Count - nv;
        var gS = info.Groups.Add("stack", "Stack");
        var gN = info.Groups.Add("notes", "Notes (in the .mi3d)");
        var gV = info.Groups.Add("visible", $"info.* VISIBLE — human-readable in the header ({nv})");
        var gH = info.Groups.Add("hidden", s.IsI3Db ? $"info.* HIDDEN — the whole header is hidden: I3Db ({nh})" : $"info.* HIDDEN — in the <hidden> part, compressed: not readable as text ({nh})");
        Regex? re = null;
        try { if (filter.Text.Length > 0) re = new Regex(filter.Text, RegexOptions.IgnoreCase); } catch { }
        void Row(ListViewGroup g, string k, string v, Color? fore = null)
        {
            if (filter.Text.Length > 0 && !(re?.IsMatch(k) ?? false) && !(re?.IsMatch(v) ?? false) &&
                k.IndexOf(filter.Text, StringComparison.OrdinalIgnoreCase) < 0 && v.IndexOf(filter.Text, StringComparison.OrdinalIgnoreCase) < 0) return;
            var it = new ListViewItem([k, v], g);
            if (fore is Color c) it.ForeColor = c;
            info.Items.Add(it);
        }
        Row(gS, "file", s.Path);
        if (s.Member > 0) Row(gS, "member", $"{s.Member}: {s.Tag}");
        Row(gS, "plane", $"{s.Plane}  ({Planes.Meaning(s.Plane)}, from the transform)" + (Stack.Text(all, "PlaneName") is { Length: > 0 } pn && pn != s.Plane ? $"   info.PlaneName: {pn}" : ""), Planes.ColorOf(s.Plane));
        Row(gS, "data", s.Summary() + $"   {s.Frames} images" + (s.FirstFrameOnly ? "   (only the first instant read: the file is large)" : ""));
        Row(gS, "X (i)", Grid(s.X)); Row(gS, "Y (j)", Grid(s.Y)); Row(gS, "Z (k)", Grid(s.Z)); Row(gS, "T (t)", Grid(s.T));
        for (int r = 0; r < 3; r++) Row(gS, r == 0 ? "transform" : "", $"{s.A[r, 0],12:G6} {s.A[r, 1],12:G6} {s.A[r, 2],12:G6} {s.A[r, 3],12:G6}");
        Row(gS, "window", $"{s.Window.lo:G5} .. {s.Window.hi:G5} (2nd–98th percentile)");
        Row(gS, "header", s.IsI3Db ? "I3Db: all of it hidden (compressed and obfuscated)" : s.HasHiddenPart ? $"{nv} info.* visible, {nh} in the <hidden> part" : "all of it visible (no <hidden> part)");
        if (s.Note.Length > 0) foreach (var l in s.Note.Split('\n')) Row(gN, "", l);
        var hiddenColor = Color.FromArgb(120, 100, 150);
        foreach (var (k, v) in all)
        {
            bool vis = s.VisibleKeys.Contains(k) && !s.IsI3Db;
            string val = hideId.Checked && Identity.IsMatch(k) ? "(hidden: View > Hide patient identity)" : Text_(v);
            Row(vis ? gV : gH, k, val, vis ? null : hiddenColor);
        }
        info.EndUpdate();
    }

    static string Grid(double[] g)
    {
        if (g.Length == 0) return "";
        if (g.Length == 1) return $"1 value: {g[0]:G8}";
        double s = (g[^1] - g[0]) / (g.Length - 1);
        bool uni = g.Select((v, i) => Math.Abs(v - (g[0] + i * s))).Max() <= 1e-6 * Math.Max(1, Math.Abs(s));
        return uni ? $"{g.Length} values: {g[0]:G8} : {s:G8} : {g[^1]:G8}" : $"{g.Length} values, non-uniform: {g[0]:G8} .. {g[^1]:G8}";
    }

    static string Text_(object v) => v switch
    {
        double[] d => string.Join("  ", d.Take(24).Select(x => x.ToString("G8"))) + (d.Length > 24 ? $"  ... ({d.Length})" : ""),
        string[] t when t.Length == 1 => t[0],
        string[] t => $"[{t.Length}]  " + string.Join("  |  ", t.Take(8)) + (t.Length > 8 ? "  ..." : ""),
        string s => s,
        _ => v?.ToString() ?? "",
    };
}
