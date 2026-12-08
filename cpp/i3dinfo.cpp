// i3dinfo.cpp -- lo que el lector entiende de un .i3d, por la API en C.
//
//   i3dinfo serie.i3d            resumen
//   i3dinfo serie.i3d --sum      ademas lee data y da la suma y el min/max
//   i3dinfo serie.i3d --header   la cabecera en claro
//
// Sirve para dos cosas: comprobar a mano un fichero, y ser el primer cliente
// de la DLL (si algo no se puede hacer desde aqui, la API en C esta corta).
//
// 2026-11-30, la auditoria FM106: los argumentos en UTF-16 -> UTF-8 (wmain): una ruta con
// una carpeta 'ano' con tilde no se abria (main los da en la pagina ANSI, y la API pide UTF-8). FM126: una opcion
// desconocida o de mas es un mal uso (codigo 2); --sum salta los NaN y los infinitos (y los
// cuenta), dice 'no finite values' en vez de inf/-inf, y compara los enteros de 64 bits en su
// tipo. FM105: un volumen que no cabe en memoria es un error con su mensaje, no una
// excepcion sin atrapar.
#include "i3d_c.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <cmath>
#include <new>
#include <type_traits>
#ifdef _WIN32
#include <windows.h>
#endif

struct Stats { long double sum = 0; size_t n = 0 , nan = 0 , inf = 0; std::string mn , mx; };

template<typename T> static Stats stats( const void *p , size_t n ){
  const T *v = (const T*)p;  Stats s;
  bool any = false;  T lo{} , hi{};
  for( size_t i = 0 ; i < n ; i++ ){
    const T x = v[i];
    if constexpr( std::is_floating_point<T>::value ){
      if( std::isnan( x ) ){ s.nan++;  continue; }
      if( std::isinf( x ) ){ s.inf++;  continue; }
    }
    s.sum += (long double)x;  s.n++;
    if( !any || x < lo ) lo = x;
    if( !any || x > hi ) hi = x;
    any = true;
  }
  char b[64];
  if( any ){
    if constexpr( std::is_floating_point<T>::value ){ std::snprintf( b , sizeof b , "%.17g" , (double)lo );  s.mn = b;  std::snprintf( b , sizeof b , "%.17g" , (double)hi );  s.mx = b; }
    else if constexpr( std::is_signed<T>::value ){ std::snprintf( b , sizeof b , "%lld" , (long long)lo );  s.mn = b;  std::snprintf( b , sizeof b , "%lld" , (long long)hi );  s.mx = b; }
    else { std::snprintf( b , sizeof b , "%llu" , (unsigned long long)lo );  s.mn = b;  std::snprintf( b , sizeof b , "%llu" , (unsigned long long)hi );  s.mx = b; }
  }
  return s;
}

static int usage_( const std::string &why ){
  if( !why.empty() ) std::fprintf( stderr , "i3dinfo: %s\n" , why.c_str() );
  std::fprintf( stderr , "usage: i3dinfo FILE.i3d [--sum | --header]\n" );
  return 2;
}

