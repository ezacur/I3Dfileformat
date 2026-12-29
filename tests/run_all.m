function ok = run_all( varargin )
%RUN_ALL   todas las pruebas de tests\, con sus argumentos, y un resumen
%
%   run_all                      las de MATLAB y las de Python
%   run_all( 'Exe' , exe )       ademas los casos de la CLI con un convert_to_MI3D.exe compilado
%   run_all( 'Keep' , dir )      los ficheros de cada prueba se quedan en dir\<prueba>
%   ok = run_all( ... )          true si todas pasan (si no, ademas, el error run_all:fail)
%
% (2026-11-30, la auditoria TS114: no habia un "correr todo", y sin el Python de las pruebas
% check_roundtrip y check_num2str lanzaban y los check_*.py no se podian ejecutar.) Si falta
% Python (i3d_python), es un FALLO, no se omite nada. Lo que hace falta:
%   - las DLL de cpp\build (cpp\build.bat) y las copias de matlab\ con sus prototipos;
%   - Python con numpy, scipy, imagecodecs y pydicom (i3d_python.m dice donde lo busca);
%   - en el path, DICOMstack (DICOMstackCollect, lo que usa convert_to_MI3D); si no esta, se
%     anade el repositorio hermano ..\DICOMstack (C:\repos\DICOMstack) con su DICOMstack_path.
% No corre check_dicom.m ni check_dicom_py.py, que dependen de d:\DICOMS.
%
% See also i3d_python, check_roundtrip, check_writers, check_convert, check_convert_cli.

  EXE = '';  KEEP = '';
  for o = 1:2:numel( varargin )
    switch lower( varargin{o} )
      case 'exe',  EXE = varargin{o+1};
      case 'keep', KEEP = varargin{o+1};
      otherwise, error( 'run_all:input' , 'Options: ''Exe'' , exe ; ''Keep'' , dir.' );
    end
  end
  here = fileparts( mfilename( 'fullpath' ) );
  addpath( here , fullfile( here , '..' , 'matlab' ) );
  if isempty( which( 'DICOMstackCollect' ) )
    DS = fullfile( fileparts( fileparts( here ) ) , 'DICOMstack' );      % el repositorio hermano
    if ~isfile( fullfile( DS , 'DICOMstack_path.m' ) ), error( 'run_all:dicomstack' , 'DICOMstackCollect is not on the path, and there is no %s.' , DS ); end
    addpath( DS );  DICOMstack_path();
  end
  if isempty( KEEP ), root = tempname; else, root = KEEP; end
  if ~isfolder( root ), mkdir( root ); end
  if isempty( KEEP ), CL = onCleanup( @() rmdir( root , 's' ) ); end %#ok<NASGU>
  dirOf = @( n ) fullfile( root , n );
  B = fullfile( here , '..' , 'cpp' , 'build' );

  T = {};                                                   % { nombre , pasa , segundos , nota }
  function runT( name , fn )
    t0 = tic;  note = '';
    try
      r = fn();
      if islogical( r ) || isnumeric( r ), pass = all( logical( r(:) ) ); else, pass = true; end
    catch E
      pass = false;  note = strtok( E.message , newline );
    end
    T( end+1 , : ) = { name , pass , toc( t0 ) , note };
    fprintf( '%s  %s  (%.1f s)  %s\n' , tern( pass , 'PASS' , 'FAIL' ) , name , toc( t0 ) , note );
  end
  function r = py( script , varargin )
    a = strjoin( cellfun( @( x ) [ '"' x '"' ] , varargin , 'un' , 0 ) , ' ' );
    [ st , out ] = system( sprintf( '"%s" "%s" %s' , i3d_python() , fullfile( here , script ) , a ) );
    lines = splitlines( strtrim( out ) );  fprintf( '      %s\n' , lines{ max( 1 , end - 2 ):end } );
    if st, error( 'run_all:py' , '%s exit %d: %s' , script , st , lines{end} ); end
    r = true;
  end

  runT( 'python (i3d_python)'   , @() ~isempty( i3d_python() ) );
  runT( 'dll_selftest.m'        , @() dll_selftest() );
  runT( 'check_roundtrip.m'     , @() wrap( @() check_roundtrip( dirOf( 'roundtrip' ) ) ) );
  runT( 'check_num2str.m'       , @() wrap( @() check_num2str() ) );
  runT( 'check_writers.m'       , @() wrap( @() check_writers( dirOf( 'writers' ) ) ) );
  runT( 'check_convert.m'       , @() wrap( @() check_convert( dirOf( 'convert' ) ) ) );
  if isempty( EXE ), runT( 'check_convert_cli.m' , @() wrap( @() check_convert_cli( dirOf( 'cli' ) ) ) );
  else,              runT( 'check_convert_cli.m (exe)' , @() wrap( @() check_convert_cli( dirOf( 'cli' ) , EXE ) ) );
  end
  runT( 'check_invalid.py'      , @() py( 'check_invalid.py' ) );
  runT( 'check_mi3d.py'         , @() py( 'check_mi3d.py' , '--fixtures' , dirOf( 'roundtrip' ) ) );   % sobre lo que dejo check_roundtrip (2026-12-28, ZE105)
  runT( 'check_edit.py'         , @() py( 'check_edit.py' ) );
  runT( 'check_dicom_fixtures.py' , @() py( 'check_dicom_fixtures.py' ) );
  % la extension del Explorador, sin registrarla: solo si esta compilada (preview\build.bat). Si no
  % lo esta, se DICE (2026-12-28, la auditoria ZC107, ZC108, ZC110 y ZE102)
  if isfile( fullfile( here , '..' , 'preview' , 'build' , 'I3DShell.dll' ) ), runT( 'check_preview.py' , @() py( 'check_preview.py' ) );
  else, fprintf( 'NOT RUN  check_preview.py: no preview\\build\\I3DShell.dll (preview\\build.bat)\n' );
  end
  % check_anonymize.py sobre lo que dejo check_roundtrip (sus .i3d)
  runT( 'check_anonymize.py'    , @() anon_() );
  function r = anon_()
    F = dir( fullfile( dirOf( 'roundtrip' ) , '*.i3d' ) );
    if isempty( F ), error( 'run_all:anon' , 'no .i3d from check_roundtrip' ); end
    F = fullfile( { F( 1:min( 8 , end ) ).folder } , { F( 1:min( 8 , end ) ).name } );
    w = dirOf( 'anonymize' );  if ~isfolder( w ), mkdir( w ); end
    r = py( 'check_anonymize.py' , fullfile( B , 'i3dtool.exe' ) , w , F{:} );
  end

  np = nnz( [ T{:,2} ] );
  fprintf( '\nrun_all: %d of %d passed\n' , np , size( T , 1 ) );
  for q = find( ~[ T{:,2} ] ), fprintf( '  FAIL %s: %s\n' , T{q,1} , T{q,4} ); end
  ok = np == size( T , 1 );
  if ~ok && nargout == 0, error( 'run_all:fail' , '%d of %d tests failed' , size( T , 1 ) - np , size( T , 1 ) ); end
end

function r = wrap( f )
% una prueba que lanza si falla: true si no lanzo
  f();  r = true;
end

function s = tern( c , a , b ), if c, s = a; else, s = b; end, end
