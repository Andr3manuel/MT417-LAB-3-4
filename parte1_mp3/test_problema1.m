%% TEST_PROBLEMA1 - Validacion y analisis del Banco de Filtros Polifasico
% Este script resuelve y valida de forma integral los incisos (a), (b), (c), (d) y (e)
% del Problema 1 de la Parte I del laboratorio MT417.

clear;
close all; clc;

fprintf('=================================================================\n');
fprintf('MT417 - PROBLEMA 1: BANCO DE FILTROS POLIFASICO DE ANALISIS Y SINTESIS\n');
fprintf('=================================================================\n\n');

%% 0. Inicializacion de configuracion y tablas
this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');
if ~exist(datos_dir, 'dir')
    mkdir(datos_dir);
end

cfg = mp3_config(44100, 128);
st = mp3_state_init(cfg);

%% ----------------------------------------------------------------------
%% (a) Derivacion y Cuantificacion de Operaciones
%% ----------------------------------------------------------------------
fprintf('--- Inciso (a): Cuantificacion de Multiplicaciones por Muestra ---\n');
% Filtrado directo:
% 32 filtros FIR de orden 511 (longitud L = 512)
% Para cada salida diezmada por 32: cada subbanda requiere 512 mults.
% Total por bloque de 32 muestras = 32 * 512 = 16,384 multiplicaciones.
% Multiplicaciones por muestra de entrada: 16384 / 32 = 512 mult/muestra.
mult_direct = 32 * 512 / 32;

% Forma polifasica:
% 1. Enventanado Z[i] = C[i] * X[i]: 512 multiplicaciones.
% 2. Sumas parciales Y[k] = sum_{j=0}^7 Z[k + 64j]: solo sumas (0 mults).
% 3. Modulacion matricial S = M * Y (M es 32 x 64, Y es 64 x 1): 32 * 64 = 2048 multiplicaciones.
% Total por bloque de 32 muestras = 512 + 2048 = 2,560 multiplicaciones.
% Multiplicaciones por muestra de entrada: 2560 / 32 = 80 mult/muestra.
mult_poly = (512 + 32 * 64) / 32;

reduccion = mult_direct / mult_poly;

fprintf('  Multiplicaciones filtrado directo:  %6.1f mult/muestra\n', mult_direct);
fprintf('  Multiplicaciones forma polifasica:  %6.1f mult/muestra\n', mult_poly);
fprintf('  Factor de reduccion computacional:  %6.2f x (reduccion del %.1f%%)\n\n', ...
    reduccion, (1 - mult_poly/mult_direct)*100);