static int run_( const std::vector<std::string> &a ){
  if( a.empty() ) return usage_( "" );
  if( a.size() > 2 ) return usage_( "one option at most" );
  const std::string opt = a.size() == 2 ? a[1] : "";
  if( !opt.empty() && opt != "--sum" && opt != "--header" ) return usage_( "unknown option " + opt );
  i3d_file *f = i3d_open( a[0].c_str() );
  if( !f ){ std::fprintf( stderr , "i3dinfo: [%s] %s\n" , i3d_last_error_id( nullptr ) , i3d_last_error( nullptr ) ); return 1; }
  if( opt == "--header" ){
    // la cabecera en claro, tambien la de un I3Db: el "mostrar" para un humano
    std::fputs( i3d_header( f ) , stdout );
    i3d_close( f );  return 0;
  }
  if( i3d_is_hidden( f ) ) std::printf( "(hidden header: I3Db)\n" );

  for( char x : { 'X' , 'Y' , 'Z' , 'T' } ){
    const double *v;  size_t n;
    i3d_grid( f , x , &v , &n );
    std::printf( "%c  %zu values  %.17g .. %.17g\n" , x , n , v[0] , v[n-1] );
  }
  double A[16];  i3d_transform( f , A );
  for( int r = 0 ; r < 4 ; r++ ) std::printf( "   %22.17g %22.17g %22.17g %22.17g\n" , A[4*r] , A[4*r+1] , A[4*r+2] , A[4*r+3] );
  // el corregistro, si lo lleva (2026-12-01, la auditoria DF104; SPEC 3.3)
  const int rh = i3d_registration_has( f );
  if( rh & 1 ) std::printf( "registration.target  \"%s\"\n" , i3d_registration_target( f ) );
  if( rh & 2 ){
    double G[16];  i3d_registration_transformation( f , G );
    std::printf( "registration.transformation\n" );
    for( int r = 0 ; r < 4 ; r++ ) std::printf( "   %22.17g %22.17g %22.17g %22.17g\n" , G[4*r] , G[4*r+1] , G[4*r+2] , G[4*r+3] );
  }

  int nd;  int64_t dims[16];  i3d_data_shape( f , &nd , dims );
  std::printf( "data  %s  [" , i3d_data_type( f ) );
  for( int d = 0 ; d < nd ; d++ ) std::printf( d ? " %lld" : "%lld" , (long long)dims[d] );
  std::printf( "]  %zu bytes\n" , i3d_data_bytes( f ) );
  std::printf( "missing blocks: %d    entries: %d\n" , i3d_missing_count( f ) , i3d_entry_count( f ) );

  if( opt == "--sum" ){
    const size_t nb = i3d_data_bytes( f );
#ifdef _WIN32
    MEMORYSTATUSEX ms{};  ms.dwLength = sizeof ms;
    if( GlobalMemoryStatusEx( &ms ) && nb > ms.ullAvailPhys ){
      std::fprintf( stderr , "i3dinfo: data is %zu bytes, more than the free memory (%llu): not read\n" , nb , (unsigned long long)ms.ullAvailPhys );
      i3d_close( f );  return 1;
    }
#endif
    std::vector<unsigned char> buf;
    try { buf.resize( nb ); }
    catch( const std::exception & ){ std::fprintf( stderr , "i3dinfo: cannot allocate %zu bytes for data\n" , nb );  i3d_close( f );  return 1; }
    if( i3d_read_data( f , buf.data() , buf.size() ) ){
      std::fprintf( stderr , "i3dinfo: [%s] %s\n" , i3d_last_error_id( f ) , i3d_last_error( f ) );
      i3d_close( f );  return 1;
    }
    std::string t = i3d_data_type( f );
    size_t n = 1;  for( int d = 0 ; d < nd ; d++ ) n *= (size_t)dims[d];
    Stats s;
    if( t == "int8" )        s = stats<int8_t>( buf.data() , n );
    else if( t == "uint8" || t == "logical" ) s = stats<uint8_t>( buf.data() , n );
    else if( t == "int16" )  s = stats<int16_t>( buf.data() , n );
    else if( t == "uint16" ) s = stats<uint16_t>( buf.data() , n );
    else if( t == "int32" )  s = stats<int32_t>( buf.data() , n );
    else if( t == "uint32" ) s = stats<uint32_t>( buf.data() , n );
    else if( t == "int64" )  s = stats<int64_t>( buf.data() , n );
    else if( t == "uint64" ) s = stats<uint64_t>( buf.data() , n );
    else if( t == "single" ) s = stats<float>( buf.data() , n );
    else                     s = stats<double>( buf.data() , n );
    if( !s.n ) std::printf( "no finite values" );
    else       std::printf( "sum %.17Lg   min %s   max %s" , s.sum , s.mn.c_str() , s.mx.c_str() );
    if( s.inf ) std::printf( "   (%zu inf)" , s.inf );
    if( s.nan ) std::printf( "   (%zu NaN)" , s.nan );
    std::printf( "\n" );
  }
  i3d_close( f );
  return 0;
}

#ifdef _WIN32
int wmain( int argc , wchar_t **argv ){
  std::vector<std::string> a;
  for( int i = 1 ; i < argc ; i++ ){
    const int k = WideCharToMultiByte( CP_UTF8 , 0 , argv[i] , -1 , nullptr , 0 , nullptr , nullptr );
    std::string s( k > 0 ? (size_t)k - 1 : 0 , '\0' );
    if( k > 1 ) WideCharToMultiByte( CP_UTF8 , 0 , argv[i] , -1 , &s[0] , k , nullptr , nullptr );
    a.push_back( s );
  }
  return run_( a );
}
#else
int main( int argc , char **argv ){ return run_( std::vector<std::string>( argv + 1 , argv + argc ) ); }
#endif
