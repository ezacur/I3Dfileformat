// MI3DFile.cs -- el contenedor .mi3d (SPEC 14) para .NET 8, sobre la API en C de
// cpp/mi3d_c.h (mi3d.dll). Como I3DFile, un envoltorio fino: mi3d.dll lee la
// cabecera del contenedor y da el rango de cada miembro, y el miembro lo lee
// i3d.dll en su sitio, dentro del .mi3d (i3d_open_window), sin copiarlo.
//
//   using var c = MI3DFile.Open( "estudio.mi3d" );
//   for( int n = 1 ; n <= c.Count ; n++ )
//   {
//       using var f = c.Member( n );        // null si n es un hueco
//       if( f is null ) continue;
//       Console.WriteLine( $"{n}: {c.Tag( n )}  [{string.Join( " x " , f.Shape )}]" );
//   }
using System.Runtime.InteropServices;

namespace I3D;

/// <summary>El handle opaco de mi3d.dll; se cierra con mi3d_close.</summary>
internal sealed class MI3DHandle : SafeHandle
{
    public MI3DHandle() : base( IntPtr.Zero , true ) { }
    public override bool IsInvalid => handle == IntPtr.Zero;
    protected override bool ReleaseHandle() { MNative.mi3d_close( handle ); return true; }
}

