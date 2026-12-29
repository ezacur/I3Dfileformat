// mi3d.cpp -- escribir y modificar un contenedor .mi3d (SPEC 14): ver mi3d.hpp.
//
// La traduccion de lo que hacian write_MI3D.m, append_MI3D.m, remove_MI3D.m y
// sus private/mi3d_*.m. Leer un .mi3d es i3d::Container (i3d.cpp).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "mi3d.hpp"

#include <cstring>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <set>
#include <thread>
#include <chrono>
#ifdef _WIN32
#include <windows.h>
#endif

namespace i3d {
namespace mi3d {

static std::filesystem::path u8p( const std::string &s ){ return detail::fs_path( s ); }
static std::string i2s( int64_t v ){ return std::to_string( v ); }

// lo que el escritor necesita de un miembro
struct M {
  int n = 0;
  std::string tag , dims;                   // dims: "i x j x k x t"
  detail::Chunk src;                        // sus bytes: un .i3d entero, o un rango de un .mi3d
  int64_t at = -1;                          // su offset en el binario del contenedor
  std::vector<std::string> keys , vals;     // sus info.*, en orden, el valor crudo
  std::vector<bool> vis;                    // cada una, a la vista (y el fichero no es I3Db)
  bool lazyrel = false;                     // un <dicom> con ruta relativa
  std::vector<std::string> note;            // su NOTA: lineas de comentario en la cabecera (SPEC 14.7)
};

// lo de la cabecera del contenedor que no es de los miembros y hay que conservar al
// reescribirla: el titulo de las notas y el corregistro (2026-12-01, la auditoria DF104:
// registration.* del contenedor; append, remove, compact, anonymize, edit... lo conservan)
struct Head {
  std::string nhead;
  Registration reg;
  Head(){}
  Head( const std::string &s ) : nhead( s ) {}
  Head( const char *s ) : nhead( s ) {}
};

// una nota: sus lineas (separadas por LF), sin otros caracteres de control, sin
// blancos al final y sin lineas vacias
static std::vector<std::string> note_lines_( const std::string &t ){
  std::vector<std::string> L;
  for( size_t a = 0 ; a <= t.size() ; ){
    size_t b = t.find( '\n' , a );  if( b == std::string::npos ) b = t.size();
    std::string l = t.substr( a , b - a );
    for( char &c : l ) if( (unsigned char)c < 32 || c == 127 ) c = ' ';
    const size_t e = l.find_last_not_of( ' ' );
    if( e != std::string::npos ) L.push_back( l.substr( 0 , e + 1 ) );
    a = b + 1;
  }
  return L;
}
static std::string note_head_( const std::string &t ){
  std::string h = t;  for( char &c : h ) if( (unsigned char)c < 32 || c == 127 ) c = ' ';
  const size_t a = h.find_first_not_of( ' ' ) , b = h.find_last_not_of( ' ' );
  return a == std::string::npos ? std::string( "notes" ) : h.substr( a , b - a + 1 );
}

static bool lazyrel_( const std::vector<Entry> &E ){ return detail::lazy_relative( E ); }

static M member_( const File &S , const std::string &tag , const detail::Chunk &src ){
  M m;  m.tag = tag;  m.src = src;
  m.dims = i2s( (int64_t)S.grid( 'X' ).size() ) + " x " + i2s( (int64_t)S.grid( 'Y' ).size() ) + " x " +
           i2s( (int64_t)S.grid( 'Z' ).size() ) + " x " + i2s( (int64_t)S.grid( 'T' ).size() );
  // una entrada a la vista empieza su linea por la clave: las de la parte <hidden>
  // no estan en header(), que es la cabecera TAL CUAL. Un I3Db lo esconde todo
  std::set<std::string> V;
  if( !S.hidden() ){
    const std::string &h = S.header();
    for( size_t a = 0 ; a < h.size() ; ){
      size_t b = h.find( '\n' , a );  if( b == std::string::npos ) b = h.size();
      if( h.compare( a , 5 , "info." ) == 0 ){
        size_t k = a + 5;
        while( k < b && ( isalnum( (unsigned char)h[k] ) || h[k] == '_' || h[k] == '.' ) ) k++;
        size_t r = k;  while( r < b && ( h[r] == ' ' || h[r] == '\t' ) ) r++;
        if( r < b && ( h[r] == '[' || h[r] == '(' || h[r] == '=' ) ) V.insert( h.substr( a , k - a ) );
      }
      a = b + 1;
    }
  }
  for( const Entry &e : S.entries() ){
    if( e.key.compare( 0 , 5 , "info." ) != 0 ) continue;
    m.keys.push_back( e.key );  m.vals.push_back( e.value );  m.vis.push_back( V.count( e.key ) > 0 );
  }
  m.lazyrel = lazyrel_( S.entries() );
  return m;
}

// el RESUMEN (SPEC 14.3): una info.key esta si TODOS la tienen con el mismo valor
// crudo; a la vista (V) si lo esta en todos, y si no a la parte oculta (H)
static void summary_( const std::vector<M> &L , std::vector<std::string> &V , std::vector<std::string> &H ){
  V.clear();  H.clear();
  if( L.empty() ) return;
  for( size_t k = 0 ; k < L[0].keys.size() ; k++ ){
    const std::string &key = L[0].keys[k] , &val = L[0].vals[k];
    bool vis = L[0].vis[k] , common = true;
    for( size_t i = 1 ; i < L.size() && common ; i++ ){
      auto j = std::find( L[i].keys.begin() , L[i].keys.end() , key );
      if( j == L[i].keys.end() || L[i].vals[j - L[i].keys.begin()] != val ) common = false;
      else vis = vis && L[i].vis[j - L[i].keys.begin()];
    }
    if( !common ) continue;
    ( vis ? V : H ).push_back( key + " = " + val );
  }
}

static std::vector<uint8_t> hide_( const std::vector<std::string> &H ){
  if( H.empty() ) return {};
  std::string t = "# -- common to every stack\n";
  for( const auto &l : H ) t += l + "\n";
  return detail::hide_block( t );
}

// como mucho MAX_MEMBERS, el tope del lector, ANTES de escribir nada (2026-12-28, ZC109:
// append al de 100 000 devolvia 0 y dejaba un contenedor que ya no se abria)
static void count_ok_( int64_t n , const std::string &f ){
  if( n > MAX_MEMBERS )
    throw Error( "badInput" , "'" + f + "' would have " + i2s( n ) + " members, and a container has at most " + i2s( MAX_MEMBERS ) + ": nothing written" );
}
// los trozos de un fichero que aun no existe, como un Source: la cabecera compuesta pasa por el
// lector antes de escribirla, como hace el escritor de .i3d (FM103; 2026-12-28, ZC109)
struct ChunkSource : Source {
  const std::vector<detail::Chunk> &C;  int64_t n = 0;
  static int64_t len_( const detail::Chunk &c ){ return c.b ? (int64_t)c.b->size() : c.len; }
  explicit ChunkSource( const std::vector<detail::Chunk> &c ) : C( c ){ for( const auto &x : C ) n += len_( x ); }
  int64_t size() const override { return n; }
  int64_t read( int64_t off , void *p , int64_t k ) const override {
    int64_t got = 0 , at = 0;
    for( const auto &x : C ){
      const int64_t sz = len_( x ) , a = off + got - at;
      if( got < k && a >= 0 && a < sz ){
        const int64_t m = std::min( sz - a , k - got );
        if( x.b ) std::memcpy( (char*)p + got , x.b->data() + a , (size_t)m );
        else {
          std::ifstream s( u8p( x.file ) , std::ios::binary );
          s.seekg( x.off + a );
          s.read( (char*)p + got , (std::streamsize)m );
          if( s.gcount() != m ) return got + (int64_t)s.gcount();
        }
        got += m;
      }
      at += sz;
      if( got >= k ) break;
    }
    return got;
  }
};
static void reread_( const std::string &f , const std::vector<detail::Chunk> &ch ){
  std::shared_ptr<const Source> src( new ChunkSource( ch ) );
  try { Container check( src , f ); }
  catch( const Error &e ){ throw Error( "internal" , "the writer made a container its reader refuses (nothing written): [" + e.id + "] " + e.what() ); }
}

static std::string tagsp_( const std::string &t ){ return t.empty() ? "" : t + " "; }

// la cabecera rellena hasta R bytes con la reserva: '#' espacios LF, la headercrc (21 bytes,
// 2026-11-30, la auditoria FM115: la del contenedor con la misma regla que la de un .i3d) y
// '---' LF. R < 0: la justa, con la reserva minima. Vacia si no cabe en R
static std::string text_( const std::vector<M> &L , int N , const std::string &comment , const std::vector<std::string> &V ,
                          int64_t ha , int64_t hb , int64_t R , const Head &hd ){
  std::vector<std::string> lines = { comment.empty() ? std::string( "MI3D" ) : "MI3D  # " + comment };
  std::vector<std::string> D;  size_t w = 0;
  for( const M &m : L ){ D.push_back( "i3d(" + i2s( m.n ) + ") = <i3d @" + i2s( m.at ) + ":" + i2s( m.at + m.src.len - 1 ) + ">" );  w = std::max( w , D.back().size() ); }
  for( size_t i = 0 ; i < L.size() ; i++ ) lines.push_back( D[i] + std::string( w - D[i].size() , ' ' ) + "  # " + tagsp_( L[i].tag ) + "[ " + L[i].dims + " ]" );
  int maxn = 0;  for( const M &m : L ) maxn = std::max( maxn , m.n );
  if( N > 0 && maxn < N ) lines.push_back( "i3d(" + i2s( N ) + ") = <missing>" );
  // el corregistro del contenedor (SPEC 14.1, 3.3; DF104), detras de los miembros
  const std::vector<std::string> RL = detail::registration_lines( hd.reg );
  if( !RL.empty() ){ lines.push_back( "" );  lines.insert( lines.end() , RL.begin() , RL.end() ); }
  // las NOTAS (SPEC 14.7): "# -- <titulo>", y de cada miembro con nota sus lineas,
  // la primera tras su i3d(n), todas desde la misma columna
  size_t wn = 0;
  for( const M &m : L ) if( !m.note.empty() ) wn = std::max( wn , ( "i3d(" + i2s( m.n ) + ")" ).size() );
  if( wn > 0 ){
    lines.push_back( "" );  lines.push_back( "# -- " + note_head_( hd.nhead ) );
    for( const M &m : L ){
      const std::string t = "i3d(" + i2s( m.n ) + ")";
      for( size_t i = 0 ; i < m.note.size() ; i++ )
        lines.push_back( "#  " + ( i == 0 ? t + std::string( wn - t.size() , ' ' ) : std::string( wn , ' ' ) ) + "  " + m.note[i] );
    }
  }
  if( ha >= 0 ){ lines.push_back( "" );  lines.push_back( "header = <folded @" + i2s( ha ) + ":" + i2s( hb ) + ">  # the rest of the header" ); }   // <folded>: DF107
  if( !V.empty() ){ lines.push_back( "" );  lines.push_back( "# -- common to every stack" );  lines.insert( lines.end() , V.begin() , V.end() ); }
  std::string c;  for( const auto &l : lines ) c += l + "\n";
  // lo que el lector exige (SPEC 1), ANTES de escribir nada: un comment, una etiqueta
  // o una nota que no sea UTF-8 dejaria ilegible un .mi3d que era valido (append y
  // remove reescriben la cabecera en su sitio)
  if( !detail::utf8_valid( c ) )
    throw Error( "badInput" , "the comment, a tag or a note is not valid UTF-8: nothing written" );
  const int64_t CRCL = 21;                                     // 'headercrc = xxxxxxxx' LF
  if( R < 0 ) R = (int64_t)c.size() + 6 + CRCL;
  const int64_t pad = R - (int64_t)c.size() - 6 - CRCL;        // '#' pad LF headercrc '---' LF
  if( pad < 0 ) return "";
  const std::string h = detail::seal_header( c + "#" + std::string( (size_t)pad , ' ' ) + "\n" );
  if( (int64_t)h.size() + 4 != R ) throw Error( "internal" , "mi3d: the header with its headercrc is not of its length" );
  return h + "---\n";
}

// los separadores del escritor amable, delante y detras de cada miembro
static std::string open_sep_( const M &m ){ return "****** # " + tagsp_( m.tag ) + "[ " + m.dims + " ]\n"; }
static std::string close_sep_( const M &m ){ return "\n++++++ # " + m.tag + "\n"; }

// el .mi3d entero, todo o nada. El binario: cada miembro entre sus separadores y
// el bloque <hidden> del resumen el ULTIMO. Los offsets son del binario, asi que la
// cabecera no depende de su propia longitud: R = la justa + la reserva
static void write_full_( const std::string &f , std::vector<M> L , int N , int64_t reserve , const std::string &comment , const Head &nhead ){
  count_ok_( N , f );
  std::vector<std::string> V , H;
  summary_( L , V , H );
  const std::vector<uint8_t> hb = hide_( H );
  std::vector<std::vector<uint8_t>> seps;  seps.reserve( 2 * L.size() );
  std::vector<detail::Chunk> ch( 1 );
  int64_t pos = 0;
  for( M &m : L ){
    const std::string o = open_sep_( m ) , c = close_sep_( m );
    seps.emplace_back( o.begin() , o.end() );  seps.emplace_back( c.begin() , c.end() );
    m.at = pos + (int64_t)o.size();
    pos = m.at + m.src.len + (int64_t)c.size();
    detail::Chunk a;  a.b = &seps[seps.size() - 2];
    detail::Chunk z;  z.b = &seps.back();
    ch.push_back( a );  ch.push_back( m.src );  ch.push_back( z );
  }
  int64_t ha = -1 , hz = -1;
  if( !hb.empty() ){ ha = pos;  hz = pos + (int64_t)hb.size() - 1;  detail::Chunk h;  h.b = &hb;  ch.push_back( h ); }
  const std::string h0 = text_( L , N , comment , V , ha , hz , -1 , nhead );
  const std::string head = text_( L , N , comment , V , ha , hz , (int64_t)h0.size() - 2 + reserve , nhead );
  const std::vector<uint8_t> hv( head.begin() , head.end() );
  ch[0].b = &hv;
  reread_( f , ch );
  detail::write_atomic( f , ch );
}

static std::string folder_( const std::string &f ){ return detail::folder_key( f ); }

// los miembros nuevos, de ficheros .i3d. Un "" es un hueco (no da miembro). Un
// Lazy con rutas relativas de OTRA carpeta es un error: en el contenedor se
// resolverian desde la suya (SPEC 14.2)
static std::vector<M> new_( const std::string &container , const std::vector<std::string> &files , const std::vector<int> &ns ,
                            const std::vector<std::string> *tags , bool lazykeep ){
  if( tags && tags->size() != files.size() )
    throw Error( "badInput" , "one tag per file (" + i2s( (int64_t)files.size() ) + ", not " + i2s( (int64_t)tags->size() ) + ")" );
  std::vector<M> L;
  for( size_t i = 0 ; i < files.size() ; i++ ){
    const std::string &f = files[i];
    if( f.empty() ) continue;
    std::error_code ec;
    if( !std::filesystem::is_regular_file( u8p( f ) , ec ) ) throw Error( "badInput" , "no file '" + f + "'" );
    const int64_t size = (int64_t)std::filesystem::file_size( u8p( f ) , ec );
    File S( f );                                       // un .mi3d da badMagic
    std::string tag = tags ? (*tags)[i] : u8p( f ).filename().u8string();
    for( char &c : tag ) if( (unsigned char)c < 32 ) c = ' ';
    detail::Chunk src;  src.file = f;  src.off = 0;  src.len = size;
    M m = member_( S , tag , src );
    if( m.lazyrel && !lazykeep && folder_( f ) != folder_( container ) )
      throw Error( "lazyFolder" , "'" + f + "' is Lazy with RELATIVE paths, and in the container they would resolve from the folder of '" +
                   container + "' (SPEC 14.2). Put the container in its folder, or pass Lazy keep." );
    m.n = ns[i];
    L.push_back( m );
  }
  return L;
}

// las etiquetas de un .mi3d: los comentarios de sus lineas i3d(n), sin el [ dims ]
std::map<int,std::string> tags( const Container &C ){
  std::map<int,std::string> T;
  const std::string &h = C.header();
  for( size_t a = 0 ; a < h.size() ; ){
    size_t b = h.find( '\n' , a );  if( b == std::string::npos ) b = h.size();
    const std::string l = h.substr( a , b - a );
    a = b + 1;
    if( l.compare( 0 , 4 , "i3d(" ) != 0 ) continue;
    size_t p = 4;  while( p < l.size() && l[p] == ' ' ) p++;
    size_t q = p;  while( q < l.size() && isdigit( (unsigned char)l[q] ) ) q++;
    if( q == p || q - p > 9 ) continue;
    const int n = std::stoi( l.substr( p , q - p ) );
    while( q < l.size() && l[q] == ' ' ) q++;
    if( q >= l.size() || l[q] != ')' ) continue;
    const size_t hsh = l.find( '#' , q );
    if( hsh == std::string::npos ) continue;
    std::string t = l.substr( hsh + 1 );
    // sin el [ dims ] del final, y sin espacios a los lados
    size_t e = t.find_last_not_of( " \t" );
    if( e != std::string::npos && t[e] == ']' ){ size_t o = t.rfind( '[' , e );  if( o != std::string::npos ) t = t.substr( 0 , o ); }
    size_t s0 = t.find_first_not_of( " \t" ) , s1 = t.find_last_not_of( " \t" );
    T[n] = s0 == std::string::npos ? "" : t.substr( s0 , s1 - s0 + 1 );
  }
  return T;
}

// las NOTAS de un .mi3d (SPEC 14.7): el bloque "# -- <titulo>" cuya linea siguiente
// es "#  i3d(n)"; cada "#  i3d(n)" empieza la nota de n, y las lineas "#" que la
// siguen (hasta una que no empieza por '#' o vacia) la continuan. El texto, desde
// la columna en que lo escribe text_: tras el i3d(n) mas largo y dos blancos
std::map<int,std::vector<std::string>> notes( const Container &C , std::string &head ){
  std::map<int,std::vector<std::string>> NT;  head.clear();
  std::vector<std::string> H;
  const std::string &h = C.header();
  for( size_t a = 0 ; a < h.size() ; ){
    size_t b = h.find( '\n' , a );  if( b == std::string::npos ) b = h.size();
    std::string l = h.substr( a , b - a );  if( !l.empty() && l.back() == '\r' ) l.pop_back();
    H.push_back( l );  a = b + 1;
  }
  // n del "i3d(n)" en la columna 3 de l, y donde acaba; 0 si no
  auto tok = []( const std::string &l , size_t &e ) -> int {
    if( l.compare( 0 , 7 , "#  i3d(" ) != 0 ) return 0;
    size_t q = 7;  while( q < l.size() && isdigit( (unsigned char)l[q] ) ) q++;
    if( q == 7 || q - 7 > 9 || q >= l.size() || l[q] != ')' ) return 0;
    e = q + 1;  return std::stoi( l.substr( 7 , q - 7 ) );
  };
  for( size_t i = 0 ; i + 1 < H.size() ; i++ ){
    size_t e = 0;
    if( H[i].compare( 0 , 5 , "# -- " ) != 0 || !tok( H[i+1] , e ) ) continue;
    head = H[i].substr( 5 );
    size_t j = i + 1 , col = 0;
    for( ; j < H.size() && !H[j].empty() && H[j][0] == '#' ; j++ ) if( tok( H[j] , e ) ) col = std::max( col , e + 2 );
    int n = 0;
    for( size_t k = i + 1 ; k < j ; k++ ){
      const int t = tok( H[k] , e );  if( t ) n = t;
      std::string s = H[k].size() > col ? H[k].substr( col ) : "";
      const size_t z = s.find_last_not_of( ' ' );
      if( z != std::string::npos ) NT[n].push_back( s.substr( 0 , z + 1 ) );     // sin las vacias (la de la reserva)
    }
    break;
  }
  return NT;
}

// los miembros PRESENTES de un .mi3d, en orden de n; su src es su rango en f; y
// el titulo de sus notas
static std::vector<M> load_( const std::string &f , int &N , std::unique_ptr<Container> &C , Head &hd ){
  std::string &nhead = hd.nhead;
  C.reset( new Container( f ) );
  N = C->count();
  const auto T = tags( *C );
  const auto NT = notes( *C , nhead );
  hd.reg = C->registration();                                 // DF104: se conserva
  std::vector<M> L;
  for( int n = 1 ; n <= N ; n++ ){
    if( !C->present( n ) ) continue;
    int64_t base = 0 , size = 0;
    C->window( n , base , size );
    File S( f , {} , base , size );
    detail::Chunk src;  src.file = f;  src.off = base;  src.len = size;
    auto t = T.find( n );
    M m = member_( S , t == T.end() ? "" : t->second , src );
    m.n = n;
    auto o = NT.find( n );  if( o != NT.end() ) m.note = o->second;
    L.push_back( m );
  }
  return L;
}

static std::string comment_( const std::string &c , const char *who , size_t k ){
  if( c.empty() ) return std::string( who ) + " " + detail::now_text() + ", " + i2s( (int64_t)k ) + " stacks";
  std::string s = c;                                          // en UNA linea: un LF partiria la cabecera
  for( char &ch : s ) if( (unsigned char)ch < 32 || ch == 127 ) ch = ' ';
  return s;
}

// en el sitio, sin mover lo que hay (SPEC 14.4). En este orden, para que el
// fichero valga con lo de antes hasta el ultimo paso:
//   1. los miembros nuevos, con sus separadores, al FINAL del fichero;
//   2. el bloque <hidden> nuevo detras (el viejo queda como bytes sin referencia);
//   3. la cabecera, EN SU SITIO, con la reserva ajustada a la misma longitud R.
// Si la cabecera nueva no cabe en R: el fichero entero, con una reserva nueva.
// keephidden: si el <hidden> nuevo es IGUAL al de ahora, se queda donde esta
// zero: rangos [off, off+len) del FICHERO que quedan sin referencia (los miembros quitados):
// se ponen a cero al final (2026-11-30, la auditoria DF123: un miembro quitado seguia entero,
// con su PatientID legible, hasta compactar). Y el bloque <folded> viejo, si se reemplaza
static bool commit_( const std::string &f , const Container &C , std::vector<M> L , int N , int64_t reserve ,
                     const std::string &comment , bool keephidden , const Head &nhead ,
                     std::vector<std::pair<int64_t,int64_t>> zero = {} ){
  const int64_t R = C.binary_start();
  std::error_code ec;
  int64_t pos = (int64_t)std::filesystem::file_size( u8p( f ) , ec ) - R;     // el final, desde el binario
  if( ec ) throw Error( "cannotOpen" , "cannot read '" + f + "'" );
  const int64_t pos0 = pos;
  std::vector<std::string> V , H;
  summary_( L , V , H );
  const std::vector<uint8_t> hb = hide_( H );
  std::vector<detail::Chunk> app;
  std::vector<std::vector<uint8_t>> seps;  seps.reserve( 2 * L.size() );
  for( M &m : L ){
    if( m.src.file == f ){ m.at = m.src.off - R;  continue; }
    const std::string o = open_sep_( m ) , c = close_sep_( m );
    seps.emplace_back( o.begin() , o.end() );  seps.emplace_back( c.begin() , c.end() );
    m.at = pos + (int64_t)o.size();
    pos = m.at + m.src.len + (int64_t)c.size();
    detail::Chunk a;  a.b = &seps[seps.size() - 2];
    detail::Chunk z;  z.b = &seps.back();
    app.push_back( a );  app.push_back( m.src );  app.push_back( z );
  }
  int64_t ha = -1 , hz = -1;
  if( !hb.empty() ){
    // el bloque <hidden> de ahora: sus bytes y su @a:b
    bool same = false;
    for( const Entry &e : C.entries() ){
      if( e.key != "header" ) continue;
      const Descriptor d = File::parse_descriptor( e.value , e.line );
      if( !detail::is_folded( d.encoding ) || d.offset < 0 || d.length < 0 ) break;
      if( keephidden && d.length == (int64_t)hb.size() ){
        std::ifstream s( u8p( f ) , std::ios::binary );
        s.seekg( R + d.offset );
        std::vector<uint8_t> old( (size_t)d.length );
        s.read( (char*)old.data() , (std::streamsize)old.size() );
        if( s.gcount() == d.length && old == hb ){ same = true;  ha = d.offset;  hz = d.offset + d.length - 1; }
      }
      if( !same ) zero.push_back( { R + d.offset , d.length } );
      break;
    }
    if( !same ){ ha = pos;  hz = pos + (int64_t)hb.size() - 1;  detail::Chunk h;  h.b = &hb;  app.push_back( h ); }
  }
  const std::string head = text_( L , N , comment , V , ha , hz , R , nhead );
  if( head.empty() ){
    for( M &m : L ) m.at = -1;
    write_full_( f , L , N , reserve , comment , nhead );
    return true;
  }
  // la cabecera nueva, por el lector, con el fichero como va a quedar (ZC109)
  {
    const std::vector<uint8_t> hv( head.begin() , head.end() );
    std::vector<detail::Chunk> ch( 2 );
    ch[0].b = &hv;
    ch[1].file = f;  ch[1].off = R;  ch[1].len = pos0;
    ch.insert( ch.end() , app.begin() , app.end() );
    reread_( f , ch );
  }
  // 1, 2: al final
  if( !app.empty() ){
    std::fstream o( u8p( f ) , std::ios::binary | std::ios::in | std::ios::out );
    if( !o ) throw Error( "cannotOpen" , "cannot write '" + f + "'" );
    o.seekp( 0 , std::ios::end );
    // donde se calculo que iria (pos): el final de AHORA tiene que ser el que se leyo
    // (FM123: con el bloqueo, nadie mas escribe entre medias; si no, mejor fallar)
    if( (int64_t)o.tellp() - R != pos0 ) throw Error( "cannotOpen" , "'" + f + "' changed while it was being written (another writer?): nothing changed" );
    detail::copy_chunks( o , app , f );                  // un solo buffer (FM113)
  }
  // 3: la cabecera en su sitio, la misma longitud
  std::fstream o( u8p( f ) , std::ios::binary | std::ios::in | std::ios::out );
  if( !o ) throw Error( "cannotOpen" , "cannot write '" + f + "'" );
  o.seekp( 0 );
  o.write( head.data() , (std::streamsize)head.size() );
  o.flush();
  if( !o ) throw Error( "cannotOpen" , "cannot write the header of '" + f + "'" );
  // 4: los bytes que ya nada referencia, a cero (DF123). Despues de la cabecera: si algo
  // falla antes, el fichero sigue valido con lo de antes
  std::vector<char> z;
  for( const auto &r : zero ){
    if( r.second <= 0 ) continue;
    z.assign( (size_t)std::min<int64_t>( r.second , (int64_t)1 << 22 ) , 0 );
    o.seekp( r.first );
    for( int64_t left = r.second ; left > 0 ; ){ const int64_t k = std::min<int64_t>( left , (int64_t)z.size() );  o.write( z.data() , (std::streamsize)k );  left -= k; }
  }
  o.flush();
  if( !o ) throw Error( "cannotOpen" , "cannot clear the removed bytes of '" + f + "'" );
  return false;
}

// UN ESCRITOR A LA VEZ (2026-11-30, la auditoria FM123: dos mi3d_append a la vez perdian
// miembros y dejaban etiquetas que apuntaban a los datos del otro). Un fichero <f>.lock al
// lado, abierto sin compartir y que se borra al cerrarse, durante toda la operacion:
// append, remove, relabel, compact; y desde 2026-12-28 (ZC101: un append durante un anonymize en
// el sitio devolvia 0 y se perdia) tambien write, anonymize, edit y reorder. Otro escritor
// espera (hasta 30 s) y si no, falla. NO es recursivo: quien ya lo tiene llama a write_files_
//   readonly: el de un src que solo se LEE. Si no se puede crear (una carpeta sin permiso, un
// CD), se lee sin el, como cualquier lector; si lo tiene otro, se espera igual
struct Lock {
#ifdef _WIN32
  HANDLE h = INVALID_HANDLE_VALUE;
  explicit Lock( const std::string &f , bool readonly = false ){
    const std::wstring p = detail::fs_path( f + ".lock" ).wstring();
    int denied = 0;
    for( int t = 0 ; t < 600 ; t++ ){
      h = CreateFileW( p.c_str() , GENERIC_READ | GENERIC_WRITE , 0 , nullptr , OPEN_ALWAYS , FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE , nullptr );
      if( h != INVALID_HANDLE_VALUE ) return;
      const DWORD e = GetLastError();
      // 'acceso denegado' es otro que lo esta borrando (milisegundos) o una carpeta donde no se
      // puede escribir: 2 s seguidos es lo segundo
      denied = e == ERROR_ACCESS_DENIED ? denied + 1 : 0;
      if( ( e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED ) || denied >= 40 ){
        if( readonly ) return;
        throw Error( "cannotOpen" , "cannot write next to '" + f + "' (its .lock: Windows error " + std::to_string( e ) + ")" );
      }
      std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
    }
    throw Error( "busy" , "'" + f + "' is being written by another process (its .lock): try again" );
  }
  ~Lock(){ if( h != INVALID_HANDLE_VALUE ) CloseHandle( h ); }
#else
  explicit Lock( const std::string & , bool = false ){}
#endif
  Lock( const Lock & ) = delete;  Lock &operator=( const Lock & ) = delete;
};
// el de dst y, si es otro fichero, el de src. Siempre en el mismo orden (el de sus rutas
// canonicas): dos procesos, uno de A a B y otro de B a A, no se esperan el uno al otro
struct Lock2 {
  std::unique_ptr<Lock> a , b;
  static std::string key_( const std::string &f ){
    std::string n = u8p( f ).filename().u8string();
    std::transform( n.begin() , n.end() , n.begin() , []( unsigned char c ){ return (char)tolower( c ); } );
    return folder_( f ) + "/" + n;
  }
  Lock2( const std::string &src , const std::string &dst ){
    const std::string s = key_( src ) , d = key_( dst );
    std::error_code ec;
    // el mismo fichero escrito de otra forma (mayusculas con acento, nombre corto 8.3): uno solo
    if( s == d || std::filesystem::equivalent( u8p( src ) , u8p( dst ) , ec ) ){ a.reset( new Lock( dst ) );  return; }
    if( s < d ){ a.reset( new Lock( src , true ) );  b.reset( new Lock( dst ) ); }
    else       { a.reset( new Lock( dst ) );         b.reset( new Lock( src , true ) ); }
  }
};

static int64_t reserve_( int64_t r ){
  if( r == 0 ) return 8192;
  if( r < 2 ) throw Error( "badInput" , "the reserve is the bytes of the reserve line, an integer >= 2" );
  return r;
}

// write de ficheros, con el Lock de f YA cogido (append lo tiene; ZC101)
static void write_files_( const std::string &f , const std::vector<std::string> &files , const std::vector<std::string> *tg , int64_t reserve ,
                          const std::string &comment , bool lazykeep ){
  if( files.empty() ) throw Error( "badInput" , "no files: give the .i3d files to put in the container" );
  count_ok_( (int64_t)files.size() , f );
  std::vector<int> ns;  for( size_t i = 0 ; i < files.size() ; i++ ) ns.push_back( (int)i + 1 );
  std::vector<M> L = new_( f , files , ns , tg , lazykeep );
  write_full_( f , L , (int)files.size() , reserve_( reserve ) , comment_( comment , "mi3d_write" , L.size() ) , "" );
}
void write( const std::string &f , const std::vector<std::string> &files , const std::vector<std::string> *tg , int64_t reserve ,
            const std::string &comment , bool lazykeep ){
  Lock lk( f );
  write_files_( f , files , tg , reserve , comment , lazykeep );
}

// lo mismo, con los miembros en memoria: cada uno se lee (su cabecera, para el
// resumen y sus dimensiones) y se copia byte a byte, como el de un fichero
void write( const std::string &f , const std::vector<Stack> &stacks , int64_t reserve , const std::string &comment , bool lazykeep ,
            const std::string &nhead , const Registration *reg ){
  if( stacks.empty() ) throw Error( "badInput" , "no stacks: give the .i3d to put in the container" );
  count_ok_( (int64_t)stacks.size() , f );
  Lock lk( f );
  std::vector<M> L;
  for( size_t i = 0 ; i < stacks.size() ; i++ ){
    const Stack &s = stacks[i];
    if( !s.bytes ) continue;                                     // un hueco
    const std::string name = "stack " + i2s( (int64_t)i + 1 );
    File S( s.bytes , name );                                    // un .mi3d da badMagic
    std::string tag = s.tag;
    for( char &c : tag ) if( (unsigned char)c < 32 ) c = ' ';
    detail::Chunk src;  src.b = s.bytes.get();  src.len = (int64_t)s.bytes->size();
    M m = member_( S , tag , src );
    if( m.lazyrel && !lazykeep )
      throw Error( "lazyFolder" , name + " is Lazy with RELATIVE paths, and in the container they would resolve from the folder of '" +
                   f + "' (SPEC 14.2). Pass LazyKeep if that is what you want." );
    m.n = (int)i + 1;
    m.note = note_lines_( s.note );
    L.push_back( m );
  }
  Head hd( nhead );  if( reg ) hd.reg = *reg;
  write_full_( f , L , (int)stacks.size() , reserve_( reserve ) , comment_( comment , "mi3d_write" , L.size() ) , hd );
}

void compact( const std::string &f , bool renumber , int64_t reserve , const std::string &comment ){
  Lock lk( f );
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( f , N , C , nh );
  if( renumber ){ for( size_t i = 0 ; i < L.size() ; i++ ) L[i].n = (int)i + 1;  N = (int)L.size(); }
  C.reset();
  write_full_( f , L , N , reserve_( reserve ) , comment_( comment , "mi3d_compact" , L.size() ) , nh );
}

std::vector<edit::Change> anonymize_preview( const std::string &src , const edit::Profile &P ){
  Container C( src );
  std::vector<edit::Change> R;
  for( int n = 1 ; n <= C.count() ; n++ ){
    if( !C.present( n ) ) continue;
    int64_t base = 0 , size = 0;
    C.window( n , base , size );
    File S( src , {} , base , size );
    for( edit::Change c : edit::preview( S , P ) ){ c.member = n;  R.push_back( c ); }
  }
  return R;
}

std::vector<edit::Change> anonymize( const std::string &src , const std::string &dst , const edit::Profile &P , const std::string &comment ){
  Lock2 lk( src , dst );                                 // ZC101
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( src , N , C , nh );
  if( L.empty() ) throw Error( "badInput" , "'" + src + "' has no members" );
  // un Lazy con rutas relativas se resuelve desde la carpeta del contenedor
  if( folder_( src ) != folder_( dst ) )
    for( const M &m : L ) if( m.lazyrel )
      throw Error( "lazyFolder" , "member " + i2s( m.n ) + " of '" + src + "' is Lazy with RELATIVE paths: from the folder of '" + dst +
                   "' they would not resolve (SPEC 14.2). Write it next to the original." );
  // cada miembro editado, a un .i3d temporal al lado de dst (y fuera al final)
  std::vector<std::string> tmp;
  struct Rm { std::vector<std::string> *t; ~Rm(){ for( auto &p : *t ){ std::error_code ec;  std::filesystem::remove( u8p( p ) , ec ); } } } rm{ &tmp };
  std::vector<edit::Change> R;
  std::vector<std::string> files , tg;  std::vector<int> ns;
  for( const M &m : L ){
    File S( src , {} , m.src.off , m.src.len );
    edit::Plan p = edit::plan( S , P );
    tmp.push_back( dst + ".member" + i2s( m.n ) + ".tmp" );
    edit::commit( S , p , tmp.back() );
    for( edit::Change c : p.changes ){ c.member = m.n;  R.push_back( c ); }
    // la etiqueta (el comentario de i3d(n) y de los separadores) suele ser la primera linea
    // del miembro: si cita un valor que deja de estar a la vista, fuera (2026-11-30, FM101)
    std::string tag = m.tag;
    for( const std::string &x : p.unseen ) if( tag.find( x ) != std::string::npos ){ tag.clear();  break; }
    files.push_back( tmp.back() );  tg.push_back( tag );  ns.push_back( m.n );
  }
  std::vector<M> A = new_( dst , files , ns , &tg , true );
  for( size_t i = 0 ; i < A.size() ; i++ ) if( P.notes ) A[i].note = L[i].note;
  C.reset();
  write_full_( dst , A , N , 8192 , comment_( comment , "i3d_anonymize" , A.size() ) , nh );
  Container check( dst );                                // que se lee
  return R;
}

// ====================================================================== el editor
static const M &find_( const std::vector<M> &L , int n , const std::string &f ){
  for( const M &m : L ) if( m.n == n ) return m;
  throw Error( "badInput" , "member " + i2s( n ) + " is not in '" + f + "' (not a hole, and in 1..N)" );
}
static void lazy_dst_( const M &m , const std::string &src , const std::string &dst ){
  if( m.lazyrel && folder_( src ) != folder_( dst ) )
    throw Error( "lazyFolder" , "member " + i2s( m.n ) + " of '" + src + "' is Lazy with RELATIVE paths: from the folder of '" + dst +
                 "' they would not resolve (SPEC 14.2). Write it next to the original." );
}

std::vector<edit::Change> edit_preview( const std::string &src , int n , const edit::Script &S ){
  Container C( src );
  if( n < 1 || n > C.count() || !C.present( n ) ) throw Error( "badInput" , "member " + i2s( n ) + " is not in '" + src + "'" );
  int64_t base = 0 , size = 0;
  C.window( n , base , size );
  File F( src , {} , base , size );
  std::vector<edit::Change> R = edit::apply_preview( F , S );
  for( auto &c : R ) c.member = n;
  return R;
}

std::vector<edit::Change> edit( const std::string &src , const std::string &dst , int n , const edit::Script &S , const std::string &comment ){
  Lock2 lk( src , dst );                                 // ZC101
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( src , N , C , nh );
  const M &m0 = find_( L , n , src );
  lazy_dst_( m0 , src , dst );
  std::vector<std::string> tmp;
  struct Rm { std::vector<std::string> *t; ~Rm(){ for( auto &p : *t ){ std::error_code ec;  std::filesystem::remove( u8p( p ) , ec ); } } } rm{ &tmp };
  tmp.push_back( dst + ".member" + i2s( n ) + ".tmp" );
  edit::Plan p;
  {
    File F( src , {} , m0.src.off , m0.src.len );
    p = edit::plan( F , S.moves , &S.sets );
    edit::commit( F , p , tmp.back() , &S.sets );
  }
  // el miembro nuevo, desde su temporal; los demas, sus rangos de src
  std::error_code ec;
  detail::Chunk c;  c.file = tmp.back();  c.off = 0;  c.len = (int64_t)std::filesystem::file_size( u8p( tmp.back() ) , ec );
  for( M &m : L ) if( m.n == n ){
    M e = member_( File( tmp.back() ) , m.tag , c );
    e.n = n;  e.note = m.note;
    m = e;
  }
  C.reset();
  write_full_( dst , L , N , 8192 , comment_( comment , "mi3d_edit" , L.size() ) , nh );
  Container check( dst );
  for( auto &x : p.changes ) x.member = n;
  return p.changes;
}

void reorder( const std::string &src , const std::string &dst , const std::vector<int> &order , const std::string &comment ){
  Lock2 lk( src , dst );                                 // ZC101
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( src , N , C , nh );
  if( order.size() != L.size() )
    throw Error( "badInput" , "the order has " + i2s( (int64_t)order.size() ) + " members and '" + src + "' has " + i2s( (int64_t)L.size() ) + ": give each present member once" );
  std::vector<M> R;
  std::set<int> seen;
  for( int n : order ){
    if( !seen.insert( n ).second ) throw Error( "badInput" , "member " + i2s( n ) + " is twice in the order" );
    const M &m = find_( L , n , src );
    lazy_dst_( m , src , dst );
    R.push_back( m );
  }
  for( size_t i = 0 ; i < R.size() ; i++ ) R[i].n = (int)i + 1;
  C.reset();
  write_full_( dst , R , (int)R.size() , 8192 , comment_( comment , "mi3d_reorder" , R.size() ) , nh );
  Container check( dst );
}

void extract( const std::string &src , int n , const std::string &dst ){
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( src , N , C , nh );
  const M &m = find_( L , n , src );
  lazy_dst_( m , src , dst );
  std::error_code ec;
  if( std::filesystem::equivalent( u8p( src ) , u8p( dst ) , ec ) ) throw Error( "badInput" , "extract: dst is the container itself" );
  detail::write_atomic( dst , { m.src } );
  File check( dst );                                     // un .i3d que se lee, del mismo tamano
  if( check.window_size() != m.src.len ) throw Error( "internal" , "extract: '" + dst + "' does not have the bytes of member " + i2s( n ) );
}

void relabel( const std::string &f , int n , const std::string *tag , const std::string *note , const std::string &comment ){
  Lock lk( f );
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( f , N , C , nh );
  find_( L , n , f );
  for( M &m : L ) if( m.n == n ){
    if( tag ){ m.tag = *tag;  for( char &c : m.tag ) if( (unsigned char)c < 32 || c == 127 ) c = ' '; }
    if( note ) m.note = note_lines_( *note );
  }
  commit_( f , *C , L , N , 8192 , comment_( comment , "mi3d_relabel" , L.size() ) , true , nh );
}

int reseal( const std::string &f ){
  Lock lk( f );
  std::string h;  int64_t R = 0;  int st = 0;
  { Container C( f );  h = C.header();  R = C.binary_start();  st = C.header_crc(); }
  if( st == 1 ) return 1;
  // la cabecera tal cual en el fichero: tiene que ser la del lector (sin CR) y '---' LF
  std::vector<char> raw( (size_t)R );
  {
    std::ifstream s( u8p( f ) , std::ios::binary );
    s.read( raw.data() , (std::streamsize)R );
    if( s.gcount() != R ) throw Error( "truncated" , "cannot read the header of '" + f + "'" );
  }
  if( std::string( raw.data() , raw.size() ) != h + "---\n" )
    throw Error( "badHeader" , "the header of '" + f + "' has CR LF line ends (or bytes after '---'): rewrite it with 'i3dtool compact', which writes a new headercrc" );
  // sin la headercrc vieja; la ultima linea que es '#' y blancos (la reserva) absorbe la diferencia
  std::vector<std::string> L;
  for( size_t a = 0 ; a < h.size() ; ){
    size_t b = h.find( '\n' , a );  if( b == std::string::npos ) b = h.size();
    L.push_back( h.substr( a , b - a ) );  a = b + 1;
  }
  L.erase( std::remove_if( L.begin() + 1 , L.end() , []( const std::string &l ){
    std::string n;  for( char c : l ) if( c != ' ' && c != '\t' ) n += c;
    return !l.empty() && l[0] != ' ' && l[0] != '\t' && n.compare( 0 , 10 , "headercrc=" ) == 0; } ) , L.end() );
  size_t res = L.size();
  for( size_t i = L.size() ; i-- > 1 ; )                   // la mas larga ('#' y blancos): la reserva
    if( !L[i].empty() && L[i][0] == '#' && L[i].find_first_not_of( ' ' , 1 ) == std::string::npos && ( res == L.size() || L[i].size() > L[res].size() ) ) res = i;
  auto join = [&](){ std::string t;  for( const auto &l : L ) t += l + "\n";  return t; };
  const int64_t need = R - 4;
  const int64_t diff = (int64_t)detail::seal_header( join() ).size() - need;
  if( res == L.size() || (int64_t)L[res].size() - 1 < diff )
    throw Error( "badHeader" , "the header of '" + f + "' has no room for its headercrc (no reserve line '#   ...'): rewrite it with 'i3dtool compact'" );
  if( diff > 0 ) L[res].resize( L[res].size() - (size_t)diff );
  else L[res] += std::string( (size_t)( -diff ) , ' ' );
  const std::string head = detail::seal_header( join() ) + "---\n";
  if( (int64_t)head.size() != R ) throw Error( "internal" , "mi3d reseal: the new header is not of the same length" );
  std::fstream o( u8p( f ) , std::ios::binary | std::ios::in | std::ios::out );
  if( !o ) throw Error( "cannotOpen" , "cannot write '" + f + "'" );
  o.seekp( 0 );
  o.write( head.data() , (std::streamsize)head.size() );
  o.flush();
  if( !o ) throw Error( "cannotOpen" , "cannot write the header of '" + f + "'" );
  return 0;
}

int append( const std::string &f , const std::vector<std::string> &files , const std::vector<std::string> *tg , int64_t reserve ,
            const std::string &comment , bool lazykeep ){
  if( files.empty() || std::any_of( files.begin() , files.end() , []( const std::string &s ){ return s.empty(); } ) )
    throw Error( "badInput" , "the files to append: one or more .i3d paths (no holes: they go at the end)" );
  std::error_code ec;
  Lock lk( f );
  if( !std::filesystem::exists( u8p( f ) , ec ) ){
    write_files_( f , files , tg , reserve , comment , lazykeep );
    return 1;
  }
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( f , N , C , nh );
  count_ok_( (int64_t)N + (int64_t)files.size() , f );
  std::vector<int> ns;  for( size_t i = 0 ; i < files.size() ; i++ ) ns.push_back( N + (int)i + 1 );
  std::vector<M> A = new_( f , files , ns , tg , lazykeep );
  L.insert( L.end() , A.begin() , A.end() );
  commit_( f , *C , L , ns.back() , reserve_( reserve ) , comment_( comment , "mi3d_append" , L.size() ) , false , nh );
  return N + 1;
}

void remove( const std::string &f , const std::vector<int> &ns , const std::string &comment ){
  Lock lk( f );
  int N = 0;  std::unique_ptr<Container> C;
  Head nh;  std::vector<M> L = load_( f , N , C , nh );
  if( ns.empty() ) throw Error( "badInput" , "no members to remove" );
  for( int n : ns )
    if( std::none_of( L.begin() , L.end() , [n]( const M &m ){ return m.n == n; } ) )
      throw Error( "badInput" , "member " + i2s( n ) + " is not in '" + f + "' (1.." + i2s( N ) + ", not the holes)" );
  std::vector<std::pair<int64_t,int64_t>> zero;            // sus bytes, a cero despues (DF123)
  for( const M &m : L ) if( std::count( ns.begin() , ns.end() , m.n ) > 0 ) zero.push_back( { m.src.off , m.src.len } );
  L.erase( std::remove_if( L.begin() , L.end() , [&]( const M &m ){ return std::count( ns.begin() , ns.end() , m.n ) > 0; } ) , L.end() );
  commit_( f , *C , L , N , 8192 , comment_( comment , "mi3d_remove" , L.size() ) , true , nh , zero );
}

} // namespace mi3d
} // namespace i3d
