function [ files , failed , report ] = convert_to_MI3D( folder , outdir , varargin )
%CONVERT_TO_MI3D   todos los DICOM de un folder, a un .mi3d por paciente y estudio
%
%   convert_to_MI3D( folder )                   los .mi3d, en folder
%   convert_to_MI3D( folder , outdir )          en outdir
%   convert_to_MI3D( ... , 't01' )              las opciones, sueltas o en pares ('T01' , true):
%     'Threads' , n      hilos de lectura (12)
%     't1'               solo el primer instante de cada pila; el thumbnail, animado
%     't01'              lo mismo, y el thumbnail solo de ese instante
%     'info'             la cabecera entera de cada fichero (DS.dicominfo; lento)
%     'DropRepeated'     de dos ficheros con el mismo SOPInstanceUID (una copia del
%                        estudio en otra carpeta), el segundo fuera (DICOMstack)
%     'Exclude' , names  carpetas (por su nombre, a cualquier profundidad) que no se leen
%     'Safe' , tf        los lectores que pueden matar MATLAB, en un MATLAB hijo (por
%                        defecto si, salvo compilado: alli no hay MATLAB que arrancar)
%     'Overwrite'        reescribe un estudio que ya esta en outdir (por defecto se salta)
%   [ files , failed , report ] = convert_to_MI3D( ... )
%                      los .mi3d escritos; cuantos estudios fallaron; y lo que no se
%                      convirtio, de cada estudio: .study .what .reason (los REPORT de
%                      DICOMstackCollect: 'header', 'rejected'...; y 'skipped', 'failed')
%
% POR ESTUDIO (2026-11-07): las cabeceras de todos los ficheros se leen UNA vez
% (DICOMheader, con lo que pide requiredDICOMheader), se agrupan por StudyInstanceUID
% EXACTO (no byStudyInstanceUID: con un UID corto, este se lleva pilas de otro
% estudio), y cada estudio pasa por su DICOMstackCollect (que no relee nada) y se
% escribe en cuanto esta: DICOMstack no agrupa miles de ficheros a la vez, un estudio
% que falla no tumba los demas, y se ve el progreso. Los ficheros sin StudyInstanceUID
% o ilegibles van juntos, y DICOMstack dice por que los rechaza. Un estudio que ya esta
% en outdir (un .mi3d con su StudyInstanceUID) se salta: repetir la conversion, o
% retomarla tras un corte, no hace copias.
%
% Cada estudio va a un <Person>.<StudyDescription>.mi3d (write_MI3D), sus series
% ordenadas por SeriesNumber (las que no lo tienen, al final). El nombre:
%   / \ :                       '-' (fixfilename los tomaria por separadores de ruta)
%   sin Person                  unknownPerson
%   sin StudyDescription        unknownStudy_<StudyDate>, la fecha como yyyy-mm-dd
%                               (unknownDate si no la hay)
%   si ya existe ese .mi3d      (en disco, o de otro estudio de esta llamada) se le
%                               añade _<StudyDate>; y si aun existe, '_' hasta que no
%
% 'T1': de cada pila, data(:,:,:,1,...), T(1), y de series.* / planes.* la columna
% t = 1; de involvedSeries, las series que quedan. El thumbnail sigue animado (todos
% los instantes, como sin 'T1'). 'T01': lo mismo, y el thumbnail, solo el de t = 1.
% 'Info': antes de escribir, DS.dicominfo (todas las pilas en una llamada): las
% info.* del .i3d son entonces la cabecera ENTERA de los ficheros, no solo lo que
% lee DICOMstackCollect. Lento (12-72 ms por fichero).
%
% Un estudio que no se puede escribir es un aviso (convert_to_MI3D:failed), y se sigue
% con los demas. Como write_MI3D, sin ningun .i3d intermedio en disco.
%
% See also write_MI3D, read_MI3D, DICOMstackCollect, convert_to_MI3D_cli.

  if nargin < 2 || isempty( outdir ), outdir = folder; end
  O = options_( varargin{:} );
  folder = char( folder );  outdir = char( outdir );
  if ~isfolder( folder ), error( 'convert_to_MI3D:input' , 'No folder %s.' , folder ); end
  if ~isfolder( outdir ), mkdir( outdir ); end
  files = {};  failed = 0;  report = struct( 'study' , {} , 'what' , {} , 'reason' , {} );

  % UN hijo de MATLAB para los lectores que pueden matar MATLAB (DICOMheader, escalones
  % 4-5; DICOMstack...), el MISMO para todos los estudios: arranca solo si hace falta
  SAFE = {};
  if O.safe, C = DICOMchild();  CLC = onCleanup( @() delete( C ) );  SAFE = { 'Safe' , C }; end %#ok<NASGU>

  % 1. los ficheros, sin las carpetas excluidas ni los .i3d / .mi3d (una salida dentro
  % de folder); dir da .name y .folder, que es lo que DICOMstackCollect acepta
  D = dir( fullfile( folder , '**' , '*' ) );
  D = D( ~[ D.isdir ] );
  fo = lower( { D.folder } );
  drop = endsWith( lower( { D.name } ) , { '.i3d' , '.mi3d' } );
  for x = cellstr( O.exclude )
    e = lower( [ filesep , x{1} ] );
    drop = drop | contains( fo , [ e , filesep ] ) | endsWith( fo , e );
  end
  D = D( ~drop );
  fprintf( 'convert_to_MI3D: %d files' , numel( D ) );
  if isempty( D ), fprintf( '\n' ); files = files(:); return; end

  % 2. las cabeceras UNA vez, con todo lo que pide DICOMstackCollect (no relee nada)
  req = fieldnames( requiredDICOMheader() ).';
  H = DICOMheader( D(:) , req{:} , O.threads , SAFE{:} );
  % 3. por StudyInstanceUID EXACTO (strcmp: byStudyInstanceUID no lo es). Sin UID o
  % ilegibles: un grupo propio, que DICOMstack rechaza con su motivo (al REPORT)
  u = arrayfun( @( h ) uid_( h.StudyInstanceUID ) , H , 'un' , 0 );
  [ U , ~ , g ] = unique( u , 'stable' );
  fprintf( ', %d studies\n' , sum( ~cellfun( 'isempty' , U ) ) );

  % 4. los estudios que ya estan en outdir (su StudyInstanceUID): se saltan, asi que
  % repetir la conversion no hace copias
  done = written_( outdir );

  for s = 1:numel( U )
    uid = U{s};
    if ~isempty( uid ) && isKey( done , uid ) && ~O.overwrite
      report( end+1 ) = struct( 'study' , uid , 'what' , 'skipped' , 'reason' , [ 'already in ' done( uid ) ] ); %#ok<AGROW>
      fprintf( '[%d/%d] already written\n' , s , numel( U ) );
      continue;
    end
    try
      args = { 'Threads' , O.threads , SAFE{:} };
      if O.dropRepeated, args{end+1} = 'DROPrepeated'; end %#ok<AGROW>
      [ DS , REP ] = DICOMstackCollect( H( g == s ) , args{:} );
      for r = REP(:).', report( end+1 ) = struct( 'study' , uid , 'what' , r.what , 'reason' , r.reason ); end %#ok<AGROW>
      if isempty( DS ), fprintf( '[%d/%d] no stacks\n' , s , numel( U ) ); continue; end
      if O.info, DS = DS.dicominfo( SAFE{:} ); end
      UU = DS.StudyInstanceUID_;
      for TS = unique( UU ).'                        % uno, salvo en el grupo sin UID
        f = study_( DS( strcmp( UU , TS{1} ) ) , outdir , files , O );
        files{end+1} = f; %#ok<AGROW>
        if ~isempty( uid ), done( uid ) = f; end
        [ ~ , nm , ext ] = fileparts( f );
        fprintf( '[%d/%d] %s%s\n' , s , numel( U ) , nm , ext );
      end
    catch E
      failed = failed + 1;
      report( end+1 ) = struct( 'study' , uid , 'what' , 'failed' , 'reason' , E.message ); %#ok<AGROW>
      warning( 'convert_to_MI3D:failed' , 'study %s not written: %s' , uid , E.message );
    end
  end
  files = files(:);
  w = { report.what };
  fprintf( 'convert_to_MI3D: %d written, %d already there, %d failed; REPORT: %d header, %d rejected, %d other\n' , numel( files ) , ...
    sum( strcmp( w , 'skipped' ) ) , failed , sum( strcmp( w , 'header' ) ) , sum( strcmp( w , 'rejected' ) ) , ...
    sum( ~ismember( w , { 'skipped' , 'failed' , 'header' , 'rejected' } ) ) );
