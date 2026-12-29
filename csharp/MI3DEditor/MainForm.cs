// MainForm.cs -- el MI3D Editor: a la izquierda las PAGINAS (los miembros, con su miniatura);
// en el centro la pagina elegida (corte y tiempo); a la derecha su etiqueta y nota, sus
// atributos editables, el navegador 3D y lo comun a todas. Toda operacion va por Document,
// y Document por la DLL.
using System.Globalization;
using System.Text;
using I3D;
using I3DExplorer;

namespace MI3DEditor;

public sealed class MainForm : Form
{
    Document? doc;
    Page? cur;
    readonly string[] args;

    readonly ListView pages = new() { Dock = DockStyle.Fill, View = View.LargeIcon, AllowDrop = true, HideSelection = false, MultiSelect = true };
    readonly ImageList thumbs = new() { ImageSize = new Size(128, 128), ColorDepth = ColorDepth.Depth32Bit };
    readonly ImageView image = new() { Dock = DockStyle.Fill };
    readonly TrackBar kBar = new() { Dock = DockStyle.Fill, TickStyle = TickStyle.None };
    readonly TrackBar tBar = new() { Dock = DockStyle.Fill, TickStyle = TickStyle.None };
    readonly Label kLbl = new() { Text = "slice", AutoSize = true, Anchor = AnchorStyles.Left };
    readonly Label tLbl = new() { Text = "time", AutoSize = true, Anchor = AnchorStyles.Left };
    readonly Navigator nav = new() { Dock = DockStyle.Fill };
    readonly TextBox tagBox = new() { Dock = DockStyle.Top };
    readonly TextBox noteBox = new() { Dock = DockStyle.Fill, Multiline = true, ScrollBars = ScrollBars.Vertical, AcceptsReturn = true };
    readonly DataGridView grid = new()
    {
        Dock = DockStyle.Fill, AllowUserToAddRows = true, AllowUserToDeleteRows = false, RowHeadersVisible = false,
        AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill, SelectionMode = DataGridViewSelectionMode.CellSelect,
        BackgroundColor = SystemColors.Window, BorderStyle = BorderStyle.None
    };
    readonly TextBox common = new() { Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Both, WordWrap = false, Font = new Font("Consolas", 9f) };
    readonly ToolStripStatusLabel status = new() { Spring = true, TextAlign = ContentAlignment.MiddleLeft };

