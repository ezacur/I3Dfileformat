// MI3DEdit.cs -- MODIFICAR .mi3d y .i3d desde .NET: las operaciones de un editor
// (MI3D Editor), sobre la API en C de mi3d.dll e i3d.dll. Nada se hace aqui:
// cada metodo es UNA llamada a la DLL, que escribe todo o nada y comprueba el
// resultado antes de sustituir el fichero (la unica fuente de verdad).
//
//   MI3DEdit.WriteFiles( "estudio.mi3d" , [ "a.i3d" , "b.i3d" ] );      // uno nuevo
//   MI3DEdit.Append( "estudio.mi3d" , [ "c.i3d" ] );                    // paginas al final
//   MI3DEdit.Reorder( "estudio.mi3d" , "estudio.mi3d" , [ 3 , 1 , 2 ] ); // otro orden, 1..K
//   MI3DEdit.Extract( "estudio.mi3d" , 2 , "pagina2.i3d" );            // byte a byte
//   MI3DEdit.Remove( "estudio.mi3d" , [ 2 ] );                          // queda un hueco
//   MI3DEdit.Relabel( "estudio.mi3d" , 1 , "1.loc" , "nota" );
//   var ch = MI3DEdit.EditMember( "estudio.mi3d" , "estudio.mi3d" , 1 ,
//                                 "set SeriesDescription = " + MI3DEdit.Quote( "loc" ) );
using System.Runtime.InteropServices;

namespace I3D;

/// <summary>Lo que cambia una edicion: la clave, de donde a donde (visible, hidden,
/// removed, new) y si su valor cambia; Member 0 en un .i3d.</summary>
public readonly record struct I3DEditChange( int Member , string Key , string From , string To , bool Value );

internal static class ENative
{
    const string M = "mi3d", L = "i3d";
    const UnmanagedType U = UnmanagedType.LPUTF8Str;

