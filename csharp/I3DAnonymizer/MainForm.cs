// MainForm.cs -- la ventana de I3DAnonymizer: los ficheros, la tabla de sus atributos
// (donde estan ahora, en cuantos stacks, sus valores, lo que sugiere el perfil E.1-1
// y lo que se elige: dejar, a la vista, a la parte oculta o quitar), la salida, y
// una vista previa de la cabecera resultante. Quien edita es la DLL (I3DEdit).
using System.Text;
using I3D;

namespace I3DAnonymizer;

public sealed class MainForm : Form
{
    readonly ListBox files = new() { Dock = DockStyle.Fill , HorizontalScrollbar = true , SelectionMode = SelectionMode.MultiExtended , IntegralHeight = false };
    readonly DataGridView grid = new()
    {
        Dock = DockStyle.Fill , AllowUserToAddRows = false , AllowUserToDeleteRows = false , RowHeadersVisible = false ,
        SelectionMode = DataGridViewSelectionMode.FullRowSelect , AutoGenerateColumns = false , EditMode = DataGridViewEditMode.EditOnEnter ,
        BackgroundColor = SystemColors.Window , BorderStyle = BorderStyle.None
    };
    readonly TextBox filter = new() { PlaceholderText = "filter keys…" , Width = 220 };
    readonly ComboBox show = new() { DropDownStyle = ComboBoxStyle.DropDownList , Width = 170 };
    readonly TextBox output = new() { Dock = DockStyle.Fill };
    readonly Label outputLabel = new() { AutoSize = true , Anchor = AnchorStyles.Left , Text = "Output file:" };
    readonly CheckBox dropNotes = new() { AutoSize = true , Text = "Remove the notes of a .mi3d (series descriptions and times)" };
    readonly ToolStripStatusLabel status = new() { Spring = true , TextAlign = ContentAlignment.MiddleLeft };
    readonly ToolTip tips = new();

    List<Attr> attrs = new();
    Profile? e11;
    int nstacks;

    static readonly string[] Actions = { "keep" , "visible" , "hidden" , "remove" };

