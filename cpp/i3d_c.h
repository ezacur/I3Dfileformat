/* i3d_c.h -- API en C del lector .i3d. Es la frontera ESTABLE: Python (ctypes),
 * Node (N-API) y el WebAssembly hablan con esto, no con las clases de C++.
 *
 * Reglas de la frontera:
 *   - ninguna excepcion la cruza: cada funcion devuelve 0 si va bien y un
 *     codigo != 0 si no; el mensaje se pide con i3d_last_error();
 *   - la memoria de los DATOS la pone quien llama (i3d_read_data escribe en
 *     un buffer suyo); lo que devuelve la libreria por puntero (rejillas,
 *     cadenas) vive mientras el handle este abierto;
 *   - el fichero abierto es un handle opaco: i3d_open / i3d_close;
 *   - toda ruta es UTF-8 (tambien en Windows).
 *
 *   i3d_file *f = i3d_open( "serie.i3d" );
 *   if( !f ) { puts( i3d_last_error( NULL ) ); ... }
 *   const double *X; size_t n;  i3d_grid( f , 'X' , &X , &n );
 *   int nd; int64_t dims[16];   i3d_data_shape( f , &nd , dims );
 *   i3d_read_data( f , buf , nbytes );
 *   i3d_close( f );
 */
#ifndef I3D_C_H
#define I3D_C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(I3D_BUILD_DLL)
#  define I3D_API __declspec(dllexport)
#elif defined(_WIN32) && defined(I3D_USE_DLL)
#  define I3D_API __declspec(dllimport)
#else
#  define I3D_API
#endif

typedef struct i3d_file i3d_file;

/* abre y valida la cabecera; NULL si falla (mensaje en i3d_last_error(NULL)).
 * Un path NULL, o un nombre/valor NULL, es el error "badInput", no un crash */
I3D_API i3d_file   *i3d_open( const char *path );
/* lo mismo, con n variables que MANDAN sobre las $NOMBRE$ del fichero (sin los
 * '$'): asi los .dcm referenciados se pueden mover sin editar el .i3d */
I3D_API i3d_file   *i3d_open_vars( const char *path , int n , const char **names , const char **values );
I3D_API void        i3d_close( i3d_file *f );

/* el ultimo error: de ese handle, o con NULL el del ultimo i3d_open fallido.
 * i3d_last_error_id da el identificador corto ("coverage", "badGrid", ...) */
I3D_API const char *i3d_last_error( const i3d_file *f );
I3D_API const char *i3d_last_error_id( const i3d_file *f );

/* rejillas 'X' 'Y' 'Z' 'T' y la transformacion 4x4 POR FILAS */
I3D_API int i3d_grid( i3d_file *f , char axis , const double **values , size_t *n );
/* lo mismo, copiando en un buffer de quien llama (para las FFI sin punteros a
 * punteros, como calllib de MATLAB), una por eje como i3d_set_Xgrid:
 * la longitud (-1 si f es NULL) y la copia en out[n] (n debe ser la longitud) */
I3D_API int64_t i3d_Xgrid_length( i3d_file *f );
I3D_API int64_t i3d_Ygrid_length( i3d_file *f );
I3D_API int64_t i3d_Zgrid_length( i3d_file *f );
I3D_API int64_t i3d_Tgrid_length( i3d_file *f );
I3D_API int     i3d_Xgrid_copy( i3d_file *f , double *out , int64_t n );
I3D_API int     i3d_Ygrid_copy( i3d_file *f , double *out , int64_t n );
I3D_API int     i3d_Zgrid_copy( i3d_file *f , double *out , int64_t n );
I3D_API int     i3d_Tgrid_copy( i3d_file *f , double *out , int64_t n );
I3D_API int i3d_transform( i3d_file *f , double out16[16] );
/* (2026-12-01, la auditoria DF104) el corregistro (SPEC 3.3), opcional: i3d_registration_has da
 * 1 si el fichero lleva registration.target, 2 si registration.transformation, 3 las dos, 0
 * ninguna (-2 f NULL); i3d_registration_target el texto ("" sin el);
 * i3d_registration_transformation la 4x4 POR FILAS (la identidad sin ella). El lector no
 * la aplica: mundo_target = Reg_mi3d * Reg_i3d * transform * [x;y;z;1] */
I3D_API int         i3d_registration_has( i3d_file *f );
I3D_API const char *i3d_registration_target( i3d_file *f );
I3D_API int         i3d_registration_transformation( i3d_file *f , double out16[16] );

