// i3dtool.cpp -- utilidades de linea de comandos para .i3d y .mi3d, sobre el nucleo
// en C++ (i3d.cpp, i3d_write.cpp, mi3d.cpp, i3d_edit.cpp), enlazado estatico: un
// solo .exe, sin DLL ni MATLAB.
//
//   i3dtool pack      OUT.mi3d A.i3d B.i3d ...      varios .i3d en un .mi3d nuevo
//   i3dtool append    F.mi3d A.i3d ...              al final de uno que ya existe
//   i3dtool remove    F.mi3d N ... [--compact]      quitar miembros (quedan huecos)
//   i3dtool compact   F.mi3d [--renumber]           sin bytes sueltos (y sin huecos)
//   i3dtool extract   F.mi3d [N ...] [--outdir D] [--overwrite]   los miembros, a .i3d sueltos
//   i3dtool dump      F [--member N] [--no-hidden]  la cabecera en texto, con su parte oculta
//   i3dtool verify    F ...                          leer TODO: datos, thumbnail, crc, headercrc
//   i3dtool reseal    F ...                          rehacer la headercrc (tras editar a mano)
//   i3dtool rewrite   F (--i3db | --text) [-o OUT]   la cabecera entera oculta (I3Db) o en texto
//   i3dtool anonymize -p PERFIL F ... [-o OUT | --outdir D [--overwrite]] [--dry-run]
//   i3dtool audit     -p PERFIL RUTA ...             que se ve que el perfil ocultaria
//   i3dtool profile   [e11]                          el perfil DICOM E.1-1 de serie
//
// Codigo de salida: 0 bien, 1 algun fichero fallo, 2 mal uso.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "i3d.hpp"
#include "mi3d.hpp"
#include "i3d_edit.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;
using i3d::Error;
using Args = std::vector<std::string>;

static fs::path P_( const std::string &u8 ){ return fs::u8path( u8 ); }
static std::string U8_( const fs::path &p ){ return p.u8string(); }

static void out_( const std::string &s ){ std::fwrite( s.data() , 1 , s.size() , stdout ); }
static void err_( const std::string &s ){ std::fwrite( s.data() , 1 , s.size() , stderr ); }

struct Usage : std::runtime_error { using std::runtime_error::runtime_error; };

// ---------------------------------------------------------------- argumentos
// las opciones --x / -x (con su valor si lo lleva) y el resto, en orden
struct Opts {
  std::vector<std::string> pos;
  std::map<std::string,std::string> val;
  std::set<std::string> flag;
  bool has( const std::string &k ) const { return flag.count( k ) || val.count( k ); }
  std::string get( const std::string &k , const std::string &d = "" ) const { auto i = val.find( k );  return i == val.end() ? d : i->second; }
};
static Opts parse_( const Args &a , const std::set<std::string> &withValue , const std::set<std::string> &flags ){
  Opts o;
  for( size_t i = 0 ; i < a.size() ; i++ ){
    const std::string &s = a[i];
    if( s.size() > 1 && s[0] == '-' && !( s.size() > 1 && isdigit( (unsigned char)s[1] ) ) ){
      if( withValue.count( s ) ){
        if( i + 1 >= a.size() ) throw Usage( s + " needs a value" );
        o.val[s] = a[++i];
      } else if( flags.count( s ) ) o.flag.insert( s );
      else throw Usage( "unknown option " + s );
    } else o.pos.push_back( s );
  }
  return o;
}

// un numero de miembro: cifras, 1 a 100000; otra cosa es un MAL USO, codigo 2 (2026-11-30, la
// auditoria FM117 f: salia el mensaje de std::stoi y codigo 1)
static int num_( const std::string &s ){
  if( s.empty() || s.size() > 6 || s.find_first_not_of( "0123456789" ) != std::string::npos || std::stoi( s ) < 1 || std::stoi( s ) > 100000 )
    throw Usage( "a member is a number from 1 to 100000, not '" + s + "'" );
  return std::stoi( s );
}

static bool is_mi3d_( const std::string &f ){
  std::ifstream s( P_( f ) , std::ios::binary );
  char m[4] = { 0 , 0 , 0 , 0 };
  s.read( m , 4 );
  return s.gcount() == 4 && std::memcmp( m , "MI3D" , 4 ) == 0;
}

