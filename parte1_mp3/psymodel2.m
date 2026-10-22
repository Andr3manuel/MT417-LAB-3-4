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
%          .c:         Medida de impredictibilidad por linea FFT [513 x 1]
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

% Estructura de salida
psy.blockType = blockType;
psy.SMR = SMR;
psy.xmin = xmin;
psy.PE = PE;
psy.tb = tb;
psy.thr = thr_b;
psy.eb = eb;
psy.cb = cb;
psy.c = c;

end
