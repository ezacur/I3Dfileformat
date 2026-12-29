function [ R0 , lost , omitted ] = write_I3D( S , fname )
%WRITE_I3D   escribe un .i3d con i3d.dll (calllib)
%
%   write_I3D( DS , fname )     un DICOMstack (una pila)
%   write_I3D( I , fname )      un I3D con su DICOMstack en I.INFO.DICOMstack
%   write_I3D( R , fname )      una struct como la de read_I3D:
%                                 R.X R.Y R.Z R.T, R.SpatialTransform, R.data,
%                                 R.thumbnail (opcional), R.INFO
%
% Un DICOMstack o un I3D se convierte primero en una R, y se escribe esa R:
% write_I3D( read_I3D( f ) , g ) reescribe f.
%
% R.INFO: un numero o una fila de numeros, un char, o un cell de char (una
% fila por texto); un struct anida (INFO.a.b es info.a.b). A la vista van
% involvedSeries, series.*, planes.* y las de ATTS_VISIBLES; las demas, en la
% parte oculta. series.* y planes.* con un valor por plano [nK nT] van al final,
% una fila por plano; planes.Filename lleva rutas absolutas, que se escriben
% relativas a $DICOMDIR$, la carpeta comun de todas.
%
% write_I3D( S , callmi3d ) es lo que usa write_MI3D: S, un miembro NUEVO de su
% escritor (mi3d.dll), con las mismas llamadas, sin pasar por disco.
% R = write_I3D( ... ) da ademas la R que escribe (la de un DICOMstack o un I3D,
% convertida). R = write_I3D( S ), sin fichero: solo la convierte, no escribe nada.
%
% [ R , lost ] = write_I3D( ... ): LOST, un cell de textos, uno por cada info.* que NO
% quedo en el fichero (la DLL lo rechazo, o su conversion fallo; tambien series.* y
% planes.*). Cada uno es ademas un aviso, como siempre; LOST es para quien tiene que
% CONTARLOS (convert_to_MI3D: un estudio con LOST no vacio es un fallo parcial; la
% auditoria MI14, 2026-11-27). Lo que se omite A PROPOSITO no cuenta: un atributo DICOM todo
% NaN (NaN es "sin valor" en DICOMstack) y los Private_* de 200 numeros o mas (los CSA de
% Siemens: bytes sin utilidad como texto). Desde 2026-11-27 un numerico de 200 o mas
% que NO es Private_* (un WindowCenter de 250 valores) SE ESCRIBE (JSON o uneval); antes
% se omitia sin aviso. Uno de 10 000 o mas, no: va a LOST.
%
% [ R , lost , omitted ] = write_I3D( ... ): OMITTED, un texto por cada info.* que se dejo
% fuera A PROPOSITO (un Private_* de 200 numeros o mas): no es un fallo, pero quien convierte
% lo dice en su REPORT ('omitted'; 2026-11-30, la auditoria MI105).
%
% LOS TEXTOS (2026-11-30, la auditoria MI105): un texto con caracteres de control (saltos de
% linea, tabuladores) va como JSON de DICOM, que los escapa y vuelve identico (read_I3D lo
% decodifica); antes se cambiaban por ' | ' y se perdian los espacios del principio. Sin
% caracteres de control, el texto TAL CUAL (sin strtrim).
%
% LO QUE NO ES UN ATRIBUTO DICOM (2026-11-30, la auditoria MI106): un R.INFO.v cuya clave no esta
% en el diccionario DICOM (dcmjsondict; ni es un Private_*) vuelve IDENTICO: como numeros si es
% una fila de 1 a 19 doubles finitos, como texto si es un char fila sin caracteres de control (o
% un cellstr fila de 2 o mas textos), y si no como JSON con su clase y su forma,
% {"matlab":"int64","size":[1,1],"value":"9007199254740993"}, que read_I3D devuelve tal cual:
% columnas, matrices, NaN, Inf, -0, logical, single, enteros de 64 bits (sin pasar por double),
% complejos, textos con saltos de linea, matrices de char, cell, struct, string. Lo que no se
% puede (datetime, function_handle, mas de 10 000 numeros, un struct o cell de 10 kB o mas) va a LOST con su clave. Cada info.*
% se escribe en su try: uno que falla no tumba el fichero. Un NaN de un DICOMstack sigue siendo
% "sin valor" (no se escribe); el de una R dada, si.
%
% ENTEROS Y REALES (2026-11-30, la auditoria MI122): los numeros de un atributo DICOM se
% escriben segun su VR: enteros (IS, US, SS, UL, SL...: SeriesNumber, InstanceNumber, Rows) sin
% '.0', 'info.SeriesNumber = 7'; reales (DS, FL, FD: TriggerTime, SliceThickness, PixelSpacing)
% con '.0' siempre, 'TriggerTime = 40.0'; lo que no tiene VR (un privado, un x* de DICOMstack),
% como reales. Igual en info.X suelto que en las filas de series.* y planes.*.
%
% EL RESCALE (2026-11-30, la auditoria MI115, MI125): data es el dato CRUDO (decision de
% Ernesto), y RescaleSlope / RescaleIntercept / RescaleType se GUARDAN cuando estan entre lo
% leido ('Info'): comunes a la pila en info.*; si cambian de corte a corte, en planes.* (un
% valor por plano); y en un DICOM Enhanced, sacados de SharedFunctionalGroupsSequence (o del
% grupo de cada fotograma, PerFrameFunctionalGroupsSequence) > PixelValueTransformationSequence.
%
% LA MINIATURA (2026-11-30, la auditoria DF126, MI124): como mucho 50 frames, los de
% unique( round( linspace( 1 , nf , min( 50 , nf ) ) ) ); una RGB de un instante se pasa con
% sus 4 dimensiones, {rows cols 3 1} (SPEC 4).
%
% logical (2026-11-30, la auditoria DF112): un R.data logical se escribe con el tipo logical
% (bytes 0/1 en JPEG-LS) y read_I3D lo devuelve logical.
%
% (2026-12-01, la auditoria DF120) un '$' en un texto de info.* lo dobla la DLL (vuelve tal
% cual; antes lo doblaba write_I3D); solo planes.Filename, la plantilla con $DICOMDIR$, va por
% add_info_rows_template. NaN, Inf y -Inf en una fila de numeros se escriben 'nan', 'inf',
% '-inf' y vuelven como NaN / Inf (un atributo DICOM TODO NaN sigue sin escribirse: sin valor).
% Un plano SIN valor en una lista NUMERICA por plano (series.SeriesNumber, planes.TriggerTime,
% planes.RescaleSlope / RescaleIntercept) se escribe 'nan' y vuelve NaN (2026-12-02, ronda 5 de
% DF120; antes la lista pasaba a texto con "" en el hueco); las listas de texto siguen con "".
%   LOS DEMAS CAMPOS de R.INFO.series y R.INFO.planes (2026-12-28, la auditoria ZD102: solo se
% escribian los nueve conocidos y el resto se perdia sin aviso): una lista de un valor por plano,
% en filas como las conocidas; un texto, una fila de numeros o cualquier otra cosa de menos de
% 10 kB, como un info.* (JSON con su clase y su forma); lo que no se puede escribir, a LOST.
% series o planes que no son un struct de 1x1, a LOST enteros.
%
% EL CORREGISTRO (2026-12-01, la auditoria DF104; SPEC 3.3): si R trae R.registration, con
% .target (un texto: a que se corregistra) y/o .transformation (4x4 que lleva esta imagen hacia
% el target, la fila 4 = 0 0 0 1), se escriben registration.target / registration.transformation;
% mal dados, el error write_I3D:registration. No se aplican a nada.
%
% EL EJE T DE UN DICOMstack (2026-11-27, la auditoria MI11): con varios instantes, T es
% el TriggerTime de cada instante (ms; la mediana de los cortes, S.times), si lo tienen
% todos los planos y crece; si no, los indices 0:nT-1 que pone I3D, como antes. Y el
% TriggerTime de cada plano va siempre a planes.TriggerTime [nK nT] (con huecos: 'nan').
%
% See also read_I3D, write_MI3D.

