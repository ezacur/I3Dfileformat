// Scan.cs -- los atributos (info.* y $VARIABLES$) de un conjunto de .i3d / .mi3d:
// en cuantos stacks esta cada uno, en cuantos a la vista, y sus valores.
using I3D;

namespace I3DAnonymizer;

public sealed class Attr
{
    public string Key = "";                 // sin 'info.'; una variable con sus $
    public bool IsVariable;
    public int Stacks , Visible;            // en cuantos stacks esta, y en cuantos a la vista
    public readonly List<string> Values = new();   // los distintos (hasta unos pocos)
    public int Distinct;                    // cuantos valores distintos
    public Act Choice = Act.Keep;           // lo que se ha elegido
    public string Where => Visible == 0 ? "hidden" : Visible == Stacks ? "visible" : $"visible in {Visible} of {Stacks}";
}

public static class Scan
{
    const int MaxValues = 8;

    /// <summary>Los stacks de un fichero: el .i3d, o los miembros presentes de un .mi3d.</summary>
    public static IEnumerable<I3DFile> Stacks( string path )
    {
        if( !I3DEdit.IsMI3D( path ) ) { yield return I3DFile.Open( path ); yield break; }
        using var c = MI3DFile.Open( path );
        for( int n = 1 ; n <= c.Count ; n++ )
        {
            var f = c.Member( n );
            if( f is not null ) yield return f;
        }
    }

    public static List<Attr> Collect( IEnumerable<string> files , out int stacks , Action<string>? progress = null )
    {
        var A = new Dictionary<string, Attr>( StringComparer.Ordinal );
        var order = new List<string>();
        var seen = new Dictionary<string, HashSet<string>>( StringComparer.Ordinal );
        stacks = 0;
        foreach( var path in files )
        {
            progress?.Invoke( path );
            foreach( var f in Stacks( path ) )
            {
                using( f )
                {
                    stacks++;
                    var vis = f.VisibleInfoKeys;
                    var header = f.IsHidden ? "" : f.Header;
                    foreach( var e in f.Entries )
                    {
                        bool info = e.Key.StartsWith( "info." , StringComparison.Ordinal );
                        bool var = e.Key.Length > 2 && e.Key[0] == '$' && e.Key[^1] == '$';
                        if( !info && !var ) continue;
                        var k = info ? e.Key[5..] : e.Key;
                        if( !A.TryGetValue( k , out var a ) )
                        {
                            a = new Attr { Key = k , IsVariable = var };
                            A[k] = a;  order.Add( k );  seen[k] = new HashSet<string>( StringComparer.Ordinal );
                        }
                        a.Stacks++;
                        bool v = info ? vis.Contains( k ) : !f.IsHidden && header.Split( '\n' ).Any( l => l.StartsWith( e.Key , StringComparison.Ordinal ) );
                        if( v ) a.Visible++;
                        var val = e.Value.Trim();
                        if( seen[k].Add( val ) )
                        {
                            a.Distinct++;
                            if( a.Values.Count < MaxValues ) a.Values.Add( val.Length > 300 ? val[..300] + " …" : val );
                        }
                    }
                }
            }
        }
        return order.Select( k => A[k] ).ToList();
    }

    /// <summary>Los .i3d / .mi3d de una lista de ficheros y carpetas (las carpetas, enteras).</summary>
    public static List<string> Expand( IEnumerable<string> paths )
    {
        var r = new List<string>();
        foreach( var p in paths )
        {
            if( Directory.Exists( p ) )
                r.AddRange( Directory.EnumerateFiles( p , "*.*" , SearchOption.AllDirectories )
                                     .Where( f => f.EndsWith( ".i3d" , StringComparison.OrdinalIgnoreCase ) || f.EndsWith( ".mi3d" , StringComparison.OrdinalIgnoreCase ) )
                                     .Order( StringComparer.OrdinalIgnoreCase ) );
            else if( File.Exists( p ) ) r.Add( p );
        }
        return r;
    }

    /// <summary>El perfil de serie (profiles\dicom_e11.profile, junto al .exe); null si no esta.</summary>
    public static string? BuiltinProfile()
    {
        var f = Path.Combine( AppContext.BaseDirectory , "profiles" , "dicom_e11.profile" );
        return File.Exists( f ) ? File.ReadAllText( f ) : null;
    }
}