/* data: forma (i j k t c...), tipo ("int16", ...), bytes, y la lectura */
I3D_API int         i3d_data_shape( i3d_file *f , int *ndims , int64_t dims[16] );
I3D_API const char *i3d_data_type( i3d_file *f );
I3D_API size_t      i3d_data_bytes( i3d_file *f );
I3D_API int         i3d_read_data( i3d_file *f , void *out , size_t nbytes );
/* el PRIMER INSTANTE, data(:,:,:,1,c...): la forma de data con t = 1. Solo se
 * leen los bloques que lo cortan (el escritor lo deja en los suyos) */
I3D_API size_t      i3d_first_frame_bytes( i3d_file *f );
I3D_API int         i3d_read_first_frame( i3d_file *f , void *out , size_t nbytes );

/* bloques <missing>: cuantos, y la caja del m-esimo (0-based, hi exclusivo) */
I3D_API int i3d_missing_count( i3d_file *f );
I3D_API int i3d_missing_box( i3d_file *f , int m , int *ndims , int64_t lo[16] , int64_t hi[16] );

/* el thumbnail (SPEC 7), uint8: su forma ({filas cols}, {filas cols 1 frames}
 * gris o {filas cols 3 frames} RGB; ndims 0 si el fichero no tiene) y sus bytes
 * (orden columna, como los guardo MATLAB) */
I3D_API int         i3d_thumbnail_shape( i3d_file *f , int *ndims , int64_t dims[16] );
I3D_API int         i3d_thumbnail_read( i3d_file *f , void *out , size_t nbytes );

/* los info.* (SPEC 7), interpretados, en el orden del fichero (visibles y
 * ocultos); i de 0 a i3d_info_count-1:
 *   key     la clave sin 'info.': "SeriesDescription", "planes.Filename" ("" si no existe)
 *   type    "numbers"  una lista de numeros: i3d_info_numbers
 *           "text"     una lista de textos: i3d_info_text( f , i , j ), j = 0..length-1,
 *                      sin los escapes \" y \\, con las $VARIABLES$ sustituidas (las
 *                      del fichero, o las de i3d_open_vars), como en las rutas
 *           "other"    ni lo uno ni lo otro: i3d_info_text( f , i , 0 ), el valor crudo
 *           "error"    un texto que cita una variable que no existe o un $ sin
 *                      pareja (un $ literal es $$): el porque en i3d_last_error
 *           ""         i no existe
 *   length  cuantos numeros o textos (1 en "other"; -1 si i no existe) */
I3D_API int         i3d_info_count( i3d_file *f );
I3D_API const char *i3d_info_key( i3d_file *f , int i );
I3D_API const char *i3d_info_type( i3d_file *f , int i );
I3D_API int64_t     i3d_info_length( i3d_file *f , int i );
I3D_API int         i3d_info_numbers( i3d_file *f , int i , double *out , int64_t n );   /* n = length */
I3D_API const char *i3d_info_text( i3d_file *f , int i , int64_t j );                  /* "" si no hay */

/* todas las entradas de la cabecera, crudas: clave, subindices y valor */
I3D_API int         i3d_entry_count( i3d_file *f );
I3D_API int         i3d_entry( i3d_file *f , int e , const char **key , const char **subs , const char **value );
/* lo mismo, una cadena cada vez ("" si e no existe) */
I3D_API const char *i3d_entry_key( i3d_file *f , int e );
I3D_API const char *i3d_entry_subs( i3d_file *f , int e );
I3D_API const char *i3d_entry_value( i3d_file *f , int e );
/* la cabecera en claro, tambien de un I3Db, TAL CUAL: una parte <hidden> (SPEC
 * 1.2) sigue oculta en ella -- es el volcado --. i3d_entry si da sus entradas */
I3D_API const char *i3d_header( i3d_file *f );
I3D_API int         i3d_is_hidden( i3d_file *f );   /* 1 si el fichero es la variante I3Db */
/* la parte <hidden> de la cabecera (SPEC 1.2) TAL CUAL, con sus comentarios, en LF;
 * "" si no la hay. Lo que i3d_header no ensena */
I3D_API const char *i3d_hidden_text( i3d_file *f );
/* (2026-11-30, la auditoria FM118 / DF127) por defecto un <dicom "ruta"> se lee solo si la
 * ruta es "$DICOMDIR$/..." y cae dentro de $DICOMDIR$ (sin '..', sin ':', y un $DICOMDIR$
 * del FICHERO que no sea de red ni un dispositivo): si no, outsidePath. allow 1 quita la
 * regla para este fichero (uno propio, de confianza); 0 la vuelve a poner */
