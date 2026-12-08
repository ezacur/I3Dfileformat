function D = dcmjsondict()
%DCMJSONDICT  The DICOM dictionary that dcmjsonencode / dcmjsondecode use.
%
%   D = dcmjsondict()
%     D.byName( 'StudyInstanceUID' )  ->  struct( 'tag' , '0020000D' , 'vr' , 'UI' )
%     D.byTag( '0020000D' )           ->  struct( 'name' , 'StudyInstanceUID' , 'vr' , 'UI' )
%
%   It is read ONCE (persistent) from the text dictionary MATLAB's dicominfo
%   uses (dicomdict('get'), its .txt), so the names are those dicominfo gives
%   as field names. Repeating groups (50xx, 60xx...) are left out: they have
%   no single tag.
%
% See also dcmjsonencode, dcmjsondecode, dicomdict.

  persistent DD
  if ~isempty( DD ), D = DD; return; end

  f = '';
  try, f = dicomdict( 'get' ); end %#ok<TRYNC>
  txt = '';
  if ~isempty( f )
    [ p , n ] = fileparts( f );
    txt = fullfile( p , [ n , '.txt' ] );
  end
  if isempty( txt ) || ~isfile( txt ), txt = which( 'dicom-dict.txt' ); end
  if isempty( txt ) || ~isfile( txt ), error( 'dcmjson:dictionary' , 'the DICOM text dictionary (dicom-dict.txt) was not found' ); end

  T = regexp( fileread( txt ) , '\((\w{4}),(\w{4})\)\t([A-Z/|]+)\t(\w+)\t' , 'tokens' );
  byName = containers.Map( 'KeyType' , 'char' , 'ValueType' , 'any' );
  byTag  = containers.Map( 'KeyType' , 'char' , 'ValueType' , 'any' );
  for k = 1:numel( T )
    g = upper( T{k}{1} );  e = upper( T{k}{2} );
    if any( [ g , e ] == 'X' ), continue; end            % repeating groups: no single tag
    tag = [ g , e ];
    vr = strrep( T{k}{3} , '/' , '|' );  name = T{k}{4};       % 'US/SS' in MATLAB's file
    if ~isKey( byName , name ), byName( name ) = struct( 'tag' , tag , 'vr' , vr ); end
    byTag( tag ) = struct( 'name' , name , 'vr' , vr );
  end
  DD = struct( 'byName' , byName , 'byTag' , byTag , 'file' , txt );
  D = DD;
end
