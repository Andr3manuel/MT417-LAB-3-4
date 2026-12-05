function [psy, st] = psymodel2(pcm, gr, st, cfg)
% PSYMODEL2 Modelo Psicoacustico II de la norma ISO/IEC 11172-3 (MPEG-1 Layer III)
%
%   [psy, st] = psymodel2(pcm, gr, st, cfg)
%
%   Entrada:
%     pcm: Trama de 1152 muestras PCM
%     gr:  Indice de granulo (1 o 2)
%     st:  Estructura de estados psicoacusticos
%     cfg: Estructura de configuracion y tablas normativas
%
%   Salida:
%     psy: Estructura con:
%          .blockType: Tipo de bloque (0: Normal, 1: Start, 2: Short, 3: Stop)
%          .SMR:       Relacion senal a mascara por banda de factor de escala [num_sfb x 1]
%          .xmin:      Umbral de distorsion admisible por sfb [num_sfb x 1]
%          .PE:        Entropia perceptual calculada
%          .tb:        Indice de tonalidad por particion [63 x 1]
%          .thr:       Umbral de enmascaramiento por particion [63 x 1]
%          .eb:        Energia por particion [63 x 1]
%          .cb:        Impredictibilidad ponderada por particion [63 x 1]
%          .c:         Medida de impredictibilidad por linea FFT larga [513 x 1]
%          .c_short:   Impredictibilidad por linea FFT corta (256 pts) [129 x 3]
%          .xmin_short:Umbral de distorsion admisible sfb corto [13 x 3]
%          .SMR_short: SMR por banda sfb corta [13 x 3]
%     st:  Estructura de estados actualizada

% 1. Extraer muestras correspondientes al granulo (576 muestras)
if gr == 1
    gr_pcm = pcm(1:576);
else
    gr_pcm = pcm(577:1152);
end

% Escalar a rango de 16 bits (ISO 11172-3 opera con muestras enteras de 16 bits)
if max(abs(gr_pcm)) <= 1.5
    gr_pcm = gr_pcm * 32768;
end

% 2. Actualizar buffer circular de PCM de 1024 muestras (centrado)
st.pcm_buf(1:448) = st.pcm_buf(577:1024);
st.pcm_buf(449:1024) = gr_pcm;

% 3. Enventanado Hann y Transformada Rapida de Fourier (FFT de 1024 puntos)
x_win = st.pcm_buf .* cfg.hann_1024;
X = fft(x_win, 1024);
X_half = X(1:513); % Lineas espectrales de 0 a fs/2 (0 a 512)

r = abs(X_half);
phi = angle(X_half);
energy = r.^2;

% 4. Medida de impredictibilidad polar de Johnston / ISO
% Predictor lineal: r_hat = 2*r_{t-1} - r_{t-2}, phi_hat = 2*phi_{t-1} - phi_{t-2}
r_hat = 2 * st.psy_r_prev1 - st.psy_r_prev2;
phi_hat = 2 * st.psy_phi_prev1 - st.psy_phi_prev2;

dx = r .* cos(phi) - r_hat .* cos(phi_hat);
dy = r .* sin(phi) - r_hat .* sin(phi_hat);
den = r + abs(r_hat);

c = sqrt(dx.^2 + dy.^2) ./ (den + 1e-12);
c(den < 1e-12) = 0;

% Norma Layer III: por encima de ~6 kHz (linea 140 para fs=44.1 kHz),
% la coherencia de fase temporal decae rapidamente y la norma fija c = 0.4
c(141:end) = 0.4;

% Actualizar memorias para el siguiente granulo
st.psy_r_prev2 = st.psy_r_prev1;
st.psy_r_prev1 = r;
st.psy_phi_prev2 = st.psy_phi_prev1;
st.psy_phi_prev1 = phi;

% 4b. FFT de bloque corto (256 puntos, 3 sub-bloques con paso de 192 muestras)
% Ventanas dentro de st.pcm_buf (1024 muestras): [385:640], [577:832], [769:1024]
part_s = cfg.psy_part_short;
num_part_s = size(part_s, 1);
f_fft_s = (0:128)' * (cfg.fs / 256);
% En Layer III, las lineas superiores (~f >= 6 kHz, bin >= 36 en 256 pts) fijan c = 0.4
cut_short = find(f_fft_s >= 6000, 1);
if isempty(cut_short), cut_short = 36; end

c_short = zeros(129, 3);
thr_short = zeros(num_part_s, 3);
eb_short = zeros(num_part_s, 3);
tb_short = zeros(num_part_s, 3);

if ~isfield(st, 'psy_r_short_prev1')
    st.psy_r_short_prev1 = zeros(129, 1);
    st.psy_r_short_prev2 = zeros(129, 1);
    st.psy_phi_short_prev1 = zeros(129, 1);
    st.psy_phi_short_prev2 = zeros(129, 1);
    st.psy_thr_short_prev = zeros(num_part_s, 1);
