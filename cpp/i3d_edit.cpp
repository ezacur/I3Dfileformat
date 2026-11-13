// i3d_edit.cpp -- editar la cabecera sin tocar los datos: ver i3d_edit.hpp.
//
// Lo que se hace con un .i3d (o un miembro de un .mi3d):
//   1. la cabecera tal cual (header()) y su parte <hidden> tal cual (hidden_text())
//      se parten en ENTRADAS: su linea, sus continuaciones y los comentarios de
//      linea entera de encima; un comentario '# -- titulo' es el TITULO del bloque
//      de info.* que le sigue (los de write_I3D: Patient, Study...);
//   2. cada info.* / $VARIABLE$ va a donde dice el perfil: a la vista, a la parte
//      oculta, o fuera. Lo demas no se toca;
//   3. se rehace la cabecera con la disposicion de la forma canonica (SPEC 9): las
//      rejillas, transform y los bloques; 'header = <hidden>' justo antes del
//      primer bloque de data; una linea en blanco, los info.* a la vista y otra en
//      blanco. En cada parte los info.* van por bloques, en el orden de los titulos
//      de las dos partes; los que llegan de la otra parte, al final de su bloque.
//      Los comentarios de encima de una entrada que se quita pasan a la siguiente
//      de su parte;
//   4. el binario del original se copia desde su primer bloque (lo de antes, el
//      <hidden> viejo, se queda fuera) y todos los @a se corren lo que cambia el
//      sitio de los bloques: el <hidden> nuevo va el PRIMERO (SPEC 1.2), con el
//      mismo ajuste de su hueco de 0-31 bytes que el escritor.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "i3d_edit.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>

