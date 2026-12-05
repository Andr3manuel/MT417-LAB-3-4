function local_rec = mp3_encode(wavIn, mp3Out, bitrate, opts)
% MP3_ENCODE Codificador MPEG-1 Layer III completo (CBR, Mono, 44.1 kHz)
%
%   local_rec = mp3_encode(wavIn, mp3Out, bitrate, opts)
%
%   wavIn:   Ruta al archivo WAV PCM de 16 bits de entrada
%   mp3Out:  Ruta al archivo MP3 de salida
%   bitrate: Tasa en kbit/s (64, 96, 128 o 192)
%   opts:    (Opcional) Estructura con campos:
%              .force_block_type ([] o 0 para forzar bloques largos)
%              .use_crc (false por defecto, true para CRC-16)
%              .return_local_rec (false por defecto)
%              .quiet (false por defecto)

if nargin < 3 || isempty(bitrate)
    bitrate = 128;
end
if nargin < 4 || isempty(opts)
    opts = struct();
end

force_bt = [];
if isfield(opts, 'force_block_type'), force_bt = opts.force_block_type; end
use_crc = false;
if isfield(opts, 'use_crc'), use_crc = logical(opts.use_crc); end
want_local = (nargout >= 1) || (isfield(opts, 'return_local_rec') && opts.return_local_rec);
quiet = isfield(opts, 'quiet') && opts.quiet;

% 1. Lectura y normalizacion
[x, fs] = audioread(wavIn);
x = x(:, 1);

% 2. Configuracion e inicializacion de estados
cfg = mp3_config(fs, bitrate);
cfg.use_crc = use_crc;
st = mp3_state_init(cfg);

if want_local
    st_loc = mp3_state_init(cfg);
    local_frames = {};
end

nFr = floor((numel(x) - cfg.delay) / 1152);
if nFr < 1
    nFr = 1;
end

if ~quiet
    fprintf('Codificando "%s" -> "%s" (%d kbit/s, %d tramas)...\n', wavIn, mp3Out, bitrate, nFr);
end

for fr = 1:nFr
    pcm = get_frame(x, fr, cfg);
    gi_cells = cell(2, 1);
    if want_local
        loc_pcm = zeros(1152, 1);
    end
    for gr = 1:2
        [S, st] = polyphase_analysis(pcm, gr, st, cfg);
        [psy, st] = psymodel2(pcm, gr, st, cfg);
        bt = psy.blockType;
        if ~isempty(force_bt)
            bt = force_bt;
        end
        st.cur_pe = psy.PE;
        [xr, st] = hybrid_mdct(S, bt, st, cfg);
        xr = alias_reduction(xr, bt);
        if bt == 2
            xmin_gr = psy.xmin_short;
        else
            xmin_gr = psy.xmin;
        end
        [gi_gr, st] = outer_loop(xr, xmin_gr, st, cfg, bt, psy.PE);
        gi_cells{gr} = gi_gr;

        if want_local
            xr_l = alias_reconstruction(gi_gr.xr_rec, bt);
            [S_l, st_loc] = hybrid_imdct(xr_l, bt, st_loc, cfg);
            [pcm_l, st_loc] = polyphase_synthesis(S_l, st_loc, cfg);
            loc_pcm((gr - 1)*576 + (1:576)) = pcm_l;
        end
    end
    gi_arr = [gi_cells{1}, gi_cells{2}];
    [~, st] = format_frame(gi_arr, st, cfg);
    if want_local
        local_frames{fr} = loc_pcm; %#ok<AGROW>
    end
end

fid = fopen(mp3Out, 'w');
if fid == -1
    error('No se pudo abrir el archivo de salida para escritura: %s', mp3Out);
end
all_bytes = vertcat(st.frames{:});
fwrite(fid, all_bytes, 'uint8');
fclose(fid);

if ~quiet
    fprintf('Codificacion finalizada exitosamente.\n');
end

if want_local
    local_rec = cell2mat(local_frames.');
    if max(abs(local_rec)) > 10.0
        local_rec = local_rec / 32768.0;
    end
    local_rec = max(-1.0, min(1.0, local_rec));
else
    local_rec = [];
end

end