// los .i3d / .mi3d de una lista de ficheros y carpetas (las carpetas, enteras), cada uno con
// su ruta RELATIVA a la carpeta que se dio (un fichero suelto: su nombre). anonymize --outdir
// la conserva (2026-12-01, la auditoria FM104: con solo el nombre, estudio1/001.i3d y
// estudio2/001.i3d iban al mismo fichero de salida y el segundo pisaba al primero)
struct Input { std::string file , rel; };
static std::vector<Input> inputs_( const std::vector<std::string> &in ){
  std::vector<Input> F;
  for( const std::string &p : in ){
    std::error_code ec;
    if( fs::is_directory( P_( p ) , ec ) ){
      fs::path b = P_( p ).lexically_normal();
      if( b.filename().empty() && b.has_parent_path() && b.parent_path() != b ) b = b.parent_path();   // in/ -> in
      std::vector<Input> d;
      for( auto it = fs::recursive_directory_iterator( b , fs::directory_options::skip_permission_denied , ec ) ; it != fs::recursive_directory_iterator() ; it.increment( ec ) ){
        if( ec ) break;
        if( !it->is_regular_file( ec ) ) continue;
        std::string x = it->path().extension().u8string();
        for( char &c : x ) c = (char)tolower( (unsigned char)c );
        if( x != ".i3d" && x != ".mi3d" ) continue;
        fs::path r = it->path().lexically_relative( b );
        if( r.empty() || *r.begin() == ".." ) r = it->path().filename();
        d.push_back( { U8_( it->path() ) , U8_( r ) } );
      }
      std::sort( d.begin() , d.end() , []( const Input &x , const Input &y ){ return x.file < y.file; } );
      F.insert( F.end() , d.begin() , d.end() );
    } else F.push_back( { p , U8_( P_( p ).filename() ) } );
  }
  return F;
}
static std::vector<std::string> expand_( const std::vector<std::string> &in ){
  std::vector<std::string> F;
  for( const Input &x : inputs_( in ) ) F.push_back( x.file );
  return F;
}

// una ruta para comparar: absoluta, sin . ni .., y en minusculas (Windows no distingue)
static std::string path_key_( const std::string &f ){
  std::error_code ec;
  fs::path p = fs::weakly_canonical( P_( f ) , ec );
  if( ec ) p = fs::absolute( P_( f ) , ec );
  std::string s = U8_( p.lexically_normal() );
  for( char &c : s ) c = (char)tolower( (unsigned char)c );
  return s;
}

// ---------------------------------------------------------------- perfiles
static std::string exe_dir_(){
#ifdef _WIN32
  wchar_t b[MAX_PATH * 4];
  DWORD n = GetModuleFileNameW( nullptr , b , (DWORD)( sizeof b / sizeof b[0] ) );
  return U8_( fs::path( std::wstring( b , n ) ).parent_path() );
#else
  return ".";
#endif
}
static std::string read_text_( const std::string &f ){
  std::ifstream s( P_( f ) , std::ios::binary );
  if( !s ) throw Error( "cannotOpen" , "cannot read '" + f + "'" );
  std::ostringstream o;  o << s.rdbuf();
  return o.str();
}
// un nombre de los de serie ("e11"), o la ruta de un fichero de perfil
static std::string profile_path_( const std::string &p ){
  if( p == "e11" || p == "dicom_e11" ){
    for( const char *d : { "profiles" , "../profiles" , "../../profiles" } ){
      const fs::path f = P_( exe_dir_() ) / d / "dicom_e11.profile";
      std::error_code ec;
      if( fs::is_regular_file( f , ec ) ) return U8_( f );
    }
    throw Error( "cannotOpen" , "the built-in profile e11 (profiles/dicom_e11.profile) is not next to i3dtool.exe" );
  }
  return p;
}
static i3d::edit::Profile profile_( const Opts &o ){
  if( !o.val.count( "-p" ) ) throw Usage( "-p PROFILE is needed (a file, or e11)" );
  return i3d::edit::Profile::parse( read_text_( profile_path_( o.get( "-p" ) ) ) );
}
static const char *where_( char c ){ return c == 'V' ? "visible" : c == 'H' ? "hidden" : "removed"; }

