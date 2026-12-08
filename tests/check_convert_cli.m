function check_convert_cli( outdir , exe )
%CHECK_CONVERT_CLI   convert_to_MI3D and its CLI against fabricated DICOM: data, geometry, T, exit codes
%
%   check_convert_cli
%   check_convert_cli( outdir )          the folders STAY in outdir (empty or new)
%   check_convert_cli( outdir , exe )    and the same CLI cases through the compiled exe
%                                        (dist\convert_to_MI3D.exe): exit codes and stderr
%
% What tests\check_convert does not look at (the audit MI13, 2026-11-27: it compared the
% plain conversion with the zipped one, by the same code, so it passed with the data zeroed
% and with the geometry wrong). Every check here is against the SOURCE: the DICOM files are
% made with dicomwrite (invented names, IDs and UIDs; no patient), and each pixel value
% encodes where it comes from, row + 100*col + 5000*slice, so a voxel of the .mi3d says which
% DICOM pixel it is:
%   DATA      every voxel equals its DICOM pixel (matrix 32 x 40, not square; files in
%             reverse order)
%   GEOMETRY  T*[X(i);Y(j);Z(k);1] is the DICOM position of that pixel (ImagePositionPatient +
%             the row and column directions times the spacing), oblique, slice gap 3 mm, to
%             1e-6 mm. With a NON-SQUARE PixelSpacing [0.5 0.8] the library still swaps the
%             two spacings (LB1, open on 2026-11-27): that case is reported as KNOWN LB1 when
%             the error is exactly the swap, and as a FAIL if it is anything else. When LB1 is
%             fixed it passes, and the KNOWN line goes away by itself
%   T         a cine with TriggerTime 0 / 30 / 100 ms: T = [0 30 100] and planes.TriggerTime
%             (MI11); with -t1, one instant
%   CLI       exit codes: 0 written, 0 again (a second file, with '_'), 3 nothing converted (empty
%             folder, only junk), 2 bad arguments (-threads 2000, unknown option; outdir NOT
%             created), 1 a truncated slice (the stack is not written, REPORT 'stack'; MI1);
%             -h alone 0, with more 2; '--' before a folder that starts with '-'; -report FILE;
%             -exclude NAME only inside the folder (MI5) and -exclude "" ignored (MI29);
%             -overwrite is gone (code 2); a .mi3d.part<PID> in the input is not read (MI22);
%             DefaultCharacterSet restored (MI18); -orientationthreshold / -alignedthreshold (and
%             'OrientationThreshold' / 'AlignedThreshold'): a series whose IOP differs by 1e-6 is
%             2 stacks by default and 1 with 1e-4; 0 accepted (2 stacks); negative, NaN, Inf,
%             text: code 2 (LB119)
%   METADATA  write_MI3D returns what it could not write (a struct of 20 kB), and a
%             250-value WindowCenter IS written (MI14)
% Needs on the path what convert_to_MI3D uses from mTools (as check_convert). Throws if
% anything fails.
%
% See also check_convert, convert_to_MI3D, convert_to_MI3D_cli.

  here = fileparts( mfilename( 'fullpath' ) );
  addpath( fullfile( here , '..' , 'matlab' ) );
  if isempty( which( 'DICOMstackCollect' ) ), error( 'check_convert_cli:path' , 'DICOMstackCollect is not on the path (C:\\repos\\DICOMstack: addpath it and run DICOMstack_path).' ); end
  if nargin < 2, exe = ''; end
  cs0 = feature( 'DefaultCharacterSet' );
  feature( 'DefaultCharacterSet' , 'UTF-8' );
  if nargin && ~isempty( outdir )
    if isfolder( outdir ) && numel( dir( outdir ) ) > 2, error( 'check_convert_cli:outdir' , '%s is not empty.' , outdir ); end
    if ~isfolder( outdir ), mkdir( outdir ); end
    dn = outdir;
  else
    dn = tempname;  mkdir( dn );  CLEAN = onCleanup( @() rmdir( dn , 's' ) );  %#ok<NASGU>
  end
  fails = {};  known = {};
  w0 = warning( 'off' , 'backtrace' );  RW = onCleanup( @() warning( w0 ) );  %#ok<NASGU>

  % ---- DATA and GEOMETRY: oblique, non-square matrix, files in reverse order
  a = 0.3;  b = 0.5;  rowd = [ cos(a) ; sin(a) ; 0 ];  cold = [ -sin(a)*cos(b) ; cos(a)*cos(b) ; sin(b) ];
  org = [ 10 ; -20 ; 30 ];  dz = 3;
  for c = { 'square' , [ 0.7 ; 0.7 ] , 40 ; 'nonsquare' , [ 0.5 ; 0.8 ] , 41 }.'
    in = fullfile( dn , 'geo' , c{1} );
    series_( in , c{1} , c{3} , 'iop' , [ rowd ; cold ] , 'ps' , c{2} , 'origin' , org , 'dz' , dz , 'sz' , [ 32 40 ] , 'nK' , 5 , 'reverse' , true );
    [ f , failed ] = quiet_( @() convert_to_MI3D( in , fullfile( dn , 'geo' , [ c{1} '_out' ] ) , 'Threads' , 1 , 'Safe' , false ) );
    ck_( numel( f ) == 1 && failed == 0 , 'geometry %s: %d files, %d failed' , c{1} , numel( f ) , failed );
    if numel( f ) ~= 1, continue; end
    R = read_MI3D( f{1} );  R = R{1};
    [ e , ok ] = geom_( R , org , cross( rowd , cold ) , dz , rowd , cold , c{2} );
    ck_( ok , 'data %s: voxels that are not their DICOM pixel' , c{1} );
    if e <= 1e-6, fprintf( 'check_convert_cli: geometry %s: max error %g mm\n' , c{1} , e );
    else
      es = geom_( R , org , cross( rowd , cold ) , dz , rowd , cold , c{2}( [ 2 1 ] ) );
      if strcmp( c{1} , 'nonsquare' ) && es <= 1e-6
        known{end+1} = sprintf( 'geometry nonsquare: %.4g mm off, exactly the swapped PixelSpacing (LB1, open in the library)' , e ); %#ok<AGROW>
        fprintf( 'check_convert_cli: KNOWN %s\n' , known{end} );
      else
        ck_( false , 'geometry %s: max error %g mm (%g with the spacing swapped)' , c{1} , e , es );
      end
    end
  end

  % ---- T of a cine: 2 slices x 3 phases, TriggerTime 0 / 30 / 100
  in = fullfile( dn , 'cine' );  tt = [ 0 30 100 ];
  series_( in , 'cine' , 42 , 'nK' , 6 , 'perslice' , @( k ) struct( 'ImagePositionPatient' , [ -8 ; -8 ; 2 * ceil( k / 3 ) ] , 'TriggerTime' , tt( mod( k - 1 , 3 ) + 1 ) , 'SliceLocation' , 2 * ceil( k / 3 ) ) );
  for o = { {} , { 'T1' } }
    f = quiet_( @() convert_to_MI3D( in , fullfile( dn , [ 'cine_out' o{1}{:} ] ) , 'Threads' , 1 , 'Safe' , false , o{1}{:} ) );
    R = read_MI3D( f{1} );  R = R{1};
    want = tt;  if ~isempty( o{1} ), want = 0; end
    ck_( isequal( R.T(:).' , want ) , 'cine %s: T = %s, not %s' , strjoin( o{1} ) , mat2str( R.T(:).' ) , mat2str( want ) );
    ck_( isfield( R.INFO , 'planes' ) && isfield( R.INFO.planes , 'TriggerTime' ) && isequal( R.INFO.planes.TriggerTime , repmat( want , 2 , 1 ) ) , 'cine %s: planes.TriggerTime missing or wrong' , strjoin( o{1} ) );
    ck_( size( R.data , 4 ) == numel( want ) && isequal( unique( floor( double( R.data( 1 , 1 , 1 , : ) ) / 5000 ) ).' , ( 1:numel( want ) ) ) , 'cine %s: the instants are not the files in order' , strjoin( o{1} ) );
  end

  % ---- METADATA
  src = fullfile( dn , 'meta' );  series_( src , 'meta' , 43 , 'WindowCenter' , ( 1:250 ).' , 'WindowWidth' , ( 1:250 ).' );
  f = quiet_( @() convert_to_MI3D( src , fullfile( dn , 'meta_out' ) , 'Threads' , 1 , 'Safe' , false , 'Info' ) );
  R = read_MI3D( f{1} );  R = R{1};
  ck_( isfield( R.INFO , 'WindowCenter' ) && numel( R.INFO.WindowCenter ) == 250 , 'a 250-value WindowCenter is not in the file (-info)' );
  R.INFO.xBig = struct( 'a' , repmat( 'x' , 1 , 20000 ) );
  lost = quiet_( @() write_MI3D( { R } , fullfile( dn , 'meta_big.mi3d' ) ) );
  ck_( numel( lost ) == 1 && contains( lost{1} , 'xBig' ) , 'write_MI3D did not return the info.* it did not write: {%s}' , strjoin( lost , ' | ' ) );

  % ---- the CLI
  A = fullfile( dn , 'cli' , 'A' );  series_( A , 'cliA' , 44 );
  cli = @( varargin ) cli_( exe , varargin{:} );
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o1' ) , '-threads' , '1' );   ck_( c == 0 , 'a good series: code %d (%s)' , c , e );
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o1' ) , '-threads' , '1' );
  ck_( c == 0 && numel( dir( fullfile( dn , 'cli' , 'o1' , '*.mi3d' ) ) ) == 2 , 'again (a second file): code %d, %d files (%s)' , c , numel( dir( fullfile( dn , 'cli' , 'o1' , '*.mi3d' ) ) ) , e );
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o1' ) , '-threads' , '1' , '-overwrite' );
  ck_( c == 2 && numel( dir( fullfile( dn , 'cli' , 'o1' , '*.mi3d' ) ) ) == 2 , '-overwrite (gone): code %d, not 2, %d files (%s)' , c , numel( dir( fullfile( dn , 'cli' , 'o1' , '*.mi3d' ) ) ) , e );
  E0 = fullfile( dn , 'cli' , 'empty' );  mkdir( E0 );
  [ c , ~ , e ] = cli( E0 , fullfile( dn , 'cli' , 'o2' ) );  ck_( c == 3 , 'an empty folder: code %d, not 3 (%s)' , c , e );
  J = fullfile( dn , 'cli' , 'junk' );  mkdir( J );  fid = fopen( fullfile( J , 'notes.txt' ) , 'w' );  fwrite( fid , 'hello' );  fclose( fid );
  rf = fullfile( dn , 'cli' , 'report.txt' );
  [ c , ~ , e ] = cli( J , fullfile( dn , 'cli' , 'o3' ) , '-report' , rf );
  ck_( c == 3 && contains( e , 'notes.txt' ) , 'only a .txt: code %d, not 3, or stderr without the file (%s)' , c , e );
  ck_( isfile( rf ) && contains( fileread( rf ) , 'notes.txt' ) , '-report: no file, or without notes.txt' );
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o4' ) , '-threads' , '2000' );
  ck_( c == 2 && ~isfolder( fullfile( dn , 'cli' , 'o4' ) ) , '-threads 2000: code %d, outdir created %d (%s)' , c , isfolder( fullfile( dn , 'cli' , 'o4' ) ) , e );
  % el tope es 8 (2026-11-30): 9 es un error que lo dice, sin crear outdir; 8 vale
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o4b' ) , '-threads' , '9' );
  ck_( c == 2 && contains( e , '1 to 8' ) && ~isfolder( fullfile( dn , 'cli' , 'o4b' ) ) , '-threads 9: code %d (not 2), or without the limit, or outdir created (%s)' , c , e );
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o4c' ) , '-threads' , '8' );   ck_( c == 0 , '-threads 8: code %d (%s)' , c , e );
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o5' ) , '-nonsense' );  ck_( c == 2 , 'an unknown option: code %d (%s)' , c , e );
  [ c , o ] = cli( '-h' );  ck_( c == 0 && contains( o , '-threads N' ) && contains( o , 'Exit code' ) , '-h: code %d, or without the options' , c );
  [ c , ~ , e ] = cli( A , fullfile( dn , 'cli' , 'o6' ) , '-h' );  ck_( c == 2 && ~isfolder( fullfile( dn , 'cli' , 'o6' ) ) , '-h with a folder: code %d, not 2 (%s)' , c , e );
  D = fullfile( dn , 'cli' , '-dash' );  series_( D , 'dash' , 45 );
  [ c , ~ , e ] = cli( '-threads' , '1' , '--' , D , fullfile( dn , 'cli' , 'o7' ) );
  ck_( c == 0 && numel( dir( fullfile( dn , 'cli' , 'o7' , '*.mi3d' ) ) ) == 1 , '-- before a folder that starts with -: code %d (%s)' , c , e );
  % -exclude: only inside the folder
  X = fullfile( dn , 'cli' , 'old' , 'study' );  series_( fullfile( X , 's' ) , 'exA' , 46 );  series_( fullfile( X , 'old' , 's' ) , 'exB' , 47 );
  [ c , ~ , e ] = cli( X , fullfile( dn , 'cli' , 'o8' ) , '-threads' , '1' , '-exclude' , 'old' , '-exclude' , '' );
  ck_( c == 0 && numel( dir( fullfile( dn , 'cli' , 'o8' , '*.mi3d' ) ) ) == 1 , '-exclude old on ...\\old\\study: code %d, %d files, not 1 (%s)' , c , numel( dir( fullfile( dn , 'cli' , 'o8' , '*.mi3d' ) ) ) , e );
  % a truncated slice: code 1, the stack not written
  T = fullfile( dn , 'cli' , 'trunc' );  F = series_( T , 'trunc' , 48 );
  fid = fopen( F{2} , 'r' );  bb = fread( fid , Inf , '*uint8' );  fclose( fid );  fid = fopen( F{2} , 'w' );  fwrite( fid , bb( 1:end-1500 ) );  fclose( fid );
  [ c , ~ , e ] = cli( T , fullfile( dn , 'cli' , 'o9' ) , '-threads' , '1' );
  ck_( c == 1 && isempty( dir( fullfile( dn , 'cli' , 'o9' , '*.mi3d' ) ) ) && contains( e , 'stack' ) , 'a truncated slice: code %d (not 1), or a .mi3d written, or no ''stack'' in stderr (%s)' , c , e );
  % a .part left in the input folder
  P = fullfile( dn , 'cli' , 'part' );  series_( P , 'part' , 49 );
  g = dir( fullfile( dn , 'cli' , 'o1' , '*.mi3d' ) );  copyfile( fullfile( g(1).folder , g(1).name ) , fullfile( P , 'x.mi3d.part1234' ) );
  [ c , o , e ] = cli( P , fullfile( dn , 'cli' , 'o10' ) , '-threads' , '1' );
  ck_( c == 0 && ~contains( [ o e ] , 'rejected: ' ) , 'a .part in the input: code %d, or read as a file (%s)' , c , e );
  % los umbrales de DICOMstackCollect (2026-12-01, la auditoria LB119): una serie oblicua (30 grados)
  % con la IOP redondeada a 6 decimales y +1e-6 en la primera componente de los cortes pares. Por
  % defecto (1e-7) sale partida en 2 pilas de 3; con -orientationthreshold 1e-4, una de 6. Un valor
  % que no es un numero finito > 0: codigo 2, sin crear outdir
  io = round( [ cosd(30) ; sind(30) ; 0 ; -sind(30) ; cosd(30) ; 0 ] * 1e6 ) / 1e6;
  O = fullfile( dn , 'cli' , 'iop' );
  series_( O , 'iop' , 50 , 'nK' , 6 , 'iop' , io , 'perslice' , @( k ) struct( 'ImageOrientationPatient' , io + [ 1e-6 * ( mod( k , 2 ) == 0 ) ; 0 ; 0 ; 0 ; 0 ; 0 ] ) );
  nst = @( d ) numelOf_( d );
  [ c , ~ , e ] = cli( O , fullfile( dn , 'cli' , 'o11' ) , '-threads' , '1' );
  ck_( c == 0 && isequal( nst( fullfile( dn , 'cli' , 'o11' ) ) , [ 3 3 ] ) , 'IOP 1e-6 apart, default threshold: code %d, stacks %s, not [3 3] (%s)' , c , mat2str( nst( fullfile( dn , 'cli' , 'o11' ) ) ) , e );
  [ c , ~ , e ] = cli( O , fullfile( dn , 'cli' , 'o12' ) , '-threads' , '1' , '-orientationthreshold' , '1e-4' , '-alignedthreshold' , '1e-3' );
  ck_( c == 0 && isequal( nst( fullfile( dn , 'cli' , 'o12' ) ) , 6 ) , '-orientationthreshold 1e-4: code %d, stacks %s, not 6 (%s)' , c , mat2str( nst( fullfile( dn , 'cli' , 'o12' ) ) ) , e );
  % 0 vale (ronda 4: en la libreria exige la IOP identica): la serie sigue en 2 pilas de 3
  [ c , ~ , e ] = cli( O , fullfile( dn , 'cli' , 'o16' ) , '-threads' , '1' , '-orientationthreshold' , '0' , '-alignedthreshold' , '0' );
  ck_( c == 0 && isequal( nst( fullfile( dn , 'cli' , 'o16' ) ) , [ 3 3 ] ) , '-orientationthreshold 0 -alignedthreshold 0: code %d, stacks %s, not [3 3] (%s)' , c , mat2str( nst( fullfile( dn , 'cli' , 'o16' ) ) ) , e );
  for bad = { { '-orientationthreshold' , '-1e-4' } , { '-orientationthreshold' , 'abc' } , { '-orientationthreshold' , 'Inf' } , ...
              { '-alignedthreshold' , '-1' } , { '-alignedthreshold' , 'NaN' } , { '-alignedthreshold' } }
    [ c , ~ , e ] = cli( O , fullfile( dn , 'cli' , 'o13' ) , bad{1}{:} );
    ck_( c == 2 && contains( e , bad{1}{1} ) && ~isfolder( fullfile( dn , 'cli' , 'o13' ) ) , '%s: code %d (not 2), or the option not named, or outdir created (%s)' , strjoin( bad{1} ) , c , e );
  end
  if isempty( exe )                                         % la funcion: el mismo umbral, y su error
    f = quiet_( @() convert_to_MI3D( O , fullfile( dn , 'cli' , 'o14' ) , 'Threads' , 1 , 'Safe' , false , 'OrientationThreshold' , 1e-4 ) );
    ck_( isequal( nst( fullfile( dn , 'cli' , 'o14' ) ) , 6 ) && numel( f ) == 1 , 'convert_to_MI3D ''OrientationThreshold'' 1e-4: stacks %s, not 6' , mat2str( nst( fullfile( dn , 'cli' , 'o14' ) ) ) );
    f = quiet_( @() convert_to_MI3D( O , fullfile( dn , 'cli' , 'o17' ) , 'Threads' , 1 , 'Safe' , false , 'OrientationThreshold' , 0 , 'AlignedThreshold' , 0 ) );
    ck_( isequal( nst( fullfile( dn , 'cli' , 'o17' ) ) , [ 3 3 ] ) && numel( f ) == 1 , 'convert_to_MI3D ''OrientationThreshold'' 0: stacks %s, not [3 3]' , mat2str( nst( fullfile( dn , 'cli' , 'o17' ) ) ) );
    for bad = { { 'OrientationThreshold' , -1e-9 } , { 'AlignedThreshold' , -1 } , { 'AlignedThreshold' , Inf } , { 'AlignedThreshold' , [ 1 2 ] } , { 'OrientationThreshold' , 'x' } , { 'OrientationThreshold' } }
      id = '';  try, convert_to_MI3D( O , fullfile( dn , 'cli' , 'o15' ) , bad{1}{:} ); catch E, id = E.identifier; end
      ck_( strcmp( id , 'convert_to_MI3D:input' ) && ~isfolder( fullfile( dn , 'cli' , 'o15' ) ) , 'convert_to_MI3D %s: ''%s'', not convert_to_MI3D:input, or outdir created' , bad{1}{1} , id );
    end
  end
  if isempty( exe )                                        % the session's character set, restored
    feature( 'DefaultCharacterSet' , 'windows-1252' );  cli( '-h' );
    ck_( strcmpi( feature( 'DefaultCharacterSet' ) , 'windows-1252' ) , 'DefaultCharacterSet not restored: %s' , feature( 'DefaultCharacterSet' ) );
    feature( 'DefaultCharacterSet' , 'UTF-8' );
  end
  feature( 'DefaultCharacterSet' , cs0 );

  for k = 1:numel( known ), fprintf( 'check_convert_cli: KNOWN (not counted) %s\n' , known{k} ); end
  if ~isempty( fails ), error( 'check_convert_cli:failed' , 'check_convert_cli: %d FAILED:\n  %s' , numel( fails ) , strjoin( fails , '\n  ' ) ); end
  fprintf( 'check_convert_cli: all passed%s\n' , repmat( sprintf( ' (%d known)' , numel( known ) ) , 1 , ~isempty( known ) ) );

  function ck_( ok , varargin )
    if ok, return; end
    fails{end+1} = sprintf( varargin{:} );
    fprintf( 2 , 'check_convert_cli: FAIL %s\n' , fails{end} );
  end
end


function varargout = quiet_( f )
% f(), its output (the conversion's progress) swallowed
  varargout = cell( 1 , max( 1 , nargout ) );
  evalc( '[ varargout{:} ] = f();' );
end


function n = numelOf_( d )
% los planos de cada pila del UNICO .mi3d de la carpeta d, de menor a mayor ([] si no hay uno)
  n = [];  g = dir( fullfile( d , '*.mi3d' ) );
  if ~isscalar( g ), return; end
  R = read_MI3D( fullfile( g.folder , g.name ) );
  n = sort( cellfun( @( r ) size( r.data , 3 ) , R(:).' ) );
end


function [ code , out , err ] = cli_( exe , varargin )
% the CLI: in MATLAB (evalc takes stdout and stderr together, so ERR is all of it) or the exe
  if isempty( exe )
    code = NaN;  out = evalc( 'code = convert_to_MI3D_cli( varargin{:} );' );  err = out;
  else
    q = cellfun( @( a ) [ '"' a '"' ] , varargin , 'un' , 0 );
    ef = [ tempname '.err' ];  C = onCleanup( @() delete( ef ) );
    [ code , out ] = system( sprintf( '"%s" %s 2>"%s"' , exe , strjoin( q , ' ' ) , ef ) );
    err = '';  if isfile( ef ), err = fileread( ef ); end
  end
end


function [ e , ok ] = geom_( R , org , n , dz , rowd , cold , ps )
% max distance between T*[X(i);Y(j);Z(k);1] and the DICOM position of the source pixel of
% data(i,j,k) (value = row + 100*col + 5000*slice, 0-based row/col, 1-based slice); OK, every
% value decodes to a pixel of the source (row < 32, col < 40, slice 1..5)
  [ i , j , k ] = ndgrid( 1:size( R.data , 1 ) , 1:size( R.data , 2 ) , 1:size( R.data , 3 ) );
  v = double( R.data( : , : , : , 1 ) );  ks = floor( v / 5000 );  c = floor( ( v - 5000 * ks ) / 100 );  r = v - 5000 * ks - 100 * c;
  ok = all( ks(:) >= 1 & ks(:) <= 5 & c(:) < 40 & r(:) < 32 ) && numel( unique( v(:) ) ) == numel( v );
  truth = org + n * dz * ks(:).' + rowd * ps(2) * c(:).' + cold * ps(1) * r(:).';
  p = R.SpatialTransform * [ R.X( i(:) ).' ; R.Y( j(:) ).' ; R.Z( k(:) ).' ; ones( 1 , numel( i ) ) ];
  e = max( sqrt( sum( ( p(1:3,:) - truth ) .^ 2 , 1 ) ) );
end


function F = series_( d , who , sn , varargin )
%SERIES_  a fabricated series (invented patient, IDs and UIDs). Options as name, value: header
% fields, or 'nK', 'sz', 'iop', 'ps', 'origin', 'dz', 'perslice' (k -> struct), 'reverse'.
% Pixel value: row + 100*col + 5000*slice
  if ~isfolder( d ), mkdir( d ); end
  o = struct( 'nK' , 4 , 'sz' , [ 32 32 ] , 'iop' , [ 1 ; 0 ; 0 ; 0 ; 1 ; 0 ] , 'ps' , [ 0.5 ; 0.5 ] , 'origin' , [ -8 ; -8 ; 0 ] , 'dz' , 2 , 'perslice' , [] , 'reverse' , false );
  root = '2.25.1234567890';
  S = struct( 'PatientName' , struct( 'FamilyName' , [ 'TEST' who ] , 'GivenName' , 'FAKE' ) , ...
              'PatientID' , [ 'FAKE-' who ] , 'PatientBirthDate' , '19700101' , 'PatientSex' , 'O' , ...
              'StudyInstanceUID' , sprintf( '%s.%d' , root , 10 * sn ) , 'SeriesInstanceUID' , sprintf( '%s.%d.1' , root , 10 * sn ) , ...
              'FrameOfReferenceUID' , sprintf( '%s.%d.9' , root , 10 * sn ) , ...
              'StudyDescription' , [ 'Study ' who ] , 'SeriesDescription' , [ 'Series ' who ] , ...
              'StudyDate' , '20200101' , 'StudyTime' , '120000' , 'SeriesDate' , '20200101' , 'SeriesTime' , '120000' , ...
              'Modality' , 'MR' , 'SeriesNumber' , sn , 'SOPClassUID' , '1.2.840.10008.5.1.4.1.1.4' , 'MediaStorageSOPClassUID' , '1.2.840.10008.5.1.4.1.1.4' , ...
              'SliceThickness' , 2 , 'BitsAllocated' , 16 , 'BitsStored' , 16 , 'HighBit' , 15 , 'PixelRepresentation' , 0 , ...
              'PhotometricInterpretation' , 'MONOCHROME2' , 'SamplesPerPixel' , 1 );
  for k = 1:2:numel( varargin )
    if isfield( o , varargin{k} ), o.( varargin{k} ) = varargin{k+1}; else, S.( varargin{k} ) = varargin{k+1}; end
  end
  S.PixelSpacing = o.ps;  S.ImageOrientationPatient = o.iop;
  n = cross( o.iop(1:3) , o.iop(4:6) );
  F = cell( o.nK , 1 );
  for k = 1:o.nK
    T = S;
    T.InstanceNumber = k;
    T.SOPInstanceUID = sprintf( '%s.%d.1.%d' , root , 10 * sn , k );  T.MediaStorageSOPInstanceUID = T.SOPInstanceUID;
    T.ImagePositionPatient = o.origin + n * o.dz * k;
    T.SliceLocation = o.dz * k;
    if ~isempty( o.perslice ), P = o.perslice( k ); for f = fieldnames( P ).', T.( f{1} ) = P.( f{1} ); end, end
    im = uint16( ( 0:o.sz(1)-1 ).' + 100 * ( 0:o.sz(2)-1 ) + 5000 * k );
    q = k;  if o.reverse, q = o.nK + 1 - k; end
    F{k} = fullfile( d , sprintf( 'IM%04d.dcm' , q ) );
    dicomwrite( im , F{k} , T , 'CreateMode' , 'copy' , 'WritePrivate' , false );
  end
end
