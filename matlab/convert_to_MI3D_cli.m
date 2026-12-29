function code = convert_to_MI3D_cli( varargin )
%CONVERT_TO_MI3D_CLI   convert_to_MI3D desde la linea de comandos (compilado con build_convert)
%
%   convert_to_MI3D <folder|x.dcmz|x.zip> [outdir] [-t1|-t01] [-info] [-threads N]
%                   [-droprepeated] [-orientationthreshold V] [-alignedthreshold V]
%                   [-exclude NAME ...] [-safe] [-report FILE] [--]
%   convert_to_MI3D -h          las opciones (solo: con algo mas es un error, codigo 2)
%   convert_to_MI3D -version    con que se compilo (fecha, MATLAB, manifiesto de mTools)
%
% Las opciones, y lo que imprime -h, estan en HELP_ (abajo): el ejecutable no tiene este
% comentario. Codigos de salida:
%   0  todo escrito
%   1  algun estudio no se escribio, o quedo INCOMPLETO (una pila que no se leyo entera,
%      un info.* perdido: REPORT 'stack', 'metadata')
%   2  un error: argumentos, carpeta...
%   3  no se convirtio NADA: ni un .mi3d escrito (una carpeta vacia, sin DICOM, o con todo
%      rechazado)
%   4  (solo el .exe, sin -safe) MATLAB MURIO a mitad: un lector de DICOM puede matarlo con un
%      fichero roto o raro. Lo dice, en ingles, y pide -safe (abajo, EL VIGILANTE)
% Al final, en STDERR, lo que no se convirtio, agrupado por motivo (con un fichero de
% ejemplo), y con -report FILE el REPORT entero en FILE (una linea por entrada: estudio,
% que, motivo, separados por tabuladores, UTF-8).
%
% 2026-11-27, la auditoria MI3, MI15-MI19: antes, codigo 0 cuando no se convertia nada y
% el REPORT no salia nunca del exe; -h solo daba la linea de uso y en cualquier posicion
% anulaba lo demas; -threads 2000 pasaba la validacion y fallaba con outdir ya creado; una
% carpeta que empezara por '-' no se podia dar (ahora: '--' acaba las opciones); en MATLAB
% dejaba DefaultCharacterSet en UTF-8 (ahora lo restaura); y los avisos salian con su pila
% de MATLAB (ahora sin ella: backtrace apagado mientras corre).
%
% EL VIGILANTE (2026-11-27, Ernesto): sin -safe, un lector de DICOM (DICOMheader, escalones 4-5;
% dicomread...) puede matar MATLAB con un fichero roto, y el .exe moria sin decir nada (en los
% logs, 'Access violation' y un volcado). Ahora el .exe compilado, sin -safe, no convierte: se
% lanza a si mismo como HIJO (--child FILE, interno) y lo espera. El hijo apunta en FILE cada
% paso (convert_to_MI3D 'Progress': el estudio, las reservas de 0 bytes) y, al acabar, 'exit N'.
% Si el hijo termina sin esa linea, murio: el padre borra las reservas de 0 bytes que dejo (y
% su .mi3d.part<PID>) y sus temporales de la libreria (<sandbox>\pid<PID>_*, sandfilePID; 2026-12-01,
% la auditoria MI104, MI114), dice en que estudio y que hay que volver a lanzarlo con -safe, y sale
% con 4. Cuesta arrancar el MATLAB Runtime dos veces. Con -safe no hace falta (los lectores que
% pueden matar MATLAB van en un MATLAB aparte, DICOMchild); en MATLAB, sin compilar, no hay
% vigilante (lo que muere es la sesion).
% -overwrite YA NO EXISTE (2026-11-27): nada se salta ni se sobrescribe; un nombre que ya existe
% da otro con '_' (convert_to_MI3D). Es una opcion desconocida (codigo 2).
%
% EL GUARDIAN (2026-11-30, la auditoria MI102, MI126): compilado, un powershell.exe aparte, SIN
% consola compartida (no le llega el Ctrl+C de esta), espera a que acaben este proceso y el que
% convierte (el hijo, o este mismo con -safe). Si este muere antes (taskkill, cerrar la ventana,
% Ctrl+C, Ctrl+Break), mata al hijo (antes seguia convirtiendo solo hasta el final), y si la
% conversion no llego a 'exit N', borra lo que dejo: las reservas de 0 bytes, sus .part<PID>_<n> y
% el fichero de progreso. (Ni el codigo de salida ni un mensaje tras Ctrl+C: eso lo decide el
% runtime de MATLAB, que muere con el evento.)
%
% EL HIJO VIGILA AL PADRE (2026-12-02, ronda 5 de la auditoria MI102): ademas, el hijo recibe el
% PID del vigilante ('--parent PID', interno) y lo mira cada 0,2 s con un timer de MATLAB y en cada
% paso del progreso ('Watch' de convert_to_MI3D: cada estudio, reserva, escrito); si ya no esta,
% borra lo suyo (reservas de 0 bytes, sus .part<PID>, el fichero de progreso) y se termina. Asi
% para aunque no haya guardian (un powershell bloqueado por una directiva, o matado antes). Sin MEX
% ni codigo nativo no es instantaneo: el timer solo corre entre sentencias de codigo M, asi que
% tarda de 0,2 s a lo que dure la llamada compilada en curso (un dicomread, un write de la DLL); el
% guardian, desde fuera, no espera a eso. Instantaneo (que el hijo muera A LA VEZ que el padre)
% solo con un Job Object con KILL_ON_JOB_CLOSE, que pide codigo nativo.
%
% EL HIJO DE -safe (2026-11-30, la auditoria MI121): compilado, DICOMchild no lanza matlab.exe
% sobre los .m cifrados del .exe sino ESTE MISMO .exe con '--dicomchild-serve <carpeta>' (lado de
% la libreria); aqui, ese primer argumento llama a DICOMchild.serve( <carpeta> ) y sale, sin
% vigilante ni nada mas.
%
% En MATLAB tambien vale:  convert_to_MI3D_cli( 'D:\DICOMS\estudio' , 'E:\out' , '-t1' )
%
% See also convert_to_MI3D, build_convert.

  code = 2;
  % el hijo de DICOMchild en el .exe (MI121): nada mas que servir
  if numel( varargin ) >= 2 && strcmp( char( varargin{1} ) , '--dicomchild-serve' )
    try, DICOMchild.serve( char( varargin{2} ) );  code = 0;
    catch E, fprintf( 2 , 'convert_to_MI3D --dicomchild-serve: %s\n' , E.message );  code = 2;
    end
    exit_( code );  return;
  end
  % calllib pasa las cadenas en este juego de caracteres, y las DLL quieren UTF-8 (el
  % ejecutable arranca con el de Windows). En MATLAB, el de la sesion se restaura al salir
  cs = feature( 'DefaultCharacterSet' );
  bt = warning( 'query' , 'backtrace' );
  if ~isdeployed, RESTORE = onCleanup( @() restore_( cs , bt ) ); end %#ok<NASGU>
  try
    feature( 'DefaultCharacterSet' , 'UTF-8' );
    warning( 'off' , 'backtrace' );                       % un aviso es una linea, no una pila de MATLAB (MI19)

    pos = {};  opts = {};  ex = {};  report = '';  k = 1;  wantHelp = false;  wantVersion = false;  ended = false;
    child = '';  safe = false;  parent = [];  PW = [];
    while k <= numel( varargin )
      a = char( varargin{k} );
      if ended, pos{end+1} = a;  k = k + 1;  continue; end %#ok<AGROW>
      switch lower( a )
        case '--',                                 ended = true;
        case { '-h' , '-help' , '--help' , '/?' }, wantHelp = true;
        case { '-version' , '--version' },         wantVersion = true;
        case '-t1',      opts = [ opts , { 'T1' , true } ];   %#ok<AGROW>
        case '-t01',     opts = [ opts , { 'T01' , true } ];  %#ok<AGROW>
        case '-info',    opts = [ opts , { 'Info' , true } ]; %#ok<AGROW>
        case '-droprepeated', opts = [ opts , { 'DropRepeated' , true } ]; %#ok<AGROW>
        case '-safe',         opts = [ opts , { 'Safe' , true } ];  safe = true;   %#ok<AGROW>
        case '--child'                            % interno: el hijo del vigilante, y su fichero de progreso
          if k == numel( varargin ), error( 'convert_to_MI3D:input' , '--child needs a file' ); end
          child = char( varargin{k+1} );  k = k + 1;
        case '--parent'                           % interno: el PID del vigilante, que el hijo vigila (MI102)
          if k == numel( varargin ), error( 'convert_to_MI3D:input' , '--parent needs a process id' ); end
          parent = str2double( varargin{k+1} );  k = k + 1;
        case '-exclude'
          if k == numel( varargin ), error( 'convert_to_MI3D:input' , '-exclude needs a folder name' ); end
          ex{end+1} = char( varargin{k+1} );  k = k + 1; %#ok<AGROW>
        case '-report'
          if k == numel( varargin ), error( 'convert_to_MI3D:input' , '-report needs a file name' ); end
          report = char( varargin{k+1} );  k = k + 1;
        case '-threads'
          if k == numel( varargin ), error( 'convert_to_MI3D:input' , '-threads needs a number' ); end
          n = str2double( varargin{k+1} );  k = k + 1;
          if ~isfinite( n ) || n < 1 || n > 8 || n ~= round( n ), error( 'convert_to_MI3D:input' , '-threads needs an integer from 1 to 8' ); end   % 8 desde 2026-11-30
          opts = [ opts , { 'Threads' , n } ]; %#ok<AGROW>
        case { '-orientationthreshold' , '-alignedthreshold' }
          % los umbrales de DICOMstackCollect (2026-12-01, Ernesto, la auditoria LB119): un numero
          % finito >= 0 (0 vale, como en la libreria), o codigo 2 antes de leer nada
          if k == numel( varargin ), error( 'convert_to_MI3D:input' , '%s needs a number' , lower( a ) ); end
          v = str2double( varargin{k+1} );  k = k + 1;
          if ~isfinite( v ) || ~( v >= 0 ), error( 'convert_to_MI3D:input' , '%s needs a finite number, 0 or greater, not ''%s''' , lower( a ) , char( varargin{k} ) ); end
          if strcmpi( a , '-orientationthreshold' ), opts = [ opts , { 'OrientationThreshold' , v } ]; %#ok<AGROW>
          else,                                      opts = [ opts , { 'AlignedThreshold' , v } ];     %#ok<AGROW>
          end
        otherwise
          if startsWith( a , '-' ), error( 'convert_to_MI3D:input' , 'unknown option %s (-h for the options; a folder that starts with - goes after --)' , a ); end
          pos{end+1} = a; %#ok<AGROW>
      end
      k = k + 1;
    end
    if wantHelp || wantVersion
      if numel( varargin ) > 1, error( 'convert_to_MI3D:input' , '-h and -version go alone; nothing was converted' ); end
      if wantHelp, fprintf( '%s' , help_() ); else, version_(); end
      code = 0;
    else
      if isempty( pos ) || numel( pos ) > 2, fprintf( '%s' , usage_() );  error( 'convert_to_MI3D:input' , 'give a folder, and optionally an output folder (-h for the options)' ); end
      if numel( pos ) < 2, pos{2} = ''; end
      if ~isempty( ex ), opts = [ opts , { 'Exclude' , ex } ]; end

      if isdeployed && ~safe && isempty( child )
        % EL VIGILANTE: la conversion, en un hijo; si muere, se dice (arriba)
        code = watch_( varargin );
      else
        if isdeployed && isempty( child )
          % -safe compilado: la conversion aqui mismo, con su progreso y el guardian (MI126)
          child = [ tempname '.progress' ];
          guard_( feature( 'getpid' ) , feature( 'getpid' ) , child );
        end
        if ~isempty( child ), opts = [ opts , { 'Progress' , child } ]; end
        if isdeployed && ~isempty( child ) && ~isempty( parent )   % el hijo vigila al padre (MI102)
          [ PW , chk ] = parentWatch_( parent , child );
          if ~isempty( chk ), opts = [ opts , { 'Watch' , chk } ]; end   % y en cada paso de 'Progress'
        end
        [ files , failed , R ] = convert_to_MI3D( pos{1} , pos{2} , opts{:} );
        problems_( R );
        if ~isempty( report ), report_( report , R ); end
        if failed
          code = 1;  fprintf( 2 , 'convert_to_MI3D: %d studies NOT written or INCOMPLETE\n' , failed );
        elseif isempty( files )
          code = 3;  fprintf( 2 , 'convert_to_MI3D: nothing was converted\n' );
        else
          code = 0;
        end
      end
    end
  catch E
    fprintf( 2 , 'convert_to_MI3D: %s\n' , E.message );
    code = 2;
  end
  stopWatch_( PW );                                                          % (MI102) ya no hace falta vigilar al padre
  if ~isempty( child ), line_( child , sprintf( 'exit %d' , code ) ); end    % el hijo acabo: no murio
  if isdeployed && safe && ~isempty( child ), delete_( child ); end          % -safe: su propio progreso
  exit_( code );