    public MainForm( string[] args )
    {
        Text = "I3D Anonymizer";
        Width = 1250;  Height = 820;
        Font = new Font( "Segoe UI" , 9f );
        AllowDrop = true;
        var t = Scan.BuiltinProfile();
        if( t is not null ) e11 = Profile.Parse( t );

        // ---- arriba: los ficheros
        var addF = new Button { Text = "Add files…" , AutoSize = true };
        var addD = new Button { Text = "Add folder…" , AutoSize = true };
        var rem = new Button { Text = "Remove" , AutoSize = true };
        var clr = new Button { Text = "Clear" , AutoSize = true };
        addF.Click += ( _ , _ ) => AddFiles();
        addD.Click += ( _ , _ ) => AddFolder();
        rem.Click += ( _ , _ ) => { foreach( var s in files.SelectedItems.Cast<string>().ToList() ) files.Items.Remove( s );  Rescan(); };
        clr.Click += ( _ , _ ) => { files.Items.Clear();  Rescan(); };
        var fbtn = new FlowLayoutPanel { Dock = DockStyle.Right , FlowDirection = FlowDirection.TopDown , AutoSize = true , WrapContents = false };
        fbtn.Controls.AddRange( new Control[] { addF , addD , rem , clr } );
        var fbox = new GroupBox { Text = "Files (.i3d, .mi3d — drop them here)" , Dock = DockStyle.Top , Height = 185 , Padding = new Padding( 6 ) };
        fbox.Controls.Add( files );  fbox.Controls.Add( fbtn );

        // ---- la barra de la tabla
        show.Items.AddRange( new object[] { "all" , "visible now" , "hidden now" , "will change" , "E.1-1 would hide" } );
        show.SelectedIndex = 0;
        var bE11 = new Button { Text = "Apply E.1-1 profile" , AutoSize = true , Enabled = e11 is not null };
        var bAllH = new Button { Text = "Hide all visible" , AutoSize = true };
        var bReset = new Button { Text = "Reset" , AutoSize = true };
        var bLoad = new Button { Text = "Load profile…" , AutoSize = true };
        var bSave = new Button { Text = "Save profile…" , AutoSize = true };
        tips.SetToolTip( bE11 , "Every attribute of DICOM PS3.15 Table E.1-1 to the hidden part (profiles\\dicom_e11.profile)" );
        tips.SetToolTip( bAllH , "Every info.* that is visible now goes to the hidden part" );
        bE11.Click += ( _ , _ ) => { if( e11 is not null ) Apply( e11 ); };
        bAllH.Click += ( _ , _ ) => { foreach( var a in attrs ) if( a.Visible > 0 && !a.IsVariable ) a.Choice = Act.Hidden;  Fill(); };
        bReset.Click += ( _ , _ ) => { foreach( var a in attrs ) a.Choice = Act.Keep;  dropNotes.Checked = false;  Fill(); };
        bLoad.Click += ( _ , _ ) => LoadProfile();
        bSave.Click += ( _ , _ ) => SaveProfile();
        filter.TextChanged += ( _ , _ ) => Fill();
        show.SelectedIndexChanged += ( _ , _ ) => Fill();
        var bar = new FlowLayoutPanel { Dock = DockStyle.Top , AutoSize = true , WrapContents = false , Padding = new Padding( 0 , 4 , 0 , 4 ) };
        bar.Controls.AddRange( new Control[] { filter , show , bE11 , bAllH , bReset , bLoad , bSave } );

        // ---- la tabla
        grid.Columns.Add( new DataGridViewTextBoxColumn { Name = "key" , HeaderText = "Attribute" , ReadOnly = true , Width = 260 } );
        grid.Columns.Add( new DataGridViewTextBoxColumn { Name = "now" , HeaderText = "Now" , ReadOnly = true , Width = 120 } );
        grid.Columns.Add( new DataGridViewTextBoxColumn { Name = "stacks" , HeaderText = "Stacks" , ReadOnly = true , Width = 60 } );
        grid.Columns.Add( new DataGridViewTextBoxColumn { Name = "e11" , HeaderText = "E.1-1" , ReadOnly = true , Width = 60 } );
        grid.Columns.Add( new DataGridViewComboBoxColumn { Name = "act" , HeaderText = "Action" , Width = 90 , DataSource = Actions , FlatStyle = FlatStyle.Flat } );
        grid.Columns.Add( new DataGridViewTextBoxColumn { Name = "value" , HeaderText = "Value(s)" , ReadOnly = true , AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill } );
        grid.CellValueChanged += OnActionChanged;
        grid.CurrentCellDirtyStateChanged += ( _ , _ ) => { if( grid.IsCurrentCellDirty ) grid.CommitEdit( DataGridViewDataErrorContexts.Commit ); };
        grid.DataError += ( _ , e ) => e.ThrowException = false;
        grid.CellToolTipTextNeeded += OnToolTip;
        grid.KeyDown += OnGridKey;

        // ---- abajo: la salida
        var browse = new Button { Text = "…" , Width = 32 };
        browse.Click += ( _ , _ ) => BrowseOutput();
        var preview = new Button { Text = "Preview header" , AutoSize = true };
        var run = new Button { Text = "Anonymize" , AutoSize = true , Font = new Font( Font , FontStyle.Bold ) };
        preview.Click += async ( _ , _ ) => await Preview();
        run.Click += async ( _ , _ ) => await Run();
        var outRow = new TableLayoutPanel { Dock = DockStyle.Top , ColumnCount = 3 , AutoSize = true };
        outRow.ColumnStyles.Add( new ColumnStyle( SizeType.AutoSize ) );
        outRow.ColumnStyles.Add( new ColumnStyle( SizeType.Percent , 100 ) );
        outRow.ColumnStyles.Add( new ColumnStyle( SizeType.AutoSize ) );
        outRow.Controls.Add( outputLabel , 0 , 0 );  outRow.Controls.Add( output , 1 , 0 );  outRow.Controls.Add( browse , 2 , 0 );
        var actRow = new FlowLayoutPanel { Dock = DockStyle.Top , AutoSize = true , FlowDirection = FlowDirection.LeftToRight };
        actRow.Controls.AddRange( new Control[] { dropNotes , preview , run } );
        var obox = new GroupBox { Text = "Output" , Dock = DockStyle.Bottom , Height = 100 , Padding = new Padding( 6 ) };
        obox.Controls.Add( actRow );  obox.Controls.Add( outRow );

        var st = new StatusStrip();  st.Items.Add( status );
        var gbox = new Panel { Dock = DockStyle.Fill , Padding = new Padding( 6 , 0 , 6 , 0 ) };
        gbox.Controls.Add( grid );  gbox.Controls.Add( bar );
        Controls.Add( gbox );  Controls.Add( obox );  Controls.Add( fbox );  Controls.Add( st );

        DragEnter += ( _ , e ) => { if( e.Data?.GetDataPresent( DataFormats.FileDrop ) == true ) e.Effect = DragDropEffects.Copy; };
        DragDrop += ( _ , e ) => { if( e.Data?.GetData( DataFormats.FileDrop ) is string[] p ) Add( p ); };
        status.Text = e11 is null ? "profiles\\dicom_e11.profile not found next to the .exe: no E.1-1 suggestions" : "Add .i3d / .mi3d files or folders";
        if( args.Length > 0 ) Shown += ( _ , _ ) => Add( args );
    }

