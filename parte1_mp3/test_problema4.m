%% TEST_PROBLEMA4 - Validacion y Analisis de Cuantificacion y Lazos de Control
% Resuelve y valida los incisos (a), (b), (c), (d), (e) y (f) del Problema 4 (MT417).

clear;
close all; clc;

fprintf('=================================================================\n');
fprintf('MT417 - PROBLEMA 4: CUANTIFICACION NO UNIFORME, LAZOS Y HUFFMAN\n');
fprintf('=================================================================\n\n');

%% 0. Inicializacion
this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');

cfg = mp3_config(44100, 128);

%% ----------------------------------------------------------------------
%% (a) Efecto de la Potencia 3/4 y Verificacion del Desplazamiento -0.0946
%% ----------------------------------------------------------------------
fprintf('--- Inciso (a): Desplazamiento de Umbrales (-0.0946) en Distribucion Laplaciana ---\n');

% Generar muestras con distribucion laplaciana: p(x) = (lambda / 2) * exp(-lambda * |x|)
rng(123);
lambda = 0.5;
u = rand(100000, 1) - 0.5;
x_lap = -sign(u) .* log(1 - 2*abs(u)) / lambda;

% Barrido de offsets de decision alrededor de 0 (desde -0.2 hasta +0.2)
offsets = linspace(-0.25, 0.1, 50);
mse_vals = zeros(length(offsets), 1);

Delta = 1.0;
for o_idx = 1:length(offsets)
    off = offsets(o_idx);
    % Cuantificacion con offset
    is = sign(x_lap) .* round(max(0, (abs(x_lap) / Delta).^(0.75) + off));
    % Reconstruccion en dominio comprimido elevado a 4/3
    x_rec = sign(is) .* (abs(is).^(4/3)) * Delta;
    mse_vals(o_idx) = mean((x_lap - x_rec).^2);
end

[min_mse, opt_idx] = min(mse_vals);
optimal_offset = offsets(opt_idx);

fprintf('  Offset optimo experimental medido para Laplace: %.4f (teorico de la norma: -0.0946)\n', optimal_offset);
fprintf('  Reduccion de MSE al aplicar el offset normativo -0.0946 frente a redondeo estandar (offset = 0):\n');
mse_std = mse_vals(find(abs(offsets) == min(abs(offsets)), 1));
mse_norm = mean((x_lap - (sign(x_lap) .* (abs(round(max(0, (abs(x_lap)/Delta).^0.75 - 0.0946))).^(4/3)) * Delta)).^2);
fprintf('    MSE con redondeo estandar (0.5000): %.4f\n', mse_std);
fprintf('    MSE con umbral norma ISO  (0.5946): %.4f (Mejora del %.2f%%)\n\n', ...
    mse_norm, (1 - mse_norm/mse_std)*100);

% Grafica Inciso (a)
h_fig_a = figure('Visible', 'off', 'Position', [100, 100, 800, 450]);
plot(offsets, mse_vals, 'b-', 'LineWidth', 1.8); hold on;
xline(-0.0946, 'r--', 'Offset Normativo ISO (-0.0946)', 'LineWidth', 1.5);
plot(optimal_offset, min_mse, 'go', 'MarkerSize', 8, 'MarkerFaceColor', 'g');
grid on;
title('Error Cuadratico Medio (MSE) vs Desplazamiento de Umbral de Decision');
xlabel('Desplazamiento del Umbral de Decision (Offset)'); ylabel('MSE en Dominio Reconstruido');
legend('Curva de MSE', 'Norma ISO (-0.0946)', sprintf('Minimo Medido (%.4f)', optimal_offset));

fig_a_path = fullfile(datos_dir, 'fig_problema4_offset_mse.png');
saveas(h_fig_a, fig_a_path);
close(h_fig_a);
fprintf('  Figura guardada en: %s\n\n', fig_a_path);

