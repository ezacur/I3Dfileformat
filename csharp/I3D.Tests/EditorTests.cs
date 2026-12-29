// EditorTests.cs -- el MI3DEditor y los nombres de plano, compilados de sus fuentes (enlazadas),
// sobre ficheros sinteticos en %TEMP% (2026-12-28, la auditoria 2026-12-24):
//
//   dotnet run --project I3D.Tests -- --editor
//
//   ZE102  Planes.Name con la normal a 0 / 0,1 / 0,5 / 1 / 2 grados de cada eje: lo que da
//          slicePlaneName de DICOMstack (0,02 rad; la tabla, medida con el el 2026-12-28)
//   ZD114  Document.Save no sustituye un fichero que otro programa cambio; el editor pregunta
//   ZD112  lo escrito y no aplicado (etiqueta, nota, atributos): al cambiar de pagina, al guardar y
//          al cerrar; si no vale, se avisa y no se guarda
//   ZD113  Supr borra la pagina solo con la lista enfocada
//   ZD107  1e999 no es un numero; nan e inf, si
// La ventana y sus mensajes salen en un escritorio aparte de Windows; los mensajes los contesta la prueba.
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;
using I3D;
using I3DExplorer;
using MI3DEditor;

static class EditorTests
{
    static int nok, nbad;
    static void Ok( bool cond , string what )
    {
        if( cond ) nok++; else nbad++;
        Console.WriteLine( ( cond ? "  ok   " : "  FAIL " ) + what );
    }

    const BindingFlags BF = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
    static T F<T>( object o , string n ) => (T)o.GetType().GetField( n , BF )!.GetValue( o )!;
    static object? Call( object o , string n , params object[] a ) => typeof( MainForm ).GetMethods( BF ).First( m => m.Name == n && m.GetParameters().Length == a.Length ).Invoke( o , a );

    // los MessageBox del hilo de la ventana: se cuentan y se contestan (IDOK 1, IDCANCEL 2, IDYES 6, IDNO 7)
    delegate bool EnumProc( IntPtr h , IntPtr l );
    [DllImport( "user32.dll" )] static extern bool EnumThreadWindows( uint t , EnumProc p , IntPtr l );
    [DllImport( "user32.dll" , CharSet = CharSet.Unicode )] static extern int GetClassName( IntPtr h , StringBuilder s , int n );
    [DllImport( "user32.dll" )] static extern bool PostMessage( IntPtr h , int m , IntPtr w , IntPtr l );
    [DllImport( "user32.dll" , CharSet = CharSet.Unicode )] static extern IntPtr CreateDesktop( string n , IntPtr d , IntPtr m , int f , uint access , IntPtr s );
    [DllImport( "user32.dll" )] static extern bool SetThreadDesktop( IntPtr d );
    [DllImport( "kernel32.dll" )] static extern uint GetCurrentThreadId();
    static volatile int answer = 2 , boxes;
    static readonly HashSet<IntPtr> seen = [];
    static void Answer( uint thread ) => EnumThreadWindows( thread , ( h , _ ) =>
    {
        var s = new StringBuilder( 64 ); GetClassName( h , s , 64 );
        if( s.ToString() == "#32770" ) { lock( seen ) if( seen.Add( h ) ) boxes++; PostMessage( h , 0x111 , answer , 0 ); }
        return true;
    } , 0 );
    static int Boxes( int reply , Action a ) { answer = reply; boxes = 0; a(); int n = boxes; Pump(); return n; }
    static void Pump( int ms = 200 ) { long t = Environment.TickCount64; while( Environment.TickCount64 - t < ms ) { Application.DoEvents(); Thread.Sleep( 10 ); } }

    static void Stack( string path , string description )
    {
        var h = "I3D01\nX = 0.0 : 1.0 : 3.0\nY = 0.0 : 1.0 : 2.0\nZ = 0.0\nT = 0.0\ndata = <raw uint16 @0:23>\n\n"
              + $"info.SeriesDescription = \"{description}\"\ninfo.SliceThickness = 8.0\n---\n";
        File.WriteAllBytes( path , [.. Encoding.UTF8.GetBytes( h ) , .. Enumerable.Range( 0 , 24 ).Select( x => (byte)x )] );
    }
    static object? Info( string f , int n , string key ) { using var c = MI3DFile.Open( f ); using var m = c.Member( n ); return m!.Info.TryGetValue( key , out var v ) ? v : null; }
    static string Text( string f , int n , string key ) => Info( f , n , key ) is string[] s ? s[0] : "-";
    static int Count( string f ) { using var c = MI3DFile.Open( f ); return c.Count; }