// ---------------------------------------------------------------- pack / append / remove / compact
// la etiqueta de un .i3d en el contenedor: el comentario de su primera linea (el de
// write_I3D, "NNN.descripcion (plano)") sin el [ dims ] del final; sin el, su nombre
static std::vector<std::string> tags_of_( const std::vector<std::string> &files ){
  std::vector<std::string> T;
  for( const std::string &f : files ){
    std::string t;
    try {
      i3d::File F( f );
      const std::string &h = F.header();
      std::string l = h.substr( 0 , h.find( '\n' ) );
      const size_t c = l.find( '#' );
      if( c != std::string::npos ){
        t = l.substr( c + 1 );
        const size_t e = t.find_last_not_of( " \t\r" );
        if( e != std::string::npos && t[e] == ']' ){ const size_t o = t.rfind( '[' , e );  if( o != std::string::npos ) t = t.substr( 0 , o ); }
        const size_t a = t.find_first_not_of( " \t" ) , b = t.find_last_not_of( " \t\r" );
        t = a == std::string::npos ? "" : t.substr( a , b - a + 1 );
      }
    } catch( const Error & ){}                         // el escritor dira lo que le pasa
    T.push_back( t.empty() ? P_( f ).stem().u8string() : t );
  }
  return T;
}
static int pack_( const Args &a ){
  Opts o = parse_( a , { "--comment" } , { "--lazy-keep" } );
  if( o.pos.size() < 2 ) throw Usage( "pack OUT.mi3d A.i3d [B.i3d ...]" );
  std::vector<std::string> files( o.pos.begin() + 1 , o.pos.end() );
  const auto tags = tags_of_( files );
  i3d::mi3d::write( o.pos[0] , files , &tags , 0 , o.get( "--comment" ) , o.has( "--lazy-keep" ) );
  out_( "i3dtool pack: " + o.pos[0] + ", " + std::to_string( files.size() ) + " stacks\n" );
  return 0;
}
static int append_( const Args &a ){
  Opts o = parse_( a , { "--comment" } , { "--lazy-keep" } );
  if( o.pos.size() < 2 ) throw Usage( "append F.mi3d A.i3d [B.i3d ...]" );
  std::vector<std::string> files( o.pos.begin() + 1 , o.pos.end() );
  const auto tags = tags_of_( files );
  const int n = i3d::mi3d::append( o.pos[0] , files , &tags , 0 , o.get( "--comment" ) , o.has( "--lazy-keep" ) );
  out_( "i3dtool append: " + o.pos[0] + ", members " + std::to_string( n ) + ".." + std::to_string( n + (int)files.size() - 1 ) + "\n" );
  return 0;
}
static int remove_( const Args &a ){
  Opts o = parse_( a , { "--comment" } , { "--compact" , "--renumber" } );
  if( o.pos.size() < 2 ) throw Usage( "remove F.mi3d N [N ...] [--compact [--renumber]]" );
  std::vector<int> ns;
  for( size_t i = 1 ; i < o.pos.size() ; i++ ){
    ns.push_back( num_( o.pos[i] ) );
  }
  i3d::mi3d::remove( o.pos[0] , ns , o.get( "--comment" ) );
  if( o.has( "--compact" ) || o.has( "--renumber" ) ) i3d::mi3d::compact( o.pos[0] , o.has( "--renumber" ) , 0 , o.get( "--comment" ) );
  out_( "i3dtool remove: " + std::to_string( ns.size() ) + " members out of " + o.pos[0] + ( o.has( "--compact" ) ? " (compacted)" : "" ) + "\n" );
  return 0;
}
static int compact_( const Args &a ){
  Opts o = parse_( a , { "--comment" } , { "--renumber" } );
  if( o.pos.size() != 1 ) throw Usage( "compact F.mi3d [--renumber]" );
  i3d::mi3d::compact( o.pos[0] , o.has( "--renumber" ) , 0 , o.get( "--comment" ) );
  out_( "i3dtool compact: " + o.pos[0] + "\n" );
  return 0;
}

// ---------------------------------------------------------------- extract
static std::string safe_name_( std::string s ){
  for( char &c : s ) if( strchr( "<>:\"/\\|?*" , c ) || (unsigned char)c < 32 ) c = '_';
  while( !s.empty() && ( s.back() == ' ' || s.back() == '.' ) ) s.pop_back();
  if( s.size() > 120 ) s.resize( 120 );
  return s;
}
// como mucho n bytes, sin partir un caracter UTF-8, y sin espacio ni punto al final
static std::string cut_( std::string s , size_t n ){
  if( s.size() > n ){
    while( n > 0 && ( (unsigned char)s[n] & 0xC0 ) == 0x80 ) n--;
    s.resize( n );
  }
  while( !s.empty() && ( s.back() == ' ' || s.back() == '.' ) ) s.pop_back();
  return s;
}
static int extract_( const Args &a ){
  Opts o = parse_( a , { "--outdir" } , { "--lazy-keep" , "--overwrite" } );
  if( o.pos.empty() ) throw Usage( "extract F.mi3d [N ...] [--outdir D] [--overwrite] [--lazy-keep]" );
  const std::string f = o.pos[0];
  std::vector<int> ns;
  for( size_t i = 1 ; i < o.pos.size() ; i++ ){                                     // cada miembro, una vez
    const int n = num_( o.pos[i] );
    if( std::find( ns.begin() , ns.end() , n ) == ns.end() ) ns.push_back( n );
  }
  i3d::Container C( f );
  if( ns.empty() ) for( int n = 1 ; n <= C.count() ; n++ ) if( C.present( n ) ) ns.push_back( n );
  const fs::path dir = o.val.count( "--outdir" ) ? P_( o.get( "--outdir" ) ) : P_( f ).parent_path();
  const auto T = i3d::mi3d::tags( C );
  const std::string stem = P_( f ).stem().u8string();
  // los destinos y sus comprobaciones, de TODOS, antes de escribir nada: uno que ya existe es un
  // error salvo --overwrite, como en anonymize --outdir (2026-12-28, ZC113: un segundo extract
  // sustituia en silencio un .i3d ya editado)
  struct Out { fs::path to;  int64_t base , size; };
  std::vector<Out> W;
  int clash = 0;
  for( int n : ns ){
    int64_t base = 0 , size = 0;
    C.window( n , base , size );                         // y su crc, si lo lleva
    auto t = T.find( n );
    std::string tag = t != T.end() ? t->second : "";
    if( tag.size() >= 4 && _stricmp( tag.c_str() + tag.size() - 4 , ".i3d" ) == 0 ) tag.resize( tag.size() - 4 );
    char num[16];  std::snprintf( num , sizeof num , "%03d" , n );
    // el numero del miembro siempre entra: se recortan el nombre y la etiqueta, no el numero
    // (2026-12-01, al mirar la auditoria FM104: con un nombre de mas de 120 caracteres el recorte
    // se llevaba el numero y todos los miembros iban al mismo fichero)
    const std::string head = cut_( safe_name_( stem ) , 80 ) , etag = cut_( safe_name_( tag ) , 36 );
    const std::string name = safe_name_( head + "." + num + ( etag.empty() ? "" : "." + etag ) ) + ".i3d";
    const fs::path to = dir / P_( name );
    {
      i3d::File S( f , {} , base , size );               // que se lee como un .i3d
      // un Lazy con rutas RELATIVAS, a otra carpeta: no resolverian. Un error (lazyFolder),
      // como en mi3d_extract, salvo --lazy-keep (2026-11-30, la auditoria FM108: era un aviso)
      if( i3d::detail::lazy_relative( S.entries() ) && i3d::detail::folder_key( f ) != i3d::detail::folder_key( U8_( to ) ) ){
        if( !o.has( "--lazy-keep" ) )
          throw Error( "lazyFolder" , "member " + std::to_string( n ) + " is Lazy with RELATIVE paths: from '" + U8_( dir ) + "' they would not resolve (SPEC 14.8); --lazy-keep to extract it anyway" );
        err_( "i3dtool extract: warning: member " + std::to_string( n ) + " is Lazy with relative paths; they resolve from the new folder\n" );
      }
    }
    std::error_code ec;
    if( !o.has( "--overwrite" ) && fs::exists( i3d::detail::fs_path( U8_( to ) ) , ec ) ){ clash++;  err_( "FAIL  '" + U8_( to ) + "' already exists (for member " + std::to_string( n ) + ")\n" ); }
    W.push_back( { to , base , size } );
  }
  if( clash ){
    err_( "i3dtool extract: nothing written: " + std::to_string( clash ) + " output name(s) already exist; remove them, choose another --outdir, or --overwrite\n" );
    return 1;
  }
  std::error_code ec;  fs::create_directories( dir , ec );
  for( const Out &w : W ){
    // a un temporal y renombrado: un fallo a mitad no deja un fichero cortado (ZC113)
    i3d::detail::Chunk c;  c.file = f;  c.off = w.base;  c.len = w.size;
    i3d::detail::write_atomic( U8_( w.to ) , { c } );
    out_( U8_( w.to ) + "\n" );
  }
  return 0;
}