end


function f = study_( T , outdir , files , O )
%STUDY_  las pilas de UN estudio, a su .mi3d (por SeriesNumber; sin el, al final)
  sn = NaN( 1 , numel( T ) );
  for k = 1:numel( T ), try, x = double( T(k).SeriesNumber ); if ~isempty( x ), sn(k) = x(1); end; end; end
  [ ~ , o ] = sort( sn );  T = T( o );

  [ name , date ] = name_( T(1) );
  f = fullfile( outdir , [ name '.mi3d' ] );
  if isfile( f ) || ismember( f , files ), f = fullfile( outdir , [ name '_' date '.mi3d' ] ); end
  while isfile( f ) || ismember( f , files ), f = regexprep( f , '\.mi3d$' , '_.mi3d' ); end

  if O.t1
    X = cell( 1 , numel( T ) );
    for k = 1:numel( T ), X{k} = firstFrame_( write_I3D( T(k) ) , O.t01 ); end      % write_I3D( S ): solo la R
    write_MI3D( X , f );
  else
    write_MI3D( T , f );
  end
end


function done = written_( outdir )
%WRITTEN_  StudyInstanceUID -> .mi3d de los que ya hay en outdir (su resumen o su miembro 1)
  done = containers.Map( 'KeyType' , 'char' , 'ValueType' , 'char' );
  for d = dir( fullfile( outdir , '*.mi3d' ) ).'
    f = fullfile( d.folder , d.name );
    try
      Rs = read_MI3D( f , 'Data' , 'none' );
      for n = 1:numel( Rs )
        if ~isempty( Rs{n} ) && isfield( Rs{n}.INFO , 'StudyInstanceUID' ), done( uid_( Rs{n}.INFO.StudyInstanceUID ) ) = f; break; end
      end
    catch
    end
  end
