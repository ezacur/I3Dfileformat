function [ files , failed , report ] = convert_to_MI3D( folder , outdir , varargin )
%CONVERT_TO_MI3D   todos los DICOM de un folder (o de un .dcmz o un .zip), a un .mi3d por persona y estudio
%
%   convert_to_MI3D( folder )                   los .mi3d, en la carpeta actual ('.')
%   convert_to_MI3D( folder , outdir )          en outdir
%   convert_to_MI3D( 'x.dcmz' , ... )           los ficheros de dentro de un .dcmz o un .zip
%   convert_to_MI3D( ... , 't01' )              las opciones, sueltas o en pares ('T01' , true):
%     'Threads' , n      hilos de lectura, de 1 a 8 (8, o los nucleos si son menos). Mas de 8 es un
%                        error (2026-11-30): medido, por encima de 8 no se gana nada; las cabeceras
%                        no ganan con hilos, y los pixeles comprimidos hasta x3,8 con 8
%     't1'               solo el primer instante de cada pila; el thumbnail, animado
%     't01'              lo mismo, y el thumbnail solo de ese instante
%     'info'             la cabecera entera de cada fichero (DS.dicominfo; lento)
%     'DropRepeated'     de dos ficheros con el mismo SOPInstanceUID (una copia del
%                        estudio en otra carpeta), el segundo fuera (DICOMstack)
%     'Exclude' , names  carpetas (por su nombre, a cualquier profundidad DENTRO de folder)
%                        que no se leen; un nombre vacio no excluye nada
%     'OrientationThreshold' , v   el ORIENTATIONTHREShold de DICOMstackCollect: la mayor
%                        diferencia entre una componente de la ImageOrientationPatient de un
%                        fichero y la del primero de su serie para ir en la misma pila. Por
%                        defecto el de DICOMstackCollect (1e-7): una IOP que difiere en el sexto
%                        decimal (un redondeo al escribirla) parte la serie en pilas entrelazadas,
%                        y el REPORT no lo dice. Subirlo es cosa del usuario; la libreria propone
%                        1e-4 (unos 0,006 grados: la tolerancia con la que join junta dos pilas)
%     'AlignedThreshold' , v       el ALIGNEDTHREShold de DICOMstackCollect (mm; por defecto el
%                        suyo, 1e-3): uno de los terminos de la tolerancia en el plano. Los dos,
%                        un numero finito mayor o igual que 0 (0 vale, como en la libreria: exige
%                        la IOP identica), o convert_to_MI3D:input antes de leer nada (2026-12-01,
%                        Ernesto, la auditoria LB119). Los dos los usan tambien merge y join de
%                        DICOMstackCollect cuando se dan (also used by merge/join when given)
%     'Safe' , tf        los lectores que pueden matar MATLAB, en un MATLAB hijo (por
%                        defecto si, salvo compilado: alli no hay MATLAB que arrancar)
%     'Progress' , file  (para convert_to_MI3D_cli) una linea por paso en FILE: 'study
%                        <uid>', 'reserve <mi3d>', 'release <mi3d>', 'written <mi3d>'. Si
%                        MATLAB muere, el que lo lanzo sabe en que estudio y que reservas
%                        de 0 bytes quedaron
%     'Watch' , fn       (para convert_to_MI3D_cli, 2026-12-02, ronda 5 de MI102) una funcion
%                        sin argumentos que se llama en cada paso de 'Progress' (al empezar,
%                        en cada estudio, reserva, escrito, soltado): el hijo del .exe mira
%                        ahi si su padre sigue vivo, ademas de en su timer
%   [ files , failed , report ] = convert_to_MI3D( ... )
%                      los .mi3d escritos; cuantos estudios fallaron o quedaron
%                      INCOMPLETOS; y lo que no se convirtio, de cada estudio: .study .what
%                      .reason. .what: los de DICOMstackCollect ('header', 'rejected',
%                      'pixel', 'I3D', 'multivalued'...), y de aqui:
%                        'failed'    el estudio no se pudo escribir (lanzo)
%                        'stack'     una pila que NO se escribio: alguno de sus cortes no
%                                    se leyo entero ('pixel': un PixelData cortado o que
%                                    falta), no llego a I3D, o write_I3D no la pudo
%                                    convertir. Las demas pilas del estudio si se escriben
%                        'metadata'  un info.* que no quedo en el .mi3d (el LOST de
%                                    write_MI3D: la DLL lo rechazo, o su conversion fallo); y
%                                    con 'Info', un fichero cuya cabecera entera no se leyo
%                                    (el CUT de DS.dicominfo; 2026-11-30, la auditoria MI118)
%                        'omitted'   un info.* dejado fuera A PROPOSITO (un privado de 200
%                                    numeros o mas): no cuenta como fallo (MI105)
%                        'repeated'  una pila con ficheros del MISMO SOPInstanceUID (dos copias
%                                    del estudio): sus instantes repetidos fuera, la primera
%                                    copia se queda (2026-11-30, la auditoria MI116: salia un
%                                    segundo instante inventado). Si las copias tienen pixeles
%                                    distintos, o no son instantes enteros, cuenta en FAILED.
%                                    Tambien una COPIA ROTA (no se leyo entera) de un corte que
%                                    si se leyo entero: sus instantes fuera y la pila se escribe
%                                    con los cortes enteros (2026-11-30, la auditoria MI127)
%                        'reserve'   una reserva de 0 bytes que no se pudo borrar (otro proceso
%                                    la tenia abierta; MI110): se reintenta al final. Desde
%                                    2026-12-02 (ronda 5 de MI110), en NTFS la reserva se tiene
%                                    ABIERTA mientras se convierte, compartida solo para borrar:
%                                    ningun otro proceso la puede abrir, asi que esto ya solo
%                                    pasa donde no se puede (FAT, una carpeta de red...)
%                      Un estudio con 'stack' o 'metadata' cuenta en FAILED, aunque se
%                      escribiera lo demas (2026-11-27, la auditoria MI1, MI9, MI14: antes un
%                      corte cortado se escribia en negro, una pila sin I3D tumbaba el
%                      estudio entero, y un info.* perdido era solo un aviso; todo con
%                      failed = 0 salvo lo segundo)
%
% POR PERSONA Y ESTUDIO (2026-11-07; la persona, 2026-11-27, Ernesto): las cabeceras de
% todos los ficheros se leen UNA vez (DICOMheader, con lo que pide requiredDICOMheader), se
% agrupan por PatientID + PersonHash (DICOMstack.personOf: quien es, aunque varias personas
% compartan un PatientID) y StudyInstanceUID EXACTO (no byStudyInstanceUID: con un UID corto,
% este se lleva pilas de otro estudio), y cada grupo pasa por su DICOMstackCollect (que no
% relee nada) y se escribe en cuanto esta: DICOMstack no agrupa miles de ficheros a la vez,
% un estudio que falla no tumba los demas, y se ve el progreso. Un fichero que se lee pero no
% tiene StudyInstanceUID es del estudio 'MissingStudyInstanceUID' (de su persona); los
% ilegibles van juntos, y DICOMstack dice por que los rechaza.
% NADA SE SALTA NI SE SOBRESCRIBE (2026-11-27, Ernesto; antes un estudio que ya estaba en
% outdir se saltaba, y 'Overwrite' lo escribia otra vez con otro nombre): cada grupo da su
% .mi3d, y si el nombre ya existe, otro (abajo).
% LA RESERVA: al EMPEZAR cada grupo, antes de DICOMstackCollect, se crea su .mi3d con 0 bytes
% (System.IO.File con FileMode.CreateNew: crear-si-no-existe, de una vez; si existe, el
% siguiente nombre). Dos conversiones a la vez sobre el mismo outdir no se dan el mismo
% nombre; write_MI3D reemplaza la reserva al final (escribe a un .part y renombra). Si el
% grupo no da nada que escribir, o lanza, la reserva se borra (si sigue con 0 bytes); y
% tambien si la llamada se interrumpe (onCleanup). Si MATLAB MUERE, queda: con 'Progress'
% se sabe cual (convert_to_MI3D_cli la borra).
%
% LOS .dcmz (2026-11-27, la auditoria M1): un .dcmz del arbol (un zip de DICOM) son sus
% ficheros, como una subcarpeta ('...\estudio.dcmz\serie 3\IM0001', leidos en su sitio):
% la regla de DICOMheader al recorrer una carpeta. Antes los ficheros salian de dir() y el
% .dcmz se leia como UN fichero que no es DICOM: no se convertia, y solo contaba como un
% 'rejected'. Un .zip NO se abre (puede ser cualquier cosa): sigue siendo un fichero, que
% DICOMstack rechaza. Un .dcmz que no es un zip que se lea, o que no tiene ficheros, es una
% entrada 'rejected' del REPORT con ese motivo. 'Exclude' y la regla de los .i3d / .mi3d
% valen tambien para las rutas de dentro del zip.
%
% Cada grupo va a un <Person>.<StudyDescription>.mi3d (write_MI3D), sus series
% ordenadas por SeriesNumber (las que no lo tienen, al final). El nombre, de sus cabeceras
% (Person: la .xPerson mas repetida del grupo; StudyDescription: la primera que haya):
%   / \ :                       '-' (fixfilename los tomaria por separadores de ruta)
%   sin Person                  unknownPerson
%   sin StudyDescription        unknownStudy_<StudyDate>, la fecha como yyyy-mm-dd
%                               (unknownDate si no la hay)
%   si ya existe ese .mi3d      (de otra conversion, de otro grupo de esta, o la reserva
%                               de una que esta corriendo) '_' antes del .mi3d, y otro,
%                               hasta que no exista: x.mi3d, x_.mi3d, x__.mi3d...
%
% LA ENTRADA (2026-11-27, Ernesto): una carpeta, o un .dcmz o un .zip -- sus ficheros, leidos
% dentro del zip. Dentro de una carpeta, un .dcmz se abre y un .zip no (abajo); nombrado como
% entrada, los dos. Un .dcmz o .zip de entrada que no es un zip que se lea es un error.
%
% 'T1': de cada pila, data(:,:,:,1,...), T(1), y de series.* / planes.* la columna
% t = 1; de involvedSeries, las series que quedan. El thumbnail sigue animado (todos
% los instantes, como sin 'T1'). 'T01': lo mismo, y el thumbnail, solo el de t = 1.
% 'Info': antes de escribir, DS.dicominfo (todas las pilas en una llamada): las
% info.* del .i3d son entonces la cabecera ENTERA de los ficheros, no solo lo que
% lee DICOMstackCollect. Lento (12-72 ms por fichero).
%
% Un estudio que no se puede escribir es un aviso (convert_to_MI3D:failed), y se sigue
% con los demas; uno incompleto, convert_to_MI3D:incomplete. Como write_MI3D, sin ningun
% .i3d intermedio en disco.
%
% 'Exclude' (2026-11-27, la auditoria MI5, MI29) mira solo la parte de la ruta DENTRO de
% folder (y la de dentro de un .dcmz): 'Exclude','old' sobre D:\old\estudio ya no deja
% fuera todo. Un nombre vacio se ignora (con una ruta UNC lo excluia todo).
% LOS .part (MI22): un <x>.mi3d.part<PID> (o .i3d.part<PID>) es lo que deja un escritor
% al que se mato; no se lee (antes era un 'rejected' en cada pasada), y se avisa
% (convert_to_MI3D:leftover) para que se borre.
% LA SALIDA (MI20, MI30): 'N files' es una linea entera (el progreso de los lectores de
% cabeceras, con 2000 ficheros o mas, ya no la parte), y el recuento de estudios no
% incluye el grupo sin StudyInstanceUID, que se dice aparte y sale como [no UID].
%
% See also write_MI3D, read_MI3D, DICOMstackCollect, convert_to_MI3D_cli.

  if nargin < 2 || isempty( outdir ), outdir = '.'; end
  O = options_( varargin{:} );
  folder = char( folder );  outdir = char( outdir );
  ZIPIN = isfile( folder ) && endsWith( lower( folder ) , { '.dcmz' , '.zip' } );
  if ~isfolder( folder ) && ~ZIPIN, error( 'convert_to_MI3D:input' , 'No folder, .dcmz or .zip %s.' , folder ); end
  t = dir( folder );                                                        % absoluta, como la de dir: 'Exclude' mira lo de DENTRO
  if ZIPIN, folder = fullfile( t(1).folder , t(1).name ); elseif ~isempty( t ), folder = t(1).folder; end
  if ZIPIN                                                                  % antes de crear outdir: un zip que no se lee no deja nada
    P = dicominfoDICOMheader( '-plan' );  ZF = P.zipnames( folder );
    if ~iscell( ZF ), error( 'convert_to_MI3D:input' , '%s is not a zip that can be read.' , folder ); end
  end
  if ~isfolder( outdir ), mkdir( outdir ); end
  % absoluta ('.': la carpeta actual), sin listarla (2026-11-30, la auditoria MI108: con dir, una
  % carpeta que no se puede listar daba 'Index exceeds the number of array elements')
  if isempty( regexp( outdir , '^([A-Za-z]:|[\\/]{2})' , 'once' ) ), outdir = fullfile( pwd , outdir ); end
  outdir = char( System.IO.Path.GetFullPath( outdir ) );
  if numel( outdir ) > 3 && any( outdir(end) == '\/' ), outdir = outdir( 1:end-1 ); end
  if ~isfolder( outdir ), error( 'convert_to_MI3D:input' , 'cannot use the output folder %s' , outdir ); end
  files = {};  failed = 0;  report = struct( 'study' , {} , 'what' , {} , 'reason' , {} );
  % las reservas de 0 bytes de esta llamada (un handle: el onCleanup ve las de despues)
  % (2026-12-02, ronda 5 de MI110) el valor, el FileStream con que se tiene abierta ([] si no)
  RES = containers.Map( 'KeyType' , 'char' , 'ValueType' , 'any' );
  CLR = onCleanup( @() releaseAll_( RES ) ); %#ok<NASGU>
  O.hold = holdable_( outdir );
  LEFT = containers.Map( 'KeyType' , 'char' , 'ValueType' , 'char' );     % reservas que no se pudieron borrar (MI110): estudio
  prog_( O , 'start %s' , outdir );

  % UN hijo de MATLAB para los lectores que pueden matar MATLAB (DICOMheader, escalones
  % 4-5; DICOMstack...), el MISMO para todos los estudios: arranca solo si hace falta
  SAFE = {};
  if O.safe, C = DICOMchild();  CLC = onCleanup( @() delete( C ) );  SAFE = { 'Safe' , C }; end %#ok<NASGU>

  % 1. los ficheros, sin las carpetas excluidas ni los .i3d / .mi3d (una salida dentro
  % de folder). Cada .dcmz, sus ficheros (zipnames: rutas dentro del zip, que DICOMheader
  % y DICOMstackCollect leen en su sitio); un .zip no se abre. Antes iba el struct de dir
  % a DICOMheader, y esa rama no abre ningun zip (M1)
  if ZIPIN
    F = ZF(:);                                                              % las rutas de dentro del zip
  else
    D = dir( fullfile( folder , '**' , '*' ) );
    D = D( ~[ D.isdir ] );
    F = cell( 0 , 1 );  if ~isempty( D ), F = fullfile( { D.folder } , { D.name } );  F = F(:); end   % (fullfile de {} y {} no da una celda)
  end
  part = ~cellfun( 'isempty' , regexpi( F , '\.m?i3d\.part\d*(_\d+)?$' , 'once' ) );   % de un escritor al que se mato (MI22); desde 2026-11-30 .part<PID>_<n> (FM116)
  if any( part )
    warning( 'convert_to_MI3D:leftover' , '%d leftover file(s) of an interrupted write, not read (delete them if no conversion is running): %s' , ...
             nnz( part ) , strjoin( F( find( part , 3 ) ) , ', ' ) );
    F = F( ~part );
  end
  F = F( ~drop_( F , O.exclude , folder ) );
  z = find( endsWith( F , '.dcmz' , 'IgnoreCase' , true ) );  if ZIPIN, z = []; end   % un .dcmz DENTRO de un zip no se abre
  if ~isempty( z )
    P = dicominfoDICOMheader( '-plan' );
    add = cell( numel( z ) , 1 );
    for q = 1:numel( z )
      e = P.zipnames( F{z(q)} );                 % [] si no es un zip que se lea
      if iscell( e ) && ~isempty( e )
        add{q} = e(:);  add{q} = add{q}( ~drop_( add{q} , O.exclude , folder ) );
      else
        if iscell( e ), why = 'a .dcmz with no files'; else, why = 'a .dcmz that is not a zip that can be read'; end
        report( end+1 ) = struct( 'study' , '' , 'what' , 'rejected' , 'reason' , [ F{z(q)} ': ' why ] ); %#ok<AGROW>
      end
    end
    F( z ) = [];
    F = vertcat( F , add{:} );
  end
  fprintf( 'convert_to_MI3D: %d files\n' , numel( F ) );     % la linea entera: lo que siga (el progreso de dicomrs) no la parte (MI30)
  if isempty( F ), files = files(:); summary_( files , failed , report ); return; end

  % 2. las cabeceras UNA vez, con todo lo que pide DICOMstackCollect (no relee nada). El
  % motivo de cada fichero que no se lee (INFO.err: 'cannot open (in the zip: compressed by
  % LZMA, not read)', 'DICOMchild:died: ...'), en .xErr: DICOMstack lo lleva a su rejected
  req = fieldnames( requiredDICOMheader() ).';
  % y SOPInstanceUID: DICOMstack junta por MediaStorageSOPInstanceUID, que dos exportaciones del
  % mismo estudio pueden no compartir; con el, las copias se reconocen (MI116, 2026-11-30)
  if ~any( strcmp( req , 'SOPInstanceUID' ) ), req{end+1} = 'SOPInstanceUID'; end
  [ H , IH ] = DICOMheader( F , req{:} , O.threads , SAFE{:} );
  if ~isempty( H ), [ H.xErr ] = IH.err{:}; end
  % 3. por persona (PatientID + PersonHash: DICOMstack.personOf, sobre TODOS los ficheros) y
  % StudyInstanceUID EXACTO (strcmp: byStudyInstanceUID no lo es). Uno que se lee y no tiene
  % UID: 'MissingStudyInstanceUID' (tambien en su cabecera, y asi DICOMstack lo junta como un
  % estudio). Los ilegibles: un grupo propio, que DICOMstack rechaza con su motivo (al REPORT)
  if ~isempty( H ), H = DICOMstack.personOf( H ); end
  u = cell( numel( H ) , 1 );  key = u;
  for k = 1:numel( H )
    u{k} = uid_( H(k).StudyInstanceUID );
    if isempty( u{k} ) && isempty( H(k).xErr ), u{k} = 'MissingStudyInstanceUID';  H(k).StudyInstanceUID = u{k}; end
    key{k} = '';                                                            % ilegible
    if ~isempty( u{k} ), key{k} = [ uid_( H(k).PatientID ) char(1) H(k).xPersonHash char(1) u{k} ]; end
  end
  [ K , i1 , g ] = unique( key , 'stable' );  U = u( i1 );
  % los estudios, sin el grupo de los ilegibles, que se dice aparte (antes: '2 studies' y luego [1/3]; MI20)
  real = ~cellfun( 'isempty' , K );  nS = nnz( real );
  lab = repmat( { '[unreadable]' } , size( K ) );
  lab( real ) = arrayfun( @( i ) sprintf( '[%d/%d]' , i , nS ) , 1:nS , 'un' , 0 );
  fprintf( 'convert_to_MI3D: %d studies (person and StudyInstanceUID)' , nS );
  if any( ~real ), fprintf( ', and %d files that cannot be read' , nnz( g == find( ~real ) ) ); end
  fprintf( '\n' );

  for s = 1:numel( K )
    uid = U{s};  f = '';
    try
      prog_( O , 'study %s %s' , lab{s} , uid );
      % 4. LA RESERVA, antes de DICOMstackCollect: su .mi3d con 0 bytes (reserve_), con el
      % nombre de sus cabeceras. Los ilegibles no tienen nombre: si dieran algo, despues
      if real(s), f = reserve_( outdir , nameH_( H( g == s ) ) , RES , O ); end
      args = { 'Threads' , O.threads , SAFE{:} };
      if O.dropRepeated, args{end+1} = 'DROPrepeated'; end %#ok<AGROW>
      % los umbrales, solo si se dieron: si no, los de DICOMstackCollect (LB119, 2026-12-01)
      if ~isempty( O.orientationThreshold ), args = [ args , { 'ORIENTATIONTHREShold' , O.orientationThreshold } ]; end %#ok<AGROW>
      if ~isempty( O.alignedThreshold ),     args = [ args , { 'ALIGNEDTHREShold' , O.alignedThreshold } ]; end %#ok<AGROW>
      % UNA COPIA ROTA DE UN CORTE (2026-11-30, la auditoria MI127): si un corte que no se leyo
      % entero tiene OTRA copia en el estudio (el mismo SOPInstanceUID; una copia interrumpida en
      % otra carpeta), DICOMstack se queda con la primera que encuentra, que puede ser la rota. Sin
      % las rotas que tienen otra copia, otra vez (una sola vez), y el REPORT lo dice ('repeated')
      Hs = H( g == s );
      for pass = 1:2
        [ DS , REP ] = DICOMstackCollect( Hs , args{:} );
        [ bad , why , zt ] = bad_( DS , REP );
        if pass == 2, break; end
        [ drop , copies ] = damagedCopies_( DS , bad , zt , Hs );
        if ~any( drop ), break; end
        Hs = Hs( ~drop );
      end
      for r = REP(:).', report( end+1 ) = struct( 'study' , uid , 'what' , r.what , 'reason' , r.reason ); end %#ok<AGROW>
      if pass == 2, for q = 1:numel( copies ), report( end+1 ) = struct( 'study' , uid , 'what' , 'repeated' , 'reason' , copies{q} ); end, end %#ok<AGROW>
      % LAS PILAS QUE NO SE LEYERON ENTERAS NO SE ESCRIBEN (MI1, MI9): un corte que no se
      % leyo ('pixel': cortado, sin PixelData, ilegible) sale de DICOMstackRead a CERO, y
      % una pila sin I3D tumbaba write_MI3D y con el el estudio entero. Las demas, si (bad_)
      % UNA COPIA ROTA DE UN CORTE QUE YA ESTA ENTERO (2026-11-30, la auditoria MI127): el mismo
      % fichero, cortado (una copia interrumpida, en otra carpeta), tiene el mismo SOPInstanceUID que
      % uno que si se leyo entero, y DICOMstack lo pone en un instante aparte. Esos instantes fuera
      % (salvage_) y la pila se escribe con los cortes enteros; el REPORT lo dice ('repeated')
      salv = cell( 1 , numel( DS ) );
      for k = find( bad )
        [ keep , msg ] = salvage_( DS(k) , zt{k} );
        if isempty( keep ), continue; end
        bad( k ) = false;  salv{k} = keep;
        report( end+1 ) = struct( 'study' , uid , 'what' , 'repeated' , 'reason' , sprintf( 'stack %s: %s' , stackname_( DS(k) ) , msg ) ); %#ok<AGROW>
      end
      problem = any( bad );
      for k = find( bad )
        report( end+1 ) = struct( 'study' , uid , 'what' , 'stack' , 'reason' , sprintf( 'stack %s not written: %s' , stackname_( DS(k) ) , strjoin( why{k} , ' | ' ) ) ); %#ok<AGROW>
      end
      DS = DS( ~bad );  salv = salv( ~bad );
      if isempty( DS )
        release_( f , RES , O , LEFT , uid );
        if problem, failed = failed + 1;  fprintf( '%s NOT written: no stack was read whole\n' , lab{s} );
        else,       fprintf( '%s no stacks\n' , lab{s} );
        end
        continue;
      end
      if O.info
        % la cabecera entera; lo que no se leyo (CUT: el hijo de 'Safe' no lo leyo, o dicominfo
        % lanzo) va al REPORT y cuenta: el .mi3d sale sin esas cabeceras (2026-11-30, la
        % auditoria MI118: se descartaba, y el .mi3d salia con las basicas y failed = 0)
        [ DS , CUT ] = DS.dicominfo( SAFE{:} );
        for c = CUT(:).'
          report( end+1 ) = struct( 'study' , uid , 'what' , 'metadata' , 'reason' , sprintf( '%s: the whole header was not read (%s: %s)' , char( c.file ) , char( c.what ) , char( c.reason ) ) ); %#ok<AGROW>
        end
        problem = problem || ~isempty( CUT );
        DS = enhancedRescale_( DS , SAFE );            % MI125: el rescale de un Enhanced, de sus grupos funcionales
      end
      if isempty( f ), f = reserve_( outdir , nameDS_( DS(1) ) , RES , O ); end
      try
        [ ok , lost , dropped , omitted , repeated , repbad ] = study_( DS , f , O , salv );
      catch E
        % (MI110) la reserva ABIERTA y una DLL que no la pudo sustituir (sin el renombrado POSIX: otro
        % proceso tenia el .part, o un sistema de ficheros que no lo admite): se cierra y otra vez,
        % como antes de tenerla abierta
        if ~( isKey( RES , f ) && ~isempty( RES( f ) ) && contains( E.message , 'cannot replace' ) ), rethrow( E ); end
        close_( RES( f ) );  RES( f ) = [];
        warning( 'convert_to_MI3D:reserveHeld' , 'the open reserve %s could not be replaced (%s): written again with it closed' , f , strtok( E.message , newline ) );
        [ ok , lost , dropped , omitted , repeated , repbad ] = study_( DS , f , O , salv );
      end
      for q = 1:numel( dropped ), report( end+1 ) = struct( 'study' , uid , 'what' , 'stack' , 'reason' , dropped{q} ); end %#ok<AGROW>
      for q = 1:numel( repeated ), report( end+1 ) = struct( 'study' , uid , 'what' , 'repeated' , 'reason' , repeated{q} ); end %#ok<AGROW>
      problem = problem || ~isempty( dropped ) || ~isempty( lost ) || repbad;
      if ~ok
        release_( f , RES , O , LEFT , uid );
        failed = failed + 1;  fprintf( '%s NOT written: no stack could be written\n' , lab{s} );
        continue;
      end
      if isKey( RES , f ), close_( RES( f ) );  remove( RES , f ); end      % ya no es una reserva: es el .mi3d
      prog_( O , 'written %s' , f );
      files{end+1} = f; %#ok<AGROW>
      [ ~ , nm , ext ] = fileparts( f );
      for q = 1:numel( lost ), report( end+1 ) = struct( 'study' , uid , 'what' , 'metadata' , 'reason' , [ nm ext ', ' lost{q} ] ); end %#ok<AGROW>
      for q = 1:numel( omitted ), report( end+1 ) = struct( 'study' , uid , 'what' , 'omitted' , 'reason' , [ nm ext ', ' omitted{q} ] ); end %#ok<AGROW>
      fprintf( '%s %s%s\n' , lab{s} , nm , ext );
      if problem
        failed = failed + 1;
        warning( 'convert_to_MI3D:incomplete' , 'study %s is INCOMPLETE: stacks not written or info.* lost (REPORT: ''stack'', ''metadata'')' , uid );
      end
    catch E
      release_( f , RES , O , LEFT , uid );
      failed = failed + 1;
      report( end+1 ) = struct( 'study' , uid , 'what' , 'failed' , 'reason' , E.message ); %#ok<AGROW>
      warning( 'convert_to_MI3D:failed' , 'study %s not written: %s' , uid , E.message );
    end
  end
  % las reservas que no se pudieron borrar (MI110): otra vez, y las que quedan, al REPORT
  for k = keys( LEFT )
    g = k{1};  d = dir( g );
    if isscalar( d ) && d.bytes == 0, try, delete( g ); end, end %#ok<TRYNC>
    if isfile( g ), report( end+1 ) = struct( 'study' , LEFT( g ) , 'what' , 'reserve' , 'reason' , sprintf( 'reserve left: %s (0 bytes, another process had it open; delete it)' , g ) ); end %#ok<AGROW>
  end
  files = files(:);
  summary_( files , failed , report );