%% ----------------------------------------------------------------------
%% (b) Comparacion de Busqueda Binaria vs Busqueda Lineal en el Lazo Interno
%% ----------------------------------------------------------------------
fprintf('--- Inciso (b): Comparacion de Busqueda de Ganancia Global ---\n');

% Cargar una trama real de musica densa
[x_mus, fs] = audioread(fullfile(datos_dir, 'musica_densa.wav'));
st_tmp = mp3_state_init(cfg);
[S_mus, st_tmp] = polyphase_analysis(x_mus(1:1152), 1, st_tmp, cfg);
[xr_mus, st_tmp] = hybrid_mdct(S_mus, 0, st_tmp, cfg);
xr_mus = alias_reduction(xr_mus, 0);

scalefac_test = zeros(cfg.num_sfb_long, 1);
budget_test = 1600; % bits por granulo aprox a 128 kbps

% 1. Busqueda Binaria
tic;
[gain_bin, is_bin, bits_bin, ~, it_bin] = inner_loop(xr_mus, scalefac_test, budget_test, cfg, true);
t_bin = toc * 1000;

% 2. Busqueda Lineal
tic;
[gain_lin, is_lin, bits_lin, ~, it_lin] = inner_loop(xr_mus, scalefac_test, budget_test, cfg, false);
t_lin = toc * 1000;

fprintf('  Metodo           | Iteraciones | Ganancia Hallada | Bits Consumidos | Tiempo (ms)\n');
fprintf('  ----------------------------------------------------------------------------\n');
fprintf('  Busqueda Binaria | %11d | %16d | %15d | %10.2f\n', it_bin, gain_bin, bits_bin, t_bin);
fprintf('  Busqueda Lineal  | %11d | %16d | %15d | %10.2f\n', it_lin, gain_lin, bits_lin, t_lin);
fprintf('  Factor de aceleracion de la busqueda binaria: %.2f x\n\n', it_lin / it_bin);

%% ----------------------------------------------------------------------
%% (c) Lazo Externo: Relacion Ruido a Mascara (NMR) Antes y Despues
%% ----------------------------------------------------------------------
fprintf('--- Inciso (c): Lazo Externo y Curvas de NMR por Banda ---\n');

[psy_test, st_tmp] = psymodel2(x_mus(1:1152), 1, st_tmp, cfg);
[gi_test, st_tmp] = outer_loop(xr_mus, psy_test.xmin, st_tmp, cfg);

fprintf('  Bandas violadas (NMR > 0 dB) ANTES del lazo externo:   %d de 22\n', sum(gi_test.NMR_before > 0));
fprintf('  Bandas violadas (NMR > 0 dB) DESPUES del lazo externo: %d de 22\n', sum(gi_test.NMR_after > 0));
fprintf('  NMR medio inicial: %6.2f dB  ->  NMR medio final: %6.2f dB\n', ...
    mean(gi_test.NMR_before), mean(gi_test.NMR_after));

% Grafica Inciso (c)
h_fig_c = figure('Visible', 'off', 'Position', [100, 100, 1000, 500]);
b_idx = 1:cfg.num_sfb_long;
plot(b_idx, gi_test.NMR_before, 'r--o', 'LineWidth', 1.5); hold on;
plot(b_idx, gi_test.NMR_after, 'b-s', 'LineWidth', 1.8);
yline(0, 'k-', 'Umbral de Inaudibilidad (NMR = 0 dB)', 'LineWidth', 1.2);
grid on;
title('Relacion Ruido a Mascara (NMR) por Banda de Factores de Escala');
xlabel('Indice de Banda de Factor de Escala (sfb)'); ylabel('NMR (dB)');
legend('Antes del Lazo Externo (scalefac = 0)', 'Despues del Lazo Externo (scalefac optimizado)', 'Location', 'northeast');
xlim([1, cfg.num_sfb_long]);

fig_c_path = fullfile(datos_dir, 'fig_problema4_nmr.png');
saveas(h_fig_c, fig_c_path);
close(h_fig_c);
fprintf('  Figura de NMR guardada en: %s\n\n', fig_c_path);