end


function code = watch_( args )
%WATCH_  EL VIGILANTE (ver arriba): este mismo .exe con '--child FILE' y los mismos argumentos,
% en la misma consola; espera. Si acaba con 'exit N' en FILE, N. Si no, MATLAB murio: borra las
% reservas de 0 bytes que quedaron (y su .part<PID>), lo dice, y 4
  prog = [ tempname '.progress' ];
  PC = onCleanup( @() delete_( prog ) ); %#ok<NASGU>
  exe = char( System.Diagnostics.Process.GetCurrentProcess().MainModule.FileName );
  a = [ { '--child' , prog , '--parent' , sprintf( '%d' , feature( 'getpid' ) ) } , cellfun( @char , args , 'un' , 0 ) ];
  psi = System.Diagnostics.ProcessStartInfo( exe , strjoin( cellfun( @winarg_ , a , 'un' , 0 ) , ' ' ) );
  psi.UseShellExecute = false;                            % sin cmd.exe, y en esta consola
  p = System.Diagnostics.Process.Start( psi );
  guard_( feature( 'getpid' ) , double( p.Id ) , prog );   % si este muere, el hijo tambien (MI102)
  p.WaitForExit();
  ec = double( p.ExitCode );  pid = double( p.Id );
  L = {};  if isfile( prog ), L = splitlines( fileread( prog ) ); end
  L = L( ~cellfun( 'isempty' , L ) );
  e = L( startsWith( L , 'exit ' ) );
  if ~isempty( e ), code = str2double( e{end}(6:end) ); return; end

  % MURIO. Sus temporales de la libreria (2026-12-01, la auditoria MI104, MI114): el diccionario de
  % dicominfoDICOMheader, las copias de safedicomread y de un zip... llevan su PID,
  % <sandbox>\pid<PID>_*, y sandfilePID los borra (ficheros y carpetas). Antes quedaban en la
  % carpeta compartida de los .exe y, con 9, ninguna conversion de este usuario leia cabeceras.
  % (El siguiente proceso que pida un temporal tambien barre los de PID muertos: esto es lo inmediato)
  try, sandfilePID( 'clean' , pid ); catch E, warning( 'convert_to_MI3D:temporaries' , 'the temporary files of the crashed process were not removed: %s' , E.message ); end
  % Lo que quedo a medias: las reservas no escritas ni soltadas
  [ res , kept ] = leftovers_( L , pid );
  st = L( startsWith( L , 'study ' ) );
  if isempty( st ), where = 'while reading the DICOM headers';
  else,             where = [ 'while converting study ' st{end}(7:end) ];
  end
  fprintf( 2 , [ '\nconvert_to_MI3D: MATLAB CRASHED (exit code 0x%08X) %s.\n' ...
                 'Some damaged or unusual DICOM files crash MATLAB''s readers. Run it again adding the option -safe\n' ...
                 '(it reads them in a separate MATLAB, so a crash only loses that file; it needs MATLAB installed).\n' ] , ...
           typecast( int32( ec ) , 'uint32' ) , where );
  if ~isempty( res ), fprintf( 2 , 'convert_to_MI3D: its unfinished output was removed: %s\n' , strjoin( res , ', ' ) ); end
  if ~isempty( kept ), fprintf( 2 , 'convert_to_MI3D: was written before the crash (check it): %s\n' , strjoin( kept , ', ' ) ); end
  code = 4;