end


function summary_( files , failed , report )
  w = { report.what };
  fprintf( 'convert_to_MI3D: %d written, %d failed or incomplete; REPORT: %d header, %d rejected, %d stacks not written, %d metadata lost, %d other\n' , ...
    numel( files ) , failed , sum( strcmp( w , 'header' ) ) , sum( strcmp( w , 'rejected' ) ) , ...
    sum( strcmp( w , 'stack' ) ) , sum( strcmp( w , 'metadata' ) ) , ...
    sum( ~ismember( w , { 'failed' , 'header' , 'rejected' , 'stack' , 'metadata' } ) ) );
  if any( strcmp( w , 'repeated' ) ), fprintf( 'convert_to_MI3D: %d stacks with repeated files (REPORT ''repeated'')\n' , sum( strcmp( w , 'repeated' ) ) ); end
end


function f = reserve_( outdir , name , RES , O )
%RESERVE_  la reserva de un grupo: outdir\name.mi3d con 0 bytes, CREADO SI NO EXISTE de una vez
% (FileMode.CreateNew: dos conversiones a la vez no se dan el mismo); si existe, name_.mi3d,
% name__.mi3d... F, el que se creo; queda en RES hasta que se escribe o se suelta.
% UNA RUTA LARGA (2026-11-30, la auditoria MI107): si el nombre (o el siguiente con '_') no cabe
% en 259 caracteres, se acorta: la descripcion cortada y '~' con una huella del nombre entero
% (y -2, -3... si ese ya existe). Antes el estudio fallaba
% ABIERTA (2026-12-02, ronda 5 de la auditoria MI110): con O.hold (holdable_), la reserva se crea y
% se queda abierta, compartida SOLO para borrar (FileShare.Delete), hasta que se escribe o se
% suelta: ningun otro proceso (un antivirus, un visor, un indexador) la puede abrir para leer o
% escribir, y por tanto ninguno la puede dejar sin borrar. write_MI3D la sustituye igual (la DLL
% renombra con la semantica POSIX, que lo permite si quien la tiene abierta comparte el borrado)
  MAXP = 259;
  f = fullfile( outdir , [ name '.mi3d' ] );
  if numel( f ) > MAXP, f = short_( outdir , name , 0 , MAXP ); end
  k = 0;
  while true
    [ ok , h ] = createNew_( f , isfield( O , 'hold' ) && O.hold );
    if ok, break; end
    g = regexprep( f , '\.mi3d$' , '_.mi3d' );
    if numel( g ) > MAXP, k = k + 1;  g = short_( outdir , name , k , MAXP ); end
    f = g;
  end
  RES( f ) = h;
  prog_( O , 'reserve %s' , f );
