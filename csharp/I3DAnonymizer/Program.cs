// Program.cs -- I3DAnonymizer: sin argumentos, la ventana; con argumentos, por lotes
// en la consola desde la que se lanza:
//
//   I3DAnonymizer.exe                                  la ventana
//   I3DAnonymizer.exe F|DIR ...                        la ventana, con esos ficheros
//   I3DAnonymizer.exe --profile P F|DIR ... (--outdir D | -o OUT | --in-place | --dry-run)
//                                                      sin ventana: P un fichero de perfil o e11
//
// Codigo de salida (por lotes): 0 bien, 1 algun fichero fallo, 2 mal uso.
using System.Runtime.InteropServices;
using I3D;

namespace I3DAnonymizer;

static class Program
{
    [DllImport( "kernel32.dll" )] static extern bool AttachConsole( int pid );
    [DllImport( "kernel32.dll" )] static extern IntPtr GetStdHandle( int which );
    [DllImport( "kernel32.dll" )] static extern int GetFileType( IntPtr h );

    // la salida ya va a un fichero o a una tuberia (> o |): entonces NO hay que
    // engancharse a la consola, que se la llevaria
    static bool Redirected() { var t = GetFileType( GetStdHandle( -11 ) );  return t == 1 || t == 3; }

    [STAThread]
    static int Main( string[] args )
    {
        if( args.Contains( "--profile" ) || args.Contains( "-p" ) || args.Contains( "--help" ) || args.Contains( "-h" ) )
        {
            if( !Redirected() ) { AttachConsole( -1 );  Console.WriteLine(); }   // la consola de quien lo lanza (es un WinExe)
            return Batch( args );
        }
        ApplicationConfiguration.Initialize();
        Application.Run( new MainForm( args ) );
        return 0;
    }

    static int Batch( string[] args )
    {
        string? profile = null , outdir = null , output = null , comment = null;
        bool inplace = false , dry = false;
        var files = new List<string>();
        try
        {
            for( int i = 0 ; i < args.Length ; i++ )
            {
                string Next() => i + 1 < args.Length ? args[++i] : throw new ArgumentException( $"{args[i]} needs a value" );
                switch( args[i] )
                {
                    case "-h": case "--help": Usage(); return 0;
                    case "-p": case "--profile": profile = Next(); break;
                    case "--outdir": outdir = Next(); break;
                    case "-o": output = Next(); break;
                    case "--comment": comment = Next(); break;
                    case "--in-place": inplace = true; break;
                    case "--dry-run": dry = true; break;
                    default:
                        if( args[i].StartsWith( '-' ) ) throw new ArgumentException( $"unknown option {args[i]}" );
                        files.Add( args[i] ); break;
                }
            }
            if( profile is null ) throw new ArgumentException( "--profile P is needed (a file, or e11)" );
            files = Scan.Expand( files );
            if( files.Count == 0 ) throw new ArgumentException( "no .i3d / .mi3d files" );
            if( !dry && outdir is null && output is null && !inplace ) throw new ArgumentException( "say where: --outdir D, -o OUT (one file) or --in-place" );
            if( output is not null && files.Count != 1 ) throw new ArgumentException( "-o is for one file; for several, --outdir D" );
        }
        catch( ArgumentException e ) { Console.Error.WriteLine( "I3DAnonymizer: " + e.Message );  Usage();  return 2; }

        string text;
        try { text = profile == "e11" ? Scan.BuiltinProfile() ?? throw new FileNotFoundException( "profiles\\dicom_e11.profile is not next to the .exe" ) : File.ReadAllText( profile ); }
        catch( Exception e ) { Console.Error.WriteLine( "I3DAnonymizer: " + e.Message );  return 2; }

        int rc = 0;
        foreach( var f in files )
        {
            var dst = output ?? ( outdir is not null ? Path.Combine( outdir , Path.GetFileName( f ) ) : f );
            try
            {
                if( outdir is not null ) Directory.CreateDirectory( outdir );
                var C = dry ? I3DEdit.Preview( f , text ) : I3DEdit.Anonymize( f , dst , text , comment );
                Console.WriteLine( dry ? $"would {f}: {C.Count} changes" : $"{f} -> {dst}: {C.Count} changes" );
                if( dry ) foreach( var c in C ) Console.WriteLine( $"  {( c.Member > 0 ? $"i3d({c.Member}) " : "" )}{c.Key}: {c.From} -> {c.To}" );
            }
            catch( I3DException e ) { Console.Error.WriteLine( $"FAIL  {f}: [{e.Id}] {e.Message}" );  rc = 1; }
        }
        return rc;
    }

    static void Usage() => Console.WriteLine(
        "I3DAnonymizer                                     the window\n" +
        "I3DAnonymizer F|DIR ...                           the window, with those files\n" +
        "I3DAnonymizer --profile P F|DIR ... (--outdir D | -o OUT | --in-place | --dry-run) [--comment C]\n" +
        "                                                  batch, no window: P a profile file, or e11\n" +
        "A profile: one rule per line, ACTION PATTERN (keep visible hidden remove; notes remove);\n" +
        "the first rule that matches wins. The window saves the profile of what you choose." );
}