    // ---------------------------------------------------------------- ficheros
    void AddFiles()
    {
        using var d = new OpenFileDialog { Multiselect = true , Filter = "I3D files (*.i3d;*.mi3d)|*.i3d;*.mi3d|All files|*.*" };
        if( d.ShowDialog( this ) == DialogResult.OK ) Add( d.FileNames );
    }
    void AddFolder()
    {
        using var d = new FolderBrowserDialog { Description = "A folder: every .i3d and .mi3d in it, and in its subfolders" };
        if( d.ShowDialog( this ) == DialogResult.OK ) Add( new[] { d.SelectedPath } );
    }
    void Add( IEnumerable<string> paths )
    {
        foreach( var f in Scan.Expand( paths ) ) if( !files.Items.Contains( f ) ) files.Items.Add( f );
        Rescan();
    }

    async void Rescan()
    {
        var list = files.Items.Cast<string>().ToList();
        var old = attrs.ToDictionary( a => a.Key , a => a.Choice );
        UpdateOutput();
        if( list.Count == 0 ) { attrs = new();  nstacks = 0;  Fill();  status.Text = "No files";  return; }
        UseWaitCursor = true;
        try
        {
            status.Text = "Reading the headers…";
            int n = 0;
            var (A, s) = await Task.Run( () =>
            {
                var r = Scan.Collect( list , out int ns , p => BeginInvoke( () => status.Text = $"Reading {Path.GetFileName( p )} ({++n} of {list.Count})…" ) );
                return (r, ns);
            } );
            attrs = A;  nstacks = s;
            foreach( var a in attrs ) if( old.TryGetValue( a.Key , out var c ) ) a.Choice = c;
            Fill();
            status.Text = $"{list.Count} files, {nstacks} stacks, {attrs.Count} attributes ({attrs.Count( a => a.Visible > 0 )} visible somewhere)";
        }
        catch( Exception e ) { status.Text = "Error: " + e.Message;  MessageBox.Show( this , e.Message , "Reading the headers" , MessageBoxButtons.OK , MessageBoxIcon.Error ); }
        finally { UseWaitCursor = false; }
    }

    void UpdateOutput()
    {
        int n = files.Items.Count;
        if( n == 1 )
        {
            var f = (string)files.Items[0];
            outputLabel.Text = "Output file:";
            output.Text = Path.Combine( Path.GetDirectoryName( f ) ?? "" , Path.GetFileNameWithoutExtension( f ) + ".anon" + Path.GetExtension( f ) );
        }
        else
        {
            outputLabel.Text = "Output folder:";
            if( n > 1 && ( output.Text.Length == 0 || Path.HasExtension( output.Text ) ) )
                output.Text = Path.Combine( Path.GetDirectoryName( (string)files.Items[0] ) ?? "" , "anonymized" );
        }
    }
    void BrowseOutput()
    {
        if( files.Items.Count == 1 )
        {
            var f = (string)files.Items[0];
            using var d = new SaveFileDialog { FileName = Path.GetFileName( output.Text ) , InitialDirectory = Path.GetDirectoryName( output.Text ) ,
                                               Filter = $"*{Path.GetExtension( f )}|*{Path.GetExtension( f )}" , OverwritePrompt = true };
            if( d.ShowDialog( this ) == DialogResult.OK ) output.Text = d.FileName;
        }
        else
        {
            using var d = new FolderBrowserDialog { Description = "Where the anonymized files go (with their names, and their subfolders if they come from several)" };
            if( d.ShowDialog( this ) == DialogResult.OK ) output.Text = d.SelectedPath;
        }
    }

