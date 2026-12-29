// mi3d.hpp -- el contenedor .mi3d (SPEC 14): escribirlo y modificarlo. Leerlo
// es i3d::Container (i3d.hpp).
//
//   i3d::mi3d::write( "estudio.mi3d" , { "a.i3d" , "" , "c.i3d" } , nullptr , 0 , "" , false );
//   int n = i3d::mi3d::append( "estudio.mi3d" , { "d.i3d" } , nullptr , 0 , "" , false );
//   i3d::mi3d::remove( "estudio.mi3d" , { 3 } , "" );
//   i3d::mi3d::compact( "estudio.mi3d" , false , 0 , "" );
//
// Cada miembro es un .i3d de cualquier variante copiado BYTE A BYTE. Los
// miembros no tienen nombre, solo numero; un "" en files es un HUECO. tags: una
// etiqueta por fichero (nullptr: su nombre), solo para los comentarios. reserve:
// los bytes de la linea de reserva (0: 8192). comment: el de la primera linea
// ("": "<funcion> <fecha>, K stacks"). lazykeep: acepta un miembro Lazy con
// rutas relativas de otra carpeta.
#pragma once
#include "i3d.hpp"
#include "i3d_edit.hpp"

namespace i3d {
namespace mi3d {

// Lo que escribe un contenedor coge <f>.lock (SPEC 14.4) mientras dura: write, append, remove,
// compact, relabel, reseal, y anonymize, edit y reorder el de dst y el de src (2026-12-28,
// ZC101). Otro que lo tenga: se espera hasta 30 s, y si no, 'busy'

// uno nuevo (o encima del que haya), todo o nada
void write( const std::string &f , const std::vector<std::string> &files , const std::vector<std::string> *tags ,
            int64_t reserve , const std::string &comment , bool lazykeep );
// un miembro EN MEMORIA: los bytes de un .i3d entero (Writer::encode) y su
// etiqueta; bytes nullptr es un HUECO. note: su NOTA (SPEC 14.7), lineas separadas por LF
struct Stack { std::shared_ptr<const std::vector<uint8_t>> bytes;  std::string tag;  std::string note; };
// uno nuevo desde miembros en memoria, todo o nada: el mismo .mi3d que write()
// con esos mismos bytes en ficheros y las mismas etiquetas, sin pasar por disco
// nhead: el titulo del bloque de notas ("": "notes")
// reg: el corregistro del CONTENEDOR (SPEC 14.1, 3.3; 2026-12-01, la auditoria DF104), nullptr ninguno.
// Todo lo que reescribe la cabecera (append, remove, compact, anonymize, edit, reorder, relabel)
// conserva el que tenga
void write( const std::string &f , const std::vector<Stack> &stacks , int64_t reserve , const std::string &comment , bool lazykeep ,
            const std::string &nhead = "" , const Registration *reg = nullptr );
// al final, sin reescribir el fichero si la cabecera cabe en su reserva; si f no
// existe, lo crea. Devuelve el numero del primero que anade
int  append( const std::string &f , const std::vector<std::string> &files , const std::vector<std::string> *tags ,
             int64_t reserve , const std::string &comment , bool lazykeep );
// los miembros ns quedan como HUECOS; solo se reescribe la cabecera
void remove( const std::string &f , const std::vector<int> &ns , const std::string &comment );
// sin bytes sin referencia, el <hidden> el ultimo y una reserva nueva; renumber
// cierra los huecos
void compact( const std::string &f , bool renumber , int64_t reserve , const std::string &comment );
// cada miembro de src con su cabecera editada segun el perfil (i3d_edit.hpp), a dst
// (puede ser src), todo o nada: los mismos numeros, huecos, etiquetas y notas (sin
// ellas con 'notes remove'), y el resumen y su parte <hidden> rehechos. Cada miembro
// se comprueba como un .i3d. Lo que cambia, con el numero de su miembro
std::vector<edit::Change> anonymize( const std::string &src , const std::string &dst , const edit::Profile &P , const std::string &comment );
std::vector<edit::Change> anonymize_preview( const std::string &src , const edit::Profile &P );
// --- lo que necesita un editor (MI3D Editor), todo o nada ---
// el miembro n con su cabecera editada por el guion (i3d_edit.hpp: set, visible,
// hidden, remove), de src a dst (puede ser src); los demas miembros, sus numeros,
// etiquetas y notas, como estaban; el resumen rehecho. Lo que cambia, con n
std::vector<edit::Change> edit( const std::string &src , const std::string &dst , int n , const edit::Script &S , const std::string &comment );
std::vector<edit::Change> edit_preview( const std::string &src , int n , const edit::Script &S );
// los miembros en el orden de order (cada miembro presente UNA vez), numerados
// 1..K: como las paginas de un PDF. Los huecos desaparecen. Etiquetas y notas
// viajan con su miembro
void reorder( const std::string &src , const std::string &dst , const std::vector<int> &order , const std::string &comment );
// el miembro n a un .i3d, byte a byte (lo que hay entre sus @a:b), comprobado
void extract( const std::string &src , int n , const std::string &dst );
// la etiqueta y la nota del miembro n (nullptr: la que tenia), en el sitio
// (solo la cabecera, si cabe en su reserva)
void relabel( const std::string &f , int n , const std::string *tag , const std::string *note , const std::string &comment );
// la headercrc de la cabecera del contenedor rehecha EN SU SITIO, con la misma longitud (la
// reserva la absorbe), tal como esta escrita: para despues de editarla a mano (2026-11-30, la
// auditoria FM115; i3dtool reseal). Devuelve 1 si ya cuadraba (no se escribe nada), 0 si se
// rehizo. Los miembros no se tocan
int reseal( const std::string &f );

// las etiquetas: los comentarios de las lineas i3d(n), sin el [ dims ] del final
std::map<int,std::string> tags( const Container &C );
// las notas (SPEC 14.7): las lineas de cada miembro, y en head el titulo del bloque
std::map<int,std::vector<std::string>> notes( const Container &C , std::string &head );

} // namespace mi3d
} // namespace i3d