%% ----------------------------------------------------------------------
%% (d) Entropia Empirica vs Longitud Media de Huffman
%% ----------------------------------------------------------------------
fprintf('--- Inciso (d): Entropia de Shannon vs Longitud Media de Huffman ---\n');

% Analizar los pares del espectro cuantificado
ix_abs = abs(gi_test.ix);
pairs_x = ix_abs(1:2:end);
pairs_y = ix_abs(2:2:end);

% Probabilidad empirica de los pares
pair_hash = pairs_x * 10000 + pairs_y;
[unq_pairs, ~, unq_idx] = unique(pair_hash);
counts = accumarray(unq_idx, 1);
p_pairs = counts / sum(counts);

% Entropia empirica H (bits por par)
H_empirical = -sum(p_pairs .* log2(p_pairs));

% Longitud media real L (bits por par)
L_mean = gi_test.bits_needed / (576 / 2);

redundancia = L_mean - H_empirical;
fprintf('  Entropia empirica de la fuente H:   %6.3f bits/par\n', H_empirical);
fprintf('  Longitud media obtenida con Huffman L: %6.3f bits/par\n', L_mean);
fprintf('  Redundancia de Huffman (L - H):        %6.3f bits/par (eficiencia %.1f%%)\n\n', ...
    redundancia, (H_empirical / L_mean) * 100);

%% ----------------------------------------------------------------------
%% (e, f) Reserva de Bits (main_data_begin) y Tracking de PE
%% ----------------------------------------------------------------------
fprintf('--- Inciso (f): Reserva de Bits y Seguimiento de la Entropia Perceptual ---\n');

% Simular codificacion completa de transitorio.wav registrando la reserva de bits y PE
[x_trans, fs] = audioread(fullfile(datos_dir, 'transitorio.wav'));
x_trans = x_trans(:, 1);

st_sim = mp3_state_init(cfg);
nFr_sim = floor(length(x_trans) / cfg.samples_per_frame);

res_history = [];
pe_history = [];

for fr = 1:nFr_sim
    pcm = get_frame(x_trans, fr, cfg);
    for gr = 1:2
        [S_sim, st_sim] = polyphase_analysis(pcm, gr, st_sim, cfg);
        [psy_sim, st_sim] = psymodel2(pcm, gr, st_sim, cfg);
        [xr_sim, st_sim] = hybrid_mdct(S_sim, psy_sim.blockType, st_sim, cfg);
        xr_sim = alias_reduction(xr_sim, psy_sim.blockType);
        
        [gi_sim, st_sim] = outer_loop(xr_sim, psy_sim.xmin, st_sim, cfg);
        
        res_history = [res_history; st_sim.res_bits];
        pe_history = [pe_history; psy_sim.PE];
    end
end

% Grafica Inciso (f)
h_fig_f = figure('Visible', 'off', 'Position', [100, 100, 1000, 600]);
gr_ax = 1:length(res_history);

yyaxis left;
plot(gr_ax, res_history, 'b-', 'LineWidth', 1.8);
ylabel('Ocupacion de la Reserva de Bits (bits)');
ylim([0, max(4500, max(res_history)*1.1)]);

yyaxis right;
plot(gr_ax, pe_history, 'm--', 'LineWidth', 1.5);
yline(1800, 'k:', 'Umbral Transitorio (PE=1800)');
ylabel('Entropia Perceptual (PE)');

grid on;
title('Evolucion de la Reserva de Bits y Entropia Perceptual en Presencia de Transitorios');
xlabel('Indice de Granulo');

fig_f_path = fullfile(datos_dir, 'fig_problema4_reserva_bits.png');
saveas(h_fig_f, fig_f_path);
close(h_fig_f);
fprintf('  Figura de reserva de bits guardada en: %s\n', fig_f_path);

fprintf('\n>>> PROBLEMA 4 COMPLETADO EXITOSAMENTE <<<\n');