end


function [ gone , kept ] = leftovers_( L , pid )
%LEFTOVERS_  lo que dejo a medias la conversion del proceso PID, segun las lineas L de su fichero de
% progreso: las reservas no escritas ni soltadas (borradas si siguen de 0 bytes) y sus .part<PID> y
% .part<PID>_<n> (FM116). GONE, las reservas que ya no estan; KEPT, las que se escribieron enteras
% antes (MI103: lo que se dice es lo que de verdad paso)
  res = {};
  for q = 1:numel( L )
    [ w , r ] = strtok( L{q} , ' ' );  r = strtrim( r );
    switch w
      case 'reserve',             res{end+1} = r; %#ok<AGROW>
      case { 'release' , 'written' }, res( strcmp( res , r ) ) = [];
    end
  end
  gone = {};  kept = {};
  for q = 1:numel( res )
    d = dir( res{q} );  if isscalar( d ) && d.bytes == 0, delete_( res{q} ); end
    delete_( sprintf( '%s.part%d' , res{q} , pid ) );
    for x = dir( sprintf( '%s.part%d_*' , res{q} , pid ) ).', delete_( fullfile( x.folder , x.name ) ); end
    if isfile( res{q} ), kept{end+1} = res{q}; else, gone{end+1} = res{q}; end %#ok<AGROW>
  end
