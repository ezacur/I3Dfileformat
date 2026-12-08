// i3d_edit.hpp -- editar la CABECERA de un .i3d / .mi3d sin tocar los datos:
// mover cada info.* a la vista o a la parte oculta (SPEC 1.2), o quitarlo. Los
// bloques del binario se copian byte a byte (sin decodificar ni recomprimir); solo
// cambian sus @a:b, que se corren lo que cambia el bloque <hidden>.
//
//   i3d::edit::Profile P = i3d::edit::Profile::parse( texto );
//   auto ch = i3d::edit::anonymize( "a.i3d" , "b.i3d" , P );        // .i3d -> .i3d
//   auto ch = i3d::mi3d::anonymize( "a.mi3d" , "b.mi3d" , P );      // mi3d.hpp
//   auto ch = i3d::edit::preview( File( "a.i3d" ) , P );            // lo que haria, sin escribir
//
// EL PERFIL: una regla por linea, ACCION PATRON; '#' empieza un comentario.
//
//   remove   PatientName          la clave exacta (sin 'info.')
//   hidden   *Date                comodines: * cualquier cosa, ? un caracter
//   hidden   /(Date|Time)$/       una expresion regular (ECMAScript), entre / /
//   visible  SeriesDescription
//   keep     *                    se queda donde esta
//   notes    remove               (.mi3d) las notas de la cabecera del contenedor: keep | remove
//
// Las acciones: keep, visible, hidden, remove. GANA LA PRIMERA regla que casa; si
// no casa ninguna, keep. Los patrones se comparan con la clave de un info.* SIN el
// 'info.' ("PatientName", "planes.Filename"), y distinguen mayusculas. Una
// variable se nombra con sus '$' ("$DICOMDIR$") y solo la casa un patron que
// empieza por '$': '*' no toca las variables. Una variable no puede ir a la vista
// (SPEC 9), y no se puede quitar mientras algo la use (un <dicom>, un texto).
// Nada mas se toca: rejillas, transform, data y thumbnail estan siempre a la vista.
#pragma once
#include "i3d.hpp"
#include <regex>

namespace i3d {
namespace edit {

enum class Act { keep , visible , hidden , remove };
const char *act_name( Act a );                       // "keep" "visible" "hidden" "remove"

struct Rule {
  Act act = Act::keep;
  std::string pattern;                               // tal cual en el perfil
  int kind = 0;                                      // 0 exacta, 1 comodines, 2 regex
  std::regex re;                                     // kind 1 y 2
  int line = 0;                                      // en el perfil, 1-based
};

struct Profile {
  std::vector<Rule> rules;
  bool notes = true;                                 // .mi3d: conservar las notas
  // errores: badProfile, con la linea
  static Profile parse( const std::string &text );
  // la primera regla que casa con la clave (sin 'info.'; una variable con sus $); nullptr ninguna
  const Rule *match( const std::string &key ) const;
  Act decide( const std::string &key ) const { const Rule *r = match( key );  return r ? r->act : Act::keep; }
};

// EL GUION DE EDICION (i3d_edit, mi3d_edit, MI3D Editor): una orden por linea,
// sobre claves EXACTAS (con o sin 'info.'; una variable con sus $); '#' al
// principio de la linea es un comentario.
//
//   set      SeriesDescription = "SA cine (revisada)"     el valor, como en la cabecera:
//   set      SliceThickness = 8.0                         textos "...", numeros, o un JSON
//   set      ReferringPhysicianName = {"vr":"PN"}         {...} / [...] (SPEC 7.1)
//   set      $DICOMDIR$ = "E:/estudios/x"                 una variable: un texto, en la parte oculta
//   visible  PatientID          hidden  StudyDate         remove  OtherPatientIDs
//
// set cambia el valor de una clave que existe (en su parte y su sitio) o la ANADE
// (a la vista; una variable, a la oculta); visible/hidden/remove la mueven o la
// quitan, como en un perfil. Una clave sale una vez como mucho en set y otra en
// las demas (set + remove de la misma: badScript)
struct Script {
  Profile moves;                                     // visible / hidden / remove, exactas
  std::map<std::string,std::string> sets;            // "info.KEY" o "$NAME$" -> el valor, tal cual se escribe
  static Script parse( const std::string &text );    // errores: badScript, con la linea
};

// lo que cambia de una clave: de donde a donde ('V' a la vista, 'H' oculta, '-'
// quitada, '+' no estaba); value: su valor cambia (set)
struct Change { std::string key;  char from = 'V' , to = 'V';  int member = 0;  bool value = false; };   // member: 0 un .i3d, n el miembro de un .mi3d

// el fichero nuevo, en trozos: la cabecera, el bloque <hidden> (o nada) y el resto
// del binario del original (un rango del fichero de F)
struct Plan {
  std::vector<uint8_t> head , hidden;
  detail::Chunk tail;
  // (2026-11-30, la auditoria FM111) un bloque <folded>/<hidden> viejo que cae DENTRO de tail
  // (no es el primero del binario): sus bytes [wipe_off, wipe_off + wipe_len), desde el
  // principio de tail, se escriben a cero; si no, el original quedaba entero en el fichero
  int64_t wipe_off = -1 , wipe_len = 0;
  std::vector<Change> changes;                       // solo las claves que cambian
  // (2026-11-30, la auditoria FM101) los textos de los info.* que dejan de estar a la vista
  // (a la parte oculta o fuera): el comentario de la primera linea que cite alguno se quita, y
  // mi3d::anonymize hace lo mismo con la etiqueta del miembro
  std::vector<std::string> unseen;
  bool first_comment_dropped = false;
};

// el plan para F (un .i3d, o un miembro de un .mi3d: su ventana del fichero);
// sets: ademas, los valores que cambian o se anaden (Script::sets)
Plan plan( const File &F , const Profile &P , const std::map<std::string,std::string> *sets = nullptr );
std::vector<Change> preview( const File &F , const Profile &P );
// src -> dst (dst puede ser src), todo o nada; el resultado se vuelve a abrir y se
// comprueba (que tenga lo mismo que src salvo las info.* que se quitan) antes de
// sustituir a dst
std::vector<Change> anonymize( const std::string &src , const std::string &dst , const Profile &P );
// lo mismo con un guion (Script): ademas de mover y quitar, cambia y anade valores.
// La comprobacion exige que cada clave de set tenga, releida, exactamente su valor
std::vector<Change> apply( const std::string &src , const std::string &dst , const Script &S );
std::vector<Change> apply_preview( const File &F , const Script &S );
// los Plan escritos a un fichero, comprobado contra F, y renombrado a dst
void commit( const File &F , const Plan &p , const std::string &dst , const std::map<std::string,std::string> *sets = nullptr );

} // namespace edit
} // namespace i3d