I3D_API int         i3d_allow_any_path( i3d_file *f , int allow );
/* (2026-11-30, la auditoria FM115) la suma de comprobacion de la cabecera en texto,
 * 'headercrc' (SPEC 2): 1 cuadra, 0 el fichero no la lleva, -1 NO cuadra (o esta mal
 * escrita): el fichero se lee igual, pero algo cambio la cabecera despues de escribirla;
 * i3d_header_crc_message dice que y que hacer ("" si cuadra o no la lleva). -2 si f es NULL */
I3D_API int         i3d_header_crc( i3d_file *f );
I3D_API const char *i3d_header_crc_message( i3d_file *f );

/* donde empieza el binario, desde el inicio del fichero (o de la ventana) */
I3D_API int64_t     i3d_binary_start( i3d_file *f );
/* los bytes [offset, offset+length) de path, leidos como un .i3d entero: un
 * miembro de un .mi3d (su rango lo da mi3d_range de mi3d.dll). Las rutas
 * relativas, desde la carpeta de path */
I3D_API i3d_file   *i3d_open_window( const char *path , int64_t offset , int64_t length ,
                                     int n , const char **names , const char **values );

/* ---- el ESCRITOR (SPEC 9: la forma canonica) -------------------------------
 *
 *   i3d_writer *w = i3d_new();
 *   int64_t dims[4] = { 256 , 256 , 12 , 30 };
 *   i3d_set_data( w , p , "int16" , 4 , dims );         COPIA los datos
 *   i3d_set_Xgrid( w , x , 256 );  ...  (Y, Z, T)       sin darla: 0 : 1 : n-1
 *   i3d_add_info_text( w , "SeriesDescription" , "cine" , 1 , NULL );   1: a la vista
 *   if( i3d_write( w , "serie.i3d" ) ) puts( i3d_wlast_error( w ) );
 *   i3d_free( w );
 *
 * Cada funcion devuelve 0 si va bien; si no, el mensaje en i3d_wlast_error(w).
 * El encoding, el reparto en bloques, los crc, la parte <hidden> y la
 * disposicion no se eligen: los decide i3d_write (SPEC 9). Todo texto, UTF-8 y
 * sin caracteres de control. Las opciones (i3d_set_option, todas como texto):
 *   Blocks         auto (default) | volume | t
 *   MaxBlockBytes  el mayor bloque, sin comprimir (default 2^31-9)
 *   Hidden         1: la cabecera comprimida y ofuscada (I3Db, SPEC 1.1)
 *   Lazy           1: un bloque por plano y $DICOMDIR$ aunque ningun plano sea una
 *                  referencia (con alguna i3d_set_plane_ref ya lo es)
 *   Verify         1 (default): cada referencia de i3d_set_plane_ref se LEE y tiene
 *                  que dar exactamente su plano de data; si no, se materializa */
typedef struct i3d_writer i3d_writer;
I3D_API i3d_writer *i3d_new( void );
I3D_API void        i3d_free( i3d_writer *w );
I3D_API const char *i3d_wlast_error( const i3d_writer *w );
I3D_API const char *i3d_wlast_error_id( const i3d_writer *w );
/* data: i j k t c..., en orden columna; type "int8" .. "uint64", "single", "double" */
I3D_API int i3d_set_data( i3d_writer *w , const void *data , const char *type , int ndims , const int64_t *dims );
/* las rejillas, una funcion por eje; sin darla: 0 : 1 : n-1 */
I3D_API int i3d_set_Xgrid( i3d_writer *w , const double *values , int64_t n );
I3D_API int i3d_set_Ygrid( i3d_writer *w , const double *values , int64_t n );
I3D_API int i3d_set_Zgrid( i3d_writer *w , const double *values , int64_t n );
I3D_API int i3d_set_Tgrid( i3d_writer *w , const double *values , int64_t n );
I3D_API int i3d_set_transform( i3d_writer *w , const double rows16[16] );    /* 4x4 POR FILAS */
/* el corregistro (DF104, SPEC 3.3), opcional: el texto de a que se corregistra, y la afin 4x4
 * POR FILAS (12 numeros finitos y la fila 4 = 0 0 0 1; si no, badTransform). Sin darlas, no se
 * escriben */