end


function [ T , chk ] = parentWatch_( ppid , prog )
%PARENTWATCH_  EL HIJO VIGILA AL PADRE (2026-12-02, ronda 5 de la auditoria MI102): un timer de
% MATLAB mira cada 0,2 s si el vigilante (PPID, el .exe que el usuario lanzo) sigue vivo, por un
% System.Diagnostics.Process tomado al empezar (su handle: un PID reutilizado no lo engana). Si ya
% no esta (taskkill, cerrar su ventana...), el hijo PARA: borra lo suyo (orphan_) y sale. Sin MEX ni
% codigo nativo: el timer interrumpe el codigo M entre sentencias (no dentro de una funcion
% compilada larga: un dicomread, un write de la DLL); para eso sigue el guardian (guard_), que lo
% mata desde fuera en ~0,2 s. Los dos borran lo mismo y da igual cual llegue antes. CHK, la misma
% comprobacion para 'Watch' de convert_to_MI3D, en cada paso del progreso: MEDIDO 2026-12-02, tras
% un write largo de la DLL el callback del timer no llegaba a correr antes de que acabara el
% estudio siguiente; con CHK, el hijo para en el primer paso despues del write
  T = [];  chk = [];
  try
    p = System.Diagnostics.Process.GetProcessById( ppid );
    me = System.Diagnostics.Process.GetCurrentProcess();
    if ~strcmpi( char( p.ProcessName ) , char( me.ProcessName ) ), orphan_( prog ); end   % ese PID ya es otro programa
  catch
    orphan_( prog );                                    % el padre ya no estaba al empezar
  end
  chk = @() parentCheck_( p , prog );                   % convert_to_MI3D la llama en cada paso ('Watch')
  try
    T = timer( 'Name' , 'convert_to_MI3D:parent' , 'ExecutionMode' , 'fixedSpacing' , 'Period' , 0.2 , 'BusyMode' , 'drop' , ...
               'TimerFcn' , @( ~ , ~ ) parentCheck_( p , prog ) );
    start( T );
  catch E
    warning( 'convert_to_MI3D:parent' , 'the child does not watch its parent (%s): the guardian still does' , E.message );
  end