// ---------------------------------------------------------------- dump
static std::string ensure_nl_( const std::string &s ){ return s.empty() || s.back() == '\n' ? s : s + "\n"; }
static void dump_i3d_( const i3d::File &F , bool hidden ){
  if( F.hidden() ) out_( "# (I3Db: the whole header is obfuscated in the file)\n" );
  out_( ensure_nl_( F.header() ) );
  out_( "---\n" );
  if( hidden && !F.hidden_text().empty() ){
    out_( "# ==== the <hidden> part of the header (read as if written in place of 'header = <hidden ...>')\n" );
    out_( ensure_nl_( F.hidden_text() ) );
    out_( "# ==== end of the <hidden> part\n" );
  }
}
static int dump_( const Args &a ){
  Opts o = parse_( a , { "--member" } , { "--no-hidden" } );
  if( o.pos.size() != 1 ) throw Usage( "dump F [--member N] [--no-hidden]" );
  const std::string f = o.pos[0];
  const bool hid = !o.has( "--no-hidden" );
  if( !is_mi3d_( f ) ){ dump_i3d_( i3d::File( f ) , hid );  return 0; }
  i3d::Container C( f );
  const int only = o.val.count( "--member" ) ? num_( o.get( "--member" ) ) : 0;
  if( !only ){
    out_( "# ======== " + f + ": the container\n" );
    out_( ensure_nl_( C.header() ) );
    out_( "---\n" );
    if( hid && !C.hidden_text().empty() ){
      out_( "# ==== the <hidden> part of the container header\n" );
      out_( ensure_nl_( C.hidden_text() ) );
      out_( "# ==== end of the <hidden> part\n" );
    }
  }
  const auto T = i3d::mi3d::tags( C );
  int rc = 0;
  for( int n = 1 ; n <= C.count() ; n++ ){
    if( only && n != only ) continue;
    if( !C.present( n ) ){
      // los huecos seguidos, en UNA linea (2026-11-30, la auditoria FM107)
      int e = n;  while( !only && e < C.count() && !C.present( e + 1 ) ) e++;
      out_( e == n ? "\n# ======== i3d(" + std::to_string( n ) + "): a hole\n" : "\n# ======== i3d(" + std::to_string( n ) + ".." + std::to_string( e ) + "): holes\n" );
      n = e;  continue;
    }
    auto t = T.find( n );
    out_( "\n# ======== i3d(" + std::to_string( n ) + ")" + ( t != T.end() ? "  " + t->second : "" ) + "\n" );
    try { dump_i3d_( C.open( n ) , hid ); }
    catch( const Error &e ){ err_( "i3d(" + std::to_string( n ) + "): [" + e.id + "] " + e.what() + "\n" );  rc = 1; }
  }
  return rc;
}