I3D_API int i3d_set_registration_target( i3d_writer *w , const char *target );
I3D_API int i3d_set_registration_transformation( i3d_writer *w , const double rows16[16] );
/* info.KEY (sin el 'info.'), con un comentario al final de la linea (NULL ninguno).
 * visible: 1 (true), a la vista, en el texto legible
 * de la cabecera; 0 (false), en la parte oculta (el bloque <hidden>, comprimido y
 * ofuscado: el lector la devuelve igual, un editor no la ve). Lo que hace falta
 * para leer data (rejillas, transform, ..., thumbnail) va siempre a la vista, y
 * las variables ($DICOMDIR$...) siempre a la parte oculta */
I3D_API int i3d_add_info_text( i3d_writer *w , const char *key , const char *value , int visible , const char *comment );
/* (2026-12-01, la auditoria DF120) los textos de info.* sustituyen $VARIABLES$ al leerse
 * (SPEC 2): i3d_add_info_text y i3d_add_info_rows_text escriben el texto TAL CUAL lo dan,
 * doblando ellas cada '$' ('US$ 5' se lee 'US$ 5'; antes lo tenia que doblar quien llamaba).
 * i3d_add_info_template y i3d_add_info_rows_template son para un texto CON variables
 * ("$DICOMDIR$/a.dcm"): se escribe sin tocar, y cada '$' tiene que ser '$$' (un $ literal) o
 * abrir un $NOMBRE$ cerrado (letras, digitos y _); si no, badInput.
 * Los numeros: nan, inf y -inf se escriben ('nan', 'inf', '-inf') y se leen como NaN / Inf */
I3D_API int i3d_add_info_template( i3d_writer *w , const char *key , const char *value , int visible , const char *comment );
I3D_API int i3d_add_info_numbers( i3d_writer *w , const char *key , const double *values , int64_t n , int visible , const char *comment );
/* (2026-11-30, la auditoria MI122) lo mismo para un atributo ENTERO (los VR IS, US, SS, UL,
 * SL...: SeriesNumber, Rows): sin '.0', 'SeriesNumber = 7'. Si alguno no es entero (o
 * |v| > 2^53), toda la lista se escribe como reales, con '.0' (no se pierde nada).
 * i3d_add_info_numbers escribe REALES (DS, FL, FD y lo que no tiene VR): siempre con '.0' */
I3D_API int i3d_add_info_integers( i3d_writer *w , const char *key , const double *values , int64_t n , int visible , const char *comment );
/* info.KEY = {...} o [...]: un valor JSON (RFC 8259) escrito TAL CUAL, sin comillas
 * ni escapes (SPEC 7.1): en UNA linea, sin blancos alrededor, y un objeto o un
 * array; si no, badInput. El lector lo devuelve como "other" (el valor crudo) */
I3D_API int i3d_add_info_json( i3d_writer *w , const char *key , const char *json , int visible , const char *comment );
/* una lista con UN VALOR POR FILA y un comentario por fila ("" ninguno: la fila
 * sale sin '#'; todos "" para una lista sin comentarios). comments NULL y
 * n = nk*nt: una fila por PLANO (k la mas rapida) y el comentario lo pone el
 * escritor (el bloque de data de ese plano). rows_numbers: REALES, siempre con '.0'
 * ('40.0'); rows_integers: ENTEROS sin '.0' ('7'), y si alguno no lo es (o |v| > 2^53),
 * toda la lista como reales (2026-11-30, la auditoria MI122: lo decide el VR del atributo,
 * como en i3d_add_info_integers; antes rows_numbers escribia sin '.0' si todos eran
 * enteros). Seis argumentos como mucho: calllib sin thunk no admite mas (cpp\matlab_proto.m) */
I3D_API int i3d_add_info_rows_text( i3d_writer *w , const char *key , int64_t n , const char **values , const char **comments , int visible );
I3D_API int i3d_add_info_rows_template( i3d_writer *w , const char *key , int64_t n , const char **values , const char **comments , int visible );   /* DF120 */
I3D_API int i3d_add_info_rows_numbers( i3d_writer *w , const char *key , int64_t n , const double *values , const char **comments , int visible );
I3D_API int i3d_add_info_rows_integers( i3d_writer *w , const char *key , int64_t n , const double *values , const char **comments , int visible );
/* un comentario EN EL SITIO donde se pide (la cabecera sale en el orden canonico,
 * no en el de las llamadas):
 *   "texto"     una linea '# texto' ENCIMA de lo SIGUIENTE que se de (rejilla,
 *               transform, data, thumbnail, info.*); si no se da nada
 *               mas, al final de la cabecera
 *   "\btexto"   con un BACKSPACE delante (sprintf('\b...') en MATLAB): '  # texto'
 *               al FINAL de la linea de lo ULTIMO que se dio (de una entrada de
 *               varias lineas, la primera). Si no se dio nada todavia, al final
 *               de la PRIMERA linea: 'I3D  # texto' (sin ninguno, 'I3D' sola) */
