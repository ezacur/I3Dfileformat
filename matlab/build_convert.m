function exe = build_convert( src , out , varargin )
%BUILD_CONVERT   compila convert_to_MI3D_cli en un ejecutable (MATLAB Compiler)
%
%   build_convert                 desde esta carpeta, a ..\dist
%   build_convert( src , out )    los .m, las DLL y los prototipos de src; a out
%   build_convert( ... , 'Scratch' , true )   aceptando copias de trabajo de mTools (abajo)
%
% En out quedan convert_to_MI3D.exe, convert_to_MI3D.txt (el readme de mcc) y
% convert_to_MI3D.manifest.txt; mcc trabaja en una carpeta temporal, y si deja simbolos
% sin resolver o ficheros excluidos es un error.
%
% LO QUE EL .exe LLEVA DE mTools (2026-11-27, la auditoria MI7). El analisis de
% dependencias mete lo que este en el path, y el path de quien compila tiene
% libraries\scratch\DICOM DELANTE: el .exe del 27 llevaba copias de trabajo tocadas 35
% minutos antes, y nada decia cuales. Ahora:
%   1. EL MANIFIESTO: antes de mcc, matlab.codetools.requiredFilesAndProducts de
%      convert_to_MI3D_cli; de cada fichero fuera de matlabroot (los de mTools, los de
%      src), SHA-256, bytes, fecha y ruta, en out\convert_to_MI3D.manifest.txt. Va tambien
%      DENTRO del .exe (convert_to_MI3D_buildinfo.m, generado): convert_to_MI3D -version
%      lo imprime, con la fecha, el MATLAB y el commit del repositorio. build_dist_check.ps1
%      lo compara despues con los ficheros: si alguno ha cambiado, dist\ no esta al dia.
%   2. SCRATCH, SOLO A SABIENDAS: si algun fichero del manifiesto esta en una carpeta
%      \scratch\ (libraries\scratch: la version de trabajo, que puede estar a medias), es el
%      error build_convert:scratch, con la lista, salvo con 'Scratch', true (build_dist
%      matlab scratch). Con el, se compila y la lista queda en el manifiesto.
%   3. NADA CAMBIA MIENTRAS SE COMPILA: el manifiesto se recalcula despues de mcc; si un
%      fichero cambio (alguien guardo o recompilo un MEX a la vez), es el error
%      build_convert:changed y el .exe no se copia a out.
% (El analisis de requiredFilesAndProducts es el de mcc, pero no es mcc: lo que mcc
% anada por su cuenta y este no vea no esta en el manifiesto. No medido que difieran.)
%
% El ejecutable, convert_to_MI3D.exe, necesita el MATLAB Runtime de ESTA version de
% MATLAB (gratis, sin licencia); i3d.dll, mi3d.dll y sus prototipos van dentro.
% Hace falta en el path DICOMstack (DICOMstackCollect, fixfilename...): el analisis de
% dependencias de mcc lo mete. Si no esta, se anade el repositorio hermano ..\DICOMstack
% (C:\repos\DICOMstack, su DICOMstack_path). Ojo: si lleva algo de una carpeta \scratch\
% (en DICOMstack, scratch\minv.m mientras no se limpie) es el error build_convert:scratch.
%
%   convert_to_MI3D.exe <folder|x.dcmz|x.zip> [outdir] [-t1|-t01] [-info] [-threads N]
%                       [-droprepeated] [-orientationthreshold V] [-alignedthreshold V]
%                       [-exclude NAME ...] [-safe] [-report FILE] [--]   (los umbrales: 2026-12-01, LB119)
%   (2026-11-30, la auditoria MI113: sin -overwrite, que ya no existe; y la entrada puede ser un .dcmz o un .zip)
%   convert_to_MI3D.exe -h | -version
%
% Antes, buildI3Dlibrary: las DLL y los prototipos de src tienen que ser los de ahora.
% DESDE 2026-11-27 (la auditoria M3) se COMPRUEBA: si src es el matlab\ del repositorio,
% una DLL o un prototipo de src mas viejo que algun fuente de ..\cpp (*.cpp, *.hpp, *.h,
% build.bat) es un error (build_convert:stale), y no se compila nada. El .exe de dist\ del
% 7 de noviembre llevaba dentro DLL de dos generaciones antes.
%
% LAS PREFERENCIAS DE QUIEN COMPILA VAN DENTRO DEL .exe: mcc mete el prefdir entero
% (fsroot\.matlab\: matlab.prf, con la lista de ficheros recientes del editor,
% matlabprefs.mat, *.mlsettings). Por eso se compila con un prefdir LIMPIO: el MATLAB
% que llama a build_convert tiene que haber arrancado con la variable de entorno
% MATLAB_PREFDIR apuntando a una carpeta vacia (build_dist.bat lo hace); si no, es un
% error (build_convert:prefdir).
%
% See also convert_to_MI3D_cli, convert_to_MI3D, buildI3Dlibrary.

  here = fileparts( mfilename( 'fullpath' ) );
  if nargin < 1 || isempty( src ), src = here; end
  if nargin < 2 || isempty( out ), out = fullfile( fileparts( here ) , 'dist' ); end
  SCRATCH = false;
  for o = 1:2:numel( varargin )
    if o == numel( varargin ) || ~strcmpi( varargin{o} , 'Scratch' ), error( 'build_convert:input' , 'The only option is ''Scratch'' , true/false.' ); end
    SCRATCH = logical( varargin{o+1} );
  end
  if ~license( 'test' , 'Compiler' ), error( 'build_convert:compiler' , 'No MATLAB Compiler license.' ); end
  if isempty( which( 'DICOMstackCollect' ) )                       % el repositorio hermano ..\DICOMstack (2026-12-02)
    DS = fullfile( fileparts( fileparts( here ) ) , 'DICOMstack' );
    if isfile( fullfile( DS , 'DICOMstack_path.m' ) ), addpath( DS );  DICOMstack_path(); end
  end
  if isempty( which( 'DICOMstackCollect' ) ), error( 'build_convert:path' , 'DICOMstackCollect is not on the path, and there is no ..\\DICOMstack (C:\\repos\\DICOMstack) to add.' ); end
  if isempty( getenv( 'MATLAB_PREFDIR' ) )
    error( 'build_convert:prefdir' , [ 'mcc would put your preferences (%s: matlab.prf with the editor''s recent files...) ' ...
           'inside the .exe. Start this MATLAB with the environment variable MATLAB_PREFDIR set to an empty folder ' ...
           '(build_dist.bat does).' ] , prefdir );
  end

  need = { 'convert_to_MI3D_cli.m' , 'convert_to_MI3D.m' , 'write_MI3D.m' , 'write_I3D.m' , ...
           'read_MI3D.m' , 'read_I3D.m' , 'dcmjsonencode.m' , 'dcmjsondecode.m' , 'dcmjsondict.m' , ...
           'i3d.dll' , 'mi3d.dll' , 'i3d_proto.m' , 'mi3d_proto.m' };
  miss = need( ~cellfun( @( f ) isfile( fullfile( src , f ) ) , need ) );
  if ~isempty( miss ), error( 'build_convert:files' , 'Missing in %s: %s' , src , strjoin( miss , ', ' ) ); end
  stale_( src );

  addpath( src );                                         % los de src, delante
  for f = { 'write_I3D' , 'read_I3D' , 'convert_to_MI3D' }
    if ~strcmpi( fileparts( which( f{1} ) ) , src ), error( 'build_convert:path' , '%s is not the one of %s.' , f{1} , src ); end
  end
  tmp = tempname;  mkdir( tmp );  CL = onCleanup( @() rmdir( tmp , 's' ) );
  tmpi = tempname;  mkdir( tmpi );  CLi = onCleanup( @() rmdir( tmpi , 's' ) );

  % el manifiesto (MI7): lo de fuera de matlabroot que el .exe va a llevar, con su hash
  [ M , man ] = manifest_( src );
  sc = M( contains( lower( { M.path } ) , [ filesep 'scratch' filesep ] ) );
  if ~isempty( sc ) && ~SCRATCH
    error( 'build_convert:scratch' , [ 'The executable would carry %d working copies of libraries\\scratch (unfinished, maybe):\n  %s\n' ...
           'Nothing was compiled. To build with them anyway: build_convert( src , out , ''Scratch'' , true ) (build_dist matlab scratch).' ] , ...
           numel( sc ) , strjoin( { sc.path } , '\n  ' ) );
  end
  buildinfo_( tmpi , src , M , man , numel( sc ) );

  mcc( '-m' , fullfile( src , 'convert_to_MI3D_cli.m' ) , '-o' , 'convert_to_MI3D' , '-d' , tmp , ...
       '-a' , fullfile( src , 'i3d.dll' ) , '-a' , fullfile( src , 'mi3d.dll' ) , ...
       '-a' , fullfile( src , 'i3d_proto.m' ) , '-a' , fullfile( src , 'mi3d_proto.m' ) , ...
       '-a' , fullfile( tmpi , 'convert_to_MI3D_buildinfo.m' ) );
  if ~isfile( fullfile( tmp , 'convert_to_MI3D.exe' ) ), error( 'build_convert:mcc' , 'mcc did not make convert_to_MI3D.exe' ); end
  % los logs de mcc: sin nada mas que su linea de titulos. Salvo lo de OK: simbolos que mcc
  % no puede desplegar en ramas que convert_to_MI3D nunca toma (2026-11-27: la 'sym' de
  % generateStencil, solo con su METHOD 'sym' y tras un which('sym'))
  % (2026-12-29, ZE101: la 'vpa' de @xdouble\subsref.m, solo en X.str, que nadie de aqui pide, y dentro de un try que
  % da xdouble:noSymbolic. Un xdouble solo lo hace NumericalDiff con su METHOD 'xd')
  OK = { 'generateStencil.m' , 'sym' ; '@xdouble\subsref.m' , 'vpa' };
  for L = { 'unresolvedSymbols.txt' , 'mccExcludedFiles.log' }
    f = fullfile( tmp , L{1} );
    if ~isfile( f ), continue; end
    t = splitlines( strtrim( fileread( f ) ) );
    t = t( ( 2 + strcmp( L{1} , 'mccExcludedFiles.log' ) ):end );
    if strcmp( L{1} , 'unresolvedSymbols.txt' )
      ok = false( size( t ) );
      for q = 1:size( OK , 1 )
        ok = ok | ( endsWith( regexprep( t , '\t.*' , '' ) , OK{q,1} ) & contains( t , sprintf( '\t%s\t' , OK{q,2} ) ) );
      end
      for q = find( ok ).', fprintf( 'build_convert: (known, never called) %s\n' , t{q} ); end
      t = t( ~ok );
    end
    if ~isempty( t ), error( 'build_convert:mcc' , 'mcc %s is not empty:\n%s' , L{1} , fileread( f ) ); end
  end

  % nada cambio mientras mcc leia (un MEX recompilado, un .m guardado a la vez)
  [ ~ , man2 ] = manifest_( src );
  if ~isequal( man , man2 )
    d = setxor( splitlines( man ) , splitlines( man2 ) );
    error( 'build_convert:changed' , 'Files changed while compiling; the executable was NOT copied to %s:\n  %s' , out , strjoin( d , '\n  ' ) );
  end

  if ~isfolder( out ), mkdir( out ); end
  exe = fullfile( out , 'convert_to_MI3D.exe' );
  copyfile( fullfile( tmp , 'convert_to_MI3D.exe' ) , exe , 'f' );
  copyfile( fullfile( tmp , 'readme.txt' ) , fullfile( out , 'convert_to_MI3D.txt' ) , 'f' );
  fid = fopen( fullfile( out , 'convert_to_MI3D.manifest.txt' ) , 'w' , 'n' , 'UTF-8' );  fprintf( fid , '%s' , man );  fclose( fid );
  fprintf( 'build_convert: %s (%d files of mTools and src in its manifest, %d of them from scratch)\n' , exe , numel( M ) , numel( sc ) );
