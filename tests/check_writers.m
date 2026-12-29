function check_writers( outdir )
%CHECK_WRITERS   write_I3D / write_MI3D / convert_to_MI3D, campo a campo, contra lo que se les dio
%
%   check_writers
%   check_writers( outdir )      los ficheros SE QUEDAN en outdir (vacio o nuevo)
%
% (2026-11-30, la auditoria TS115: de write_I3D.m sobrevivian 10 de 16 mutaciones y de
% write_MI3D.m 6 de 8, porque los checks escribian con la DLL por calllib y write_I3D solo se
% ejercitaba de rebote; y el recuento de fallos de convert_to_MI3D y el borrado de la reserva
% no los ejecutaba ningun test.) Aqui, con write_I3D y write_MI3D y releido con read_I3D /
% read_MI3D:
%   R1  una R con todo: series.SeriesNumber con un hueco (NaN: 'nan', desde 2026-12-02; antes texto
%       con ""), planes.TriggerTime con un NaN ('nan'), planes.RescaleSlope / RescaleIntercept distintos por plano (MI115), textos
%       con blancos al principio y al final (se guardan TAL CUAL) y con saltos de linea y
%       tabuladores (vuelven identicos, por JSON: MI105), un numerico todo NaN (no se escribe),
%       un vector de 25 numeros, una secuencia (struct), un Private_ de 300 numeros (OMITTED),
%       miniatura RGB de un instante ({r c 3 1}: MI124)
%       (2026-11-30, la auditoria MI106: AllNaN no es un atributo DICOM, y en una R dada un NaN se
%       escribe y vuelve; un atributo DICOM todo NaN, SliceLocation, no se escribe)
%   R2  data logical (DF112), y una miniatura de 60 frames (se escriben 50: DF126)
%   R3  (2026-11-30, la auditoria MI122) enteros y reales segun el VR: SeriesNumber, Rows (IS, US)
%       sin '.0', SliceThickness y PixelSpacing (DS) con '.0', y las filas de series.SeriesNumber
%       sin '.0' y de planes.TriggerTime con '.0'
%   R4  (2026-11-30, la auditoria MI106) lo que no es un atributo DICOM vuelve IDENTICO: int64 de
%       mas de 2^53, columna, matriz, logical, single, uint8, complejo, Inf, texto con salto de
%       linea, matriz de char, cellstr columna y de uno, cell mixto, struct y struct array, string;
%       un datetime va a LOST con su clave y el resto del fichero se escribe
%   R5  (2026-12-01, la auditoria DF110) ruido uint16 de 16 bits completos: se escribe (antes
%       'CharLS: The destination buffer is too small'), vuelve identico y su bloque es <zlib>
%   R6  (2026-12-01, la auditoria DF120) un '$' en textos de info.* (uno, una fila, un cellstr):
%       vuelve tal cual, escrito '$$' UNA vez (sin '$$$$'); planes.Filename con $DICOMDIR$ (la
%       plantilla) vuelve resuelto; NaN e Inf en una fila de numeros vuelven
%   R8  (2026-12-02, ronda 5 de DF120) un plano sin valor en una lista NUMERICA por plano
%       (SeriesNumber, TriggerTime, RescaleSlope / RescaleIntercept) se escribe 'nan' y vuelve NaN
%       (enteros sin '.0'); una de texto sigue con ""; un cell de un fichero de antes ("" en los
%       huecos de una lista de numeros) se reescribe con 'nan'
%   R9  (2026-12-28, la auditoria ZD102) los campos de R.INFO.series y R.INFO.planes que no son los
%       nueve conocidos: por plano (numeros con NaN, textos) y cualquier otra cosa, vuelven; con un
%       solo plano tambien; lo que no se puede escribir, a LOST; planes que no es un struct, a LOST.
%       Y write_I3D no usa reorderstructure, que era de mTools (ZD109)
%   R7  (2026-12-01, la auditoria DF104) R.registration (target y transformation) vuelve igual;
%       sin ella, R.registration no esta; mal dada, write_I3D:registration. Y en un .mi3d: el
%       del contenedor ('Registration' de write_MI3D, tercer resultado de read_MI3D) y el de
%       un miembro
%   MI3D  tres miembros con SeriesNumber 7, 2, 5: read_MI3D los devuelve en ese orden, y la nota
%       de cada uno (las columnas numero, descripcion, fecha y hora de write_MI3D) en la cabecera
%   CONVERT  convert_to_MI3D de dos series (SeriesNumber 9 y 3, en ese orden en disco): los
%       miembros por SeriesNumber; y una carpeta con UN corte truncado: failed = 1, REPORT
%       'stack', ningun .mi3d (la reserva de 0 bytes borrada) y un 'reserve'/'release' en el
%       progreso
% Lanza si algo falla. Necesita en el path lo de mTools que usa convert_to_MI3D (DICOMstackCollect).
%
% See also check_convert, check_convert_cli, write_I3D, write_MI3D.

  here = fileparts( mfilename( 'fullpath' ) );
  addpath( fullfile( here , '..' , 'matlab' ) );
  cs0 = feature( 'DefaultCharacterSet' );  feature( 'DefaultCharacterSet' , 'UTF-8' );
  RC = onCleanup( @() feature( 'DefaultCharacterSet' , cs0 ) ); %#ok<NASGU>
  if nargin && ~isempty( outdir )
    if isfolder( outdir ) && numel( dir( outdir ) ) > 2, error( 'check_writers:outdir' , '%s is not empty.' , outdir ); end
    if ~isfolder( outdir ), mkdir( outdir ); end
    dn = outdir;
  else
    dn = tempname;  mkdir( dn );  CLEAN = onCleanup( @() rmdir( dn , 's' ) );  %#ok<NASGU>
  end
  w0 = warning( 'off' , 'backtrace' );  RW = onCleanup( @() warning( w0 ) );  %#ok<NASGU>
  fails = {};
  function chk( ok , what , varargin )
    if ok, fprintf( '  ok    %s\n' , what ); else, fails{end+1} = [ what ': ' sprintf( varargin{:} ) ]; fprintf( '  FAIL  %s  %s\n' , what , sprintf( varargin{:} ) ); end
  end

  % ---- R1
  nK = 3;  nT = 2;
  R = struct();
  R.X = ( 0:5 ).' * 0.5;  R.Y = ( 0:3 ).' * 0.5;  R.Z = [ 0 ; 2.5 ; 5 ];  R.T = [ 0 ; 30 ];
  R.SpatialTransform = [ 1 0 0 -10 ; 0 1 0 20 ; 0 0 1 3.5 ; 0 0 0 1 ];
  R.data = int16( reshape( 1:6*4*nK*nT , 6 , 4 , nK , nT ) - 50 );
  R.thumbnail = uint8( reshape( mod( 1:4*5*3 , 251 ) , 4 , 5 , 3 ) );          % RGB de un instante
  R.INFO = struct();
  R.INFO.PlaneName = 'AX';
  R.INFO.ProtocolName = '  padded both sides  ';
  R.INFO.ImageComments = sprintf( 'line one\r\nline two\ttabbed' );
  R.INFO.AllNaN = NaN( 1 , 3 );                                                % no es DICOM: se escribe (MI106)
  R.INFO.SliceLocation = NaN;                                                  % DICOM todo NaN: sin valor, no se escribe
  R.INFO.PatientBirthDate = '19700101';                                       % no esta en ATTS_VISIBLES: a la parte <folded>
  R.INFO.WindowCenter = ( 1:25 ).' / 4;                                         % 25 valores de un atributo DICOM: JSON
  R.INFO.ReferencedImageSequence = struct( 'Item_1' , struct( 'ReferencedSOPClassUID' , '1.2.840.10008.5.1.4.1.1.4' , 'ReferencedSOPInstanceUID' , '1.2.3.4' ) );
  R.INFO.Private_0029_1011 = 1:300;
  R.INFO.series = struct( 'SeriesNumber' , [ 4 4 4 ; 4 NaN 4 ].' , 'SeriesDescription' , { repmat( { 'cine' } , nK , nT ) } );
  R.INFO.planes = struct( 'TriggerTime' , [ 0 0 NaN ; 30 30 30 ].' , 'RescaleSlope' , [ 1 2 0.5 ; 1 2 0.5 ].' , 'RescaleIntercept' , [ -1024 -1000 0 ; -1024 -1000 0 ].' );
  f1 = fullfile( dn , 'r1.i3d' );
  [ ~ , lost , omitted ] = write_I3D( R , f1 );
  chk( isempty( lost ) , 'R1: nothing lost' , '%s' , strjoin( lost , ' | ' ) );
  chk( numel( omitted ) == 1 && contains( omitted{1} , 'Private_0029_1011' ) , 'R1: the 300-value private attribute is OMITTED (said, not lost)' , '%s' , strjoin( omitted , ' | ' ) );
  Q = read_I3D( f1 );
  chk( isequal( Q.data , R.data ) && isa( Q.data , 'int16' ) , 'R1: data' , '' );
  chk( isequal( Q.X , R.X ) && isequal( Q.Y , R.Y ) && isequal( Q.Z , R.Z ) && isequal( Q.T , R.T ) , 'R1: grids' , '' );
  chk( isequal( Q.SpatialTransform , R.SpatialTransform ) , 'R1: transform' , '' );
  chk( isequal( size( Q.thumbnail , 1:4 ) , [ 4 5 3 1 ] ) && isequal( Q.thumbnail , R.thumbnail ) , 'R1: RGB thumbnail of one instant, {r c 3 1}' , 'size %s' , mat2str( size( Q.thumbnail ) ) );
  head = header_( f1 );
  chk( contains( head , '{4 5 3 1}' ) , 'R1: the thumbnail descriptor says {4 5 3 1} (MI124)' , '' );
  chk( strcmp( Q.INFO.ProtocolName , R.INFO.ProtocolName ) , 'R1: a text with blanks around it, as it is (MI105)' , '''%s''' , Q.INFO.ProtocolName );
  chk( strcmp( Q.INFO.ImageComments , R.INFO.ImageComments ) , 'R1: a text with CR LF TAB comes back identical (MI105)' , '''%s''' , strrep( Q.INFO.ImageComments , newline , '\n' ) );
  chk( strcmp( Q.INFO.PatientBirthDate , '19700101' ) , 'R1: an info.* of the folded part' , '' );
  chk( isfield( Q.INFO , 'AllNaN' ) && isequaln( Q.INFO.AllNaN , NaN( 1 , 3 ) ) , 'R1: an all-NaN number of a given R comes back (MI106)' , '' );
  chk( ~isfield( Q.INFO , 'SliceLocation' ) , 'R1: an all-NaN DICOM attribute is not written' , '' );
  chk( isequal( double( Q.INFO.WindowCenter(:) ) , R.INFO.WindowCenter(:) ) , 'R1: 25 numbers' , '%s' , mat2str( Q.INFO.WindowCenter ) );
  chk( isequal( Q.INFO.ReferencedImageSequence , R.INFO.ReferencedImageSequence ) , 'R1: a sequence (struct)' , '' );
  sn = Q.INFO.series.SeriesNumber;   % (2026-12-02, ronda 5 de DF120) los huecos de una lista NUMERICA por plano: 'nan', no texto ""
  hs = regexprep( head , '[ ]*#[^\n]*' , '' );
  chk( isnumeric( sn ) && isequaln( sn , R.INFO.series.SeriesNumber ) && ~isempty( regexp( hs , 'info\.series\.SeriesNumber\s*= 4\n\s+4\n\s+4\n\s+4\n\s+nan\n\s+4\n' , 'once' ) ) , ...
       'R1: series.SeriesNumber with a hole: numbers, nan in the hole, integers without .0 (IS, MI122)' , '%s' , evalc( 'disp(sn)' ) );
  tt = Q.INFO.planes.TriggerTime;
  chk( isnumeric( tt ) && isequaln( tt , R.INFO.planes.TriggerTime ) && ~isempty( regexp( hs , 'info\.planes\.TriggerTime\s*= 0\.0\n\s+0\.0\n\s+nan\n\s+30\.0\n' , 'once' ) ) , ...
       'R1: planes.TriggerTime with a NaN: nan in the hole, back NaN' , '%s' , evalc( 'disp(tt)' ) );
  chk( iscell( Q.INFO.series.SeriesDescription ) && all( strcmp( Q.INFO.series.SeriesDescription(:) , 'cine' ) ) , 'R1: a text list stays text' , '' );
  chk( isequal( double( Q.INFO.planes.RescaleSlope ) , R.INFO.planes.RescaleSlope ) && isequal( double( Q.INFO.planes.RescaleIntercept ) , R.INFO.planes.RescaleIntercept ) , ...
       'R1: planes.RescaleSlope / RescaleIntercept per plane (MI115)' , '' );
  chk( contains( head , 'header = <folded' ) && startsWith( head , 'I3D01' ) && contains( head , ' crc0 ' ) , 'R1: the format of 2026-11-30: I3D01, <folded>, crc0' , '' );

  % ---- R2: logical, 60 frames de miniatura
  R2 = R;  R2.INFO = struct( 'PlaneName' , 'COR' );
  R2.data = logical( mod( reshape( 1:6*4*nK*nT , 6 , 4 , nK , nT ) , 3 ) == 0 );
  R2.thumbnail = uint8( repmat( reshape( 1:60 , 1 , 1 , 1 , 60 ) , 4 , 5 ) );
  f2 = fullfile( dn , 'r2.i3d' );
  [ R2w , lost ] = write_I3D( R2 , f2 );  %#ok<ASGLU>
  Q2 = read_I3D( f2 );
  chk( islogical( Q2.data ) && isequal( Q2.data , R2.data ) , 'R2: logical data (DF112)' , 'class %s' , class( Q2.data ) );
  want = unique( round( linspace( 1 , 60 , 50 ) ) );
  chk( isequal( size( Q2.thumbnail , 4 ) , 50 ) && isequal( squeeze( Q2.thumbnail( 1 , 1 , 1 , : ) ).' , uint8( want ) ) , 'R2: a 60-frame thumbnail keeps 50 (DF126)' , 'frames %d' , size( Q2.thumbnail , 4 ) );

  % ---- R9: los demas campos de series y planes (ZD102)
  R9 = R;  R9.INFO = struct( 'PlaneName' , 'AX' );
  R9.INFO.series = struct( 'SeriesNumber' , repmat( 7 , nK , nT ) , 'EchoNumbers' , [ 1 1 1 ; 2 2 NaN ].' , 'Operator' , { { 'a' , 'b' , '' ; 'c $1' , 'd' , 'e' }.' } , 'Note' , 'one text' );
  R9.INFO.planes = struct( 'TriggerTime' , [ 0 0 0 ; 30 30 30 ].' , 'Score' , [ 0.5 1.5 2.5 ; 3 4 NaN ].' , 'Good' , logical( [ 1 0 1 ; 0 1 1 ].' ) , ...
                           'Table' , magic( 4 ) , 'Extra' , struct( 'a' , 1 , 'b' , 'x' ) , 'Lines' , { { sprintf( 'l1\nl2' ) , 'y' , 'z' ; 'u' , 'v' , 'w' }.' } , 'When' , datetime( 2020 , 1 , 1 ) );
  f9 = fullfile( dn , 'r9.i3d' );
  [ ~ , ~ , lost ] = evalc( 'write_I3D( R9 , f9 )' );
  Q9 = read_I3D( f9 );
  for g = { 'series' , 'planes' }
    for k = setdiff( fieldnames( R9.INFO.( g{1} ) ).' , { 'When' } )
      chk( isfield( Q9.INFO.( g{1} ) , k{1} ) && isequaln( Q9.INFO.( g{1} ).( k{1} ) , R9.INFO.( g{1} ).( k{1} ) ) && isa( Q9.INFO.( g{1} ).( k{1} ) , class( R9.INFO.( g{1} ).( k{1} ) ) ) , [ 'R9: ' g{1} '.' k{1} ' comes back (ZD102)' ] , '' );
    end
  end
  chk( numel( lost ) == 1 && contains( lost{1} , 'planes.When' ) , 'R9: what cannot be written (a datetime) is in LOST' , '%s' , strjoin( lost , ' | ' ) );
  R9.data = R9.data( : , : , 1 , 1 );  R9.Z = R9.Z(1);  R9.T = R9.T(1);  if isfield( R9 , 'thumbnail' ), R9 = rmfield( R9 , 'thumbnail' ); end
  R9.INFO.series = struct( 'Operator' , { { 'a' } } , 'Count' , 3 );  R9.INFO.planes = struct( 'Table' , magic( 4 ) , 'Note' , 'one text' );
  [ ~ , ~ , lost ] = evalc( 'write_I3D( R9 , f9 )' );  Q9 = read_I3D( f9 );
  chk( isempty( lost ) && isequal( Q9.INFO.series.Operator , { 'a' } ) && isequal( Q9.INFO.series.Count , 3 ) && isequal( Q9.INFO.planes.Table , magic( 4 ) ) && isequal( Q9.INFO.planes.Note , 'one text' ) , 'R9: with a single plane too' , '%s' , strjoin( lost , ' | ' ) );
  R9.INFO.planes = [ 1 2 3 ];
  [ ~ , ~ , lost ] = evalc( 'write_I3D( R9 , f9 )' );  Q9 = read_I3D( f9 );
  chk( numel( lost ) == 1 && contains( lost{1} , 'info.planes' ) && isequal( Q9.data , R9.data ) , 'R9: planes that is not a struct: in LOST, the rest written' , '%s' , strjoin( lost , ' | ' ) );
  src = regexprep( fileread( which( 'write_I3D' ) ) , '%[^\n]*' , '' );
  chk( ~contains( src , 'reorderstructure' ) , 'R9: write_I3D does not call reorderstructure of mTools (ZD109)' , '' );

  % ---- R3: enteros y reales segun el VR (MI122)
  R3 = R;  R3.INFO = struct( 'PlaneName' , 'AX' , 'SeriesNumber' , 7 , 'Rows' , uint16( 6 ) , 'SliceThickness' , 8 , 'PixelSpacing' , [ 0.5 0.5 ] , 'xMine' , 3 );
  R3.INFO.series = struct( 'SeriesNumber' , repmat( 7 , nK , nT ) );
  R3.INFO.planes = struct( 'TriggerTime' , repmat( [ 0 40 ] , nK , 1 ) );
  f3 = fullfile( dn , 'r3.i3d' );
  write_I3D( R3 , f3 );
  h3 = [ header_( f3 ) , hidden_( f3 ) ];                                     % xMine va a la parte <folded>
  has = @( re ) ~isempty( regexp( h3 , re , 'once' , 'lineanchors' ) );
  chk( has( '^info\.SeriesNumber = 7\s*$' ) && has( '^info\.Rows = 6\s*$' ) , 'R3: IS / US without .0 (SeriesNumber = 7, Rows = 6)' , '%s' , h3 );
  chk( has( '^info\.SliceThickness = 8\.0\s*$' ) && has( '^info\.PixelSpacing = 0\.5 0\.5\s*$' ) && has( '^info\.xMine = 3\.0\s*$' ) , 'R3: DS and no VR with .0 (SliceThickness = 8.0, xMine = 3.0)' , '%s' , h3 );
  chk( has( '^info\.series\.SeriesNumber\s*= 7\s*(#.*)?$' ) && has( '^info\.planes\.TriggerTime\s*= 0\.0\s*(#.*)?$' ) && has( '^\s+40\.0\s*(#.*)?$' ) , 'R3: rows: series.SeriesNumber 7, planes.TriggerTime 0.0 / 40.0' , '%s' , h3 );
  Q3 = read_I3D( f3 );
  chk( isequal( Q3.INFO.SeriesNumber , 7 ) && isequal( Q3.INFO.SliceThickness , 8 ) && isequal( Q3.INFO.planes.TriggerTime , R3.INFO.planes.TriggerTime ) , 'R3: read back as numbers' , '' );

  % ---- R4: lo que no es DICOM, identico (MI106)
  R4 = R;  R4.INFO = struct( 'PlaneName' , 'AX' );
  V4 = { int64( 9007199254740993 ) , ( 1:4 ).' , magic( 3 ) , true , single( 0.1 ) , uint8( [ 1 2 3 ] ) , 1 + 2i , [ 1 Inf -Inf ] , sprintf( 'uno\ndos' ) , ...
         [ 'abc' ; 'def' ] , { 'a' ; 'bb' } , { 'solo' } , { 1 , 'a' } , struct( 'p' , 1 , 'q' , 'x' ) , struct( 'p' , { 1 , 2 } ) , "hola" , -0 , '' };
  for q = 1:numel( V4 ), R4.INFO.( sprintf( 'v%02d' , q ) ) = V4{q}; end
  R4.INFO.when = datetime( 2020 , 1 , 1 );
  R4.INFO.after = 2;
  f4 = fullfile( dn , 'r4.i3d' );
  [ ~ , lost4 ] = write_I3D( R4 , f4 );
  Q4 = read_I3D( f4 );
  bad = {};
  for q = 1:numel( V4 )
    k = sprintf( 'v%02d' , q );
    if ~isfield( Q4.INFO , k ) || ~strcmp( class( Q4.INFO.( k ) ) , class( V4{q} ) ) || ~isequal( size( Q4.INFO.( k ) ) , size( V4{q} ) ) || ~isequaln( Q4.INFO.( k ) , V4{q} ), bad{end+1} = k; end %#ok<AGROW>
  end
  chk( isempty( bad ) , 'R4: values that are not DICOM attributes come back identical (MI106)' , 'not identical: %s' , strjoin( bad , ' ' ) );
  chk( isequal( typecast( Q4.INFO.v17 , 'uint64' ) , typecast( -0 , 'uint64' ) ) , 'R4: -0 keeps its sign' , '' );
  chk( numel( lost4 ) == 1 && contains( lost4{1} , 'info.when' ) && isequal( Q4.INFO.after , 2 ) , 'R4: a datetime goes to LOST, with its key, and the file is written' , '%s' , strjoin( lost4 , ' | ' ) );

  % ---- MI3D: tres miembros, en el orden dado, con sus notas
  M = cell( 1 , 3 );  sns = [ 7 2 5 ];
  for m = 1:3
    Rm = R;  Rm.INFO = struct( 'PlaneName' , 'AX' , 'StudyDescription' , 'Study W' );
    Rm.INFO.series = struct( 'SeriesNumber' , repmat( sns(m) , nK , nT ) , 'SeriesDescription' , { repmat( { sprintf( 'desc %d' , sns(m) ) } , nK , nT ) } );
    Rm.INFO.involvedSeries = sprintf( ' %d.''desc %d''  2020-01-0%d 10:0%d:00  1.2.3.%d  (6 files)' , sns(m) , sns(m) , m , m , sns(m) );
    M{m} = Rm;
  end
  fm = fullfile( dn , 'm.mi3d' );
  write_MI3D( M , fm );
  [ Rs , tags ] = read_MI3D( fm );
  chk( numel( Rs ) == 3 && all( arrayfun( @( m ) isequal( Rs{m}.data , R.data ) , 1:3 ) ) , 'MI3D: 3 members, data' , '' );
  chk( isequal( cellfun( @( r ) str2double( r.INFO.series.SeriesNumber(1) ) , Rs ) , sns ) || isequal( cellfun( @( r ) double( r.INFO.series.SeriesNumber(1) ) , Rs ) , sns ) , 'MI3D: the members in the order given' , '' );
  chk( numel( tags ) == 3 && contains( tags{1} , '007.desc 7' ) , 'MI3D: tags NNN.description' , '%s' , strjoin( tags , ' | ' ) );
  hm = header_( fm );
  % las notas: numero, descripcion, fecha (hay mas de un dia) y hora, en ese orden
  chk( ~isempty( regexp( hm , '#  i3d\(1\)\s+7\s+desc 7\s+2020-01-01 10:01:00' , 'once' ) ) && ~isempty( regexp( hm , '#  i3d\(3\)\s+5\s+desc 5\s+2020-01-03 10:03:00' , 'once' ) ) , ...
       'MI3D: the note of each member, number / description / date / time' , '%s' , hm );

  % ---- R5: ruido de 16 bits completos (DF110): JPEG-LS no puede, el bloque va en zlib
  R5 = R;  R5.INFO = struct( 'PlaneName' , 'AX' );
  rng( 110 );  R5.data = uint16( randi( [ 0 65535 ] , [ 64 48 3 ] ) );  R5.X = ( 0:63 ).';  R5.Y = ( 0:47 ).';  R5.Z = ( 0:2 ).';  R5.T = 0;
  f5 = fullfile( dn , 'r5.i3d' );
  e5 = '';  try, write_I3D( R5 , f5 ); catch E, e5 = E.message; end
  chk( isempty( e5 ) , 'R5: full-range uint16 noise is written (DF110)' , '%s' , e5 );
  if isempty( e5 )
    Q5 = read_I3D( f5 );  h5 = header_( f5 );
    chk( isequal( Q5.data , R5.data ) && ~isempty( regexp( h5 , '(?m)^data\S* = <zlib\s+uint16 @\d+:\d+ shuffle' , 'once' ) ) && isempty( strfind( h5 , '<jpegls' ) ) , ...
         'R5: identical, and its block is <zlib ... shuffle>' , '%s' , h5 );
  end

  % ---- R6: '$' en los textos, la plantilla de planes.Filename, NaN e Inf (DF120)
  R6 = R;  R6.INFO = struct( 'PlaneName' , 'AX' , 'ProtocolName' , 'US$ 5' , 'xCost' , 'a$b$$c' , 'xList' , { { 'p$' , '$q' } } , 'xNum' , [ 1 NaN Inf -Inf ] );
  d6 = fullfile( dn , 'dcm$dir' );
  R6.INFO.planes = struct( 'Filename' , { reshape( arrayfun( @( q ) fullfile( d6 , sprintf( 'p%d$.dcm' , q ) ) , 1:nK*nT , 'un' , 0 ) , nK , nT ) } );
  f6 = fullfile( dn , 'r6.i3d' );
  [ ~ , lost6 ] = write_I3D( R6 , f6 );
  h6 = [ header_( f6 ) , hidden_( f6 ) ];
  Q6 = read_I3D( f6 );
  chk( isempty( lost6 ) , 'R6: nothing lost' , '%s' , strjoin( lost6 , ' | ' ) );
  chk( strcmp( Q6.INFO.ProtocolName , 'US$ 5' ) && strcmp( Q6.INFO.xCost , 'a$b$$c' ) && isequal( Q6.INFO.xList , { 'p$' , '$q' } ) , 'R6: a $ in a text, a row of texts: back as given' , '%s | %s' , Q6.INFO.ProtocolName , Q6.INFO.xCost );
  chk( contains( h6 , '"US$$ 5"' ) && contains( h6 , '"a$$b$$$$c"' ) && ~contains( h6 , '"US$$$$ 5"' ) , 'R6: written $$ once (the DLL doubles it, write_I3D no longer)' , '%s' , h6 );
  fnq = Q6.INFO.planes.Filename;
  chk( iscell( fnq ) && strcmp( fnq{1} , R6.INFO.planes.Filename{1} ) && strcmp( fnq{end} , R6.INFO.planes.Filename{end} ) && contains( h6 , '"$DICOMDIR$' ) && contains( h6 , 'p1$$.dcm"' ) , ...
       'R6: planes.Filename, a template with $DICOMDIR$ and a $ in the name, back resolved' , '%s' , evalc( 'disp(fnq)' ) );
  chk( isequaln( Q6.INFO.xNum , [ 1 NaN Inf -Inf ] ) && contains( h6 , '1.0 nan inf -inf' ) , 'R6: NaN and Inf in a row of numbers: nan inf -inf, and back' , '%s' , mat2str( Q6.INFO.xNum ) );

  % ---- R8 (2026-12-02, ronda 5 de DF120): los huecos de las listas NUMERICAS por plano son 'nan';
  % los de las de texto siguen ""; y un fichero de ANTES (huecos "" en una lista de numeros, que
  % read_I3D da como cell) se reescribe con 'nan'
  R8 = R;  R8.INFO = struct( 'PlaneName' , 'AX' );
  R8.INFO.series = struct( 'SeriesNumber' , { { '4' , '4' , '4' ; '' , '5' , '5' }.' } , 'SeriesDescription' , { { 'a' , '' , 'a' ; 'b' , 'b' , 'b' }.' } );
  R8.INFO.planes = struct( 'RescaleSlope' , [ 1 1 1 ; 2 NaN 2 ].' , 'RescaleIntercept' , [ 0 0 0 ; -1024 -1024 NaN ].' , 'TriggerTime' , { { '0.0' , '' , '0.0' ; '30.0' , '30.0' , '30.0' }.' } , 'RescaleType' , { { 'HU' , '' , 'HU' ; 'HU' , 'HU' , 'HU' }.' } );
  f8 = fullfile( dn , 'r8.i3d' );
  [ ~ , lost8 ] = write_I3D( R8 , f8 );
  Q8 = read_I3D( f8 );  h8 = regexprep( [ header_( f8 ) , hidden_( f8 ) ] , '[ ]*#[^\n]*' , '' );
  chk( isempty( lost8 ) , 'R8: nothing lost' , '%s' , strjoin( lost8 , ' | ' ) );
  chk( isequaln( Q8.INFO.series.SeriesNumber , [ 4 4 4 ; NaN 5 5 ].' ) && ~isempty( regexp( h8 , 'info\.series\.SeriesNumber\s*= 4\n\s+4\n\s+4\n\s+nan\n\s+5\n' , 'once' ) ) , ...
       'R8: an old file''s SeriesNumber ("" in a hole) rewritten as numbers, nan in the hole, no .0' , '%s' , evalc( 'disp(Q8.INFO.series.SeriesNumber)' ) );
  chk( isequaln( Q8.INFO.planes.TriggerTime , [ 0 NaN 0 ; 30 30 30 ].' ) , 'R8: an old file''s TriggerTime ("" in a hole): back NaN' , '%s' , evalc( 'disp(Q8.INFO.planes.TriggerTime)' ) );
  chk( isequaln( Q8.INFO.planes.RescaleSlope , R8.INFO.planes.RescaleSlope ) && isequaln( Q8.INFO.planes.RescaleIntercept , R8.INFO.planes.RescaleIntercept ) && ...
       ~isempty( regexp( h8 , 'info\.planes\.RescaleSlope\s*= 1\.0\n\s+1\.0\n\s+1\.0\n\s+2\.0\n\s+nan\n\s+2\.0\n' , 'once' ) ) , ...
       'R8: RescaleSlope / RescaleIntercept with a hole: nan (reals), back NaN' , '' );
  chk( isequal( Q8.INFO.series.SeriesDescription , R8.INFO.series.SeriesDescription ) && isequal( Q8.INFO.planes.RescaleType , R8.INFO.planes.RescaleType ) && ...
       ~isempty( regexp( h8 , 'info\.series\.SeriesDescription\s*= "a"\n\s+""\n' , 'once' ) ) , 'R8: a text list keeps "" in its hole' , '%s' , evalc( 'disp(Q8.INFO.series.SeriesDescription)' ) );

  % ---- R7: el corregistro (DF104)
  G = [ 1 0 0 10.5 ; 0 cosd(30) -sind(30) -2 ; 0 sind(30) cosd(30) 3.25 ; 0 0 0 1 ];
  R7 = R;  R7.INFO = struct( 'PlaneName' , 'AX' );  R7.registration = struct( 'target' , 'study 2, "Pérez" 2026-11-30' , 'transformation' , G );
  f7 = fullfile( dn , 'r7.i3d' );
  write_I3D( R7 , f7 );
  Q7 = read_I3D( f7 );  h7 = header_( f7 );
  chk( isfield( Q7 , 'registration' ) && strcmp( Q7.registration.target , R7.registration.target ) && isequal( Q7.registration.transformation , G ) , ...
       'R7: R.registration (target, transformation) back identical' , '' );
  chk( ~isempty( regexp( h7 , '(?m)^registration\.transformation = 1\.0 [^\n]*\n {30}0\.0 [^\n]*\n {30}0\.0 [^\n]*\n# ' , 'once' ) ) , 'R7: written as transform: 3 aligned rows and the rotation comment' , '%s' , h7 );
  chk( ~isfield( read_I3D( f1 ) , 'registration' ) , 'R7: a file without it: no R.registration' , '' );
  R7b = R7;  R7b.registration = struct( 'target' , 'only the target' );
  write_I3D( R7b , fullfile( dn , 'r7b.i3d' ) );  Q7b = read_I3D( fullfile( dn , 'r7b.i3d' ) );
  chk( isequal( fieldnames( Q7b.registration ) , { 'target' } ) , 'R7: only the target: only .target' , '' );
  id7 = {};
  for bad7 = { struct( 'transformation' , [ G(1:3,:) ; 0 0 1 1 ] ) , struct( 'transformation' , G(1:3,:) ) , struct( 'transformation' , [ NaN G(1,2:end) ; G(2:4,:) ] ) , struct( 'target' , 3 ) , struct( 'other' , 1 ) }
    R7c = R7;  R7c.registration = bad7{1};  q = '';
    try, write_I3D( R7c , fullfile( dn , 'r7c.i3d' ) ); catch E, q = E.identifier; end
    id7{end+1} = q; %#ok<AGROW>
  end
  chk( all( strcmp( id7 , 'write_I3D:registration' ) ) , 'R7: a bad registration: write_I3D:registration' , '%s' , strjoin( id7 , ' ' ) );
  fm7 = fullfile( dn , 'r7.mi3d' );
  R7m = R7;  R7m.registration = struct( 'target' , 'member 2' );
  write_MI3D( { R2 , R7m } , fm7 , 'Registration' , struct( 'target' , 'atlas' , 'transformation' , G ) );
  [ Rs7 , ~ , G7 ] = read_MI3D( fm7 );
  chk( isstruct( G7 ) && strcmp( G7.target , 'atlas' ) && isequal( G7.transformation , G ) && ~isfield( Rs7{1} , 'registration' ) && strcmp( Rs7{2}.registration.target , 'member 2' ) , ...
       'R7: .mi3d: the container''s (write_MI3D ''Registration'', read_MI3D 3rd output) and a member''s' , '' );
  [ ~ , ~ , G0 ] = read_MI3D( fullfile( dn , 'm.mi3d' ) );
  chk( isempty( G0 ) , 'R7: a .mi3d without it: []' , '' );

  % ---- CONVERT: orden por SeriesNumber, y un estudio sin ninguna pila entera
  if isempty( which( 'DICOMstackCollect' ) )
    fprintf( '  (convert_to_MI3D: DICOMstackCollect is not on the path, the CONVERT cases are not run)\n' );
    fails{end+1} = 'CONVERT: DICOMstackCollect is not on the path';
  else
    in = fullfile( dn , 'conv' , 'in' );
    series_( fullfile( in , 'a' ) , 9 , '2.25.9001' );  series_( fullfile( in , 'b' ) , 3 , '2.25.9001' );
    out = fullfile( dn , 'conv' , 'out' );
    [ ~ , f , failed ] = evalc( 'convert_to_MI3D( in , out , ''Threads'' , 1 , ''Safe'' , false )' );
    ok = numel( f ) == 1 && failed == 0;
    if ok, Rc = read_MI3D( f{1} , 'Data' , 'none' );  s = cellfun( @( r ) double( r.INFO.SeriesNumber ) , Rc );  ok = isequal( s , [ 3 9 ] ); else, s = []; end
    chk( ok , 'CONVERT: the members by SeriesNumber' , '%d files, failed %d, SeriesNumber %s' , numel( f ) , failed , mat2str( s ) );
    in2 = fullfile( dn , 'conv' , 'trunc' );  out2 = fullfile( dn , 'conv' , 'out2' );  prog = fullfile( dn , 'conv' , 'prog.txt' );
    F = series_( in2 , 1 , '2.25.9002' , 1 );
    b = fileread_( F{1} );  fid = fopen( F{1} , 'w' );  fwrite( fid , b( 1:end-200 ) );  fclose( fid );   % el unico corte, cortado
    [ ~ , f , failed , rep ] = evalc( 'convert_to_MI3D( in2 , out2 , ''Threads'' , 1 , ''Safe'' , false , ''Progress'' , prog )' );
    left = dir( fullfile( out2 , '*.mi3d*' ) );  P = '';  if isfile( prog ), P = fileread( prog ); end
    chk( isempty( f ) && failed == 1 && any( strcmp( { rep.what } , 'stack' ) ) && isempty( left ) && contains( P , 'reserve ' ) && contains( P , 'release ' ) , ...
         'CONVERT: a study with no stack read whole: failed 1, REPORT stack, the 0-byte reserve removed' , '%d written, failed %d, REPORT %s, left %d, progress %s' , numel( f ) , failed , strjoin( { rep.what } , ',' ) , numel( left ) , strrep( P , newline , ' / ' ) );
  end

  if ~isempty( fails ), error( 'check_writers:fail' , '%d failed:\n  %s' , numel( fails ) , strjoin( fails , '\n  ' ) ); end
  fprintf( 'check_writers: all passed\n' );
end


function h = header_( f )
% la cabecera de un .i3d o .mi3d en texto, hasta su '---'
  fid = fopen( f , 'r' );  b = fread( fid , 65536 , '*uint8' ).';  fclose( fid );
  h = native2unicode( b , 'UTF-8' );
  e = strfind( h , [ newline '---' newline ] );  if ~isempty( e ), h = h( 1:e(1) ); end
end

function t = hidden_( f )
% el texto de la parte <folded> de un .i3d, por la DLL (i3d_hidden_text)
  h = calllib( 'i3d' , 'i3d_open' , f );  CL = onCleanup( @() calllib( 'i3d' , 'i3d_close' , h ) );
  t = calllib( 'i3d' , 'i3d_hidden_text' , h );
end

function b = fileread_( f )
  fid = fopen( f , 'r' );  b = fread( fid , Inf , '*uint8' );  fclose( fid );
end

function F = series_( d , sn , study , nK )
% una serie de nK cortes de 32 x 24 fabricada con dicomwrite (nombres e identificadores inventados)
  if nargin < 4, nK = 3; end
  if ~isfolder( d ), mkdir( d ); end
  F = cell( nK , 1 );
  suid = sprintf( '2.25.%d%d' , 78000 - sn , round( 1e6 * rand ) );   % el UID de la serie 9 ANTES que el de la 3: el orden es el de SeriesNumber, no el de los UID
  for k = 1:nK
    m = struct( 'PatientID' , 'CHKW' , 'PatientName' , struct( 'FamilyName' , 'CHECK' , 'GivenName' , 'WRITERS' ) , 'PatientBirthDate' , '19700101' , 'PatientSex' , 'O' , ...
                'StudyInstanceUID' , study , 'SeriesInstanceUID' , suid , 'FrameOfReferenceUID' , [ study '.9' ] , 'SeriesNumber' , sn , 'SeriesDescription' , sprintf( 'series %d' , sn ) , ...
                'StudyDescription' , 'check writers' , 'StudyDate' , '20200101' , 'StudyTime' , '120000' , 'SeriesDate' , '20200101' , 'SeriesTime' , '120000' , ...
                'Modality' , 'MR' , 'SOPClassUID' , '1.2.840.10008.5.1.4.1.1.4' , 'MediaStorageSOPClassUID' , '1.2.840.10008.5.1.4.1.1.4' , 'InstanceNumber' , k , ...
                'ImagePositionPatient' , [ 0 ; 0 ; 2 * k ] , 'ImageOrientationPatient' , [ 1 ; 0 ; 0 ; 0 ; 1 ; 0 ] , 'PixelSpacing' , [ 0.5 ; 0.5 ] , 'SliceLocation' , 2 * k , ...
                'SliceThickness' , 2 , 'BitsAllocated' , 16 , 'BitsStored' , 16 , 'HighBit' , 15 , 'PixelRepresentation' , 0 , ...
                'PhotometricInterpretation' , 'MONOCHROME2' , 'SamplesPerPixel' , 1 , 'SOPInstanceUID' , sprintf( '%s.%d' , suid , k ) );
    m.MediaStorageSOPInstanceUID = m.SOPInstanceUID;
    F{k} = fullfile( d , sprintf( 'IM%04d.dcm' , k ) );
    dicomwrite( uint16( reshape( 1:32*24 , 24 , 32 ) + 1000 * k ) , F{k} , m , 'CreateMode' , 'copy' , 'WritePrivate' , false );
  end
end