end

short_starts = [385, 577, 769];
for sb = 1:3
    seg_s = st.pcm_buf(short_starts(sb) : short_starts(sb) + 255) .* cfg.hann_256;
    Xs = fft(seg_s, 256);
    Xs_half = Xs(1:129);
    rs = abs(Xs_half);
    phis = angle(Xs_half);
    en_s = rs.^2;

    rs_hat = 2 * st.psy_r_short_prev1 - st.psy_r_short_prev2;
    phis_hat = 2 * st.psy_phi_short_prev1 - st.psy_phi_short_prev2;
    dxs = rs .* cos(phis) - rs_hat .* cos(phis_hat);
    dys = rs .* sin(phis) - rs_hat .* sin(phis_hat);
    dens = rs + abs(rs_hat);
    cs_vec = sqrt(dxs.^2 + dys.^2) ./ (dens + 1e-12);
    cs_vec(dens < 1e-12) = 0;
    cs_vec(cut_short:end) = 0.4; % Rango superior Layer III (f >= 6 kHz)
    c_short(:, sb) = cs_vec;

    st.psy_r_short_prev2 = st.psy_r_short_prev1;
    st.psy_r_short_prev1 = rs;
    st.psy_phi_short_prev2 = st.psy_phi_short_prev1;
    st.psy_phi_short_prev1 = phis;

    eb_sb = zeros(num_part_s, 1);
    cb_sb = zeros(num_part_s, 1);
    li = 1;
    for b = 1:num_part_s
        nl = part_s(b, 2);
        idx_l = li : min(129, li + nl - 1);
        eb_sb(b) = sum(en_s(idx_l));
        cb_sb(b) = sum(cs_vec(idx_l) .* en_s(idx_l));
        li = li + nl;
    end
    ecb_s = cfg.s3_s * eb_sb;
    ctb_s = cfg.s3_s * cb_sb;
    ratio_s = ctb_s ./ (ecb_s + 1e-12);
    tb_sb = max(0, min(1, -0.299 - 0.43 * log(max(ratio_s, 1e-12))));
    SNRb_s = max(part_s(:, 3), 29 * tb_sb + 6 * (1 - tb_sb));
    thr_sb = (ecb_s ./ max(part_s(:, 5), 1e-12)) .* (10.^(-SNRb_s / 10));
    if st.psy_thr_short_prev(1) > 0
        thr_sb = max(part_s(:, 4), min(thr_sb, st.psy_thr_short_prev));
    else
        thr_sb = max(part_s(:, 4), thr_sb);
    end
    st.psy_thr_short_prev = thr_sb;

    thr_short(:, sb) = thr_sb;
    eb_short(:, sb) = eb_sb;
    tb_short(:, sb) = tb_sb;
end

% 5. Agrupamiento por particiones de ~1/3 de banda critica (63 particiones a 44.1 kHz)
part = cfg.psy_part_long; % Matriz de 63 filas: [No, nlines, minval, qthr, norm, bval]
num_part = size(part, 1);
eb = zeros(num_part, 1);
cb = zeros(num_part, 1);

line_idx = 1;
for b = 1:num_part
    n_lines = part(b, 2);
    lines_b = line_idx : (line_idx + n_lines - 1);
    eb(b) = sum(energy(lines_b));
    cb(b) = sum(c(lines_b) .* energy(lines_b));
    line_idx = line_idx + n_lines;
end

% 6. Convolucion con la funcion de dispersion (spreading function matrix)
ecb = cfg.s3_l * eb;
ctb = cfg.s3_l * cb;

% 7. Indice de tonalidad tb
% tb = -0.299 - 0.43 * ln(ctb / ecb), acotado a [0, 1]
ratio_c = ctb ./ (ecb + 1e-12);
tb = -0.299 - 0.43 * log(max(ratio_c, 1e-12));
tb = max(0, min(1, tb));

% 8. Relacion senal a mascara exigida (SNRb)
% SNRb = max(minval_b, 29*tb + 6*(1 - tb)) [dB]
minval_b = part(:, 3);
SNRb = max(minval_b, 29 * tb + 6 * (1 - tb));

% 9. Umbral de enmascaramiento por particion
norm_b = part(:, 5);
qthr_b = part(:, 4);
thr_b = (ecb ./ max(norm_b, 1e-12)) .* (10.^(-SNRb / 10));

% Pre-enmascaramiento temporal y umbral absoluto de audicion Tq
if st.psy_thr_prev1(1) > 0 && st.psy_thr_prev2(1) > 0
    thr_b = max(qthr_b, min(thr_b, min(st.psy_thr_prev1, st.psy_thr_prev2)));
else
    thr_b = max(qthr_b, thr_b);
