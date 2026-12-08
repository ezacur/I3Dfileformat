// i3d_c.cpp -- la API en C sobre i3d::File. Aqui se atrapan TODAS las
// excepciones: ninguna cruza la frontera (ver i3d_c.h).
#include "i3d_c.h"
#include "i3d.hpp"
#include "i3d_edit.hpp"
#include <string>
#include <memory>
#include <map>
#include <vector>
#include <cstring>

struct i3d_file {
  std::unique_ptr<i3d::File> F;
  std::string err , err_id;
};

struct i3d_writer {
  i3d::Writer W;
  std::string err , err_id;
};

// el error de un i3d_open fallido: no hay handle donde guardarlo
static thread_local std::string g_err , g_err_id;

#define GUARD( f , body )                                                     \
  do {                                                                        \
    if( !(f) ) return -1;                                                     \
    try { body }                                                              \
    catch( const i3d::Error &e ){ (f)->err = e.what(); (f)->err_id = e.id; return 1; } \
    catch( const std::exception &e ){ (f)->err = e.what(); (f)->err_id = "internal"; return 2; } \
    return 0;                                                                 \
  } while( 0 )

static thread_local std::string g_report;
static const char *where_( char c ){ return c == 'V' ? "visible" : c == 'H' ? "hidden" : "removed"; }
static std::string report_( const std::vector<i3d::edit::Change> &C ){
  std::string r;
  for( const auto &c : C ) r += std::to_string( c.member ) + "\t" + c.key + "\t" + where_( c.from ) + "\t" + where_( c.to ) + "\n";
  return r;
}
static int anon_( const char *src , const char *dst , const char *profile ){
  g_report.clear();
  if( !src || !profile ){ g_err = "i3d_anonymize: NULL src or profile";  g_err_id = "badInput";  return -1; }
  try {
    const i3d::edit::Profile P = i3d::edit::Profile::parse( profile );
    if( dst ) g_report = report_( i3d::edit::anonymize( src , dst , P ) );
    else { i3d::File F( src );  g_report = report_( i3d::edit::preview( F , P ) ); }
    return 0;
  }
  catch( const i3d::Error &e ){ g_err = e.what(); g_err_id = e.id; return 1; }
  catch( const std::exception &e ){ g_err = e.what(); g_err_id = "internal"; return 2; }
}
// el informe de un guion (i3d_edit): de / a con 'new', y si el valor cambia
static thread_local std::string g_ereport;
static const char *where2_( char c ){ return c == 'V' ? "visible" : c == 'H' ? "hidden" : c == '+' ? "new" : "removed"; }
static int edit_( const char *src , const char *dst , const char *script ){
  g_ereport.clear();
  if( !src || !script ){ g_err = "i3d_edit: NULL src or script";  g_err_id = "badInput";  return -1; }
  try {
    const i3d::edit::Script S = i3d::edit::Script::parse( script );
    std::vector<i3d::edit::Change> C;
    if( dst ) C = i3d::edit::apply( src , dst , S );
    else { i3d::File F( src );  C = i3d::edit::apply_preview( F , S ); }
    for( const auto &c : C ) g_ereport += std::to_string( c.member ) + "\t" + c.key + "\t" + where2_( c.from ) + "\t" + where2_( c.to ) + "\t" + ( c.value ? "value" : "" ) + "\n";
    return 0;
  }
  catch( const i3d::Error &e ){ g_err = e.what(); g_err_id = e.id; return 1; }
  catch( const std::exception &e ){ g_err = e.what(); g_err_id = "internal"; return 2; }
}