end


function parentCheck_( p , prog )
  try, gone = p.HasExited; catch, gone = true; end
  if gone, orphan_( prog ); end
end


function stopWatch_( T )
  if ~isempty( T ), try, stop( T );  delete( T ); end, end %#ok<TRYNC>
end


function orphan_( prog )
%ORPHAN_  el padre murio: el hijo borra lo suyo (las reservas de 0 bytes y los .part de su PID que
% dice su fichero de progreso, y el fichero de progreso, que es suyo desde que el padre no esta) y
% se termina. Con Process.Kill de .NET sobre si mismo, no con exit: dentro de un callback de un
% timer, en el .exe, exit no termina el proceso (MEDIDO 2026-12-02: el hijo borraba su progreso y
% seguia convirtiendo hasta el final). Sus temporales de la libreria (<sandbox>\pid<PID>_*) no:
% sandfilePID no borra los del proceso que lo pide; los barre el siguiente proceso que pida uno
  pid = feature( 'getpid' );
  L = {};  try, if isfile( prog ), L = splitlines( fileread( prog ) ); end, end %#ok<TRYNC>
  try, leftovers_( L( ~cellfun( 'isempty' , L ) ) , pid ); end %#ok<TRYNC>
  delete_( prog );
  System.Diagnostics.Process.GetCurrentProcess().Kill();
  exit( 4 );                                            % (no se llega)