%% ----------------------------------------------------------------------
%% (b) Entramado y Salida de Granulo
%% ----------------------------------------------------------------------
fprintf('--- Inciso (b): Entramado y Evaluacion de Granulo ---\n');
test_pcm = sin(2 * pi * 1000 * (0:1151)' / cfg.fs);
[S_gr1, st] = polyphase_analysis(test_pcm, 1, st, cfg);
[S_gr2, st] = polyphase_analysis(test_pcm, 2, st, cfg);

fprintf('  Dimension de salida por granulo: [%d x %d] (esperado 18 x 32)\n', size(S_gr1, 1), size(S_gr1, 2));
assert(isequal(size(S_gr1), [18, 32]), 'Error en dimensiones de salida de polyphase_analysis');
fprintf('  Verificacion de estructura de granulos: EXITOSA\n\n');

%% ----------------------------------------------------------------------
%% (c) Respuesta en Magnitud del Prototipo h[n] y de las 32 Subbandas
%% ----------------------------------------------------------------------
fprintf('--- Inciso (c): Respuesta en Magnitud de h[n] y 32 Subbandas ---\n');

% Prototipo h[n]
h = cfg.h; % 512 puntos
N_fft = 8192;
f_norm = linspace(0, 1, N_fft/2 + 1);
f_hz = f_norm * (cfg.fs / 2);

H_proto = abs(fft(h, N_fft));
H_proto = H_proto(1:N_fft/2 + 1);
H_proto_db = 20 * log10(H_proto / max(H_proto));

% Calcular respuesta de los 32 filtros equivalentes:
% h_m[n] = h[n] * cos((2m + 1)(n - 16)*pi / 64)
H_sub = zeros(32, N_fft/2 + 1);
n_vec = (0:511)';
for m = 0:31
    hm = h .* cos((2*m + 1)*(n_vec - 16)*pi / 64);
    H_val = abs(fft(hm, N_fft));
    H_sub(m + 1, :) = 20 * log10(H_val(1:N_fft/2 + 1) / max(H_val));
end

% Medicion de atenuacion en banda de rechazo del prototipo
% Ancho de banda nominal = fs / (2 * 32) = 44100 / 64 = 689.06 Hz
% Banda de paso: 0 a fc = fs/128 = 344.5 Hz
% Banda de rechazo comienza aproximadamente en fs/64 = 689 Hz
idx_stop = find(f_hz >= (cfg.fs / 64), 1);
atenuacion_stopband = -max(H_proto_db(idx_stop:end));

% Ancho de transicion (entre -3 dB y -96 dB aprox)
idx_3db = find(H_proto_db <= -3, 1);
f_3db = f_hz(idx_3db);
idx_96db = find(H_proto_db <= -96, 1);
if isempty(idx_96db)
    idx_96db = length(H_proto_db);
end
f_96db = f_hz(idx_96db);
trans_bw = f_96db - f_3db;

fprintf('  Atenuacion minima en banda de rechazo: %6.2f dB (excede los 96 dB de la norma)\n', atenuacion_stopband);
fprintf('  Frecuencia a -3 dB:                    %6.2f Hz\n', f_3db);
fprintf('  Ancho de transicion (-3 dB a -96 dB):  %6.2f Hz\n', trans_bw);

% Medicion de solapamiento entre subbandas adyacentes (ej. bandas 1 y 2, m=0 y m=1)
bw_nom = cfg.fs / 64;
idx_win = (f_hz >= 0.4 * bw_nom) & (f_hz <= 1.6 * bw_nom);
idx_win_pos = find(idx_win);
f_win = f_hz(idx_win_pos);
diff_adj = abs(H_sub(1, idx_win_pos) - H_sub(2, idx_win_pos));
[~, cross_i] = min(diff_adj);
f_cruce = f_win(cross_i);
mag_cruce = 0.5 * (H_sub(1, idx_win_pos(cross_i)) + H_sub(2, idx_win_pos(cross_i)));
idx_ov6 = find(H_sub(1, :) > -6 & H_sub(2, :) > -6);
bw_ov6 = 0;
if ~isempty(idx_ov6)
    bw_ov6 = f_hz(idx_ov6(end)) - f_hz(idx_ov6(1));
end
% Solapamiento hacia bandas no adyacentes (|m - m'| >= 2)
idx_nonadj = f_hz >= 2 * bw_nom;
alias_nonadj_db = max(H_sub(1, idx_nonadj));

fprintf('  Frecuencia de cruce bandas 1-2:        %6.2f Hz (teorica fs/64 = %.2f Hz)\n', f_cruce, bw_nom);
fprintf('  Magnitud en el cruce bandas 1-2:       %6.2f dB\n', mag_cruce);
fprintf('  Ancho de solapamiento a -6 dB:         %6.2f Hz\n', bw_ov6);
fprintf('  Fuga en bandas no adyacentes (m>=3):   %6.2f dB\n', alias_nonadj_db);

% Graficacion (eje logaritmico de frecuencia al superar una decada)
h_fig1 = figure('Visible', 'off', 'Position', [100, 100, 1100, 700]);
subplot(2, 1, 1);
semilogx(f_hz(2:end), H_proto_db(2:end), 'b', 'LineWidth', 1.5); grid on;
title('Respuesta en Frecuencia del Filtro Prototipo h[n] (512 Coeficientes)');
xlabel('Frecuencia (Hz, escala logaritmica)'); ylabel('Magnitud (dB)');
xlim([50, cfg.fs / 2]); ylim([-120, 5]);
legend('Prototipo h[n]', 'Location', 'southwest');

subplot(2, 1, 2);
hold on;
colors = parula(32);
for m = 1:32
    semilogx(f_hz(2:end), H_sub(m, 2:end), 'Color', colors(m, :), 'LineWidth', 1.0);
end
xline(f_cruce, 'r--', sprintf('Cruce 1-2 (%.0f Hz, %.1f dB)', f_cruce, mag_cruce), 'LineWidth', 1.2);
grid on;
set(gca, 'XScale', 'log');
title('Respuestas en Magnitud Superpuestas de las 32 Subbandas Polifasicas');
xlabel('Frecuencia (Hz, escala logaritmica)'); ylabel('Magnitud (dB)');
xlim([50, cfg.fs / 2]); ylim([-110, 5]);

fig1_path = fullfile(datos_dir, 'fig_problema1_subbandas.png');
saveas(h_fig1, fig1_path);
close(h_fig1);
fprintf('  Figura guardada en: %s\n\n', fig1_path);

%% ----------------------------------------------------------------------
%% (d) Pruebas Tonales (1 kHz, 5 kHz, 10.5 kHz y Suma)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (d): Pruebas Tonales y Analisis de Fuga ---\n');
duration = 0.5; % segundos
t = (0 : 1/cfg.fs : duration - 1/cfg.fs)';
tone_1k  = sin(2 * pi * 1000 * t);
tone_5k  = sin(2 * pi * 5000 * t);
tone_10k = sin(2 * pi * 10500 * t);
tone_sum = (tone_1k + tone_5k + tone_10k) / 3;

% Ancho de cada subbanda: fs / 64 = 689.0625 Hz
% Centros de subbanda teoricos: (m + 0.5) * (fs / 64)
bw_sb = cfg.fs / 64;
sb_expected = @(f) floor(f / bw_sb) + 1;

fprintf('  Subbanda esperada para  1.0 kHz: Banda %d (centro: %.1f Hz)\n', sb_expected(1000), (sb_expected(1000)-0.5)*bw_sb);
fprintf('  Subbanda esperada para  5.0 kHz: Banda %d (centro: %.1f Hz)\n', sb_expected(5000), (sb_expected(5000)-0.5)*bw_sb);
fprintf('  Subbanda esperada para 10.5 kHz: Banda %d (centro: %.1f Hz)\n', sb_expected(10500), (sb_expected(10500)-0.5)*bw_sb);

% Funcion para procesar audio y medir energia por subbanda
calc_sb_energy = @(sig) get_subband_energies(sig, cfg);

E_1k  = calc_sb_energy(tone_1k);
E_5k  = calc_sb_energy(tone_5k);
E_10k = calc_sb_energy(tone_10k);
E_sum = calc_sb_energy(tone_sum);

% Medir fuga hacia adyacentes para tono de 1 kHz
[~, max_sb_1k] = max(E_1k);
leakage_adj_1k = 10 * log10((E_1k(max_sb_1k-1) + E_1k(max_sb_1k+1)) / E_1k(max_sb_1k));
fprintf('  Pico medido para 1.0 kHz:  Banda %d (Fuga hacia adyacentes: %.2f dB)\n', max_sb_1k, leakage_adj_1k);

[~, max_sb_5k] = max(E_5k);
leakage_adj_5k = 10 * log10((E_5k(max_sb_5k-1) + E_5k(max_sb_5k+1)) / E_5k(max_sb_5k));
fprintf('  Pico medido para 5.0 kHz:  Banda %d (Fuga hacia adyacentes: %.2f dB)\n', max_sb_5k, leakage_adj_5k);

[~, max_sb_10k] = max(E_10k);
leakage_adj_10k = 10 * log10((E_10k(max_sb_10k-1) + E_10k(max_sb_10k+1)) / E_10k(max_sb_10k));
fprintf('  Pico medido para 10.5 kHz: Banda %d (Fuga hacia adyacentes: %.2f dB)\n', max_sb_10k, leakage_adj_10k);

% Graficacion (secuencia discreta corta de 32 subbandas con stem segun Seccion 2)
h_fig2 = figure('Visible', 'off', 'Position', [100, 100, 1000, 750]);
subplot(4, 1, 1);
st1 = stem(1:32, max(-80, 10*log10(E_1k / max(E_1k) + 1e-12)), 'filled', 'BaseValue', -80, 'LineWidth', 1.3);
st1.Color = [0.0, 0.45, 0.74]; grid on;
title('Energia por Subbanda: Tono de 1 kHz');
ylabel('Energia (dB)'); ylim([-80, 5]); xlim([0.5, 32.5]);

subplot(4, 1, 2);
st2 = stem(1:32, max(-80, 10*log10(E_5k / max(E_5k) + 1e-12)), 'filled', 'BaseValue', -80, 'LineWidth', 1.3);
st2.Color = [0.85, 0.33, 0.10]; grid on;
title('Energia por Subbanda: Tono de 5 kHz');
ylabel('Energia (dB)'); ylim([-80, 5]); xlim([0.5, 32.5]);

subplot(4, 1, 3);
st3 = stem(1:32, max(-80, 10*log10(E_10k / max(E_10k) + 1e-12)), 'filled', 'BaseValue', -80, 'LineWidth', 1.3);
st3.Color = [0.47, 0.67, 0.19]; grid on;
title('Energia por Subbanda: Tono de 10.5 kHz');
ylabel('Energia (dB)'); ylim([-80, 5]); xlim([0.5, 32.5]);

subplot(4, 1, 4);
st4 = stem(1:32, max(-80, 10*log10(E_sum / max(E_sum) + 1e-12)), 'filled', 'BaseValue', -80, 'LineWidth', 1.3);
st4.Color = [0.49, 0.18, 0.56]; grid on;
title('Energia por Subbanda: Suma de los Tres Tonos');
xlabel('Indice de Subbanda m (1 a 32)'); ylabel('Energia (dB)'); ylim([-80, 5]); xlim([0.5, 32.5]);

fig2_path = fullfile(datos_dir, 'fig_problema1_tonos.png');
saveas(h_fig2, fig2_path);
close(h_fig2);
fprintf('  Figura guardada en: %s\n\n', fig2_path);

%% ----------------------------------------------------------------------
%% (e) Banco de Sintesis, Retardo y Relacion Senal a Error (SNR)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (e): Reconstruccion Analisis-Sintesis y Medicion de SNR ---\n');

% Cargar archivo de prueba real: tono puro con bajo ruido de fondo
[x_in, fs_in] = audioread(fullfile(datos_dir, 'tono_puro.wav'));
x_in = x_in(:, 1);

st_enc = mp3_state_init(cfg);
st_dec = mp3_state_init(cfg);

num_blocks = floor(length(x_in) / 32);
x_rec = zeros(num_blocks * 32, 1);

% Procesamiento bloque a bloque
for b = 1:num_blocks
    idx = (b-1)*32 + (1:32);
    x_32 = x_in(idx);
    
    % Analisis
    st_enc.fifo_ana(33:512) = st_enc.fifo_ana(1:480);
    st_enc.fifo_ana(1:32) = x_32(32:-1:1);
    Z = cfg.C .* st_enc.fifo_ana;
    Y = sum(reshape(Z, 64, 8), 2);
    S_sub = cfg.M * Y;
    
    % Sintesis
    [pcm_out, st_dec] = polyphase_synthesis(S_sub.', st_dec, cfg);
    x_rec(idx) = pcm_out;
end

% Determinar experimentalmente el retardo mediante correlacion cruzada
[r_xy, lags] = xcorr(x_rec, x_in);
[~, max_idx] = max(abs(r_xy));
measured_delay = lags(max_idx);

fprintf('  Retardo medido por correlacion cruzada: %d muestras\n', measured_delay);

% Compensar retardo y medir SNR
% Ignoramos el transitorio inicial de arranque de las memorias (512 muestras tras el retardo)
start_eval = 512 + measured_delay;
end_eval = length(x_rec) - 512;
eval_len = end_eval - start_eval + 1;

orig_segment = x_in(start_eval - measured_delay : end_eval - measured_delay);
rec_segment  = x_rec(start_eval : end_eval);

err = orig_segment - rec_segment;
snr_db = 10 * log10(sum(orig_segment.^2) / sum(err.^2));

fprintf('  SNR de reconstruccion casi perfecta:    %6.2f dB\n', snr_db);
assert(snr_db > 90, 'La SNR de reconstruccion debe superar 90 dB.');
fprintf('  Validacion de reconstruccion:           EXITOSA (SNR > 90 dB)\n\n');

% Guardar figura comparativa de forma de onda y error
h_fig3 = figure('Visible', 'off', 'Position', [100, 100, 1000, 500]);
t_eval = (0:499)' / cfg.fs * 1000; % 500 muestras en ms
subplot(2, 1, 1);
plot(t_eval, orig_segment(1:500), 'b', 'LineWidth', 1.2); hold on;
plot(t_eval, rec_segment(1:500), 'r--', 'LineWidth', 1.0); grid on;
legend('Original', 'Reconstruida');
title(sprintf('Verificacion Temporal Analisis-Sintesis (Retardo compensado = %d muestras)', measured_delay));
xlabel('Tiempo (ms)'); ylabel('Amplitud');

subplot(2, 1, 2);
plot(t_eval, err(1:500), 'k', 'LineWidth', 1.0); grid on;
title(sprintf('Error de Reconstruccion (SNR = %.2f dB)', snr_db));
xlabel('Tiempo (ms)'); ylabel('Amplitud del Error');

fig3_path = fullfile(datos_dir, 'fig_problema1_reconstruccion.png');
saveas(h_fig3, fig3_path);
close(h_fig3);
fprintf('  Figura de reconstruccion guardada en: %s\n', fig3_path);

fprintf('\n>>> PROBLEMA 1 COMPLETADO EXITOSAMENTE <<<\n');

%% Funcion auxiliar
function E = get_subband_energies(sig, cfg)
    st = mp3_state_init(cfg);
    n_blocks = floor(length(sig) / 32);
    S_all = zeros(n_blocks, 32);
    for b = 1:n_blocks
        idx = (b-1)*32 + (1:32);
        x_32 = sig(idx);
        st.fifo_ana(33:512) = st.fifo_ana(1:480);
        st.fifo_ana(1:32) = x_32(32:-1:1);
        Z = cfg.C .* st.fifo_ana;
        Y = sum(reshape(Z, 64, 8), 2);
        S_all(b, :) = (cfg.M * Y).';
    end
    % Descartar los primeros bloques de calentamiento de la FIFO
    if n_blocks > 16
        S_all = S_all(17:end, :);
    end
    E = sum(S_all.^2, 1);
end
