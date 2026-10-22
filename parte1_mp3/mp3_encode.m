function mp3_encode(wavIn, mp3Out, bitrate)
% MP3_ENCODE Codificador MPEG-1 Layer III completo (CBR, Mono, 44.1 kHz)
%
%   mp3_encode(wavIn, mp3Out, bitrate)
%
%   wavIn:   Ruta al archivo WAV PCM de 16 bits de entrada
%   mp3Out:  Ruta al archivo MP3 de salida
%   bitrate: Tasa en kbit/s (64, 96, 128 o 192)

if nargin < 3 || isempty(bitrate)
    bitrate = 128;
end

% 1. Lectura y normalizacion
[x, fs] = audioread(wavIn);
x = x(:, 1); % Canal mono

% 2. Configuracion e inicializacion de estados
cfg = mp3_config(fs, bitrate); % tablas normativas, tamanos, sfb
st  = mp3_state_init(cfg);     % memorias: FIFO 512, MDCT previo, reserva

nFr = floor((numel(x) - cfg.delay) / 1152);
if nFr < 1
    nFr = 1;
end

fid = fopen(mp3Out, 'w');
if fid == -1
    error('No se pudo abrir el archivo de salida para escritura: %s', mp3Out);
end

fprintf('Codificando "%s" -> "%s" (%d kbit/s, %d tramas)...\n', wavIn, mp3Out, bitrate, nFr);

for fr = 1:nFr
    pcm = get_frame(x, fr, cfg); % 1152 muestras + adelanto
    gi_cells = cell(2, 1);
    for gr = 1:2
        [S, st] = polyphase_analysis(pcm, gr, st, cfg);   % Problema 1
        [psy, st] = psymodel2(pcm, gr, st, cfg);          % Problema 2
        [xr, st] = hybrid_mdct(S, psy.blockType, st, cfg); % Problema 3
        xr = alias_reduction(xr, psy.blockType);          % Problema 3
        [gi_gr, st] = outer_loop(xr, psy.xmin, st, cfg);  % Problema 4
        gi_gr.blockType = psy.blockType;
        gi_cells{gr} = gi_gr;
    end
    gi_arr = [gi_cells{1}, gi_cells{2}];
    [bits, st] = format_frame(gi_arr, st, cfg);           % Problema 5
    fwrite(fid, pack_bits_msb(bits), 'uint8');            % empaquetado MSB primero
end

fclose(fid);
fprintf('Codificacion finalizada exitosamente.\n');

end
