# Vista previa de `.i3d` y `.mi3d` en el Explorador de Windows — propuesta

*7 nov 2026.*

**Estado.** Decidido: una DLL propia en este repo, empezando por las miniaturas.

- **Pieza 1 hecha:** `I3DShell.cpp`, con `build.bat`, `Install.cmd` / `Uninstall.cmd`, `test/ThumbTest.exe` y `test/fuzz_thumbs.py`.
- **Pieza 2 hecha:** `Preview.cpp`, probada con `test/PreviewTest.exe` y dentro de `prevhost.exe`. La parte oculta del `info.*` solo se ve con un clic expreso (decisión 3), y los identificadores no se ven nunca.
- Cómo se usan las dos: GUIDE 4.5c.
- Para leer del `IStream` sin cargar el fichero, el lector ganó `i3d::Source` (SPEC, cambios del 7 nov).
- **Pendiente:** la pieza 3 (columnas, decisión 4).

## Qué es

Tres piezas del shell de Windows, de menos a más trabajo. Cada una sirve sola:

| pieza | qué hace en el Explorador | interfaz COM | coste |
|---|---|---|---|
| **1. Miniaturas** | el icono de cada `.i3d` / `.mi3d` en vista *Iconos grandes* es su imagen | `IThumbnailProvider` | pequeño: **el fichero ya lleva su thumbnail** (PNG, SPEC 7); no hay que decodificar `data` |
| **2. Panel de vista previa** | Alt+P: el corte, con su barra de cortes y tiempo, ventana/nivel y la información | `IPreviewHandler` | medio |
| **3. Columnas** | *StudyDescription*, *Plane*, *Size* (I×J×K×T), *Stacks*… como columnas ordenables | `IPropertyStore` + `.propdesc` | medio; registrarlas pide administrador |

## Cómo propongo hacerlo

**Una DLL nativa (C++) propia, `I3DShell.dll`, en este repo (`preview/`), que compile DENTRO las mismas fuentes del lector (`cpp/i3d.cpp`, `cpp/mi3d.cpp`).** Sin .NET y sin depender de `i3d.dll` en el `PATH`.

- **Por qué nativa y no C# (aunque el explorador sea C#).** El Explorador carga estas DLL en sus procesos (`prevhost.exe` para la vista previa, un `dllhost.exe` para las miniaturas). Microsoft desaconseja código gestionado ahí: un runtime .NET por proceso del shell, arranques lentos y choques de versiones. explorer4dicoms ya lo hace en C++ y funciona.
- **Por qué las fuentes dentro y no `i3d.dll` al lado.** COM carga la DLL desde su ruta, pero una dependencia más (`i3d.dll`) es otra cosa que puede faltar o ser de otra versión. Compiladas dentro, la lógica del formato sigue siendo **una sola** (las mismas fuentes), como pide el diseño del repo.
- **Por qué no meterlo en `DicomShell.dll` de explorer4dicoms.** Daría gratis su panel (pestañas, pasos, ventana arrastrable, navegador), pero ata los dos repos y aquel está hecho para "un fichero DICOM dentro de una carpeta-serie". Mejor: una DLL propia que **copie el comportamiento** (mismos gestos de ratón y teclas) y, si algún día conviene, se junten.

### Pieza 1 — miniaturas

- `.i3d`: el thumbnail que lleva (su primer frame; gris o RGB), escalado al tamaño que pide Windows.
- `.mi3d`: un mosaico 2×2 de los thumbnails de sus primeros miembros (o del único), con el número de stacks en una esquina.
- Sin thumbnail (un fichero escrito sin él): el corte central del primer instante, con su ventana del 2.º al 98.º percentil, **solo si cabe en unos pocos MB**; si no, el icono genérico.
- Se leen la cabecera y el bloque del thumbnail, nada más: milisegundos por fichero.

### Pieza 2 — panel de vista previa

**`.i3d`:**

- El corte central del primer instante.
- Una barra de corte y otra de tiempo; ▶ reproduce un cine.
- Arrastrar con el botón derecho cambia la ventana/nivel (como en el explorador); doble clic la devuelve a la automática.
- Arriba, una línea: tamaño, tipo, plano (AX / COR / SAG / sa / hla / vla / lvot, con su color), separación en mm.
- Pestaña *Info*: los `info.*` **visibles** de la cabecera. La parte oculta solo con un botón expreso (el panel se ve en pantallas compartidas).