    // const char ** de textos UTF-8: .NET no sabe pasar un string[] como UTF-8 (LPUTF8Str
    // no vale de ArraySubType), asi que van como punteros que hace Utf8Array
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_write_files( [MarshalAs( U )] string path , int n , IntPtr[] files , IntPtr[]? tags ,
                                               long reserve , [MarshalAs( U )] string? comment , int lazykeep );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_append( [MarshalAs( U )] string path , int n , IntPtr[] files , IntPtr[]? tags ,
                                          long reserve , [MarshalAs( U )] string? comment , int lazykeep , out int first );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_remove( [MarshalAs( U )] string path , int n , int[] members , [MarshalAs( U )] string? comment );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_compact( [MarshalAs( U )] string path , int renumber , long reserve , [MarshalAs( U )] string? comment );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_reorder( [MarshalAs( U )] string src , [MarshalAs( U )] string dst , int n , int[] order , [MarshalAs( U )] string? comment );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_extract( [MarshalAs( U )] string src , int n , [MarshalAs( U )] string dst );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_relabel( [MarshalAs( U )] string path , int n , [MarshalAs( U )] string? tag , [MarshalAs( U )] string? note , [MarshalAs( U )] string? comment );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_edit( [MarshalAs( U )] string src , [MarshalAs( U )] string dst , int n , [MarshalAs( U )] string script , [MarshalAs( U )] string? comment );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_edit_preview( [MarshalAs( U )] string src , int n , [MarshalAs( U )] string script );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_edit_report();
    [DllImport( M , EntryPoint = "mi3d_last_error" , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_last_error_null( IntPtr m );
    [DllImport( M , EntryPoint = "mi3d_last_error_id" , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_last_error_id_null( IntPtr m );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_anonymize( [MarshalAs( U )] string src , [MarshalAs( U )] string dst , [MarshalAs( U )] string profile , [MarshalAs( U )] string? comment );
    [DllImport( M , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_anonymize_report();

    [DllImport( L , CallingConvention = CallingConvention.Cdecl )]
    public static extern int i3d_edit( [MarshalAs( U )] string src , [MarshalAs( U )] string dst , [MarshalAs( U )] string script );
    [DllImport( L , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr i3d_edit_report();
    [DllImport( L , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr i3d_quote( [MarshalAs( U )] string text );
    [DllImport( L , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr i3d_num2str( double x );
    [DllImport( L , EntryPoint = "i3d_last_error" , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr i3d_last_error_null( IntPtr f );
    [DllImport( L , EntryPoint = "i3d_last_error_id" , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr i3d_last_error_id_null( IntPtr f );
}

/// <summary>Las operaciones de un editor sobre .mi3d y .i3d. Cada una es una llamada a
/// la DLL: todo o nada, comprobada; un error es una <see cref="I3DException"/> con el
/// identificador de la DLL (badScript, badInput, lazyFolder...).</summary>
public static class MI3DEdit
{
    static string Str( IntPtr p ) => p == IntPtr.Zero ? "" : Marshal.PtrToStringUTF8( p ) ?? "";
    static void M( int rc ) { if( rc != 0 ) throw new I3DException( Str( ENative.mi3d_last_error_id_null( IntPtr.Zero ) ) , Str( ENative.mi3d_last_error_null( IntPtr.Zero ) ) ); }
    static void L( int rc ) { if( rc != 0 ) throw new I3DException( Str( ENative.i3d_last_error_id_null( IntPtr.Zero ) ) , Str( ENative.i3d_last_error_null( IntPtr.Zero ) ) ); }

    static I3DEditChange[] Report( string text ) => text.Split( '\n' , StringSplitOptions.RemoveEmptyEntries ).Select( l =>
    {
        var p = l.Split( '\t' );
        return new I3DEditChange( int.Parse( p[0] ) , p[1] , p[2] , p[3] , p.Length > 4 && p[4] == "value" );
    } ).ToArray();

    /// <summary>Textos UTF-8 para un const char **; se liberan al salir del using.</summary>
    sealed class Utf8Array : IDisposable
    {
        public readonly IntPtr[]? P;
        public Utf8Array( string[]? s ) { P = s?.Select( x => Marshal.StringToCoTaskMemUTF8( x ) ).ToArray(); }
        public void Dispose() { if( P != null ) foreach( var p in P ) Marshal.FreeCoTaskMem( p ); }
    }

    /// <summary>Un .mi3d NUEVO con esos .i3d (byte a byte), etiquetas una por fichero (null: sus nombres).</summary>
    public static void WriteFiles( string path , string[] files , string[]? tags = null , string? comment = null )
    {
        using var f = new Utf8Array( files );  using var t = new Utf8Array( tags );
        M( ENative.mi3d_write_files( path , files.Length , f.P! , t.P , 0 , comment , 0 ) );
    }
    /// <summary>Los .i3d al final; devuelve el numero del primero.</summary>
    public static int Append( string path , string[] files , string[]? tags = null , string? comment = null )
    {
        using var f = new Utf8Array( files );  using var t = new Utf8Array( tags );
        M( ENative.mi3d_append( path , files.Length , f.P! , t.P , 0 , comment , 0 , out int first ) );
        return first;
    }
    /// <summary>Los miembros quedan como huecos (solo se reescribe la cabecera).</summary>
    public static void Remove( string path , int[] members , string? comment = null ) => M( ENative.mi3d_remove( path , members.Length , members , comment ) );
    /// <summary>Sin bytes sin referencia; renumber cierra los huecos.</summary>
    public static void Compact( string path , bool renumber , string? comment = null ) => M( ENative.mi3d_compact( path , renumber ? 1 : 0 , 0 , comment ) );
    /// <summary>Los miembros en ese orden (cada uno presente una vez), numerados 1..K.</summary>
    public static void Reorder( string src , string dst , int[] order , string? comment = null ) => M( ENative.mi3d_reorder( src , dst , order.Length , order , comment ) );
    /// <summary>El miembro n a un .i3d, byte a byte.</summary>
    public static void Extract( string src , int n , string dst ) => M( ENative.mi3d_extract( src , n , dst ) );
    /// <summary>La etiqueta y la nota del miembro n (null: la que tenia; nota "" la quita).</summary>
    public static void Relabel( string path , int n , string? tag , string? note , string? comment = null ) => M( ENative.mi3d_relabel( path , n , tag , note , comment ) );
    /// <summary>El miembro n con su cabecera editada por un guion (set / visible / hidden / remove).</summary>
    public static I3DEditChange[] EditMember( string src , string dst , int n , string script , string? comment = null )
    { M( ENative.mi3d_edit( src , dst , n , script , comment ) ); return Report( Str( ENative.mi3d_edit_report() ) ); }
    /// <summary>Lo que haria <see cref="EditMember"/>, sin escribir nada.</summary>
    public static I3DEditChange[] PreviewMember( string src , int n , string script )
    { M( ENative.mi3d_edit_preview( src , n , script ) ); return Report( Str( ENative.mi3d_edit_report() ) ); }
    /// <summary>Un .i3d con su cabecera editada por un guion.</summary>
    public static I3DEditChange[] EditI3D( string src , string dst , string script )
    { L( ENative.i3d_edit( src , dst , script ) ); return Report( Str( ENative.i3d_edit_report() ) ); }
    /// <summary>Todos los miembros anonimizados con un perfil (su texto); lo que cambia, por miembro.</summary>
    public static string Anonymize( string src , string dst , string profile , string? comment = null )
    { M( ENative.mi3d_anonymize( src , dst , profile , comment ) ); return Str( ENative.mi3d_anonymize_report() ); }

    /// <summary>Un texto como lo escribe la cabecera, para un 'set': "..." con \" y \\.</summary>
    public static string Quote( string text ) => Str( ENative.i3d_quote( text ) );
    /// <summary>Un numero como lo escribe la cabecera (la forma mas corta exacta).</summary>
    public static string Num( double x ) => Str( ENative.i3d_num2str( x ) );
}