end


function [ M , txt ] = manifest_( src )
%MANIFEST_  lo que convert_to_MI3D_cli necesita fuera de matlabroot (requiredFilesAndProducts,
% el analisis de dependencias), mas lo que build_convert anade con -a: .path .sha .bytes .date;
% y TXT, una linea por fichero: 'SHA256  bytes  yyyy-mm-dd HH:MM:SS  ruta', por ruta
  f = matlab.codetools.requiredFilesAndProducts( fullfile( src , 'convert_to_MI3D_cli.m' ) );
  f = [ f(:) ; fullfile( src , { 'i3d.dll' ; 'mi3d.dll' ; 'i3d_proto.m' ; 'mi3d_proto.m' } ) ];
  f = unique( f( ~startsWith( lower( f ) , lower( matlabroot ) ) ) );
  M = struct( 'path' , f , 'sha' , '' , 'bytes' , 0 , 'date' , '' );
  L = cell( numel( f ) , 1 );
  for k = 1:numel( f )
    d = dir( f{k} );
    M(k).sha = sha256_( f{k} );  M(k).bytes = d.bytes;  M(k).date = datestr( d.datenum , 'yyyy-mm-dd HH:MM:SS' );
    L{k} = sprintf( '%s  %10d  %s  %s' , M(k).sha , M(k).bytes , M(k).date , M(k).path );
  end
  txt = sprintf( '%s\n' , L{:} );
