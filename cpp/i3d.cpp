// i3d.cpp -- ver i3d.hpp. Implementa SPEC.md draft v0.
//
// NOMINMAX ANTES de todo: las cabeceras de DCMTK incluyen windows.h, cuyas macros
// min/max rompen std::max
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "i3d.hpp"

#include <charconv>
#include <cstring>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <limits>
#include <cmath>
#include <cctype>
#include <type_traits>
#include <filesystem>
#include <mutex>

#ifdef I3D_HAVE_ZLIB
#include <zlib.h>
#endif
#ifdef I3D_HAVE_CHARLS
#include <charls/charls.h>
#endif
#ifdef I3D_HAVE_LODEPNG
#include "lodepng.h"
#endif
#ifdef I3D_HAVE_DCMTK
#include "dcmtk/config/osconfig.h"
#include "dcmtk/dcmdata/dctk.h"
#include "dcmtk/dcmdata/dcrledrg.h"
#include "dcmtk/dcmjpeg/djdecode.h"
#include "dcmtk/dcmdata/dcpixel.h"
#include "dcmtk/dcmdata/dcpixseq.h"
#include "dcmtk/dcmdata/dcpxitem.h"
#endif

namespace i3d {

// ====================================================================== tipos
// logical (2026-11-30, la auditoria DF112): bytes uint8 0/1
static const char *TNAMES[] = { "int8","uint8","int16","uint16","int32","uint32","int64","uint64","single","double","logical" };
static const size_t TSIZES[] = { 1,1,2,2,4,4,8,8,4,8,1 };
static const int NTYPES = 11;

const char *type_name( Type t ){ return t == Type::none ? "none" : TNAMES[ (int)t ]; }
size_t      type_size( Type t ){ return t == Type::none ? 0 : TSIZES[ (int)t ]; }

static Type type_from( const std::string &s ){
  for( int i = 0 ; i < NTYPES ; i++ ) if( s == TNAMES[i] ) return (Type)i;
  return Type::none;
}
Type type_from_name( const std::string &s ){ return type_from( s ); }
static bool is_float( Type t ){ return t == Type::single || t == Type::double_; }
static bool is_signed( Type t ){ return t == Type::int8 || t == Type::int16 || t == Type::int32 || t == Type::int64; }
static int  bits_of( Type t ){ return 8 * (int)type_size( t ); }

// La PROMOCION SIN PERDIDA de SPEC 5.4, hecha de verdad sin perdida.
// (La tabla de DICOMstackRead/promote_ no lo es: con uint32+int8 devuelve
// uint32 y pierde los negativos. Aqui se calcula el tipo que contiene a los dos.)
static Type promote( Type a , Type b ){
  if( a == Type::none ) return b;
  if( b == Type::none || a == b ) return a;
  // logical con otro tipo: como el uint8 que es (2026-11-30, DF112)
  if( a == Type::logical ) a = Type::uint8;
  if( b == Type::logical ) b = Type::uint8;
  if( a == b ) return a;
  if( is_float( a ) || is_float( b ) ){
    // single representa exacto un entero de hasta 24 bits; double, de hasta 53
    auto fits = [&]( Type t , int mant ){ return is_float( t ) ? ( t == Type::single || mant == 53 ) : ( bits_of( t ) - ( is_signed( t ) ? 1 : 0 ) ) <= mant; };
    if( fits( a , 24 ) && fits( b , 24 ) && !( a == Type::double_ || b == Type::double_ ) ) return Type::single;
    if( fits( a , 53 ) && fits( b , 53 ) ) return Type::double_;
    throw Error( "badType" , std::string( "no lossless type holds both " ) + type_name( a ) + " and " + type_name( b ) );
  }
  bool sgn = is_signed( a ) || is_signed( b );
  // bits de magnitud que hacen falta, mas el de signo si lo hay
  auto need = [&]( Type t ){ return is_signed( t ) ? bits_of( t ) : bits_of( t ) + ( sgn ? 1 : 0 ); };
  int n = std::max( need( a ) , need( b ) );
  int w = n <= 8 ? 8 : n <= 16 ? 16 : n <= 32 ? 32 : n <= 64 ? 64 : 0;
  if( !w ) throw Error( "badType" , std::string( "no lossless integer type holds both " ) + type_name( a ) + " and " + type_name( b ) );
  switch( w ){
    case 8:  return sgn ? Type::int8  : Type::uint8;
    case 16: return sgn ? Type::int16 : Type::uint16;
    case 32: return sgn ? Type::int32 : Type::uint32;
    default: return sgn ? Type::int64 : Type::uint64;
  }
}

// ====================================================================== texto
static std::string trim( const std::string &s ){
  size_t a = s.find_first_not_of( " \t\r" );
  if( a == std::string::npos ) return "";
  size_t b = s.find_last_not_of( " \t\r" );
  return s.substr( a , b - a + 1 );
}

// los UNICOS escapes de una cadena (SPEC 2): \" y \\ . Cualquier otra '\' es una
// barra literal -- "D:\dir\x.dcm" es una ruta de Windows, no una cadena con escapes
static bool is_escape( const std::string &s , size_t i ){
  return s[i] == '\\' && i + 1 < s.size() && ( s[i+1] == '"' || s[i+1] == '\\' );
}

// '#' fuera de una cadena entre comillas empieza un comentario
static std::string strip_comment( const std::string &s ){
  bool q = false;
  for( size_t i = 0 ; i < s.size() ; i++ ){
    if( q && is_escape( s , i ) ){ i++; continue; }
    if( s[i] == '"' ) q = !q;
    else if( s[i] == '#' && !q ) return s.substr( 0 , i );
  }
  return s;
}

// Toda ruta es UTF-8 (lo que pasan el MEX, Python y la API en C). En Windows un
// std::ifstream( const char* ) la leeria en la pagina de codigos ANSI, y una
// carpeta "Año" no abriria: se abre como ruta ancha
static std::filesystem::path native_( const std::string &utf8 ){ return detail::fs_path( utf8 ); }

namespace detail {
std::filesystem::path fs_path( const std::string &utf8 ){
  std::filesystem::path p = std::filesystem::u8path( utf8 );
#ifdef _WIN32
  // Win32 corta en MAX_PATH (260, con el temporal '.partNNNN' de write_atomic
  // incluido) salvo con el prefijo \\?\, que pide una ruta absoluta, con '\' y
  // sin '.' ni '..' (no la normaliza nadie). Una corta queda como estaba
  std::wstring w = p.wstring();
  if( w.size() >= 200 && w.rfind( L"\\\\?\\" , 0 ) != 0 ){
    std::error_code ec;
    std::filesystem::path a = std::filesystem::absolute( p , ec );
    if( !ec ){
      std::wstring s = a.lexically_normal().wstring();
      std::replace( s.begin() , s.end() , L'/' , L'\\' );
      if( s.rfind( L"\\\\" , 0 ) == 0 ) s = L"\\\\?\\UNC\\" + s.substr( 2 );   // \\servidor\recurso
      else                              s = L"\\\\?\\" + s;
      return std::filesystem::path( s );
    }
  }
#endif
  return p;
}
}

// una linea de la cabecera; las de la parte <hidden> (SPEC 1.2) van en negativo
static std::string where( int line ){
  return line < 0 ? "hidden line " + std::to_string( -line ) + ": " : "line " + std::to_string( line ) + ": ";
}

static double to_double( const std::string &t , const std::string &what , int line ){
  double v = 0.0;
  // from_chars no acepta '+' delante; el escritor nunca lo pone, pero se tolera. Un
  // '+' seguido de otro signo ('+-5') no lo acepta strtod: tampoco aqui (2026-11-30, la
  // auditoria FM117 c)
  const char *b = t.data() , *e = t.data() + t.size();
  if( b < e && *b == '+' ){ b++;  if( b < e && ( *b == '-' || *b == '+' ) ) throw Error( "badNumber" , where( line ) + "bad number '" + t + "' in " + what ); }
  auto r = std::from_chars( b , e , v );   // redondeo correcto por el estandar
  if( r.ec != std::errc() || r.ptr != e ) throw Error( "badNumber" , where( line ) + "bad number '" + t + "' in " + what );
  return v;
}

static int64_t to_int( const std::string &t , const std::string &what , int line ){
  int64_t v = 0;
  auto r = std::from_chars( t.data() , t.data() + t.size() , v );
  if( r.ec != std::errc() || r.ptr != t.data() + t.size() ) throw Error( "badNumber" , where( line ) + "bad integer '" + t + "' in " + what );
  return v;
}

// un entero sin signo de 64 bits (fill de data uint64: hasta 2^64-1, FM117 b)
static uint64_t to_uint( const std::string &t , const std::string &what , int line ){
  uint64_t v = 0;
  auto r = std::from_chars( t.data() , t.data() + t.size() , v );
  if( r.ec != std::errc() || r.ptr != t.data() + t.size() ) throw Error( "badNumber" , where( line ) + "bad integer '" + t + "' in " + what );
  return v;
}

static std::vector<std::string> split_ws( const std::string &s ){
  std::vector<std::string> out;  std::istringstream is( s );  std::string w;
  while( is >> w ) out.push_back( w );
  return out;
}

std::vector<double> File::parse_numbers( const std::string &value , const std::string &what , int line ){
  std::vector<double> v;
  for( auto &t : split_ws( value ) ) v.push_back( to_double( t , what , line ) );
  return v;
}

// ====================================================================== rejillas
// SPEC 3.1: como mucho 2^24 valores por rejilla (16 777 216: ningun eje de un
// volumen real se acerca; 128 MiB de doubles)
static const double MAX_GRID = 16777216.0;

static std::vector<double> parse_grid( const std::string &name , const std::string &value , int line ){
  // el ':' del rango puede ir pegado o separado
  std::string s;  for( char c : value ){ if( c == ':' ) s += " : "; else s += c; }
  auto tok = split_ws( s );
  std::vector<double> v;
  if( std::find( tok.begin() , tok.end() , ":" ) != tok.end() ){
    if( tok.size() != 5 || tok[1] != ":" || tok[3] != ":" ) throw Error( "badGrid" , where( line ) + "a range is  a : s : b  in " + name );
    double a = to_double( tok[0] , name , line ) , st = to_double( tok[2] , name , line ) , b = to_double( tok[4] , name , line );
    if( !( st > 0 ) ) throw Error( "badGrid" , where( line ) + "the step of " + name + " must be > 0" );
    double nn = std::round( ( b - a ) / st ) + 1;
    // tope (SPEC 3.1): una rejilla de mas de 2^24 valores no es un volumen, es
    // un fichero roto que pediria memoria hasta reventar
    if( !( nn >= 1 && nn <= MAX_GRID ) ) throw Error( "badGrid" , where( line ) + "bad range in " + name + " (" + std::to_string( nn ) + " values; at most 2^24)" );
    int64_t n = (int64_t)nn;
    // que cierre ANTES de reservar: el ultimo valor con las mismas dos
    // operaciones que el bucle
    {
      volatile double p = (double)( n - 1 ) * st;
      if( a + p != b ) throw Error( "badGrid" , where( line ) + "the range of " + name + " does not end exactly at b" );
    }
    v.resize( (size_t)n );
    for( int64_t k = 0 ; k < n ; k++ ){
      // SPEC 3.1: k*s y la suma, DOS operaciones. El volatile impide que el
      // compilador las fusione en una FMA, que daria otros bits
      volatile double p = (double)k * st;
      v[(size_t)k] = a + p;
    }
    if( v.back() != b ) throw Error( "badGrid" , where( line ) + "the range of " + name + " does not end exactly at b" );
  } else {
    if( (double)tok.size() > MAX_GRID ) throw Error( "badGrid" , where( line ) + name + " has more than 2^24 values" );
    for( auto &t : tok ) v.push_back( to_double( t , name , line ) );
  }
  if( v.empty() ) throw Error( "badGrid" , where( line ) + name + " is empty" );
  for( size_t i = 0 ; i < v.size() ; i++ ){
    if( !std::isfinite( v[i] ) ) throw Error( "badGrid" , where( line ) + name + " is not finite" );
    if( i && !( v[i] > v[i-1] ) ) throw Error( "badGrid" , where( line ) + name + " is not strictly increasing" );
  }
  return v;
}

// ====================================================================== descriptores
Descriptor File::parse_descriptor( const std::string &value , int line ){
  Descriptor d;  d.text = value;
  if( value.size() < 2 || value.front() != '<' || value.back() != '>' )
    throw Error( "badDescriptor" , where( line ) + "not a descriptor <...>: " + value );
  std::string s = value.substr( 1 , value.size() - 2 );

  // fichas: palabra, "cadena", {forma}
  struct Tok { char kind; std::string text; };
  std::vector<Tok> T;
  for( size_t i = 0 ; i < s.size() ; ){
    char c = s[i];
    if( c == ' ' || c == '\t' ){ i++; continue; }
    if( c == '"' ){
      std::string out;  i++;
      for( ; i < s.size() && s[i] != '"' ; i++ ){ if( is_escape( s , i ) ) i++; out += s[i]; }
      if( i >= s.size() ) throw Error( "badDescriptor" , where( line ) + "unterminated string in " + value );
      i++;  T.push_back( { '"' , out } );
    } else if( c == '{' ){
      size_t e = s.find( '}' , i );
      if( e == std::string::npos ) throw Error( "badDescriptor" , where( line ) + "unterminated {shape} in " + value );
      T.push_back( { '{' , s.substr( i + 1 , e - i - 1 ) } );  i = e + 1;
    } else {
      size_t e = s.find_first_of( " \t" , i );  if( e == std::string::npos ) e = s.size();
      T.push_back( { 'w' , s.substr( i , e - i ) } );  i = e;
    }
  }
  if( T.empty() || T[0].kind != 'w' ) throw Error( "badDescriptor" , where( line ) + "a descriptor starts with its encoding: " + value );
  d.encoding = T[0].text;

  for( size_t i = 1 ; i < T.size() ; i++ ){
    const Tok &t = T[i];
    if( t.kind == '"' ){ if( !d.path.empty() ) throw Error( "badDescriptor" , where( line ) + "two paths in " + value ); d.path = t.text; continue; }
    if( t.kind == '{' ){
      if( !d.shape.empty() ) throw Error( "badDescriptor" , where( line ) + "two {shape} in " + value );
      for( auto &w : split_ws( t.text ) ) d.shape.push_back( to_int( w , "{shape}" , line ) );
      continue;
    }
    const std::string &w = t.text;
    Type ty = type_from( w );
    if( ty != Type::none ){ if( d.type != Type::none ) throw Error( "badDescriptor" , where( line ) + "two types in " + value ); d.type = ty; continue; }
    if( w[0] == '@' ){
      // @a  |  @a+longitud  |  @a+Inf  |  @a:b (INCLUSIVO, [a,b], como MATLAB)  |  @a:EOF
      std::string body = w.substr( 1 );
      size_t p = body.find_first_of( "+:" );
      d.offset = to_int( body.substr( 0 , p ) , "offset" , line );
      if( p != std::string::npos ){
        std::string rest = body.substr( p + 1 );
        if( body[p] == '+' ){
          d.length = rest == "Inf" ? Descriptor::LEN_EOF : to_int( rest , "length" , line );
        } else {
          if( rest == "EOF" ) d.length = Descriptor::LEN_EOF;
          else {
            int64_t e = to_int( rest , "end offset" , line );
            if( e < d.offset ) throw Error( "badDescriptor" , where( line ) + "@a:b with b < a in " + value );
            d.length = e - d.offset + 1;           // b es el ULTIMO byte del bloque
          }
        }
      }
      if( d.offset < 0 || ( d.length < 0 && d.length != -1 && d.length != Descriptor::LEN_EOF ) )
        throw Error( "badDescriptor" , where( line ) + "negative offset or length in " + value );
      continue;
    }
    // (no hay 'order': los bytes de un bloque van SIEMPRE en i j k t c, i el mas
    // rapido -- SPEC 5.3, decidido 2026-10-13. Un 'order' es un token desconocido)
    if( w == "crc" ){
      // 8 cifras hexadecimales: el CRC-32 de zlib de los bytes DECODIFICADOS del bloque
      if( i + 1 >= T.size() ) throw Error( "badDescriptor" , where( line ) + "crc needs 8 hex digits" );
      const std::string &h = T[i+1].text;
      unsigned long v = 0;
      auto r = std::from_chars( h.data() , h.data() + h.size() , v , 16 );
      if( h.size() != 8 || r.ec != std::errc() || r.ptr != h.data() + h.size() )
        throw Error( "badDescriptor" , where( line ) + "crc needs 8 hex digits, not '" + h + "'" );
      d.has_crc = true;  d.crc = (uint32_t)v;
      i += 1;  continue;
    }
    if( w == "crc0" ){
      // (2026-11-30, la auditoria DF106) el CRC-32 de los bytes del bloque TAL CUAL estan
      // en el fichero, sin decodificar: comprueba una copia sin los codecs. Opcional
      if( i + 1 >= T.size() ) throw Error( "badDescriptor" , where( line ) + "crc0 needs 8 hex digits" );
      const std::string &h = T[i+1].text;
      unsigned long v = 0;
      auto r = std::from_chars( h.data() , h.data() + h.size() , v , 16 );
      if( h.size() != 8 || r.ec != std::errc() || r.ptr != h.data() + h.size() || d.has_crc0 )
        throw Error( "badDescriptor" , where( line ) + "crc0 needs 8 hex digits, once, not '" + h + "'" );
      d.has_crc0 = true;  d.crc0 = (uint32_t)v;
      i += 1;  continue;
    }
    if( w == "shuffle" ){
      // (2026-11-30, la auditoria DF111) los bytes del bloque barajados por elemento antes
      // del zlib: primero el byte 0 de cada elemento, luego el 1... Cambia los bytes: un
      // lector que no lo entiende tiene que fallar (es un token desconocido para el)
      if( d.shuffle ) throw Error( "badDescriptor" , where( line ) + "shuffle twice in " + value );
      d.shuffle = true;  continue;
    }
    if( w == "frames" ){
      if( i + 1 >= T.size() ) throw Error( "badDescriptor" , where( line ) + "frames needs a:b" );
      // frames a:b, 1-based, a <= b. Un 0 o un negativo NO es "todos": antes
      // 'frames 0:0' leia el fichero entero sin decir nada
      const std::string &f = T[i+1].text;  size_t p = f.find( ':' );
      auto fr = [&]( const std::string &x ){
        if( x.empty() || x.find_first_not_of( "0123456789" ) != std::string::npos )
          throw Error( "badDescriptor" , where( line ) + "frames is a:b, 1-based, not '" + f + "'" );
        return to_int( x , "frames" , line );
      };
      d.frame_lo = fr( f.substr( 0 , p ) );
      d.frame_hi = p == std::string::npos ? d.frame_lo : fr( f.substr( p + 1 ) );
      if( d.frame_lo < 1 || d.frame_hi < d.frame_lo ) throw Error( "badDescriptor" , where( line ) + "frames is a:b with 1 <= a <= b, not '" + f + "'" );
      i += 1;  continue;
    }
    throw Error( "badDescriptor" , where( line ) + "unknown token '" + w + "' in " + value );
  }
  // frames solo significa algo en un <dicom>: en otro se ignoraria en silencio
  if( d.frame_lo != -1 && d.encoding != "dicom" )
    throw Error( "badDescriptor" , where( line ) + "frames is for <dicom> only: " + value );
  if( d.shuffle && d.encoding != "zlib" )
    throw Error( "badDescriptor" , where( line ) + "shuffle is for <zlib> only: " + value );
  // crc0 es de bytes que estan en el fichero: ni un <dicom> (sus bytes son otro fichero)
  // ni un <missing> lo pueden llevar
  if( d.has_crc0 && ( d.encoding == "dicom" || d.encoding == "missing" ) )
    throw Error( "badDescriptor" , where( line ) + "crc0 is for a block with bytes in the file, not <" + d.encoding + ">: " + value );
  return d;
}

// ====================================================================== cabecera
// Tope para lo oculto (L) y para lo inflado: 16 MiB (2026-12-01, la auditoria DF109; antes
// 64 MiB, 2026-11-30, FM109 y FM125, y antes 1 GiB, con el que un .i3d valido de 1 MB con una
// linea de espacios hacia que abrirlo usara 4.5 GB). Abrir cuesta unos 4 MB de memoria por
// MB inflado (medido, DF109): 16 MiB son unos 70 MB. La mayor cabecera real, con sus listas
// por plano, ocupa unos MB. Y lo inflado, ademas, como mucho 1032 veces lo comprimido (lo
// mas que comprime deflate)
static const uint64_t MAXH = 16ull << 20;

// Las dos ofuscaciones: la de la cabecera I3Db (SPEC 1.1) y la de un bloque
// <hidden> (SPEC 1.2). El MISMO procedimiento, cada una con SUS constantes (no
// comparten la secuencia k): r(i) = NOT( hidden(i) XOR k(i) ) con
// k(i) = ((i*mult + seed) mod 2^32 >> 8) & 0xFF, y r es el flujo zlib AL REVES
// (su cabecera fija no queda al principio ni en una posicion fija de k).
// Despues se infla. El texto sale con las lineas en LF. 'what': para los mensajes
// crc: si no es NULL, el CRC-32 de los bytes INFLADOS tal cual, antes de tocar
// los finales de linea (el de un bloque: de lo decodificado, SPEC 4)
struct Obfuscation { uint32_t mult , seed; bool reversed; };
static const Obfuscation OBF_I3DB   = { 0x5C2D8F1Bu , 0x49334462u , true };   // "I3Db"
static const Obfuscation OBF_HIDDEN = { 0x7A3F5C29u , 0x68696464u , true };   // "hidd"
static std::string unhide_inflate( std::vector<uint8_t> h , const Obfuscation &o , const std::string &what , uint32_t *crc = nullptr ){
  for( uint64_t i = 0 ; i < h.size() ; i++ ){
    uint32_t x = (uint32_t)i * o.mult + o.seed;                      // mod 2^32: aritmetica de uint32
    h[(size_t)i] = (uint8_t)~( h[(size_t)i] ^ (uint8_t)( ( x >> 8 ) & 0xFFu ) );
  }
  if( o.reversed ) std::reverse( h.begin() , h.end() );
#ifdef I3D_HAVE_ZLIB
  // Inflar POR TRAMOS: el tamano inflado no esta en el fichero. El flujo zlib
  // sabe donde acaba y su Adler-32 comprueba lo inflado. Y tiene que ocupar
  // EXACTAMENTE los bytes que tiene: ni corto, ni con bytes de mas detras
  const uint64_t cap = std::min<uint64_t>( MAXH , (uint64_t)h.size() * 1032u + 1024u );
  std::string raw;
  z_stream zs{};
  if( inflateInit( &zs ) != Z_OK ) throw Error( "internal" , "inflateInit failed" );
  zs.next_in = h.data();  zs.avail_in = (uInt)h.size();
  std::vector<char> chunk( 1 << 16 );
  int z = Z_OK;
  for( ;; ){
    zs.next_out = (Bytef*)chunk.data();  zs.avail_out = (uInt)chunk.size();
    z = inflate( &zs , Z_NO_FLUSH );
    raw.append( chunk.data() , chunk.size() - zs.avail_out );
    if( z == Z_STREAM_END ) break;
    if( z != Z_OK || ( zs.avail_in == 0 && zs.avail_out != 0 ) || raw.size() > cap ) break;
  }
  const bool trailing = zs.avail_in != 0;
  inflateEnd( &zs );
  std::vector<uint8_t>().swap( h );                                   // lo comprimido ya no hace falta
  if( raw.size() > cap ) throw Error( "badHeader" , what + ( cap == MAXH ? " inflates to more than 16 MiB (SPEC 1.1: the limit of a hidden header or a <folded> block)" : " inflates to more than 1032 times its size" ) );
  if( z != Z_STREAM_END ) throw Error( "badHeader" , what + " does not inflate (zlib " + std::to_string( z ) + ")" );
  if( trailing ) throw Error( "badHeader" , what + " has bytes after its zlib stream" );
  if( crc ) *crc = (uint32_t)crc32( crc32( 0L , Z_NULL , 0 ) , (const Bytef*)raw.data() , (uInt)raw.size() );
  // los finales de linea a LF EN SU SITIO, sin otra copia del texto (FM109: antes, el
  // texto inflado, un istringstream y el texto en LF a la vez): fuera el CR de un CRLF (y
  // el del final), y un LF al final
  size_t w = 0;
  for( size_t r = 0 ; r < raw.size() ; r++ ){
    if( raw[r] == '\r' && ( r + 1 == raw.size() || raw[r+1] == '\n' ) ) continue;
    raw[w++] = raw[r];
  }
  raw.resize( w );
  if( !raw.empty() && raw.back() != '\n' ) raw += '\n';
  return raw;
#else
  throw Error( "unsupportedEncoding" , what + " needs zlib (compiled without it)" );
#endif
}

// SPEC 1: la cabecera es UTF-8 (las claves, ASCII). Una secuencia invalida -- un
// Latin-1 escrito a mano, bytes sueltos -- es un error, no texto basura.
// RFC 3629, tabla 3.9 de Unicode: sin formas largas (C0 C1, E0 80-9F, F0 80-8F),
// sin surrogates (ED A0-BF) y nada por encima de U+10FFFF (F4 90-BF, F5-FF). Lo
// mismo que rechaza el decodificador de Python. sign: -1 en la parte <hidden>
static void check_utf8( const std::string &t , const std::string &what , int sign ){
  int line = 1;
  for( size_t i = 0 ; i < t.size() ; ){
    const unsigned char c = (unsigned char)t[i];
    if( c == '\n' ){ line++; i++; continue; }
    // SPEC 1: ningun caracter de control salvo el tabulador (y el CR de un CRLF): un NUL
    // cortaba un texto de i3d_info_text (2026-11-30, la auditoria FM117 a)
    if( ( c < 0x20 && c != '\t' && c != '\r' ) || c == 0x7F ){
      char b[8];  std::snprintf( b , sizeof b , "0x%02X" , (unsigned)c );
      throw Error( "badHeader" , where( sign * line ) + "a control character (" + b + ") in the header (SPEC 1) of " + what );
    }
    int n = c < 0x80 ? 1 : ( c >= 0xC2 && c <= 0xDF ) ? 2 : ( c >= 0xE0 && c <= 0xEF ) ? 3 : ( c >= 0xF0 && c <= 0xF4 ) ? 4 : 0;
    bool ok = n > 0 && i + n <= t.size();
    for( int k = 1 ; ok && k < n ; k++ ){
      const unsigned char b = (unsigned char)t[i+k];
      unsigned char lo = 0x80 , hi = 0xBF;                 // el rango del 2o byte depende del 1o
      if( k == 1 ){
        if( c == 0xE0 ) lo = 0xA0;
        else if( c == 0xED ) hi = 0x9F;
        else if( c == 0xF0 ) lo = 0x90;
        else if( c == 0xF4 ) hi = 0x8F;
      }
      ok = b >= lo && b <= hi;
    }
    if( !ok ) throw Error( "badHeader" , where( sign * line ) + "the header is not valid UTF-8 (SPEC 1) in " + what );
    i += n;
  }
}

// lo mismo para un escritor: true si el lector lo aceptaria (mi3d.cpp, antes de
// escribir una cabecera, que un texto malo no deje el fichero ilegible)
bool detail::utf8_valid( const std::string &t ){
  try { check_utf8( t , "" , 1 ); return true; }
  catch( const Error & ){ return false; }
}

// un istream sobre un Source (bytes en memoria, un IStream...): lo que el lector hace
// con un ifstream (read, gcount, getline, seekg, tellg). Con un bufer de 64 kB; las
// lecturas grandes (un bloque de data) van directas al Source
namespace {
struct VecSource : Source {
  std::shared_ptr<const std::vector<uint8_t>> v;
  explicit VecSource( std::shared_ptr<const std::vector<uint8_t>> b ) : v( std::move( b ) ){}
  int64_t size() const override { return (int64_t)v->size(); }
  int64_t read( int64_t off , void *p , int64_t n ) const override {
    if( off < 0 || off >= size() || n <= 0 ) return 0;
    n = std::min( n , size() - off );
    std::memcpy( p , v->data() + off , (size_t)n );
    return n;
  }
};
struct SrcBuf : std::streambuf {
  const Source &s;  int64_t n , at = 0;  std::vector<char> buf;     // at: la posicion de buf[0]
  explicit SrcBuf( const Source &src ) : s( src ) , n( src.size() ) , buf( 1 << 16 ){ setg( buf.data() , buf.data() , buf.data() ); }
  int64_t pos() const { return at + ( gptr() - eback() ); }
  int_type underflow() override {
    if( gptr() < egptr() ) return traits_type::to_int_type( *gptr() );
    const int64_t p = at + ( egptr() - eback() );
    if( p >= n ) return traits_type::eof();
    const int64_t k = s.read( p , buf.data() , std::min<int64_t>( (int64_t)buf.size() , n - p ) );
    if( k <= 0 ) return traits_type::eof();
    at = p;  setg( buf.data() , buf.data() , buf.data() + k );
    return traits_type::to_int_type( *gptr() );
  }
  std::streamsize xsgetn( char *out , std::streamsize count ) override {
    std::streamsize got = 0;
    while( got < count ){
      if( gptr() < egptr() ){
        const std::streamsize k = std::min<std::streamsize>( egptr() - gptr() , count - got );
        std::memcpy( out + got , gptr() , (size_t)k );  gbump( (int)k );  got += k;  continue;
      }
      if( count - got >= (std::streamsize)buf.size() ){        // grande: directo
        const int64_t p = at + ( egptr() - eback() ) , want = count - got;
        const int64_t k = s.read( p , out + got , want );
        if( k <= 0 ) break;
        got += k;  at = p + k;  setg( buf.data() , buf.data() , buf.data() );
        if( k < want ) break;
        continue;
      }
      if( traits_type::eq_int_type( underflow() , traits_type::eof() ) ) break;
    }
    return got;
  }
  pos_type seekoff( off_type o , std::ios_base::seekdir d , std::ios_base::openmode ) override {
    const int64_t from = d == std::ios_base::beg ? 0 : d == std::ios_base::cur ? pos() : n;
    const int64_t q = from + (int64_t)o;
    if( q < 0 || q > n ) return pos_type( off_type( -1 ) );
    if( q >= at && q <= at + ( egptr() - eback() ) ) setg( eback() , eback() + ( q - at ) , egptr() );
    else { at = q;  setg( buf.data() , buf.data() , buf.data() ); }
    return pos_type( off_type( q ) );
  }
  pos_type seekpos( pos_type q , std::ios_base::openmode m ) override { return seekoff( off_type( q ) , std::ios_base::beg , m ); }
};
struct SrcStream : std::istream {
  SrcBuf b;
  explicit SrcStream( const Source &s ) : std::istream( nullptr ) , b( s ){ rdbuf( &b ); }
};
}

// Un fichero se lee por una VENTANA [base, base+size): el fichero entero (base 0,
// size -1: hasta el final) o un miembro de un .mi3d (SPEC 14). Todo lo que se
// compara con "el tamano del fichero" se compara con size. Deja f en base. src:
// de donde, si no es el fichero de disco (path es entonces solo su nombre)
static std::unique_ptr<std::istream> open_window( const std::string &path , const Source *src , int64_t base , int64_t &size ){
  std::unique_ptr<std::istream> f;
  if( src ) f.reset( new SrcStream( *src ) );
  else {
    f.reset( new std::ifstream( native_( path ) , std::ios::binary ) );
    if( !*f ) throw Error( "cannotOpen" , "cannot open '" + path + "'" );
  }
  f->seekg( 0 , std::ios::end );
  const int64_t fsize = (int64_t)f->tellg();
  if( size < 0 ) size = fsize - base;
  if( base < 0 || base > fsize || size < 0 || size > fsize - base )
    throw Error( "truncated" , "'" + path + "' ends before the bytes asked for" );
  f->seekg( base );
  return f;
}

// La cabecera en texto: hasta la PRIMERA linea que es exactamente --- (CR
// opcional), sin salir de la ventana. b0: donde empieza el binario, desde base
static std::string read_text_header( std::istream &f , int64_t size , const std::string &path , int64_t &b0 ){
  std::string line , text;  int64_t pos = 0;
  while( std::getline( f , line ) ){
    if( pos + (int64_t)line.size() > size ) break;            // se sale de la ventana
    pos += (int64_t)line.size() + 1;
    if( !line.empty() && line.back() == '\r' ) line.pop_back();
    if( line == "---" ){ b0 = std::min( pos , size ); return text; }   // --- al final, sin LF: binario vacio
    text += line;  text += '\n';
  }
  throw Error( "badHeader" , "no terminator line '---' in '" + path + "'" );
}

// Los bytes [off, off+len) de la ventana, comprobados contra ella ANTES de
// reservar. len LEN_EOF: hasta el final de la ventana
static std::vector<uint8_t> read_window( const std::string &path , const Source *src , int64_t base , int64_t size , int64_t off , int64_t len , const std::string &what ){
  if( len == Descriptor::LEN_EOF ) len = size - off;
  if( off < 0 || off > size || len < 0 || len > size - off ) throw Error( "truncated" , "the file ends inside " + what );
  int64_t s = -1;
  auto fp = open_window( path , src , base , s );  std::istream &f = *fp;
  std::vector<uint8_t> buf( (size_t)len );
  f.seekg( base + off );
  f.read( (char*)buf.data() , (std::streamsize)len );
  if( f.gcount() != len ) throw Error( "truncated" , "the file ends inside " + what );
  return buf;
}

File::File( const std::string &path , const std::map<std::string,std::string> &overrides ) : path_( path ) , base_( 0 ) , size_( -1 ){
  open_( overrides );
}

File::File( const std::string &path , const std::map<std::string,std::string> &overrides , int64_t base , int64_t size ) : path_( path ) , base_( base ) , size_( size ){
  if( base < 0 || size < 0 ) throw Error( "badInput" , "a member is a window base >= 0, size >= 0" );
  open_( overrides );
}

File::File( std::shared_ptr<const std::vector<uint8_t>> bytes , const std::string &name , const std::map<std::string,std::string> &overrides )
  : path_( name ) , base_( 0 ) , size_( -1 ){
  if( !bytes ) throw Error( "badInput" , "no bytes" );
  src_ = std::make_shared<VecSource>( std::move( bytes ) );
  open_( overrides );
}

File::File( std::shared_ptr<const Source> src , const std::string &name , const std::map<std::string,std::string> &overrides , int64_t base , int64_t size )
  : path_( name ) , base_( base ) , size_( size ) , src_( std::move( src ) ){
  if( !src_ ) throw Error( "badInput" , "no source" );
  if( base < 0 ) throw Error( "badInput" , "a window base >= 0" );
  open_( overrides );
}

void File::open_( const std::map<std::string,std::string> &overrides ){
  const std::string &path = path_;
  auto fp = open_window( path , src_.get() , base_ , size_ );  std::istream &f = *fp;

  char magic[6] = { 0 , 0 , 0 , 0 , 0 , 0 };
  f.read( magic , 6 );
  const std::streamsize got = f.gcount();
  if( got >= 4 && size_ >= 4 && !std::memcmp( magic , "I3Db" , 4 ) ){
    // SPEC 1.1: la variante OCULTA. "I3Db01" | L | cabecera ofuscada | binario, desde
    // 2026-11-30 (la auditoria DF102: la version en la firma); antes "I3Db" | L | ...
    // pre: los bytes de la firma (6 o 4); el binario empieza en pre + 8 + L
    auto attempt = [&]( int pre ){
      uint8_t len[8];
      f.clear();  f.seekg( base_ + pre );
      f.read( (char*)len , 8 );
      if( f.gcount() != 8 || size_ < pre + 8 ) throw Error( "badHeader" , "truncated I3Db preamble in '" + path + "'" );
      uint64_t L = 0;
      for( int b = 7 ; b >= 0 ; b-- ) L = ( L << 8 ) | len[b];   // little-endian
      // L contra lo que el fichero TIENE, antes de reservar: 20 bytes no pueden
      // pedir 16 MiB. Y despues, un tope
      if( L > (uint64_t)size_ - ( pre + 8 ) ) throw Error( "truncated" , "the file ends inside the hidden header: '" + path + "'" );
      if( L == 0 || L > MAXH ) throw Error( "badHeader" , "implausible hidden header length in '" + path + "' (0, or over 16 MiB)" );
      std::vector<uint8_t> h( (size_t)L );
      f.read( (char*)h.data() , (std::streamsize)L );
      if( (uint64_t)f.gcount() != L ) throw Error( "truncated" , "the file ends inside the hidden header: '" + path + "'" );
      header_ = unhide_inflate( std::move( h ) , OBF_I3DB , "the hidden header of '" + path + "'" );
      b0_ = pre + 8 + (int64_t)L;
    };
    if( got == 6 && !std::memcmp( magic + 4 , "01" , 2 ) ){
      // 'I3Db01'. Un I3Db de antes cuya L empezara por los bytes '0' '1' (L = 12592 mod
      // 65536) se veria igual: si como I3Db01 no se lee, se prueba como el de antes
      try { attempt( 6 );  version_ = 1; }
      catch( const Error &e1 ){
        try { attempt( 4 );  version_ = 0; }
        catch( const Error & ){ throw e1; }
      }
    } else attempt( 4 );
    hidden_ = true;
  } else {
    if( f.gcount() == 4 && !std::memcmp( magic , "MI3D" , 4 ) )
      throw Error( "badMagic" , "'" + path + "' is a .mi3d container, not an .i3d: open one of its members (SPEC 14)" );
    f.clear();  f.seekg( base_ );
    header_ = read_text_header( f , size_ , path , b0_ );
  }

  check_utf8( header_ , "'" + path + "'" , +1 );
  parse_header_();
  for( auto &kv : overrides ){ vars_[ "$" + kv.first + "$" ] = kv.second;  var_given_[ "$" + kv.first + "$" ] = true; }   // mandan
  build_data_();
  build_infos_();
}

// un valor que es SOLO cadenas entre comillas separadas por blancos (SPEC 2,
// Literals) -> sus cadenas sin los escapes \" y \\; false si es otra cosa
static bool parse_strings( const std::string &v , std::vector<std::string> &out ){
  out.clear();
  size_t i = 0;
  for( ;; ){
    while( i < v.size() && std::isspace( (unsigned char)v[i] ) ) i++;
    if( i == v.size() ) break;
    if( v[i] != '"' ) return false;
    std::string s;
    for( i++ ; ; i++ ){
      if( i >= v.size() ) return false;                     // sin cerrar
      if( v[i] == '"' ){ i++; break; }
      if( is_escape( v , i ) ) i++;
      s += v[i];
    }
    if( i < v.size() && !std::isspace( (unsigned char)v[i] ) ) return false;   // "a"b
    out.push_back( std::move( s ) );
  }
  return !out.empty();
}

void File::build_infos_(){
  // SPEC 7: un info.* es una lista de numeros o una de textos. Los textos, con
  // las $VARIABLES$ sustituidas como en una ruta (SPEC 2): info.planes.Filename =
  // "$DICOMDIR$/x.dcm" sale con la ruta de verdad. Lo que no es ni lo uno ni lo
  // otro, crudo ('o'). Una variable mal citada NO impide abrir el fichero: ese
  // info queda como 'e' con su error
  infos_.clear();
  for( auto &e : entries_ ){
    if( e.key.compare( 0 , 5 , "info." ) != 0 ) continue;
    Info I;  I.name = e.key.substr( 5 );
    std::vector<std::string> s;
    if( parse_strings( e.value , s ) ){
      try {
        for( auto &x : s ) I.text.push_back( substitute_( x , e.key ) );
        I.kind = 't';
      } catch( const Error &x ){ I.kind = 'e';  I.err = where( e.line ) + x.what();  I.err_id = x.id;  I.text.clear(); }
    } else {
      try { I.numbers = parse_numbers( e.value , e.key , e.line );  I.kind = I.numbers.empty() ? 'o' : 'n'; }
      catch( const Error & ){ I.kind = 'o'; }
      if( I.kind == 'o' ){ I.numbers.clear();  I.text.assign( 1 , e.value ); }
    }
    infos_.push_back( std::move( I ) );
  }
}

std::string File::substitute_( const std::string &s0 , const std::string &what ) const {
  // $NOMBRE$ -> su valor, que entra TAL CUAL (no se vuelve a mirar); $$ -> un $
  // literal (SPEC 2, decidido 2026-10-23: \\srv\C$\... se escribe C$$); un $ sin
  // pareja es un error. En las rutas de los descriptores y en los textos de info.*
  std::string p;
  for( size_t i = 0 ; i < s0.size() ; ){
    if( s0[i] != '$' ){ p += s0[i++]; continue; }
    if( i + 1 < s0.size() && s0[i+1] == '$' ){ p += '$';  i += 2;  continue; }
    const size_t b = s0.find( '$' , i + 1 );
    if( b == std::string::npos ) throw Error( "badVariable" , "unclosed $ in " + what + " '" + s0 + "' (a literal $ is $$)" );
    const std::string name = s0.substr( i , b - i + 1 );
    auto it = vars_.find( name );
    if( it == vars_.end() ) throw Error( "badVariable" , "undefined variable " + name + " in " + what + " '" + s0 + "'" );
    p += it->second;
    i = b + 1;
  }
  return p;
}

std::string File::resolve_path( const std::string &p0 ) const {
  // las variables; una que no existe es un error AL PEDIR el bloque
  std::string p = substitute_( p0 , "path" );
  for( auto &c : p ) if( c == '\\' ) c = '/';
  bool absolute = ( p.size() > 2 && isalpha( (unsigned char)p[0] ) && p[1] == ':' ) || ( !p.empty() && p[0] == '/' );
  if( !absolute ){
    std::string dir = path_;  for( auto &c : dir ) if( c == '\\' ) c = '/';
    size_t s = dir.find_last_of( '/' );
    dir = s == std::string::npos ? "" : dir.substr( 0 , s + 1 );
    p = dir + p;
  }
  return p;
}

// SPEC 4 (2026-11-30, la auditoria FM118 y DF127): la ruta de un <dicom> la decide el
// fichero, y un .i3d recibido de fuera no tiene que poder abrir cualquier fichero del disco,
// un dispositivo o un recurso de red. La regla: "$DICOMDIR$/<relativa>", con $DICOMDIR$
// definida (en el fichero o al abrir), y la parte de detras sin '..', sin ':' (una unidad,
// un flujo alternativo), sin un nombre de dispositivo y sin '/' delante. Un $DICOMDIR$ del
// FICHERO no puede ser una ruta de red ni un dispositivo (// delante); dado AL ABRIR, si
static bool device_name_( std::string c ){
  const size_t dot = c.find( '.' );  if( dot != std::string::npos ) c = c.substr( 0 , dot );
  for( auto &ch : c ) ch = (char)toupper( (unsigned char)ch );
  while( !c.empty() && c.back() == ' ' ) c.pop_back();
  if( c == "CON" || c == "PRN" || c == "AUX" || c == "NUL" || c == "CONIN$" || c == "CONOUT$" ) return true;
  return c.size() == 4 && ( c.compare( 0 , 3 , "COM" ) == 0 || c.compare( 0 , 3 , "LPT" ) == 0 ) && c[3] >= '0' && c[3] <= '9';
}

std::string File::resolve_dicom_path( const std::string &p0 ) const {
  if( any_path_ ) return resolve_path( p0 );
  static const std::string DD = "$DICOMDIR$";
  auto out = [&]( const std::string &why ){
    return Error( "outsidePath" , "<dicom \"" + p0 + "\">: " + why + " (SPEC 4: a <dicom> path is \"$DICOMDIR$/...\", inside $DICOMDIR$)" );
  };
  if( p0.size() <= DD.size() + 1 || p0.compare( 0 , DD.size() , DD ) != 0 || ( p0[DD.size()] != '/' && p0[DD.size()] != '\\' ) )
    throw out( "the path does not start with $DICOMDIR$/" );
  auto it = vars_.find( DD );
  if( it == vars_.end() ) throw Error( "badVariable" , "undefined variable $DICOMDIR$ in <dicom \"" + p0 + "\"> (give it when opening)" );
  std::string rest = substitute_( p0.substr( DD.size() + 1 ) , "path" );
  for( auto &c : rest ) if( c == '\\' ) c = '/';
  if( rest.empty() || rest[0] == '/' ) throw out( "nothing, or an absolute path, after $DICOMDIR$/" );
  for( size_t a = 0 ; a <= rest.size() ; ){
    size_t b = rest.find( '/' , a );  if( b == std::string::npos ) b = rest.size();
    const std::string c = rest.substr( a , b - a );
    if( c == ".." ) throw out( "'..' climbs out of $DICOMDIR$" );
    if( c.find( ':' ) != std::string::npos ) throw out( "a ':' (a drive or a stream) after $DICOMDIR$" );
    if( device_name_( c ) ) throw out( "'" + c + "' is a device name" );
    a = b + 1;
  }
  std::string dd = it->second;  for( auto &c : dd ) if( c == '\\' ) c = '/';
  if( !var_given_.count( DD ) && dd.size() >= 2 && dd[0] == '/' && dd[1] == '/' )
    throw out( "the file's own $DICOMDIR$ '" + it->second + "' is a network path or a device; to read it, give $DICOMDIR$ when opening" );
  // y la ruta ya SUSTITUIDA, no solo $DICOMDIR$ (2026-12-28, ZC106): con $DICOMDIR$ = "/",
  // "$DICOMDIR$/servidor/recurso/x.dcm" es //servidor/recurso/x.dcm. Antes de juntarla con la
  // carpeta del .i3d, que si puede estar en la red. /??/ es el prefijo NT (\??\UNC\...)
  if( !var_given_.count( DD ) ){
    std::string r = substitute_( p0 , "path" );  for( auto &c : r ) if( c == '\\' ) c = '/';
    if( r.compare( 0 , 2 , "//" ) == 0 || r.compare( 0 , 4 , "/??/" ) == 0 )
      throw out( "with the file's own $DICOMDIR$ '" + it->second + "' it is a network path or a device; to read it, give $DICOMDIR$ when opening" );
  }
  return resolve_path( p0 );
}

// registration.target = "texto" y registration.transformation = 12 numeros (SPEC 3.3; 2026-12-01,
// la auditoria DF104). Las dos opcionales; la que no esta, no esta. Mal escritas (un texto sin
// comillas, otro numero de valores, un valor que no es finito, un ( )): badHeader
Registration detail::parse_registration( const std::vector<Entry> &E ){
  Registration R;
  for( const Entry &e : E ){
    if( e.key != "registration.target" && e.key != "registration.transformation" ) continue;
    if( e.paren ) throw Error( "badHeader" , where( e.line ) + e.key + " takes no ( ) subscript" );
    if( e.key == "registration.target" ){
      const std::string &x = e.value;
      if( x.size() < 2 || x.front() != '"' || x.back() != '"' ) throw Error( "badHeader" , where( e.line ) + "registration.target must be a quoted string" );
      const std::string in = x.substr( 1 , x.size() - 2 );
      std::string out;
      for( size_t q = 0 ; q < in.size() ; q++ ){
        if( is_escape( in , q ) ){ q++;  out += in[q];  continue; }
        if( in[q] == '"' ) throw Error( "badHeader" , where( e.line ) + "registration.target must be ONE quoted string" );
        out += in[q];
      }
      R.has_target = true;  R.target = out;
    } else {
      std::vector<double> a;
      try { a = File::parse_numbers( e.value , "registration.transformation" , e.line ); }
      catch( const Error &x ){ throw Error( "badHeader" , x.what() ); }
      if( a.size() != 12 ) throw Error( "badHeader" , where( e.line ) + "registration.transformation needs 12 numbers (3 rows of 4; the 4th is 0 0 0 1), not " + std::to_string( a.size() ) );
      for( double v : a ) if( !std::isfinite( v ) ) throw Error( "badHeader" , where( e.line ) + "registration.transformation has a number that is not finite" );
      for( int k = 0 ; k < 12 ; k++ ) R.A[k] = a[k];
      R.has_transformation = true;
    }
  }
  return R;
}

// las claves que v0 interpreta (SPEC 2-7); el resto son desconocidas y se ignoran
static bool known_key( const std::string &k ){
  static const char *K[] = { "X" , "Y" , "Z" , "T" , "transform" , "fill" , "data" , "header" , "thumbnail" ,
                              "registration.target" , "registration.transformation" };   // DF104
  for( auto s : K ) if( k == s ) return true;
  return k[0] == '$' || !k.compare( 0 , 5 , "info." );
}

// Las lineas de una cabecera -> sus entradas. magic: la primera linea, 'I3D'
// (o 'MI3D', SPEC 14); NULL, es el texto de una parte <hidden>, cuyas
// lineas se numeran en negativo (sign = -1) para los mensajes
// (2026-11-30, la auditoria FM110) como mucho 2^22 entradas: con 80 000 un I3Db de
// 200 kB tardaba 27 s en abrirse. Y una clave, como mucho 1024 caracteres (FM122: las
// /regex/ de un perfil se aplican a las claves)
static const size_t MAX_ENTRIES = (size_t)1 << 22 , MAX_KEY = 1024;

static std::vector<Entry> parse_lines( const std::string &text , const char *magic , int sign , int *version = nullptr ){
  std::vector<Entry> entries_;
  std::string raw;  int n = 0;
  // linea a linea SOBRE el texto (sin un istringstream, que era otra copia: FM109)
  for( size_t a0 = 0 ; a0 < text.size() ; ){
    size_t b0 = text.find( '\n' , a0 );  if( b0 == std::string::npos ) b0 = text.size();
    raw.assign( text , a0 , b0 - a0 );  a0 = b0 + 1;
    n++;
    const int ln = sign * n;
    if( n == 1 && magic ){
      // ES 'I3D01' (desde 2026-11-30, la auditoria DF102: la version, sin espacio ni
      // punto) o 'I3D' (antes), sin nada delante (SPEC 1: un visor detecta el formato
      // por los primeros bytes), y puede seguir un comentario: 'I3D01  # ...'.
      // Cualquier otra cosa detras -- 'I3D 0.1', 'I3D02' -- es badMagic: asi un
      // cambio incompatible futuro lo rechazan los lectores de hoy
      size_t m = std::strlen( magic );
      int v = 0;
      if( !std::strcmp( magic , "I3D" ) && raw.compare( 0 , 5 , "I3D01" ) == 0 ){ m = 5;  v = 1; }
      const std::string rest = raw.substr( std::min( m , raw.size() ) );
      if( raw.compare( 0 , m , v ? "I3D01" : magic ) != 0 || ( !rest.empty() && !std::isspace( (unsigned char)rest[0] ) ) || !trim( strip_comment( rest ) ).empty() )
        throw Error( "badMagic" , std::string( "the first line must be '" ) + ( std::strcmp( magic , "I3D" ) ? magic : "I3D01' (or 'I3D" ) + "', not '" + raw + "'" );
      if( version ) *version = v;
      continue;
    }
    std::string s = strip_comment( raw );
    if( trim( s ).empty() ) continue;
    if( raw[0] == ' ' || raw[0] == '\t' ){              // continuacion
      if( entries_.empty() ) throw Error( "badHeader" , where( ln ) + "a continuation line with no entry before it" );
      Entry &e = entries_.back();
      e.value += ( e.value.empty() ? "" : " " ) + trim( s );
      continue;
    }
    Entry e;  e.line = ln;
    size_t i = 0;
    if( s[0] == '$' ){                                   // $NOMBRE$ = "valor"
      size_t c = s.find( '$' , 1 );
      if( c == std::string::npos ) throw Error( "badHeader" , where( ln ) + "unclosed $ in a variable name" );
      i = c + 1;
      for( size_t q = 1 ; q < c ; q++ ) if( !( isalnum( (unsigned char)s[q] ) || s[q] == '_' ) )
        throw Error( "badHeader" , where( ln ) + "a variable name is $[A-Za-z0-9_]+$" );
    } else {
      while( i < s.size() && ( isalnum( (unsigned char)s[i] ) || s[i] == '_' || s[i] == '.' ) ) i++;
    }
    e.key = s.substr( 0 , i );
    if( e.key.empty() ) throw Error( "badHeader" , where( ln ) + "expected a key: " + raw );
    if( e.key.size() > MAX_KEY ) throw Error( "badHeader" , where( ln ) + "a key of " + std::to_string( e.key.size() ) + " characters (at most 1024)" );
    if( i < s.size() && s[i] == '[' ){                   // anotacion para humanos: se SALTA
      size_t c = s.find( ']' , i );  if( c == std::string::npos ) throw Error( "badHeader" , where( ln ) + "unclosed [" );
      i = c + 1;
    }
    if( i < s.size() && s[i] == '(' ){                   // subindices
      size_t c = s.find( ')' , i );  if( c == std::string::npos ) throw Error( "badHeader" , where( ln ) + "unclosed (" );
      e.subs = s.substr( i + 1 , c - i - 1 );  e.paren = true;  i = c + 1;
    }
    while( i < s.size() && ( s[i] == ' ' || s[i] == '\t' ) ) i++;
    if( i >= s.size() || s[i] != '=' ) throw Error( "badHeader" , where( ln ) + "expected '=' after '" + e.key + "'" );
    e.value = trim( s.substr( i + 1 ) );
    // ( ) (SPEC 2): en data, la parte que asigna. En una clave CONOCIDA que no es
    // data es un error: se ignoraria en silencio, y quien lo escribio cree que
    // dice algo. En una clave DESCONOCIDA se ignora como toda clave desconocida:
    // asi un lector v0 abre un fichero de una version que anada arrays
    // asignados por bloques (labels(:,:,:,1) = ..., SPEC 8)
    if( e.paren && e.key != "data" && known_key( e.key ) )
      throw Error( "badHeader" , where( ln ) + "only data takes a ( ) subscript, not '" + e.key + "'" );
    if( entries_.size() >= MAX_ENTRIES ) throw Error( "badHeader" , where( ln ) + "more than 2^22 entries" );
    entries_.push_back( std::move( e ) );
  }
  return entries_;
}

// SPEC 1.2: una PARTE de la cabecera oculta, 'header = <hidden @a:b>'. Sus
// lineas se leen como si estuvieran escritas en el sitio de esa entrada. Un solo
// nivel: dentro no puede haber otro 'header'. La cabecera en texto NO cambia: lo
// que se vuelca (i3d_header, i3dinfo --header, showI3Dfile) sigue sin mostrarla.
// La ventana del fichero (base, size) y su binario (b0): la de un .i3d, la de un
// miembro o la de un .mi3d (SPEC 14.3)
static void expand_hidden( std::vector<Entry> &E , const std::string &path , const Source *src , int64_t base , int64_t size , int64_t b0 ,
                           std::string *raw = nullptr ){
  size_t at = E.size();
  for( size_t q = 0 ; q < E.size() ; q++ ) if( E[q].key == "header" ){
    if( at != E.size() ) throw Error( "badHeader" , where( E[q].line ) + "repeated key 'header'" );
    at = q;
  }
  if( at == E.size() ) return;
  const Entry h = E[at];
  const Descriptor d = File::parse_descriptor( h.value , h.line );
  // <folded> desde 2026-11-30 (la auditoria DF107: 'hidden' hacia creer que protegia);
  // <hidden>, el nombre de antes, se sigue leyendo igual
  if( !detail::is_folded( d.encoding ) )
    throw Error( "badDescriptor" , where( h.line ) + "header takes a <folded @a:b> descriptor, not " + h.value );
  if( d.type != Type::none || !d.shape.empty() || !d.path.empty() || d.offset < 0 || d.length == -1 || d.shuffle )
    throw Error( "badDescriptor" , where( h.line ) + "<folded> is <folded @a:b>: where its bytes are, nothing else: " + h.value );
  // dentro del fichero ANTES de reservar, como cualquier bloque
  const int64_t L = d.length == Descriptor::LEN_EOF ? size - ( b0 + d.offset ) : d.length;
  if( d.offset > size - b0 || L < 0 || L > size - b0 - d.offset )
    throw Error( "truncated" , where( h.line ) + "the file ends inside the <hidden> part of the header" );
  if( L == 0 || (uint64_t)L > MAXH ) throw Error( "badHeader" , where( h.line ) + "implausible length of the <hidden> part of the header (0, or over 16 MiB)" );
  std::vector<uint8_t> buf = read_window( path , src , base , size , b0 + d.offset , L , "the <hidden> part of the header" );
#ifdef I3D_HAVE_ZLIB
  if( d.has_crc0 && (uint32_t)crc32( crc32( 0L , Z_NULL , 0 ) , buf.data() , (uInt)buf.size() ) != d.crc0 )
    throw Error( "badCRC" , where( h.line ) + "the <folded> part of the header fails its crc0 (its bytes in the file)" );
#endif
  uint32_t c = 0;
  const std::string text = unhide_inflate( std::move( buf ) , OBF_HIDDEN , where( h.line ) + "the <hidden> part of the header" , &c );
  check_utf8( text , "the <hidden> part of the header" , -1 );
  // el crc es opcional (el escritor no lo pone, SPEC 1.2); si esta, se cumple
  if( d.has_crc && c != d.crc ) throw Error( "badCRC" , where( h.line ) + "the <hidden> part of the header fails its crc" );
  if( raw ) *raw = text;                                   // tal cual, con sus comentarios (i3dtool dump, anonymize)
  auto H = parse_lines( text , nullptr , -1 );
  for( auto &e : H ) if( e.key == "header" )
    throw Error( "badHeader" , where( e.line ) + "a <hidden> part of the header cannot hold another 'header'" );
  E.insert( E.begin() + (std::ptrdiff_t)at + 1 , H.begin() , H.end() );
}

// headercrc (FM115): al final del fichero, con su normalizacion
static int header_crc_check_( const std::string &header , const std::vector<Entry> &E , const std::string &path , std::string &msg );

void File::parse_header_(){
  int ver = 0;
  entries_ = parse_lines( header_ , "I3D" , +1 , &ver );
  if( !hidden_ ) version_ = ver;                             // I3Db: la de su preambulo
  header_crc_ = header_crc_check_( header_ , entries_ , path_ , header_crc_msg_ );   // FM115: no cuadra -> se lee igual, y se avisa
  expand_hidden( entries_ , path_ , src_.get() , base_ , size_ , b0_ , &hidden_text_ );
  if( entries_.size() > MAX_ENTRIES ) throw Error( "badHeader" , "more than 2^22 entries" );

  // claves sin ( ) aparecen una vez: con un indice, en O(n) (2026-11-30, la auditoria
  // FM110: era todos con todos). El indice sirve tambien a find()
  index_.clear();
  for( size_t a = 0 ; a < entries_.size() ; a++ ){
    const Entry &e = entries_[a];
    if( e.key == "data" || e.paren ) continue;
    if( !index_.emplace( e.key , a ).second )
      throw Error( "badHeader" , where( e.line ) + "repeated key '" + e.key + "'" );
  }

  for( char g : { 'X' , 'Y' , 'Z' , 'T' } ){
    const Entry *e = find( std::string( 1 , g ) );
    if( !e ) throw Error( "badHeader" , std::string( "missing grid " ) + g );
    if( e->paren ) throw Error( "badGrid" , where( e->line ) + "a grid takes no ( ) subscript" );
    auto v = parse_grid( e->key , e->value , e->line );
    ( g == 'X' ? X_ : g == 'Y' ? Y_ : g == 'Z' ? Z_ : T_ ) = v;
  }

  // transform (SPEC 3.2): ausente = identidad; 3 numeros = traslacion pura;
  // 12 = las tres primeras filas. La cuarta es siempre 0 0 0 1
  A_ = { 1.0,0.0,0.0,0.0 , 0.0,1.0,0.0,0.0 , 0.0,0.0,1.0,0.0 , 0.0,0.0,0.0,1.0 };
  const Entry *e = find( "transform" );
  if( e ){
    auto a = parse_numbers( e->value , "transform" , e->line );
    if( a.size() == 3 ){ A_[3] = a[0];  A_[7] = a[1];  A_[11] = a[2]; }
    else if( a.size() == 12 ){ for( int k = 0 ; k < 12 ; k++ ) A_[k] = a[k]; }
    else throw Error( "badTransform" , where( e->line ) + "transform needs 3 numbers (a translation) or 12 (3 rows of 4), not " + std::to_string( a.size() ) );
  }

  // registration.* (SPEC 3.3, 2026-12-01, la auditoria DF104): opcionales; mal escritas, badHeader
  reg_ = detail::parse_registration( entries_ );

  if( ( e = find( "fill" ) ) ){ has_fill_ = true;  fill_text_ = e->value; }

  // variables: su valor es una cadena entre comillas
  for( auto &v : entries_ ){
    if( v.key.empty() || v.key[0] != '$' ) continue;
    const std::string &x = v.value;
    if( x.size() < 2 || x.front() != '"' || x.back() != '"' ) throw Error( "badHeader" , where( v.line ) + v.key + " must be a quoted string" );
    std::string out;
    const std::string in = x.substr( 1 , x.size() - 2 );
    for( size_t q = 0 ; q < in.size() ; q++ ){ if( is_escape( in , q ) ) q++; out += in[q]; }
    vars_[ v.key ] = out;
  }
}

const Entry *File::find( const std::string &key ) const {
  auto it = index_.find( key );
  if( it != index_.end() ) return &entries_[it->second];
  for( auto &e : entries_ ) if( e.key == key ) return &e;   // data, o una clave con ( )
  return nullptr;
}

const std::vector<double> &File::grid( char axis ) const {
  switch( axis ){ case 'X': return X_; case 'Y': return Y_; case 'Z': return Z_; case 'T': return T_; }
  throw Error( "badAxis" , std::string( "no grid " ) + axis );
}

// ====================================================================== data
// un subindice de SPEC 2, sin resolver todavia: lo (1-based) / hi (1-based, incl.) o -1 si abierto
struct Sub { int64_t lo = -1 , hi = -1; bool all = false; };

// un indice de subindice (SPEC 2): cifras y nada mas, >= 1. Ni signo -- '1:-1'
// se leia como '1:', porque -1 es la marca interna de "abierto" --, ni vacio
static int64_t to_index( const std::string &t , const std::string &p , int line ){
  if( t.empty() || t.find_first_not_of( "0123456789" ) != std::string::npos )
    throw Error( "badSubscript" , where( line ) + "a subscript is a positive integer, not '" + p + "'" );
  int64_t v = to_int( t , "subscript" , line );
  if( v < 1 ) throw Error( "badSubscript" , where( line ) + "subscripts are 1-based: '" + p + "'" );
  return v;
}

static Sub parse_sub( std::string p , int line ){
  p = trim( p );  Sub s;
  if( p.empty() ) throw Error( "badSubscript" , where( line ) + "an empty subscript (data() or a stray ',')" );
  if( p == ":" ){ s.all = true; return s; }
  size_t c = p.find( ':' );
  if( c == std::string::npos ){ s.lo = s.hi = to_index( p , p , line ); return s; }
  std::string a = trim( p.substr( 0 , c ) ) , b = trim( p.substr( c + 1 ) );
  if( b.find( ':' ) != std::string::npos ) throw Error( "badSubscript" , where( line ) + "no steps in a subscript: " + p );
  s.lo = a.empty() ? 1 : to_index( a , p , line );
  s.hi = b.empty() ? -1 : to_index( b , p , line );
  return s;
}

static Range resolve( const Sub &s , int64_t n , int line ){
  Range r;
  if( s.all ){ r.lo = 0; r.hi = n; return r; }
  int64_t lo = s.lo , hi = s.hi < 0 ? n : s.hi;
  if( !( 1 <= lo && lo <= hi && hi <= n ) )
    throw Error( "badSubscript" , where( line ) + "subscript " + std::to_string( lo ) + ":" + std::to_string( hi ) + " outside 1.." + std::to_string( n ) );
  r.lo = lo - 1;  r.hi = hi;
  return r;
}

void File::build_data_(){
  struct Raw { std::vector<Sub> sub; Descriptor d; int line; };
  std::vector<Raw> R;
  size_t ncd = 0;
  for( auto &e : entries_ ){
    if( e.key != "data" ) continue;
    Raw r;  r.line = e.line;
    std::vector<Sub> s;
    if( e.paren ){
      // a mano y no con getline: getline se come el trozo vacio de 'data(:,:,1,)'
      for( size_t s0 = 0 ;; ){
        const size_t c = e.subs.find( ',' , s0 );
        s.push_back( parse_sub( e.subs.substr( s0 , c == std::string::npos ? std::string::npos : c - s0 ) , e.line ) );
        if( c == std::string::npos ) break;
        s0 = c + 1;
      }
    }
    // SPEC 5.2: si falta i, j o k vale ':'; si falta t vale 1 (y un componente,
    // abajo, tambien 1). Asi  data = <...>  es data(:,:,:,1). Nunca el plegado
    // de dimensiones de MATLAB
    while( s.size() < 3 ){ Sub a; a.all = true; s.push_back( a ); }
    if( s.size() < 4 ){ Sub a; a.lo = a.hi = 1; s.push_back( a ); }
    r.sub = s;
    r.d = parse_descriptor( e.value , e.line );
    ncd = std::max( ncd , s.size() - 4 );
    R.push_back( r );
  }
  if( R.empty() ) throw Error( "badData" , "no data entries" );

  // un subindice de componente que falta vale 1
  for( auto &r : R ) while( r.sub.size() < 4 + ncd ){ Sub a; a.lo = a.hi = 1; r.sub.push_back( a ); }

  // extension de cada dimension de componente: el mayor indice que alguien usa
  std::vector<int64_t> cext( ncd , 0 );
  for( size_t c = 0 ; c < ncd ; c++ )
    for( auto &r : R ){ const Sub &s = r.sub[4+c]; if( !s.all ) cext[c] = std::max( cext[c] , std::max( s.lo , s.hi ) ); }
  for( size_t c = 0 ; c < ncd ; c++ )
    if( cext[c] < 1 ) throw Error( "badData" , "the extent of component dimension " + std::to_string( 5 + c ) + " is not determined by any entry" );

  shape_ = { (int64_t)X_.size() , (int64_t)Y_.size() , (int64_t)Z_.size() , (int64_t)T_.size() };
  shape_.insert( shape_.end() , cext.begin() , cext.end() );
  const size_t nd = shape_.size();

  // el numero de elementos, y sus bytes en el tipo mas ancho, sin desbordar
  int64_t total = 1;
  for( auto n : shape_ ){
    if( n > ( int64_t( 1 ) << 59 ) / total ) throw Error( "badData" , "data would have more than 2^59 elements" );
    total *= n;
  }
  int64_t covered = 0;
  type_ = Type::none;
  for( auto &r : R ){
    Block b;  b.line = r.line;  b.desc = r.d;
    for( size_t d = 0 ; d < nd ; d++ ) b.box.push_back( resolve( r.sub[d] , shape_[d] , r.line ) );
    int64_t vol = 1;  for( auto &x : b.box ) vol *= ( x.hi - x.lo );
    covered += vol;

    const Descriptor &D = b.desc;
    // un <missing> no tiene dato que proteger: un crc ahi diria algo que no se
    // comprueba nunca
    if( D.encoding == "missing" && D.has_crc ) throw Error( "badDescriptor" , where( r.line ) + "<missing> takes no crc: it has no data" );
    // <png> y <gif> son del thumbnail (SPEC 4): un bloque de data asi no es v0
    if( D.encoding == "png" || D.encoding == "gif" )
      throw Error( "badDescriptor" , where( r.line ) + "<" + D.encoding + "> is for the thumbnail only, not for a data block" );
    // y <folded> (antes <hidden>) es de la clave header (SPEC 1.2)
    if( detail::is_folded( D.encoding ) ) throw Error( "badDescriptor" , where( r.line ) + "<" + D.encoding + "> is for the key header only" );
    if( D.encoding == "dicom" && ( b.box[0].lo != 0 || b.box[0].hi != shape_[0] || b.box[1].lo != 0 || b.box[1].hi != shape_[1] ) )
      throw Error( "badData" , where( r.line ) + "a <dicom> block is made of whole i,j planes" );
    if( D.encoding == "dicom" && ( D.type == Type::none || D.path.empty() ) )
      throw Error( "badDescriptor" , where( r.line ) + "<dicom> needs a type and a \"path\"" );
    if( ( D.encoding == "raw" || D.encoding == "zlib" ) && ( D.type == Type::none || D.offset < 0 ) )
      throw Error( "badDescriptor" , where( r.line ) + "<" + D.encoding + "> needs a type and @offset" );
    if( D.encoding == "zlib" && D.length == -1 ) throw Error( "badDescriptor" , where( r.line ) + "<zlib> needs its length: @a+n , @a:b , @a+Inf or @a:EOF" );
    if( D.encoding == "jpegls" ){
      // SPEC 4: planos i,j ENTEROS (cualquier tramo de k, t y componentes), en
      // (u)int8 o (u)int16: una imagen de ni x (nj * planos), los planos apilados
      if( D.type != Type::uint8 && D.type != Type::int8 && D.type != Type::uint16 && D.type != Type::int16 && D.type != Type::logical )
        throw Error( "badDescriptor" , where( r.line ) + "<jpegls> holds uint8, int8, uint16, int16 or logical, not " + type_name( D.type ) );
      if( D.offset < 0 || D.length == -1 ) throw Error( "badDescriptor" , where( r.line ) + "<jpegls> needs @a:b (or @a+n, @a:EOF)" );
      if( b.box[0].lo != 0 || b.box[0].hi != shape_[0] || b.box[1].lo != 0 || b.box[1].hi != shape_[1] )
        throw Error( "badData" , where( r.line ) + "a <jpegls> block is made of whole i,j planes" );
      // y su imagen, como mucho 65535 x 65535: mas grande necesita la extension
      // LSE de dimensiones grandes, que CharLS 2.4.5 lee pero no el CharLS del
      // navegador ni el de imagecodecs (MEDIDO 2026-10-14). Un fichero que este
      // lector aceptara y esos no, no se acepta
      int64_t rows = 1;  for( size_t d = 1 ; d < nd ; d++ ) rows *= b.box[d].hi - b.box[d].lo;
      if( shape_[0] > 65535 || rows > 65535 )
        throw Error( "badData" , where( r.line ) + "a <jpegls> image is " + std::to_string( shape_[0] ) + " x " + std::to_string( rows ) + "; at most 65535 x 65535" );
    }
    if( !D.shape.empty() ){
      // {shape} en un bloque de data: tiene que coincidir con el subindice
      for( size_t d = 0 ; d < std::max( D.shape.size() , nd ) ; d++ ){
        int64_t a = d < D.shape.size() ? D.shape[d] : 1 , c = d < nd ? b.box[d].hi - b.box[d].lo : 1;
        if( a != c ) throw Error( "badDescriptor" , where( r.line ) + "{shape} does not match the subscript" );
      }
    }
    if( D.encoding != "missing" ) type_ = promote( type_ , D.type );
    blocks_.push_back( b );
  }
  if( type_ == Type::none ) throw Error( "badData" , "no block declares a type" );

  // COBERTURA exacta (SPEC 5.5): ningun par se solapa y los volumenes suman el
  // total. Las dos juntas son "cada elemento exactamente una vez", sin un mapa
  // de bits del tamano del volumen.
  // Sin comparar todos con todos (2026-11-30, la auditoria FM110: 80 000 bloques, 11 s):
  // un BARRIDO sobre la dimension con mas inicios distintos (la k o la t de los bloques
  // de un plano): ordenados por su inicio ahi, cada bloque se compara solo con los que
  // siguen abiertos en esa dimension
  {
    const size_t nb = blocks_.size();
    size_t best = 0 , bestn = 0;
    for( size_t d = 0 ; d < nd ; d++ ){
      std::vector<int64_t> lo( nb );
      for( size_t q = 0 ; q < nb ; q++ ) lo[q] = blocks_[q].box[d].lo;
      std::sort( lo.begin() , lo.end() );
      const size_t n = (size_t)( std::unique( lo.begin() , lo.end() ) - lo.begin() );
      if( n > bestn ){ bestn = n;  best = d; }
    }
    std::vector<size_t> ord( nb );
    for( size_t q = 0 ; q < nb ; q++ ) ord[q] = q;
    std::sort( ord.begin() , ord.end() , [&]( size_t x , size_t y ){ return blocks_[x].box[best].lo < blocks_[y].box[best].lo; } );
    std::vector<size_t> open;
    for( size_t q : ord ){
      const Block &B = blocks_[q];
      open.erase( std::remove_if( open.begin() , open.end() , [&]( size_t o ){ return blocks_[o].box[best].hi <= B.box[best].lo; } ) , open.end() );
      for( size_t o : open ){
        bool over = true;
        for( size_t d = 0 ; d < nd && over ; d++ )
          over = blocks_[o].box[d].lo < B.box[d].hi && B.box[d].lo < blocks_[o].box[d].hi;
        if( over ){
          const size_t a = std::min( o , q ) , c = std::max( o , q );
          throw Error( "coverage" , "data blocks of lines " + std::to_string( blocks_[a].line ) + " and " + std::to_string( blocks_[c].line ) + " overlap" );
        }
      }
      open.push_back( q );
    }
  }
  if( covered != total )
    throw Error( "coverage" , "data blocks cover " + std::to_string( covered ) + " of " + std::to_string( total ) + " elements" );

  // fill: en el tipo de data (SPEC 5.5)
  if( has_fill_ ){
    const int fl = find( "fill" )->line;
    if( is_float( type_ ) ) fill_ = to_double( trim( fill_text_ ) , "fill" , fl );
    else {
      // uint64: hasta 2^64-1, leido como uint64 (2026-11-30, la auditoria FM117 b: se
      // leia como int64 y 2^64-1 era badNumber); sus 8 bytes, los mismos en ifill_
      const std::string ft = trim( fill_text_ );
      if( type_ == Type::uint64 && !ft.empty() && ft[0] != '-' ){ const uint64_t u = to_uint( ft , "fill" , fl );  std::memcpy( &ifill_ , &u , 8 ); }
      else ifill_ = to_int( ft , "fill" , fl );
      // que QUEPA en el tipo de data: si no, al copiar sus bytes bajos se
      // convertiria en otro numero sin avisar (70000 en int16 = 4464)
      const int bits = bits_of( type_ );
      const bool sg = is_signed( type_ );
      bool fits;
      if( bits == 64 ) fits = sg || type_ == Type::uint64;     // int64 o uint64: lo comprobo la lectura
      else if( sg )    fits = ifill_ >= -( int64_t( 1 ) << ( bits - 1 ) ) && ifill_ < ( int64_t( 1 ) << ( bits - 1 ) );
      else             fits = ifill_ >= 0 && ifill_ < ( int64_t( 1 ) << bits );
      if( type_ == Type::logical ) fits = ifill_ == 0 || ifill_ == 1;
      if( !fits ) throw Error( "badHeader" , where( fl ) + "fill " + ft + " does not fit in " + type_name( type_ ) );
    }
  } else {
    fill_ = std::numeric_limits<double>::quiet_NaN();  ifill_ = 0;
  }
}

size_t File::data_bytes() const {
  size_t n = type_size( type_ );  for( auto s : shape_ ) n *= (size_t)s;
  return n;
}

std::vector<const Block*> File::missing() const {
  std::vector<const Block*> m;
  for( auto &b : blocks_ ) if( b.desc.encoding == "missing" ) m.push_back( &b );
  return m;
}

// ====================================================================== bytes de un bloque
// Los bytes decodificados, y el crc sobre ELLOS (SPEC 4, decidido 2026-10-14): lo
// que protege es el DATO, no su forma en el fichero. Asi tambien lo puede llevar
// un <dicom>, y un decodificador que se equivoca -- la CharLS de DCMTK, el signo
// de dicomread, un JPEG-LS near-lossless -- no pasa el crc. El precio: lo corrupto
// llega al decodificador antes de detectarse, que por eso tiene que ser robusto
std::vector<uint8_t> File::read_bytes( const Descriptor &d , size_t expected ) const {
  std::vector<uint8_t> out = decode_( d , expected );
  // un logical son 0 y 1 (2026-11-30, DF112): otro byte es un bloque roto
  if( d.type == Type::logical )
    for( uint8_t x : out ) if( x > 1 ) throw Error( "badBlock" , "a logical block holds 0 and 1 only, not " + std::to_string( x ) + ": " + d.text );
  if( d.has_crc ){
#ifdef I3D_HAVE_ZLIB
    // crc32 de zlib toma uInt (32 bits): por tramos
    uLong c = crc32( 0L , Z_NULL , 0 );
    for( size_t p = 0 ; p < out.size() ; p += 0x40000000 )
      c = crc32( c , out.data() + p , (uInt)std::min<size_t>( 0x40000000 , out.size() - p ) );
    if( (uint32_t)c != d.crc ){
      char got[16];  std::snprintf( got , sizeof got , "%08x" , (unsigned)c );
      throw Error( "badCRC" , "the block " + d.text + " decodes to data that fails its crc (computed " + got + ")" );
    }
#else
    throw Error( "unsupportedEncoding" , "the crc check needs zlib (compiled without it): " + d.text );
#endif
  }
  return out;
}

std::vector<uint8_t> File::decode_( const Descriptor &d , size_t expected ) const {
  auto unsupported = [&]( const std::string &why ){
    return Error( "unsupportedEncoding" , "<" + d.encoding + "> " + why + " (" + d.text + ")" );
  };
  if( d.encoding == "raw" || d.encoding == "zlib" || d.encoding == "jpegls" || d.encoding == "png" ){
    int64_t fsize = size_;                                 // la ventana: el fichero o el miembro
    auto fp = open_window( path_ , src_.get() , base_ , fsize );  std::istream &f = *fp;
    int64_t L = d.length;
    if( L == Descriptor::LEN_EOF ){                        // hasta el final del fichero
      L = fsize - ( b0_ + d.offset );
      if( L < 0 ) throw Error( "truncated" , "the block starts after the end of the file: " + d.text );
    }
    int64_t len = d.encoding == "raw" ? (int64_t)expected : L;
    // solo raw puede ir sin longitud (@a): la da su forma. Un comprimido sin ella
    // pediria un buffer de 2^64 bytes
    if( len < 0 ) throw Error( "badDescriptor" , "<" + d.encoding + "> needs its length: @a:b , @a+n , @a+Inf or @a:EOF (" + d.text + ")" );
    if( d.encoding == "raw" && L >= 0 && L != (int64_t)expected )
      throw Error( "badBlock" , "<raw> has " + std::to_string( L ) + " bytes but the block needs " + std::to_string( expected ) );
    // el bloque, DENTRO del fichero, antes de reservar nada: un fichero de 127
    // bytes no puede pedir 1.5 GB (escrito sin sumar, que no desborde)
    if( d.offset > fsize - b0_ || len > fsize - b0_ - d.offset )
      throw Error( "truncated" , "the file ends inside the block " + d.text );
    // y lo que puede salir de el: deflate no comprime mas de 1032:1, asi que un
    // <zlib> de len bytes no infla a mas de ~1032*len. Lo que lo pida miente
    if( d.encoding == "zlib" && (uint64_t)expected / 1032u > (uint64_t)len + 64u )
      throw Error( "badBlock" , "a <zlib> block of " + std::to_string( len ) + " bytes cannot inflate to " + std::to_string( expected ) + ": " + d.text );
    std::vector<uint8_t> buf( (size_t)len );
    f.seekg( base_ + b0_ + d.offset );
    f.read( (char*)buf.data() , len );
    if( f.gcount() != len ) throw Error( "truncated" , "the file ends inside the block " + d.text );
    if( d.has_crc0 ){
#ifdef I3D_HAVE_ZLIB
      // crc0 (2026-11-30, la auditoria DF106): los bytes TAL CUAL, antes de decodificar
      uLong c = crc32( 0L , Z_NULL , 0 );
      for( size_t p = 0 ; p < buf.size() ; p += 0x40000000 )
        c = crc32( c , buf.data() + p , (uInt)std::min<size_t>( 0x40000000 , buf.size() - p ) );
      if( (uint32_t)c != d.crc0 ){
        char got[16];  std::snprintf( got , sizeof got , "%08x" , (unsigned)c );
        throw Error( "badCRC" , "the bytes in the file of the block " + d.text + " fail its crc0 (computed " + got + ")" );
      }
#else
      throw Error( "unsupportedEncoding" , "the crc0 check needs zlib (compiled without it): " + d.text );
#endif
    }
    if( d.encoding == "raw" ) return buf;
    if( d.encoding == "png" ){
#ifdef I3D_HAVE_LODEPNG
      // SPEC 7: un thumbnail uint8 {r c} o {r c 1 f} es UNA imagen PNG gris de 8 bits
      // de r filas y c*f columnas, los frames uno al lado de otro; {r c 3 f}, una
      // PNG RGB de 8 bits igual. El pixel (y, f*c+x), canal ch, va a
      // y + r*(x + c*(ch + nch*f)). Gris o RGB de 8 bits segun {shape}, y nada
      // mas: lodepng convertiria en silencio, y eso ya no seria lo que se escribio
      const auto &s = d.shape;
      bool shape_ok = d.type == Type::uint8 && s.size() >= 2 && ( s.size() == 2 || s[2] == 1 || s[2] == 3 );
      for( size_t q = 4 ; q < s.size() ; q++ ) shape_ok = shape_ok && s[q] == 1;
      if( !shape_ok ) throw Error( "badDescriptor" , "<png> holds uint8 {rows cols}, {rows cols 1 frames} or {rows cols 3 frames}, not " + d.text );
      const int64_t r = s[0] , c = s[1] , nch = s.size() >= 3 ? s[2] : 1 , nf = s.size() >= 4 ? s[3] : 1;
      // alto y ancho de la imagen, en 32 bits (los de PNG) y sin desbordar c*nf: con
      // r = 0 el producto total es 0 y no protege de nada
      if( r < 0 || c < 0 || nf < 0 || r > 0xFFFFFFFFLL || ( nf != 0 && c > 0xFFFFFFFFLL / nf ) )
        throw Error( "badDescriptor" , "<png> {shape} does not fit a PNG (rows and cols*frames up to 2^32-1): " + d.text );
      const int64_t W = c * nf;
      const uint64_t rw = (uint64_t)r * (uint64_t)W;           // < 2^64: los dos < 2^32
      if( rw > UINT64_MAX / (uint64_t)nch || rw * (uint64_t)nch != (uint64_t)expected )
        throw Error( "badDescriptor" , "<png> {shape} does not match the bytes expected: " + d.text );
      const LodePNGColorType ct = nch == 3 ? LCT_RGB : LCT_GREY;
      const char *ctn = nch == 3 ? "8-bit RGB" : "8-bit grey";
      // la cabecera IHDR primero: su tamano y su tipo, ANTES de que lodepng
      // reserve lo que diga (una PNG de 100 bytes puede declarar 2^31 x 2^31)
      {
        lodepng::State si;  unsigned w0 = 0 , h0 = 0;
        unsigned ei = lodepng_inspect( &w0 , &h0 , &si , buf.data() , buf.size() );
        if( ei ) throw Error( "badBlock" , std::string( "PNG: " ) + lodepng_error_text( ei ) + " in " + d.text );
        if( si.info_png.color.colortype != ct || si.info_png.color.bitdepth != 8 )
          throw Error( "badBlock" , std::string( "<png> must be " ) + ctn + ", not colour type " + std::to_string( (int)si.info_png.color.colortype ) + " at " + std::to_string( si.info_png.color.bitdepth ) + " bits: " + d.text );
        if( (int64_t)h0 != r || (int64_t)w0 != W )
          throw Error( "badBlock" , "<png> is " + std::to_string( w0 ) + "x" + std::to_string( h0 ) + " (width x height); {shape} needs " + std::to_string( W ) + "x" + std::to_string( r ) + ": " + d.text );
      }
      lodepng::State st;
      st.info_raw.colortype = ct;  st.info_raw.bitdepth = 8;
      // el IDAT no se infla mas alla de lo que ocupa la imagen (2026-12-28, ZC108: 298 kB que
      // inflaban a 300 MB para una de 8x8): sus filas, cada una con su byte de filtro, y con
      // Adam7 menos de 2 filas por fila. Y los textos de la PNG, que no se usan, ni se leen
      st.decoder.zlibsettings.max_output_size = expected + 2 * (size_t)r + 16;
      st.decoder.read_text_chunks = 0;
      std::vector<unsigned char> img;  unsigned w = 0 , h = 0;
      unsigned e = lodepng::decode( img , w , h , st , buf.data() , buf.size() );
      if( e ) throw Error( "badBlock" , std::string( "PNG: " ) + lodepng_error_text( e ) + " in " + d.text );
      if( st.info_png.color.colortype != ct || st.info_png.color.bitdepth != 8 )
        throw Error( "badBlock" , std::string( "<png> must be " ) + ctn + ", not colour type " + std::to_string( (int)st.info_png.color.colortype ) + " at " + std::to_string( st.info_png.color.bitdepth ) + " bits: " + d.text );
      if( (int64_t)h != r || (int64_t)w != W || img.size() != expected )
        throw Error( "badBlock" , "<png> is " + std::to_string( w ) + "x" + std::to_string( h ) + " (width x height); {shape} needs " + std::to_string( W ) + "x" + std::to_string( r ) + ": " + d.text );
      std::vector<uint8_t> out( expected );
      for( int64_t q = 0 ; q < nf ; q++ ) for( int64_t ch = 0 ; ch < nch ; ch++ ) for( int64_t x = 0 ; x < c ; x++ ) for( int64_t y = 0 ; y < r ; y++ )
        out[(size_t)( y + r * ( x + c * ( ch + nch * q ) ) )] = img[(size_t)( ( y * W + q * c + x ) * nch + ch )];   // filas -> orden columna
      return out;
#else
      throw unsupported( "is not available in this build (compiled without lodepng)" );
#endif
    }
    if( d.encoding == "jpegls" ){
#ifdef I3D_HAVE_CHARLS
      // SPEC 4: los planos i,j del bloque apilados en UNA imagen; ancho = ni (x
      // de JPEG-LS = i), alto = nj * planos (en orden k, t, c: la imagen ES el
      // bloque en orden columna); bits por muestra = los del tipo. Un tipo CON
      // signo viene desplazado 2^(bits-1): se deshace con un XOR del bit alto
      try {
        charls::jpegls_decoder dec;
        dec.source( buf.data() , buf.size() );
        dec.read_header();
        const charls::frame_info &fi = dec.frame_info();
        const int bits = 8 * (int)type_size( d.type );
        const int64_t height = (int64_t)( expected / ( type_size( d.type ) * (size_t)shape_[0] ) );   // nj * planos
        if( fi.component_count != 1 || (int64_t)fi.width != shape_[0] || (int64_t)fi.height != height || fi.bits_per_sample != bits )
          throw Error( "badBlock" , "<jpegls> frame is " + std::to_string( fi.width ) + "x" + std::to_string( fi.height ) + "x" + std::to_string( fi.component_count ) +
                       " at " + std::to_string( fi.bits_per_sample ) + " bits; the block needs " + std::to_string( shape_[0] ) + "x" + std::to_string( height ) +
                       "x1 at " + std::to_string( bits ) + " bits (" + d.text + ")" );
        // SPEC 4: NEAR = 0. Un flujo near-lossless decodifica sin queja a OTROS
        // valores (medido: NEAR = 3 da hasta 3 de error), asi que se rechaza
        if( dec.near_lossless() != 0 )
          throw Error( "badBlock" , "<jpegls> is near-lossless (NEAR = " + std::to_string( dec.near_lossless() ) + "), not exact: " + d.text );
        if( dec.destination_size() != expected ) throw Error( "badBlock" , "<jpegls> decodes to " + std::to_string( dec.destination_size() ) + " bytes, expected " + std::to_string( expected ) );
        std::vector<uint8_t> out( expected );
        dec.decode( out.data() , out.size() );
        if( d.type == Type::int8 )  for( auto &v : out ) v ^= 0x80;
        if( d.type == Type::int16 ) for( size_t p = 1 ; p < out.size() ; p += 2 ) out[p] ^= 0x80;   // little-endian: el byte alto es el segundo
        return out;
      } catch( const charls::jpegls_error &e ){
        throw Error( "badBlock" , std::string( "JPEG-LS: " ) + e.what() + " in " + d.text );
      }
#else
      throw unsupported( "is not available in this build (compiled without CharLS)" );
#endif
    }
#ifdef I3D_HAVE_ZLIB
    // inflate por tramos de 1 GiB (2026-11-30, la auditoria FM124: uncompress mide en
    // uLong, de 32 bits en Windows, y un bloque de mas de 4 GiB, que el escritor si
    // escribe, no se podia leer). Y el flujo tiene que ocupar EXACTAMENTE los bytes del
    // bloque: bytes de mas detras son un error, como en la cabecera oculta (FM117 d)
    std::vector<uint8_t> out( expected );
    {
      z_stream zs{};
      if( inflateInit( &zs ) != Z_OK ) throw Error( "internal" , "inflateInit failed" );
      struct End { z_stream *z; ~End(){ inflateEnd( z ); } } end{ &zs };
      const size_t STEP = (size_t)1 << 30;
      // con shuffle (DF111) se infla a un tramo de 1 MB y cada byte va a su sitio: el byte
      // b del elemento i estaba en b*n + i. Sin otra copia del bloque en memoria
      const size_t es = type_size( d.type ) , ne = es ? expected / es : 0;
      const bool unshuf = d.shuffle && es > 1;
      std::vector<uint8_t> chunk( unshuf ? (size_t)1 << 20 : 0 );
      size_t ip = 0 , op = 0 , placed = 0;
      uint8_t spare = 0;  bool onSpare = false;
      auto place = [&]( size_t upto ){                    // los bytes de chunk[0, upto), a su sitio
        for( size_t q = 0 ; q < upto ; q++ , placed++ ) out[( placed % ne ) * es + placed / ne] = chunk[q];
      };
      int z = Z_OK;
      for( ;; ){
        if( zs.avail_in == 0 && ip < buf.size() ){ const size_t k = std::min( STEP , buf.size() - ip );  zs.next_in = buf.data() + ip;  zs.avail_in = (uInt)k;  ip += k; }
        if( zs.avail_out == 0 && !onSpare ){
          if( op < out.size() ){
            if( unshuf ){ if( op ) place( chunk.size() );  const size_t k = std::min( chunk.size() , out.size() - op );  zs.next_out = chunk.data();  zs.avail_out = (uInt)k;  op += k; }
            else { const size_t k = std::min( STEP , out.size() - op );  zs.next_out = out.data() + op;  zs.avail_out = (uInt)k;  op += k; }
          } else {
            if( unshuf && op ) place( out.size() - placed );
            zs.next_out = &spare;  zs.avail_out = 1;  onSpare = true;    // lleno: un byte mas seria de sobra
          }
        }
        z = inflate( &zs , Z_NO_FLUSH );
        if( onSpare && zs.avail_out == 0 ) throw Error( "badBlock" , "zlib block inflates to more than " + std::to_string( expected ) + " bytes: " + d.text );
        if( z == Z_STREAM_END ) break;
        if( z == Z_BUF_ERROR && zs.avail_in == 0 && ip == buf.size() ) throw Error( "badBlock" , "zlib block ends before its stream does: " + d.text );
        if( z != Z_OK && z != Z_BUF_ERROR ) throw Error( "badBlock" , "zlib error " + std::to_string( z ) + " in " + d.text );
      }
      const size_t produced = onSpare ? out.size() : op - zs.avail_out;
      if( unshuf && !onSpare ) place( produced - placed );
      if( zs.avail_in != 0 || ip != buf.size() ) throw Error( "badBlock" , "a <zlib> block has bytes after its zlib stream: " + d.text );
      if( produced != expected ) throw Error( "badBlock" , "zlib block inflates to " + std::to_string( produced ) + " bytes, expected " + std::to_string( expected ) );
    }
    return out;
#else
    throw unsupported( "is not available in this build (compiled without zlib)" );
#endif
  }
  if( d.encoding == "dicom" ) return read_dicom_( d , expected );
  if( d.encoding == "gif" ) throw unsupported( "is not decoded by this reader" );
  throw unsupported( "is an unknown encoding" );
}

// ====================================================================== <dicom>
// Los pixeles ALMACENADOS de un .dcm (SPEC 4): sin el Rescale del DICOM. Plano =
// Columns x Rows con la columna mas rapida, que es la i de @I3D (DICOMstack hace
// permute([2 1]) sobre lo que devuelve dicomread). Los bits: los BitsStored que
// acaban en HighBit, enmascarados, y con el signo extendido si
// PixelRepresentation = 1. [VERIFICADO contra dicomread en tests/check_dicom.m]
#ifdef I3D_HAVE_DCMTK
// Los frames f0..f1 (1-based) de un PixelData ENCAPSULADO en JPEG-LS, con NUESTRA
// CharLS (ver el comentario de read_dicom_: el codec de DCMTK no se puede usar).
// Devuelve las muestras tal cual -- los bits almacenados, sin signo ni mascara:
// eso lo hace read_dicom_ igual que para los demas --, ba/8 bytes cada una,
// Columns (= ni) la mas rapida, frame tras frame.
// Item 0 de la secuencia: la tabla de offsets. Despues los fragmentos; un frame
// puede ocupar varios, y acaba en su EOI (FF D9) -- que dentro del flujo no
// puede salir: en JPEG-LS, tras un FF el byte siguiente tiene el bit alto a 0 --,
// seguido como mucho de un 00 de relleno (los items son de longitud par).
static std::vector<uint8_t> jpegls_frames_( DcmElement *pe , const std::string &fn , int64_t f0 , int64_t f1 ,
                                            int64_t ni , int64_t nj , int ba ){
#ifndef I3D_HAVE_CHARLS
  (void)pe; (void)f0; (void)f1; (void)ni; (void)nj; (void)ba;
  throw Error( "unsupportedEncoding" , "a JPEG-LS DICOM needs CharLS (compiled without it): " + fn );
#else
  DcmPixelData *pd = dynamic_cast<DcmPixelData*>( pe );
  if( !pd ) throw Error( "badBlock" , "'" + fn + "': PixelData is not encapsulated" );
  E_TransferSyntax rt = EXS_Unknown;  const DcmRepresentationParameter *rp = nullptr;
  pd->getOriginalRepresentationKey( rt , rp );
  DcmPixelSequence *seq = nullptr;
  if( pd->getEncapsulatedRepresentation( rt , rp , seq ).bad() || !seq )
    throw Error( "badBlock" , "'" + fn + "': no encapsulated JPEG-LS pixel data" );

  const size_t bps = (size_t)ba / 8 , fbytes = (size_t)( ni * nj ) * bps;
  std::vector<uint8_t> out( (size_t)( f1 - f0 + 1 ) * fbytes ) , cur , tmp;
  int64_t frame = 0;                                   // frames completos vistos
  for( unsigned long it = 1 ; it < seq->card() && frame < f1 ; it++ ){
    DcmPixelItem *item = nullptr;  Uint8 *p = nullptr;
    if( seq->getItem( item , it ).bad() || !item || item->getUint8Array( p ).bad() )
      throw Error( "badBlock" , "'" + fn + "': cannot read JPEG-LS fragment " + std::to_string( it ) );
    const size_t L = item->getLength();
    if( L ) cur.insert( cur.end() , p , p + L );
    size_t e = cur.size();  while( e > 0 && cur[e-1] == 0 ) e--;
    if( !( e >= 2 && cur[e-2] == 0xFF && cur[e-1] == 0xD9 ) ) continue;    // el frame sigue
    frame++;
    if( frame >= f0 ){
      try {
        charls::jpegls_decoder dec;
        dec.source( cur.data() , e );
        dec.read_header();
        const charls::frame_info &fi = dec.frame_info();
        if( fi.component_count != 1 || (int64_t)fi.width != ni || (int64_t)fi.height != nj || fi.bits_per_sample > ba )
          throw Error( "badBlock" , "'" + fn + "': JPEG-LS frame " + std::to_string( frame ) + " is " + std::to_string( fi.width ) + "x" +
                       std::to_string( fi.height ) + "x" + std::to_string( fi.component_count ) + " at " + std::to_string( fi.bits_per_sample ) + " bits" );
        uint8_t *dst = out.data() + (size_t)( frame - f0 ) * fbytes;
        if( fi.bits_per_sample <= 8 && ba == 16 ){
          // CharLS da 1 byte por muestra hasta 8 bits: se ensancha a 16
          tmp.assign( (size_t)( ni * nj ) , 0 );
          dec.decode( tmp.data() , tmp.size() );
          for( size_t q = 0 ; q < tmp.size() ; q++ ){ dst[2*q] = tmp[q]; dst[2*q+1] = 0; }
        } else {
          if( dec.destination_size() != fbytes ) throw Error( "badBlock" , "'" + fn + "': JPEG-LS frame decodes to " + std::to_string( dec.destination_size() ) + " bytes, expected " + std::to_string( fbytes ) );
          dec.decode( dst , fbytes );
        }
      } catch( const charls::jpegls_error &x ){
        throw Error( "badBlock" , "'" + fn + "': JPEG-LS frame " + std::to_string( frame ) + ": " + x.what() );
      }
    }
    cur.clear();
  }
  if( frame < f1 ) throw Error( "badBlock" , "'" + fn + "' has " + std::to_string( frame ) + " JPEG-LS frame(s); the block needs up to frame " + std::to_string( f1 ) );
  return out;
#endif
}
#endif

std::vector<uint8_t> File::read_dicom_( const Descriptor &d , size_t expected ) const {
#ifndef I3D_HAVE_DCMTK
  (void)expected;
  throw Error( "unsupportedEncoding" , "<dicom> is not available in this build (compiled without DCMTK): " + d.text );
#else
  // los decodificadores, UNA vez por proceso, y sin carrera si dos hilos abren
  // un <dicom> a la vez
  // JPEG-LS NO se registra: el dcmjpls de DCMTK trae su propia CharLS vieja
  // (dcmtkcharls), con funciones del MISMO nombre que la CharLS 2.4.5 que
  // enlazamos; el enlazador se queda con una y el codec de DCMTK llamaba a la
  // otra: access violation en TODO DICOM JPEG-LS (medido, 2026-10-13, 4 de 4
  // ficheros reales). Lo decodifica jpegls_frames_, con nuestra CharLS
  static std::once_flag registered;
  std::call_once( registered , [](){
    DJDecoderRegistration::registerCodecs();       // JPEG (lossless y lossy)
    DcmRLEDecoderRegistration::registerCodecs();   // RLE
  } );
  const std::string fn = resolve_dicom_path( d.path );       // SPEC 4: dentro de $DICOMDIR$ (FM118, DF127)
  const int64_t ni = shape_[0] , nj = shape_[1];
  const size_t ts = type_size( d.type );
  const size_t plane = (size_t)( ni * nj ) * ts;
  if( !plane || expected % plane ) throw Error( "badBlock" , "<dicom> block of " + std::to_string( expected ) + " bytes is not whole planes: " + d.text );
  const int64_t nplanes = (int64_t)( expected / plane );

  DcmFileFormat ff;
#if defined(_WIN32) && defined(WIDE_CHAR_FILE_IO_FUNCTIONS)
  // ruta ancha: build_dcmtk.bat compila DCMTK con DCMTK_WIDE_CHAR_FILE_IO_FUNCTIONS
  const std::wstring wfn = native_( fn ).wstring();
  OFCondition st = ff.loadFile( OFFilename( wfn.c_str() ) );
#else
  OFCondition st = ff.loadFile( fn.c_str() );
#endif
  if( st.bad() ) throw Error( "cannotOpen" , "DCMTK cannot load '" + fn + "': " + st.text() );
  DcmDataset *ds = ff.getDataset();
  const E_TransferSyntax xfer = ds->getOriginalXfer();
  const bool jls = xfer == EXS_JPEGLSLossless || xfer == EXS_JPEGLSLossy;

  // Rows, Columns, el tipo y los frames, comparados con el plano ANTES de descomprimir
  // (2026-11-30, la auditoria FM127: chooseRepresentation descomprimia lo que dijeran
  // Rows x Columns x frames, y un .dcm de 2 kB con Rows/Columns falsos pedia 2.5 GB)
  Uint16 rows = 0 , cols = 0 , ba = 0 , bs = 0 , hb = 0 , pr = 0 , spp = 1;
  Sint32 nf = 1;
  ds->findAndGetUint16( DCM_Rows , rows );
  ds->findAndGetUint16( DCM_Columns , cols );
  ds->findAndGetUint16( DCM_BitsAllocated , ba );
  ds->findAndGetUint16( DCM_BitsStored , bs );
  ds->findAndGetUint16( DCM_HighBit , hb );
  ds->findAndGetUint16( DCM_PixelRepresentation , pr );
  ds->findAndGetUint16( DCM_SamplesPerPixel , spp );
  if( ds->findAndGetSint32( DCM_NumberOfFrames , nf ).bad() || nf < 1 ) nf = 1;

  if( spp != 1 ) throw Error( "unsupportedEncoding" , "<dicom> with SamplesPerPixel " + std::to_string( spp ) + " is not supported yet: " + fn );
  if( (int64_t)cols != ni || (int64_t)rows != nj )
    throw Error( "badBlock" , "'" + fn + "' is " + std::to_string( cols ) + "x" + std::to_string( rows ) + " (Columns x Rows); the planes are " + std::to_string( ni ) + "x" + std::to_string( nj ) );
  Type ft = ba == 8 ? ( pr ? Type::int8 : Type::uint8 ) : ba == 16 ? ( pr ? Type::int16 : Type::uint16 ) : ba == 32 ? ( pr ? Type::int32 : Type::uint32 ) : Type::none;
  if( ft != d.type ) throw Error( "badType" , "'" + fn + "' holds " + type_name( ft ) + " (BitsAllocated " + std::to_string( ba ) + ", PixelRepresentation " + std::to_string( pr ) + "); the descriptor says " + type_name( d.type ) );
  if( !( bs >= 1 && bs <= ba && hb + 1 >= bs && hb < ba ) ) throw Error( "badBlock" , "'" + fn + "' has inconsistent BitsStored/HighBit" );

  int64_t f0 = 1 , f1 = nf;
  if( d.frame_lo >= 1 ){ f0 = d.frame_lo; f1 = d.frame_hi; }
  if( f0 < 1 || f1 > nf || f1 - f0 + 1 != nplanes )
    throw Error( "badBlock" , "'" + fn + "' has " + std::to_string( nf ) + " frame(s); the block needs " + std::to_string( nplanes ) + " (frames " + std::to_string( f0 ) + ":" + std::to_string( f1 ) + ")" );
  // y lo que descomprimiria DCMTK (todos los frames), con un tope: el de los frames de
  // un fichero real (un cine de 2000 frames de 1024 x 1024 x 2 son 4 GB)
  if( (uint64_t)nf * (uint64_t)ni * (uint64_t)nj * ( ba / 8 ) > ( (uint64_t)8 << 30 ) )
    throw Error( "badBlock" , "'" + fn + "' declares " + std::to_string( nf ) + " frames of " + std::to_string( ni ) + "x" + std::to_string( nj ) + ": more than 8 GB" );
  if( !jls ){
    st = ds->chooseRepresentation( EXS_LittleEndianExplicit , NULL );
    if( st.bad() || !ds->canWriteXfer( EXS_LittleEndianExplicit ) )
      throw Error( "unsupportedEncoding" , "DCMTK cannot decode the pixel data of '" + fn + "' (transfer syntax " +
                   DcmXfer( xfer ).getXferName() + ")" );
  }

  Uint8 *px8 = nullptr;  Uint16 *px16 = nullptr;  Uint32 *px32 = nullptr;
  unsigned long count = 0;
  size_t base = (size_t)( ( f0 - 1 ) * ni * nj );
  DcmElement *pe = nullptr;
  if( ds->findAndGetElement( DCM_PixelData , pe ).bad() || !pe ) throw Error( "badBlock" , "'" + fn + "' has no pixel data" );
  std::vector<uint8_t> jbuf;                       // JPEG-LS: los frames ya decodificados
  if( jls ){
    if( ba != 8 && ba != 16 ) throw Error( "badBlock" , "'" + fn + "': JPEG-LS with BitsAllocated " + std::to_string( ba ) );
    jbuf = jpegls_frames_( pe , fn , f0 , f1 , ni , nj , ba );
    if( ba == 8 ) px8 = jbuf.data();  else px16 = reinterpret_cast<Uint16*>( jbuf.data() );
    base = 0;                                      // jbuf empieza en el frame f0
  } else {
    if( ba == 8 )       st = pe->getUint8Array( px8 );
    else if( ba == 16 ) st = pe->getUint16Array( px16 );
    else {
      // 32 bits (2026-11-30, la auditoria FM120): el PixelData nativo es OW y DCMTK no lo
      // da como 32 bits (getUint32Array fallaba: 'pixel data shorter than 1 frames'). Sus
      // bytes, que tras chooseRepresentation a little endian ya estan en el orden local
      Uint8 *b8 = nullptr;
      st = pe->getUint8Array( b8 );
      if( st.bad() || !b8 ) throw Error( "badBlock" , "'" + fn + "': cannot read its 32-bit pixel data" );
      px32 = reinterpret_cast<Uint32*>( b8 );
    }
    count = pe->getLength() / ( ba / 8 );
    if( st.bad() || (int64_t)count < nf * ni * nj ) throw Error( "badBlock" , "'" + fn + "': pixel data has " + std::to_string( count ) + " samples, shorter than " + std::to_string( nf ) + " frames of " + std::to_string( ni ) + "x" + std::to_string( nj ) );
  }

  // los bits almacenados: BitsStored bits que acaban en HighBit; signo si pr
  const unsigned shift = (unsigned)( hb + 1 - bs );
  const uint32_t mask = bs >= 32 ? 0xFFFFFFFFu : ( ( 1u << bs ) - 1u );
  const uint32_t sbit = 1u << ( bs - 1 );
  std::vector<uint8_t> out( expected );
  const size_t n = (size_t)( nplanes * ni * nj );
  for( size_t q = 0 ; q < n ; q++ ){
    uint32_t v = ba == 8 ? px8[ base + q ] : ba == 16 ? px16[ base + q ] : px32[ base + q ];
    v = ( v >> shift ) & mask;
    if( pr && ( v & sbit ) ) v |= ~mask;                       // extension de signo
    std::memcpy( out.data() + q * ts , &v , ts );             // little-endian: los ts bytes bajos
  }
  return out;
#endif
}

Descriptor File::thumbnail_descriptor() const {
  const Entry *e = find( "thumbnail" );
  if( !e ) throw Error( "noThumbnail" , "the file has no thumbnail" );
  Descriptor d = parse_descriptor( e->value , e->line );
  // SPEC 7: el thumbnail no tiene rejilla de la que sacar su forma: la lleva en
  // {shape}. uint8 gris {r c} o {r c 1 f}, o RGB {r c 3 f}. Se comprueba AQUI, que
  // i3d_thumbnail_shape no de una forma que un envoltorio no podria reservar
  const auto &s = d.shape;
  bool ok = d.type == Type::uint8 && s.size() >= 2 && s.size() <= 4 && ( s.size() < 3 || s[2] == 1 || s[2] == 3 );
  for( auto x : s ) ok = ok && x >= 0;
  if( !ok ) throw Error( "badDescriptor" , "the thumbnail is uint8 {rows cols}, {rows cols 1 frames} or RGB {rows cols 3 frames}, not " + d.text );
  // el tamano, SIN desbordar: {1 274177 1 67280421310721} da 2^64+1 = 1 en size_t,
  // y un PNG de 1x1 pasaria todas las comprobaciones con un buffer de 1 byte. Un
  // thumbnail es una vista previa: 2^31 bytes es un tope muy por encima de cualquiera
  const uint64_t cap = (uint64_t)1 << 31;
  uint64_t n = 1;
  for( auto x : s ){
    if( x != 0 && n > cap / (uint64_t)x ) throw Error( "badDescriptor" , "the thumbnail " + d.text + " is larger than 2^31 bytes" );
    n *= (uint64_t)x;
  }
  return d;
}

std::vector<uint8_t> File::read_thumbnail() const {
  Descriptor d = thumbnail_descriptor();                       // tipo, forma y tamano ya comprobados
  if( d.encoding != "raw" && d.encoding != "zlib" && d.encoding != "png" )
    throw Error( "unsupportedEncoding" , "thumbnail: <" + d.encoding + "> is not decoded for the thumbnail by this reader" );
  size_t n = 1;  for( auto x : d.shape ) n *= (size_t)x;     // <= 2^31: sin desbordar
  return read_bytes( d , n );
}

void File::verify_blocks() const {
  for( auto &b : blocks_ ){
    if( b.desc.encoding == "missing" ) continue;
    int64_t vol = 1;  for( auto &x : b.box ) vol *= ( x.hi - x.lo );
    read_bytes( b.desc , (size_t)vol * type_size( b.desc.type ) );
  }
  if( has_thumbnail() ) read_thumbnail();
}

// ====================================================================== colocar un bloque
// Un "run": cuenta elementos contiguos en el fichero, a destino con un paso.
typedef void (*RunFn)( const uint8_t *src , uint8_t *dst , int64_t count , int64_t dstep );

template<typename S , typename D>
static void run_( const uint8_t *src , uint8_t *dst , int64_t count , int64_t dstep ){
  if constexpr( std::is_same<S,D>::value ){ if( dstep == 1 ){ std::memcpy( dst , src , (size_t)count * sizeof(D) ); return; } }
  for( int64_t n = 0 ; n < count ; n++ ){
    S s;  std::memcpy( &s , src + n * sizeof(S) , sizeof(S) );
    D v = static_cast<D>( s );            // sin perdida: lo garantiza promote()
    std::memcpy( dst + n * dstep * sizeof(D) , &v , sizeof(D) );
  }
}

template<typename S> static RunFn pick_( Type d ){
  switch( d ){
    case Type::int8:    return &run_<S,int8_t>;
    case Type::uint8:   return &run_<S,uint8_t>;
    case Type::int16:   return &run_<S,int16_t>;
    case Type::uint16:  return &run_<S,uint16_t>;
    case Type::int32:   return &run_<S,int32_t>;
    case Type::uint32:  return &run_<S,uint32_t>;
    case Type::int64:   return &run_<S,int64_t>;
    case Type::uint64:  return &run_<S,uint64_t>;
    case Type::single:  return &run_<S,float>;
    case Type::double_: return &run_<S,double>;
    case Type::logical: return &run_<S,uint8_t>;
    default: return nullptr;
  }
}
static RunFn pick( Type s , Type d ){
  switch( s ){
    case Type::int8:    return pick_<int8_t>( d );
    case Type::uint8:   return pick_<uint8_t>( d );
    case Type::int16:   return pick_<int16_t>( d );
    case Type::uint16:  return pick_<uint16_t>( d );
    case Type::int32:   return pick_<int32_t>( d );
    case Type::uint32:  return pick_<uint32_t>( d );
    case Type::int64:   return pick_<int64_t>( d );
    case Type::uint64:  return pick_<uint64_t>( d );
    case Type::single:  return pick_<float>( d );
    case Type::double_: return pick_<double>( d );
    case Type::logical: return pick_<uint8_t>( d );
    default: return nullptr;
  }
}

// Copia la INTERSECCION de un bloque B con la caja pedida W. Los bytes del bloque
// van en orden columna sobre B (i j k t c..., i el mas rapido: SPEC 5.3), y el
// destino en orden columna sobre W. A trozos contiguos en i.
// src == nullptr: rellena la interseccion con 'fillv'.
static void copy_box( const std::vector<Range> &B , const uint8_t *src , Type st ,
                      const std::vector<Range> &W , uint8_t *out , Type dt , const uint8_t *fillv ){
  const size_t nd = B.size();
  std::vector<Range> I( nd );
  for( size_t d = 0 ; d < nd ; d++ ){
    I[d].lo = std::max( B[d].lo , W[d].lo );  I[d].hi = std::min( B[d].hi , W[d].hi );
    if( I[d].lo >= I[d].hi ) return;                       // no se tocan
  }
  std::vector<int64_t> sB( nd ) , sW( nd );                // pasos en elementos
  sB[0] = sW[0] = 1;
  for( size_t d = 1 ; d < nd ; d++ ){ sB[d] = sB[d-1] * ( B[d-1].hi - B[d-1].lo );  sW[d] = sW[d-1] * ( W[d-1].hi - W[d-1].lo ); }

  const int64_t runlen = I[0].hi - I[0].lo;               // un trozo: una fila en i
  RunFn fn = src ? pick( st , dt ) : nullptr;
  const size_t ss = type_size( st ) , ds = type_size( dt );
  std::vector<int64_t> cnt( nd , 0 );
  for( ;; ){
    int64_t si = 0 , di = 0;
    for( size_t d = 0 ; d < nd ; d++ ){
      const int64_t x = I[d].lo + cnt[d];
      si += ( x - B[d].lo ) * sB[d];  di += ( x - W[d].lo ) * sW[d];
    }
    uint8_t *dp = out + di * ds;
    if( src ) fn( src + si * ss , dp , runlen , 1 );
    else for( int64_t n = 0 ; n < runlen ; n++ ) std::memcpy( dp + n * ds , fillv , ds );
    // siguiente trozo: contador sobre j k t c...
    size_t k = 1;
    for( ; k < nd ; k++ ){
      if( ++cnt[k] < I[k].hi - I[k].lo ) break;
      cnt[k] = 0;
    }
    if( k == nd ) break;
  }
}

// La caja W de data (0-based, hi exclusivo) en 'out', en orden columna sobre W.
// SOLO se leen y decodifican los bloques que la cortan: es lo que hace que el
// primer instante, que el escritor deja en sus propios bloques, salga barato
void File::read_box_( const std::vector<Range> &W , void *out , size_t nbytes ) const {
  size_t need = type_size( type_ );
  for( auto &w : W ) need *= (size_t)( w.hi - w.lo );
  if( nbytes != need )
    throw Error( "badBuffer" , "the buffer has " + std::to_string( nbytes ) + " bytes; it needs " + std::to_string( need ) );

  // el valor de relleno, en el tipo de data
  uint8_t fillv[8] = {0};
  switch( type_ ){
    case Type::single:  { float  v = (float)fill_;  std::memcpy( fillv , &v , 4 ); break; }
    case Type::double_: { double v = fill_;         std::memcpy( fillv , &v , 8 ); break; }
    default:            { int64_t v = ifill_;       std::memcpy( fillv , &v , type_size( type_ ) ); break; }   // little-endian
  }

  for( auto &b : blocks_ ){
    bool cuts = true;
    for( size_t d = 0 ; d < W.size() && cuts ; d++ ) cuts = b.box[d].lo < W[d].hi && W[d].lo < b.box[d].hi;
    if( !cuts ) continue;                                  // ni se lee
    const Descriptor &D = b.desc;
    if( D.encoding == "missing" ){ copy_box( b.box , nullptr , type_ , W , (uint8_t*)out , type_ , fillv ); continue; }
    int64_t vol = 1;  for( auto &x : b.box ) vol *= ( x.hi - x.lo );
    auto bytes = read_bytes( D , (size_t)vol * type_size( D.type ) );
    copy_box( b.box , bytes.data() , D.type , W , (uint8_t*)out , type_ , nullptr );
  }
}

void File::read_data( void *out , size_t nbytes ) const {
  std::vector<Range> W( shape_.size() );
  for( size_t d = 0 ; d < W.size() ; d++ ){ W[d].lo = 0;  W[d].hi = shape_[d]; }
  read_box_( W , out , nbytes );
}

std::vector<int64_t> File::first_frame_shape() const {
  std::vector<int64_t> s = shape_;  s[3] = 1;             // i j k 1 c...
  return s;
}

size_t File::first_frame_bytes() const { return data_bytes() / (size_t)shape_[3]; }

void File::read_first_frame( void *out , size_t nbytes ) const {
  // data(:,:,:,1,:...): el primer instante, todas sus componentes
  std::vector<Range> W( shape_.size() );
  for( size_t d = 0 ; d < W.size() ; d++ ){ W[d].lo = 0;  W[d].hi = d == 3 ? 1 : shape_[d]; }
  read_box_( W , out , nbytes );
}

uint64_t File::first_frame_max_block() const {
  uint64_t m = 0;
  for( const auto &b : blocks_ ){
    if( b.box[3].lo > 0 || b.desc.encoding == "missing" ) continue;       // no corta t = 1, o no se lee
    uint64_t n = type_size( b.desc.type );
    for( const auto &x : b.box ) n *= (uint64_t)( x.hi - x.lo );
    m = std::max( m , n );
  }
  return m;
}

// ====================================================================== .mi3d
// SPEC 14: 'MI3D', i3d(n) = <i3d @a:b> | <missing>, header = <hidden ...>,
// info.* (un resumen: no se interpreta) y nada mas que cuente. Cada miembro es
// un .i3d completo que se lee por su ventana del fichero

Container::Container( const std::string &path ) : Container( nullptr , path ){}

Container::Container( std::shared_ptr<const Source> src , const std::string &path ) : path_( path ) , src_( std::move( src ) ){
  size_ = -1;
  auto fp = open_window( path , src_.get() , 0 , size_ );  std::istream &f = *fp;
  char magic[4] = { 0 , 0 , 0 , 0 };
  f.read( magic , 4 );
  if( f.gcount() == 4 && !std::memcmp( magic , "I3D" , 3 ) && std::strchr( "b0 \t\r\n" , magic[3] ) )
    throw Error( "badMagic" , "'" + path + "' is an .i3d, not a .mi3d container" );
  f.clear();  f.seekg( 0 );
  header_ = read_text_header( f , size_ , path , b0_ );
  check_utf8( header_ , "'" + path + "'" , +1 );
  entries_ = parse_lines( header_ , "MI3D" , +1 );
  header_crc_ = header_crc_check_( header_ , entries_ , path_ , header_crc_msg_ );   // FM115
  expand_hidden( entries_ , path_ , src_.get() , 0 , size_ , b0_ , &hidden_text_ );

  // claves sin ( ) aparecen una vez (i3d lleva siempre la suya); con un indice (FM110)
  {
    std::map<std::string,int> seenk;
    for( auto &e : entries_ ){
      if( e.key == "i3d" || e.paren ) continue;
      if( !seenk.emplace( e.key , e.line ).second ) throw Error( "badHeader" , where( e.line ) + "repeated key '" + e.key + "'" );
    }
  }
  // el corregistro del contenedor (SPEC 14.1, 2026-12-01, la auditoria DF104)
  reg_ = detail::parse_registration( entries_ );

  std::map<int,int> seen;                     // n -> su linea, huecos incluidos
  for( auto &e : entries_ ){
    if( e.key != "i3d" ) continue;
    // n: UN entero >= 1, solo cifras, como los subindices de data (SPEC 5.2). Ni
    // rangos, ni end, ni vacio. 9 cifras como mucho: n cabe en un int
    const std::string s = trim( e.subs );
    if( !e.paren || s.empty() || s.size() > 9 || s.find_first_not_of( "0123456789" ) != std::string::npos || std::stoi( s ) < 1 )
      throw Error( "badSubscript" , where( e.line ) + "a member is i3d(n), n one integer >= 1, not '" + e.key + ( e.paren ? "(" + e.subs + ")" : "" ) + "'" );
    const int n = std::stoi( s );
    // como mucho 100 000 miembros (2026-11-30, la auditoria FM107: un .mi3d de 36 bytes con
    // 'i3d(999999999) = <missing>' daba mil millones de huecos a quien recorre 1..N)
    if( n > MAX_MEMBERS ) throw Error( "badSubscript" , where( e.line ) + "i3d(" + s + "): a container has at most 100000 members" );
    if( seen.count( n ) ) throw Error( "badHeader" , where( e.line ) + "repeated i3d(" + s + ")" );
    seen[n] = e.line;
    N_ = std::max( N_ , n );
    const Descriptor d = File::parse_descriptor( e.value , e.line );
    const bool bare = d.type == Type::none && d.shape.empty() && d.path.empty() && d.frame_lo == -1 && !d.has_crc0 && !d.shuffle;
    if( d.encoding == "missing" ){              // un hueco declarado (SPEC 14.2)
      if( !bare || d.offset != -1 || d.has_crc )
        throw Error( "badDescriptor" , where( e.line ) + "a hole is <missing>, nothing else: " + e.value );
      continue;
    }
    if( d.encoding != "i3d" )
      throw Error( "badDescriptor" , where( e.line ) + "i3d(n) takes <i3d @a:b> or <missing>, not " + e.value );
    if( !bare || d.offset < 0 || d.length == -1 )
      throw Error( "badDescriptor" , where( e.line ) + "a member is <i3d @a:b [crc X]>: where its bytes are, nothing else: " + e.value );
    // dentro del binario, como cualquier bloque, ya al abrir: es barato
    const int64_t L = d.length == Descriptor::LEN_EOF ? size_ - b0_ - d.offset : d.length;
    if( d.offset > size_ - b0_ || L <= 0 || L > size_ - b0_ - d.offset )
      throw Error( "truncated" , where( e.line ) + "the file ends inside member " + s + ": " + e.value );
    Member m;  m.desc = d;  m.length = L;  m.line = e.line;
    members_[n] = m;
  }
}

bool Container::present( int n ) const {
  if( n < 1 || n > N_ ) throw Error( "badIndex" , "no member " + std::to_string( n ) + ": the container has members 1.." + std::to_string( N_ ) );
  return members_.count( n ) > 0;
}

const Member &Container::member( int n ) const {
  if( !present( n ) ) throw Error( "missingMember" , "member " + std::to_string( n ) + " is a hole (SPEC 14.2)" );
  return members_.at( n );
}

void Container::window( int n , int64_t &base , int64_t &size ) const {
  const Member &m = member( n );
  base = b0_ + m.desc.offset;  size = m.length;
  // un nivel: un miembro no es otro contenedor
  auto head = read_window( path_ , src_.get() , 0 , size_ , base , std::min<int64_t>( 4 , size ) , "member " + std::to_string( n ) );
  if( head.size() == 4 && !std::memcmp( head.data() , "MI3D" , 4 ) )
    throw Error( "badBlock" , where( m.line ) + "member " + std::to_string( n ) + " is a .mi3d: a container holds .i3d files only (one level)" );
  if( m.desc.has_crc ){
#ifdef I3D_HAVE_ZLIB
    // el crc de un miembro es de sus bytes tal cual (es lo que el miembro ES).
    // Por tramos: un miembro puede ser de cientos de MB
    int64_t s = -1;
    auto fp = open_window( path_ , src_.get() , 0 , s );  std::istream &f = *fp;
    f.seekg( base );
    std::vector<char> chunk( 1 << 20 );
    uLong c = crc32( 0L , Z_NULL , 0 );
    for( int64_t left = size ; left > 0 ; ){
      const int64_t k = std::min<int64_t>( left , (int64_t)chunk.size() );
      f.read( chunk.data() , (std::streamsize)k );
      if( f.gcount() != k ) throw Error( "truncated" , "the file ends inside member " + std::to_string( n ) );
      c = crc32( c , (const Bytef*)chunk.data() , (uInt)k );
      left -= k;
    }
    if( (uint32_t)c != m.desc.crc ) throw Error( "badCRC" , where( m.line ) + "member " + std::to_string( n ) + " fails its crc" );
#else
    throw Error( "unsupportedEncoding" , "the crc of a member needs zlib (compiled without it)" );
#endif
  }
}

File Container::open( int n , const std::map<std::string,std::string> &overrides ) const {
  int64_t base = 0 , size = 0;
  window( n , base , size );
  if( src_ ) return File( src_ , path_ , overrides , base , size );
  return File( path_ , overrides , base , size );
}

// ====================================================================== firma y <folded>
std::string detail::magic_line( const std::string &first ){
  // 'I3D' seguido de un blanco o nada -> 'I3D01' y lo que siga (el comentario)
  if( first.compare( 0 , 3 , "I3D" ) == 0 && first.compare( 0 , 5 , "I3D01" ) != 0 && ( first.size() == 3 || std::isspace( (unsigned char)first[3] ) ) )
    return "I3D01" + first.substr( 3 );
  return first;
}
bool detail::is_folded( const std::string &e ){ return e == "folded" || e == "hidden"; }

// ====================================================================== headercrc
// (2026-11-30, la auditoria FM115) la cabecera en texto no tenia suma de comprobacion: un bit
// cambiado en una cifra de una rejilla o de la transform daba otro numero valido, y nadie lo
// notaba. 'headercrc = xxxxxxxx', la ultima linea antes de '---': el CRC-32 (el de los bloques)
// de la cabecera NORMALIZADA (decision de Ernesto): las lineas despues de la firma, sin CR, sin
// comentarios ('#' fuera de comillas) y sin NINGUN blanco fuera de una cadena entre comillas
// (X[10] = 0 : 1 : 9 y X[10]=0:1:9 dan lo mismo); las que quedan vacias no cuentan, tampoco
// la de headercrc; las demas se unen con '\n'. Lo de dentro de comillas no se toca
static uint32_t crc32_( const std::string &s ){
  static uint32_t T[256];  static bool init = false;
  if( !init ){
    for( uint32_t i = 0 ; i < 256 ; i++ ){ uint32_t c = i;  for( int k = 0 ; k < 8 ; k++ ) c = c & 1 ? 0xEDB88320u ^ ( c >> 1 ) : c >> 1;  T[i] = c; }
    init = true;
  }
  uint32_t c = 0xFFFFFFFFu;
  for( unsigned char b : s ) c = T[ ( c ^ b ) & 0xFFu ] ^ ( c >> 8 );
  return c ^ 0xFFFFFFFFu;
}
// una linea normalizada: sin comentario y sin blancos fuera de comillas
static std::string norm_line_( const std::string &l0 ){
  std::string l = strip_comment( l0 ) , o;
  bool q = false;
  for( size_t i = 0 ; i < l.size() ; i++ ){
    const char c = l[i];
    if( q && is_escape( l , i ) ){ o += c;  o += l[++i];  continue; }
    if( c == '"' ){ q = !q;  o += c;  continue; }
    if( !q && ( c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f' ) ) continue;
    o += c;
  }
  return o;
}
static bool is_crc_line_( const std::string &n ){ return n.compare( 0 , 10 , "headercrc=" ) == 0; }
std::string detail::header_crc_hex( const std::string &header ){
  std::string all;  bool first = true , magic = true;
  for( size_t a = 0 ; a < header.size() ; ){
    size_t b = header.find( '\n' , a );  if( b == std::string::npos ) b = header.size();
    const std::string raw = header.substr( a , b - a );  a = b + 1;
    if( magic ){ magic = false;  continue; }               // la firma no cuenta
    const std::string n = norm_line_( raw );
    if( n.empty() || is_crc_line_( n ) ) continue;
    if( !first ) all += '\n';
    all += n;  first = false;
  }
  char h[9];  std::snprintf( h , sizeof h , "%08x" , (unsigned)crc32_( all ) );
  return h;
}
std::string detail::seal_header( const std::string &header ){
  std::string out;
  for( size_t a = 0 ; a < header.size() ; ){
    size_t b = header.find( '\n' , a );  if( b == std::string::npos ) b = header.size();
    const std::string raw = header.substr( a , b - a );  a = b + 1;
    if( !out.empty() && !raw.empty() && raw[0] != ' ' && raw[0] != '\t' && is_crc_line_( norm_line_( raw ) ) ) continue;
    out += raw;  out += '\n';
  }
  return out + "headercrc = " + header_crc_hex( out ) + "\n";
}
// el estado de una cabecera leida: 0 sin headercrc, 1 cuadra, -1 no cuadra (o mal escrita)
static int header_crc_check_( const std::string &header , const std::vector<Entry> &E , const std::string &path , std::string &msg ){
  msg.clear();
  const Entry *e = nullptr;
  for( const Entry &x : E ) if( x.key == "headercrc" && x.line > 0 ){ e = &x;  break; }
  if( !e ) return 0;
  const std::string got = detail::header_crc_hex( header );
  std::string v = e->value;
  for( auto &c : v ) c = (char)tolower( (unsigned char)c );
  if( v == got ) return 1;
  const bool form = v.size() == 8 && v.find_first_not_of( "0123456789abcdef" ) == std::string::npos;
  msg = "'" + path + "': the text of the header does not match its headercrc (" +
        ( form ? "written " + v + ", now " + got : "'" + e->value + "' is not 8 hexadecimal digits" ) +
        "): it changed after it was written, read it with care. If it was edited by hand on purpose, run 'i3dtool reseal FILE' or delete the headercrc line (SPEC 2)";
  return -1;
}

// (estaban en mi3d.cpp; 2026-11-30, la auditoria FM108: tambien los usan rewrite y edit)
static std::string unq_( const std::string &v ){
  size_t a = v.find_first_not_of( " \t" ) , b = v.find_last_not_of( " \t" );
  if( a == std::string::npos ) return v;
  const std::string t = v.substr( a , b - a + 1 );
  if( t.size() < 2 || t.front() != '"' || t.back() != '"' ) return v;
  std::string s;
  for( size_t i = 1 ; i + 1 < t.size() ; i++ ){
    if( t[i] == '\\' && i + 2 < t.size() && ( t[i+1] == '"' || t[i+1] == '\\' ) ) i++;
    s += t[i];
  }
  return s;
}
bool detail::lazy_relative( const std::vector<Entry> &E ){
  std::map<std::string,std::string> vars;
  for( const Entry &e : E ) if( e.key.size() > 1 && e.key[0] == '$' ) vars[e.key] = unq_( e.value );
  for( const Entry &e : E ){
    if( e.key != "data" || e.value.find( "<dicom" ) == std::string::npos ) continue;
    const size_t q0 = e.value.find( '"' );
    if( q0 == std::string::npos ) continue;
    std::string p;  size_t i = q0 + 1;
    for( ; i < e.value.size() && e.value[i] != '"' ; i++ ){
      if( e.value[i] == '\\' && i + 1 < e.value.size() && ( e.value[i+1] == '"' || e.value[i+1] == '\\' ) ) i++;
      p += e.value[i];
    }
    std::string out;  bool known = true;
    for( size_t k = 0 ; k < p.size() && known ; ){
      if( p[k] != '$' ){ out += p[k++];  continue; }
      if( k + 1 < p.size() && p[k+1] == '$' ){ out += '$';  k += 2;  continue; }
      const size_t j = p.find( '$' , k + 1 );
      if( j == std::string::npos ){ known = false;  break; }
      auto v = vars.find( p.substr( k , j - k + 1 ) );
      if( v == vars.end() ){ known = false;  break; }
      out += v->second;  k = j + 1;
    }
    const bool abs = ( out.size() >= 2 && isalpha( (unsigned char)out[0] ) && out[1] == ':' ) || ( !out.empty() && ( out[0] == '/' || out[0] == '\\' ) );
    if( known && !abs ) return true;
  }
  return false;
}
std::string detail::folder_key( const std::string &f ){
  std::error_code ec;
  std::filesystem::path p = std::filesystem::weakly_canonical( std::filesystem::u8path( f ) , ec );
  if( ec ) p = std::filesystem::absolute( std::filesystem::u8path( f ) , ec );
  std::string s = p.parent_path().u8string();
  std::transform( s.begin() , s.end() , s.begin() , []( unsigned char c ){ return (char)tolower( c ); } );
  return s;
}

} // namespace i3d