end

function f = short_( outdir , name , k , MAXP )
% el nombre acortado de reserve_: lo que quepa del nombre, '~', 8 cifras hexadecimales de una
% huella del nombre entero, y '-k' a partir de k = 1
  h = mod( sum( double( name ) .* ( 1:numel( name ) ) ) * 2654435761 + numel( name ) , 2^32 );
  sfx = sprintf( '~%08x' , h );  if k > 0, sfx = sprintf( '%s-%d' , sfx , k + 1 ); end
  keep = MAXP - numel( outdir ) - 1 - numel( sfx ) - 5;
  if keep < 8, error( 'convert_to_MI3D:reserve' , 'the output folder %s is too long for a file name (paths up to %d characters)' , outdir , MAXP ); end
  f = fullfile( outdir , [ strtrim( name( 1:min( keep , end ) ) ) sfx '.mi3d' ] );
end

function [ ok , h ] = createNew_( f , hold )
% crear F vacio si no existe (true), o false si ya existe; otro fallo (permisos...) lanza. Con
% HOLD, H es el FileStream que la tiene abierta, compartida solo para borrar (MI110); si no, []
  h = [];
  try
    if hold
      h = System.IO.FileStream( f , System.IO.FileMode.CreateNew , System.IO.FileAccess.ReadWrite , System.IO.FileShare.Delete );
    else
      x = System.IO.File.Open( f , System.IO.FileMode.CreateNew );  x.Close();
    end
    ok = true;
  catch E
    if isfile( f ) || isfolder( f ), ok = false; return; end
    error( 'convert_to_MI3D:reserve' , 'cannot create %s: %s' , f , strtok( E.message , newline ) );
  end