    public MainForm(string[] a)
    {
        args = a;
        Text = "MI3D Editor";
        Size = new Size(1500, 950);
        StartPosition = FormStartPosition.CenterScreen;
        KeyPreview = true;

        // ---- menu
        var menu = new MenuStrip();
        var file = new ToolStripMenuItem("&File");
        file.DropDownItems.Add(Item("&Open…", Keys.Control | Keys.O, OpenDialog));
        file.DropDownItems.Add("&New from .i3d files…", null, (_, _) => NewDialog());
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add(Item("&Save", Keys.Control | Keys.S, () => Save(false)));
        file.DropDownItems.Add(Item("Save &as…", Keys.Control | Keys.Shift | Keys.S, () => Save(true)));
        file.DropDownItems.Add("&Revert to saved", null, (_, _) => Revert());
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add("&Close", null, (_, _) => CloseDoc());
        file.DropDownItems.Add("E&xit", null, (_, _) => Close());
        var page = new ToolStripMenuItem("&Page");
        page.DropDownItems.Add(Item("&Insert pages (.i3d / .mi3d)…", Keys.Control | Keys.I, InsertDialog));
        page.DropDownItems.Add(Item("&Extract page to .i3d…", Keys.Control | Keys.E, ExtractDialog));
        // Supr, solo con la lista de paginas enfocada (2026-12-28, ZD113: como atajo del menu, en la
        // nota o en una celda no borraba el caracter)
        page.DropDownItems.Add(new ToolStripMenuItem("&Delete pages", null, (_, _) => DeletePages()) { ShortcutKeyDisplayString = "Del" });
        page.DropDownItems.Add(new ToolStripSeparator());
        page.DropDownItems.Add(Item("Move &up", Keys.Control | Keys.Up, () => MovePages(-1)));
        page.DropDownItems.Add(Item("Move do&wn", Keys.Control | Keys.Down, () => MovePages(+1)));
        page.DropDownItems.Add(Item("Move to &first", Keys.Control | Keys.Home, () => MovePages(int.MinValue)));
        page.DropDownItems.Add(Item("Move to &last", Keys.Control | Keys.End, () => MovePages(int.MaxValue)));
        var tools = new ToolStripMenuItem("&Tools");
        tools.DropDownItems.Add("&Anonymize all pages with a profile…", null, (_, _) => AnonymizeDialog());
        tools.DropDownItems.Add("Page &header…", null, (_, _) => ShowHeader(false));
        tools.DropDownItems.Add("&Container header…", null, (_, _) => ShowHeader(true));
        var view = new ToolStripMenuItem("&View");
        view.DropDownItems.Add("&Reset navigator", null, (_, _) => nav.Reset());
        menu.Items.AddRange([file, page, tools, view]);
        MainMenuStrip = menu;

        var bar = new ToolStrip { GripStyle = ToolStripGripStyle.Hidden };
        bar.Items.Add(Btn("Open", OpenDialog)); bar.Items.Add(Btn("Save", () => Save(false)));
        bar.Items.Add(new ToolStripSeparator());
        bar.Items.Add(Btn("Insert…", InsertDialog)); bar.Items.Add(Btn("Extract…", ExtractDialog)); bar.Items.Add(Btn("Delete", DeletePages));
        bar.Items.Add(Btn("▲", () => MovePages(-1))); bar.Items.Add(Btn("▼", () => MovePages(+1)));

        // ---- izquierda: las paginas
        pages.LargeImageList = thumbs;
        pages.SelectedIndexChanged += (_, _) => { if (pages.SelectedIndices.Count == 1) Select(pages.SelectedIndices[0]); };
        pages.KeyDown += (_, e) => { if (e.KeyData == Keys.Delete) { e.Handled = true; DeletePages(); } };
        pages.ItemDrag += (_, e) => DoDragDrop(new DataObject("MI3DPages", pages.SelectedIndices.Cast<int>().ToArray()), DragDropEffects.Move);
        pages.DragOver += PagesDragOver;
        pages.DragLeave += (_, _) => pages.InsertionMark.Index = -1;
        pages.DragDrop += PagesDragDrop;
        var left = new Panel { Dock = DockStyle.Fill };
        left.Controls.Add(pages);
        left.Controls.Add(Caption("Pages   (drag to reorder; drop .i3d / .mi3d files to insert; Delete removes)"));

        // ---- centro: la imagen y sus barras
        var bars = new TableLayoutPanel { Dock = DockStyle.Bottom, Height = 76, ColumnCount = 2, RowCount = 2, Padding = new Padding(4) };
        bars.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 110)); bars.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        bars.RowStyles.Add(new RowStyle(SizeType.Percent, 50)); bars.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
        bars.Controls.Add(kLbl, 0, 0); bars.Controls.Add(kBar, 1, 0); bars.Controls.Add(tLbl, 0, 1); bars.Controls.Add(tBar, 1, 1);
        kBar.ValueChanged += (_, _) => ShowImage(false);
        tBar.ValueChanged += (_, _) => ShowImage(false);
        image.SliceWheel += d => { if (kBar.Maximum > 0) kBar.Value = Math.Clamp(kBar.Value + d, 0, kBar.Maximum); };
        image.WindowChanged += () => { nav.Image = image.Bitmap; nav.Invalidate(); };
        var center = new Panel { Dock = DockStyle.Fill };
        center.Controls.Add(image); center.Controls.Add(bars);

        // ---- derecha: pagina, atributos, navegador, comun
        var tabs = new TabControl { Dock = DockStyle.Fill };
        var tPage = new TabPage("Page");
        var applyLabel = new Button { Text = "Apply tag and note", Dock = DockStyle.Bottom, Height = 32 };
        applyLabel.Click += (_, _) => ApplyLabel();
        tPage.Controls.Add(noteBox);
        tPage.Controls.Add(Caption("Note (shown in the container header; several lines)"));
        tPage.Controls.Add(tagBox);
        tPage.Controls.Add(Caption("Tag"));
        tPage.Controls.Add(applyLabel);
        var tAttr = new TabPage("Attributes");
        BuildGrid();
        var abar = new FlowLayoutPanel { Dock = DockStyle.Bottom, Height = 38, FlowDirection = FlowDirection.LeftToRight };
        var bApply = new Button { Text = "Apply", Width = 90 }; bApply.Click += (_, _) => ApplyAttributes(false);
        var bPrev = new Button { Text = "Preview", Width = 90 }; bPrev.Click += (_, _) => ApplyAttributes(true);
        var bUndo = new Button { Text = "Discard edits", Width = 110 }; bUndo.Click += (_, _) => FillGrid();
        abar.Controls.AddRange([bApply, bPrev, bUndo]);
        tAttr.Controls.Add(grid); tAttr.Controls.Add(abar);
        tAttr.Controls.Add(Caption("Value: text, numbers or DICOM JSON. Double-click a value to edit it in a window. Last row: add."));
        var tNav = new TabPage("Navigator"); tNav.Controls.Add(nav);
        var tCommon = new TabPage("Common to all pages"); tCommon.Controls.Add(common);
        tabs.TabPages.AddRange([tAttr, tPage, tNav, tCommon]);
        nav.StackClick += s => { if (s >= 0 && s < pages.Items.Count) { pages.SelectedIndices.Clear(); pages.SelectedIndices.Add(s); pages.EnsureVisible(s); } };

        var split2 = new SplitContainer { Dock = DockStyle.Fill, FixedPanel = FixedPanel.Panel2 };
        split2.Panel1.Controls.Add(center); split2.Panel2.Controls.Add(tabs);
        var split1 = new SplitContainer { Dock = DockStyle.Fill, FixedPanel = FixedPanel.Panel1 };
        split1.Panel1.Controls.Add(left); split1.Panel2.Controls.Add(split2);
        // los repartos, cuando la ventana ya tiene su tamano (antes, WinForms los recorta)
        // y dentro de lo que cabe: en una ventana estrecha, un valor fijo es una excepcion (2026-12-29, ZD116)
        static void Reparte(SplitContainer s, int d)
        {
            int min = s.Panel1MinSize, max = s.Width - s.Panel2MinSize - s.SplitterWidth;
            if (max >= min) s.SplitterDistance = Math.Clamp(d, min, max);
        }
        Load += (_, _) => { Reparte(split1, 310); Reparte(split2, Math.Max(300, split2.Width - 560)); };

        var st = new StatusStrip(); st.Items.Add(status);
        Controls.Add(split1); Controls.Add(bar); Controls.Add(menu); Controls.Add(st);

        AllowDrop = true;
        DragEnter += (_, e) => { if (doc == null && e.Data?.GetDataPresent(DataFormats.FileDrop) == true) e.Effect = DragDropEffects.Copy; };
        DragDrop += (_, e) => { if (doc == null && e.Data?.GetData(DataFormats.FileDrop) is string[] f) OpenFiles(Filter(f)); };
        FormClosing += (_, e) => { if (!AskSave()) e.Cancel = true; else doc?.Dispose(); };
        Shown += (_, _) => Startup();
        UpdateUi();
    }

    // ---------------------------------------------------------------- utilidades de interfaz
    static ToolStripMenuItem Item(string text, Keys keys, Action a) => new(text, null, (_, _) => a()) { ShortcutKeys = keys };
    static ToolStripButton Btn(string text, Action a) { var b = new ToolStripButton(text); b.Click += (_, _) => a(); return b; }
    static Label Caption(string t) => new() { Text = t, Dock = DockStyle.Top, Height = 22, ForeColor = Color.DimGray, Padding = new Padding(3, 4, 0, 0) };
    static string[] Filter(string[] f) => f.Where(x => x.EndsWith(".i3d", StringComparison.OrdinalIgnoreCase) || x.EndsWith(".mi3d", StringComparison.OrdinalIgnoreCase)).ToArray();

    bool Try(Action a, string what)
    {
        try { Cursor = Cursors.WaitCursor; a(); return true; }
        catch (Exception e) { MessageBox.Show(this, e.Message, "MI3D Editor: " + what, MessageBoxButtons.OK, MessageBoxIcon.Warning); return false; }
        finally { Cursor = Cursors.Default; }
    }

    void UpdateUi()
    {
        Text = doc == null ? "MI3D Editor" : "MI3D Editor — " + doc.Title;
        if (doc != null) status.Text = $"{doc.Pages.Count} pages" + (doc.Dirty ? "  ·  unsaved changes (the original is untouched until Save)" : "");
    }

    // ---------------------------------------------------------------- abrir, guardar
    void Startup()
    {
        var files = new List<string>(); int sel = 1; string? shot = null, script = null;
        for (int i = 0; i < args.Length; i++)
        {
            if (args[i] == "--select" && i + 1 < args.Length) sel = int.Parse(args[++i], CultureInfo.InvariantCulture);
            else if (args[i] == "--shot" && i + 1 < args.Length) shot = args[++i];
            else if (args[i] == "--script" && i + 1 < args.Length) script = args[++i];
            else files.Add(args[i]);
        }
        if (files.Count > 0) OpenFiles(files.ToArray(), sync: shot != null || script != null);
        if (doc != null && sel >= 1 && sel <= pages.Items.Count) { pages.SelectedIndices.Clear(); pages.SelectedIndices.Add(sel - 1); }
        if (script != null) { RunScript(script); return; }
        if (shot != null)
        {
            Application.DoEvents();
            using var b = new Bitmap(Width, Height);
            DrawToBitmap(b, new Rectangle(0, 0, Width, Height));
            b.Save(shot);
            doc?.Dispose(); doc = null;
            Close();
        }
    }

    /// <summary>--script FILE (pruebas y capturas): una orden por linea, con las MISMAS funciones
    /// que los menus; paginas 1-based. Lo que pasa, a FILE.log (el estado tras cada orden).
    ///   select N | move N TO | delete N | insert FICHERO AT | extract N FICHERO
    ///   edit N ORDEN[; ORDEN...]   (el guion de i3d_edit)   | relabel N ETIQUETA | NOTA
    ///   tab NOMBRE | save FICHERO | shot FICHERO.png | quit</summary>
    void RunScript(string file)
    {
        var log = new StringBuilder();
        void State() => log.AppendLine("   pages: " + (doc == null ? "-" : string.Join(" | ", doc.Pages.Select((p, i) => $"{i + 1}:{p.Tag}"))) + (doc?.Dirty == true ? "  (dirty)" : ""));
        Page Pg(string s) => doc!.Pages[int.Parse(s, CultureInfo.InvariantCulture) - 1];
        foreach (var raw in File.ReadAllLines(file))
        {
            var l = raw.Trim();
            if (l.Length == 0 || l[0] == '#') continue;
            log.AppendLine("> " + l);
            int sp = l.IndexOf(' ');
            string cmd = sp < 0 ? l : l[..sp], rest = sp < 0 ? "" : l[(sp + 1)..].Trim();
            try
            {
                switch (cmd)
                {
                    case "select": pages.SelectedIndices.Clear(); pages.SelectedIndices.Add(int.Parse(rest) - 1); Application.DoEvents(); break;
                    case "move":
                        {
                            var a = rest.Split(' '); var list = doc!.Pages.ToList(); var p = list[int.Parse(a[0]) - 1];
                            list.Remove(p); list.Insert(int.Parse(a[1]) - 1, p); doc.Reorder(list); Refill(int.Parse(a[1]) - 1, true); break;
                        }
                    case "delete": doc!.Delete([Pg(rest)]); Refill(0, true); break;
                    case "insert": { int k = rest.LastIndexOf(' '); doc!.Insert([rest[..k].Trim('"')], int.Parse(rest[(k + 1)..]) - 1); Refill(0, true); break; }
                    case "extract": { int k = rest.IndexOf(' '); doc!.Extract(Pg(rest[..k]), rest[(k + 1)..].Trim('"')); break; }
                    case "edit":
                        {
                            int k = rest.IndexOf(' ');
                            var ch = doc!.Edit(Pg(rest[..k]), string.Join("\n", rest[(k + 1)..].Split(';').Select(x => x.Trim())));
                            log.AppendLine("   changed: " + string.Join(", ", ch.Select(Describe)));
                            Refill(0, true); break;
                        }
                    case "relabel":
                        {
                            int k = rest.IndexOf(' '); var tn = rest[(k + 1)..].Split('|');
                            doc!.Relabel(Pg(rest[..k]), tn[0].Trim(), tn.Length > 1 ? tn[1].Trim().Replace("\\n", "\n") : ""); Refill(0, true); break;
                        }
                    case "tab": foreach (var tc in AllControls(this).OfType<TabControl>()) foreach (TabPage tp in tc.TabPages) if (tp.Text.StartsWith(rest, StringComparison.OrdinalIgnoreCase)) tc.SelectedTab = tp; Application.DoEvents(); break;
                    case "save": doc!.Save(rest.Trim('"')); Refill(0, true); break;
                    case "shot":
                        {
                            Application.DoEvents();
                            using var b = new Bitmap(Width, Height); DrawToBitmap(b, new Rectangle(0, 0, Width, Height)); b.Save(rest.Trim('"')); break;
                        }
                    case "quit": break;
                    default: log.AppendLine("   ?? unknown command"); break;
                }
            }
            catch (Exception e) { log.AppendLine("   ERROR " + e.Message); }
            State();
        }
        File.WriteAllText(file + ".log", log.ToString());
        if (doc != null) doc.Dirty = false;
        doc?.Dispose(); doc = null;
        Close();
    }
    static IEnumerable<Control> AllControls(Control c) { foreach (Control x in c.Controls) { yield return x; foreach (var y in AllControls(x)) yield return y; } }

    void OpenDialog()
    {
        using var d = new OpenFileDialog { Filter = "I3D files (*.mi3d;*.i3d)|*.mi3d;*.i3d|All files|*.*", Multiselect = true };
        if (d.ShowDialog(this) == DialogResult.OK) OpenFiles(d.FileNames);
    }
    void NewDialog()
    {
        using var d = new OpenFileDialog { Filter = "I3D stacks (*.i3d)|*.i3d", Multiselect = true, Title = "The .i3d files of the new document, one page each" };
        if (d.ShowDialog(this) == DialogResult.OK) OpenFiles(d.FileNames);
    }

    void OpenFiles(string[] files, bool sync = false)
    {
        if (files.Length == 0 || !AskSave()) return;
        Document? d = null;
        if (!Try(() => d = Document.Open(files), "open")) return;
        doc?.Dispose();
        doc = d;
        Refill(0, sync);
    }

    bool AskSave()
    {
        if (doc == null || (!doc.Dirty && !Pending())) return true;        // lo escrito y no aplicado tambien cuenta (ZD112)
        var r = MessageBox.Show(this, "Save the changes to " + doc.Title.TrimEnd(' ', '*') + "?", "MI3D Editor", MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question);
        if (r == DialogResult.Cancel) return false;
        return r == DialogResult.No || Save(false);
    }

    bool Save(bool asNew)
    {
        if (doc == null || !Flush()) return false;                 // lo escrito y no aplicado se guarda tambien (ZD112)
        string? dst = doc.SavePath;
        if (asNew || dst == null)
        {
            using var d = new SaveFileDialog { Filter = "I3D container (*.mi3d)|*.mi3d", FileName = dst != null ? Path.GetFileName(dst) : "study.mi3d" };
            if (d.ShowDialog(this) != DialogResult.OK) return false;
            dst = d.FileName;
        }
        int at = Math.Max(0, pages.SelectedIndices.Count > 0 ? pages.SelectedIndices[0] : 0);
        // otro programa lo cambio desde que se abrio: se pregunta (2026-12-28, ZD114)
        bool force = false;
        if (doc.ChangedOnDisk(dst))
        {
            if (MessageBox.Show(this, dst + "\n\nwas changed by another program after it was opened here. Replace it, and lose those changes?\n(No: nothing is saved; use Save as… to keep both.)",
                                "MI3D Editor: save", MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.Yes) return false;
            force = true;
        }
        if (!Try(() => doc.Save(dst, force), "save")) return false;
        Refill(at);
        status.Text = "Saved " + dst;
        return true;
    }

    void Revert()
    {
        if (doc?.SavePath == null) return;
        string p = doc.SavePath;
        doc.Dirty = false; cur = null;                             // y sin lo escrito y no aplicado
        OpenFiles([p]);
    }

    void CloseDoc()
    {
        if (!AskSave()) return;
        doc?.Dispose(); doc = null; cur = null;
        pages.Items.Clear(); thumbs.Images.Clear(); grid.Rows.Clear(); common.Clear(); tagBox.Clear(); noteBox.Clear();
        image.Display(null, 0, 0, true); nav.SetStacks([]);
        UpdateUi();
    }

    // ---------------------------------------------------------------- las paginas
    /// <summary>Rellena la lista desde el documento y elige la pagina 'select'.</summary>
    void Refill(int select, bool sync = false)
    {
        if (doc == null) return;
        cur = null;                                                // se vuelve a leer la pagina elegida
        pages.BeginUpdate();
        pages.Items.Clear(); thumbs.Images.Clear();
        for (int i = 0; i < doc.Pages.Count; i++)
        {
            var p = doc.Pages[i];
            thumbs.Images.Add(Placeholder(p.Stack));
            pages.Items.Add(new ListViewItem(Label(i, p), i) { Tag = p });
        }
        pages.EndUpdate();
        nav.SetStacks(doc.Pages.Select(p => p.Stack).ToList());
        common.Text = string.Join(Environment.NewLine, doc.Common.Select(e => e.Key[5..] + " = " + e.Value));
        LoadThumbs(doc.Pages.ToList(), sync);
        if (doc.Pages.Count > 0) { pages.SelectedIndices.Add(Math.Clamp(select, 0, doc.Pages.Count - 1)); pages.EnsureVisible(pages.SelectedIndices[0]); }
        UpdateUi();
    }

    static string Label(int i, Page p) => $"{i + 1}. {p.Tag}\n{p.Stack.Plane} {p.Stack.NI}×{p.Stack.NJ}×{p.Stack.NK}×{p.Stack.NT}";

    void LoadThumbs(List<Page> list, bool sync)
    {
        var d = doc;
        void One(int i)
        {
            var b = Thumb(list[i].Stack);
            if (b == null) return;
            void Set() { if (doc == d && i < thumbs.Images.Count) { thumbs.Images[i] = b; pages.RedrawItems(i, i, false); } }
            if (sync) Set(); else BeginInvoke(Set);
        }
        if (sync) { for (int i = 0; i < list.Count; i++) One(i); }
        else Task.Run(() => { for (int i = 0; i < list.Count; i++) { if (doc != d) return; try { One(i); } catch { } } });
    }

    static Bitmap Placeholder(Stack s)
    {
        var b = new Bitmap(128, 128);
        using var g = Graphics.FromImage(b);
        g.Clear(Color.FromArgb(40, 40, 46));
        using var br = new SolidBrush(Planes.ColorOf(s.Plane));
        g.FillRectangle(br, 0, 118, 128, 10);
        return b;
    }

    /// <summary>La miniatura de la pagina (su thumbnail; su primer frame), con la franja del color de su plano.</summary>
    static Bitmap? Thumb(Stack s)
    {
        var th = s.GetThumbnail();
        if (th is not var (data, shape) || shape.Length < 2) return null;
        int r = (int)shape[0], c = (int)shape[1], ch = shape.Length > 2 ? (int)shape[2] : 1;
        using var src = new Bitmap(c, r);
        for (int y = 0; y < r; y++)
            for (int x = 0; x < c; x++)
            {
                int i0 = y + r * x;                          // orden columna: fila la mas rapida
                byte R = data[i0], G = ch == 3 ? data[i0 + r * c] : R, B = ch == 3 ? data[i0 + 2 * r * c] : R;
                src.SetPixel(x, y, Color.FromArgb(R, G, B));
            }
        var b = new Bitmap(128, 128);
        using var g = Graphics.FromImage(b);
        g.Clear(Color.FromArgb(24, 24, 28));
        float sc = Math.Min(126f / c, 114f / r);
        int w = (int)(c * sc), h = (int)(r * sc);
        g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBilinear;
        g.DrawImage(src, (128 - w) / 2, (116 - h) / 2, w, h);
        using var br = new SolidBrush(Planes.ColorOf(s.Plane));
        g.FillRectangle(br, 0, 118, 128, 10);
        return b;
    }

    List<Page> Selected() => pages.SelectedIndices.Cast<int>().OrderBy(i => i).Select(i => doc!.Pages[i]).ToList();

    void Select(int i)
    {
        if (doc == null || i < 0 || i >= doc.Pages.Count) return;
        // lo escrito en la pagina que se deja, antes de cambiar (2026-12-28, ZD112: se perdia); si no
        // vale, se avisa y se sigue en ella
        int was = cur == null ? -1 : doc.Pages.IndexOf(cur);
        if (was == i && Pending()) return;
        if (was >= 0 && was != i && !Flush())
        {
            BeginInvoke(() => { if (doc != null && was < pages.Items.Count) { pages.SelectedIndices.Clear(); pages.SelectedIndices.Add(was); } });
            return;
        }
        cur = doc.Pages[i];
        tagBox.Text = cur.Tag;
        noteBox.Text = cur.Note.Replace("\n", Environment.NewLine);
        tag0 = tagBox.Text; note0 = noteBox.Text;
        Try(() => cur.Stack.LoadData(), "read the page");
        kBar.Maximum = Math.Max(0, cur.Stack.NK - 1); kBar.Value = kBar.Maximum / 2;
        tBar.Maximum = Math.Max(0, (cur.Stack.FirstFrameOnly ? 1 : cur.Stack.NT) - 1); tBar.Value = 0;
        nav.Selected = i;
        ShowImage(true);
        FillGrid();
        status.Text = $"page {i + 1} of {doc.Pages.Count}:  {cur.Tag}   [{string.Join(" × ", cur.Stack.Shape)}]  {cur.Stack.DataType}" + (doc.Dirty ? "   ·  unsaved changes" : "");
    }

    // ---- lo ESCRITO en la etiqueta, la nota y los atributos y aun NO APLICADO (2026-12-28, ZD112:
    // al guardar, cerrar o cambiar de pagina se perdia sin aviso). Guardar, cambiar de pagina y las
    // operaciones con paginas lo aplican antes; cerrar pregunta. Si no vale, se avisa y no se sigue
    string tag0 = "", note0 = "";                    // los de la pagina, como se mostraron
    bool LabelPending() => tagBox.Text != tag0 || noteBox.Text != note0;
    bool Pending() => doc != null && cur != null && (LabelPending() || Script(out _) is null or { Length: > 0 });

    bool Flush() => Flush(out _);
    bool Flush(out string done)
    {
        done = "";
        if (doc == null || cur == null) return true;
        int at = doc.Pages.IndexOf(cur);
        if (at < 0) return true;
        var d = doc;
        // la copia de trabajo se ha releido: cur es la pagina nueva, con la imagen que ya estaba leida
        void Renew()
        {
            var old = cur!.Stack;
            cur = d.Pages[at];
            cur.Stack.Data = old.Data; cur.Stack.FirstFrameOnly = old.FirstFrameOnly; cur.Stack.Window = old.Window;
            for (int i = 0; i < d.Pages.Count && i < pages.Items.Count; i++) { pages.Items[i].Tag = d.Pages[i]; pages.Items[i].Text = Label(i, d.Pages[i]); }
            nav.SetStacks(d.Pages.Select(p => p.Stack).ToList());
            common.Text = string.Join(Environment.NewLine, d.Common.Select(e => e.Key[5..] + " = " + e.Value));
            UpdateUi();
        }
        if (LabelPending())
        {
            string tag = tagBox.Text == tag0 ? cur.Tag : tagBox.Text.Trim(), note = noteBox.Text == note0 ? cur.Note : noteBox.Text.Replace("\r\n", "\n");
            if (!Try(() => d.Relabel(cur, tag, note), $"tag and note of page {at + 1}")) return false;
            Renew();
            tag0 = tagBox.Text; note0 = noteBox.Text;
            done = $"Tag and note of page {at + 1} applied";
        }
        var s = Script(out var err);
        if (s == null) { MessageBox.Show(this, err, $"MI3D Editor: attributes of page {at + 1}", MessageBoxButtons.OK, MessageBoxIcon.Warning); return false; }
        if (s.Length > 0)
        {
            I3DEditChange[] r = [];
            if (!Try(() => r = d.Edit(cur, s), $"attributes of page {at + 1}")) return false;
            Renew();
            FillGrid();
            done = $"{r.Length} attribute(s) changed on page {at + 1}: " + string.Join(", ", r.Select(c => c.Key));
        }
        return true;
    }

    void ShowImage(bool reset)
    {
        if (cur == null) return;
        kLbl.Text = $"slice {kBar.Value + 1}/{cur.Stack.NK}";
        tLbl.Text = $"time {tBar.Value + 1}/{cur.Stack.NT}";
        image.Display(cur.Stack, kBar.Value, tBar.Value, reset);
        nav.Image = image.Bitmap; nav.ImageStack = cur.Stack; nav.ImageK = kBar.Value;
        nav.Invalidate();
    }

    void PagesDragOver(object? s, DragEventArgs e)
    {
        bool inner = e.Data?.GetDataPresent("MI3DPages") == true, files = e.Data?.GetDataPresent(DataFormats.FileDrop) == true;
        e.Effect = inner ? DragDropEffects.Move : files ? DragDropEffects.Copy : DragDropEffects.None;
        if (doc == null || e.Effect == DragDropEffects.None) return;
        var pt = pages.PointToClient(new Point(e.X, e.Y));
        int k = pages.InsertionMark.NearestIndex(pt);
        if (k >= 0)
        {
            var r = pages.GetItemRect(k);
            pages.InsertionMark.AppearsAfterItem = pt.X > r.Left + r.Width / 2;
        }
        pages.InsertionMark.Index = k;
    }

    void PagesDragDrop(object? s, DragEventArgs e)
    {
        int k = pages.InsertionMark.Index; bool after = pages.InsertionMark.AppearsAfterItem;
        pages.InsertionMark.Index = -1;
        if (doc == null)
        {
            if (e.Data?.GetData(DataFormats.FileDrop) is string[] f0) OpenFiles(Filter(f0));
            return;
        }
        int at = k < 0 ? doc.Pages.Count : k + (after ? 1 : 0);
        if (!Flush()) return;
        if (e.Data?.GetData("MI3DPages") is int[] moved)
        {
            var list = doc.Pages.ToList();
            var m = moved.OrderBy(i => i).Select(i => list[i]).ToList();
            int before = moved.Count(i => i < at);
            foreach (var p in m) list.Remove(p);
            at -= before;
            list.InsertRange(Math.Clamp(at, 0, list.Count), m);
            if (list.SequenceEqual(doc.Pages)) return;
            if (Try(() => doc.Reorder(list), "reorder")) Refill(Math.Clamp(at, 0, list.Count - 1));
        }
        else if (e.Data?.GetData(DataFormats.FileDrop) is string[] f)
        {
            var ff = Filter(f);
            if (ff.Length > 0 && Try(() => doc.Insert(ff, at), "insert")) Refill(at);
        }
    }

    void InsertDialog()
    {
        if (doc == null) { NewDialog(); return; }
        using var d = new OpenFileDialog { Filter = "I3D files (*.i3d;*.mi3d)|*.i3d;*.mi3d", Multiselect = true, Title = "Pages to insert after the selected one" };
        if (d.ShowDialog(this) != DialogResult.OK) return;
        int at = pages.SelectedIndices.Count > 0 ? pages.SelectedIndices.Cast<int>().Max() + 1 : doc.Pages.Count;
        if (Flush() && Try(() => doc.Insert(d.FileNames, at), "insert")) Refill(at);
    }

    void ExtractDialog()
    {
        if (doc == null || cur == null || !Flush()) return;
        foreach (var p in Selected())
        {
            using var d = new SaveFileDialog { Filter = "I3D stack (*.i3d)|*.i3d", FileName = Safe(p.Tag) + ".i3d", Title = "Extract page: " + p.Tag };
            if (d.ShowDialog(this) != DialogResult.OK) return;
            if (Try(() => doc.Extract(p, d.FileName), "extract")) status.Text = "Extracted " + d.FileName + " (byte for byte the page)";
        }
    }
    static string Safe(string s) { foreach (var c in Path.GetInvalidFileNameChars()) s = s.Replace(c, '_'); return s.Length == 0 ? "page" : s; }

    void DeletePages()
    {
        if (doc == null) return;
        var sel = Selected();
        if (sel.Count == 0) return;
        if (MessageBox.Show(this, $"Delete {sel.Count} page(s)? (the original file is untouched until Save)", "MI3D Editor", MessageBoxButtons.OKCancel) != DialogResult.OK) return;
        int at = pages.SelectedIndices.Cast<int>().Min();
        // lo escrito y no aplicado: en una pagina que se borra, se va con ella; si no, se aplica
        if (cur != null && !sel.Contains(cur)) { if (!Flush()) return; sel = Selected(); }
        if (Try(() => doc.Delete(sel), "delete")) Refill(at);
    }

    void MovePages(int d)
    {
        if (doc == null || pages.SelectedIndices.Count == 0 || !Flush()) return;
        var list = doc.Pages.ToList();
        var idx = pages.SelectedIndices.Cast<int>().OrderBy(i => i).ToList();
        var m = idx.Select(i => list[i]).ToList();
        foreach (var p in m) list.Remove(p);
        int at = d == int.MinValue ? 0 : d == int.MaxValue ? list.Count : Math.Clamp(idx[0] + d, 0, list.Count);
        list.InsertRange(at, m);
        if (list.SequenceEqual(doc.Pages)) return;
        if (Try(() => doc.Reorder(list), "move")) { Refill(at); for (int i = 1; i < m.Count; i++) pages.SelectedIndices.Add(at + i); }
    }

    void ApplyLabel()
    {
        if (doc == null || cur == null) return;
        ApplyPending();
    }

    // los dos botones Apply aplican TODO lo escrito en la pagina (la etiqueta, la nota y los
    // atributos): Refill vuelve a leerla, y lo del otro se perdia (ZD112)
    void ApplyPending()
    {
        int at = doc!.Pages.IndexOf(cur!);
        if (!Flush(out var done)) return;
        if (done.Length == 0) { status.Text = "No edits"; return; }
        Refill(at);
        status.Text = done;
    }

    // ---------------------------------------------------------------- los atributos
    sealed record Orig(string Key, string Value, string Kind, string Where);

    void BuildGrid()
    {
        grid.Columns.Add(new DataGridViewTextBoxColumn { Name = "Key", HeaderText = "Attribute", FillWeight = 30 });
        grid.Columns.Add(new DataGridViewTextBoxColumn { Name = "Value", HeaderText = "Value", FillWeight = 55 });
        grid.Columns.Add(new DataGridViewTextBoxColumn { Name = "Kind", HeaderText = "Kind", FillWeight = 10, ReadOnly = true });
        var w = new DataGridViewComboBoxColumn { Name = "Where", HeaderText = "Where", FillWeight = 12, FlatStyle = FlatStyle.Flat };
        w.Items.AddRange("visible", "hidden");
        grid.Columns.Add(w);
        grid.Columns.Add(new DataGridViewCheckBoxColumn { Name = "Remove", HeaderText = "Remove", FillWeight = 9 });
        grid.DefaultValuesNeeded += (_, e) => { e.Row.Cells["Where"].Value = "visible"; e.Row.Cells["Remove"].Value = false; e.Row.Cells["Kind"].Value = "new"; };
        grid.CellDoubleClick += (_, e) =>
        {
            if (e.RowIndex < 0 || grid.Columns[e.ColumnIndex].Name != "Value") return;
            var cell = grid.Rows[e.RowIndex].Cells["Value"];
            if (cell.ReadOnly) return;
            var t = BigEdit(grid.Rows[e.RowIndex].Cells["Key"].Value as string ?? "", cell.Value as string ?? "");
            if (t != null) cell.Value = t;
        };
        grid.CellFormatting += (_, e) =>
        {
            if (e.RowIndex < 0 || e.RowIndex >= grid.Rows.Count) return;
            var row = grid.Rows[e.RowIndex];
            if (row.Tag is Orig o && (row.Cells["Remove"].Value as bool? == true)) e.CellStyle!.ForeColor = Color.Gray;
            else if (row.Tag is Orig o2 && ((row.Cells["Value"].Value as string ?? "") != o2.Value || (row.Cells["Where"].Value as string) != o2.Where))
                e.CellStyle!.BackColor = Color.FromArgb(255, 248, 210);
            else if (row.Tag is Orig o3 && o3.Where == "hidden") e.CellStyle!.ForeColor = Color.FromArgb(120, 60, 140);
        };
    }

    static string Display(object v) => v switch
    {
        string[] s => s.Length == 1 ? s[0] : string.Join(" | ", s),
        double[] d => string.Join(" ", d.Select(x => MI3DEdit.Num(x))),
        string s => s,
        _ => v?.ToString() ?? ""
    };
    static string KindOf(string key, object v) => v switch
    {
        string[] s when s.Length > 1 || key.StartsWith("planes.") || key.StartsWith("series.") => "list",
        string[] => "text",
        double[] d when d.Length > 16 || key.StartsWith("planes.") || key.StartsWith("series.") => "list",
        double[] => "numbers",
        string s when s.StartsWith("{") || s.StartsWith("[") => "json",
        _ => "other"
    };

    void FillGrid()
    {
        grid.Rows.Clear();
        if (cur == null) return;
        var info = cur.Stack.GetInfo();
        foreach (var (key, v) in info)
        {
            string val = Display(v), kind = KindOf(key, v), where = cur.Stack.VisibleKeys.Contains(key) ? "visible" : "hidden";
            int r = grid.Rows.Add(key, val, kind, where, false);
            var row = grid.Rows[r];
            row.Tag = new Orig(key, val, kind, where);
            row.Cells["Key"].ReadOnly = true;
            if (kind is "list" or "other") { row.Cells["Value"].ReadOnly = true; row.Cells["Value"].Style.ForeColor = Color.DimGray; }
        }
    }

    static string? Rhs(string kind, string text)
    {
        text = text.Trim();
        switch (kind)
        {
            case "json": return text;
            case "text": return MI3DEdit.Quote(text);
            case "numbers":
                {
                    var tok = text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
                    var o = new List<string>();
                    foreach (var t in tok)
                    {
                        // nan, inf y -inf valen en info.* (2026-12-01, la auditoria DF120: la
                        // gramatica los admite y el escritor ya no los rechaza)
                        double x;
                        switch (t.ToLowerInvariant())
                        {
                            case "nan": x = double.NaN; break;
                            case "inf": case "+inf": x = double.PositiveInfinity; break;
                            case "-inf": x = double.NegativeInfinity; break;
                            default:
                                // 1e999 daba Infinity y se escribia inf (2026-12-28, ZD107)
                                if (!double.TryParse(t, NumberStyles.Float, CultureInfo.InvariantCulture, out x) || (double.IsInfinity(x) && t.Any(char.IsAsciiDigit))) return null;
                                break;
                        }
                        o.Add(MI3DEdit.Num(x));
                    }
                    return o.Count == 0 ? null : string.Join(" ", o);
                }
            default:                                         // una fila nueva: lo que parezca
                if (text.StartsWith("{") || text.StartsWith("[")) return text;
                var n = Rhs("numbers", text);
                return n ?? MI3DEdit.Quote(text);
        }
    }

    string? Script(out string? error)
    {
        error = null;
        grid.EndEdit();
        var sb = new StringBuilder();
        foreach (DataGridViewRow row in grid.Rows)
        {
            if (row.IsNewRow) continue;
            string key = (row.Cells["Key"].Value as string ?? "").Trim();
            string val = row.Cells["Value"].Value as string ?? "";
            string where = row.Cells["Where"].Value as string ?? "visible";
            bool rm = row.Cells["Remove"].Value as bool? == true;
            if (row.Tag is Orig o)
            {
                if (rm) { sb.AppendLine("remove " + key); continue; }
                if (val != o.Value)
                {
                    var rhs = Rhs(o.Kind, val);
                    if (rhs == null) { error = $"{key}: '{val}' is not a list of numbers"; return null; }
                    sb.AppendLine($"set {key} = {rhs}");
                }
                if (where != o.Where) sb.AppendLine($"{where} {key}");
            }
            else
            {
                if (key.Length == 0) { if (val.Trim().Length > 0) { error = "a new value without its attribute name"; return null; } continue; }
                if (rm) continue;
                sb.AppendLine($"set {key} = {Rhs("new", val)}");
                if (where == "hidden") sb.AppendLine("hidden " + key);
            }
        }
        return sb.ToString();
    }

    void ApplyAttributes(bool preview)
    {
        if (doc == null || cur == null) return;
        if (!preview) { ApplyPending(); return; }
        var s = Script(out var err);
        if (s == null) { MessageBox.Show(this, err, "MI3D Editor: attributes", MessageBoxButtons.OK, MessageBoxIcon.Warning); return; }
        if (s.Length == 0) { status.Text = "No edits"; return; }
        Try(() =>
        {
            var ch = MI3DEdit.PreviewMember(doc.Work, cur.N, s);
            MessageBox.Show(this, "The edit script:\n\n" + s + "\nWhat it changes:\n\n" + string.Join("\n", ch.Select(Describe)), "MI3D Editor: preview");
        }, "preview");
    }
    static string Describe(I3DEditChange c) => $"{c.Key}: " + (c.From == "new" ? "added, " + c.To : c.To == "removed" ? "removed" : (c.Value ? "new value" : "") + (c.From != c.To ? (c.Value ? ", " : "") + c.From + " → " + c.To : ""));

    string? BigEdit(string key, string value)
    {
        using var f = new Form { Text = "Value of " + key, Size = new Size(820, 520), StartPosition = FormStartPosition.CenterParent, MinimizeBox = false, MaximizeBox = false };
        var t = new TextBox { Dock = DockStyle.Fill, Multiline = true, ScrollBars = ScrollBars.Both, Font = new Font("Consolas", 10f), Text = value, WordWrap = true };
        var ok = new Button { Text = "OK", DialogResult = DialogResult.OK, Dock = DockStyle.Bottom, Height = 32 };
        f.Controls.Add(t); f.Controls.Add(ok); f.AcceptButton = null;
        return f.ShowDialog(this) == DialogResult.OK ? t.Text.Replace("\r\n", " ").Replace("\n", " ") : null;
    }

    // ---------------------------------------------------------------- herramientas
    void AnonymizeDialog()
    {
        if (doc == null) return;
        using var d = new OpenFileDialog { Filter = "Profiles (*.profile)|*.profile|All files|*.*", Title = "Anonymization profile (e.g. dicom_e11.profile)" };
        foreach (var dir in new[] { Path.Combine(AppContext.BaseDirectory, "profiles"), Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "..", "..", "..", "..", "..", "profiles")) })
            if (Directory.Exists(dir)) { d.InitialDirectory = dir; break; }
        if (d.ShowDialog(this) != DialogResult.OK) return;
        string rep = "";
        int at = Math.Max(0, pages.SelectedIndices.Count > 0 ? pages.SelectedIndices[0] : 0);
        if (Flush() && Try(() => rep = doc.Anonymize(File.ReadAllText(d.FileName)), "anonymize"))
        {
            Refill(at);
            int n = rep.Split('\n', StringSplitOptions.RemoveEmptyEntries).Length;
            status.Text = $"Anonymized with {Path.GetFileName(d.FileName)}: {n} attribute change(s). The file name is not changed.";
        }
    }

    void ShowHeader(bool container)
    {
        if (doc == null) return;
        string text = "";
        if (!Try(() =>
        {
            if (container) { using var c = MI3DFile.Open(doc.Work); text = c.Header + (c.HiddenText.Length > 0 ? "\n---------- the hidden part ----------\n" + c.HiddenText : ""); }
            else if (cur != null) { using var f = cur.Stack.Open(); text = f.Header + (f.HiddenText.Length > 0 ? "\n---------- the hidden part ----------\n" + f.HiddenText : ""); }
        }, "header")) return;
        using var form = new Form { Text = container ? "Container header" : "Header of page " + (cur != null ? doc.Pages.IndexOf(cur) + 1 : 0), Size = new Size(1000, 700), StartPosition = FormStartPosition.CenterParent };
        form.Controls.Add(new TextBox { Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Both, WordWrap = false, Font = new Font("Consolas", 9.5f), Text = text.Replace("\r", "").Replace("\n", Environment.NewLine) });
        form.ShowDialog(this);
    }
}