extern "C" {

i3d_file *i3d_open( const char *path ){ return i3d_open_vars( path , 0 , nullptr , nullptr ); }

// i3d_open_vars e i3d_open_window: base -1, el fichero entero; si no, la ventana
// [base, base+size) de path
static i3d_file *open_( const char *path , int64_t base , int64_t size , int n , const char **names , const char **values );

i3d_file *i3d_open_vars( const char *path , int n , const char **names , const char **values ){
  return open_( path , -1 , -1 , n , names , values );
}

i3d_file *i3d_open_window( const char *path , int64_t offset , int64_t length , int n , const char **names , const char **values ){
  if( offset < 0 || length < 0 ){ g_err = "i3d_open_window: offset and length are >= 0";  g_err_id = "badInput";  return nullptr; }
  return open_( path , offset , length , n , names , values );
}

static i3d_file *open_( const char *path , int64_t base , int64_t size , int n , const char **names , const char **values ){
  i3d_file *f = nullptr;
  // un NULL aqui no es un error de C++ sino un access violation: el proceso del
  // wrapper moriria en vez de recibir un error
  if( !path || n < 0 || ( n > 0 && ( !names || !values ) ) ){
    g_err = "i3d_open: NULL path, or n < 0, or NULL names/values";  g_err_id = "badInput";
    return nullptr;
  }
  for( int k = 0 ; k < n ; k++ ) if( !names[k] || !values[k] ){
    g_err = "i3d_open_vars: NULL name or value of variable " + std::to_string( k );  g_err_id = "badInput";
    return nullptr;
  }
  try {
    std::map<std::string,std::string> V;
    for( int k = 0 ; k < n ; k++ ) V[ names[k] ] = values[k];
    f = new i3d_file;
    if( base >= 0 ){
      f->F.reset( new i3d::File( path , V , base , size ) );
    } else {
      f->F.reset( new i3d::File( path , V ) );
    }
    return f;
  } catch( const i3d::Error &e ){ g_err = e.what(); g_err_id = e.id; }
    catch( const std::exception &e ){ g_err = e.what(); g_err_id = "internal"; }
  delete f;                                    // si new File lanzo, el handle no sirve
  return nullptr;
}

void i3d_close( i3d_file *f ){ delete f; }

const char *i3d_last_error( const i3d_file *f ){ return f ? f->err.c_str() : g_err.c_str(); }
const char *i3d_last_error_id( const i3d_file *f ){ return f ? f->err_id.c_str() : g_err_id.c_str(); }

// un puntero de salida NULL es badInput, no un access violation que mata al proceso que
// cargo la DLL (2026-11-30, la auditoria FM112; i3d_c.h lo promete)
#define OUT( p , what ) do { if( !(p) ) throw i3d::Error( "badInput" , std::string( "NULL " ) + what ); } while( 0 )

int i3d_grid( i3d_file *f , char axis , const double **values , size_t *n ){
  GUARD( f , { OUT( values , "values" );  OUT( n , "n" );  auto &g = f->F->grid( axis ); *values = g.data(); *n = g.size(); } );
}

static int64_t grid_length_( i3d_file *f , char axis ){
  if( !f ) return -1;
  try { return (int64_t)f->F->grid( axis ).size(); } catch( ... ){ return -1; }
}

static int grid_copy_( i3d_file *f , char axis , double *out , int64_t n ){
  GUARD( f , {
    auto &g = f->F->grid( axis );
    if( !out || n != (int64_t)g.size() ) throw i3d::Error( "badBuffer" , std::string( 1 , axis ) + " has " + std::to_string( g.size() ) + " values, the buffer " + std::to_string( n ) );
    std::copy( g.begin() , g.end() , out );
  } );
}

int64_t i3d_Xgrid_length( i3d_file *f ){ return grid_length_( f , 'X' ); }
int64_t i3d_Ygrid_length( i3d_file *f ){ return grid_length_( f , 'Y' ); }
int64_t i3d_Zgrid_length( i3d_file *f ){ return grid_length_( f , 'Z' ); }
int64_t i3d_Tgrid_length( i3d_file *f ){ return grid_length_( f , 'T' ); }
int i3d_Xgrid_copy( i3d_file *f , double *out , int64_t n ){ return grid_copy_( f , 'X' , out , n ); }
int i3d_Ygrid_copy( i3d_file *f , double *out , int64_t n ){ return grid_copy_( f , 'Y' , out , n ); }
int i3d_Zgrid_copy( i3d_file *f , double *out , int64_t n ){ return grid_copy_( f , 'Z' , out , n ); }
int i3d_Tgrid_copy( i3d_file *f , double *out , int64_t n ){ return grid_copy_( f , 'T' , out , n ); }

int i3d_transform( i3d_file *f , double out16[16] ){
  GUARD( f , { OUT( out16 , "out16" );  auto &A = f->F->transform(); for( int k = 0 ; k < 16 ; k++ ) out16[k] = A[k]; } );
}

// el corregistro (2026-12-01, la auditoria DF104)
int i3d_registration_has( i3d_file *f ){
  if( !f ) return -2;
  const i3d::Registration &R = f->F->registration();
  return ( R.has_target ? 1 : 0 ) | ( R.has_transformation ? 2 : 0 );
}
const char *i3d_registration_target( i3d_file *f ){ return f ? f->F->registration().target.c_str() : ""; }
int i3d_registration_transformation( i3d_file *f , double out16[16] ){
  GUARD( f , { OUT( out16 , "out16" );  auto &A = f->F->registration().A;  for( int k = 0 ; k < 16 ; k++ ) out16[k] = A[k]; } );
}

int i3d_data_shape( i3d_file *f , int *ndims , int64_t dims[16] ){
  GUARD( f , {
    OUT( ndims , "ndims" );  OUT( dims , "dims" );
    auto &s = f->F->data_shape();
    if( s.size() > 16 ) throw i3d::Error( "badData" , "more than 16 dimensions" );
    *ndims = (int)s.size();  for( size_t d = 0 ; d < s.size() ; d++ ) dims[d] = s[d];
  } );
}

const char *i3d_data_type( i3d_file *f ){ return f ? i3d::type_name( f->F->data_type() ) : ""; }
size_t i3d_data_bytes( i3d_file *f ){ return f ? f->F->data_bytes() : 0; }

int i3d_read_data( i3d_file *f , void *out , size_t nbytes ){
  GUARD( f , { OUT( out , "out" );  f->F->read_data( out , nbytes ); } );
}

size_t i3d_first_frame_bytes( i3d_file *f ){ return f ? f->F->first_frame_bytes() : 0; }

int i3d_read_first_frame( i3d_file *f , void *out , size_t nbytes ){
  GUARD( f , { OUT( out , "out" );  f->F->read_first_frame( out , nbytes ); } );
}

int i3d_missing_count( i3d_file *f ){ return f ? (int)f->F->missing().size() : -1; }

int i3d_missing_box( i3d_file *f , int m , int *ndims , int64_t lo[16] , int64_t hi[16] ){
  GUARD( f , {
    OUT( ndims , "ndims" );  OUT( lo , "lo" );  OUT( hi , "hi" );
    auto M = f->F->missing();
    if( m < 0 || m >= (int)M.size() ) throw i3d::Error( "badIndex" , "no such missing block" );
    auto &b = M[(size_t)m]->box;
    *ndims = (int)b.size();
    for( size_t d = 0 ; d < b.size() && d < 16 ; d++ ){ lo[d] = b[d].lo; hi[d] = b[d].hi; }
  } );
}

int i3d_thumbnail_shape( i3d_file *f , int *ndims , int64_t dims[16] ){
  GUARD( f , {
    OUT( ndims , "ndims" );  OUT( dims , "dims" );
    *ndims = 0;
    if( !f->F->has_thumbnail() ) return 0;
    auto d = f->F->thumbnail_descriptor();
    if( d.shape.size() > 16 ) throw i3d::Error( "badDescriptor" , "more than 16 dimensions" );
    *ndims = (int)d.shape.size();  for( size_t q = 0 ; q < d.shape.size() ; q++ ) dims[q] = d.shape[q];
  } );
}

int i3d_thumbnail_read( i3d_file *f , void *out , size_t nbytes ){
  GUARD( f , {
    OUT( out , "out" );
    auto b = f->F->read_thumbnail();
    if( b.size() != nbytes ) throw i3d::Error( "badBuffer" , "the thumbnail has " + std::to_string( b.size() ) + " bytes, the buffer " + std::to_string( nbytes ) );
    std::memcpy( out , b.data() , nbytes );
  } );
}

// ---- los info.* (SPEC 7)
static const i3d::Info *info_( i3d_file *f , int i ){
  if( !f ) return nullptr;
  auto &I = f->F->infos();
  return ( i >= 0 && i < (int)I.size() ) ? &I[(size_t)i] : nullptr;
}
int i3d_info_count( i3d_file *f ){ return f ? (int)f->F->infos().size() : -1; }
const char *i3d_info_key( i3d_file *f , int i ){ auto p = info_( f , i ); return p ? p->name.c_str() : ""; }
const char *i3d_info_type( i3d_file *f , int i ){
  auto p = info_( f , i );
  if( !p ) return "";
  switch( p->kind ){
    case 'n': return "numbers";
    case 't': return "text";
    case 'e': f->err = p->err;  f->err_id = p->err_id;  return "error";
    default : return "other";
  }
}
int64_t i3d_info_length( i3d_file *f , int i ){
  auto p = info_( f , i );
  if( !p ) return -1;
  return p->kind == 'n' ? (int64_t)p->numbers.size() : p->kind == 'e' ? 0 : (int64_t)p->text.size();
}
int i3d_info_numbers( i3d_file *f , int i , double *out , int64_t n ){
  GUARD( f , {
    auto p = info_( f , i );
    if( !p ) throw i3d::Error( "badIndex" , "no info " + std::to_string( i ) );
    if( p->kind != 'n' ) throw i3d::Error( "badType" , "info." + p->name + " is not numbers" );
    if( !out || n != (int64_t)p->numbers.size() ) throw i3d::Error( "badBuffer" , "info." + p->name + " has " + std::to_string( p->numbers.size() ) + " numbers, the buffer " + std::to_string( n ) );
    std::copy( p->numbers.begin() , p->numbers.end() , out );
  } );
}
const char *i3d_info_text( i3d_file *f , int i , int64_t j ){
  auto p = info_( f , i );
  return ( p && j >= 0 && j < (int64_t)p->text.size() ) ? p->text[(size_t)j].c_str() : "";
}

int i3d_entry_count( i3d_file *f ){ return f ? (int)f->F->entries().size() : -1; }

int i3d_entry( i3d_file *f , int e , const char **key , const char **subs , const char **value ){
  GUARD( f , {
    OUT( key , "key" );  OUT( subs , "subs" );  OUT( value , "value" );
    auto &E = f->F->entries();
    if( e < 0 || e >= (int)E.size() ) throw i3d::Error( "badIndex" , "no such entry" );
    *key = E[(size_t)e].key.c_str();  *subs = E[(size_t)e].subs.c_str();  *value = E[(size_t)e].value.c_str();
  } );
}

static const i3d::Entry *entry_( i3d_file *f , int e ){
  if( !f ) return nullptr;
  auto &E = f->F->entries();
  return ( e >= 0 && e < (int)E.size() ) ? &E[(size_t)e] : nullptr;
}
const char *i3d_entry_key( i3d_file *f , int e ){ auto p = entry_( f , e ); return p ? p->key.c_str() : ""; }
const char *i3d_entry_subs( i3d_file *f , int e ){ auto p = entry_( f , e ); return p ? p->subs.c_str() : ""; }
const char *i3d_entry_value( i3d_file *f , int e ){ auto p = entry_( f , e ); return p ? p->value.c_str() : ""; }

const char *i3d_header( i3d_file *f ){ return f ? f->F->header().c_str() : ""; }
int64_t i3d_binary_start( i3d_file *f ){ return f ? f->F->binary_start() : -1; }
int i3d_is_hidden( i3d_file *f ){ return f ? ( f->F->hidden() ? 1 : 0 ) : -1; }
const char *i3d_hidden_text( i3d_file *f ){ return f ? f->F->hidden_text().c_str() : ""; }
int i3d_allow_any_path( i3d_file *f , int allow ){ GUARD( f , { f->F->allow_any_path( allow != 0 ); } ); }
int i3d_header_crc( i3d_file *f ){ return f ? f->F->header_crc() : -2; }                       // FM115
const char *i3d_header_crc_message( i3d_file *f ){ return f ? f->F->header_crc_message().c_str() : ""; }

// ---- el escritor
i3d_writer *i3d_new( void ){ try { return new i3d_writer; } catch( ... ){ return nullptr; } }
void i3d_free( i3d_writer *w ){ delete w; }
const char *i3d_wlast_error( const i3d_writer *w ){ return w ? w->err.c_str() : "NULL writer"; }
const char *i3d_wlast_error_id( const i3d_writer *w ){ return w ? w->err_id.c_str() : "badInput"; }

int i3d_anonymize( const char *src , const char *dst , const char *profile ){
  if( !dst ){ g_err = "i3d_anonymize: NULL dst";  g_err_id = "badInput";  return -1; }
  return anon_( src , dst , profile );
}
int i3d_anonymize_preview( const char *src , const char *profile ){ return anon_( src , nullptr , profile ); }
const char *i3d_anonymize_report( void ){ return g_report.c_str(); }

int i3d_edit( const char *src , const char *dst , const char *script ){
  if( !dst ){ g_err = "i3d_edit: NULL dst";  g_err_id = "badInput";  return -1; }
  return edit_( src , dst , script );
}
int i3d_edit_preview( const char *src , const char *script ){ return edit_( src , nullptr , script ); }
const char *i3d_edit_report( void ){ return g_ereport.c_str(); }
const char *i3d_quote( const char *text ){
  static thread_local std::string s;
  s = i3d::detail::quote_info( text ? text : "" );          // con cada '$' como '$$' (FM119)
  return s.c_str();
}

} // extern "C"