internal static class MNative
{
    const string Lib = "mi3d";
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern MI3DHandle mi3d_open( [MarshalAs( UnmanagedType.LPUTF8Str )] string path );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern void mi3d_close( IntPtr m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_last_error( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_last_error_id( MI3DHandle m );
    // las de un open fallido: con NULL
    [DllImport( Lib , EntryPoint = "mi3d_last_error" , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_last_error_null( IntPtr m );
    [DllImport( Lib , EntryPoint = "mi3d_last_error_id" , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_last_error_id_null( IntPtr m );

    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_count( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_present( MI3DHandle m , int n );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_range( MI3DHandle m , int n , out long offset , out long length );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_tag( MI3DHandle m , int n );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_entry_count( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_entry_key( MI3DHandle m , int e );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_entry_subs( MI3DHandle m , int e );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_entry_value( MI3DHandle m , int e );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_header( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_hidden_text( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_header_crc( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_header_crc_message( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_registration_has( MI3DHandle m );                        // DF104
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_registration_target( MI3DHandle m );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_registration_transformation( MI3DHandle m , [Out] double[] out16 );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_anonymize( [MarshalAs( UnmanagedType.LPUTF8Str )] string src , [MarshalAs( UnmanagedType.LPUTF8Str )] string dst ,
                                             [MarshalAs( UnmanagedType.LPUTF8Str )] string profile , [MarshalAs( UnmanagedType.LPUTF8Str )] string? comment );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern int mi3d_anonymize_preview( [MarshalAs( UnmanagedType.LPUTF8Str )] string src , [MarshalAs( UnmanagedType.LPUTF8Str )] string profile );
    [DllImport( Lib , CallingConvention = CallingConvention.Cdecl )]
    public static extern IntPtr mi3d_anonymize_report();
}

/// <summary>Un contenedor .mi3d abierto: varios .i3d (los miembros 1..Count, con
/// huecos) en un fichero. Abrirlo solo lee su cabecera; cada miembro se abre con
/// <see cref="Member"/>, un <see cref="I3DFile"/> como cualquier otro.</summary>
public sealed class MI3DFile : IDisposable
{
    readonly MI3DHandle h;
    readonly string path;
    MI3DFile( MI3DHandle handle , string p ) { h = handle; path = p; }

    public static MI3DFile Open( string path )
    {
        ArgumentNullException.ThrowIfNull( path );
        var hd = MNative.mi3d_open( path );
        if( hd.IsInvalid )
        {
            hd.Dispose();
            throw new I3DException( Str( MNative.mi3d_last_error_id_null( IntPtr.Zero ) ) ,
                                    Str( MNative.mi3d_last_error_null( IntPtr.Zero ) ) );
        }
        return new MI3DFile( hd , path );
    }

    public void Dispose() => h.Dispose();

    static string Str( IntPtr p ) => p == IntPtr.Zero ? "" : Marshal.PtrToStringUTF8( p ) ?? "";

    /// <summary>N: el mayor n declarado. Los miembros son 1..N, algunos huecos.</summary>
    public int Count => MNative.mi3d_count( h );

    /// <summary>True si n es un miembro; false si es un hueco. Fuera de 1..N, badIndex.</summary>
    public bool Present( int n )
    {
        int p = MNative.mi3d_present( h , n );
        if( p < 0 ) throw new I3DException( "badIndex" , $"member {n} is not in 1..{Count}" );
        return p == 1;
    }

    /// <summary>El rango de bytes del miembro n, desde el inicio del FICHERO.</summary>
    public (long Offset, long Length) Range( int n )
    {
        if( MNative.mi3d_range( h , n , out long o , out long l ) != 0 )
            throw new I3DException( Str( MNative.mi3d_last_error_id( h ) ) , Str( MNative.mi3d_last_error( h ) ) );
        return (o, l);
    }

    /// <summary>La etiqueta del miembro n (el comentario de su linea i3d(n), sin las
    /// dimensiones): solo para personas; "" si no tiene.</summary>
    public string Tag( int n ) => Str( MNative.mi3d_tag( h , n ) );

    /// <summary>El miembro n, leido en su sitio dentro del .mi3d; null si es un hueco.
    /// <paramref name="variables"/>, como en <see cref="I3DFile.Open"/>.</summary>
    public I3DFile? Member( int n , IReadOnlyDictionary<string, string>? variables = null )
    {
        if( !Present( n ) ) return null;
        var (o, l) = Range( n );
        return I3DFile.OpenWindow( path , o , l , variables );
    }

    /// <summary>Las entradas de la cabecera del contenedor, crudas: i3d(n), header y el
    /// resumen info.* (lo comun a todos los miembros, SPEC 14.3).</summary>
    public I3DEntry[] Entries
    {
        get
        {
            int n = MNative.mi3d_entry_count( h );
            var r = new I3DEntry[Math.Max( 0 , n )];
            for( int e = 0 ; e < r.Length ; e++ )
                r[e] = new I3DEntry( Str( MNative.mi3d_entry_key( h , e ) ) , Str( MNative.mi3d_entry_subs( h , e ) ) ,
                                     Str( MNative.mi3d_entry_value( h , e ) ) );
            return r;
        }
    }

    /// <summary>La cabecera del contenedor tal cual (sin desplegar su parte &lt;hidden&gt;).</summary>
    public string Header => Str( MNative.mi3d_header( h ) );

    /// <summary>La parte &lt;hidden&gt; de la cabecera del contenedor, tal cual ("" si no la hay).</summary>
    public string HiddenText => Str( MNative.mi3d_hidden_text( h ) );

    /// <summary>La headercrc de la cabecera del contenedor (FM115), como
    /// <see cref="I3DFile.HeaderCrc"/>: 1 cuadra, 0 no la lleva, -1 no cuadra (se lee igual).</summary>
    public int HeaderCrc => MNative.mi3d_header_crc( h );
    public string HeaderCrcMessage => Str( MNative.mi3d_header_crc_message( h ) );

    /// <summary>El corregistro de la cabecera del CONTENEDOR (SPEC 14.1, 3.3; 2026-12-01, la
    /// auditoria DF104), como <see cref="I3DFile.RegistrationTarget"/>: null si no lo dice.
    /// El de cada miembro, en su <see cref="I3DFile"/>.</summary>
    public string? RegistrationTarget => ( MNative.mi3d_registration_has( h ) & 1 ) != 0 ? Str( MNative.mi3d_registration_target( h ) ) : null;
    /// <summary>La afin 4x4 [fila, columna] del contenedor, o null si no la lleva (la identidad).</summary>
    public double[,]? RegistrationTransformation
    {
        get
        {
            if( ( MNative.mi3d_registration_has( h ) & 2 ) == 0 ) return null;
            var a = new double[16];
            if( MNative.mi3d_registration_transformation( h , a ) != 0 )
                throw new I3DException( Str( MNative.mi3d_last_error_id( h ) ) , Str( MNative.mi3d_last_error( h ) ) );
            var m = new double[4, 4];
            for( int r = 0 ; r < 4 ; r++ ) for( int c = 0 ; c < 4 ; c++ ) m[r, c] = a[4 * r + c];   // por filas
            return m;
        }
    }
}

/// <summary>Lo que cambia de una clave al anonimizar: de donde a donde.</summary>
public enum I3DPlace { Visible , Hidden , Removed }
public sealed record I3DChange( int Member , string Key , I3DPlace From , I3DPlace To );

/// <summary>Editar la cabecera de un .i3d o un .mi3d sin tocar los datos (cpp/i3d_edit.hpp):
/// cada info.* a la vista, a la parte oculta o fuera, segun un PERFIL (su texto: una
/// regla por linea, "keep|visible|hidden|remove PATRON", gana la primera que casa).</summary>
public static class I3DEdit
{
    /// <summary>True si path es un contenedor .mi3d (empieza por "MI3D").</summary>
    public static bool IsMI3D( string path )
    {
        using var s = File.OpenRead( path );
        var b = new byte[4];
        return s.Read( b , 0 , 4 ) == 4 && b[0] == 'M' && b[1] == 'I' && b[2] == '3' && b[3] == 'D';
    }

    /// <summary>src a dst (puede ser src), todo o nada: lo que cambio.</summary>
    public static IReadOnlyList<I3DChange> Anonymize( string src , string dst , string profile , string? comment = null )
    {
        ArgumentNullException.ThrowIfNull( src );  ArgumentNullException.ThrowIfNull( dst );  ArgumentNullException.ThrowIfNull( profile );
        return IsMI3D( src ) ? Run( MNative.mi3d_anonymize( src , dst , profile , comment ) , true )
                             : Run( Native.i3d_anonymize( src , dst , profile ) , false );
    }

    /// <summary>Lo que haria <see cref="Anonymize"/>, sin escribir nada.</summary>
    public static IReadOnlyList<I3DChange> Preview( string src , string profile )
    {
        ArgumentNullException.ThrowIfNull( src );  ArgumentNullException.ThrowIfNull( profile );
        return IsMI3D( src ) ? Run( MNative.mi3d_anonymize_preview( src , profile ) , true )
                             : Run( Native.i3d_anonymize_preview( src , profile ) , false );
    }

    static string Str( IntPtr p ) => p == IntPtr.Zero ? "" : Marshal.PtrToStringUTF8( p ) ?? "";

    static IReadOnlyList<I3DChange> Run( int rc , bool m )
    {
        if( rc != 0 )
            throw m ? new I3DException( Str( MNative.mi3d_last_error_id_null( IntPtr.Zero ) ) , Str( MNative.mi3d_last_error_null( IntPtr.Zero ) ) )
                    : new I3DException( Str( Native.i3d_last_error_id_null( IntPtr.Zero ) ) , Str( Native.i3d_last_error_null( IntPtr.Zero ) ) );
        var r = new List<I3DChange>();
        foreach( var line in Str( m ? MNative.mi3d_anonymize_report() : Native.i3d_anonymize_report() ).Split( '\n' , StringSplitOptions.RemoveEmptyEntries ) )
        {
            var p = line.Split( '\t' );
            if( p.Length != 4 ) continue;
            r.Add( new I3DChange( int.Parse( p[0] ) , p[1] , Place( p[2] ) , Place( p[3] ) ) );
        }
        return r;
    }
    static I3DPlace Place( string s ) => s == "visible" ? I3DPlace.Visible : s == "hidden" ? I3DPlace.Hidden : I3DPlace.Removed;
}