    // ---------------------------------------------------------------- la tabla
    Act? E11( Attr a ) => e11?.Match( a.Key );

    void Fill()
    {
        var q = filter.Text.Trim();
        IEnumerable<Attr> A = attrs;
        if( q.Length > 0 ) A = A.Where( a => a.Key.Contains( q , StringComparison.OrdinalIgnoreCase ) || a.Values.Any( v => v.Contains( q , StringComparison.OrdinalIgnoreCase ) ) );
        A = show.SelectedIndex switch
        {
            1 => A.Where( a => a.Visible > 0 ),
            2 => A.Where( a => a.Visible < a.Stacks ),
            3 => A.Where( Changes ),
            4 => A.Where( a => a.Visible > 0 && E11( a ) is Act.Hidden or Act.Remove ),
            _ => A
        };
        grid.SuspendLayout();
        grid.Rows.Clear();
        foreach( var a in A )
        {
            var v = string.Join( "  |  " , a.Values.Select( x => x.Replace( '\n' , ' ' ) ) ) + ( a.Distinct > a.Values.Count ? $"  … ({a.Distinct} distinct)" : a.Distinct > 1 ? $"  ({a.Distinct} distinct)" : "" );
            var e = E11( a );
            int r = grid.Rows.Add( a.Key , a.Where , a.Stacks , e is Act.Hidden or Act.Remove ? Profile.Name( e.Value ) : "" , Profile.Name( a.Choice ) , v );
            grid.Rows[r].Tag = a;
            PaintRow( grid.Rows[r] );
        }
        grid.ResumeLayout();
    }

    static bool Changes( Attr a ) => a.Choice switch
    {
        Act.Remove => true,
        Act.Hidden => a.Visible > 0,
        Act.Visible => a.Visible < a.Stacks,
        _ => false
    };

    void PaintRow( DataGridViewRow row )
    {
        var a = (Attr)row.Tag!;
        var c = a.Choice switch
        {
            Act.Remove => Color.FromArgb( 255 , 225 , 225 ),
            Act.Hidden when a.Visible > 0 => Color.FromArgb( 255 , 243 , 214 ),
            Act.Visible when a.Visible < a.Stacks => Color.FromArgb( 222 , 240 , 255 ),
            _ => a.Visible > 0 && E11( a ) is Act.Hidden or Act.Remove ? Color.FromArgb( 255 , 250 , 240 ) : SystemColors.Window
        };
        row.DefaultCellStyle.BackColor = c;
        row.DefaultCellStyle.ForeColor = a.IsVariable ? Color.DimGray : SystemColors.ControlText;
    }

    void OnActionChanged( object? s , DataGridViewCellEventArgs e )
    {
        if( e.RowIndex < 0 || grid.Columns[e.ColumnIndex].Name != "act" ) return;
        var row = grid.Rows[e.RowIndex];
        var a = (Attr)row.Tag!;
        var act = Profile.ParseAct( (string)row.Cells["act"].Value );
        if( a.IsVariable && act == Act.Visible )
        {
            MessageBox.Show( this , $"{a.Key} is a variable: it always stays in the hidden part (SPEC 9).\nIt can be kept or removed (if nothing uses it)." ,
                             "Variables" , MessageBoxButtons.OK , MessageBoxIcon.Information );
            row.Cells["act"].Value = Profile.Name( a.Choice );
            return;
        }
        a.Choice = act;
        PaintRow( row );
    }

    // con varias filas elegidas: K / V / H / R (o Supr) las pone todas
    void OnGridKey( object? s , KeyEventArgs e )
    {
        Act? act = e.KeyCode switch { Keys.K => Act.Keep, Keys.V => Act.Visible, Keys.H => Act.Hidden, Keys.R or Keys.Delete => Act.Remove, _ => null };
        if( act is null || grid.IsCurrentCellInEditMode ) return;
        foreach( DataGridViewRow r in grid.SelectedRows )
        {
            var a = (Attr)r.Tag!;
            if( a.IsVariable && act == Act.Visible ) continue;
            a.Choice = act.Value;
            r.Cells["act"].Value = Profile.Name( act.Value );
            PaintRow( r );
        }
        e.Handled = true;
    }