end


function guard_( parent , child , prog )
%GUARD_  EL GUARDIAN (arriba; MI102, MI126): un powershell.exe sin consola compartida que espera a
% PARENT y CHILD. Si PARENT muere primero, mata a CHILD; y si la conversion no llego a 'exit N' en
% PROG y PARENT ya no esta, borra lo que dejo (reservas de 0 bytes, .part<CHILD>*, PROG)
  s = strjoin( { ...
    sprintf( '$P=%d; $C=%d; $F=''%s''' , parent , child , strrep( prog , '''' , '''''' ) ) , ...
    '$killed = $false; $pp = Get-Process -Id $P -ErrorAction SilentlyContinue; $cp = Get-Process -Id $C -ErrorAction SilentlyContinue' , ...
    'while( $true ){' , ...
    '  if( -not $cp -or $cp.HasExited ){ break }' , ...
    '  if( -not $pp -or $pp.HasExited ){ Stop-Process -Id $C -Force -ErrorAction SilentlyContinue; if( $cp ){ [void]$cp.WaitForExit( 10000 ) }; $killed = $true; break }' , ...
    '  Start-Sleep -Milliseconds 100 }' , ...
    'if( -not $killed ){ Start-Sleep -Milliseconds 500 }' , ...   % al matarlo, la limpieza ya (MI102: quien mira, mira enseguida)
    'if( $pp -and -not $pp.HasExited ){ exit }' , ...
    '$L = @(); if( Test-Path -LiteralPath $F ){ $L = @( Get-Content -LiteralPath $F -Encoding UTF8 ) }' , ...
    'if( -not ( $L | Where-Object { $_ -like ''exit *'' } ) ){' , ...
    '  $res = New-Object System.Collections.ArrayList' , ...
    '  foreach( $l in $L ){ $w, $r = $l -split '' '', 2; if( $w -eq ''reserve'' ){ [void]$res.Add( $r ) } elseif( $w -eq ''release'' -or $w -eq ''written'' ){ $res.Remove( $r ) } }' , ...
    '  foreach( $r in $res ){' , ...
    '    if( ( Test-Path -LiteralPath $r ) -and ( Get-Item -LiteralPath $r ).Length -eq 0 ){ Remove-Item -LiteralPath $r -Force -ErrorAction SilentlyContinue }' , ...
    '    Get-ChildItem -Path ( $r + ''.part'' + $C + ''*'' ) -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue } }' , ...
    'Remove-Item -LiteralPath $F -Force -ErrorAction SilentlyContinue' } , newline );
  try
    psi = System.Diagnostics.ProcessStartInfo( 'powershell.exe' , [ '-NoProfile -NonInteractive -ExecutionPolicy Bypass -EncodedCommand ' , char( matlab.net.base64encode( unicode2native( s , 'UTF-16LE' ) ) ) ] );
    psi.UseShellExecute = false;  psi.CreateNoWindow = true;     % su propia consola, oculta: el Ctrl+C de esta no le llega
    % sus entradas y salidas, PROPIAS: si heredara las de este proceso, quien lo lanzo con la
    % salida redirigida (un tubo, un fichero) la veria abierta hasta que el guardian acabe
    psi.RedirectStandardInput = true;  psi.RedirectStandardOutput = true;  psi.RedirectStandardError = true;
    System.Diagnostics.Process.Start( psi );
  catch E
    warning( 'convert_to_MI3D:guard' , 'no guardian (%s): if this process is killed, its child may go on' , E.message );
  end
end


function q = winarg_( a )
% un argumento para la linea de comandos de Windows (las reglas de CommandLineToArgvW)
  if ~isempty( a ) && ~any( ismember( a , [ ' ' char(9) '"' ] ) ), q = a; return; end
  q = '"';  nb = 0;
  for c = a
    if c == '\', nb = nb + 1;  continue; end
    if c == '"', q = [ q repmat( '\' , 1 , 2 * nb + 1 ) '"' ];  %#ok<AGROW>
    else,        q = [ q repmat( '\' , 1 , nb ) c ];            %#ok<AGROW>
    end
    nb = 0;
  end
  q = [ q repmat( '\' , 1 , 2 * nb ) '"' ];
end


function line_( f , t )
  fid = fopen( f , 'a' , 'n' , 'UTF-8' );  if fid < 0, return; end
  fprintf( fid , '%s\n' , t );  fclose( fid );
end


function delete_( f )
  if isfile( f ), try, delete( f ); end, end %#ok<TRYNC>
end


function problems_( R )
%PROBLEMS_  a STDERR, lo que no se convirtio: los fallos ('failed', 'stack', 'metadata') uno a
% uno; lo demas (menos 'skipped' y las miniaturas), agrupado por motivo, con un fichero de ejemplo
  if isempty( R ), return; end
  R = R( ~strcmp( { R.what } , 'skipped' ) & ~startsWith( { R.what } , 'thumbnail' ) );
  if isempty( R ), return; end
  one = ismember( { R.what } , { 'failed' , 'stack' , 'metadata' } );
  for r = R( one ), fprintf( 2 , '  %s: %s\n' , r.what , r.reason ); end
  R = R( ~one );
  if isempty( R ), return; end
  why = cell( size( R ) );  ex = why;
  for q = 1:numel( R )                                    % 'FICHERO: motivo' (una ruta lleva 'C:\', no ': ')
    t = regexp( R(q).reason , '^(.*?): (.*)$' , 'tokens' , 'once' );
    if isempty( t ) || ~any( t{1} == '\' | t{1} == '/' ), ex{q} = '';  why{q} = R(q).reason;
    else,                                                 ex{q} = t{1};  why{q} = t{2};
    end
    why{q} = [ R(q).what ': ' why{q} ];
  end
  [ u , ~ , g ] = unique( why , 'stable' );
  for q = 1:numel( u )
    w = find( g == q );  e = ex( w );  e = e( ~cellfun( 'isempty' , e ) );
    if isempty( e ), fprintf( 2 , '  %d x %s\n' , numel( w ) , u{q} );
    else,            fprintf( 2 , '  %d x %s (e.g. %s)\n' , numel( w ) , u{q} , e{1} );
    end
  end
end


function report_( f , R )
%REPORT_  el REPORT entero, a un fichero de texto: estudio <tab> que <tab> motivo, UTF-8
  fid = fopen( f , 'w' , 'n' , 'UTF-8' );
  if fid < 0, error( 'convert_to_MI3D:report' , 'cannot write the report %s' , f ); end
  C = onCleanup( @() fclose( fid ) );
  fprintf( fid , 'study\twhat\treason\n' );
  for r = R(:).', fprintf( fid , '%s\t%s\t%s\n' , r.study , r.what , regexprep( r.reason , '[\t\r\n]+' , ' ' ) ); end
end


function s = usage_()
  s = sprintf( [ 'usage: convert_to_MI3D <folder|x.dcmz|x.zip> [outdir] [-t1|-t01] [-info] [-threads N] [-droprepeated]\n' ...
                 '                       [-orientationthreshold V] [-alignedthreshold V] [-exclude NAME ...] [-safe] [-report FILE] [--]\n' ...
                 '       convert_to_MI3D -h | -version\n' ] );
end


function s = help_()
  s = [ usage_() , sprintf( [ ...
    '\n' ...
    'Converts every DICOM file under <folder> (subfolders too; each .dcmz inside is read\n' ...
    'as a subfolder, a .zip inside is not opened), or inside x.dcmz or x.zip, to one\n' ...
    '<Person>.<StudyDescription>.mi3d per person and StudyInstanceUID (files without one:\n' ...
    'MissingStudyInstanceUID). Nothing is skipped or overwritten: if that .mi3d exists, it\n' ...
    'goes to <name>_.mi3d, <name>__.mi3d... Each one is created empty (0 bytes) when its\n' ...
    'study starts, so two conversions into the same outdir do not take the same name.\n' ...
    '\n' ...
    '  outdir          where the .mi3d go (default: the current folder)\n' ...
    '  -t1             only the first instant of each stack; the thumbnail stays animated\n' ...
    '  -t01            the same, and the thumbnail of that instant only\n' ...
    '  -info           the whole DICOM header of every file (dicominfo; slow)\n' ...
    '  -threads N      reading threads, 1 to 8 (default: 8, or the cores if fewer)\n' ...
    '  -droprepeated   of two files with the same SOPInstanceUID, drop the second\n' ...
    '  -orientationthreshold V\n' ...
    '                  the largest difference between a component of a file''s\n' ...
    '                  ImageOrientationPatient and that of the first file of its series to go\n' ...
    '                  in the same stack (default 1e-7: an IOP rounded differently in the 6th\n' ...
    '                  decimal splits the series into interleaved stacks). Raising it is up to\n' ...
    '                  you; 1e-4 (about 0.006 degrees) is the proposal; 0 asks for the same IOP\n' ...
    '  -alignedthreshold V\n' ...
    '                  the in-plane alignment tolerance, in mm (default 1e-3). Both: a finite\n' ...
    '                  number, 0 or greater; also used by merge/join when given\n' ...
    '  -exclude NAME   skip every folder with that name inside <folder>; repeatable\n' ...
    '  -safe           the readers that can crash MATLAB, in a child MATLAB (needs MATLAB);\n' ...
    '                  without it, if MATLAB crashes, this says so and asks for -safe\n' ...
    '  -report FILE    the whole REPORT (study, what, reason; tab-separated) to FILE\n' ...
    '  --              the end of the options: a folder that starts with - goes after it\n' ...
    '  -version        what this executable was built from\n' ...
    '\n' ...
    'Exit code: 0 all written; 1 some study not written or incomplete (a stack not read\n' ...
    'whole, an info.* lost); 2 an error (arguments, folder); 3 nothing converted; 4 MATLAB\n' ...
    'crashed (run again with -safe). What was not converted goes to stderr at the end,\n' ...
    'grouped by reason.\n' ] ) ];
end


function version_()
%VERSION_  compilado: lo que build_convert dejo en convert_to_MI3D_buildinfo (fecha, MATLAB,
% los ficheros de mTools con su hash: MI7); en MATLAB, de donde sale cada pieza
  try
    fprintf( '%s' , feval( 'convert_to_MI3D_buildinfo' ) );
  catch
    fprintf( 'convert_to_MI3D: not a build (running in MATLAB %s)\n' , version );
    for f = { 'convert_to_MI3D' , 'write_MI3D' , 'DICOMstackCollect' , 'DICOMheader' , 'DICOMstack' , 'fdicomread' }
      fprintf( '  %-18s %s\n' , f{1} , which( f{1} ) );
    end
  end
end


function restore_( cs , bt )
  feature( 'DefaultCharacterSet' , cs );
  warning( bt.state , 'backtrace' );
end


function exit_( code )
  % compilado, el codigo de salida del proceso; en MATLAB, solo el valor de vuelta
  if isdeployed, exit( code ); end
end