end


function h = sha256_( f )
  fid = fopen( f , 'r' );  b = fread( fid , Inf , '*uint8' );  fclose( fid );
  md = java.security.MessageDigest.getInstance( 'SHA-256' );
  if ~isempty( b ), md.update( typecast( b , 'int8' ) ); end
  h = upper( reshape( dec2hex( typecast( md.digest() , 'uint8' ) , 2 ).' , 1 , [] ) );
end


function buildinfo_( d , src , M , man , nScratch )
%BUILDINFO_  convert_to_MI3D_buildinfo.m en d: una funcion que devuelve el texto de -version
% (fecha, MATLAB, commit del repositorio, y el manifiesto). Se compila DENTRO del .exe (-a)
  commit = 'unknown';
  [ st , o ] = system( sprintf( 'git -C "%s" rev-parse --short HEAD' , src ) );
  if st == 0
    commit = strtrim( o );
    [ st , o ] = system( sprintf( 'git -C "%s" status --porcelain -- .' , src ) );
    if st == 0 && ~isempty( strtrim( o ) ), commit = [ commit ' + uncommitted changes in matlab\' ]; end
  end
  head = sprintf( [ 'convert_to_MI3D, built %s with MATLAB %s\n' , 'repository: %s (%s)\n' , ...
                    '%d files outside MATLAB, %d of them working copies from a \\scratch\\ folder:\n' ] , ...
                  datestr( now , 'yyyy-mm-dd HH:MM:SS' ) , version , commit , src , numel( M ) , nScratch );
  t = [ head , man ];
  L = splitlines( t );  L = L( ~cellfun( 'isempty' , L ) );
  fid = fopen( fullfile( d , 'convert_to_MI3D_buildinfo.m' ) , 'w' , 'n' , 'UTF-8' );
  fprintf( fid , 'function t = convert_to_MI3D_buildinfo()\n%%CONVERT_TO_MI3D_BUILDINFO  generated by build_convert: what this executable was built from\n' );
  fprintf( fid , 't = [ ...\n' );
  for k = 1:numel( L ), fprintf( fid , '  ''%s'' newline ...\n' , strrep( L{k} , '''' , '''''' ) ); end
  fprintf( fid , '  ];\nend\n' );
  fclose( fid );
end


function stale_( src )
%STALE_  las DLL y los prototipos de src, no mas viejos que los fuentes de ..\cpp (si src es
% el matlab\ del repositorio: con otro src no se sabe de que fuentes salen)
  cpp = fullfile( fileparts( src ) , 'cpp' );
  if ~isfile( fullfile( cpp , 'build.bat' ) ), return; end
  S = [ dir( fullfile( cpp , '*.cpp' ) ) ; dir( fullfile( cpp , '*.hpp' ) ) ; dir( fullfile( cpp , '*.h' ) ) ; dir( fullfile( cpp , 'build.bat' ) ) ];
  [ tS , k ] = max( [ S.datenum ] );
  old = {};
  for f = { 'i3d.dll' , 'mi3d.dll' , 'i3d_proto.m' , 'mi3d_proto.m' }
    d = dir( fullfile( src , f{1} ) );
    if d.datenum < tS, old{end+1} = sprintf( '%s (%s)' , f{1} , d.date ); end %#ok<AGROW>
  end
  if ~isempty( old )
    error( 'build_convert:stale' , 'Older than cpp\\%s (%s): %s. Run buildI3Dlibrary first; nothing was compiled.' , ...
           S(k).name , S(k).date , strjoin( old , ', ' ) );
  end
end