**`.mi3d`:**

- Un mosaico con los thumbnails de sus miembros (movidos si son cine). Cada uno lleva su etiqueta, el color de su plano y su nota (las series de cada stack, SPEC 14.7).
- Un clic abre ese miembro como un `.i3d` (`i3d_open_window`); ← vuelve al mosaico.

**Límites, para que el panel nunca cuelgue el Explorador:**

- Se decodifica solo el primer instante (`i3d_read_first_frame`), y solo si ocupa menos de unos 256 MB; si no, se muestra el thumbnail.
- Cada lectura va en un hilo propio, y se cancela al cambiar de fichero.

### Pieza 3 — columnas (opcional)

Dan columnas ordenables en las carpetas de `.mi3d`: *StudyDescription*, *StudyDate*, *Stacks*, *Images*, *Plane*, *Size*. Hay que registrar un `.propdesc` en HKLM, así que necesitan administrador una vez. explorer4dicoms ya lo hace, y podemos copiar su script.

## Seguridad

Los ficheros que se previsualizan pueden venir de cualquier sitio. El Explorador los abre **solo con seleccionarlos**, así que un fichero malicioso es exactamente el caso de uso.

- Lo de la auditoría ya está arreglado en el lector: el límite de 2^31 bytes del thumbnail, los productos de dimensiones con desbordamiento comprobado y el UTF-8 (`tests/check_invalid.py`, 81/81). El panel hereda todo eso por usar las mismas fuentes.
- **Mantener `prevhost.exe` a integridad BAJA**, la de serie. Ahí un fallo no puede escribir en el perfil del usuario. explorer4dicoms la sube a media porque su pestaña *Columns* necesita la ventana del Explorador; nosotros no lo necesitamos. A integridad baja **sí se pueden leer** los ficheros (la política es *no write up*), así que vale `IInitializeWithFile` / `IInitializeWithItem` con la ruta, que es lo que necesita `i3d_open_window`.
- Las miniaturas se ejecutan en un `dllhost.exe` aislado (lo pone Windows).
- Un fuzzing corto (los casos de `check_invalid.py` más mutaciones aleatorias) contra la misma entrada que usa el panel, antes de registrarlo en ningún equipo.

## Instalación

- **Por usuario y sin administrador** (piezas 1 y 2): las claves de `HKCU\Software\Classes\.i3d` y `.mi3d` (`ShellEx\{8895b1c6-…}` vista previa, `ShellEx\{e357fccd-…}` miniaturas), su CLSID y el AppID de `prevhost`.
- `Install.cmd` / `Uninstall.cmd` como los de explorer4dicoms.
- La pieza 3 aparte, con administrador.

## Cómo se prueba

- Un host de prueba (`preview/test/PreviewHost.exe`, como `Test-DicomPreview.ps1` de explorer4dicoms) que carga el handler sin registrarlo. Lo pinta en una ventana y saca capturas, para hacerlo con un guion como el `--script` del explorador.
- Los ficheros sintéticos (sin pacientes) que ya genera `tests/make_phantoms.py`: un I3Db, la parte oculta, cines, todos los planos. También los ficheros hostiles de `check_invalid.py`.
- Las miniaturas, con `IShellItemImageFactory` sobre una carpeta de prueba.

## Plan

1. Miniaturas (pieza 1), con el host de prueba y el instalador por usuario. Lo más útil por lo que cuesta.
2. Panel para `.i3d`.
3. Panel para `.mi3d` (mosaico y miembros).
4. Si se quiere, columnas.

## Lo que hay que decidir

1. **¿DLL propia en este repo (lo que propongo) o dentro de `DicomShell.dll` de explorer4dicoms?**
2. **¿También las miniaturas (pieza 1)?** Propongo empezar por ellas.
3. **¿El panel muestra la parte oculta del `info.*`?** Propongo: no; solo con un botón expreso.
4. **¿Columnas (pieza 3), que piden administrador una vez?**