// ---------------------------------------------------------------- verify
static std::string verify_file_( const i3d::File &F ){
  // BLOQUE A BLOQUE, sin reservar el volumen entero (2026-11-30, la auditoria FM105: un .i3d
  // de 181 bytes que declara 2^48 bytes de data, casi todo <missing>, tumbaba el verify de
  // toda la carpeta con bad_alloc)
  F.verify_blocks();
  std::string s;
  for( size_t i = 0 ; i < F.data_shape().size() ; i++ ) s += ( i ? " x " : "" ) + std::to_string( F.data_shape()[i] );
  s += " " + std::string( i3d::type_name( F.data_type() ) );
  if( F.has_thumbnail() ) s += ", thumbnail";
  int bad = 0;  for( const auto &x : F.infos() ) if( x.kind == 'e' ) bad++;
  if( bad ) s += ", " + std::to_string( bad ) + " unreadable info.*";
  return s;
}
// la headercrc (2026-11-30, la auditoria FM115): si no cuadra es un FALLO de verify (los
// lectores lo leen igual, con un aviso); sin ella, ok pero se dice que la cabecera no esta cubierta
static void header_crc_( int st , const std::string &msg ){
  if( st < 0 ) throw Error( "badHeaderCRC" , msg );
}
static int verify_( const Args &a ){
  Opts o = parse_( a , {} , {} );
  if( o.pos.empty() ) throw Usage( "verify F [F ...]" );
  int rc = 0;
  for( const std::string &f : expand_( o.pos ) ){
    try {
      if( !is_mi3d_( f ) ){
        i3d::File F( f );
        const std::string s = verify_file_( F );
        header_crc_( F.header_crc() , F.header_crc_message() );
        out_( "ok    " + f + "  [" + s + "]" + ( F.header_crc() == 0 ? " (header not covered)" : "" ) + "\n" );
        continue;
      }
      i3d::Container C( f );
      header_crc_( C.header_crc() , C.header_crc_message() );
      int ok = 0 , holes = 0 , bad = 0 , nocrc = 0;
      for( int n = 1 ; n <= C.count() ; n++ ){
        if( !C.present( n ) ){ holes++;  continue; }
        try {
          i3d::File F = C.open( n );
          verify_file_( F );
          header_crc_( F.header_crc() , F.header_crc_message() );
          if( F.header_crc() == 0 ) nocrc++;
          ok++;
        }
        catch( const Error &e ){ bad++;  err_( "FAIL  " + f + " i3d(" + std::to_string( n ) + "): [" + e.id + "] " + e.what() + "\n" ); }
        catch( const std::exception &e ){ bad++;  err_( "FAIL  " + f + " i3d(" + std::to_string( n ) + "): " + e.what() + "\n" ); }
      }
      std::string nc;
      if( C.header_crc() == 0 ) nc = " (header not covered" + std::string( nocrc ? ", nor those of " + std::to_string( nocrc ) + " stacks)" : ")" );
      else if( nocrc ) nc = " (the headers of " + std::to_string( nocrc ) + " stacks not covered)";
      out_( std::string( bad ? "FAIL  " : "ok    " ) + f + "  [" + std::to_string( ok ) + " stacks" + ( holes ? ", " + std::to_string( holes ) + " holes" : "" ) +
            ( bad ? ", " + std::to_string( bad ) + " failed" : "" ) + "]" + nc + "\n" );
      if( bad ) rc = 1;
    } catch( const Error &e ){ err_( "FAIL  " + f + ": [" + e.id + "] " + e.what() + "\n" );  rc = 1; }
      catch( const std::exception &e ){ err_( "FAIL  " + f + ": " + e.what() + "\n" );  rc = 1; }   // bad_alloc...: este fichero, y se sigue (FM105)
  }
  return rc;
}

// ---------------------------------------------------------------- reseal
// la headercrc rehecha, reescribiendo SOLO la cabecera (FM115): para despues de editarla a
// mano. Un .i3d (o I3Db) con i3d::rewrite, en el mismo formato; un .mi3d, la cabecera del
// contenedor en su sitio (mi3d::reseal). Los miembros de un .mi3d no se tocan: si alguno no
// cuadra, se dice (extraerlo, reseal, y volver a meterlo)
static int reseal_( const Args &a ){
  Opts o = parse_( a , {} , {} );
  if( o.pos.empty() ) throw Usage( "reseal F [F ...]" );
  int rc = 0;
  for( const std::string &f : expand_( o.pos ) ){
    try {
      if( !is_mi3d_( f ) ){
        bool hid = false;  int st = 0;
        { i3d::File F( f );  hid = F.hidden();  st = F.header_crc(); }
        i3d::rewrite( f , f , hid );
        i3d::File G( f );
        if( G.header_crc() != 1 ) throw Error( "internal" , "the new headercrc does not match" );
        out_( std::string( st == 1 ? "same  " : "ok    " ) + f + ( st == 1 ? "  (it already matched)" : "" ) + "\n" );
        continue;
      }
      const int st = i3d::mi3d::reseal( f );
      i3d::Container C( f );
      int bad = 0;
      for( int n = 1 ; n <= C.count() ; n++ ){
        if( !C.present( n ) ) continue;
        try { if( C.open( n ).header_crc() < 0 ){ bad++;  err_( "FAIL  " + f + " i3d(" + std::to_string( n ) + "): its own header does not match its headercrc: extract it, reseal it and put it back\n" ); } }
        catch( const std::exception & ){}
      }
      out_( std::string( bad ? "FAIL  " : st == 1 ? "same  " : "ok    " ) + f + ( st == 1 ? "  (it already matched)" : "" ) + "\n" );
      if( bad ) rc = 1;
    } catch( const Error &e ){ err_( "FAIL  " + f + ": [" + e.id + "] " + e.what() + "\n" );  rc = 1; }
      catch( const std::exception &e ){ err_( "FAIL  " + f + ": " + e.what() + "\n" );  rc = 1; }
  }
  return rc;
}

