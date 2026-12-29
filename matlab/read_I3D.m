function R = read_I3D( fname , varargin )
%READ_I3D   lee un fichero .i3d con i3d.dll (calllib)
%
%   R = read_I3D( fname )
%   R = read_I3D( fname , 'Data' , 'first' )                       solo data(:,:,:,1,...)
%   R = read_I3D( fname , 'Data' , 'none' )                        sin data: lo demas
%   R = read_I3D( fname , 'Variables' , { 'DICOMDIR' , 'E:\x' } )  mandan sobre las del fichero
%   R = read_I3D( fname , 'Window' , [ offset length ] )           los bytes [offset, offset+length)
%                                                                   de fname como un .i3d: un miembro
%                                                                   de un .mi3d (lo que usa read_MI3D)
%
%   R.filename            el fichero
%   R.X R.Y R.Z R.T       las rejillas, columnas
%   R.SpatialTransform    la 4x4
%   R.registration        (si el fichero lo lleva; 2026-12-01, la auditoria DF104, SPEC 3.3) el
%                         corregistro: .target, el texto (a que se corregistra), y
%                         .transformation, la 4x4 que lleva esta imagen hacia el target; cada
%                         campo solo si su clave esta. No se aplica: mundo_target =
%                         Reg_mi3d * Reg_i3d * SpatialTransform * [x;y;z;1]
%   R.data                el volumen, en su clase: [ I J K T canales... ]
%   R.thumbnail           uint8 {filas cols 1 frames} gris o {filas cols 3 frames} RGB; [] si no hay
%   R.INFO                info.a.b = ... -> R.INFO.a.b, visibles y ocultas:
%                           numeros -> fila double;  textos -> char (uno) o cell (varios)
%                           planes.* y series.* con una fila por plano -> [nK nT] (los textos,
%                           cell aunque sea un plano), y su planeIdx: {data(:,:,k,t)} [nK nT]
%                           las $VARIABLES$ ($DICOMDIR$...) ya sustituidas
%
% La cabecera en texto lleva su suma de comprobacion, headercrc (SPEC 2): si no cuadra, el
% fichero se lee igual, con el aviso read_I3D:headerCRC (si se edito a mano a proposito:
% 'i3dtool reseal FILE', o borrar la linea headercrc).
%
% Un info.* que no se puede leer (cita una variable que no existe, o un $ suelto
% de un fichero antiguo) es un aviso, y no se devuelve.
% Una clave que MATLAB no puede anidar (info.1x, o info.a junto a info.a.b) se da
% plana, con un nombre valido (INFO.x1x, INFO.a_b), y un aviso read_I3D:infoKey.
%
% See also write_I3D, read_MI3D.

  [ VARS , DATA , WINDOW ] = options_( varargin{:} );
  loadI3Dlibrary();

  % abrir
  if ~isempty( WINDOW )                    % un miembro de un .mi3d, leido en su sitio
    if isempty( VARS ), V = { '' ; '' }; else, V = VARS; end              % con n = 0 no se miran
    h = calllib( 'i3d' , 'i3d_open_window' , fname , int64( WINDOW(1) ) , int64( WINDOW(2) ) , int32( size( VARS , 2 ) ) , V(1,:) , V(2,:) );
  elseif isempty( VARS ), h = calllib( 'i3d' , 'i3d_open' , fname );
  else,                   h = calllib( 'i3d' , 'i3d_open_vars' , fname , int32( size( VARS , 2 ) ) , VARS(1,:) , VARS(2,:) );
  end
  if isNull( h )
    error( [ 'read_I3D:' calllib( 'i3d' , 'i3d_last_error_id' , [] ) ] , '%s' , calllib( 'i3d' , 'i3d_last_error' , [] ) );
  end
  CLEAN = onCleanup( @() calllib( 'i3d' , 'i3d_close' , h ) );
  % la headercrc (2026-11-30, la auditoria FM115): si la cabecera en texto no cuadra con ella,
  % se lee IGUAL y se avisa (alguien la cambio despues de escribirla: a mano, o un disco)
  if calllib( 'i3d' , 'i3d_header_crc' , h ) < 0
    warning( 'read_I3D:headerCRC' , '%s' , calllib( 'i3d' , 'i3d_header_crc_message' , h ) );
  end

  calli3d = @( api , varargin ) calllib( 'i3d' , [ 'i3d_' , api ] , h , varargin{:} );   % todas llevan el fichero delante
  chk     = @( rc ) chk_( rc , h );

  R = struct( 'filename' , fname );

  % rejillas y transform
  n = calli3d( 'Xgrid_length' );
  [ rc , ~ , R.X ] = calli3d( 'Xgrid_copy' , zeros( n , 1 ) , n );  chk( rc );

  n = calli3d( 'Ygrid_length' );
  [ rc , ~ , R.Y ] = calli3d( 'Ygrid_copy' , zeros( n , 1 ) , n );  chk( rc );

  n = calli3d( 'Zgrid_length' );
  [ rc , ~ , R.Z ] = calli3d( 'Zgrid_copy' , zeros( n , 1 ) , n );  chk( rc );

  n = calli3d( 'Tgrid_length' );
  [ rc , ~ , R.T ] = calli3d( 'Tgrid_copy' , zeros( n , 1 ) , n );  chk( rc );

  [ rc , ~ , M ] = calli3d( 'transform' , zeros( 1 , 16 ) );  chk( rc );
  R.SpatialTransform = reshape( M , 4 , 4 ).';                     % viene POR FILAS
  % el corregistro, si lo lleva (DF104): registration.target y registration.transformation
  rh = calli3d( 'registration_has' );
  if rh > 0
    G = struct();
    if bitand( rh , 1 ), G.target = calli3d( 'registration_target' ); end
    if bitand( rh , 2 ), [ rc , ~ , M ] = calli3d( 'registration_transformation' , zeros( 1 , 16 ) );  chk( rc );  G.transformation = reshape( M , 4 , 4 ).'; end
    R.registration = G;
  end

  % data. calllib devuelve un buffer [filas, resto]: se le da la forma con reshape
  [ rc , ~ , nd , siz ] = calli3d( 'data_shape' , 0 , zeros( 1 , 16 , 'int64' ) );  chk( rc );
  siz = double( siz(1:nd) );  siz(end+1:4) = 1;                    % [ I J K T canales... ]
  type = calli3d( 'data_type' );
  islog = strcmp( type , 'logical' );  if islog, type = 'uint8'; end   % logical: bytes 0/1 (2026-11-30, la auditoria DF112)
  switch DATA
    case 'all'
      [ rc , ~ , R.data ] = calli3d( 'read_data' , zeros( prod( siz ) , 1 , type ) , calli3d( 'data_bytes' ) );  chk( rc );
      R.data = reshape( R.data , [ siz , 1 ] );
    case 'first'
      siz(4) = 1;
      [ rc , ~ , R.data ] = calli3d( 'read_first_frame' , zeros( prod( siz ) , 1 , type ) , calli3d( 'first_frame_bytes' ) );  chk( rc );
      R.data = reshape( R.data , [ siz , 1 ] );
    case 'none'
      R.data = [];
  end
  if islog, R.data = logical( R.data ); end
  nK = siz(3);  nT = numel( R.T );

  % thumbnail
  R.thumbnail = [];
  [ rc , ~ , nd , tsiz ] = calli3d( 'thumbnail_shape' , 0 , zeros( 1 , 16 , 'int64' ) );  chk( rc );
  if nd > 0
    tsiz = double( tsiz(1:nd) );
    [ rc , ~ , R.thumbnail ] = calli3d( 'thumbnail_read' , zeros( prod( tsiz ) , 1 , 'uint8' ) , prod( tsiz ) );  chk( rc );
    R.thumbnail = reshape( R.thumbnail , [ tsiz , 1 ] );
  end

  % info.*
  R.INFO = struct();
  for i = 0:calli3d( 'info_count' )-1
    key = calli3d( 'info_key'    , i );
    n   = calli3d( 'info_length' , i );  rows = true;
    switch calli3d( 'info_type' , i )
      case 'numbers', [ rc , ~ , v ] = calli3d( 'info_numbers' , i , zeros( 1 , n ) , n );  chk( rc );
      case 'text',    v = arrayfun( @( j ) calli3d( 'info_text' , i , j ) , 0:n-1 , 'un' , 0 );  if n == 1, v = v{1}; end
      case 'other',   v = calli3d( 'info_text' , i , 0 );
                      if startsWith( v , '{"vr":"' )                  % JSON de DICOM (SPEC 7.1): la variable de dicominfo
                        try, v = dcmjsondecode( v ); catch E, warning( 'read_I3D:json' , 'info.%s left as text: %s' , key , E.message ); end
                      elseif startsWith( v , '{"matlab":"' )          % un valor de MATLAB con su clase y su forma (write_I3D, MI106)
                        try, v = mdec_( jsondecode( v ) );  rows = false; catch E, warning( 'read_I3D:json' , 'info.%s left as text: %s' , key , E.message ); end
                      end
      case 'error',   warning( 'read_I3D:info' , 'info.%s not read: %s' , key , calli3d( 'last_error' ) );  continue;
    end
    % (un valor en JSON es uno, no una fila, aunque haya un solo plano: 2026-12-28, ZD102)
    if startsWith( key , { 'planes.' , 'series.' } ) && n == nK*nT && rows      % una fila por plano, k la mas rapida
      if ischar( v ), v = { v }; end                                           % tambien si hay un solo plano
      v = reshape( v , nK , nT );
    end
    p = strsplit( key , '.' );
    if nestable_( R.INFO , p )
      R.INFO = setfield( R.INFO , p{:} , v );
    else                                    % la DLL la admite y MATLAB no la anida: plana
      f = matlab.lang.makeUniqueStrings( matlab.lang.makeValidName( strjoin( p , '_' ) ) , fieldnames( R.INFO ) );
      R.INFO.( f ) = v;
      warning( 'read_I3D:infoKey' , 'info.%s is not a MATLAB field path (or clashes with another key): given as INFO.%s' , key , f );
    end
  end

  % el plano de cada fila de series.* y planes.*, como lo pone write_I3D
  planeIdx = arrayfun( @( k , t ) sprintf( 'data(:,:,%d,%d)' , k , t ) , repmat( ( 1:nK ).' , 1 , nT ) , repmat( 1:nT , nK , 1 ) , 'un' , 0 );
  if isfield( R.INFO , 'series' ) && isstruct( R.INFO.series ), R.INFO.series.planeIdx = planeIdx; end
  if isfield( R.INFO , 'planes' ) && isstruct( R.INFO.planes ), R.INFO.planes.planeIdx = planeIdx; end

  clearvars('CLEAN');
end


function v = mdec_( S )
%MDEC_  (2026-11-30, la auditoria MI106) lo que escribe menc_ de write_I3D, ya pasado por
% jsondecode: {"matlab":clase,"size":[...],"value":...} -> el valor, identico
  c = S.matlab;  sz = double( S.size(:).' );  if isscalar( sz ), sz(2) = 1; end
  switch c
    case { 'double' , 'single' , 'int8' , 'uint8' , 'int16' , 'uint16' , 'int32' , 'uint32' , 'int64' , 'uint64' , 'logical' }
      v = nums_( S.value , c );
      if isfield( S , 'imag' ), v = complex( v , nums_( S.imag , c ) ); end
      v = reshape( v , sz );
    case 'char'
      v = reshape( char( S.value ) , sz );
    case 'string'
      t = S.value;  if ~iscell( t ), t = cellstr( t ); end
      v = reshape( string( t ) , sz );
    case 'cell'
      t = items_( S.value );
      v = reshape( cellfun( @mdec_ , t , 'un' , 0 ) , sz );
    case 'struct'
      f = S.fields;  if ischar( f ), f = { f }; end
      if isempty( f ), f = {}; end
      t = items_( S.value );
      v = repmat( cell2struct( cell( numel( f ) , 1 ) , f(:) , 1 ) , 1 , numel( t ) );
      for e = 1:numel( t )
        for q = 1:numel( f ), v(e).( f{q} ) = mdec_( t{e}.( f{q} ) ); end
      end
      v = reshape( v , sz );
    otherwise
      error( 'read_I3D:json' , 'unknown MATLAB class ''%s''' , c );
  end
end

function x = nums_( s , c )
%NUMS_  un texto de numeros separados por blancos -> columna de clase C, exacta (int64 / uint64
% con %ld / %lu, sin pasar por double)
  switch c
    case 'int64',  x = sscanf( s , '%ld' );
    case 'uint64', x = sscanf( s , '%lu' );
    case 'logical', x = logical( sscanf( s , '%f' ) );
    otherwise,     x = cast( sscanf( s , '%f' ) , c );
  end
  if isempty( x ), if strcmp( c , 'logical' ), x = false( 0 , 1 ); else, x = zeros( 0 , 1 , c ); end; end
end

function t = items_( a )
%ITEMS_  los elementos de un array JSON de objetos (jsondecode da un struct array si todos tienen
% los mismos campos, o un cell), en un cell fila
  if isempty( a ), t = {}; elseif iscell( a ), t = a(:).'; else, t = num2cell( a(:).' ); end
end


function ok = nestable_( S , p )
%NESTABLE_  true si S.(p{1}).(p{2})... se puede crear SIN pisar nada: cada parte un
% nombre de campo valido, cada nivel que ya existe un struct escalar, y el ultimo
% campo nuevo (si ya existiera, setfield lo sobrescribiria en silencio: info.a.b y
% despues info.a)
  ok = true;
  for i = 1:numel( p )
    if ~isvarname( p{i} ), ok = false; return; end
    if ~isfield( S , p{i} ), return; end            % una rama nueva desde aqui
    if i == numel( p ), ok = false; return; end      % ya esta: se pisaria
    S = S.( p{i} );
    if ~isstruct( S ) || ~isscalar( S ), ok = false; return; end
  end
end


function [ VARS , DATA , WINDOW ] = options_( varargin )
%OPTIONS_  'Variables' { nombre , valor , ... } -> 2 x n;  'Data' 'all' | 'first' | 'none';  'Window' [ offset length ]
  VARS = cell( 2 , 0 );  DATA = 'all';  WINDOW = [];
  if mod( numel( varargin ) , 2 ), error( 'read_I3D:options' , 'options go in pairs: ''Data'' , ''first''' ); end
  for o = 1:2:numel( varargin )
    switch lower( varargin{o} )
      case 'variables'
        v = varargin{o+1};
        if ~iscellstr( v ) || mod( numel( v ) , 2 ), error( 'read_I3D:options' , '''Variables'' is { name , value , ... }' ); end
        VARS = reshape( v , 2 , [] );
        VARS(1,:) = regexprep( VARS(1,:) , '^\$(.*)\$$' , '$1' );   % 'DICOMDIR' o '$DICOMDIR$'
      case 'data'
        DATA = validatestring( varargin{o+1} , { 'all' , 'first' , 'none' } );
      case 'window'
        WINDOW = double( varargin{o+1} );
        if numel( WINDOW ) ~= 2 || any( ~isfinite( WINDOW ) | WINDOW < 0 ), error( 'read_I3D:options' , '''Window'' is [ offset length ], both >= 0' ); end
      otherwise
        error( 'read_I3D:options' , 'unknown option ''%s'' (Data, Variables, Window)' , varargin{o} );
    end
  end
end


function loadI3Dlibrary()
  % loadI3Dlibrary  i3d.dll de esta carpeta, una vez (lo mismo en read_I3D)
  if libisloaded( 'i3d' ), return; end
  if ~strcmpi( feature( 'DefaultCharacterSet' ) , 'UTF-8' )
    error( 'read_I3D:charset' , 'MATLAB passes strings to the DLL in %s, and it takes UTF-8: set feature(''DefaultCharacterSet'',''UTF-8'').' , feature( 'DefaultCharacterSet' ) );
  end
  old = cd( fileparts( mfilename( 'fullpath' ) ) );  C = onCleanup( @() cd( old ) );
  loadlibrary( 'i3d.dll' , @i3d_proto , 'alias' , 'i3d' );
end


function chk_( rc , h )
%CHK_  lo que devuelve una funcion de i3d.dll: 0 bien; si no, error con su mensaje
  if rc == 0, return; end
  error( [ 'read_I3D:' calllib( 'i3d' , 'i3d_last_error_id' , h ) ] , '%s' , calllib( 'i3d' , 'i3d_last_error' , h ) );
end