ATTS_VISIBLES = {...
  'PlaneName' ;...
  'SeriesNumber';'SeriesDescription';'SeriesInstanceUID';'SeriesDate';'SeriesTime';'xSeriesDatenum' ;...
  'PatientID';'AcquisitionContrast';'AcquisitionDate';'AcquisitionDateTime';...
  'AcquisitionDuration';'AcquisitionGroupLength';'AcquisitionMatrix';'AcquisitionNumber';...
  'AcquisitionTime';'AcquisitionType';'AcquisitionsInSeries';...
  'AnatomicRegionSequence';'AnatomicalOrientationType';'AngioFlag';...
  'BodyPartExamined';'CardiacNumberOfImages';'CardiacSignalSource';...
  'CardiacSynchronizationTechnique';'ColorType';'Columns';'CommentsOnThePerformedProcedureStep';...
  'ComplexImageComponent';'ConfidentialityConstraintOnPatientDataDescription';...
  'ContentDate';'ContentQualification';...
  'ContentTime';'ConversionType';'DataSetType';'DeidentificationMethod';...
  'DeidentificationMethodCodeSequence';'DeviceSerialNumber';'Format';'FormatVersion';'FrameTime';...
  'FrameType';'HeartRate';'Height';'ImageComments';'ImageFormat';'ImageGeometryType';'ImageLocation';...
  'ImageOrientation';'ImageOrientationPatient';'ImagePositionPatient';'ImageType';'InStackPositionNumber';...
  'InstanceCreationDate';'InstanceCreationTime';'InstanceCreatorUID';'InstanceNumber';...
  'InstitutionName';'InstitutionalDepartmentName';'Laterality';'LossyImageCompression';...
  'LowRRValue';'MagneticFieldStrength';'Manufacturer';'ManufacturerModelName';'MaskingImage';...
  'MediaStorageSOPClassUID';'MediaStorageSOPInstanceUID';...
  'ModalitiesInStudy';'Modality';'NominalInterval';...
  'NominalPercentageOfCardiacPhase';'NominalRespiratoryTriggerDelayTime';'NumberOfAverages';...
  'NumberOfFrames';'NumberOfFramesInOverlay_0';'NumberOfTemporalPositions';...
  'PatientAge';'PatientBreedCodeSequence';'PatientBreedDescription';...
  'PatientIdentityRemoved';'PatientOrientation';'PatientPosition';'PatientSex';...
  'PatientSize';'PatientSpeciesDescription';'PatientState';'PatientWeight';'PhaseContrast';...
  'PhotometricInterpretation';'PixelPaddingValue';...
  'PixelPresentation';'PixelRepresentation';'PixelSpacing';'PlanarConfiguration';...
  'ProtocolName';'ReferencedImageSequence';'ReferencedPatientSequence';'ReferencedPerformedProcedureStepSequence';...
  'ReferencedRawDataSequence';'ReferencedStudySequence';...
  'RequestAttributesSequence';'RequestedContrastAgent';'RequestedProcedureCodeSequence';...
  'RequestedProcedureDescription';'RequestedProcedureID';'RequestingService';...
  'RescaleIntercept';'RescaleSlope';'RescaleType';'RespiratoryIntervalTime';...
  'RespiratoryMotionCompensationTechnique';'RespiratorySignalSource';'ResponsibleOrganization';...
  'RevolutionTime';'RotationDirection';'Rows';'SOPClassUID';...
  'SOPInstanceUID';'SamplesPerPixel';'SaturationRecovery';'ScanOptions';'ScanningSequence';...
  'ScheduledProcedureStepEndDate';'ScheduledProcedureStepEndTime';...
  'ScheduledProcedureStepID';'ScheduledProcedureStepStartDate';'ScheduledProcedureStepStartTime';...
  'ScheduledStudyStartDate';'ScheduledStudyStartTime';'SequenceName';'SequenceVariant';...
  'SeriesDate';'SeriesDescription';'SeriesInstanceUID';'SeriesNumber';'SeriesTime';'SliceLocation';...
  'SliceThickness';'SmallestImagePixelValue';'SmallestPixelValueInSeries';'SoftwareVersions';...
  'SourceApplicationEntityTitle';'SourceImageSequence';'SpacingBetweenSlices';'SpatialPresaturation';...
  'SpatialResolution';'SpecialNeeds';'SpecificCharacterSet';'StackID';'StationName';'SteadyStatePulseSequence';...
  'StorageGroupLength';'StorageMediaFileSetUID';'StudyDate';'StudyDescription';...
  'StudyGroupLength';'StudyID';'StudyInstanceUID';'StudyPriorityID';'StudyStatusID';'StudyTime';...
  'TableHeight';'TableSpeed';'TagThickness';'Tagging';'TemporalPositionIdentifier';'TemporalPositionIndex';...
  'TemporalResolution';'TimeOfFlightContrast';'TimeOfLastCalibration';'TimezoneOffsetFromUTC';...
  'TotalCollimationWidth';'TransferSyntaxUID';'TransmitCoilName';'TransmitCoilType';'TriggerTime';...
  'TriggerWindow';'TypeOfPatientID';'Units';'VolumeBasedCalculationTechnique';...
  'VolumetricProperties';'Width';'WindowCenter';'WindowCenterWidthExplanation';'WindowWidth';'ZoomCenter';...
  'ZoomFactor';'xAcquisitionDatenum';'xContentDatenum';'xFrame';'xInstanceCreationDatenum';...
  'xPerformedProcedureStepEndDatenum';'xPerformedProcedureStepStartDatenum';'xPersonCount';'xR';...
  'xScheduledProcedureStepEndDatenum';'xScheduledProcedureStepStartDatenum';'xScheduledStudyStartDatenum';...
  'xSegmentNumber';'xSeriesDatenum';'xStudyDatenum';'xZ'
  };

  lost = {};  omitted = {};
  if isstruct( S ) && isscalar( S ) && isfield( S , 'data' )
    R = S;                                                % una R, como la de read_I3D
  else
    [ R , lost ] = toR_( S );                             % un DICOMstack o un I3D
  end
  if nargout, R0 = R; end                                 % la R que se escribe (write_MI3D: sus notas)
  if nargin < 2, return; end                              % R = write_I3D( S ): solo convertir

  LOG = containers.Map( 'KeyType' , 'double' , 'ValueType' , 'any' );   % lo que chk_ avisa (add_*), para LOST
  if isa( fname , 'function_handle' )                     % write_MI3D: un miembro nuevo de SU escritor (sus add_* los cuenta el)
    calli3d = fname;
  else
    loadI3Dlibrary();
    i3dnew = calllib( 'i3d' , 'i3d_new' ); CLEAN = onCleanup( @() calllib( 'i3d' , 'i3d_free' , i3dnew ) );
    calli3d = @(api,varargin) chk_( calllib( 'i3d' , ['i3d_',api] , i3dnew , varargin{:} ) , i3dnew , api , LOG );   % un rc ~= 0: error (add_*: aviso)
  end
  % el '$' de un texto de info.* (el lector sustituye $VARIABLES$; un $ literal es $$, SPEC 2) lo
  % dobla la DLL desde 2026-12-01 (la auditoria DF120: add_info_text / add_info_rows_text); antes
  % lo doblaba esto en cada llamada. Solo planes.Filename, que es una PLANTILLA con $DICOMDIR$,
  % se dobla aqui y va por add_info_rows_template, que no lo vuelve a doblar
  dollar  = @(s) strrep( s , '$' , '$$' );
  clean   = @(s) regexprep( s , '[\x00-\x1F\x7F]+' , ' | ' );   % la DLL no acepta caracteres de control en un texto

  % el comentario de cabecera: NNN.descripcion (plano)  [ I x J x K x T x C ]
  szData = size( R.data );  szData(end+1:5) = 1;
  sn = NaN; try, v = R.INFO.series.SeriesNumber(:); if iscell( v ), v = str2double( v ); end; v = v( isfinite( v ) & v ~= 0 ); if ~isempty( v ), sn = min( v ); end; end   % sin los 0 de un plano vacio; NaN en los huecos (texto en un fichero de antes)
  sd = 'unknown_SeriesDescription'; try, v = cellstr( R.INFO.series.SeriesDescription ); v = v( ~cellfun( 'isempty' , v ) ); if ~isempty( v ), sd = v{1}; end; end
  pn = ''; try, pn = [ ' (' , R.INFO.PlaneName , ')' ]; end                % una R sin PlaneName: sin el
  if isa( fname , 'function_handle' )
    calli3d( 'add_stack' ,   sprintf( '%03d.%s%s' , sn , clean( sd ) , clean( pn ) ) );   % la etiqueta del miembro: lo mismo que el comentario
  end
  calli3d( 'add_comment' ,   sprintf( '\b%03d.%s%s  [ %s ]' , sn , clean( sd ) , clean( pn ) , strjoin( arrayfun(@num2str,szData,'un',0) , ' x ' ) ) );

  calli3d( 'set_Xgrid' ,     double( R.X ) , numel( R.X ) );
  calli3d( 'set_Ygrid' ,     double( R.Y ) , numel( R.Y ) );
  calli3d( 'set_Zgrid' ,     double( R.Z ) , numel( R.Z ) );
  calli3d( 'set_Tgrid' ,     double( R.T ) , numel( R.T ) );
  calli3d( 'set_transform' , reshape( double( R.SpatialTransform ).' , 1 , [] ) );   % POR FILAS
  % el corregistro (2026-12-01, la auditoria DF104; SPEC 3.3), si R lo trae: R.registration.target
  % (un texto) y R.registration.transformation (4x4, la fila 4 = 0 0 0 1). Mal dado: error
  if isfield( R , 'registration' ) && ~isempty( R.registration )
    G = R.registration;
    if ~isstruct( G ) || ~isscalar( G ) || ~all( ismember( fieldnames( G ) , { 'target' , 'transformation' } ) )
      error( 'write_I3D:registration' , 'R.registration is a struct with .target (a text) and/or .transformation (4x4).' );
    end
    if isfield( G , 'target' )
      if ~( ( ischar( G.target ) && ( isrow( G.target ) || isempty( G.target ) ) ) || ( isstring( G.target ) && isscalar( G.target ) ) )
        error( 'write_I3D:registration' , 'R.registration.target is a text.' );
      end
      calli3d( 'set_registration_target' , char( G.target ) );
    end
    if isfield( G , 'transformation' )
      M = G.transformation;
      if ~isnumeric( M ) || ~isreal( M ) || ~isequal( size( M ) , [ 4 4 ] ) || ~all( isfinite( M(:) ) ) || ~isequal( double( M(4,:) ) , [ 0 0 0 1 ] )
        error( 'write_I3D:registration' , 'R.registration.transformation is a 4x4 of finite numbers whose 4th row is 0 0 0 1 (12 numbers, as transform).' );
      end
      calli3d( 'set_registration_transformation' , reshape( double( M ).' , 1 , [] ) );   % POR FILAS
    end
  end
  calli3d( 'set_data' ,      R.data , class( R.data ) , ndims( R.data ) , size( R.data ) );
  if isfield( R , 'thumbnail' ) && ~isempty( R.thumbnail )
  th = R.thumbnail;
  nf = size( th , 4 );
  if nf > 50, th = th( : , : , : , unique( round( linspace( 1 , nf , 50 ) ) ) ); end   % DF126: como mucho 50 frames
  if size( th , 3 ) == 3, dth = size( th , 1:4 ); else, dth = size( th ); end         % MI124: RGB de un instante, {r c 3 1}
  calli3d( 'set_thumbnail' , th , class( th ) , numel( dth ) , dth );
  end

  if isfield( R.INFO , 'involvedSeries' ), try
  is = R.INFO.involvedSeries; R.INFO = rmfields( R.INFO , 'involvedSeries' );
  if ischar( is ), is = cellstr( is ); end                                 % una sola serie: read_I3D da un char
  is = tidyColumns( is , 'Ditto' , '~' );
  calli3d( 'add_info_rows_text' , 'involvedSeries' , numel( is ) , clean( is(:) ) , repmat( {''} , numel(is) ,1) , true );
  catch E, lost = warn_( lost , 'write_I3D:involvedSeries' , 'info.involvedSeries not written: %s' , E.message );
  end; end

  % las infos, en su orden; series.* y planes.*, despues. CADA UNA EN SU try (2026-11-30, la
  % auditoria MI106): un valor que no se puede escribir (un complejo, una matriz de char...) va a
  % LOST con su clave, y no tumba el fichero entero
  DICT = dict_();
  for key = fieldnames( R.INFO ).', key = key{1};
    if strcmp( key ,'series'), continue; end
    if strcmp( key ,'planes'), continue; end
    val = R.INFO.(key); R.INFO = rmfields( R.INFO , key );
    dcm = isDicom_( DICT , key );
    if dcm && isnumeric( val ) && ~isempty( val ) && all( isnan( val(:) ) ), continue; end   % un atributo DICOM todo NaN: sin valor
    humanReadable = ismember( key , ATTS_VISIBLES );

    try
    if ~dcm && ~startsWith( key , 'Private_' ) && ~plain_( val ) && ( ~( isnumeric( val ) || islogical( val ) ) || numel( val ) < 1e4 ) && ( ~( isstruct( val ) || iscell( val ) ) || bytes_( val ) < 1e4 )
      % MI106: lo que NO es un atributo DICOM (lo propio de quien escribe: los x* de DICOMstack,
      % resultados, tablas) y no volveria igual como numeros o como texto, en JSON con su clase y
      % su forma, que read_I3D devuelve identico: int64 sin pasar por double, columnas, matrices,
      % NaN e Inf, logical, single, textos con saltos de linea, cell, struct
      calli3d( 'add_info_json' , key , menc_( val ) , humanReadable , '' );
    elseif iscellstr( val ) && any( ~cellfun( 'isempty' , regexp( val , '[\x00-\x1F\x7F]' , 'once' ) ) ) && ~isempty( json_( val , key ) )   % MI105: con controles, JSON
      calli3d( 'add_info_json' , key , json_( val , key ) , humanReadable , '' );
    elseif iscellstr( val )
      calli3d( 'add_info_rows_text' , key , numel( val ) , clean( val(:) ) , repmat( {''} , numel( val ) , 1 ) , humanReadable );
    elseif ischar( val ) && ~isempty( regexp( val , '[\x00-\x1F\x7F]' , 'once' ) ) && ~isempty( json_( val , key ) )   % MI105: con controles, JSON (los escapa)
      calli3d( 'add_info_json' , key , json_( val , key ) , humanReadable , '' );
    elseif ischar( val )
      calli3d( 'add_info_text' , key , clean( val ) , humanReadable , '' );   % tal cual: sin strtrim (MI105)
    elseif ( isnumeric( val ) || islogical( val ) ) && isreal( val ) && ~isempty( val ) && isvector( val) && numel( val ) < 20   % NaN / Inf: 'nan' 'inf' (DF120)
      % enteros o reales SEGUN EL VR del atributo (2026-11-30, la auditoria MI122): IS, US, SS, UL,
      % SL... sin '.0' (SeriesNumber = 7); DS, FL, FD, y lo que no esta en el diccionario, con '.0'
      calli3d( numfun_( DICT , key , false ) , key , double( val(:).' ) , numel( val ) , humanReadable , '' );
    elseif ( isnumeric( val ) || islogical( val ) ) && numel( val ) >= 200 && startsWith( key , 'Private_' )   % los privados CSA de Siemens...: uneval, caro y sin utilidad como texto. A proposito, no cuenta
      omitted{end+1} = sprintf( 'info.%s: a private attribute of %d values, not written on purpose' , key , numel( val ) ); %#ok<AGROW>
      continue;
    elseif ( isnumeric( val ) || islogical( val ) ) && numel( val ) >= 1e4
      lost = warn_( lost , 'write_I3D:skipped' , 'info.%s: %d numbers, too many to write as text' , key , numel( val ) );
    elseif isnumeric( val ) || islogical( val )        % (un WindowCenter de 250 valores: antes, con >= 200, se omitia sin aviso; MI14)
      J = json_( val , key );
      if ~isempty( J ), calli3d( 'add_info_json' , key , J , humanReadable , '' );
      else,             calli3d( 'add_info_text' , key , uneval(val) , humanReadable , '' );
      end
    elseif ( isstruct( val ) || iscell( val ) ) && bytes_( val ) < 1e4   % una secuencia DICOM, un nombre de persona...: JSON de DICOM o uneval, si no es muy grande
      try
        J = json_( val , key );
        if ~isempty( J ), calli3d( 'add_info_json' , key , J , humanReadable , '' );                   % sin comillas (SPEC 7.1)
        else,             calli3d( 'add_info_text' , key , strtrim( clean( uneval( val ) ) ) , humanReadable , '' );
        end
      catch E, lost = warn_( lost , 'write_I3D:skipped' , 'info.%s: uneval of a %s failed: %s' , key , class( val ) , E.message );
      end
    else, lost = warn_( lost , 'write_I3D:skipped' , 'info.%s: a %s (%d bytes) is not written' , key , class( val ) , bytes_( val ) );
    end
    catch E
      lost = warn_( lost , 'write_I3D:skipped' , 'info.%s (a %s): not written: %s' , key , class( val ) , E.message );
    end
  end

  if isfield( R.INFO ,'planes' ) && isfield( R.INFO.planes ,'Filename' ), try   % sin nombres de fichero (un I3D, una R): no hay $DICOMDIR$
    fn = R.INFO.planes.Filename;
    fn = cellstr( fn );
    DICOMDIR = commonFolder_( fn );
    if ~isempty( DICOMDIR ), calli3d( 'set_variable' , 'DICOMDIR' , DICOMDIR ); end
    for f = 1:numel(fn)
      if     isempty( fn{f} ),     continue;                                % un plano sin DICOM: ''
      elseif isempty( DICOMDIR ),  fn{f} = dollar( fn{f} );                  % sin carpeta comun (otra unidad): la ruta tal cual
      else,                        fn{f} = [ '$DICOMDIR$' , dollar( fn{f}( numel( DICOMDIR )+1:end ) ) ];
      end
    end
    R.INFO.planes.Filename = fn;
  catch E, lost = warn_( lost , 'write_I3D:Filename' , 'info.planes.Filename: %s' , E.message );
  end; end

  for g = { 'series' , 'planes' }                          % no es un struct de 1x1: no hay campos que escribir (ZD102)
    if isfield( R.INFO , g{1} ) && ~( isstruct( R.INFO.( g{1} ) ) && isscalar( R.INFO.( g{1} ) ) )
      if ~isempty( R.INFO.( g{1} ) ), lost = warn_( lost , [ 'write_I3D:' g{1} ] , 'info.%s: a %s of %s, not a 1x1 struct, is not written' , g{1} , class( R.INFO.( g{1} ) ) , mat2str( size( R.INFO.( g{1} ) ) ) ); end
      R.INFO = rmfields( R.INFO , g{1} );
    end
  end

  if isfield( R.INFO ,'series' )
    Q = R.INFO.series;
    calli3d( 'add_comment' , ' Series (planes: k fastest, then t)' );
    if isfield( Q ,'SeriesNumber' ),      try, Q.SeriesNumber = seriesNumber_( Q.SeriesNumber );   % con huecos: 'nan' en los huecos (DF120, ronda 5)
      if isnumeric( Q.SeriesNumber ),     calli3d( numfun_( DICT , 'SeriesNumber' , true ) , 'series.SeriesNumber' , numel( Q.SeriesNumber      ) ,                double( Q.SeriesNumber )      , planeIdx_( Q , numel( Q.SeriesNumber      ) ) , 1 );   % IS: enteros (MI122)
      elseif ~isempty( Q.SeriesNumber ),  calli3d( 'add_info_rows_text' ,    'series.SeriesNumber'      , numel( Q.SeriesNumber      ) , clean( Q.SeriesNumber )      , planeIdx_( Q , numel( Q.SeriesNumber      ) ) , 1 );
      end;                                                                                  catch E, lost = warn_( lost , 'write_I3D:series' , 'info.series.SeriesNumber: %s'      , E.message ); end; end
    if isfield( Q ,'SeriesDescription' ), try, calli3d( 'add_info_rows_text' ,    'series.SeriesDescription' , numel( Q.SeriesDescription ) , clean( Q.SeriesDescription ) , planeIdx_( Q , numel( Q.SeriesDescription ) ) , 1 ); catch E, lost = warn_( lost , 'write_I3D:series' , 'info.series.SeriesDescription: %s' , E.message ); end; end
    if isfield( Q ,'SeriesInstanceUID' ), try, calli3d( 'add_info_rows_text' ,    'series.SeriesInstanceUID' , numel( Q.SeriesInstanceUID ) , clean( Q.SeriesInstanceUID ) , planeIdx_( Q , numel( Q.SeriesInstanceUID ) ) , 1 ); catch E, lost = warn_( lost , 'write_I3D:series' , 'info.series.SeriesInstanceUID: %s' , E.message ); end; end
    lost = others_( lost , Q , 'series' , { 'SeriesNumber' , 'SeriesDescription' , 'SeriesInstanceUID' } , szData(3:4) , DICT , calli3d );
    R.INFO = rmfields( R.INFO , 'series' );
  end
  if isfield( R.INFO ,'planes' )
    Q = R.INFO.planes;
    calli3d( 'add_comment' , ' Planes (planes: k fastest, then t)' );
    if isfield( Q ,'Filename' ),                   try, calli3d( 'add_info_rows_template' , 'planes.Filename'               , numel( Q.Filename                   ) ,                Q.Filename                     , planeIdx_( Q , numel( Q.Filename                   ) ) , 1 ); catch E, lost = warn_( lost , 'write_I3D:planes' , 'info.planes.Filename: %s'                   , E.message ); end; end   % ya con $DICOMDIR$ y sus $$
    if isfield( Q ,'MediaStorageSOPInstanceUID' ), try, calli3d( 'add_info_rows_text' , 'planes.MediaStorageSOPInstanceUID' , numel( Q.MediaStorageSOPInstanceUID ) , clean( Q.MediaStorageSOPInstanceUID ) , planeIdx_( Q , numel( Q.MediaStorageSOPInstanceUID ) ) , 1 ); catch E, lost = warn_( lost , 'write_I3D:planes' , 'info.planes.MediaStorageSOPInstanceUID: %s' , E.message ); end; end
    for rk = { 'RescaleSlope' , 'RescaleIntercept' }                   % por plano (MI115, MI125): numeros, 'nan' en los huecos (DF120)
      if isfield( Q , rk{1} ), try, v = seriesNumber_( Q.( rk{1} ) );
        if isnumeric( v ) && ~isempty( v ), calli3d( numfun_( DICT , rk{1} , true ) , [ 'planes.' rk{1} ] , numel( v ) , double( v ) , planeIdx_( Q , numel( v ) ) , 1 );   % DS: reales (MI122)
        elseif ~isempty( v ),               calli3d( 'add_info_rows_text' , [ 'planes.' rk{1} ] , numel( v ) , clean( v ) , planeIdx_( Q , numel( v ) ) , 1 );
        end;                                catch E, lost = warn_( lost , 'write_I3D:planes' , 'info.planes.%s: %s' , rk{1} , E.message ); end; end
    end
    if isfield( Q ,'RescaleType' ),                try, calli3d( 'add_info_rows_text' , 'planes.RescaleType' , numel( Q.RescaleType ) , clean( Q.RescaleType ) , planeIdx_( Q , numel( Q.RescaleType ) ) , 1 ); catch E, lost = warn_( lost , 'write_I3D:planes' , 'info.planes.RescaleType: %s' , E.message ); end; end
    if isfield( Q ,'TriggerTime' ),                try, Q.TriggerTime = seriesNumber_( Q.TriggerTime );   % con huecos (un plano sin TriggerTime): 'nan' en los huecos (DF120, ronda 5); todos huecos: no se escribe
      if isnumeric( Q.TriggerTime ),               calli3d( numfun_( DICT , 'TriggerTime' , true ) , 'planes.TriggerTime' , numel( Q.TriggerTime ) , double( Q.TriggerTime ) , planeIdx_( Q , numel( Q.TriggerTime ) ) , 1 );   % DS: reales (MI122)
      elseif ~isempty( Q.TriggerTime ),            calli3d( 'add_info_rows_text' ,    'planes.TriggerTime' , numel( Q.TriggerTime ) , clean( Q.TriggerTime ) , planeIdx_( Q , numel( Q.TriggerTime ) ) , 1 );
      end;                                         catch E, lost = warn_( lost , 'write_I3D:planes' , 'info.planes.TriggerTime: %s' , E.message ); end; end
    lost = others_( lost , Q , 'planes' , { 'Filename' , 'MediaStorageSOPInstanceUID' , 'RescaleSlope' , 'RescaleIntercept' , 'RescaleType' , 'TriggerTime' } , szData(3:4) , DICT , calli3d );
    R.INFO = rmfields( R.INFO , 'planes' );
  end

  if ~isa( fname , 'function_handle' ), calli3d( 'write' , fname ); end   % un miembro: lo escribe write_MI3D, con los demas
  lost = [ lost , LOG.values ];                           % los add_* que la DLL rechazo (chk_)
  clearvars('CLEAN');
end


function lost = others_( lost , Q , grp , known , szKT , DICT , calli3d )
%OTHERS_  los campos de Q (R.INFO.series o R.INFO.planes) que no son los conocidos (2026-12-28, ZD102).
% planeIdx no es un dato: lo pone read_I3D, y va en los comentarios de las filas. szKT: [nK nT]
  nP = prod( szKT );                                       % planos: un valor de cada en una lista
  for fld = setdiff( fieldnames( Q ).' , [ known , { 'planeIdx' } ] , 'stable' )
    try
      v = Q.( fld{1} );  k = [ grp '.' fld{1} ];
      if isstring( v ) && numel( v ) == nP && ~any( ismissing( v(:) ) ), v = cellstr( v ); end
      perPlane = numel( v ) == nP && ( isvector( v ) || isequal( size( v ) , szKT ) );
      if perPlane && iscellstr( v ) && all( cellfun( 'isempty' , regexp( v(:) , '[\x00-\x1F\x7F]' , 'once' ) ) )
        calli3d( 'add_info_rows_text' , k , nP , v(:) , planeIdx_( Q , nP ) , 1 );
      elseif perPlane && isa( v , 'double' ) && isreal( v )
        calli3d( numfun_( DICT , fld{1} , true ) , k , nP , full( v(:) ) , planeIdx_( Q , nP ) , 1 );
      elseif numel( v ) < 1e4 && ( ~( isstruct( v ) || iscell( v ) ) || bytes_( v ) < 1e4 )
        calli3d( 'add_info_json' , k , menc_( v ) , 1 , '' );
      else
        lost = warn_( lost , [ 'write_I3D:' grp ] , 'info.%s: a %s of %s (%d bytes) is not written' , k , class( v ) , mat2str( size( v ) ) , bytes_( v ) );
      end
    catch E, lost = warn_( lost , [ 'write_I3D:' grp ] , 'info.%s.%s: %s' , grp , fld{1} , E.message );
    end
  end
end


function lost = warn_( lost , id , varargin )
%WARN_  un info.* que no queda en el fichero: el aviso de siempre, y a LOST para quien los cuenta
  lost{end+1} = sprintf( varargin{:} );
  warning( id , '%s' , lost{end} );
end


function [ R , lost ] = toR_( S )
%TOR_  un DICOMstack (o un I3D que lleva el suyo en INFO.DICOMstack) -> una R como
% la de read_I3D: X Y Z T SpatialTransform data thumbnail INFO. En INFO, los
% atributos comunes ya en su forma de escribir (fila de numeros o texto),
% series.* y planes.* [nK nT], y planes.Filename con las rutas absolutas
  if isa( S ,'I3D') && isfield( S.INFO ,'DICOMstack')
    I = S;
    S = S.INFO.DICOMstack;
  elseif isa( S ,'DICOMstack') && numel( S ) == 1
    I = S.IMAGE;
  elseif isa( S ,'DICOMstack') && numel( S ) > 1
    error( 'write_I3D:input' , 'A single stack was expected.' );
  else
    error( 'write_I3D:input' , 'A single DICOMstack, an I3D or a struct like the one of read_I3D was expected.');
  end

  lost = {};
  R = struct();
  R.X = double( I.X(:) );
  R.Y = double( I.Y(:) );
  R.Z = double( I.Z(:) );
  R.T = double( I.T(:) );
  % T: el TriggerTime de cada instante (MI11, 2026-11-27). I3D pone 0:nT-1 (DICOMstack no le
  % pasa sus times); aqui, la mediana de los cortes de cada columna de S.times [nK nT], si
  % estan todos y crece. Con un solo instante, T se queda como estaba
  %   CON HUECOS (2026-11-27, LB10 / MI26): un corte sin alguna fase tiene NaN en esa celda de
  % S.times; la mediana es la de los cortes que SI la tienen (cada fase, en alguno)
  try
    tt = double( S.times );
    if size( I.data , 4 ) > 1 && isequal( size( tt ) , [ size( I.data , 3 ) , size( I.data , 4 ) ] ) && all( any( isfinite( tt ) , 1 ) )
      m = median( tt , 1 , 'omitnan' ).';
      if all( diff( m ) > 0 ), R.T = m; end
    end
  catch
  end
  R.SpatialTransform = double( I.SpatialTransform );
  R.data = I.data;
  if isfield( I.INFO , 'thumbnail' ), R.thumbnail = I.INFO.thumbnail; end
  
  % la info comun
  R.INFO = S.commonINFO;
  R.INFO = rmfields( R.INFO ,'Filename');   % Filename: una ruta absoluta (las rutas van en planes.Filename)
  % en un DICOMstack, NaN es "sin valor" (un x*Datenum sin fecha): fuera, como siempre. En una R
  % dada (MI106) un NaN es un NaN y se escribe
  for fn = fieldnames( R.INFO ).'
    v = R.INFO.( fn{1} );
    if isnumeric( v ) && ~isempty( v ) && all( isnan( v(:) ) ), R.INFO = rmfields( R.INFO , fn{1} ); end
  end
  R.INFO.PlaneName = S.PlaneName;
  f = fieldnames( R.INFO );
  w = fun( 'UID$'                   , f ); f = [ f( w) ; f(~w) ];
  w = fun( 'Date$|Time$|Datenum$'   , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^DeviceSerialNumber'    , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^ManufacturerModelName' , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^Manufacturer'          , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^InstitutionName'       , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^AcquisitionTime'       , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^AcquisitionDate'       , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^PixelSpacing'          , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^ImageType'             , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^ProtocolName'          , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^SequenceName'          , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^BodyPartExamined'      , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^xSeries.*'             , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^Series.*'              , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^xStudy.*'              , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^Study.*'               , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^xPatient.*'            , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^Patient.*'             , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^PlaneName'             , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^Modality'              , f ); f = [ f( w) ; f(~w) ];
  w = fun( '^Private_'              , f ); f = [ f(~w) ; f( w) ];
  R.INFO = orderfields( R.INFO , f );                % f tiene todos los campos (2026-12-28, ZD109: reorderstructure era de mTools)

  % las series involucradas
  [~,R.INFO.involvedSeries] = S.allInvolvedSeries;
  
  % plano a plano: la serie y el DICOM de cada uno
  try
    C = S.commonINFO;
    Suid  = repmat( {''} , size(S,3:4) );     % '' (no NaN ni []): un plano sin DICOM
    Sn    = zeros( size(S,3:4) );
    Sd    = repmat( {''} , size(S,3:4) );
    Iuid  = repmat( {''} , size(S,3:4) );
    Ifn   = repmat( {''} , size(S,3:4) );
    planeIdx = repmat( {''} , size(S,3:4) );
    for k = 1:size( S ,3)
      for f = 1:size( S ,4)
        planeIdx{k,f} = sprintf( 'data(:,:,%d,%d)' , k , f );
        
        Q = S.infos{k,f};  if ~isstruct( Q ), Q = struct(); end      % un plano sin DICOM: sin infos

        if     isfield( C , 'SeriesInstanceUID' ),  Suid{k,f} = C.SeriesInstanceUID;
        elseif isfield( Q , 'SeriesInstanceUID' ),  Suid{k,f} = Q.SeriesInstanceUID;
        end

        if     isfield( C , 'SeriesNumber' ),       Sn(k,f) = C.SeriesNumber;
        elseif isfield( Q , 'SeriesNumber' ),       Sn(k,f) = Q.SeriesNumber;
        end

        if     isfield( C , 'SeriesDescription' ),  Sd{k,f} = C.SeriesDescription;
        elseif isfield( Q , 'SeriesDescription' ),  Sd{k,f} = Q.SeriesDescription;
        end

        if     isfield( C , 'SOPInstanceUID' ),     Iuid{k,f} = C.SOPInstanceUID;
        elseif isfield( Q , 'MediaStorageSOPInstanceUID' ), Iuid{k,f} = Q.MediaStorageSOPInstanceUID;
        end

        Ifn{k,f} = char( S.ffiles{k,f} );         % la ruta absoluta; el escritor la pone relativa a $DICOMDIR$
      end
    end
    R.INFO.series = struct( 'SeriesNumber' , Sn , 'SeriesDescription' , {Sd} , 'SeriesInstanceUID' , {Suid} , 'planeIdx' , {planeIdx} );
    R.INFO.planes = struct( 'Filename' , {Ifn} , 'MediaStorageSOPInstanceUID' , {Iuid} , 'planeIdx' , {planeIdx} );
    tt = [];  try, tt = double( S.times ); end                                  %#ok<TRYNC>
    if isequal( size( tt ) , size( S , 3:4 ) ) && any( isfinite( tt(:) ) ), R.INFO.planes.TriggerTime = tt; end

    % EL RESCALE (2026-11-30, la auditoria MI115, MI125): data es el dato crudo, y el rescale
    % que se haya leido se guarda. Comun: en info.*; si cambia de plano a plano: planes.*; en un
    % Enhanced, del grupo funcional compartido o del de cada fotograma
    [ s0 , i0 , t0 ] = rescaleOf_( C , [] );
    sl = NaN( size(S,3:4) );  ic = sl;  ty = repmat( {''} , size(S,3:4) );
    for k = 1:size( S ,3)
      for f = 1:size( S ,4)
        Q = S.infos{k,f};  if ~isstruct( Q ), continue; end
        fr = [];  if isfield( Q , 'xFrame' ), fr = double( Q.xFrame ); end
        [ a , b , c ] = rescaleOf_( Q , fr );
        if isempty( a ), [ a , b , c ] = rescaleOf_( C , fr ); end
        if ~isempty( a ), sl(k,f) = a; end;  if ~isempty( b ), ic(k,f) = b; end;  if ~isempty( c ), ty{k,f} = c; end
      end
    end
    has = ~cellfun( 'isempty' , S.infos );
    uS = unique( sl( has & isfinite( sl ) ) );  uI = unique( ic( has & isfinite( ic ) ) );  uT = unique( ty( has & ~cellfun( 'isempty' , ty ) ) );
    whole = all( isfinite( sl( has ) ) ) && all( isfinite( ic( has ) ) );
    if ~isempty( uS ) && ~isempty( uI )
      if numel( uS ) == 1 && numel( uI ) == 1 && whole
        if ~isfield( R.INFO , 'RescaleSlope' ),     R.INFO.RescaleSlope = uS; end
        if ~isfield( R.INFO , 'RescaleIntercept' ), R.INFO.RescaleIntercept = uI; end
      else
        R.INFO = rmfields( R.INFO , 'RescaleSlope' );  R.INFO = rmfields( R.INFO , 'RescaleIntercept' );    % no es de la pila: por plano
        R.INFO.planes.RescaleSlope = sl;  R.INFO.planes.RescaleIntercept = ic;
      end
    elseif ~isempty( s0 ) && ~isfield( R.INFO , 'RescaleSlope' )
      R.INFO.RescaleSlope = s0;  R.INFO.RescaleIntercept = i0;
    end
    if numel( uT ) == 1 && ~isfield( R.INFO , 'RescaleType' ), R.INFO.RescaleType = uT{1};
    elseif numel( uT ) > 1, R.INFO = rmfields( R.INFO , 'RescaleType' );  R.INFO.planes.RescaleType = ty;
    elseif isempty( uT ) && ~isempty( t0 ) && ~isfield( R.INFO , 'RescaleType' ), R.INFO.RescaleType = t0;
    end

  catch LE
    lost = warn_( lost , 'write_I3D:planes' , 'info.series / info.planes not written: %s' , LE.message );
  end

end


function [ s , i , t ] = rescaleOf_( Q , fr )
%RESCALEOF_  RescaleSlope / RescaleIntercept / RescaleType de una cabecera: arriba, o en un
% Enhanced en PerFrameFunctionalGroupsSequence.Item_<fr> o SharedFunctionalGroupsSequence.Item_1,
% > PixelValueTransformationSequence.Item_1. [] lo que no este (MI115, MI125)
  s = [];  i = [];  t = '';
  if ~isstruct( Q ), return; end
  G = {};
  if isfield( Q , 'RescaleSlope' ) || isfield( Q , 'RescaleIntercept' ), G{end+1} = Q; end
  try, G{end+1} = Q.PerFrameFunctionalGroupsSequence.( sprintf( 'Item_%d' , fr ) ).PixelValueTransformationSequence.Item_1; end %#ok<TRYNC>
  try, G{end+1} = Q.SharedFunctionalGroupsSequence.Item_1.PixelValueTransformationSequence.Item_1; end %#ok<TRYNC>
  for g = G
    P = g{1};
    if isempty( s ) && isfield( P , 'RescaleSlope' ) && isnumeric( P.RescaleSlope ) && ~isempty( P.RescaleSlope ), s = double( P.RescaleSlope(1) ); end
    if isempty( i ) && isfield( P , 'RescaleIntercept' ) && isnumeric( P.RescaleIntercept ) && ~isempty( P.RescaleIntercept ), i = double( P.RescaleIntercept(1) ); end
    if isempty( t ) && isfield( P , 'RescaleType' ) && ischar( P.RescaleType ), t = strtrim( P.RescaleType ); end
  end
end


function c = planeIdx_( Q , n )
%PLANEIDX_  los comentarios de las n filas de series.* / planes.*: Q.planeIdx
% ('data(:,:,k,t)'); vacios si Q no lo trae (o no son n)
  if isfield( Q , 'planeIdx' ) && iscellstr( Q.planeIdx ) && numel( Q.planeIdx ) == n
    c = Q.planeIdx(:);
  else
    c = repmat( {''} , n , 1 );
  end
end


function v = seriesNumber_( v )
%SERIESNUMBER_  una lista NUMERICA por plano (series.SeriesNumber, planes.TriggerTime,
% planes.RescaleSlope / RescaleIntercept): numeros, y un plano sin valor (NaN) se escribe
% 'nan' (2026-12-02, ronda 5 de la auditoria DF120; antes la lista entera pasaba a texto con
% "" en los huecos). Todos huecos: {} (no se escribe). Un cell (read_I3D de un fichero de
% antes, con "" en los huecos) vuelve a numeros si cada fila es "" o un numero; si no, texto
  if iscell( v )
    if ~iscellstr( v ), return; end
    e = cellfun( 'isempty' , v );
    x = str2double( v );
    if any( isnan( x( ~e ) ) ) || all( e(:) ), return; end   % texto de verdad (o nada): tal cual
    v = x;  v( e ) = NaN;
  end
  v = double( v );
  if ~any( isfinite( v(:) ) ) && all( isnan( v(:) ) ), v = {}; end
end


function D = dict_()
%DICT_  el diccionario DICOM de dcmjsondict (nombre -> tag y VR), o [] si no se puede leer
  D = [];
  try, D = dcmjsondict(); catch, end
end


function tf = isDicom_( D , key )
%ISDICOM_  key es un atributo del diccionario DICOM (no un Private_*, ni un x* de DICOMstack...)
  tf = ~isempty( D ) && isKey( D.byName , key );
end


function f = numfun_( D , key , rows )
%NUMFUN_  la funcion de la DLL para los numeros de KEY (sin 'series.' / 'planes.'), por su VR
% (2026-11-30, la auditoria MI122): ENTEROS si todos los VR posibles lo son (IS, US, SS, UL, SL,
% SV, UV; 'US|SS' tambien), sin '.0'; si no (DS, FL, FD, OB..., o sin VR: un privado, un x* de
% DICOMstack), REALES, con '.0'. ROWS: las de filas (series.* / planes.*)
  int = false;
  if isDicom_( D , key )
    vr = strsplit( D.byName( key ).vr , '|' );
    int = all( ismember( vr , { 'IS' , 'US' , 'SS' , 'UL' , 'SL' , 'SV' , 'UV' } ) );
  end
  if rows, f = 'add_info_rows_numbers'; else, f = 'add_info_numbers'; end
  if int, f = strrep( f , 'numbers' , 'integers' ); end
end


function tf = plain_( v )
%PLAIN_  (MI106) un valor que vuelve IDENTICO escrito como numeros o como texto: una fila de 1 a
% 19 doubles reales (NaN e Inf incluidos desde 2026-12-01, DF120), un char fila sin caracteres de control, o un cellstr fila de 2 o
% mas textos no vacios sin caracteres de control
  ctl = @( s ) ~isempty( regexp( s , '[\x00-\x1F\x7F]' , 'once' ) );
  if isa( v , 'double' ) && isreal( v ) && ~issparse( v ) && isrow( v ) && numel( v ) < 20   % NaN, Inf: 'nan', 'inf' (DF120)
    tf = true;
  elseif ischar( v ) && isrow( v ) && ~ctl( v )
    tf = true;
  elseif iscellstr( v ) && isrow( v ) && numel( v ) >= 2 && all( cellfun( @( s ) ischar( s ) && isrow( s ) && ~ctl( s ) , v ) )
    tf = true;
  else
    tf = false;
  end
end


function J = menc_( v )
%MENC_  (2026-11-30, la auditoria MI106) un valor de MATLAB como JSON con su clase y su forma,
% que read_I3D (mdec_) devuelve IDENTICO:
%   {"matlab":"<clase>","size":[r,c,...],"value":...}
% numeros y logical: "value" un texto con los valores en orden columna separados por un blanco
% (%.17g los double, %.9g los single, los enteros tal cual, sin pasar por double; NaN, Inf, -Inf
% y -0 como tales), y un complejo ademas "imag"; char: "value" el texto en orden columna; string:
% un array de textos; cell: un array con cada elemento asi; struct: "fields" los nombres y "value"
% un array de objetos, uno por elemento. Otra clase (datetime, function_handle...): error
  sz = [ '[' strjoin( arrayfun( @( x ) sprintf( '%d' , x ) , size( v ) , 'un' , 0 ) , ',' ) ']' ];
  c = class( v );
  if isnumeric( v ) || islogical( v )
    if issparse( v ), v = full( v ); end
    if isreal( v )
      J = sprintf( '{"matlab":"%s","size":%s,"value":"%s"}' , c , sz , nums_( v ) );
    else
      J = sprintf( '{"matlab":"%s","size":%s,"complex":true,"value":"%s","imag":"%s"}' , c , sz , nums_( real( v ) ) , nums_( imag( v ) ) );
    end
  elseif ischar( v )
    J = sprintf( '{"matlab":"char","size":%s,"value":%s}' , sz , jstr_( v(:).' ) );
  elseif isstring( v )
    if any( ismissing( v(:) ) ), error( 'write_I3D:menc' , 'a string with <missing>' ); end
    s = cellfun( @jstr_ , cellstr( v(:) ) , 'un' , 0 );
    J = sprintf( '{"matlab":"string","size":%s,"value":[%s]}' , sz , strjoin( s , ',' ) );
  elseif iscell( v )
    s = cellfun( @menc_ , v(:).' , 'un' , 0 );
    J = sprintf( '{"matlab":"cell","size":%s,"value":[%s]}' , sz , strjoin( s , ',' ) );
  elseif isstruct( v )
    f = fieldnames( v ).';
    o = cell( 1 , numel( v ) );
    for e = 1:numel( v )
      o{e} = [ '{' strjoin( cellfun( @( n ) [ jstr_( n ) ':' menc_( v(e).( n ) ) ] , f , 'un' , 0 ) , ',' ) '}' ];
    end
    J = sprintf( '{"matlab":"struct","size":%s,"fields":[%s],"value":[%s]}' , sz , strjoin( cellfun( @jstr_ , f , 'un' , 0 ) , ',' ) , strjoin( o , ',' ) );
  else
    error( 'write_I3D:menc' , 'a %s cannot be written' , c );
  end
end

function s = nums_( v )
%NUMS_  los valores de v en orden columna, separados por un blanco, exactos
  v = v(:);
  if isempty( v ), s = ''; return; end
  if isa( v , 'double' ),     s = sprintf( '%.17g ' , v );
  elseif isa( v , 'single' ), s = sprintf( '%.9g ' , double( v ) );
  elseif islogical( v ),      s = sprintf( '%d ' , double( v ) );
  elseif isa( v , 'uint64' ), s = sprintf( '%u ' , v );       % sprintf con un entero de 64 bits: exacto
  else,                       s = sprintf( '%d ' , v );
  end
  s = s( 1:end-1 );
end

function s = jstr_( t )
%JSTR_  un texto como cadena JSON (jsonencode escapa comillas, barras y caracteres de control)
  s = jsonencode( char( t ) );
end


function b = bytes_( v )
%BYTES_  lo que ocupa v en memoria
  w = whos( 'v' );  b = w.bytes;
end


function J = json_( v , key )
%JSON_  para un valor que antes iba siempre por uneval: su JSON de DICOM (PS3.18 F,
% dcmjsonencode) si dcmjsondecode lo devuelve IDENTICO bit a bit (isidentical:
% clase, tamano y valor); si no, '' y va por uneval como siempre. El JSON se
% escribe SIN comillas, info.KEY = {"vr":...} (i3d_add_info_json, SPEC 7.1), y
% read_I3D lo decodifica (Ernesto, 2026-11-14)
  J = '';
  try
    t = dcmjsonencode( v , key );
    if isidentical( dcmjsondecode( t ) , v ), J = t; end
  catch
  end
end


function d = commonFolder_( files )
%COMMONFOLDER_  la carpeta comun de todos los ficheros (sin el separador final)
  files = files( ~cellfun( 'isempty' , files ) );
  if isempty( files ), d = ''; return; end
  M = char( files(:) );
  n = find( any( M ~= M(1,:) , 1 ) , 1 ) - 1;               % lo comun, caracter a caracter
  if isempty( n ), n = size( M , 2 ); end
  d = fileparts( M( 1 , 1:n ) );
end


function loadI3Dlibrary()
  % loadI3Dlibrary  i3d.dll de esta carpeta, una vez (lo mismo en read_I3D)
  if libisloaded( 'i3d' ), return; end
  if ~strcmpi( feature( 'DefaultCharacterSet' ) , 'UTF-8' )
    error( 'write_I3D:charset' , 'MATLAB passes strings to the DLL in %s, and it takes UTF-8: set feature(''DefaultCharacterSet'',''UTF-8'').' , feature( 'DefaultCharacterSet' ) );
  end
  old = cd( fileparts( mfilename( 'fullpath' ) ) );  C = onCleanup( @() cd( old ) );
  loadlibrary( 'i3d.dll' , @i3d_proto , 'alias' , 'i3d' );
end


function chk_( rc , w , api , LOG )
%CHK_  lo que devuelve una funcion de i3d.dll: 0 bien; si no, su mensaje. Un info.* que
% no se puede escribir es un aviso (el fichero sale sin el), y queda en LOG (un
% containers.Map: es un handle) para el LOST de write_I3D; lo demas, un error
  if rc == 0, return; end
  msg = calllib( 'i3d' , 'i3d_wlast_error' , w );
  if strncmp( api , 'add_' , 4 )
    LOG( LOG.Count + 1 ) = sprintf( 'i3d_%s: %s' , api , msg );
    warning( 'write_I3D:skipped' , 'i3d_%s: %s' , api , msg );
  else
    error( [ 'write_I3D:' calllib( 'i3d' , 'i3d_wlast_error_id' , w ) ] , 'i3d_%s: %s' , api , msg );
  end
end


function L = tidyColumns( L , varargin )
%TIDYCOLUMNS  Tidy a column-aligned listing: squeeze the blank columns, and ditto
% the fields that repeat the line above.
%
%   T = tidyColumns( L )                  L: a cell of lines, or a char matrix
%   T = tidyColumns( L , 'Ditto' , c )    the ditto character (default char(183),
%                                         the middle dot '·')
%   T = tidyColumns( L , 'Gap' , n )      the widest separation kept (default 2)
%   T = tidyColumns( L , 'Prefix' , m )   the common start and end of a field that
%                                         changes: 'delimiter' (default) cut at a
%                                         separator, 'char' all of it, 'none'
%                                         left alone
%   T = tidyColumns( L , 'Keep' , s )     the characters that are never dittoed
%                                         (default '.:"()-'; the blank, always), so
%                                         a dittoed UID, date or time keeps its
%                                         shape
%   T = tidyColumns( L , 'Ref' , r )      what a line is compared with:
%                                         'previous' (default) the line above,
%                                         like a ditto mark; 'first' the first
%                                         line, the same for all
%
% 1. A run of columns that are blank on EVERY line is cut down to 'Gap' columns
%    (a shorter run, like the blank between two words, stays as it is); the
%    leading run goes, and every line loses its trailing blanks.
% 2. The FIELDS are then the stretches between those blank columns. Each line is
%    compared, field by field, with the line above ('Ref'): a field that is the
%    same is dittoed -- each of its characters becomes the ditto character,
%    except those of 'Keep' -- so the eye goes to what changes, and a dot means
%    "as above". With 'Ref','first' every line is compared with the first, and a
%    field is dittoed only where it is the same on ALL lines, so a column is
%    dittoed alike on every line. A field that changes gets the same on its
%    COMMON START and its COMMON END: a UID 1.2.276.0.723.1104.1449135919 over
%    1.2.276.0.723.1104.1449135917 shows ·.·.···.·.···.····.1449135917, and 15.SA
%    under 14.SA shows 15.··. By default the start is cut back to its last
%    separator ('.', ':', '-'...) and the end begins after its first one, which
%    stays visible: 14 over 15, or 12:08 over 12:10, are not split in the middle
%    of a number ('Prefix').
%
%   T = tidyColumns( { '  14.SA cine rest     2008-04-11 12:08:56   1.2.3.45   (14 files)'
%                      '  15.SA cine rest     2008-04-11 12:09:02   1.2.3.47   (14 files)' } )
%     '14.SA cine rest  2008-04-11 12:08:56  1.2.3.45  (14 files)'
%     '15.·· ···· ····  ····-··-·· ··:09:02  ·.·.·.47  (·· ·····)'
%
% When the hour goes from 12 to 13 halfway down, 'previous' shows it where it
% changes; 'first' shows it on every line, since 1 is all the lines share:
%
%   'previous'                     'first'
%     '14.SA 12:58:56'               '14.SA 12:58:56'
%     '15.·· ··:59:02'               '15.·· 12:59:02'
%     '16.·· 13:01:31'               '16.·· 13:01:31'
%     '17.·· ··:02:10'               '17.·· 13:02:10'
%
% A field is cut ONLY at a column that is blank on every line: '14.SA' is one
% field, and its common end is what goes.
%
% T is of the type of L: a cell column (each line without trailing blanks) or a
% char matrix.
%
% ERROR IDENTIFIERS
%   tidyColumns:input   L is not a cell of char rows nor a char matrix
%   tidyColumns:ditto   'Ditto' is not a single character
%   tidyColumns:gap     'Gap' is not a positive integer
%   tidyColumns:prefix  'Prefix' is not 'delimiter', 'char' or 'none'
%   tidyColumns:keep    'Keep' is not char
%   tidyColumns:ref     'Ref' is not 'previous' or 'first'
%
% See also deblank, strjust

  DITTO = char( 183 );
  GAP   = 3;
  if ~isempty( varargin ), [ varargin , ~ , DITTO ] = parseargs( varargin , 'Ditto' , '$DEFS$' , DITTO ); end
  if ~isempty( varargin ), [ varargin , ~ , GAP   ] = parseargs( varargin , 'Gap'   , '$DEFS$' , GAP   ); end
  KEEP = '.:"()-''';
  if ~isempty( varargin ), [ varargin , ~ , KEEP ] = parseargs( varargin , 'Keep' , '$DEFS$' , KEEP ); end
  PREFIX = 'delimiter';
  if ~isempty( varargin ), [ varargin , ~ , PREFIX ] = parseargs( varargin , 'Prefix' , '$DEFS$' , PREFIX ); end
  if ~ischar( PREFIX ) || ~any( strcmp( PREFIX , { 'delimiter' , 'char' , 'none' } ) )
    error( 'tidyColumns:prefix' , 'Prefix must be ''delimiter'', ''char'' or ''none''.' );
  end
  REF = 'previous';
  if ~isempty( varargin ), [ varargin , ~ , REF ] = parseargs( varargin , 'Ref' , '$DEFS$' , REF ); end
  if ~ischar( REF ) || ~any( strcmp( REF , { 'previous' , 'first' } ) )
    error( 'tidyColumns:ref' , 'Ref must be ''previous'' or ''first''.' );
  end
  if ~isempty( varargin ), error( 'tidyColumns:input' , 'unrecognised arguments.' ); end
  if ~ischar( DITTO ) || ~isscalar( DITTO ), error( 'tidyColumns:ditto' , 'Ditto must be a single character.' ); end
  if ~ischar( KEEP ), error( 'tidyColumns:keep' , 'Keep must be a char row of characters.' ); end
  KEEP = [ KEEP(:).' , ' ' ];                            % el blanco, siempre
  if ~isnumeric( GAP ) || ~isscalar( GAP ) || GAP < 1 || GAP ~= round( GAP ), error( 'tidyColumns:gap' , 'Gap must be a positive integer.' ); end

  isCell = iscell( L );
  if isCell
    if ~all( cellfun( @(s) ischar( s ) && size( s , 1 ) <= 1 , L(:) ) )
      error( 'tidyColumns:input' , 'L must be a cell of char rows or a char matrix.' );
    end
    shape = size( L );
    M = char( L(:) );                    % char() pads with blanks; {} gives ''
  elseif ischar( L )
    M = L;
  else
    error( 'tidyColumns:input' , 'L must be a cell of char rows or a char matrix.' );
  end
  if isempty( M ), return; end

  % 1. un tramo de columnas en blanco en TODAS las lineas -> GAP (o las que tenga,
  % si son menos: el blanco entre palabras se queda); fuera el inicial
  blank = all( M == ' ' , 1 );
  ix    = 1:numel( blank );
  run   = blank .* ( ix - cummax( ~blank .* ix ) );       % el puesto de cada blanco en su tramo
  keep  = ~blank | ( run >= 1 & run <= GAP );
  keep( 1:find( ~blank , 1 ) - 1 ) = false;
  M = M( : , keep );

  % 2. los campos: los tramos entre columnas en blanco
  if size( M , 1 ) > 1
    blank = all( M == ' ' , 1 );
    d = diff( [ true , blank , true ] );
    a = find( d == -1 );  b = find( d == 1 ) - 1;
    M0 = M;                              % 'previous' compara con la de arriba SIN puntos
    for f = 1:numel( a )
      c = a(f):b(f);
      if strcmp( REF , 'first' )         % lo mismo en todas: lo comun a TODAS con la primera
        w = c( dittoed_( M0( 2:end , c ) ~= M0( 1 , c ) , M0( 1 , c ) , PREFIX ) );
        if ~isempty( w ), M( 2:end , w ) = ditto_( M( 2:end , w ) , KEEP , DITTO ); end
      else                               % cada linea con la de arriba, como un idem
        for i = 2:size( M , 1 )
          w = c( dittoed_( M0( i , c ) ~= M0( i-1 , c ) , M0( i-1 , c ) , PREFIX ) );
          if ~isempty( w ), M( i , w ) = ditto_( M( i , w ) , KEEP , DITTO ); end
        end
      end
    end
  end

  if isCell
    L = reshape( deblank( cellstr( M ) ) , shape );
  else
    L = M;
  end
end

function w = dittoed_( D , R , PREFIX )
% las posiciones del campo que se tapan: D, que columnas cambian (una fila por
% linea comparada); R, la linea de referencia, donde se buscan los separadores
  n = numel( R );
  p = find( any( D , 1 ) , 1 ) - 1;                       % lo comun al principio
  if isempty( p ), w = 1:n; return; end                   % el campo entero
  if strcmp( PREFIX , 'none' ), w = []; return; end
  if strcmp( PREFIX , 'delimiter' )
    p = find( ~isstrprop( R(1:p) , 'alphanum' ) , 1 , 'last' );     % hasta un separador
    if isempty( p ), p = 0; end
  end
  % y lo comun al FINAL (14.SA sobre 15.SA: el SA), que empieza despues de un
  % separador, que queda a la vista
  e = n - find( any( D , 1 ) , 1 , 'last' );
  if strcmp( PREFIX , 'delimiter' ) && e > 0
    k = find( ~isstrprop( R(end-e+1:end) , 'alphanum' ) , 1 );
    if isempty( k ), e = 0; else, e = e - k; end
  end
  w = [ 1:p , n-e+1:n ];
end

function S = ditto_( S , KEEP , DITTO )
  S( ~ismember( S , KEEP ) ) = DITTO;
end