// ---------------------------------------------------------------- rewrite
static int rewrite_( const Args &a ){
  Opts o = parse_( a , { "-o" } , { "--i3db" , "--text" } );
  if( o.pos.size() != 1 || o.has( "--i3db" ) == o.has( "--text" ) ) throw Usage( "rewrite F.i3d (--i3db | --text) [-o OUT]" );
  const std::string dst = o.has( "-o" ) ? o.get( "-o" ) : o.pos[0];
  i3d::rewrite( o.pos[0] , dst , o.has( "--i3db" ) );
  out_( "i3dtool rewrite: " + dst + ( o.has( "--i3db" ) ? " (I3Db)" : " (text header)" ) + "\n" );
  return 0;
}

// ---------------------------------------------------------------- anonymize / audit
static void print_changes_( const std::string &f , const std::vector<i3d::edit::Change> &C ){
  for( const auto &c : C )
    out_( "  " + ( c.member ? "i3d(" + std::to_string( c.member ) + ") " : std::string() ) + c.key + ": " + where_( c.from ) + " -> " + where_( c.to ) + "\n" );
  (void)f;
}
static int anonymize_( const Args &a ){
  Opts o = parse_( a , { "-p" , "-o" , "--outdir" , "--comment" } , { "--dry-run" , "--in-place" , "-v" , "--overwrite" } );
  const i3d::edit::Profile P = profile_( o );
  const auto in = inputs_( o.pos );
  if( in.empty() ) throw Usage( "anonymize -p PROFILE F [F ...] (-o OUT | --outdir D [--overwrite] | --in-place | --dry-run)" );
  if( o.has( "--overwrite" ) && !o.has( "--outdir" ) ) throw Usage( "--overwrite goes with --outdir D" );
  std::vector<std::string> files;  for( const Input &x : in ) files.push_back( x.file );
  const bool dry = o.has( "--dry-run" );
  if( !dry && !o.has( "-o" ) && !o.has( "--outdir" ) && !o.has( "--in-place" ) ) throw Usage( "say where: -o OUT (one file), --outdir D, or --in-place" );
  if( o.has( "-o" ) && files.size() != 1 ) throw Usage( "-o is for one file; for several, --outdir D" );
  // --outdir: cada uno a D\<su ruta relativa> (la de dentro de la carpeta que se dio; un
  // fichero suelto, su nombre), y ANTES de escribir nada: si dos van al mismo destino, o el
  // destino ya existe y no es la propia entrada, no se escribe ninguno y codigo 1 (2026-12-01,
  // la auditoria FM104: el segundo pisaba al primero en silencio, con '2 of 2 files' y codigo 0).
  // --overwrite: un destino que ya existe se sustituye (se escribe a un temporal y se renombra,
  // como toda escritura); dos entradas al mismo destino siguen siendo codigo 1 sin escribir nada
  // (2026-12-01, Ernesto, la auditoria FM104, ronda 4)
  const bool overwrite = o.has( "--overwrite" );
  std::vector<std::string> dsts( in.size() );
  if( o.has( "--outdir" ) && !o.has( "-o" ) ){
    std::map<std::string,size_t> seen;
    std::vector<std::string> bad;
    for( size_t i = 0 ; i < in.size() ; i++ ){
      dsts[i] = U8_( P_( o.get( "--outdir" ) ) / P_( in[i].rel ) );
      const std::string k = path_key_( dsts[i] );
      auto s = seen.find( k );
      std::error_code ec;
      if( s != seen.end() ) bad.push_back( "'" + in[s->second].file + "' and '" + in[i].file + "' would both go to '" + dsts[i] + "'" );
      else if( !overwrite && fs::exists( P_( dsts[i] ) , ec ) && k != path_key_( in[i].file ) ) bad.push_back( "'" + dsts[i] + "' already exists (for '" + in[i].file + "')" );
      seen.emplace( k , i );
    }
    if( !bad.empty() ){
      for( const auto &b : bad ) err_( "FAIL  " + b + "\n" );
      err_( "i3dtool anonymize: nothing " + std::string( dry ? "would be " : "" ) + "written: " + std::to_string( bad.size() ) + " output name(s) clash. Each file keeps its path inside --outdir; "
            "remove what is already there, choose an empty --outdir, or (for names that already exist) --overwrite\n" );
      return 1;
    }
  }
  int rc = 0 , nf = 0;
  std::map<std::string,int> moved;
  for( size_t i = 0 ; i < in.size() ; i++ ){
    const std::string &f = in[i].file;
    std::string dst;
    if( o.has( "-o" ) ) dst = o.get( "-o" );
    else if( o.has( "--outdir" ) ){
      dst = dsts[i];
      if( !dry ){ std::error_code ec;  fs::create_directories( P_( dst ).parent_path() , ec ); }
    } else dst = f;
    try {
      const bool m = is_mi3d_( f );
      std::vector<i3d::edit::Change> C;
      if( dry ) C = m ? i3d::mi3d::anonymize_preview( f , P ) : i3d::edit::preview( i3d::File( f ) , P );
      else C = m ? i3d::mi3d::anonymize( f , dst , P , o.get( "--comment" ) ) : i3d::edit::anonymize( f , dst , P );
      out_( std::string( dry ? "would " : "" ) + f + ( dry ? "" : " -> " + dst ) + ": " + std::to_string( C.size() ) + " changes\n" );
      if( o.has( "-v" ) || dry ) print_changes_( f , C );
      for( const auto &c : C ) moved[c.key + "  " + where_( c.from ) + " -> " + where_( c.to )]++;
      nf++;
    } catch( const Error &e ){ err_( "FAIL  " + f + ": [" + e.id + "] " + e.what() + "\n" );  rc = 1; }
      catch( const std::exception &e ){ err_( "FAIL  " + f + ": " + e.what() + "\n" );  rc = 1; }   // FM122: el lote sigue
  }
  if( files.size() > 1 ){
    out_( "\ni3dtool anonymize: " + std::to_string( nf ) + " of " + std::to_string( files.size() ) + " files; changes by key (stacks):\n" );
    for( const auto &m : moved ) out_( "  " + std::to_string( m.second ) + "\t" + m.first + "\n" );
  }
  return rc;
}