end


function u = uid_( v )
  u = '';  if ischar( v ) || isstring( v ), u = strtrim( char( v ) ); end
end


function O = options_( varargin )
%OPTIONS_  en pares ('T01' , true) o sueltas ('t01'), como DICOMstackCollect
  O = struct( 'threads' , 12 , 't1' , false , 't01' , false , 'info' , false , 'dropRepeated' , false , ...
              'safe' , ~isdeployed , 'overwrite' , false , 'exclude' , { {} } );
  flags = { 't1' , 't01' , 'info' , 'droprepeated' , 'safe' , 'overwrite' };
  names = { 't1' , 't01' , 'info' , 'dropRepeated' , 'safe' , 'overwrite' };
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
        if ~isnumeric( O.threads ) || ~isscalar( O.threads ) || O.threads < 1, error( 'convert_to_MI3D:input' , '''Threads'' is a positive integer.' ); end
      case 'exclude', O.exclude = cellstr( nxt );  k = k + 2;
      otherwise, error( 'convert_to_MI3D:input' , 'Unknown option ''%s'' (Threads, T1, T01, Info, DropRepeated, Safe, Overwrite, Exclude).' , o );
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


function [ name , date ] = name_( S )
%NAME_  <Person>.<StudyDescription>, como un nombre de fichero (fixfilename), y la fecha del estudio
  date = 'unknownDate';
  try
    d = char( S.StudyDate );
    if numel( d ) >= 8 && all( isstrprop( d(1:8) , 'digit' ) ), date = sprintf( '%s-%s-%s' , d(1:4) , d(5:6) , d(7:8) ); end
  end

  P = '';  try, P = strtrim( char( S.Person ) ); end
  if isempty( P ) || isempty( regexprep( P , '^Pid|[_\-\s]' , '' ) ), P = 'unknownPerson'; end     % 'Pid_-_-_': nada

  D = '';  try, D = strtrim( char( S.StudyDescription ) ); end
  if isempty( D ) || startsWith( D , 'unknown_' ), D = [ 'unknownStudy_' date ]; end

  P = regexprep( P , '[\\/:]' , '-' );  D = regexprep( D , '[\\/:]' , '-' );        % fixfilename los toma por separadores de ruta
  [ ~ , name ] = fileparts( fixfilename( sprintf( '%s.%s.mi3d' , P , D ) ) );     % fixfilename da una ruta completa; sin .mi3d
end