namespace i3d {
namespace edit {

static std::string i2s( int64_t v ){ return std::to_string( v ); }

const char *act_name( Act a ){
  switch( a ){
    case Act::keep:    return "keep";
    case Act::visible: return "visible";
    case Act::hidden:  return "hidden";
    case Act::remove:  return "remove";
  }
  return "?";
}

// ====================================================================== perfil
static std::string trim_( const std::string &s ){
  const size_t a = s.find_first_not_of( " \t\r" );
  if( a == std::string::npos ) return "";
  return s.substr( a , s.find_last_not_of( " \t\r" ) - a + 1 );
}

// un patron con comodines (* ?) como regex: lo demas, literal
static std::string glob_( const std::string &p ){
  std::string r;
  for( char c : p ){
    if( c == '*' ) r += ".*";
    else if( c == '?' ) r += '.';
    else if( std::strchr( "\\^$.|+()[]{}" , c ) ){ r += '\\';  r += c; }
    else r += c;
  }
  return r;
}

Profile Profile::parse( const std::string &text ){
  Profile P;
  int ln = 0;
  for( size_t a = 0 ; a <= text.size() ; ){
    size_t b = text.find( '\n' , a );  if( b == std::string::npos ) b = text.size();
    const std::string l = trim_( text.substr( a , b - a ) );  a = b + 1;  ln++;
    if( l.empty() || l[0] == '#' ) continue;
    const size_t sp = l.find_first_of( " \t" );
    const std::string where = "profile line " + i2s( ln ) + ": ";
    if( sp == std::string::npos ) throw Error( "badProfile" , where + "an action and a pattern, not '" + l + "'" );
    const std::string a0 = l.substr( 0 , sp );
    std::string pat = trim_( l.substr( sp ) );
    // el patron acaba en un '#' que empieza un comentario (fuera de /regex/)
    if( !pat.empty() && pat[0] == '/' ){
      const size_t e = pat.find( '/' , 1 );
      if( e == std::string::npos ) throw Error( "badProfile" , where + "a /regex/ without its closing '/'" );
      const std::string rest = trim_( pat.substr( e + 1 ) );
      if( !rest.empty() && rest[0] != '#' ) throw Error( "badProfile" , where + "one pattern per rule: '" + rest + "' after the regex" );
      pat = pat.substr( 0 , e + 1 );
    } else {
      const size_t h = pat.find( '#' );
      if( h != std::string::npos ) pat = trim_( pat.substr( 0 , h ) );
      if( pat.find_first_of( " \t" ) != std::string::npos ) throw Error( "badProfile" , where + "one pattern per rule, not '" + pat + "'" );
    }
    if( pat.empty() ) throw Error( "badProfile" , where + "no pattern after '" + a0 + "'" );
    if( a0 == "notes" ){
      if( pat == "keep" ) P.notes = true;
      else if( pat == "remove" ) P.notes = false;
      else throw Error( "badProfile" , where + "notes keep | notes remove, not '" + pat + "'" );
      continue;
    }
    Rule r;  r.line = ln;  r.pattern = pat;
    if( a0 == "keep" ) r.act = Act::keep;
    else if( a0 == "visible" ) r.act = Act::visible;
    else if( a0 == "hidden" ) r.act = Act::hidden;
    else if( a0 == "remove" ) r.act = Act::remove;
    else throw Error( "badProfile" , where + "unknown action '" + a0 + "' (keep, visible, hidden, remove, notes)" );
    try {
      if( pat.size() >= 2 && pat.front() == '/' && pat.back() == '/' ){ r.kind = 2;  r.re = std::regex( pat.substr( 1 , pat.size() - 2 ) , std::regex::ECMAScript ); }
      else if( pat.find_first_of( "*?" ) != std::string::npos ){ r.kind = 1;  r.re = std::regex( glob_( pat ) , std::regex::ECMAScript ); }
      else r.kind = 0;
    } catch( const std::regex_error &e ){
      throw Error( "badProfile" , where + "bad pattern '" + pat + "': " + e.what() );
    }
    P.rules.push_back( r );
  }
  return P;
}

const Rule *Profile::match( const std::string &key ) const {
  const bool var = !key.empty() && key[0] == '$';
  for( const Rule &r : rules ){
    const bool rvar = !r.pattern.empty() && ( r.pattern[0] == '$' || ( r.kind == 2 && r.pattern.size() > 1 && r.pattern[1] == '$' ) );
    if( r.kind == 2 ){
      // una regex casa con una variable solo si lo dice ('/^\$.../'), si no '/.*/' las tocaria
      if( var && r.pattern.find( "\\$" ) == std::string::npos ) continue;
      if( std::regex_search( key , r.re ) ) return &r;
      continue;
    }
    if( var != rvar ) continue;
    if( r.kind == 0 ? key == r.pattern : std::regex_match( key , r.re ) ) return &r;
  }
  return nullptr;
}

// ====================================================================== entradas
// la clave de una linea: $NOMBRE$ o [A-Za-z0-9_.]+ (lo mismo que el escritor)
static std::string key_of_( const std::string &l ){
  if( !l.empty() && l[0] == '$' ){
    size_t i = 1;
    while( i < l.size() && ( isalnum( (unsigned char)l[i] ) || l[i] == '_' ) ) i++;
    if( i > 1 && i < l.size() && l[i] == '$' ) return l.substr( 0 , i + 1 );
  }
  size_t i = 0;
  while( i < l.size() && ( isalnum( (unsigned char)l[i] ) || l[i] == '_' || l[i] == '.' ) ) i++;
  return l.substr( 0 , i );
}

struct U {
  std::string key , title;                 // title: el '# -- ...' de su bloque (solo info.*)
  std::vector<std::string> pre , lines;    // los comentarios de encima, y sus lineas
  char part = 'V';                         // donde esta: 'V' a la vista, 'H' oculta
  char to = 'V';                           // donde va; '-' fuera
  bool info = false , var = false;
  size_t order = 0;                        // en su parte
};

static std::vector<std::string> split_( const std::string &t ){
  std::vector<std::string> L;
  for( size_t a = 0 ; a < t.size() ; ){
    size_t b = t.find( '\n' , a );  if( b == std::string::npos ) b = t.size();
    std::string l = t.substr( a , b - a );  if( !l.empty() && l.back() == '\r' ) l.pop_back();
    L.push_back( l );  a = b + 1;
  }
  return L;
}
static bool blank_( const std::string &l ){ return l.find_first_not_of( " \t" ) == std::string::npos; }
static bool title_( const std::string &l ){ return l.compare( 0 , 5 , "# -- " ) == 0; }

// una parte de la cabecera en entradas. magic: la primera linea (la de 'I3D'),
// que se aparta; tail: los comentarios que no preceden a nada (al final)
static void parse_part_( const std::string &text , char part , bool magic , std::vector<U> &out ,
                         std::string *first , std::vector<std::string> &tail ){
  const std::vector<std::string> L = split_( text );
  size_t i = 0;
  if( magic ){ if( L.empty() ) throw Error( "badHeader" , "an empty header" );  *first = L[0];  i = 1; }
  std::string title;  bool fresh = false;           // fresh: un titulo aun sin entrada
  std::vector<std::string> pend;
  size_t order = 0;
  U *last = nullptr;
  for( ; i < L.size() ; i++ ){
    const std::string &l = L[i];
    if( blank_( l ) ){ last = nullptr;  continue; }
    if( l[0] == '#' ){
      if( title_( l ) ){ title = l;  fresh = true; }
      else pend.push_back( l );
      continue;
    }
    if( l[0] == ' ' || l[0] == '\t' ){              // una continuacion
      if( last && pend.empty() ){ last->lines.push_back( l );  continue; }
      pend.push_back( l );                          // sin entrada: se queda como estaba
      continue;
    }
    U u;  u.key = key_of_( l );  u.part = u.to = part;  u.order = order++;
    u.info = u.key.compare( 0 , 5 , "info." ) == 0;
    u.var = u.key.size() > 2 && u.key[0] == '$' && u.key.back() == '$';
    if( u.info ) u.title = title;
    else if( fresh ){ u.pre.push_back( title );  title.clear(); }   // un titulo encima de algo que no es info.*
    fresh = false;
    u.pre.insert( u.pre.end() , pend.begin() , pend.end() );  pend.clear();
    u.lines.push_back( l );
    // lo que es transform en palabras va DEBAJO, y es suyo (el escritor)
    if( u.key == "transform" )
      while( i + 1 < L.size() && !L[i+1].empty() && L[i+1][0] == '#' && !title_( L[i+1] ) ) u.lines.push_back( L[++i] );
    out.push_back( u );
    last = &out.back();
  }
  if( fresh ) pend.insert( pend.begin() , title );
  tail = pend;
}

// los @a de los descriptores de una linea, fuera de comillas y sin el de <hidden>:
// cada uno, corrido delta (y el b de @a:b); minoff, el menor a visto
static std::string shift_( const std::string &l , int64_t delta , int64_t *minoff ){
  std::string out;  out.reserve( l.size() + 8 );
  bool inq = false , ind = false , hid = false;
  for( size_t i = 0 ; i < l.size() ; i++ ){
    const char c = l[i];
    if( inq ){
      out += c;
      if( c == '\\' && i + 1 < l.size() ){ out += l[++i];  continue; }
      if( c == '"' ) inq = false;
      continue;
    }
    if( c == '"' ){ inq = true;  out += c;  continue; }
    if( c == '#' && !ind ){ out += l.substr( i );  break; }          // un comentario
    if( c == '<' ){ ind = true;  hid = l.compare( i + 1 , 6 , "hidden" ) == 0;  out += c;  continue; }
    if( c == '>' ){ ind = false;  out += c;  continue; }
    if( c == '@' && ind && !hid && i + 1 < l.size() && isdigit( (unsigned char)l[i+1] ) ){
      size_t j = i + 1;  while( j < l.size() && isdigit( (unsigned char)l[j] ) ) j++;
      const int64_t a = std::stoll( l.substr( i + 1 , j - i - 1 ) );
      if( minoff ) *minoff = std::min( *minoff , a );
      out += "@" + i2s( a + delta );
      if( j < l.size() && l[j] == ':' && j + 1 < l.size() && isdigit( (unsigned char)l[j+1] ) ){
        size_t k = j + 1;  while( k < l.size() && isdigit( (unsigned char)l[k] ) ) k++;
        out += ":" + i2s( std::stoll( l.substr( j + 1 , k - j - 1 ) ) + delta );
        i = k - 1;
      } else i = j - 1;                                             // @a+n, @a:EOF, @a+Inf: solo a
      continue;
    }
    out += c;
  }
  return out;
}

// los titulos de las dos partes en un orden: los de la vista, y cada uno que solo
// esta en la oculta detras del titulo que le precede alli
static std::vector<std::string> titles_( const std::vector<U> &E ){
  std::vector<std::string> V , H;
  for( const U &u : E ) if( u.info ){
    auto &T = u.part == 'V' ? V : H;
    if( std::find( T.begin() , T.end() , u.title ) == T.end() ) T.push_back( u.title );
  }
  std::vector<std::string> R = V;
  for( size_t i = 0 ; i < H.size() ; i++ ){
    if( std::find( R.begin() , R.end() , H[i] ) != R.end() ) continue;
    size_t at = 0;
    for( size_t j = i ; j-- > 0 ; ){
      auto p = std::find( R.begin() , R.end() , H[j] );
      if( p != R.end() ){ at = (size_t)( p - R.begin() ) + 1;  break; }
    }
    R.insert( R.begin() + (std::ptrdiff_t)at , H[i] );
  }
  // el bloque sin titulo, el primero
  auto e = std::find( R.begin() , R.end() , std::string() );
  if( e != R.end() ){ R.erase( e );  R.insert( R.begin() , std::string() ); }
  return R;
}

Plan plan( const File &F , const Profile &P ){
  Plan out;
  std::vector<U> E;
  std::string first;
  std::vector<std::string> tailV , tailH;
  parse_part_( F.header() , 'V' , true , E , &first , tailV );
  const size_t nV = E.size();
  if( !F.hidden_text().empty() ) parse_part_( F.hidden_text() , 'H' , false , E , nullptr , tailH );

  // 'header = <hidden>' se rehace: fuera, y sus comentarios a la siguiente
  for( size_t i = 0 ; i < nV ; i++ ) if( E[i].key == "header" ){
    E[i].to = '-';
    if( i + 1 < nV ) E[i+1].pre.insert( E[i+1].pre.begin() , E[i].pre.begin() , E[i].pre.end() );
  }

  // 2. a donde va cada uno
  for( U &u : E ){
    if( !u.info && !u.var ) continue;
    const std::string k = u.info ? u.key.substr( 5 ) : u.key;
    const Rule *r = P.match( k );
    const Act a = r ? r->act : Act::keep;
    if( u.var && a == Act::visible )
      throw Error( "badProfile" , "profile line " + i2s( r->line ) + ": a variable (" + u.key + ") is always in the hidden part (SPEC 9)" );
    u.to = a == Act::keep ? u.part : a == Act::visible ? 'V' : a == Act::hidden ? 'H' : '-';
  }
  // una variable que se quita no puede estar en uso
  for( const U &v : E ){
    if( !v.var || v.to != '-' ) continue;
    for( const U &u : E ){
      if( u.to == '-' || &u == &v ) continue;
      for( const std::string &l : u.lines ) if( l.find( v.key ) != std::string::npos )
        throw Error( "inUse" , v.key + " cannot be removed: " + u.key + " uses it" );
    }
  }
  // los comentarios de encima de lo que se quita, a la siguiente de su parte
  for( size_t i = 0 ; i < E.size() ; i++ ){
    if( E[i].to != '-' || E[i].key == "header" || E[i].pre.empty() ) continue;
    for( size_t j = i + 1 ; j < E.size() && E[j].part == E[i].part ; j++ )
      if( E[j].to != '-' ){ E[j].pre.insert( E[j].pre.begin() , E[i].pre.begin() , E[i].pre.end() );  break; }
  }
  for( const U &u : E ) if( ( u.info || u.var ) && u.to != u.part ){
    Change c;  c.key = u.info ? u.key.substr( 5 ) : u.key;  c.from = u.part;  c.to = u.to;
    out.changes.push_back( c );
  }

  // 3. las partes nuevas. Delante de info: lo que no es info.* (ni variable que
  // va a la oculta); en la oculta, primero lo que no es info.* (las variables)
  std::vector<const U*> pre , hpre;
  for( const U &u : E ){
    if( u.to == '-' || u.info ) continue;
    ( u.to == 'V' ? pre : hpre ).push_back( &u );
  }
  const std::vector<std::string> T = titles_( E );
  // los info.* de la parte p, por bloques: los suyos en su orden y los que llegan
  auto infos = [&]( char p ){
    std::vector<std::pair<const std::string*,std::vector<const U*>>> G;
    for( const std::string &t : T ){
      std::vector<const U*> g;
      for( const U &u : E ) if( u.info && u.to == p && u.part == p && u.title == t ) g.push_back( &u );
      for( const U &u : E ) if( u.info && u.to == p && u.part != p && u.title == t ) g.push_back( &u );
      if( !g.empty() ) G.push_back( { &t , g } );
    }
    return G;
  };
  const auto GV = infos( 'V' ) , GH = infos( 'H' );

  // 4. el binario: desde el primer bloque del original
  int64_t oldStart = INT64_MAX;
  for( const U &u : E ){
    if( u.key == "header" ) continue;
    for( const std::string &l : u.lines ) shift_( l , 0 , &oldStart );
  }
  const int64_t bin = F.window_size() - F.binary_start();
  if( oldStart == INT64_MAX || oldStart > bin ) oldStart = bin;

  auto unit_lines = [&]( const U &u , int64_t delta , std::string &t ){
    for( const std::string &c : u.pre ) t += c + "\n";
    for( const std::string &l : u.lines ) t += shift_( l , delta , nullptr ) + "\n";
  };
  auto hidden_text = [&]( int64_t delta ){
    std::string t;
    for( const U *u : hpre ) unit_lines( *u , delta , t );
    for( const auto &g : GH ){
      if( !g.first->empty() ) t += *g.first + "\n";
      for( const U *u : g.second ) unit_lines( *u , delta , t );
    }
    for( const std::string &c : tailH ) t += c + "\n";
    return t;
  };
  const bool anyH = !hpre.empty() || !GH.empty();
  int64_t D = 0;
  std::vector<uint8_t> z;
  if( anyH ){
    const int64_t HOLE = 32;
    bool ok = false;
    for( int it = 0 ; it < 20 && !ok ; it++ ){
      z = detail::hide_block( hidden_text( D - oldStart ) );
      if( (int64_t)z.size() <= D && D - (int64_t)z.size() < HOLE ) ok = true;
      else D = (int64_t)z.size() + HOLE / 2;
    }
    if( !ok ) throw Error( "internal" , "the <hidden> block does not settle in front of the data (20 tries)." );
  }
  const int64_t delta = D - oldStart;

  // la cabecera a la vista
  std::vector<std::string> HV;
  for( const U *u : pre ){
    for( const std::string &c : u->pre ) HV.push_back( c );
    for( const std::string &l : u->lines ) HV.push_back( shift_( l , delta , nullptr ) );
  }
  if( anyH ){
    const std::string h = "header = <hidden @0:" + i2s( (int64_t)z.size() - 1 ) + ">  # the rest of the header";
    // justo delante de la linea del primer bloque de data, como el escritor (los
    // comentarios de encima del bloque quedan encima de esta linea)
    size_t p = HV.size();
    for( size_t i = 0 ; i < HV.size() ; i++ ) if( HV[i].compare( 0 , 4 , "data" ) == 0 ){ p = i;  break; }
    HV.insert( HV.begin() + (std::ptrdiff_t)p , h );
  }
  std::string text = first + "\n";
  for( const std::string &l : HV ) text += l + "\n";
  if( !GV.empty() || !tailV.empty() ){
    text += "\n";
    for( const auto &g : GV ){
      if( !g.first->empty() ) text += *g.first + "\n";
      for( const U *u : g.second ) unit_lines( *u , delta , text );
    }
    for( const std::string &c : tailV ) text += c + "\n";
  }
  text += "\n";
  if( !detail::utf8_valid( text ) ) throw Error( "badHeader" , "the new header is not valid UTF-8" );

  if( F.hidden() ) out.head = detail::i3db_header( text );
  else { text += "---\n";  out.head.assign( text.begin() , text.end() ); }
  if( anyH ){ z.resize( (size_t)D , 0 );  out.hidden = std::move( z ); }
  if( !F.on_disk() ) throw Error( "badInput" , "anonymize works on files on disk, not on " + F.path() );
  out.tail.file = F.path();
  out.tail.off = F.window_base() + F.binary_start() + oldStart;
  out.tail.len = bin - oldStart;
  return out;
}

std::vector<Change> preview( const File &F , const Profile &P ){ return plan( F , P ).changes; }

// los bytes [off, off+n) de un fichero
static std::vector<uint8_t> raw_( const std::string &path , int64_t off , int64_t n ){
  std::ifstream s( detail::fs_path( path ) , std::ios::binary );
  if( !s ) throw Error( "cannotOpen" , "cannot read '" + path + "'" );
  s.seekg( off );
  std::vector<uint8_t> b( (size_t)std::max<int64_t>( n , 0 ) );
  s.read( (char*)b.data() , (std::streamsize)b.size() );
  b.resize( (size_t)s.gcount() );
  return b;
}

// G (el fichero nuevo) frente a F: lo mismo salvo las info.* que se quitan, y los
// bloques con los mismos bytes (el principio y el final de cada uno)
static void check_( const File &F , const File &G , const std::vector<Change> &ch ){
  std::set<std::string> gone;
  for( const Change &c : ch ) if( c.to == '-' ) gone.insert( c.key[0] == '$' ? c.key : "info." + c.key );
  auto bad = [&]( const std::string &w ){ throw Error( "internal" , "anonymize: the new file differs from the original in " + w + ": nothing written" ); };
  if( G.data_shape() != F.data_shape() || G.data_type() != F.data_type() ) bad( "data" );
  for( char g : { 'X' , 'Y' , 'Z' , 'T' } ) if( G.grid( g ) != F.grid( g ) ) bad( std::string( "grid " ) + g );
  if( G.transform() != F.transform() ) bad( "transform" );
  // las entradas: las mismas (salvo las que se quitan y 'header'), con el mismo valor
  // salvo los @ de los descriptores
  std::vector<const Entry*> a , b;
  for( const Entry &e : F.entries() ) if( e.key != "header" && !gone.count( e.key ) ) a.push_back( &e );
  for( const Entry &e : G.entries() ) if( e.key != "header" ) b.push_back( &e );
  if( a.size() != b.size() ) bad( "the number of entries" );
  auto norm = []( const std::string &v ){ return shift_( v , 0 , nullptr ); };
  std::vector<std::pair<Descriptor,Descriptor>> blocks;
  for( const Entry *e : a ){
    const Entry *m = nullptr;
    for( const Entry *x : b ) if( x->key == e->key && x->subs == e->subs ){ m = x;  break; }
    if( !m ) bad( e->key );
    const bool desc = e->value.find( '@' ) != std::string::npos && e->value.find( '<' ) != std::string::npos && ( e->key == "data" || e->key == "thumbnail" );
    if( desc ){
      const Descriptor d1 = File::parse_descriptor( e->value , 0 ) , d2 = File::parse_descriptor( m->value , 0 );
      if( d1.encoding != d2.encoding || d1.type != d2.type || d1.shape != d2.shape || d1.has_crc != d2.has_crc || d1.crc != d2.crc ||
          ( d1.length >= 0 && d1.length != d2.length ) ) bad( e->key + e->subs );
      blocks.push_back( { d1 , d2 } );
    } else {
      // el valor, sin lo que va detras de un comentario (la alineacion puede cambiar)
      if( trim_( norm( e->value ) ) != trim_( norm( m->value ) ) ) bad( e->key );
    }
  }
  // los bytes de cada bloque: el principio y el final, en los dos ficheros
  const int64_t K = 4096;
  for( const auto &p : blocks ){
    const Descriptor &d1 = p.first , &d2 = p.second;
    if( d1.offset < 0 ) continue;
    const int64_t L = d1.length >= 0 ? d1.length : std::min<int64_t>( K , F.window_size() - F.binary_start() - d1.offset );
    const int64_t o1 = F.window_base() + F.binary_start() + d1.offset , o2 = G.window_base() + G.binary_start() + d2.offset;
    const int64_t n = std::min( K , L );
    if( raw_( F.path() , o1 , n ) != raw_( G.path() , o2 , n ) ) bad( "the bytes of a block" );
    if( L > n && raw_( F.path() , o1 + L - n , n ) != raw_( G.path() , o2 + L - n , n ) ) bad( "the bytes of a block" );
  }
}

void commit( const File &F , const Plan &p , const std::string &dst ){
  const std::string tmp = dst + ".anonymize.tmp";
  struct Rm { std::string p; bool keep = false; ~Rm(){ if( !keep ){ std::error_code ec;  std::filesystem::remove( detail::fs_path( p ) , ec ); } } } rm{ tmp };
  std::vector<detail::Chunk> ch;
  detail::Chunk h;  h.b = &p.head;  ch.push_back( h );
  if( !p.hidden.empty() ){ detail::Chunk z;  z.b = &p.hidden;  ch.push_back( z ); }
  if( p.tail.len > 0 ) ch.push_back( p.tail );
  detail::write_atomic( tmp , ch );
  {
    File G( tmp );
    check_( F , G , p.changes );
  }
  std::error_code ec;
  std::filesystem::rename( detail::fs_path( tmp ) , detail::fs_path( dst ) , ec );
  if( ec ) throw Error( "cannotOpen" , "cannot replace '" + dst + "': " + ec.message() );
  rm.keep = true;
}

std::vector<Change> anonymize( const std::string &src , const std::string &dst , const Profile &P ){
  Plan p;
  {
    File F( src );
    p = plan( F , P );
    commit( F , p , dst );
  }
  return p.changes;
}

} // namespace edit
} // namespace i3d
