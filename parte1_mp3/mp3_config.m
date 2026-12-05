function cfg = mp3_config(fs, bitrate)
% MP3_CONFIG Configura parametros normativos ISO/IEC 11172-3 para MPEG-1 Layer III
%
%   cfg = mp3_config(fs, bitrate)
%
%   fs: Frecuencia de muestreo (tipicamente 44100 Hz)
%   bitrate: Tasa en kbit/s (64, 96, 128, 192)

if nargin < 1 || isempty(fs)
    fs = 44100;
end
if nargin < 2 || isempty(bitrate)
    bitrate = 128;
end

cfg.fs = fs;
cfg.bitrate = bitrate;
cfg.delay = 480; % Retardo nominal del banco de filtros polifasico
cfg.samples_per_frame = 1152;
cfg.samples_per_granule = 576;
cfg.subbands = 32;

% Cargar tablas normativas ISO 11172-3
this_dir = fileparts(mfilename('fullpath'));
mat_path = fullfile(this_dir, 'tables', 'tables_iso11172_3.mat');
if exist(mat_path, 'file')
    t = load(mat_path);
    fn = fieldnames(t);
    for f_idx = 1:length(fn)
        cfg.(fn{f_idx}) = t.(fn{f_idx});
    end
    cfg.C = cfg.C(:);
    cfg.D = cfg.D(:);
    cfg.c_alias = cfg.c_alias(:);
    cfg.ca = cfg.ca(:);
    cfg.cs = cfg.cs(:);
    cfg.sfb_long = cfg.sfb_long_441(:);
    cfg.sfb_short = cfg.sfb_short_441(:);
else
    error('No se encontro el archivo de tablas normativas: %s', mat_path);
end

% Ventana Hann normalizada para FFT de 1024 y 256 puntos
n1024 = (0:1023)';
cfg.hann_1024 = sqrt(8/3) * 0.5 * (1 - cos(2 * pi * n1024 / 1024));

n256 = (0:255)';
cfg.hann_256 = sqrt(8/3) * 0.5 * (1 - cos(2 * pi * n256 / 256));

% Matriz de modulacion de analisis M (32 x 64)
% M[m][k] = cos((2m + 1)(k - 16) * pi / 64), m = 0..31, k = 0..63
m = (0:31)';
k = 0:63;
cfg.M = cos((2*m + 1) * (k - 16) * pi / 64);

% Matriz de modulacion de sintesis N (64 x 32)
% N[i][m] = cos((16 + i)(2m + 1) * pi / 64), i = 0..63, m = 0..31
i = (0:63)';
m = 0:31;
cfg.N = cos((16 + i) * (2*m + 1) * pi / 64);

% Prototipo paso-bajo h[n] a partir de C[n] con alternancia de signo
% h[n] = (-1)^floor(n/64) * C[n], n = 0..511
n_idx = (0:511)';
cfg.h = ((-1).^floor(n_idx / 64)) .* cfg.C;

% Bandas de factores de escala (sfb)
cfg.num_sfb_long = length(cfg.sfb_long) - 1;
cfg.num_sfb_short = length(cfg.sfb_short) - 1;

% Tablas normativas adicionales ISO/IEC 11172-3
cfg.pretab = [zeros(11,1); ones(4,1); 2*ones(2,1); 3*ones(3,1); 2; 0];
cfg.slen1_tab = [0 0 0 0 3 1 1 1 2 2 2 3 3 3 4 4];
cfg.slen2_tab = [0 1 2 3 0 1 2 3 1 2 3 1 2 3 2 3];
cfg.use_crc = false; % CRC-16 opcional (protection_bit = 0 cuando true)

end