    void OnToolTip( object? s , DataGridViewCellToolTipTextNeededEventArgs e )
    {
        if( e.RowIndex < 0 || grid.Rows[e.RowIndex].Tag is not Attr a ) return;
        e.ToolTipText = grid.Columns[e.ColumnIndex].Name switch
        {
            "value" => string.Join( "\n" , a.Values ) + ( a.Distinct > a.Values.Count ? $"\n… {a.Distinct} distinct values" : "" ),
            "act" => "keep: where it is · visible · hidden: the hidden part of the header · remove\nSeveral rows selected: press K, V, H or R",
            "e11" => E11( a ) is Act x ? $"DICOM PS3.15 E.1-1 profile: {Profile.Name( x )}" : "not in the E.1-1 profile: stays where it is",
            _ => ""
        };
    }

    void Apply( Profile p )
    {
        foreach( var a in attrs ) a.Choice = p.Match( a.Key ) ?? Act.Keep;
        dropNotes.Checked = !p.Notes;
        Fill();
        status.Text = $"{attrs.Count( Changes )} attributes will change";
    }

    string CurrentProfile() => Profile.Write( attrs.Select( a => (a.Key, a.Choice) ) , !dropNotes.Checked );

    void LoadProfile()
    {
        using var d = new OpenFileDialog { Filter = "Profiles (*.profile)|*.profile|All files|*.*" , InitialDirectory = Path.Combine( AppContext.BaseDirectory , "profiles" ) };
        if( d.ShowDialog( this ) != DialogResult.OK ) return;
        try { Apply( Profile.Parse( File.ReadAllText( d.FileName ) ) ); }
        catch( Exception e ) { MessageBox.Show( this , e.Message , "Profile" , MessageBoxButtons.OK , MessageBoxIcon.Error ); }
    }
    void SaveProfile()
    {
        using var d = new SaveFileDialog { Filter = "Profiles (*.profile)|*.profile" , FileName = "my.profile" };
        if( d.ShowDialog( this ) != DialogResult.OK ) return;
        File.WriteAllText( d.FileName , CurrentProfile() , new UTF8Encoding( false ) );
        status.Text = "Saved " + d.FileName + "  (batch: I3DAnonymizer --profile \"" + d.FileName + "\" FILES --outdir D, or i3dtool anonymize -p …)";
    }

    // ---------------------------------------------------------------- vista previa y anonimizar
    async Task Preview()
    {
        if( files.Items.Count == 0 ) return;
        var f = files.SelectedItem as string ?? (string)files.Items[0];
        var profile = CurrentProfile();
        var tmp = Path.Combine( Path.GetTempPath() , "i3danon_" + Guid.NewGuid().ToString( "N" ) + Path.GetExtension( f ) );
        UseWaitCursor = true;
        try
        {
            var text = await Task.Run( () =>
            {
                var C = I3DEdit.Anonymize( f , tmp , profile , "preview" );
                var sb = new StringBuilder();
                sb.AppendLine( $"# {Path.GetFileName( f )}: {C.Count} changes" );
                foreach( var c in C.Take( 400 ) ) sb.AppendLine( $"#   {( c.Member > 0 ? $"i3d({c.Member}) " : "" )}{c.Key}: {c.From} -> {c.To}" );
                sb.AppendLine();
                if( I3DEdit.IsMI3D( tmp ) )
                {
                    using var m = MI3DFile.Open( tmp );
                    sb.AppendLine( "# ======== the container: what anyone sees" ).Append( m.Header ).AppendLine( "---" );
                    if( m.HiddenText.Length > 0 ) sb.AppendLine( "# ======== its hidden part" ).Append( m.HiddenText );
                    for( int n = 1 ; n <= m.Count ; n++ )
                    {
                        using var s = m.Member( n );
                        if( s is null ) continue;
                        Dump( sb , s , $"i3d({n})  {m.Tag( n )}" );
                        break;                                   // el primero basta para ver como queda
                    }
                }
                else { using var s = I3DFile.Open( tmp );  Dump( sb , s , Path.GetFileName( f ) ); }
                return sb.ToString();
            } );
            ShowText( "Preview — " + Path.GetFileName( f ) , text );
        }
        catch( Exception e ) { MessageBox.Show( this , e.Message , "Preview" , MessageBoxButtons.OK , MessageBoxIcon.Error ); }
        finally { UseWaitCursor = false;  try { File.Delete( tmp ); } catch { } }
    }