I3D_API int i3d_add_comment( i3d_writer *w , const char *text );
/* thumbnail: uint8 gris {filas cols} o {filas cols 1 frames}, o RGB {filas cols
 * 3 frames} (canal en la dim 3), como UNA imagen PNG gris o RGB de 8 bits (los
 * frames uno al lado de otro). type, el nombre de la clase ("uint8"):
 * otra cosa es un error. Uno solo: darlo otra vez lo reemplaza */
I3D_API int i3d_set_thumbnail( i3d_writer *w , const void *data , const char *type , int ndims , const int64_t *dims );
/* 'Lazy': el plano (k,t), 1-based, es una referencia a un .dcm sin perdida de
 * un componente (ruta absoluta). path "" o NULL: el plano no tiene fichero --
 * <missing> si data es entera y el plano es de ceros; si no, se materializa */
I3D_API int i3d_set_plane_ref( i3d_writer *w , int64_t k , int64_t t , const char *path );
I3D_API int i3d_set_option( i3d_writer *w , const char *name , const char *value );
/* una variable $NAME$ = "value" (SPEC 2): name sin los $ ("DICOMDIR"), de letras,
 * digitos y _. Va a la parte oculta. La citan las rutas de los <dicom> y, como
 * texto, los info.* (info.planes.Filename = "$DICOMDIR$/x.dcm"; el lector solo la
 * sustituye en las rutas). Darla otra vez la reemplaza. Con Lazy, DICOMDIR es la
 * raiz de las referencias (sin darla: la raiz comun de los .dcm) */
I3D_API int i3d_set_variable( i3d_writer *w , const char *name , const char *value );
I3D_API int i3d_write( i3d_writer *w , const char *path );          /* todo o nada */

/* la cabecera de src en claro y su binario byte a byte, a dst: hidden 1, oculta
 * (I3Db, SPEC 1.1); 0, en texto. dst puede ser src. Error: i3d_last_error(NULL) */
I3D_API int i3d_rewrite( const char *src , const char *dst , int hidden );

/* la cabecera de src editada segun un PERFIL (su texto: una regla por linea,
 * "keep|visible|hidden|remove PATRON", ver cpp/i3d_edit.hpp), a dst (puede ser src):
 * cada info.* a la vista, a la parte oculta, o fuera; los datos, byte a byte. Todo
 * o nada, y el resultado se comprueba antes de sustituir a dst. Error:
 * i3d_last_error(NULL). _preview: lo mismo sin escribir nada. Lo que cambia, en
 * i3d_anonymize_report(): una linea por clave, "0<TAB>clave<TAB>de<TAB>a" con de / a
 * visible, hidden o removed (vive hasta la siguiente llamada en el mismo hilo) */
I3D_API int         i3d_anonymize( const char *src , const char *dst , const char *profile );
I3D_API int         i3d_anonymize_preview( const char *src , const char *profile );
I3D_API const char *i3d_anonymize_report( void );

/* la cabecera de src editada segun un GUION (cpp/i3d_edit.hpp), a dst (puede ser
 * src), todo o nada y comprobado. Una orden por linea, sobre claves EXACTAS:
 *   set KEY = VALOR       el valor como en la cabecera: "texto", numeros, o JSON {...}/[...];
 *                         cambia una clave que existe, o la anade (a la vista)
 *   visible KEY | hidden KEY | remove KEY
 * Error: i3d_last_error(NULL) (badScript, con la linea). _preview: sin escribir.
 * i3d_edit_report(): "0<TAB>clave<TAB>de<TAB>a<TAB>value" por clave que cambia; de
 * y a: visible, hidden, removed o new; value: "value" si su valor cambia, si no "" */
I3D_API int         i3d_edit( const char *src , const char *dst , const char *script );
I3D_API int         i3d_edit_preview( const char *src , const char *script );
I3D_API const char *i3d_edit_report( void );
/* un texto como lo escribe la cabecera: "...", con \" y \\ (para un 'set'). Vive
 * hasta la siguiente llamada en el mismo hilo */
I3D_API const char *i3d_quote( const char *text );

/* un double como lo escribe la cabecera: la forma mas corta que vuelve EXACTA,
 * con ".0" si es entero (SPEC 2). La cadena vive hasta la siguiente llamada en
 * el mismo hilo */
I3D_API const char *i3d_num2str( double x );

#ifdef __cplusplus
}
#endif
#endif