end
st.psy_thr_prev2 = st.psy_thr_prev1;
st.psy_thr_prev1 = thr_b;

% 10. Entropia Perceptual (PE)
% PE = - sum_b nb * min(0, ln((thrb + 1)/(eb + 1)))
nlines_b = part(:, 2);
tp = min(0, log((thr_b + 1) ./ (eb + 1)));
PE = -sum(nlines_b .* tp);

% 11. Maquina de estados de conmutacion de ventanas
% Estados: 0: Normal (largo), 1: Start (inicio), 2: Short (corto), 3: Stop (parada)
switch_pe = 1800;
prev_type = st.psy_blockType_prev;

if PE > switch_pe
    % Deteccion de transitorio / ataque rapido
    if prev_type == 0 || prev_type == 3
        blockType = 1; % Start
    else
        blockType = 2; % Short
    end
else
    % Senal estacionaria sin transitorios
    if prev_type == 0 || prev_type == 3
        blockType = 0; % Normal
    elseif prev_type == 1
        blockType = 2; % Un bloque Start debe ir seguido de Short
    elseif prev_type == 2
        blockType = 3; % Stop
    end
end
st.psy_blockType_prev = blockType;

% 12. Transferencia a bandas de factores de escala (sfb)
sfb_edges = cfg.sfb_long;
num_sfb = length(sfb_edges) - 1;
xmin = zeros(num_sfb, 1);
SMR = zeros(num_sfb, 1);

f_fft = (0:512)' * (cfg.fs / 1024);

% Determinar a que particion pertenece cada linea FFT
line_to_part = zeros(513, 1);
l_idx = 1;
for b = 1:num_part
    n_l = part(b, 2);
    line_to_part(l_idx : min(513, l_idx + n_l - 1)) = b;
    l_idx = l_idx + n_l;
end
line_to_part(line_to_part == 0) = num_part;

for k = 1:num_sfb
    f_start = sfb_edges(k) * (cfg.fs / 1152);
    f_end   = sfb_edges(k + 1) * (cfg.fs / 1152);
    
    idx_fft = find(f_fft >= f_start & f_fft < f_end);
    if isempty(idx_fft)
        [~, min_idx] = min(abs(f_fft - (f_start + f_end)/2));
        idx_fft = min_idx;
    end
    
    p_indices = unique(line_to_part(idx_fft));
    
    xmin(k) = sum(thr_b(p_indices));
    e_sfb   = sum(eb(p_indices));
    SMR(k)  = 10 * log10(max(e_sfb, 1e-12) / max(xmin(k), 1e-12));
end

% 12b. Transferencia a bandas de factores de escala cortos (cfg.sfb_short)
sfb_edges_s = cfg.sfb_short;
num_sfb_s = length(sfb_edges_s) - 1;
xmin_short = zeros(num_sfb_s, 3);
SMR_short = zeros(num_sfb_s, 3);

line_to_part_s = zeros(129, 1);
ls_idx = 1;
for b = 1:num_part_s
    n_l = part_s(b, 2);
    line_to_part_s(ls_idx : min(129, ls_idx + n_l - 1)) = b;
    ls_idx = ls_idx + n_l;
end
line_to_part_s(line_to_part_s == 0) = num_part_s;

for k = 1:num_sfb_s
    f_start = sfb_edges_s(k) * (cfg.fs / 384);
    f_end   = sfb_edges_s(k + 1) * (cfg.fs / 384);
    idx_fft_s = find(f_fft_s >= f_start & f_fft_s < f_end);
    if isempty(idx_fft_s)
        [~, min_idx] = min(abs(f_fft_s - (f_start + f_end)/2));
        idx_fft_s = min_idx;
    end
    p_idx_s = unique(line_to_part_s(idx_fft_s));
    for sb = 1:3
        xmin_short(k, sb) = sum(thr_short(p_idx_s, sb));
        e_sfb_s = sum(eb_short(p_idx_s, sb));
        SMR_short(k, sb) = 10 * log10(max(e_sfb_s, 1e-12) / max(xmin_short(k, sb), 1e-12));
    end
end

% Convertir umbrales de energia FFT (1024/256 pts, escala 32768) a energia MDCT (escala [-1,1])
% Factor Parseval analitico: 32768^2 * 512*(1024/576)*32*9 = 2^48 (largo), 2^44 (corto)
psy.blockType = blockType;
psy.SMR = SMR;
psy.xmin = xmin / (2^48);
psy.SMR_short = SMR_short;
psy.xmin_short = xmin_short / (2^44);
psy.PE = PE;
psy.tb = tb;
psy.tb_short = tb_short;
psy.thr = thr_b;
psy.thr_short = thr_short;
psy.eb = eb;
psy.cb = cb;
psy.c = c;
psy.c_short = c_short;
psy.short_cutoff_bin = cut_short;

end
