// Profile.cs -- un perfil de anonimizacion (cpp/i3d_edit.hpp) en C#: leerlo para
// ENSENAR que haria con cada clave, y escribirlo desde lo que se elige en la tabla.
// Quien lo aplica es la DLL (I3DEdit.Anonymize); esto solo tiene que decidir igual
// que ella: una regla por linea, ACCION PATRON, gana la primera que casa, sin
// ninguna keep; patrones exactos, con * ?, o /regex/; las variables, con sus $.
using System.Text;
using System.Text.RegularExpressions;

namespace I3DAnonymizer;

public enum Act { Keep , Visible , Hidden , Remove }

public sealed class Profile
{
    sealed record Rule( Act Act , string Pattern , int Kind , Regex? Re );   // Kind: 0 exacta, 1 comodines, 2 regex

    readonly List<Rule> rules = new();
    public bool Notes { get; private set; } = true;

    public static Act ParseAct( string s ) => s switch
    {
        "keep" => Act.Keep, "visible" => Act.Visible, "hidden" => Act.Hidden, "remove" => Act.Remove,
        _ => throw new FormatException( $"unknown action '{s}' (keep, visible, hidden, remove, notes)" )
    };
    public static string Name( Act a ) => a.ToString().ToLowerInvariant();

    public static Profile Parse( string text )
    {
        var P = new Profile();
        int ln = 0;
        foreach( var raw in text.Replace( "\r" , "" ).Split( '\n' ) )
        {
            ln++;
            var l = raw.Trim();
            if( l.Length == 0 || l[0] == '#' ) continue;
            int sp = l.IndexOfAny( new[] { ' ' , '\t' } );
            if( sp < 0 ) throw new FormatException( $"profile line {ln}: an action and a pattern, not '{l}'" );
            var a = l[..sp];
            var pat = l[sp..].Trim();
            if( pat.StartsWith( '/' ) )
            {
                int e = pat.IndexOf( '/' , 1 );
                if( e < 0 ) throw new FormatException( $"profile line {ln}: a /regex/ without its closing '/'" );
                pat = pat[..( e + 1 )];
            }
            else
            {
                int h = pat.IndexOf( '#' );
                if( h >= 0 ) pat = pat[..h].Trim();
            }
            if( a == "notes" ) { P.Notes = pat != "remove"; continue; }
            var act = ParseAct( a );
            if( pat.Length >= 2 && pat[0] == '/' && pat[^1] == '/' ) P.rules.Add( new Rule( act , pat , 2 , new Regex( pat[1..^1] ) ) );
            else if( pat.IndexOfAny( new[] { '*' , '?' } ) >= 0 )
                P.rules.Add( new Rule( act , pat , 1 , new Regex( "^" + Regex.Escape( pat ).Replace( "\\*" , ".*" ).Replace( "\\?" , "." ) + "$" ) ) );
            else P.rules.Add( new Rule( act , pat , 0 , null ) );
        }
        return P;
    }

    /// <summary>La accion para una clave (sin 'info.'; una variable con sus $); null si ninguna regla casa.</summary>
    public Act? Match( string key )
    {
        bool v = key.StartsWith( '$' );
        foreach( var r in rules )
        {
            if( r.Kind == 2 )
            {
                if( v && !r.Pattern.Contains( "\\$" ) ) continue;
                if( r.Re!.IsMatch( key ) ) return r.Act;
                continue;
            }
            if( v != r.Pattern.StartsWith( '$' ) ) continue;
            if( r.Kind == 0 ? key == r.Pattern : r.Re!.IsMatch( key ) ) return r.Act;
        }
        return null;
    }

    /// <summary>Un perfil con una regla EXACTA por clave que no se queda donde esta, y keep * al final.</summary>
    public static string Write( IEnumerable<(string Key, Act Act)> choices , bool notes , string? header = null )
    {
        var sb = new StringBuilder();
        sb.AppendLine( header ?? $"# I3DAnonymizer {DateTime.Now:yyyy-MM-dd HH:mm}" );
        sb.AppendLine( "# ACTION PATTERN, the first rule that matches wins (cpp/i3d_edit.hpp)" );
        if( !notes ) sb.AppendLine( "notes    remove" );
        foreach( var (k, a) in choices.Where( c => c.Act != Act.Keep ).OrderBy( c => c.Act ).ThenBy( c => c.Key , StringComparer.Ordinal ) )
            sb.AppendLine( $"{Name( a ),-8} {k}" );
        sb.AppendLine( "keep     *" );
        sb.AppendLine( "keep     $*" );
        return sb.ToString();
    }
}
