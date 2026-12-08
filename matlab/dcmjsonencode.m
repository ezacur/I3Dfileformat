function J = dcmjsonencode( v , name )
%DCMJSONENCODE  A DICOM attribute (as dicominfo gives it) to the DICOM JSON Model.
%
%   J = dcmjsonencode( v , name )   name: the attribute's keyword ('ReferencedImageSequence')
%   J = dcmjsonencode( v )          only for a sequence (fields Item_1, Item_2...) or a person name
%
%   J is ONE attribute in the JSON of DICOM PS3.18 Annex F, WITH its VR, so it
%   can be decoded without knowing what it was:
%
%     '{"vr":"SQ","Value":[{"00081150":{"vr":"UI","Value":["1.2.840..."]},...},...]}'
%     '{"vr":"PN","Value":[{"Alphabetic":"MISTER^MR"}]}'
%     '{"vr":"PN"}'                     present, empty
%
%   Inside a sequence item every attribute goes by its TAG, as the standard
%   says, with its VR from MATLAB's DICOM dictionary (dcmjsondict).
%
%   WHAT IT KNOWS HOW TO WRITE, as dicominfo gives it:
%     SQ        a scalar struct with fields Item_1..Item_n (the items, in order)
%     PN        a struct (array) with FamilyName/GivenName/MiddleName/NamePrefix/NameSuffix
%     text      a char row; multiple values separated by '\' (not in LT ST UT UR)
%     numbers   DS IS FD -> double, FL -> single, US SS UL SL UV SV -> their integer class,
%               a scalar or a column; finite (JSON has no NaN or Inf)
%     binary    OB OW OF OD OL OV UN -> InlineBinary (base64)
%     private   Private_GGGG_EEEE (UN, binary) and Private_GGGG_EExx_Creator (LO)
%   Anything else THROWS (dcmjson:*). It does NOT promise that the decode gives
%   back the same variable: that is the caller's check (isidentical), e.g.
%
%     J = dcmjsonencode( v , name );
%     if isidentical( dcmjsondecode( J ) , v ), ... JSON ... else ... uneval ... end
%
% See also dcmjsondecode, dcmjsondict, uneval, isidentical.

  if nargin < 2, name = ''; end
  J = attr_( v , name , dcmjsondict() );
end