    static void Dump( StringBuilder sb , I3DFile s , string title )
    {
        sb.AppendLine().AppendLine( $"# ======== {title}: what anyone sees" + ( s.IsHidden ? " (I3Db: obfuscated in the file)" : "" ) );
        sb.Append( s.Header ).AppendLine( "---" );
        if( s.HiddenText.Length > 0 ) sb.AppendLine( "# ======== its hidden part" ).Append( s.HiddenText );
    }

    void ShowText( string title , string text )
    {
        var f = new Form { Text = title , Width = 1000 , Height = 760 , StartPosition = FormStartPosition.CenterParent };
        var tb = new TextBox { Multiline = true , ReadOnly = true , ScrollBars = ScrollBars.Both , WordWrap = false , Dock = DockStyle.Fill ,
                               Font = new Font( "Consolas" , 9.5f ) , Text = text.Replace( "\r\n" , "\n" ).Replace( "\n" , "\r\n" ) };
        f.Controls.Add( tb );
        f.Show( this );
    }

    async Task Run()
    {
        var list = files.Items.Cast<string>().ToList();
        if( list.Count == 0 ) return;
        var dst = output.Text.Trim();
        if( dst.Length == 0 ) { MessageBox.Show( this , "Say where the output goes." , "Anonymize" );  return; }
        // varios: cada uno con su ruta dentro de la carpeta comun a todos (los de una sola carpeta, con
        // su nombre, como antes); y si aun asi dos irian al mismo destino, no se escribe nada (2026-12-01,
        // la auditoria FM104: con solo el nombre, dos 001.i3d de subcarpetas distintas acababan en uno)
        List<string> targets;
        if( list.Count == 1 ) targets = new List<string> { dst };
        else
        {
            var root = Scan.CommonFolder( list );
            var (t , clashes) = Scan.Targets( list.Select( f => ( f , root is null ? Path.GetFileName( f ) : Path.GetRelativePath( root , Path.GetFullPath( f ) ) ) ).ToList() , dst );
            var same = clashes.Where( c => c.Contains( " would both go to " ) ).ToList();
            if( same.Count > 0 ) { MessageBox.Show( this , "Nothing written: two files would go to the same output name.\n\n" + string.Join( "\n" , same.Take( 10 ) ) , "Anonymize" , MessageBoxButtons.OK , MessageBoxIcon.Error );  return; }
            targets = t;
        }
        for( int i = 0 ; i < list.Count ; i++ )
            if( string.Equals( Path.GetFullPath( list[i] ) , Path.GetFullPath( targets[i] ) , StringComparison.OrdinalIgnoreCase ) &&
                MessageBox.Show( this , $"{Path.GetFileName( list[i] )} would be overwritten in place. Go on?" , "Anonymize" , MessageBoxButtons.YesNo , MessageBoxIcon.Warning ) != DialogResult.Yes ) return;
        var exist = targets.Where( File.Exists ).Count( t => !list.Contains( t , StringComparer.OrdinalIgnoreCase ) );
        if( exist > 0 && MessageBox.Show( this , $"{exist} output file(s) already exist and will be replaced. Go on?" , "Anonymize" , MessageBoxButtons.YesNo , MessageBoxIcon.Warning ) != DialogResult.Yes ) return;
        var profile = CurrentProfile();
        UseWaitCursor = true;
        var log = new StringBuilder();
        int ok = 0;
        try
        {
            if( list.Count > 1 ) foreach( var t in targets ) Directory.CreateDirectory( Path.GetDirectoryName( Path.GetFullPath( t ) )! );
            for( int i = 0 ; i < list.Count ; i++ )
            {
                status.Text = $"Anonymizing {Path.GetFileName( list[i] )} ({i + 1} of {list.Count})…";
                try
                {
                    var C = await Task.Run( () => I3DEdit.Anonymize( list[i] , targets[i] , profile ) );
                    log.AppendLine( $"{list[i]} -> {targets[i]}: {C.Count} changes" );
                    ok++;
                }
                catch( Exception e ) { log.AppendLine( $"FAIL {list[i]}: {e.Message}" ); }
            }
        }
        finally { UseWaitCursor = false; }
        status.Text = $"{ok} of {list.Count} files anonymized";
        ShowText( "Anonymize — result" , log.ToString() );
    }
}
