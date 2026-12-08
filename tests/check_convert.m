function check_convert( outdir )
%CHECK_CONVERT   convert_to_MI3D on a folder with a .dcmz, against the same files unzipped
%
%   check_convert
%   check_convert( outdir )   the same, and the folders STAY in outdir (empty or new)
%
% Fabrica con dicomwrite (ningun paciente: nombres, IDs y UIDs inventados) dos estudios,
% de una serie de 4 cortes de 32 x 32 con su geometria cada uno, y dos carpetas:
%   plain\     los dos estudios, como ficheros
%   zipped\    el estudio A como ficheros, y el B DENTRO de B.dcmz (Stored, escrito aqui a
%              mano: zipwrite_), en 'serie 2\IM*.dcm'. Y ademas:
%                bad.dcmz    un .dcmz que no es un zip
%                A.zip       un .zip con copias de los ficheros de A: un .zip NO se abre
% Convierte las dos y exige:
%   - los mismos .mi3d, y cada miembro igual (data, X Y Z T, SpatialTransform, thumbnail,
%     INFO) salvo las rutas de los ficheros de origen, que en zipped\ pasan por B.dcmz\
%   - bad.dcmz en el REPORT, como 'rejected', con su motivo; A.zip rechazado como fichero, y
%     ninguna pila ni ningun duplicado de lo que lleva dentro
%   - otra vez sobre la misma salida: nada se salta ni se sobrescribe, los dos otra vez con
%     '_' (2026-11-27, Ernesto: antes se saltaban); y una tercera, con '__'
%   - 'Exclude' con la carpeta de DENTRO del .dcmz ('serie 2'): el estudio B no se convierte
%   - (2026-11-27) B.dcmz y A.zip COMO ENTRADA: sus ficheros; un .zip que no se lee, un error
%   - sin outdir: en la carpeta actual ('.')
%   - un fichero sin StudyInstanceUID: el estudio 'MissingStudyInstanceUID', escrito
%   - dos personas (PatientID distinto) con el MISMO StudyInstanceUID: dos .mi3d
%   - LA RESERVA: un <nombre>.mi3d de 0 bytes en outdir (de otra conversion en marcha): el
%     estudio va a <nombre>_.mi3d y el de 0 bytes no se toca; y un estudio que no da nada
%     (cortes de 16 x 16, que DICOMstack rechaza) no deja su reserva
%   - (2026-11-30, la auditoria MI127) una copia ROTA de un fichero de la serie en otra carpeta:
%     la serie se escribe entera, con los pixeles del bueno, y el REPORT dice 'repeated'
% Con el convert_to_MI3D de antes de 2026-11-27 (dir() a DICOMheader) falla: B.dcmz era un
% fichero que no es DICOM, y zipped\ daba un solo .mi3d.
%
% Necesita en el path DICOMstack, lo que usa convert_to_MI3D (DICOMstackCollect, DICOMheader,
% fixfilename...): C:\repos\DICOMstack con su DICOMstack_path (run_all lo anade si falta).
% matlab\ de este repositorio va
% delante de todo. Lanza si algo falla.
%
% See also convert_to_MI3D, read_MI3D.

  here = fileparts( mfilename( 'fullpath' ) );
  addpath( fullfile( here , '..' , 'matlab' ) );
  if isempty( which( 'DICOMstackCollect' ) ), error( 'check_convert:path' , 'DICOMstackCollect is not on the path (C:\\repos\\DICOMstack: addpath it and run DICOMstack_path).' ); end
  feature( 'DefaultCharacterSet' , 'UTF-8' );                           % lo que pide write_MI3D

  if nargin
    if isfolder( outdir ) && numel( dir( outdir ) ) > 2, error( 'check_convert:outdir' , '%s is not empty.' , outdir ); end
    if ~isfolder( outdir ), mkdir( outdir ); end
    dn = outdir;
  else
    dn = tempname;  mkdir( dn );  CLEAN = onCleanup( @() rmdir( dn , 's' ) );  %#ok<NASGU>
  end
  fails = {};

  % ---- los DICOM: dos estudios, una serie cada uno
  src = fullfile( dn , 'src' );
  A = series_( fullfile( src , 'A' ) , 'A' , 1 );
  B = series_( fullfile( src , 'B' ) , 'B' , 2 );

  plain = fullfile( dn , 'plain' );
  copy_( A , fullfile( plain , 'A' ) );
  copy_( B , fullfile( plain , 'B' , 'serie 2' ) );

  zipped = fullfile( dn , 'zipped' );
  copy_( A , fullfile( zipped , 'A' ) );
  [ ~ , nm , ex ] = cellfun( @fileparts , B , 'un' , 0 );
  zipwrite_( fullfile( zipped , 'B.dcmz' ) , B , strcat( 'serie 2/' , nm , ex ) );
  fid = fopen( fullfile( zipped , 'bad.dcmz' ) , 'w' );  fwrite( fid , 'not a zip' , 'char' );  fclose( fid );
  [ ~ , nm , ex ] = cellfun( @fileparts , A , 'un' , 0 );
  zipwrite_( fullfile( zipped , 'A.zip' ) , A , strcat( nm , ex ) );

  % ---- las dos conversiones
  oP = fullfile( dn , 'out_plain' );  oZ = fullfile( dn , 'out_zipped' );
  fP = convert_to_MI3D( plain , oP , 'Threads' , 1 );
  [ fZ , failedZ , RZ ] = convert_to_MI3D( zipped , oZ , 'Threads' , 1 );
  ck_( numel( fP ) == 2 , 'plain: %d .mi3d, not 2' , numel( fP ) );
  ck_( numel( fZ ) == 2 , 'zipped: %d .mi3d, not 2 (the .dcmz was not converted)' , numel( fZ ) );
  ck_( failedZ == 0 , 'zipped: %d studies failed' , failedZ );

  % el mismo contenido, miembro a miembro
  [ ~ , nP , xP ] = cellfun( @fileparts , fP , 'un' , 0 );  nP = sort( strcat( nP , xP ) );
  [ ~ , nZ , xZ ] = cellfun( @fileparts , fZ , 'un' , 0 );  nZ = sort( strcat( nZ , xZ ) );
  ck_( isequal( nP , nZ ) , 'not the same .mi3d: {%s} and {%s}' , strjoin( nP , ', ' ) , strjoin( nZ , ', ' ) );
  if isequal( nP , nZ )
    for k = 1:numel( nP )
      RP = read_MI3D( fullfile( oP , nP{k} ) );  RZ_ = read_MI3D( fullfile( oZ , nZ{k} ) );
      ck_( numel( RP ) == numel( RZ_ ) , '%s: %d and %d members' , nP{k} , numel( RP ) , numel( RZ_ ) );
      same = numel( RP ) == numel( RZ_ );
      for m = 1:min( numel( RP ) , numel( RZ_ ) )
        % (.filename: el .mi3d leido, que esta en otra salida)
        d = diff_( rmfield( RP{m} , 'filename' ) , rmfield( RZ_{m} , 'filename' ) , '' , plain , zipped );
        ck_( isempty( d ) , '%s, member %d differs in: %s' , nP{k} , m , strjoin( d , ', ' ) );
        same = same && isempty( d );
      end
      if same, fprintf( 'check_convert: %s, %d members: same content\n' , nP{k} , numel( RP ) ); end
    end
  end

  % lo que no se convierte, en el REPORT
  r = arrayfun( @( q ) [ q.what ' | ' q.reason ] , RZ , 'un' , 0 );
  ck_( any( contains( r , 'rejected | ' ) & contains( r , 'bad.dcmz: a .dcmz that is not a zip that can be read' ) ) , ...
       'bad.dcmz is not in the REPORT:\n  %s' , strjoin( r , '\n  ' ) );
  ck_( any( contains( r , 'rejected | ' ) & contains( r , 'A.zip:' ) ) , 'A.zip is not rejected as a file:\n  %s' , strjoin( r , '\n  ' ) );
  ck_( ~any( contains( r , 'A.zip\' ) ) , 'A.zip was opened:\n  %s' , strjoin( r , '\n  ' ) );

  % otra vez: nada se salta, los dos con '_'; y otra, con '__'
  f2 = convert_to_MI3D( zipped , oZ , 'Threads' , 1 );
  ck_( numel( f2 ) == 2 && all( endsWith( f2 , '_.mi3d' ) ) && ~any( endsWith( f2 , '__.mi3d' ) ) , 'again: %d written, not 2 with ''_'': {%s}' , numel( f2 ) , strjoin( f2 , ', ' ) );
  f2 = convert_to_MI3D( zipped , oZ , 'Threads' , 1 );
  ck_( numel( f2 ) == 2 && all( endsWith( f2 , '__.mi3d' ) ) , 'a third time: not 2 with ''__'': {%s}' , strjoin( f2 , ', ' ) );
  ck_( numel( dir( fullfile( oZ , '*.mi3d' ) ) ) == 6 , 'after three: %d .mi3d in outdir, not 6' , numel( dir( fullfile( oZ , '*.mi3d' ) ) ) );

  % 'Exclude' con la carpeta de dentro del .dcmz
  f3 = convert_to_MI3D( zipped , fullfile( dn , 'out_exclude' ) , 'Threads' , 1 , 'Exclude' , { 'serie 2' } );
  ck_( numel( f3 ) == 1 , '''Exclude'',{''serie 2''}: %d .mi3d, not 1' , numel( f3 ) );

  % un .dcmz y un .zip COMO ENTRADA: sus ficheros
  fB = convert_to_MI3D( fullfile( zipped , 'B.dcmz' ) , fullfile( dn , 'out_dcmz' ) , 'Threads' , 1 );
  ck_( numel( fB ) == 1 && contains( fB{1} , 'Study B' ) , 'B.dcmz as the input: {%s}, not one of Study B' , strjoin( fB , ', ' ) );
  fA = convert_to_MI3D( fullfile( zipped , 'A.zip' ) , fullfile( dn , 'out_zip' ) , 'Threads' , 1 );
  ck_( numel( fA ) == 1 && contains( fA{1} , 'Study A' ) , 'A.zip as the input: {%s}, not one of Study A' , strjoin( fA , ', ' ) );
  e = '';  try, convert_to_MI3D( fullfile( zipped , 'bad.dcmz' ) , fullfile( dn , 'out_bad' ) ); catch E, e = E.identifier; end
  ck_( strcmp( e , 'convert_to_MI3D:input' ) && ~isfolder( fullfile( dn , 'out_bad' ) ) , 'bad.dcmz as the input: ''%s'', not convert_to_MI3D:input, or outdir created' , e );

  % sin outdir: la carpeta actual
  here_ = fullfile( dn , 'cwd' );  mkdir( here_ );  old = cd( here_ );
  try, fC = convert_to_MI3D( fullfile( plain , 'A' ) , '' , 'Threads' , 1 ); catch E, fC = {};  ck_( false , 'no outdir: %s' , E.message ); end
  cd( old );
  ck_( numel( fC ) == 1 && strcmpi( fileparts( fC{1} ) , here_ ) , 'no outdir: {%s}, not one in the current folder' , strjoin( fC , ', ' ) );

  % sin StudyInstanceUID; y dos personas en el mismo StudyInstanceUID
  M = fullfile( dn , 'missing' );  series_( M , 'M' , 3 , 'nouid' );
  [ fM , ~ , RM ] = convert_to_MI3D( M , fullfile( dn , 'out_missing' ) , 'Threads' , 1 );
  ck_( numel( fM ) == 1 , 'no StudyInstanceUID: %d .mi3d, not 1' , numel( fM ) );
  if numel( fM ) == 1
    Rm = read_MI3D( fM{1} , 'Data' , 'none' );
    ck_( isfield( Rm{1}.INFO , 'StudyInstanceUID' ) && strcmp( Rm{1}.INFO.StudyInstanceUID , 'MissingStudyInstanceUID' ) , 'no StudyInstanceUID: INFO.StudyInstanceUID is not MissingStudyInstanceUID' );
  end
  ck_( ~any( strcmp( { RM.what } , 'failed' ) ) , 'no StudyInstanceUID: a ''failed'' in the REPORT' );
  T2 = fullfile( dn , 'two' );  series_( fullfile( T2 , 'p' ) , 'P' , 4 );  series_( fullfile( T2 , 'q' ) , 'Q' , 4 , 'sameuid' );
  fT = convert_to_MI3D( T2 , fullfile( dn , 'out_two' ) , 'Threads' , 1 );
  ck_( numel( fT ) == 2 , 'two people in one StudyInstanceUID: %d .mi3d, not 2' , numel( fT ) );

  % LA RESERVA: un .mi3d de 0 bytes de "otra conversion"; y un estudio sin nada que escribir
  oR = fullfile( dn , 'out_res' );  mkdir( oR );
  fR = convert_to_MI3D( fullfile( plain , 'A' ) , fullfile( dn , 'out_res0' ) , 'Threads' , 1 );   % su nombre
  [ ~ , nm ] = fileparts( fR{1} );
  fid = fopen( fullfile( oR , [ nm '.mi3d' ] ) , 'w' );  fclose( fid );
  fR = convert_to_MI3D( fullfile( plain , 'A' ) , oR , 'Threads' , 1 );
  d0 = dir( fullfile( oR , [ nm '.mi3d' ] ) );
  ck_( numel( fR ) == 1 && endsWith( fR{1} , [ nm '_.mi3d' ] ) && d0.bytes == 0 , 'a 0-byte %s.mi3d in outdir: {%s}, and it has %d bytes' , nm , strjoin( fR , ', ' ) , d0.bytes );
  S16 = fullfile( dn , 'small' );  series_( S16 , 'S' , 5 , 'small' );
  oS = fullfile( dn , 'out_small' );
  fS = convert_to_MI3D( S16 , oS , 'Threads' , 1 );
  ck_( isempty( fS ) && isempty( dir( fullfile( oS , '*.mi3d' ) ) ) , 'a study with nothing to write: %d written, %d .mi3d left in outdir' , numel( fS ) , numel( dir( fullfile( oS , '*.mi3d' ) ) ) );

  % UNA COPIA ROTA (2026-11-30, la auditoria MI127): la serie A y, en otra carpeta ('copia'), su
  % primer fichero cortado 200 bytes despues del comienzo de PixelData (una copia interrumpida). La
  % serie se escribe entera, con los pixeles del fichero bueno, y el REPORT lo dice ('repeated')
  D = fullfile( dn , 'damaged' );  copy_( A , fullfile( D , 'good' ) );
  fid = fopen( A{1} , 'r' );  b = fread( fid , Inf , '*uint8' );  fclose( fid );
  m = strfind( char( b(:).' ) , char( [ 224 127 16 0 ] ) );
  mkdir( fullfile( D , 'copia' ) );
  fid = fopen( fullfile( D , 'copia' , 'IM0001.dcm' ) , 'w' );  fwrite( fid , b( 1:m(end)+200 ) );  fclose( fid );
  fG = convert_to_MI3D( fullfile( D , 'good' ) , fullfile( dn , 'out_damaged_ref' ) , 'Threads' , 1 , 'Safe' , false );
  Ra = read_MI3D( fG{1} );
  for op = { {} , { 'DropRepeated' } }
    [ fD , nD , RD ] = convert_to_MI3D( D , fullfile( dn , [ 'out_damaged' op{1}{:} ] ) , 'Threads' , 1 , 'Safe' , false , op{1}{:} );
    ok = numel( fD ) == 1 && nD == 0 && any( strcmp( { RD.what } , 'repeated' ) );
    if ok
      Rd = read_MI3D( fD{1} );
      ok = isscalar( Rd ) && isequal( Rd{1}.data , Ra{1}.data );
    end
    ck_( ok , 'a damaged copy of a file next to the series (%s): %d .mi3d, failed %d, REPORT [%s], or other pixels' , strjoin( op{1} , ' ' ) , numel( fD ) , nD , strjoin( unique( { RD.what } ) , ',' ) );
  end

  if ~isempty( fails ), error( 'check_convert:failed' , 'check_convert: %d FAILED:\n  %s' , numel( fails ) , strjoin( fails , '\n  ' ) ); end
  fprintf( 'check_convert: all passed\n' );

  function ck_( ok , varargin )
    if ok, return; end
    fails{end+1} = sprintf( varargin{:} );
    fprintf( 2 , 'check_convert: FAIL %s\n' , fails{end} );
  end
end


function F = series_( d , who , sn , modo )
%SERIES_  4 cortes de 32 x 32 de una serie de un estudio inventado (who: 'A' o 'B'). MODO:
% 'nouid', sin StudyInstanceUID; 'sameuid', otra serie (y otros SOPInstanceUID) del estudio
% de SN, para dar el mismo StudyInstanceUID a otra persona; 'small', cortes de 16 x 16
% (DICOMstack los rechaza: < 20)
  if nargin < 4, modo = ''; end
  mkdir( d );
  root = '2.25.1234567890';                      % UIDs inventados (2.25: UUID como entero)
  S = struct( 'PatientName' , struct( 'FamilyName' , [ 'TEST' who ] , 'GivenName' , 'FAKE' ) , ...
              'PatientID' , [ 'FAKE-' who ] , 'PatientBirthDate' , '19700101' , 'PatientSex' , 'O' , ...
              'StudyInstanceUID' , sprintf( '%s.%d' , root , 10 * sn ) , ...
              'SeriesInstanceUID' , sprintf( '%s.%d.1' , root , 10 * sn ) , ...
              'FrameOfReferenceUID' , sprintf( '%s.%d.9' , root , 10 * sn ) , ...
              'StudyDescription' , [ 'Study ' who ] , 'SeriesDescription' , [ 'Series ' who ] , ...
              'StudyDate' , '20200101' , 'StudyTime' , '120000' , 'SeriesDate' , '20200101' , 'SeriesTime' , '120000' , ...
              'Modality' , 'MR' , 'SeriesNumber' , sn , 'SOPClassUID' , '1.2.840.10008.5.1.4.1.1.4' , ...
              'MediaStorageSOPClassUID' , '1.2.840.10008.5.1.4.1.1.4' , ...
              'PixelSpacing' , [ 0.5 ; 0.5 ] , 'SliceThickness' , 2 , 'ImageOrientationPatient' , [ 1 ; 0 ; 0 ; 0 ; 1 ; 0 ] , ...
              'BitsAllocated' , 16 , 'BitsStored' , 12 , 'HighBit' , 11 , 'PixelRepresentation' , 0 , ...
              'PhotometricInterpretation' , 'MONOCHROME2' , 'SamplesPerPixel' , 1 );
  if strcmp( modo , 'nouid' ), S = rmfield( S , 'StudyInstanceUID' ); end
  if strcmp( modo , 'sameuid' ), S.SeriesInstanceUID = sprintf( '%s.%d.2' , root , 10 * sn ); end   % el mismo estudio, otra serie, otra persona
  n = 32;  if strcmp( modo , 'small' ), n = 16; end
  F = cell( 4 , 1 );
  for k = 1:4
    S.InstanceNumber = k;
    S.SOPInstanceUID = sprintf( '%s.%d.1.%d' , root , 10 * sn , k );
    if strcmp( modo , 'sameuid' ), S.SOPInstanceUID = sprintf( '%s.%d.2.%d' , root , 10 * sn , k ); end
    S.MediaStorageSOPInstanceUID = S.SOPInstanceUID;
    S.ImagePositionPatient = [ -8 ; -8 ; 2 * k ];
    S.SliceLocation = 2 * k;
    im = uint16( mod( ( 0:n-1 ).' + n * ( 0:n-1 ) + 100 * k + 1000 * sn , 4096 ) );
    F{k} = fullfile( d , sprintf( 'IM%04d.dcm' , k ) );
    dicomwrite( im , F{k} , S , 'CreateMode' , 'copy' , 'WritePrivate' , false );
  end
end


function copy_( F , d )
  if ~isfolder( d ), mkdir( d ); end
  for k = 1:numel( F ), copyfile( F{k} , d ); end
end


function d = diff_( a , b , at , pa , pb )
%DIFF_  donde difieren a y b (rutas de campos, celdas). Un texto con la carpeta de origen: igual
% si lo es cambiando pa por pb y quitando el '.dcmz' de en medio ('B.dcmz\serie 2' y 'B\serie 2')
  d = {};
  if isstruct( a ) && isstruct( b ) && isscalar( a ) && isscalar( b )
    fa = fieldnames( a );  fb = fieldnames( b );
    if ~isequal( sort( fa ) , sort( fb ) ), d = { [ at '{fields}' ] };  return; end
    for f = fa.', d = [ d , diff_( a.( f{1} ) , b.( f{1} ) , [ at '.' f{1} ] , pa , pb ) ]; end %#ok<AGROW>
  elseif iscell( a ) && iscell( b ) && isequal( size( a ) , size( b ) )
    for k = 1:numel( a ), d = [ d , diff_( a{k} , b{k} , sprintf( '%s{%d}' , at , k ) , pa , pb ) ]; end %#ok<AGROW>
  elseif ischar( a ) && ischar( b )
    if ~isequal( a , b ) && ~isequal( norm_( a , pa ) , norm_( b , pb ) ), d = { at }; end
  elseif ~isequaln( a , b ) || ~strcmp( class( a ) , class( b ) )
    d = { at };
  end
end

function s = norm_( s , p )
  s = strrep( strrep( s , p , '<root>' ) , '.dcmz' , '' );
end


function zipwrite_( Z , files , names )
%ZIPWRITE_  Un zip Stored escrito a mano (como scratch\DICOM\test_dcmz\private\zipwrite, reducido):
% cabecera local + datos por fichero, directorio central, registro final; nombres en UTF-8
% (flag 0x800), CRC-32 de java.util.zip.CRC32. Nada fuera de MATLAB.
  w16 = @( x ) typecast( uint16( x ) , 'uint8' );
  w32 = @( x ) typecast( uint32( x ) , 'uint8' );
  out = {};  cd = {};  pos = 0;
  for k = 1:numel( files )
    fid = fopen( files{k} , 'r' );  b = fread( fid , Inf , '*uint8' ).';  fclose( fid );
    nm = unicode2native( names{k} , 'UTF-8' );
    c = java.util.zip.CRC32();  c.update( typecast( b , 'int8' ) );  crc = c.getValue();
    lh = [ uint8( [ 80 75 3 4 ] ) w16( 20 ) w16( 2048 ) w16( 0 ) w16( 0 ) w16( 0 ) w32( crc ) ...
           w32( numel( b ) ) w32( numel( b ) ) w16( numel( nm ) ) w16( 0 ) nm ];
    cd{end+1} = [ uint8( [ 80 75 1 2 ] ) w16( 20 ) w16( 20 ) w16( 2048 ) w16( 0 ) w16( 0 ) w16( 0 ) w32( crc ) ...
                  w32( numel( b ) ) w32( numel( b ) ) w16( numel( nm ) ) w16( 0 ) w16( 0 ) w16( 0 ) w16( 0 ) w32( 0 ) w32( pos ) nm ]; %#ok<AGROW>
    out{end+1} = [ lh b ]; %#ok<AGROW>
    pos = pos + numel( lh ) + numel( b );
  end
  cd = [ cd{:} ];
  eo = [ uint8( [ 80 75 5 6 ] ) w16( 0 ) w16( 0 ) w16( numel( files ) ) w16( numel( files ) ) w32( numel( cd ) ) w32( pos ) w16( 0 ) ];
  fid = fopen( Z , 'w' );  fwrite( fid , [ out{:} cd eo ] , 'uint8' );  fclose( fid );
end