end

function release_( f , RES , O , LEFT , uid )
%RELEASE_  suelta una reserva que no se escribio: se borra si sigue con 0 bytes (si no, alguien
% la escribio: no se toca). Si no se puede borrar (otro proceso la tiene abierta: MI110), a LEFT,
% que se reintenta al final y va al REPORT
  if isempty( f ) || ~isKey( RES , f ), return; end
  close_( RES( f ) );  remove( RES , f );
  d = dir( f );
  if isscalar( d ) && d.bytes == 0
    w = warning( 'off' , 'MATLAB:DELETE:Permission' );  C = onCleanup( @() warning( w ) );
    try, delete( f ); catch, end
    if isfile( f ) && nargin >= 4, LEFT( f ) = uid; end
  end
  prog_( O , 'release %s' , f );
end

function releaseAll_( RES )
% al salir (tambien por un error o Ctrl+C): las reservas que quedan, fuera si siguen vacias
  for f = keys( RES )
    close_( RES( f{1} ) );
    d = dir( f{1} );
    if isscalar( d ) && d.bytes == 0, try, delete( f{1} ); end, end %#ok<TRYNC>
  end
end

function close_( h )
% cerrar el FileStream de una reserva (MI110), si lo tiene
  if ~isempty( h ), try, h.Close(); end, end %#ok<TRYNC>