    public static int Run()
    {
        int rc = 1;
        var t = new Thread( () =>
        {
            var d = CreateDesktop( $"i3d_tests_{Environment.ProcessId}" , 0 , 0 , 0 , 0x10000000 , 0 );
            if( d != 0 ) SetThreadDesktop( d );
            string dir = Directory.CreateTempSubdirectory( "i3d_editor_" ).FullName;
            uint id = GetCurrentThreadId();
            using var w = new System.Threading.Timer( _ => Answer( id ) , null , 100 , 100 );
            try { PlaneNames(); Saving( dir ); Editor( dir ); }
            catch( Exception e ) { Ok( false , "exception: " + e ); }
            finally { try { Directory.Delete( dir , true ); } catch { } }
            Console.WriteLine( $"{nok} editor checks ok, {nbad} failed" );
            rc = nbad == 0 ? 0 : 1;
        } );
        t.SetApartmentState( ApartmentState.STA );
        t.Start(); t.Join();
        return rc;
    }

    static void PlaneNames()
    {
        Console.WriteLine( "-- the plane, tilted from each axis (ZE102)" );
        foreach( var (axis , at2) in new[] { ("AX" , "hla") , ("COR" , "vla") , ("SAG" , "vla") } )
            foreach( double g in new[] { 0 , 0.1 , 0.5 , 1 , 2 } )
            {
                double c = Math.Cos( g * Math.PI / 180 ) , s = Math.Sin( g * Math.PI / 180 );
                var n = axis == "AX" ? new V3( 0 , -s , c ) : axis == "COR" ? new V3( 0 , c , s ) : new V3( c , s , 0 );
                string want = g == 2 ? at2 : axis , got = Planes.Name( n );
                Ok( got == want , $"{axis} tilted {g} degrees: {want}" + ( got == want ? "" : ", got " + got ) );
            }
    }

    static void Saving( string dir )
    {
        Console.WriteLine( "-- saving over a file another program changed (ZD114)" );
        string a = Path.Combine( dir , "a.i3d" ) , m = Path.Combine( dir , "save.mi3d" );
        Stack( a , "one" );
        MI3DEdit.WriteFiles( m , [a , a] , ["one" , "two"] );
        using var d = Document.Open( [m] );
        d.Relabel( d.Pages[0] , "ONE" , "" );
        d.Save( m );
        d.Relabel( d.Pages[0] , "ONE again" , "" );
        d.Save( m );
        Ok( Count( m ) == 2 && !d.ChangedOnDisk( m ) , "saved twice in a row, nobody else: no complaint" );
        MI3DEdit.Append( m , [a] , ["three"] );
        d.Relabel( d.Pages[0] , "UNO" , "" );
        string e = "";
        try { d.Save( m ); } catch( I3DException x ) { e = x.Id; }
        Ok( e == "changed" && Count( m ) == 3 && d.Dirty , $"another program appended a member: Save refuses ({e}), and its 3 members are there" );
        Ok( Directory.GetFiles( dir , "*.saving" ).Length == 0 , "no .saving left" );
        string other = Path.Combine( dir , "other.mi3d" );
        d.Save( other );
        Ok( Count( other ) == 2 , "to another name: saved" );
    }