// lo que el perfil ocultaria o quitaria y ahora esta A LA VISTA, fichero a
// fichero; y si el nombre del fichero lleva el PatientID
static int audit_( const Args &a ){
  Opts o = parse_( a , { "-p" } , { "--tsv" } );
  const i3d::edit::Profile P = profile_( o );
  const auto files = expand_( o.pos );
  if( files.empty() ) throw Usage( "audit -p PROFILE F|DIR [...] [--tsv]" );
  const bool tsv = o.has( "--tsv" );
  if( tsv ) out_( "file\tmember\tkey\tnow\tprofile\n" );
  std::map<std::string,int> byKey;  int rc = 0 , nfiles = 0 , exposed = 0 , namepid = 0;
  for( const std::string &f : files ){
    try {
      const bool m = is_mi3d_( f );
      auto C = m ? i3d::mi3d::anonymize_preview( f , P ) : i3d::edit::preview( i3d::File( f ) , P );
      // el PatientID en el nombre del fichero
      std::string pid;
      if( m ){ i3d::Container K( f );  for( int n = 1 ; n <= K.count() && pid.empty() ; n++ ) if( K.present( n ) ){ const i3d::File M = K.open( n );  for( const auto &x : M.infos() ) if( x.name == "PatientID" && x.kind == 't' && !x.text.empty() ) pid = x.text[0]; } }
      else { const i3d::File M( f );  for( const auto &x : M.infos() ) if( x.name == "PatientID" && x.kind == 't' && !x.text.empty() ) pid = x.text[0]; }
      const std::string base = P_( f ).filename().u8string();
      const bool inname = pid.size() >= 3 && base.find( pid ) != std::string::npos;
      std::vector<const i3d::edit::Change*> V;
      for( const auto &c : C ) if( c.from == 'V' ) V.push_back( &c );
      nfiles++;
      if( inname ) namepid++;
      if( V.empty() && !inname ) continue;
      exposed++;
      if( !tsv ) out_( f + ( inname ? "   [the file name contains the PatientID]" : "" ) + "\n" );
      else if( inname ) out_( f + "\t\t(file name)\tPatientID\t\n" );
      std::map<std::string,std::pair<int,char>> K;         // clave -> (miembros, a donde)
      for( const auto *c : V ){ auto &k = K[c->key];  k.first++;  k.second = c->to; }
      for( const auto &k : K ){
        byKey[k.first]++;
        if( tsv ) out_( f + "\t" + std::to_string( k.second.first ) + "\t" + k.first + "\tvisible\t" + where_( k.second.second ) + "\n" );
        else out_( "  " + k.first + "  visible -> " + where_( k.second.second ) + ( m ? "  (" + std::to_string( k.second.first ) + " stacks)" : "" ) + "\n" );
      }
    } catch( const Error &e ){ err_( "FAIL  " + f + ": [" + e.id + "] " + e.what() + "\n" );  rc = 1; }
      catch( const std::exception &e ){ err_( "FAIL  " + f + ": " + e.what() + "\n" );  rc = 1; }
  }
  if( !tsv ){
    out_( "\ni3dtool audit: " + std::to_string( exposed ) + " of " + std::to_string( nfiles ) + " files show what the profile would hide or remove" +
          ( namepid ? "; " + std::to_string( namepid ) + " have the PatientID in their name" : "" ) + "\n" );
    std::vector<std::pair<int,std::string>> S;  for( const auto &k : byKey ) S.push_back( { -k.second , k.first } );
    std::sort( S.begin() , S.end() );
    for( const auto &s : S ) out_( "  " + std::to_string( -s.first ) + "\t" + s.second + "\n" );
  }
  return rc;
}