end

function tf = holdable_( d )
%HOLDABLE_  (2026-12-02, ronda 5 de la auditoria MI110) se pueden tener abiertas las reservas en D?
% Solo si su sistema de ficheros tiene la semantica POSIX de Windows 10 (NTFS): con ella write_MI3D
% sustituye la reserva aunque este abierta (compartida para borrar). Se prueba con un fichero vacio
% que se crea abierto asi y se borra: con la semantica POSIX el nombre desaparece en el acto; sin
% ella (FAT, exFAT, una carpeta de red...) queda hasta que se cierra, y las reservas se cierran
% enseguida, como antes (si no, la DLL no podria ponerlas en su sitio). Se mira listando la
% carpeta: un fichero a medio borrar no se puede abrir, pero sigue en la lista
  tf = false;  h = [];
  p = fullfile( d , sprintf( '.convert_to_MI3D_probe_%d_%06d.tmp' , feature( 'getpid' ) , randi( 999999 ) ) );
  w = warning( 'off' , 'MATLAB:DELETE:Permission' );  C = onCleanup( @() warning( w ) ); %#ok<NASGU>
  try
    h = System.IO.FileStream( p , System.IO.FileMode.CreateNew , System.IO.FileAccess.ReadWrite , System.IO.FileShare.Delete );
    try, delete( p ); catch, end
    tf = isempty( dir( p ) );
  catch
  end
  close_( h );
  if ~isempty( dir( p ) ), try, delete( p ); catch, end, end
end

function prog_( O , varargin )
%PROG_  una linea al fichero de 'Progress' (si lo hay), a disco ya: si MATLAB muere, esta. Y
% despues, 'Watch' (MI102)
  if ~isempty( O.progress )
    fid = fopen( O.progress , 'a' , 'n' , 'UTF-8' );
    if fid >= 0, fprintf( fid , '%s\n' , sprintf( varargin{:} ) );  fclose( fid ); end
  end
  if isfield( O , 'watch' ) && ~isempty( O.watch ), O.watch(); end
end


