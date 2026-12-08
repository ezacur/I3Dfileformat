function v = dcmjsondecode( J )
%DCMJSONDECODE  One attribute in the DICOM JSON Model back to the variable dicominfo gives.
%
%   v = dcmjsondecode( '{"vr":"SQ","Value":[{...},...]}' )
%
%   The inverse of dcmjsonencode: the VR, which travels with the value, says
%   what to build -- a struct of Item_1..Item_n for SQ, a person-name struct
%   for PN, a char row for text (values joined with '\'), a scalar or a column
%   of the right class for numbers, a column for binaries. Inside an item the
%   tags become dicominfo's field names (dcmjsondict), and private tags
%   Private_GGGG_EEEE / Private_GGGG_EExx_Creator.
%
%   Its own small JSON parser (no jsondecode): numbers are kept as text until
%   the VR says their class, so a 64-bit integer or a double reads back bit for
%   bit, and the order of the items and of the values is kept.
%
% See also dcmjsonencode, dcmjsondict.

  % un JSON roto da SIEMPRE dcmjson:decode (2026-11-30, la auditoria MI119: 1 de cada 10
  % salia como MATLAB:badsubscript o MATLAB:hex2dec:..., y el mensaje no decia que el JSON
  % estaba mal); el error de MATLAB va detras, como causa
  try
    T = parse_( J );
    v = attr_( T , '' , dcmjsondict() );
  catch E
    if startsWith( E.identifier , 'dcmjson:' ), rethrow( E ); end
    X = MException( 'dcmjson:decode' , 'not valid DICOM JSON: %s' , E.message );
    throw( addCause( X , E ) );
  end
end

% ---------------------------------------------------------------- the JSON tree -> MATLAB
function v = attr_( N , name , D )
  if N.t ~= 'o', error( 'dcmjson:decode' , '%s: an attribute must be a JSON object' , name ); end
  vr = field_( N , 'vr' );
  if isempty( vr ) || vr.t ~= 's', error( 'dcmjson:decode' , '%s: no "vr"' , name ); end
  vr = vr.v;
  V = field_( N , 'Value' );
  B = field_( N , 'InlineBinary' );
  switch vr
    case 'SQ'
      v = struct();
      if isempty( V ), return; end
      for k = 1:numel( V.v ), v.( sprintf( 'Item_%d' , k ) ) = dataset_( V.v{k} , D ); end

    case 'PN'
      P = { 'FamilyName' , 'GivenName' , 'MiddleName' , 'NamePrefix' , 'NameSuffix' };
      if isempty( V ), v = cell2struct( repmat( { '' } , 5 , 1 ) , P , 1 ); return; end
      S = cell( 1 , numel( V.v ) );
      for k = 1:numel( V.v )
        a = '';
        if V.v{k}.t == 'o'
          A = field_( V.v{k} , 'Alphabetic' );
          if ~isempty( A ), a = A.v; end
          if numel( V.v{k}.k ) > double( ~isempty( A ) ), error( 'dcmjson:decode' , '%s: only Alphabetic person names' , name ); end
        end
        c = strsplit( a , '^' , 'CollapseDelimiters' , false );
        if numel( c ) > 5, error( 'dcmjson:decode' , '%s: more than 5 name parts' , name ); end
        S{k} = cell2struct( c(:) , P( 1:numel( c ) ) , 1 );
      end
      try, v = [ S{:} ]; catch, error( 'dcmjson:decode' , '%s: person names with different parts' , name ); end

    case { 'AE' , 'AS' , 'CS' , 'DA' , 'DT' , 'LO' , 'SH' , 'TM' , 'UC' , 'UI' , 'LT' , 'ST' , 'UT' , 'UR' }
      v = '';
      if isempty( V ), return; end
      c = cellfun( @(x) txt_( x ) , V.v , 'un' , 0 );
      v = strjoin( c , '\' );

    case { 'DS' , 'IS' , 'FD' , 'FL' , 'US' , 'SS' , 'UL' , 'SL' , 'UV' , 'SV' }
      cls = numClass_( vr );
      if isempty( V ), v = zeros( 0 , 0 , cls ); if strcmp( cls , 'double' ), v = []; end; return; end
      v = zeros( numel( V.v ) , 1 , cls );
      for k = 1:numel( V.v )
        x = V.v{k};
        if x.t ~= 'n', error( 'dcmjson:decode' , '%s: a %s value that is not a number' , name , vr ); end
        v(k) = num_( x.v , cls );
      end

    case 'AT'                                           % "GGGGEEEE" -> uint16 group, element, in turn
      v = zeros( 0 , 0 , 'uint16' );
      if isempty( V ), return; end
      v = zeros( 2 * numel( V.v ) , 1 , 'uint16' );
      for k = 1:numel( V.v )
        t = txt_( V.v{k} );
        if numel( t ) ~= 8 || ~all( isstrprop( t , 'xdigit' ) ), error( 'dcmjson:decode' , '%s: bad AT value %s' , name , t ); end   % (MI119: hex2dec lanzaba el suyo)
        v( 2*k - 1 ) = hex2dec( t(1:4) );  v( 2*k ) = hex2dec( t(5:8) );
      end

    case { 'OB' , 'OW' , 'OF' , 'OD' , 'OL' , 'OV' , 'UN' }
      cls = binClass_( vr );
      if isempty( B ), v = zeros( 0 , 0 , cls ); return; end
      b = unb64_( B.v );
      v = typecast( b(:) , cls );

    otherwise
      error( 'dcmjson:decode' , '%s: VR %s is not supported' , name , vr );
  end
end

function s = dataset_( N , D )
  if N.t ~= 'o', error( 'dcmjson:decode' , 'a sequence item must be a JSON object' ); end
  if isempty( N.k ), s = []; return; end               % an empty item: dicominfo gives []
  s = struct();
  for k = 1:numel( N.k )
    tag = upper( N.k{k} );
    if numel( tag ) ~= 8 || any( ~ismember( tag , '0123456789ABCDEF' ) ), error( 'dcmjson:decode' , '"%s" is not a tag' , N.k{k} ); end
    s.( nameOf_( tag , D ) ) = attr_( N.v{k} , tag , D );
  end
end

function name = nameOf_( tag , D )
  if isKey( D.byTag , tag ), name = D.byTag( tag ).name; return; end
  g = hex2dec( tag(1:4) );  e = hex2dec( tag(5:8) );
  if mod( g , 2 ) == 1 && e >= 16 && e <= 255
    name = sprintf( 'Private_%s_%sxx_Creator' , lower( tag(1:4) ) , lower( tag(7:8) ) );
  elseif mod( g , 2 ) == 1
    name = sprintf( 'Private_%s_%s' , lower( tag(1:4) ) , lower( tag(5:8) ) );
  else
    error( 'dcmjson:decode' , 'tag %s is not in the DICOM dictionary' , tag );
  end
end

function x = field_( N , key )
  x = [];
  i = find( strcmp( N.k , key ) , 1 );
  if ~isempty( i ), x = N.v{i}; end
end

function a = txt_( x )
  switch x.t
    case 's', a = x.v;
    case 'z', a = '';                                   % null: an empty value among others
    otherwise, error( 'dcmjson:decode' , 'a text value that is not a string' );
  end
end

function y = num_( t , cls )
  switch cls
    case { 'double' , 'single' }
      y = str2double( t );
      if isnan( y ), error( 'dcmjson:decode' , 'bad number %s' , t ); end
      if strcmp( cls , 'single' ), y = single( y ); end
    case { 'int64' , 'uint64' }
      if any( t == '.' | t == 'e' | t == 'E' ), error( 'dcmjson:decode' , 'not an integer: %s' , t ); end
      neg = t(1) == '-';  d = t( 1 + neg : end ) - '0';
      y = zeros( 1 , 1 , cls );
      for k = 1:numel( d ), y = y * 10 + cast( d(k) , cls ); end   % exact, digit by digit
      if neg, y = -y; end
    otherwise
      y = str2double( t );
      if isnan( y ) || y ~= fix( y ), error( 'dcmjson:decode' , 'not an integer: %s' , t ); end
      if y < double( intmin( cls ) ) || y > double( intmax( cls ) ), error( 'dcmjson:decode' , '%s out of range for %s' , t , cls ); end
      y = cast( y , cls );
  end
end

function c = numClass_( vr )
  switch vr
    case { 'DS' , 'IS' , 'FD' }, c = 'double';
    case 'FL', c = 'single';
    case 'US', c = 'uint16';  case 'SS', c = 'int16';
    case 'UL', c = 'uint32';  case 'SL', c = 'int32';
    case 'UV', c = 'uint64';  case 'SV', c = 'int64';
  end
end

function c = binClass_( vr )
  switch vr
    case { 'OB' , 'UN' }, c = 'uint8';
    case 'OW', c = 'uint16';  case 'OL', c = 'uint32';  case 'OV', c = 'uint64';
    case 'OF', c = 'single';  case 'OD', c = 'double';
  end
end

function b = unb64_( s )
  T = zeros( 1 , 256 ) - 1;
  T( double( [ 'A':'Z' , 'a':'z' , '0':'9' , '+/' ] ) ) = 0:63;
  s = s( ~isspace( s ) );
  pad = sum( s( max( 1 , end - 1 ) : end ) == '=' );
  s( s == '=' ) = 'A';
  if mod( numel( s ) , 4 ), error( 'dcmjson:decode' , 'bad base64' ); end
  q = T( double( s ) );
  if any( q < 0 ), error( 'dcmjson:decode' , 'bad base64' ); end
  q = reshape( q , 4 , [] );
  w = q(1,:) * 262144 + q(2,:) * 4096 + q(3,:) * 64 + q(4,:);
  b = [ floor( w / 65536 ) ; mod( floor( w / 256 ) , 256 ) ; mod( w , 256 ) ];
  b = uint8( b(:).' );
  b = b( 1 : end - pad );
end

% ---------------------------------------------------------------- a small JSON parser
% A node is a struct: .t = 'o' (object: .k keys, .v values), 'a' (array: .v), 's' (string: .v),
% 'n' (number: .v its TEXT), 'b' (true/false: .v logical), 'z' (null).
function N = parse_( s )
  if ~ischar( s ), error( 'dcmjson:decode' , 'the input must be text' ); end
  s = s(:).';
  [ N , i ] = val_( s , 1 );
  i = ws_( s , i );
  if i <= numel( s ), error( 'dcmjson:decode' , 'unexpected text after the JSON, at %d' , i ); end
end

function i = ws_( s , i )
  n = numel( s );
  while i <= n && ( s(i) == ' ' || s(i) == 9 || s(i) == 10 || s(i) == 13 ), i = i + 1; end
end

function [ N , i ] = val_( s , i )
  i = ws_( s , i );
  if i > numel( s ), error( 'dcmjson:decode' , 'unexpected end of the JSON' ); end
  switch s(i)
    case '{'
      N = struct( 't' , 'o' , 'k' , { {} } , 'v' , { {} } );
      i = ws_( s , i + 1 );
      if s(i) == '}', i = i + 1; return; end
      while true
        i = ws_( s , i );
        if s(i) ~= '"', error( 'dcmjson:decode' , 'expected a key at %d' , i ); end
        [ k , i ] = str_( s , i );
        i = ws_( s , i );
        if s(i) ~= ':', error( 'dcmjson:decode' , 'expected : at %d' , i ); end
        [ x , i ] = val_( s , i + 1 );
        N.k{end+1} = k;  N.v{end+1} = x;
        i = ws_( s , i );
        if s(i) == ',', i = i + 1; continue; end
        if s(i) == '}', i = i + 1; return; end
        error( 'dcmjson:decode' , 'expected , or } at %d' , i );
      end
    case '['
      N = struct( 't' , 'a' , 'k' , { {} } , 'v' , { {} } );
      i = ws_( s , i + 1 );
      if s(i) == ']', i = i + 1; return; end
      while true
        [ x , i ] = val_( s , i );
        N.v{end+1} = x;
        i = ws_( s , i );
        if s(i) == ',', i = i + 1; continue; end
        if s(i) == ']', i = i + 1; return; end
        error( 'dcmjson:decode' , 'expected , or ] at %d' , i );
      end
    case '"'
      [ x , i ] = str_( s , i );
      N = struct( 't' , 's' , 'k' , { {} } , 'v' , x );
    case 't'
      if ~strncmp( s(i:end) , 'true' , 4 ), error( 'dcmjson:decode' , 'bad literal at %d' , i ); end
      N = struct( 't' , 'b' , 'k' , { {} } , 'v' , true );  i = i + 4;
    case 'f'
      if ~strncmp( s(i:end) , 'false' , 5 ), error( 'dcmjson:decode' , 'bad literal at %d' , i ); end
      N = struct( 't' , 'b' , 'k' , { {} } , 'v' , false );  i = i + 5;
    case 'n'
      if ~strncmp( s(i:end) , 'null' , 4 ), error( 'dcmjson:decode' , 'bad literal at %d' , i ); end
      N = struct( 't' , 'z' , 'k' , { {} } , 'v' , [] );  i = i + 4;
    otherwise
      m = regexp( s( i : min( end , i + 63 ) ) , '^-?(0|[1-9]\d*)(\.\d+)?([eE][+-]?\d+)?' , 'match' , 'once' );
      if isempty( m ), error( 'dcmjson:decode' , 'unexpected character at %d' , i ); end
      N = struct( 't' , 'n' , 'k' , { {} } , 'v' , m );  i = i + numel( m );
  end
end

function [ a , i ] = str_( s , i )
  i = i + 1;  out = {};  n = numel( s );
  while true
    j = i;
    while j <= n && s(j) ~= '"' && s(j) ~= '\', j = j + 1; end
    if j > n, error( 'dcmjson:decode' , 'unterminated string' ); end
    out{end+1} = s( i : j - 1 ); %#ok<AGROW>
    if s(j) == '"', i = j + 1; break; end
    if j + 1 > n, error( 'dcmjson:decode' , 'unterminated string' ); end   % (2026-11-30, la auditoria MI119: era MATLAB:badsubscript)
    e = s( j + 1 );
    switch e
      case '"', out{end+1} = '"';  i = j + 2; %#ok<AGROW>
      case '\', out{end+1} = '\';  i = j + 2; %#ok<AGROW>
      case '/', out{end+1} = '/';  i = j + 2; %#ok<AGROW>
      case 'b', out{end+1} = char( 8 );  i = j + 2; %#ok<AGROW>
      case 'f', out{end+1} = char( 12 ); i = j + 2; %#ok<AGROW>
      case 'n', out{end+1} = char( 10 ); i = j + 2; %#ok<AGROW>
      case 'r', out{end+1} = char( 13 ); i = j + 2; %#ok<AGROW>
      case 't', out{end+1} = char( 9 );  i = j + 2; %#ok<AGROW>
      case 'u'
        if j + 5 > n || ~all( isstrprop( s( j + 2 : j + 5 ) , 'xdigit' ) ), error( 'dcmjson:decode' , 'bad \\u escape' ); end
        out{end+1} = char( hex2dec( s( j + 2 : j + 5 ) ) ); i = j + 6; %#ok<AGROW>
      otherwise, error( 'dcmjson:decode' , 'bad escape \\%s' , e );
    end
  end
  a = [ out{:} ];
  if isempty( a ), a = ''; end
end