static int profile_cmd_( const Args &a ){
  const std::string n = a.empty() ? "e11" : a[0];
  out_( read_text_( profile_path_( n ) ) );
  return 0;
}

// ---------------------------------------------------------------- main
static void usage_(){
  out_(
    "i3dtool -- utilities for .i3d and .mi3d files (SPEC.md)\n"
    "\n"
    "  i3dtool pack      OUT.mi3d A.i3d [B.i3d ...] [--comment C]   several .i3d into a new .mi3d\n"
    "  i3dtool append    F.mi3d A.i3d [...] [--comment C]            at the end of an existing one (created if missing)\n"
    "  i3dtool remove    F.mi3d N [N ...] [--compact [--renumber]]   take members out (they become holes)\n"
    "  i3dtool compact   F.mi3d [--renumber]                         drop unreferenced bytes (and the holes)\n"
    "  i3dtool extract   F.mi3d [N ...] [--outdir D] [--overwrite] [--lazy-keep]   members to separate .i3d\n"
    "                    files; writes nothing if one of them already exists, unless --overwrite\n"
    "  i3dtool dump      F [--member N] [--no-hidden]                the header as text, and its hidden part\n"
    "  i3dtool verify    F|DIR [...]                                 read everything: data, thumbnail, crc, headercrc\n"
    "  i3dtool reseal    F|DIR [...]                                 redo the headercrc of a header edited by hand\n"
    "  i3dtool rewrite   F.i3d (--i3db | --text) [-o OUT]            the whole header obfuscated (I3Db) or as text\n"
    "  i3dtool anonymize -p PROFILE F|DIR [...] (-o OUT | --outdir D [--overwrite] | --in-place | --dry-run) [-v]\n"
    "                    move info.* to the visible or the hidden part, or remove them; data untouched;\n"
    "                    --outdir keeps the path inside each folder given, and writes nothing if two\n"
    "                    files would go to the same name or a name there already exists (with\n"
    "                    --overwrite, an existing name is replaced; two to the same name still fail)\n"
    "  i3dtool audit     -p PROFILE F|DIR [...] [--tsv]              what is visible that the profile would hide\n"
    "  i3dtool profile   [e11]                                       print the built-in DICOM PS3.15 E.1-1 profile\n"
    "\n"
    "PROFILE: a file with one rule per line, ACTION PATTERN (first match wins; no match: keep):\n"
    "  remove PatientName | hidden *Date | hidden /(Date|Time)$/ | visible SeriesDescription | keep * | notes remove\n"
    "  actions: keep visible hidden remove; patterns: exact key without 'info.', * ? wildcards, /regex/;\n"
    "  variables with their $ ($DICOMDIR$). 'e11' is profiles/dicom_e11.profile.\n"
    "Exit code: 0 ok, 1 some file failed, 2 bad usage.\n" );
}

static int run_( const Args &all ){
  if( all.empty() || all[0] == "-h" || all[0] == "--help" || all[0] == "help" || all[0] == "/?" ){ usage_();  return all.empty() ? 2 : 0; }
  const std::string cmd = all[0];
  const Args a( all.begin() + 1 , all.end() );
  try {
    if( cmd == "pack" ) return pack_( a );
    if( cmd == "append" ) return append_( a );
    if( cmd == "remove" ) return remove_( a );
    if( cmd == "compact" ) return compact_( a );
    if( cmd == "extract" ) return extract_( a );
    if( cmd == "dump" ) return dump_( a );
    if( cmd == "verify" ) return verify_( a );
    if( cmd == "reseal" ) return reseal_( a );
    if( cmd == "rewrite" ) return rewrite_( a );
    if( cmd == "anonymize" ) return anonymize_( a );
    if( cmd == "audit" ) return audit_( a );
    if( cmd == "profile" ) return profile_cmd_( a );
    err_( "i3dtool: unknown command '" + cmd + "' (i3dtool --help)\n" );
    return 2;
  }
  catch( const Usage &u ){ err_( "i3dtool " + cmd + ": " + u.what() + "\n" );  return 2; }
  catch( const Error &e ){ err_( "i3dtool " + cmd + ": [" + e.id + "] " + e.what() + "\n" );  return 1; }
  catch( const std::exception &e ){ err_( "i3dtool " + cmd + ": " + e.what() + "\n" );  return 1; }
}

#ifdef _WIN32
// los argumentos en UTF-16, a UTF-8 (las rutas con acentos); la consola, en UTF-8
int wmain( int argc , wchar_t **argv ){
  SetConsoleOutputCP( CP_UTF8 );
  Args a;
  for( int i = 1 ; i < argc ; i++ ) a.push_back( fs::path( argv[i] ).u8string() );
  return run_( a );
}
#else
int main( int argc , char **argv ){ return run_( Args( argv + 1 , argv + argc ) ); }
#endif