function drop = drop_( F , exclude , root )
%DROP_  los .i3d / .mi3d (una salida dentro de folder) y lo que esta en una carpeta excluida
% (por su nombre, a cualquier profundidad), de una columna de rutas: ficheros, o rutas dentro
% de un .dcmz, cuya carpeta es la de dentro del zip. SOLO la parte de la ruta DENTRO de root
% (MI5: 'old' sobre D:\old\estudio lo excluia todo); un nombre vacio, nada (MI29)
  drop = endsWith( lower( F ) , { '.i3d' , '.mi3d' } );
  rel = F;  n = numel( root );
  in = strncmpi( F , root , n );  rel( in ) = cellfun( @( f ) f( n+1:end ) , F( in ) , 'un' , 0 );
  rel = strcat( '\' , regexprep( strrep( rel , '/' , '\' ) , '^\\+' , '' ) );       % '\sub\...\fichero'
  fo = lower( regexprep( rel , '\\[^\\]*$' , '' ) );                                  % su carpeta, relativa
  for x = cellstr( exclude )
    if isempty( strtrim( x{1} ) ), continue; end
    e = lower( [ '\' , regexprep( strrep( x{1} , '/' , '\' ) , '^\\+|\\+$' , '' ) ] );
    drop = drop | contains( fo , [ e , '\' ] ) | endsWith( fo , e );
  end
end


function [ ok , lost , dropped , omitted , repeated , repbad ] = study_( T , f , O , salv )
%STUDY_  las pilas de UN grupo, a su .mi3d F (la reserva), por SeriesNumber (sin el, al final).
% OK false si no se escribio ninguna; LOST, lo que write_MI3D no pudo poner (info.*); DROPPED,
% un texto por pila que write_I3D no pudo convertir: se escriben las demas (MI9); OMITTED, lo
% dejado fuera a proposito (MI105); REPEATED, las pilas con ficheros del mismo SOPInstanceUID
% (MI116), y REPBAD si alguna no se pudo arreglar quedandose con la primera copia
  dropped = {};  lost = {};  omitted = {};  repeated = {};  repbad = false;  ok = true;
  sn = NaN( 1 , numel( T ) );
  for k = 1:numel( T ), try, x = double( T(k).SeriesNumber ); if ~isempty( x ), sn(k) = x(1); end; end; end
  [ ~ , o ] = sort( sn );  T = T( o );
  if nargin < 4 || isempty( salv ), salv = cell( 1 , numel( T ) ); end
  salv = salv( o );                                     % MI127: los instantes que quedan de cada pila ([] todos)
  % LOS INSTANTES REPETIDOS (MI116): dos copias del mismo estudio (mismos SOPInstanceUID) que
  % DICOMstack junta como un segundo instante. Esas pilas van como R, sin los instantes que
  % repiten los UID de uno anterior
  X = num2cell( T );  fix = false;
  for k = 1:numel( T )
    if ~isempty( salv{k} )                              % MI127: sin los instantes de la copia rota
      try, X{k} = keepInstants_( write_I3D( T(k) ) , salv{k} );  fix = true;
      catch E, dropped{end+1} = sprintf( 'stack %s not written: %s' , stackname_( T(k) ) , E.message ); X{k} = []; %#ok<AGROW>
      end
      continue;
    end
    [ keep , why , bad ] = repeated_( T(k) );
    if isempty( why ), continue; end
    repeated{end+1} = sprintf( 'stack %s: %s' , stackname_( T(k) ) , why ); %#ok<AGROW>
    repbad = repbad || bad;
    if ~isempty( keep )
      try, X{k} = keepInstants_( write_I3D( T(k) ) , keep );  fix = true;
      catch E, dropped{end+1} = sprintf( 'stack %s not written: %s' , stackname_( T(k) ) , E.message ); X{k} = []; %#ok<AGROW>
      end
    end
  end
  if fix
    X = X( ~cellfun( 'isempty' , X ) );
    if isempty( X ), ok = false; return; end
    if O.t1, X = cellfun( @( x ) toR_( x ) , X , 'un' , 0 );
             X = cellfun( @( r ) firstFrame_( r , O.t01 ) , X , 'un' , 0 ); end
    [ lost , omitted ] = write_MI3D( X , f );
    return;
  end

  if O.t1
    X = cell( 1 , numel( T ) );
    for k = 1:numel( T )                                                   % write_I3D( S ): solo la R
      try, X{k} = firstFrame_( write_I3D( T(k) ) , O.t01 );
      catch E, dropped{end+1} = sprintf( 'stack %s not written: %s' , stackname_( T(k) ) , E.message ); %#ok<AGROW>
      end
    end
    X = X( ~cellfun( 'isempty' , X ) );
    if isempty( X ), ok = false; return; end
    [ lost , omitted ] = write_MI3D( X , f );
  else
    try
      [ lost , omitted ] = write_MI3D( T , f );
    catch E
      % QUE PILA: cada una convertida sola (write_I3D( S ): solo la R, sin escribir); sin las
      % que fallan, otra vez. Si fallan todas o ninguna, no era cosa de una pila: el error
      okk = true( 1 , numel( T ) );
      for k = 1:numel( T )
        try, write_I3D( T(k) );
        catch E2, okk(k) = false;  dropped{end+1} = sprintf( 'stack %s not written: %s' , stackname_( T(k) ) , E2.message ); %#ok<AGROW>
        end
      end
      if all( okk ), rethrow( E ); end
      if ~any( okk ), ok = false; return; end
      [ lost , omitted ] = write_MI3D( T( okk ) , f );
    end
  end
end


function [ keep , why , bad ] = repeated_( S )
%REPEATED_  los planos de una pila con el mismo SOPInstanceUID (MI116). KEEP: los instantes que
% quedan si los repetidos son instantes ENTEROS que repiten los UID de uno anterior (si no, []);
% WHY: '' si no hay repetidos; BAD: no se pudo arreglar, o las copias tienen pixeles distintos
  keep = [];  why = '';  bad = false;
  try, I = S.infos; catch, return; end
  if ~iscell( I ) || isempty( I ), return; end
  U = repmat( { '' } , size( I ) );  N = U;
  for q = 1:numel( I )
    Q = I{q};  if ~isstruct( Q ), continue; end
    if isfield( Q , 'SOPInstanceUID' ) && ischar( Q.SOPInstanceUID ), U{q} = strtrim( Q.SOPInstanceUID );
    elseif isfield( Q , 'MediaStorageSOPInstanceUID' ) && ischar( Q.MediaStorageSOPInstanceUID ), U{q} = strtrim( Q.MediaStorageSOPInstanceUID );
    end
    if isfield( Q , 'InstanceNumber' ) && isnumeric( Q.InstanceNumber ) && isscalar( Q.InstanceNumber ), N{q} = sprintf( '%d' , Q.InstanceNumber ); end
  end
  what = 'the same SOPInstanceUID';
  u = U( ~cellfun( 'isempty' , U ) );
  if numel( unique( u ) ) == numel( u )
    % dos exportaciones del mismo estudio pueden no compartir los UID (otra herramienta los
    % regenera): en UNA serie, el mismo InstanceNumber dos veces es tambien una copia
    one = false;  try, one = ischar( S.commonINFO.SeriesInstanceUID ); end %#ok<TRYNC>
    n = N( ~cellfun( 'isempty' , N ) );
    if ~one || numel( n ) ~= numel( N ) || numel( unique( n ) ) == numel( n ), return; end
    U = N;  u = n;  what = 'the same InstanceNumber in the same series';
  end
  nT = size( U , 2 );  keep = 1;  dup = false( 1 , nT );  same = true;
  for t = 2:nT
    c = U( : , t );
    for t0 = keep
      if isequal( sort( c ) , sort( U( : , t0 ) ) ) && ~all( cellfun( 'isempty' , c ) ), dup(t) = true;  break; end
    end
    if ~dup(t), keep(end+1) = t; end %#ok<AGROW>
  end
  if ~any( dup )
    why = sprintf( '%d planes are repeated (%s, not whole instants): written as they are' , numel( u ) - numel( unique( u ) ) , what );
    keep = [];  bad = true;  return;
  end
  % las copias, con los mismos pixeles? (las de un instante repetido contra las de su original)
  try
    D = S.IMAGE.data;
    for t = find( dup )
      for t0 = keep
        if isequal( sort( U( : , t ) ) , sort( U( : , t0 ) ) )
          [ ~ , a ] = sort( U( : , t ) );  [ ~ , b ] = sort( U( : , t0 ) );
          same = same && isequal( D( : , : , a , t , : ) , D( : , : , b , t0 , : ) );
          break;
        end
      end
    end
  catch
    same = false;
  end
  bad = ~same;
  if ~same && startsWith( what , 'the same InstanceNumber' )
    % sin UID que lo pruebe y con pixeles distintos: puede ser un cine que repite los numeros;
    % se escribe tal cual, y se dice
    why = sprintf( 'instant(s) %s repeat %s of earlier ones but their pixels differ: written as they are, CHECK IT (repeated copies?)' , mat2str( find( dup ) ) , what );
    keep = [];  return;
  end
  why = sprintf( 'instant(s) %s are repeated copies (%s) of earlier ones: dropped, the first copy kept%s' , ...
                 mat2str( find( dup ) ) , what , tern_( same , '' , ' (THE COPIES DIFFER in their pixels)' ) );
end

function s = tern_( c , a , b ), if c, s = a; else, s = b; end, end

function [ bad , why , zt ] = bad_( DS , REP )
%BAD_  las pilas con algun corte que no se leyo entero ('pixel') o sin I3D; WHY, los motivos de
% cada una; ZT, los [z t] de sus cortes 'pixel' (NaN si no se sabe, o si es 'I3D')
  bad = false( 1 , numel( DS ) );  why = cell( 1 , numel( DS ) );  zt = cell( 1 , numel( DS ) );
  for r = REP(:).'
    k = r.stack;
    if any( strcmp( r.what , { 'pixel' , 'I3D' } ) ) && isscalar( k ) && isfinite( k ) && k >= 1 && k <= numel( DS )
      bad( k ) = true;  why{k}{end+1} = sprintf( '%s %s' , r.what , r.reason );
      p = [ NaN NaN ];
      if strcmp( r.what , 'pixel' ), t = regexp( r.reason , '^z=(\d+) t=(\d+):' , 'tokens' , 'once' );  if ~isempty( t ), p = str2double( t ); end; end
      zt{k}(end+1,:) = p;
    end
  end
end

function [ drop , msgs ] = damagedCopies_( DS , bad , zt , Hs )
%DAMAGEDCOPIES_  (2026-11-30, la auditoria MI127) de las cabeceras HS de un estudio, las de los
% cortes que no se leyeron enteros (BAD, ZT) que tienen OTRA copia en HS: el mismo SOPInstanceUID
% (o MediaStorageSOPInstanceUID). DROP, cuales quitar; MSGS, uno por cada una, para el REPORT
  drop = false( size( Hs ) );  msgs = {};
  if isempty( Hs ) || ~isfield( Hs , 'Filename' ), return; end
  fn = arrayfun( @( h ) char( h.Filename ) , Hs , 'un' , 0 );
  u = repmat( { '' } , size( Hs ) );
  for q = 1:numel( Hs )
    if isfield( Hs , 'SOPInstanceUID' ) && ischar( Hs(q).SOPInstanceUID ) && ~isempty( strtrim( Hs(q).SOPInstanceUID ) ), u{q} = strtrim( Hs(q).SOPInstanceUID );
    elseif isfield( Hs , 'MediaStorageSOPInstanceUID' ) && ischar( Hs(q).MediaStorageSOPInstanceUID ), u{q} = strtrim( Hs(q).MediaStorageSOPInstanceUID );
    end
  end
  for k = find( bad )
    for r = 1:size( zt{k} , 1 )
      p = zt{k}(r,:);  if any( isnan( p ) ), continue; end
      try, df = char( DS(k).ffiles{ p(1) , p(2) } ); catch, continue; end
      i = find( strcmpi( fn , df ) , 1 );
      if isempty( i ) || isempty( u{i} ) || drop( i ), continue; end
      o = find( strcmp( u , u{i} ) & ~strcmpi( fn , df ) & ~drop , 1 );
      if isempty( o ), continue; end
      drop( i ) = true;
      msgs{end+1} = sprintf( '%s was not read whole, and %s is another copy of it (the same SOPInstanceUID): the damaged one left out, that one used (a damaged copy, e.g. an interrupted copy)' , df , fn{o} ); %#ok<AGROW>
    end
  end
end

function [ keep , msg ] = salvage_( S , zt )
%SALVAGE_  (2026-11-30, la auditoria MI127) una pila con cortes que no se leyeron enteros (ZT, sus
% [z t]; NaN si no se sabe cuales, o si no es 'pixel') se puede escribir SIN los instantes de esos
% cortes si cada uno es una COPIA (el mismo SOPInstanceUID) de un corte que si se leyo entero en
% un instante que se queda, y en esos instantes no hay nada mas que otras copias. KEEP: los
% instantes que quedan ([] si no se puede); MSG, para el REPORT
  keep = [];  msg = '';
  if isempty( zt ) || any( isnan( zt(:) ) ), return; end
  try, I = S.infos; catch, return; end
  if ~iscell( I ) || isempty( I ), return; end
  U = repmat( { '' } , size( I ) );
  for q = 1:numel( I )
    Q = I{q};  if ~isstruct( Q ), continue; end
    if isfield( Q , 'SOPInstanceUID' ) && ischar( Q.SOPInstanceUID ), U{q} = strtrim( Q.SOPInstanceUID );
    elseif isfield( Q , 'MediaStorageSOPInstanceUID' ) && ischar( Q.MediaStorageSOPInstanceUID ), U{q} = strtrim( Q.MediaStorageSOPInstanceUID );
    end
  end
  [ nK , nT ] = size( U );
  B = false( nK , nT );
  for r = 1:size( zt , 1 )
    if zt(r,1) < 1 || zt(r,1) > nK || zt(r,2) < 1 || zt(r,2) > nT, return; end
    B( zt(r,1) , zt(r,2) ) = true;
  end
  D = unique( zt(:,2) ).';  keep = setdiff( 1:nT , D );
  if isempty( keep ), keep = []; return; end
  G = U( : , keep );  G = G( ~B( : , keep ) );                      % los UID de lo que se queda, enteros
  for t = D
    for z = 1:nK
      if isempty( U{z,t} )
        if B(z,t), keep = []; return; end                        % roto y sin UID: no se puede saber de quien es copia
        continue;
      end
      if ~any( strcmp( G , U{z,t} ) ), keep = []; return; end     % no es copia de nada que se quede
    end
  end
  [ z , t ] = find( B );
  msg = sprintf( 'instant(s) %s dropped: the plane(s) %s were not read whole and are copies (the same SOPInstanceUID) of planes read whole; written with those (a damaged copy of a file, e.g. an interrupted copy)' , ...
                 mat2str( D ) , strjoin( arrayfun( @( a , b ) sprintf( '(z %d, t %d)' , a , b ) , z(:).' , t(:).' , 'un' , 0 ) , ' ' ) );
end

function DS = enhancedRescale_( DS , SAFE )
%ENHANCEDRESCALE_  (2026-11-30, la auditoria MI125) DS.dicominfo no lee la cabecera de un
% fichero multi-frame (Enhanced): RescaleSlope / RescaleIntercept / RescaleType viven en
% SharedFunctionalGroupsSequence o en el grupo de cada fotograma > PixelValueTransformationSequence,
% y se perdian. Aqui, de cada fichero multi-frame de cada pila, su dicominfo (con 'Safe', en el
% hijo), y a cada plano lo de su fotograma; write_I3D decide si es comun o por plano
  C = [];  if numel( SAFE ) >= 2, C = SAFE{2}; end
  for k = 1:numel( DS )
    try, Fd = DS(k).xFrames(); catch, continue; end
    if ~any( Fd(:) > 0 ), continue; end
    files = unique( DS(k).ffiles( Fd > 0 ) );
    for q = 1:numel( files )
      di = [];
      try
        if isempty( C ), di = dicominfo( files{q} );
        else
          [ O , E ] = C.run( struct( 'fn' , 'dicominfo' , 'args' , { { files{q} } } , 'nout' , 1 , 'file' , files{q} ) );
          if isempty( E{1} ), di = O{1}{1}; end
        end
      catch
      end
      if ~isstruct( di ), continue; end
      for z = find( strcmp( DS(k).ffiles , files{q} ) & Fd > 0 ).'
        G = {};
        try, G{end+1} = di.PerFrameFunctionalGroupsSequence.( sprintf( 'Item_%d' , Fd(z) ) ).PixelValueTransformationSequence.Item_1; end %#ok<TRYNC>
        try, G{end+1} = di.SharedFunctionalGroupsSequence.Item_1.PixelValueTransformationSequence.Item_1; end %#ok<TRYNC>
        Q = DS(k).infos{z};  if ~isstruct( Q ), Q = struct(); end
        for g = G
          for a = { 'RescaleSlope' , 'RescaleIntercept' , 'RescaleType' }
            if isfield( g{1} , a{1} ) && ~isfield( Q , a{1} ), Q.( a{1} ) = g{1}.( a{1} ); end
          end
        end
        DS(k).infos{z} = Q;
      end
    end
  end
end

function R = toR_( x )
  if isstruct( x ), R = x; else, R = write_I3D( x ); end
end

function R = keepInstants_( R , keep )
%KEEPINSTANTS_  una R con solo los instantes KEEP: data, T, thumbnail (un frame por instante) y
% series.* / planes.* [nK nT]
  nT = numel( R.T );
  ix = repmat( { ':' } , 1 , max( 4 , ndims( R.data ) ) );  ix{4} = keep;
  R.data = R.data( ix{:} );
  R.T = R.T( keep );
  if numel( keep ) > 1 && any( diff( R.T(:) ) <= 0 ), R.T = ( 0:numel( keep ) - 1 ).'; end
  if numel( keep ) == 1, R.T = 0; end
  if isfield( R , 'thumbnail' ) && size( R.thumbnail , 4 ) == nT, R.thumbnail = R.thumbnail( : , : , : , keep ); end
  for g = { 'series' , 'planes' }
    if ~isfield( R.INFO , g{1} ) || ~isstruct( R.INFO.( g{1} ) ), continue; end
    for f = fieldnames( R.INFO.( g{1} ) ).'
      v = R.INFO.( g{1} ).( f{1} );
      if size( v , 2 ) == nT && ndims( v ) == 2, R.INFO.( g{1} ).( f{1} ) = v( : , keep ); end
    end
  end
end


function s = stackname_( S )
%STACKNAME_  'N.descripcion (k x t, primer fichero)' de una pila, para el REPORT
  n = '?';  d = '';
  try, n = sprintf( '%g' , double( S.commonINFO.SeriesNumber(1) ) ); end %#ok<TRYNC>
  try, d = char( S.commonINFO.SeriesDescription ); end                   %#ok<TRYNC>
  s = [ n '.' d ];
  try, f = S.ffiles( ~cellfun( 'isempty' , S.ffiles ) );  if ~isempty( f ), s = sprintf( '%s (%s)' , s , f{1} ); end; end %#ok<TRYNC>
end


function u = uid_( v )
  u = '';  if ischar( v ) || isstring( v ), u = strtrim( char( v ) ); end
end


function O = options_( varargin )
%OPTIONS_  en pares ('T01' , true) o sueltas ('t01'), como DICOMstackCollect
  O = struct( 'threads' , min( 8 , feature( 'numcores' ) ) , 't1' , false , 't01' , false , 'info' , false , 'dropRepeated' , false , ...
              'safe' , ~isdeployed , 'exclude' , { {} } , 'progress' , '' , 'watch' , [] , 'orientationThreshold' , [] , 'alignedThreshold' , [] );
  flags = { 't1' , 't01' , 'info' , 'droprepeated' , 'safe' };
  names = { 't1' , 't01' , 'info' , 'dropRepeated' , 'safe' };
  k = 1;
  while k <= numel( varargin )
    o = varargin{k};
    if ~ischar( o ) && ~isstring( o ), error( 'convert_to_MI3D:input' , 'Option %d is not a name.' , k ); end
    o = lower( char( o ) );  nxt = [];  if k < numel( varargin ), nxt = varargin{k+1}; end
    j = find( strcmp( flags , o ) );
    if ~isempty( j )
      if ( islogical( nxt ) || isnumeric( nxt ) ) && isscalar( nxt ), O.( names{j} ) = logical( nxt ); k = k + 2;   % en par
      else,                                                         O.( names{j} ) = true;          k = k + 1;   % suelta
      end
      continue;
    end
    switch o
      case 'threads', O.threads = nxt;  k = k + 2;
        % hasta 8 (2026-11-30, la medicion de hilos de la auditoria; antes 1024, el tope de DICOMheader):
        % se valida aqui, antes de crear outdir (MI16)
        if ~isnumeric( O.threads ) || ~isscalar( O.threads ) || ~isfinite( O.threads ) || O.threads < 1 || O.threads > 8 || O.threads ~= round( O.threads )
          error( 'convert_to_MI3D:input' , '''Threads'' is an integer from 1 to 8.' );
        end
        O.threads = double( O.threads );
      case { 'orientationthreshold' , 'alignedthreshold' }
        % un numero finito >= 0, antes de crear outdir (2026-12-01, la auditoria LB119; 0 vale
        % desde la ronda 4: en la libreria es un valor valido)
        if k >= numel( varargin ) || ~isnumeric( nxt ) || ~isreal( nxt ) || ~isscalar( nxt ) || ~isfinite( nxt ) || ~( nxt >= 0 )
          error( 'convert_to_MI3D:input' , '''%s'' is a finite number, 0 or greater.' , ...
                 regexprep( o , { '^orientationthreshold$' , '^alignedthreshold$' } , { 'OrientationThreshold' , 'AlignedThreshold' } ) );
        end
        if o(1) == 'o', O.orientationThreshold = double( nxt ); else, O.alignedThreshold = double( nxt ); end
        k = k + 2;
      case 'progress', O.progress = char( nxt );  k = k + 2;
      case 'watch'
        if ~isa( nxt , 'function_handle' ), error( 'convert_to_MI3D:input' , '''Watch'' is a function handle.' ); end
        O.watch = nxt;  k = k + 2;
      case 'exclude', O.exclude = cellstr( nxt );  O.exclude = O.exclude( ~cellfun( @( x ) isempty( strtrim( x ) ) , O.exclude ) );  k = k + 2;
      otherwise, error( 'convert_to_MI3D:input' , 'Unknown option ''%s'' (Threads, T1, T01, Info, DropRepeated, OrientationThreshold, AlignedThreshold, Safe, Exclude, Progress, Watch).' , o );
    end
  end
  O.t1 = O.t1 || O.t01;
end


function R = firstFrame_( R , still )
%FIRSTFRAME_  el primer instante de una R: data, T, series.* / planes.* y involvedSeries;
% y el thumbnail si still (si no, sigue animado)
  nT = numel( R.T );
  if nT <= 1, return; end
  ix = repmat( { ':' } , 1 , max( 4 , ndims( R.data ) ) );  ix{4} = 1;
  R.data = R.data( ix{:} );
  R.T = R.T(1);
  if still && isfield( R , 'thumbnail' ) && ~isempty( R.thumbnail ) && size( R.thumbnail , 4 ) > 1, R.thumbnail = R.thumbnail( : , : , : , 1 ); end
  nK = size( R.data , 3 );
  for g = { 'series' , 'planes' }
    if ~isfield( R.INFO , g{1} ) || ~isstruct( R.INFO.( g{1} ) ), continue; end
    for f = fieldnames( R.INFO.( g{1} ) ).'
      v = R.INFO.( g{1} ).( f{1} );
      if size( v , 1 ) == nK && size( v , 2 ) == nT, R.INFO.( g{1} ).( f{1} ) = v( : , 1 ); end
    end
  end
  % involvedSeries: las series que quedan (su UID esta en la fila)
  if isfield( R.INFO , 'involvedSeries' ) && isfield( R.INFO , 'series' ) && isfield( R.INFO.series , 'SeriesInstanceUID' )
    is = R.INFO.involvedSeries;  if ischar( is ), is = cellstr( is ); end
    u = unique( R.INFO.series.SeriesInstanceUID( ~cellfun( 'isempty' , R.INFO.series.SeriesInstanceUID ) ) );
    if ~isempty( u ) && ~any( contains( is , '~' ) )        % con '~' (de un .i3d) no se puede saber: se dejan
      keep = cellfun( @( r ) any( cellfun( @( x ) contains( r , [ ' ' x ' ' ] ) , u ) ) , is );
      if any( keep ), R.INFO.involvedSeries = is( keep ); end
    end
  end
end


function name = nameH_( H )
%NAMEH_  el nombre de un grupo por sus cabeceras, antes de DICOMstackCollect: Person, la .xPerson
% mas repetida (DICOMstack.personOf); StudyDescription y StudyDate, las primeras que haya
  P = '';  D = '';  d = '';
  x = { H.xPerson };  x = x( cellfun( @( v ) ischar( v ) && ~isempty( v ) , x ) );
  if ~isempty( x ), [ ux , ~ , ix ] = unique( x , 'stable' );  P = ux{ mode( ix ) }; end
  for k = 1:numel( H )
    v = H(k).StudyDescription;  if isempty( D ) && ischar( v ), D = strtrim( v ); end
    v = H(k).StudyDate;         if isempty( d ) && ischar( v ), d = strtrim( v ); end
  end
  name = name_( P , D , d );
end

function name = nameDS_( S )
% el nombre por la pila (el grupo de los ilegibles, si diera alguna)
  P = '';  D = '';  d = '';
  try, P = strtrim( char( S.Person ) ); end %#ok<TRYNC>
  try, D = strtrim( char( S.StudyDescription ) ); end %#ok<TRYNC>
  try, d = char( S.StudyDate ); end %#ok<TRYNC>
  name = name_( P , D , d );
end

function name = name_( P , D , d )
%NAME_  <Person>.<StudyDescription>, como un nombre de fichero (fixfilename), sin .mi3d
  date = 'unknownDate';
  if numel( d ) >= 8 && all( isstrprop( d(1:8) , 'digit' ) ), date = sprintf( '%s-%s-%s' , d(1:4) , d(5:6) , d(7:8) ); end
  if isempty( P ) || isempty( regexprep( P , '^Pid|[_\-\s]' , '' ) ), P = 'unknownPerson'; end     % 'Pid_-_-_': nada
  if isempty( D ) || startsWith( D , 'unknown_' ), D = [ 'unknownStudy_' date ]; end
  P = regexprep( P , '[\\/:]' , '-' );  D = regexprep( D , '[\\/:]' , '-' );        % fixfilename los toma por separadores de ruta
  [ ~ , name ] = fileparts( fixfilename( sprintf( '%s.%s.mi3d' , P , D ) ) );     % fixfilename da una ruta completa; sin .mi3d
end