    static void Editor( string dir )
    {
        Console.WriteLine( "-- the editor: what is written and not applied (ZD112), Delete (ZD113), the numbers (ZD107)" );
        string a = Path.Combine( dir , "a.i3d" ) , b = Path.Combine( dir , "b.i3d" ) , m = Path.Combine( dir , "edit.mi3d" );
        Stack( a , "one" ); Stack( b , "two" );
        MI3DEdit.WriteFiles( m , [a , b , a] , ["one" , "two" , "three"] );
        // (ZD116, 2026-12-29) en una ventana estrecha, los repartos caben: antes, una excepcion al abrir
        foreach( int wide in new[] { 200 , 330 , 420 , 700 , 1500 } )
        {
            string e = "";
            ThreadExceptionEventHandler h = ( _ , x ) => e = x.Exception.Message;      // (sin esto, WinForms abre su dialogo y espera)
            Application.ThreadException += h;
            try { using var q = new MainForm( [m] ) { StartPosition = FormStartPosition.Manual , ShowInTaskbar = false , Width = wide }; q.Show(); Pump( 50 ); }
            catch( Exception x ) { e = x.Message; }
            Application.ThreadException -= h;
            Ok( e == "" , $"opens {wide} pixels wide" + ( e == "" ? "" : ": " + e ) );
        }
        using var f = new MainForm( [m] ) { StartPosition = FormStartPosition.Manual , ShowInTaskbar = false };
        f.Show(); Pump( 500 );
        var pages = F<ListView>( f , "pages" ); var grid = F<DataGridView>( f , "grid" ); var note = F<TextBox>( f , "noteBox" ); var tag = F<TextBox>( f , "tagBox" );
        Document Doc() => F<Document>( f , "doc" );
        int Cur() => Doc().Pages.IndexOf( F<Page>( f , "cur" ) );
        DataGridViewCell Cell( string key ) => grid.Rows.Cast<DataGridViewRow>().First( r => r.Cells["Key"].Value as string == key ).Cells["Value"];
        void Go( int i ) { pages.SelectedIndices.Clear(); pages.SelectedIndices.Add( i ); Pump(); }
        bool r = true;

        Ok( Cur() == 0 && (bool)Call( f , "AskSave" )! , "just opened: nothing pending, closing does not ask" );
        Cell( "SeriesDescription" ).Value = "EDITED"; note.Text = "a note"; tag.Text = "ONE";
        int n = Boxes( 2 , () => r = (bool)Call( f , "AskSave" )! );
        Ok( n == 1 && !r , "a value, a note and a tag written, not applied: closing asks" );
        n = Boxes( 2 , () => Go( 1 ) );
        Ok( n == 0 && Cur() == 1 && Doc().Pages[0].Note == "a note" && Doc().Pages[0].Tag == "ONE" && Text( Doc().Work , 1 , "SeriesDescription" ) == "EDITED" , "another page: they are applied to the one that is left" );
        Go( 0 );
        Ok( Cell( "SeriesDescription" ).Value as string == "EDITED" && note.Text == "a note" && tag.Text == "ONE" , "and back: they are there" );

        Cell( "SliceThickness" ).Value = "ten";
        n = Boxes( 2 , () => Go( 1 ) );
        Ok( n == 1 && Cur() == 0 && Cell( "SliceThickness" ).Value as string == "ten" && pages.SelectedIndices.Count == 1 && pages.SelectedIndices[0] == 0 , "a value that is not valid: said, and the page is not left" );
        var before = File.ReadAllBytes( m );
        n = Boxes( 2 , () => r = (bool)Call( f , "Save" , false )! );
        Ok( n == 1 && !r && File.ReadAllBytes( m ).SequenceEqual( before ) , "Save with it: said, nothing saved" );
        Cell( "SliceThickness" ).Value = "10"; note.Text = "last";
        n = Boxes( 2 , () => r = (bool)Call( f , "Save" , false )! );
        Ok( n == 0 && r && Text( m , 1 , "SeriesDescription" ) == "EDITED" && Info( m , 1 , "SliceThickness" ) is double[] th && th[0] == 10 && Doc().Pages[0].Note == "last" && !Doc().Dirty , "Save applies what is written and saves it" );

        note.Text = "from the note"; Cell( "SeriesDescription" ).Value = "BOTH";
        Call( f , "ApplyLabel" ); Pump();
        Ok( Doc().Pages[0].Note == "from the note" && Text( Doc().Work , 1 , "SeriesDescription" ) == "BOTH" , "Apply tag and note does not drop the attributes written" );
        Cell( "SeriesDescription" ).Value = "MOVED";
        Go( 0 ); Call( f , "MovePages" , 1 ); Pump();
        Ok( Doc().Pages[1].Tag == "ONE" && Text( Doc().Work , 2 , "SeriesDescription" ) == "MOVED" , "Move applies them before" );

        // Supr: en la nota es del cuadro de texto; en la lista, borra la pagina
        note.Focus();
        n = Boxes( 2 , () => { var msg = new Message { HWnd = note.Handle , Msg = 0x100 , WParam = 0x2E }; r = (bool)typeof( Control ).GetMethod( "ProcessCmdKey" , BF )!.Invoke( note , [msg , Keys.Delete] )!; Pump(); } );
        Ok( n == 0 && !r && Doc().Pages.Count == 3 , "Delete in the note: a key of the note" );
        void Del() => typeof( Control ).GetMethod( "OnKeyDown" , BF )!.Invoke( pages , [new KeyEventArgs( Keys.Delete )] );
        Go( 2 );
        n = Boxes( 2 , Del );
        Ok( n == 1 && Doc().Pages.Count == 3 , "Delete in the list of pages asks; Cancel: no" );
        Boxes( 1 , Del );
        Ok( Doc().Pages.Count == 2 , "and OK deletes the page" );

        // otro programa cambia el fichero: el editor pregunta
        MI3DEdit.Append( m , [a] , ["from outside"] );
        int outside = Count( m );
        n = Boxes( 7 , () => r = (bool)Call( f , "Save" , false )! );
        Ok( n == 1 && !r && Count( m ) == outside , "changed by another program: asks; No: nothing saved (ZD114)" );
        n = Boxes( 6 , () => r = (bool)Call( f , "Save" , false )! );
        Ok( n == 1 && r && Count( m ) == 2 , "Yes: saved over it" );

        note.Text = "to be dropped";
        n = Boxes( 2 , () => Call( f , "Revert" ) );
        Ok( n == 0 && F<TextBox>( f , "noteBox" ).Text != "to be dropped" , "Revert drops what is written" );

        string? Rhs( string t ) => (string?)Call( f , "Rhs" , "numbers" , t );
        Ok( Rhs( "1e999" ) == null && Rhs( "-1e999" ) == null && Rhs( "0x10" ) == null , "1e999 and 0x10 are not numbers" );
        Ok( Rhs( "nan INF -inf 2" ) is string s && s.StartsWith( "nan inf -inf 2" ) , "nan, inf and -inf are" );
        Doc().Dirty = false;
        f.Close();
    }
}