% ----------------------------------------------------------------------------
function J = attr_( v , name , D )
  vr = vrOf_( v , name , D );
  switch vr
    case 'SQ'
      if isempty( v ) && ~isstruct( v ), J = '{"vr":"SQ"}'; return; end
      if ~isstruct( v ) || ~isscalar( v ), error( 'dcmjson:SQ' , '%s: a sequence must be a scalar struct of Item_k' , name ); end
      f = fieldnames( v );
      if isempty( f ), J = '{"vr":"SQ"}'; return; end
      if ~isequal( f(:).' , arrayfun( @(k) sprintf( 'Item_%d' , k ) , 1:numel( f ) , 'un' , 0 ) )
        error( 'dcmjson:SQ' , '%s: the fields of a sequence must be Item_1..Item_%d, in order' , name , numel( f ) );
      end
      it = cell( 1 , numel( f ) );
      for k = 1:numel( f ), it{k} = dataset_( v.(f{k}) , D ); end
      J = [ '{"vr":"SQ","Value":[' , strjoin( it , ',' ) , ']}' ];

    case 'PN'
      if ~isstruct( v ), error( 'dcmjson:PN' , '%s: a person name must be a struct' , name ); end
      P = { 'FamilyName' , 'GivenName' , 'MiddleName' , 'NamePrefix' , 'NameSuffix' };
      if ~all( ismember( fieldnames( v ) , P ) ), error( 'dcmjson:PN' , '%s: unknown person name fields' , name ); end
      % the parts dicominfo gave, in their order: FamilyName first, and no gaps
      % (a trailing empty part it gave, 'A^B^^', is kept: it is a field of the struct)
      f = fieldnames( v );  n = numel( f );
      if ~isequal( f(:).' , P( 1:n ) ), error( 'dcmjson:PN' , '%s: person name fields not in DICOM order' , name ); end
      s = cell( 1 , numel( v ) );
      for k = 1:numel( v )
        c = cellfun( @(p) v(k).(p) , P( 1:n ) , 'un' , 0 );
        if ~all( cellfun( @(x) ischar( x ) && ( isempty( x ) || isrow( x ) ) , c ) ), error( 'dcmjson:PN' , '%s: person name parts must be text' , name ); end
        s{k} = strjoin( c , '^' );
      end
      if numel( v ) == 1 && n == 5 && all( cellfun( @isempty , struct2cell( v ) ) ), J = '{"vr":"PN"}'; return; end   % present, empty
      J = [ '{"vr":"PN","Value":[' , strjoin( cellfun( @(a) [ '{"Alphabetic":' , str_( a ) , '}' ] , s , 'un' , 0 ) , ',' ) , ']}' ];

    case { 'AE' , 'AS' , 'CS' , 'DA' , 'DT' , 'LO' , 'SH' , 'TM' , 'UC' , 'UI' , 'LT' , 'ST' , 'UT' , 'UR' }
      if ~ischar( v ) || ~( isempty( v ) || isrow( v ) ), error( 'dcmjson:text' , '%s (%s): not a char row' , name , vr ); end
      if isempty( v ), J = sprintf( '{"vr":"%s"}' , vr ); return; end
      if ismember( vr , { 'LT' , 'ST' , 'UT' , 'UR' } ), parts = { v }; else, parts = strsplit( v , '\' , 'CollapseDelimiters' , false ); end
      J = sprintf( '{"vr":"%s","Value":[%s]}' , vr , strjoin( cellfun( @str_ , parts , 'un' , 0 ) , ',' ) );

    case { 'DS' , 'IS' , 'FD' , 'FL' , 'US' , 'SS' , 'UL' , 'SL' , 'UV' , 'SV' }
      cls = numClass_( vr );
      if ~isa( v , cls ) || ~isreal( v ) || issparse( v ), error( 'dcmjson:number' , '%s (%s): expected a %s, got a %s' , name , vr , cls , class( v ) ); end
      if isempty( v ), J = sprintf( '{"vr":"%s"}' , vr ); return; end
      if ~iscolumn( v ), error( 'dcmjson:number' , '%s (%s): not a scalar or a column' , name , vr ); end
      if ~all( isfinite( double( v ) ) ), error( 'dcmjson:number' , '%s (%s): NaN or Inf (not in JSON)' , name , vr ); end
      t = arrayfun( @num_ , v , 'un' , 0 );
      J = sprintf( '{"vr":"%s","Value":[%s]}' , vr , strjoin( t(:).' , ',' ) );

    case 'AT'                                           % dicominfo: uint16, group and element in turn
      if ~isa( v , 'uint16' ) || mod( numel( v ) , 2 ), error( 'dcmjson:AT' , '%s (AT): expected uint16 pairs' , name ); end
      if isempty( v ), J = '{"vr":"AT"}'; return; end
      if ~iscolumn( v ), error( 'dcmjson:AT' , '%s (AT): not a column' , name ); end
      p = reshape( v , 2 , [] );
      t = arrayfun( @(k) sprintf( '"%04X%04X"' , p(1,k) , p(2,k) ) , 1:size( p , 2 ) , 'un' , 0 );
      J = [ '{"vr":"AT","Value":[' , strjoin( t , ',' ) , ']}' ];

    case { 'OB' , 'OW' , 'OF' , 'OD' , 'OL' , 'OV' , 'UN' }
      cls = binClass_( vr );
      if ~isa( v , cls ) || ~isreal( v ), error( 'dcmjson:binary' , '%s (%s): expected a %s, got a %s' , name , vr , cls , class( v ) ); end
      if isempty( v ), J = sprintf( '{"vr":"%s"}' , vr ); return; end
      if ~iscolumn( v ), error( 'dcmjson:binary' , '%s (%s): not a column' , name , vr ); end
      J = sprintf( '{"vr":"%s","InlineBinary":"%s"}' , vr , b64_( typecast( v , 'uint8' ) ) );

    otherwise
      error( 'dcmjson:vr' , '%s: VR %s is not supported' , name , vr );
  end
end

% ----------------------------------------------------------------------------
function J = dataset_( item , D )
  if isempty( item ) && isnumeric( item ) && isequal( size( item ) , [ 0 0 ] ) && isa( item , 'double' ), J = '{}'; return; end   % an empty item: dicominfo gives []
  if ~isstruct( item ) || ~isscalar( item ), error( 'dcmjson:item' , 'a sequence item must be a scalar struct' ); end
  f = fieldnames( item );
  tags = cell( size( f ) );  vals = cell( size( f ) );
  for k = 1:numel( f )
    tags{k} = tagOf_( f{k} , D );
    vals{k} = attr_( item.(f{k}) , f{k} , D );
  end
  [ tags , o ] = sort( tags );  vals = vals( o );
  if numel( unique( tags ) ) < numel( tags ), error( 'dcmjson:item' , 'two fields of an item have the same tag' ); end
  J = [ '{' , strjoin( cellfun( @(t,x) [ '"' , t , '":' , x ] , tags(:).' , vals(:).' , 'un' , 0 ) , ',' ) , '}' ];
end

function tag = tagOf_( name , D )
  if isKey( D.byName , name ), tag = D.byName( name ).tag; return; end
  t = regexp( name , '^Private_([0-9A-Fa-f]{4})_([0-9A-Fa-f]{2})xx_Creator$' , 'tokens' , 'once' );
  if ~isempty( t ), tag = upper( [ t{1} , '00' , t{2} ] ); return; end
  t = regexp( name , '^Private_([0-9A-Fa-f]{4})_([0-9A-Fa-f]{4})$' , 'tokens' , 'once' );
  if ~isempty( t ), tag = upper( [ t{1} , t{2} ] ); return; end
  error( 'dcmjson:name' , '%s: not in the DICOM dictionary' , name );
end

function vr = vrOf_( v , name , D )
  vr = '';
  if ~isempty( name )
    if isKey( D.byName , name ), vr = D.byName( name ).vr;
    elseif ~isempty( regexp( name , '^Private_[0-9A-Fa-f]{4}_[0-9A-Fa-f]{2}xx_Creator$' , 'once' ) ), vr = 'LO';
    elseif ~isempty( regexp( name , '^Private_[0-9A-Fa-f]{4}_[0-9A-Fa-f]{4}$' , 'once' ) ),           vr = privateVR_( v );
    end
  end
  if isempty( vr )
    if isstruct( v ) && isscalar( v ) && all( strncmp( fieldnames( v ) , 'Item_' , 5 ) ), vr = 'SQ';
    elseif isstruct( v ) && ~isempty( fieldnames( v ) ) && all( ismember( fieldnames( v ) , { 'FamilyName' , 'GivenName' , 'MiddleName' , 'NamePrefix' , 'NameSuffix' } ) ), vr = 'PN';
    else, error( 'dcmjson:vr' , '%s: no VR (not in the dictionary, and not a sequence or a person name)' , name );
    end
  end
  if any( vr == '|' )                                   % e.g. US|SS, OB|OW: the one the class says
    opts = strsplit( vr , '|' );
    ok = false( size( opts ) );
    for k = 1:numel( opts )
      c = '';
      if ismember( opts{k} , { 'DS' , 'IS' , 'FD' , 'FL' , 'US' , 'SS' , 'UL' , 'SL' , 'UV' , 'SV' } ), c = numClass_( opts{k} );
      elseif ismember( opts{k} , { 'OB' , 'OW' , 'OF' , 'OD' , 'OL' , 'OV' , 'UN' } ),            c = binClass_( opts{k} );
      end
      ok(k) = ~isempty( c ) && isa( v , c );
    end
    if nnz( ok ) ~= 1, error( 'dcmjson:vr' , '%s: VR %s, and a %s does not tell which' , name , vr , class( v ) ); end
    vr = opts{ ok };
  end
end

function vr = privateVR_( v )
% A private attribute has no entry in the dictionary: dicominfo gives raw bytes
% (uint8) when the file did not say its VR, and a typed value when it did
% (explicit VR). The VR is then the one that class means -- the value comes back
% exactly, though the file may have said, e.g., DS where this says FD.
  switch class( v )
    case 'uint8',  vr = 'UN';
    case 'double', vr = 'FD';   case 'single', vr = 'FL';
    case 'uint16', vr = 'US';   case 'int16',  vr = 'SS';
    case 'uint32', vr = 'UL';   case 'int32',  vr = 'SL';
    case 'uint64', vr = 'UV';   case 'int64',  vr = 'SV';
    case 'char',   vr = 'UT';
    case 'struct'
      if isscalar( v ) && all( strncmp( fieldnames( v ) , 'Item_' , 5 ) ), vr = 'SQ';
      else, error( 'dcmjson:vr' , 'a private struct that is not a sequence' );
      end
    otherwise, error( 'dcmjson:vr' , 'a private %s' , class( v ) );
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

function x = getf_( s , f )
  if isfield( s , f ), x = s.(f); else, x = ''; end
end

function t = num_( x )                                  % the shortest text that reads back bit for bit
  % un uint64 por encima de intmax('int64') con '%d' salia '1.844674e+19' (2026-11-30, la auditoria MI119)
  if isa( x , 'uint64' ), t = sprintf( '%lu' , x ); return; end
  if isinteger( x ), t = sprintf( '%d' , x ); return; end
  if isa( x , 'single' ), P = 6:9; else, P = 15:17; end
  for p = P
    t = sprintf( '%.*g' , p , x );
    y = str2double( t );
    if isa( x , 'single' ), y = single( y ); end
    if isequal( typecast( y , 'uint8' ) , typecast( x , 'uint8' ) ), return; end
  end
end

function s = str_( a )                                  % a JSON string
  a = strrep( a , '\' , '\\' );
  a = strrep( a , '"' , '\"' );
  c = a < 32;
  if any( c )
    out = cell( 1 , numel( a ) );
    for k = 1:numel( a )
      if c(k), out{k} = sprintf( '\\u%04x' , double( a(k) ) ); else, out{k} = a(k); end
    end
    a = [ out{:} ];
  end
  s = [ '"' , a , '"' ];
end

function s = b64_( b )
  T = [ 'A':'Z' , 'a':'z' , '0':'9' , '+/' ];
  b = double( b(:).' );  n = numel( b );
  pad = mod( 3 - mod( n , 3 ) , 3 );
  b = [ b , zeros( 1 , pad ) ];
  b = reshape( b , 3 , [] );
  w = b(1,:) * 65536 + b(2,:) * 256 + b(3,:);
  q = [ floor( w / 262144 ) ; mod( floor( w / 4096 ) , 64 ) ; mod( floor( w / 64 ) , 64 ) ; mod( w , 64 ) ];
  s = T( q(:).' + 1 );
  if pad, s( end - pad + 1 : end ) = '='; end
end