// fuera del extern "C": con /EHsc una funcion extern "C" se supone que no lanza
static std::string s_( const char *p ){ return p ? std::string( p ) : std::string(); }
static std::vector<int64_t> dims_( int nd , const int64_t *d ){
  if( nd < 1 || nd > 16 || !d ) throw i3d::Error( "badInput" , "1 to 16 dimensions" );
  return std::vector<int64_t>( d , d + nd );
}
static std::vector<std::string> strs_( int64_t n , const char **v , const char *what ){
  if( n < 0 || ( n > 0 && !v ) ) throw i3d::Error( "badInput" , std::string( "NULL " ) + what );
  std::vector<std::string> s;
  for( int64_t i = 0 ; i < n ; i++ ){ if( !v[i] ) throw i3d::Error( "badInput" , std::string( "a NULL in " ) + what );  s.push_back( v[i] ); }
  return s;
}
static i3d::Type type_( const char *t ){
  i3d::Type T = i3d::type_from_name( s_( t ) );
  if( T == i3d::Type::none ) throw i3d::Error( "badData" , "data of class " + s_( t ) + " is not supported." );
  return T;
}

extern "C" {

int i3d_set_data( i3d_writer *w , const void *data , const char *type , int ndims , const int64_t *dims ){
  GUARD( w , { w->W.set_data( data , type_( type ) , dims_( ndims , dims ) ); } );
}
}
static int set_grid_( i3d_writer *w , char axis , const double *values , int64_t n ){
  GUARD( w , { if( n < 0 ) throw i3d::Error( "badInput" , "n < 0" );  w->W.set_grid( axis , values , (size_t)n ); } );
}
extern "C" {
int i3d_set_Xgrid( i3d_writer *w , const double *values , int64_t n ){ return set_grid_( w , 'X' , values , n ); }
int i3d_set_Ygrid( i3d_writer *w , const double *values , int64_t n ){ return set_grid_( w , 'Y' , values , n ); }
int i3d_set_Zgrid( i3d_writer *w , const double *values , int64_t n ){ return set_grid_( w , 'Z' , values , n ); }
int i3d_set_Tgrid( i3d_writer *w , const double *values , int64_t n ){ return set_grid_( w , 'T' , values , n ); }
int i3d_set_transform( i3d_writer *w , const double rows16[16] ){ GUARD( w , { w->W.set_transform( rows16 ); } ); }
int i3d_set_registration_target( i3d_writer *w , const char *target ){   // DF104
  GUARD( w , { if( !target ) throw i3d::Error( "badInput" , "NULL target" );  w->W.set_registration_target( target ); } );
}
int i3d_set_registration_transformation( i3d_writer *w , const double rows16[16] ){ GUARD( w , { w->W.set_registration_transformation( rows16 ); } ); }   // DF104
int i3d_add_info_text( i3d_writer *w , const char *key , const char *value , int visible , const char *comment ){
  GUARD( w , { if( !value ) throw i3d::Error( "badInput" , "NULL value" );  w->W.add_info_text( s_( key ) , value , visible , s_( comment ) ); } );
}
int i3d_add_info_template( i3d_writer *w , const char *key , const char *value , int visible , const char *comment ){   // DF120
  GUARD( w , { if( !value ) throw i3d::Error( "badInput" , "NULL value" );  w->W.add_info_template( s_( key ) , value , visible , s_( comment ) ); } );
}
int i3d_add_info_json( i3d_writer *w , const char *key , const char *json , int visible , const char *comment ){
  GUARD( w , { if( !json ) throw i3d::Error( "badInput" , "NULL json" );  w->W.add_info_json( s_( key ) , json , visible , s_( comment ) ); } );
}
int i3d_add_info_numbers( i3d_writer *w , const char *key , const double *values , int64_t n , int visible , const char *comment ){
  GUARD( w , { if( n < 0 ) throw i3d::Error( "badInput" , "n < 0" );  w->W.add_info_numbers( s_( key ) , values , (size_t)n , visible , s_( comment ) ); } );
}
int i3d_add_info_integers( i3d_writer *w , const char *key , const double *values , int64_t n , int visible , const char *comment ){   // MI122
  GUARD( w , { if( n < 0 ) throw i3d::Error( "badInput" , "n < 0" );  w->W.add_info_numbers( s_( key ) , values , (size_t)n , visible , s_( comment ) , true ); } );
}
int i3d_add_info_rows_text( i3d_writer *w , const char *key , int64_t n , const char **values , const char **comments , int visible ){
  GUARD( w , {
    auto v = strs_( n , values , "values" );
    if( comments ){ auto c = strs_( n , comments , "comments" );  w->W.add_info_rows_text( s_( key ) , v , &c , visible ); }
    else w->W.add_info_rows_text( s_( key ) , v , nullptr , visible );
  } );
}
int i3d_add_info_rows_template( i3d_writer *w , const char *key , int64_t n , const char **values , const char **comments , int visible ){   // DF120
  GUARD( w , {
    auto v = strs_( n , values , "values" );
    if( comments ){ auto c = strs_( n , comments , "comments" );  w->W.add_info_rows_template( s_( key ) , v , &c , visible ); }
    else w->W.add_info_rows_template( s_( key ) , v , nullptr , visible );
  } );
}
int i3d_add_info_rows_numbers( i3d_writer *w , const char *key , int64_t n , const double *values , const char **comments , int visible ){
  GUARD( w , {
    if( n < 0 ) throw i3d::Error( "badInput" , "n < 0" );
    if( comments ){ auto c = strs_( n , comments , "comments" );  w->W.add_info_rows_numbers( s_( key ) , values , (size_t)n , &c , visible ); }
    else w->W.add_info_rows_numbers( s_( key ) , values , (size_t)n , nullptr , visible );
  } );
}
int i3d_add_info_rows_integers( i3d_writer *w , const char *key , int64_t n , const double *values , const char **comments , int visible ){   // MI122
  GUARD( w , {
    if( n < 0 ) throw i3d::Error( "badInput" , "n < 0" );
    if( comments ){ auto c = strs_( n , comments , "comments" );  w->W.add_info_rows_numbers( s_( key ) , values , (size_t)n , &c , visible , true ); }
    else w->W.add_info_rows_numbers( s_( key ) , values , (size_t)n , nullptr , visible , true );
  } );
}
int i3d_add_comment( i3d_writer *w , const char *text ){ GUARD( w , { w->W.add_comment( s_( text ) ); } ); }
int i3d_set_thumbnail( i3d_writer *w , const void *data , const char *type , int ndims , const int64_t *dims ){
  GUARD( w , { w->W.set_thumbnail( data , i3d::type_from_name( s_( type ) ) , s_( type ) , dims_( ndims , dims ) ); } );
}
int i3d_set_plane_ref( i3d_writer *w , int64_t k , int64_t t , const char *path ){ GUARD( w , { w->W.set_plane_ref( k , t , s_( path ) ); } ); }
int i3d_set_option( i3d_writer *w , const char *name , const char *value ){ GUARD( w , { w->W.set_option( s_( name ) , s_( value ) ); } ); }
int i3d_set_variable( i3d_writer *w , const char *name , const char *value ){ GUARD( w , { w->W.set_variable( s_( name ) , s_( value ) ); } ); }
int i3d_write( i3d_writer *w , const char *path ){
  GUARD( w , { if( !path ) throw i3d::Error( "badInput" , "NULL path" );  w->W.write( path ); } );
}

const char *i3d_num2str( double x ){
  static thread_local std::string s;
  s = i3d::num2str( x );
  return s.c_str();
}

int i3d_rewrite( const char *src , const char *dst , int hidden ){
  if( !src || !dst ){ g_err = "i3d_rewrite: NULL path";  g_err_id = "badInput";  return -1; }
  try { i3d::rewrite( src , dst , hidden != 0 );  return 0; }
  catch( const i3d::Error &e ){ g_err = e.what(); g_err_id = e.id; return 1; }
  catch( const std::exception &e ){ g_err = e.what(); g_err_id = "internal"; return 2; }
}

} // extern "C"
