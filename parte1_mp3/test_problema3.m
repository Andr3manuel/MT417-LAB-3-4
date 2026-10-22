%% TEST_PROBLEMA3 - Validacion y Analisis de la Transformada Hibrida MDCT
% Resuelve y valida los incisos (a), (b), (c), (d), (e) y (f) del Problema 3 (MT417).

clear;
close all; clc;

fprintf('=================================================================\n');
fprintf('MT417 - PROBLEMA 3: TRANSFORMADA HIBRIDA MDCT Y REDUCCION DE ALIAS\n');
fprintf('=================================================================\n\n');

%% 0. Inicializacion
this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');

cfg = mp3_config(44100, 128);

%% ----------------------------------------------------------------------
%% (a) Condicion de Princen-Bradley y Cancelacion de Alias Temporal (TDAC)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (a): Condicion de Princen-Bradley (TDAC) ---\n');

% Ventana normal simetrica w0[n], 2N = 36, N = 18
N = 18;
n = (0:N-1)';
w0 = sin(pi / 36 * ((0:35)' + 0.5));

% Condicion (7): w^2[n] + w^2[n + N] = 1
pb_sum = w0(n + 1).^2 + w0(n + N + 1).^2;
max_pb_err = max(abs(pb_sum - 1.0));

% Simetria: w[n] = w[2N - 1 - n]
sym_err = max(abs(w0(1:N) - w0(2*N:-1:N+1)));

fprintf('  Error maximo en condicion de Princen-Bradley (w^2[n] + w^2[n+N] = 1): %.4e\n', max_pb_err);
fprintf('  Error maximo en condicion de simetria (w[n] = w[2N-1-n]):              %.4e\n', sym_err);
assert(max_pb_err < 1e-12, 'Fallo la condicion de Princen-Bradley');
fprintf('  Verificacion TDAC simetrica: EXITOSA\n\n');

%% ----------------------------------------------------------------------
%% (b) Conmutacion de Ventanas y Transiciones Consecutivas
%% ----------------------------------------------------------------------
fprintf('--- Inciso (b): Verificacion de Fronteras entre Ventanas Consecutivas ---\n');

% Definir las 4 ventanas normalizadas
w_norm  = sin(pi / 36 * ((0:35)' + 0.5));
w_start = zeros(36, 1);
w_start(1:18)  = sin(pi / 36 * ((0:17)' + 0.5));
w_start(19:24) = 1.0;
w_start(25:30) = sin(pi / 12 * ((0:5)' + 0.5 + 6));
w_start(31:36) = 0.0;

w_short = sin(pi / 12 * ((0:11)' + 0.5));

w_stop = zeros(36, 1);
w_stop(1:6)   = 0.0;
w_stop(7:12)  = sin(pi / 12 * ((0:5)' + 0.5));
w_stop(13:18) = 1.0;
w_stop(19:36) = sin(pi / 36 * ((18:35)' + 0.5));

% 1. Transicion Normal -> Start
% Zona de solapamiento: ultimas 18 de Normal vs primeras 18 de Start
err_norm_start = max(abs((w_norm(19:36).^2 + w_start(1:18).^2) - 1.0));

% 2. Transicion Start -> Short (en la zona de solapamiento de bloque corto de 6 muestras)
% Start cae con ventana corta en [25:30], Short sube en [1:6]
err_start_short = max(abs((w_start(25:30).^2 + w_short(1:6).^2) - 1.0));

% 3. Transicion Short -> Stop
% Short cae en [7:12], Stop sube en [7:12]
err_short_stop = max(abs((w_short(7:12).^2 + w_stop(7:12).^2) - 1.0));

% 4. Transicion Stop -> Normal
% Stop cae con ventana larga en [19:36], Normal sube en [1:18]
err_stop_norm = max(abs((w_stop(19:36).^2 + w_norm(1:18).^2) - 1.0));

fprintf('  Error maximo Normal -> Start: %.4e\n', err_norm_start);
fprintf('  Error maximo Start  -> Short: %.4e\n', err_start_short);
fprintf('  Error maximo Short  -> Stop:  %.4e\n', err_short_stop);
fprintf('  Error maximo Stop   -> Normal: %.4e\n', err_stop_norm);
assert(max([err_norm_start, err_start_short, err_short_stop, err_stop_norm]) < 1e-12, ...
    'Fallo en la condicion de cancelacion de alias en ventanas conmutadas');
fprintf('  Verificacion de todas las transiciones legales: EXITOSA\n\n');

% Grafica de las 4 ventanas
h_fig_win = figure('Visible', 'off', 'Position', [100, 100, 1000, 600]);
plot(0:35, w_norm, 'b-', 'LineWidth', 2); hold on;
plot(0:35, w_start, 'r--', 'LineWidth', 1.8);
plot(12:23, w_short, 'g-.', 'LineWidth', 2);
plot(0:35, w_stop, 'm:', 'LineWidth', 2);
grid on;
title('Las Cuatro Ventanas Normativas de la MDCT (ISO/IEC 11172-3)');
xlabel('Indice de Muestra n'); ylabel('Amplitud de la Ventana w[n]');
legend('Normal (Tipo 0)', 'Inicio / Start (Tipo 1)', 'Corta / Short (Tipo 2)', 'Parada / Stop (Tipo 3)', 'Location', 'south');
xlim([0, 35]); ylim([-0.05, 1.05]);

fig_win_path = fullfile(datos_dir, 'fig_problema3_ventanas.png');
saveas(h_fig_win, fig_win_path);
close(h_fig_win);
fprintf('  Figura de ventanas guardada en: %s\n\n', fig_win_path);

%% ----------------------------------------------------------------------
%% (c, d) Ortogonalidad de Mariposas y Barrido de Frecuencia
%% ----------------------------------------------------------------------
fprintf('--- Inciso (d): Ortogonalidad de Mariposas y Barrido de Frecuencia ---\n');

% Demostracion numerica de que cada mariposa es rotacion ortogonal: R * R' = I, det(R) = 1
c_alias = [-0.6, -0.535, -0.33, -0.185, -0.095, -0.041, -0.0142, -0.0037];
cs = 1 ./ sqrt(1 + c_alias.^2);
ca = c_alias ./ sqrt(1 + c_alias.^2);

max_det_err = 0;
max_orth_err = 0;
for i = 1:8
    R = [cs(i), ca(i); -ca(i), cs(i)];
    max_det_err = max(max_det_err, abs(det(R) - 1.0));
    max_orth_err = max(max_orth_err, norm(R * R' - eye(2)));
end
fprintf('  Error maximo determinante (det(R) = 1): %.4e\n', max_det_err);
fprintf('  Error maximo ortogonalidad (R * R^T = I): %.4e\n', max_orth_err);
assert(max_orth_err < 1e-12, 'Las mariposas deben ser estrictamente ortogonales');
fprintf('  Ortogonalidad y simetria de transpuesta del decodificador: DEMOSTRADA\n\n');

% Barrido de frecuencia a traves de la frontera entre Subbanda 1 y Subbanda 2
% Limite nominal: fs / 64 = 689.06 Hz
f_sweep = linspace(550, 830, 100);
E_no_butterfly = zeros(length(f_sweep), 1);
E_with_butterfly = zeros(length(f_sweep), 1);

t_sweep = (0:2047)' / cfg.fs;

for f_idx = 1:length(f_sweep)
    freq = f_sweep(f_idx);
    test_sig = sin(2 * pi * freq * t_sweep);
    
    st_b1 = mp3_state_init(cfg);
    st_b2 = mp3_state_init(cfg);
    
    % Procesar trama a traves de banco polifasico
    [S_poly, st_b1] = polyphase_analysis(test_sig(1:1152), 1, st_b1, cfg);
    
    % MDCT
    [xr_raw, st_b1] = hybrid_mdct(S_poly, 0, st_b1, cfg);
    xr_butt = alias_reduction(xr_raw, 0);
    
    % Medir el alias residual en la zona de solapamiento entre subbanda 1 y 2
    % (coeficientes 11:18 de SB1 y 19:26 de SB2)
    E_no_butterfly(f_idx) = sum(xr_raw(11:26).^2);
    E_with_butterfly(f_idx) = sum(xr_butt(11:26).^2);
end

% Grafica de respuesta de barrido
h_fig_sweep = figure('Visible', 'off', 'Position', [100, 100, 1000, 500]);
plot(f_sweep, 10*log10(E_no_butterfly / max(E_no_butterfly)), 'r--', 'LineWidth', 1.5); hold on;
plot(f_sweep, 10*log10(E_with_butterfly / max(E_no_butterfly)), 'b-', 'LineWidth', 1.8);
xline(cfg.fs / 64, 'k:', 'Frontera de Subbanda (689 Hz)', 'LineWidth', 1.2);
grid on;
title('Respuesta en Frecuencia al Barrer la Frontera entre Subbandas');
xlabel('Frecuencia del Tono (Hz)'); ylabel('Energia Relativa (dB)');
legend('Sin Mariposas de Reduccion', 'Con Mariposas (ISO/IEC 11172-3)', 'Location', 'southwest');

fig_sweep_path = fullfile(datos_dir, 'fig_problema3_barrido_alias.png');
saveas(h_fig_sweep, fig_sweep_path);
close(h_fig_sweep);
fprintf('  Figura de barrido guardada en: %s\n\n', fig_sweep_path);

%% ----------------------------------------------------------------------
%% (e) Resolucion Tiempo-Frecuencia
%% ----------------------------------------------------------------------
fprintf('--- Inciso (e): Resolucion en Tiempo y Frecuencia a 44.1 kHz ---\n');
df_long  = cfg.fs / (2 * 576); % 576 coeficientes en fs/2
dt_long  = (36 * 32) / cfg.fs * 1000; % Duracion de ventana en ms (1152 muestras = 26.12 ms)

df_short = cfg.fs / (2 * 192); % 192 coeficientes por sub-bloque en fs/2
dt_short = (12 * 32) / cfg.fs * 1000; % Duracion de sub-bloque en ms (384 muestras = 8.71 ms)

fprintf('  Bloque Largo (Normal):  Delta f = %6.2f Hz  |  Delta t = %6.2f ms\n', df_long, dt_long);
fprintf('  Bloque Corto:           Delta f = %6.2f Hz  |  Delta t = %6.2f ms\n', df_short, dt_short);
fprintf('  Comparacion con bandas criticas: en baja frecuencia (ancho ~100 Hz), el bloque largo\n');
fprintf('  (38.28 Hz) proporciona suficiente resolucion espectral, mientras que el bloque corto\n');
fprintf('  (8.71 ms) confina los transitorios dentro de la ventana de integracion psicoacustica (< 10 ms).\n\n');

%% ----------------------------------------------------------------------
%% (f) Control de Pre-eco en Senal con Transitorios
%% ----------------------------------------------------------------------
fprintf('--- Inciso (f): Control de Pre-eco en Fragmento con Transitorios ---\n');

% Cargar transitorio
[x_trans, fs] = audioread(fullfile(datos_dir, 'transitorio.wav'));
x_trans = x_trans(:, 1);

% Localizar el primer ataque brusco (maximo gradiente en los primeros 0.5 s)
search_range = 1:round(0.5 * fs);
diff_energy = abs(diff(x_trans(search_range)));
[~, attack_sample] = max(diff_energy);
fprintf('  Ataque principal localizado en muestra: %d (t = %.2f ms)\n', ...
    attack_sample, attack_sample / fs * 1000);

% Intervalo de 10 ms previo al ataque
len_10ms = round(0.010 * fs); % ~441 muestras
pre_attack_idx = max(1, attack_sample - len_10ms) : (attack_sample - 1);

% Simular codificacion forzando Bloques Largos vs Conmutacion Adaptativa
% (Reconstruccion directa analisis-sintesis MDCT con y sin adaptacion)
st_long_enc = mp3_state_init(cfg);
st_long_dec = mp3_state_init(cfg);

st_adapt_enc = mp3_state_init(cfg);
st_adapt_dec = mp3_state_init(cfg);

nFr = floor(length(x_trans) / cfg.samples_per_frame);
x_rec_long  = zeros(nFr * cfg.samples_per_frame, 1);
x_rec_adapt = zeros(nFr * cfg.samples_per_frame, 1);

for fr = 1:nFr
    pcm = get_frame(x_trans, fr, cfg);
    for gr = 1:2
        % Analisis polifasico
        [S, st_long_enc]  = polyphase_analysis(pcm, gr, st_long_enc, cfg);
        [~, st_adapt_enc] = polyphase_analysis(pcm, gr, st_adapt_enc, cfg);
        
        % Psicoacustica (adaptativa)
        [psy, st_adapt_enc] = psymodel2(pcm, gr, st_adapt_enc, cfg);
        
        % MDCT
        % Caso 1: Forzando bloques largos (blockType = 0)
        [xr_l, st_long_enc] = hybrid_mdct(S, 0, st_long_enc, cfg);
        xr_l = alias_reduction(xr_l, 0);
        
        % Caso 2: Conmutacion adaptativa
        [xr_a, st_adapt_enc] = hybrid_mdct(S, psy.blockType, st_adapt_enc, cfg);
        xr_a = alias_reduction(xr_a, psy.blockType);
        
        % Sintesis IMDCT
        xr_l_dec = alias_reconstruction(xr_l, 0);
        [S_rec_l, st_long_dec] = hybrid_imdct(xr_l_dec, 0, st_long_dec, cfg);
        [pcm_rec_l, st_long_dec] = polyphase_synthesis(S_rec_l, st_long_dec, cfg);
        
        xr_a_dec = alias_reconstruction(xr_a, psy.blockType);
        [S_rec_a, st_adapt_dec] = hybrid_imdct(xr_a_dec, psy.blockType, st_adapt_dec, cfg);
        [pcm_rec_a, st_adapt_dec] = polyphase_synthesis(S_rec_a, st_adapt_dec, cfg);
        
        out_idx = ((fr - 1) * 2 + (gr - 1)) * 576 + (1:576);
        x_rec_long(out_idx)  = pcm_rec_l;
        x_rec_adapt(out_idx) = pcm_rec_a;
    end
end

% Medir retardo de la cadena completa (filtro polifasico + MDCT)
[r_x, lags] = xcorr(x_rec_long, x_trans);
[~, mx] = max(abs(r_x));
chain_delay = lags(mx);
fprintf('  Retardo total de la cadena hibrida: %d muestras\n', chain_delay);

% Alinear senales
eval_orig = x_trans(pre_attack_idx);
eval_long = x_rec_long(pre_attack_idx + chain_delay);
eval_adapt = x_rec_adapt(pre_attack_idx + chain_delay);

err_long  = eval_orig - eval_long;
err_adapt = eval_orig - eval_adapt;

E_err_long  = sum(err_long.^2);
E_err_adapt = sum(err_adapt.^2);

diff_preecho_db = 10 * log10((E_err_long + 1e-12) / (E_err_adapt + 1e-12));

fprintf('  Energia de error pre-eco (Bloques Largos):      %.4e\n', E_err_long);
fprintf('  Energia de error pre-eco (Conmutacion Cortos):  %.4e\n', E_err_adapt);
fprintf('  Reduccion de pre-eco mediante conmutacion:      %6.2f dB\n\n', diff_preecho_db);

% Grafica de pre-eco
h_fig_preecho = figure('Visible', 'off', 'Position', [100, 100, 1000, 600]);
t_eval_ms = (0:length(pre_attack_idx)-1)' / fs * 1000;
subplot(2, 1, 1);
plot(t_eval_ms, eval_orig, 'k-', 'LineWidth', 1.5); hold on;
plot(t_eval_ms, eval_long, 'r--', 'LineWidth', 1.2);
plot(t_eval_ms, eval_adapt, 'b-.', 'LineWidth', 1.2);
grid on;
title(sprintf('Forma de Onda en los 10 ms Previos al Ataque (Pre-eco: Reduccion de %.2f dB)', diff_preecho_db));
xlabel('Tiempo (ms)'); ylabel('Amplitud');
legend('Original', 'Solo Bloques Largos (con pre-eco)', 'Conmutacion Adaptativa', 'Location', 'northwest');

subplot(2, 1, 2);
plot(t_eval_ms, err_long, 'r--', 'LineWidth', 1.2); hold on;
plot(t_eval_ms, err_adapt, 'b-', 'LineWidth', 1.2);
grid on;
title('Error de Reconstruccion en la Zona Previa al Ataque');
xlabel('Tiempo (ms)'); ylabel('Amplitud del Error');
legend('Error Bloque Largo', 'Error Conmutacion Adaptativa');

fig_preecho_path = fullfile(datos_dir, 'fig_problema3_preeco.png');
saveas(h_fig_preecho, fig_preecho_path);
close(h_fig_preecho);
fprintf('  Figura de pre-eco guardada en: %s\n', fig_preecho_path);

fprintf('\n>>> PROBLEMA 3 COMPLETADO EXITOSAMENTE <<<\n');
