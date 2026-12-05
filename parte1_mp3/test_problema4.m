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
lambda = 1.5;
u = rand(100000, 1) - 0.5;
x_lap = -sign(u) .* log(1 - 2*abs(u)) / lambda;

% Barrido de offsets de decision alrededor de 0 (desde -0.25 hasta +0.1)
offsets = linspace(-0.25, 0.1, 50);
mse_vals = zeros(length(offsets), 1);

Delta = 2.5;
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

% Cargar una trama real activa de musica densa (tras calentamiento de memorias)
[x_mus, fs] = audioread(fullfile(datos_dir, 'musica_densa.wav'));
cfg_64 = mp3_config(44100, 64);
st_tmp = mp3_state_init(cfg_64);
for fr_w = 1:10
    pcm_w = get_frame(x_mus, fr_w, cfg_64);
    for gr_w = 1:2
        [S_mus, st_tmp] = polyphase_analysis(pcm_w, gr_w, st_tmp, cfg_64);
        [psy_test, st_tmp] = psymodel2(pcm_w, gr_w, st_tmp, cfg_64);
        [xr_mus, st_tmp] = hybrid_mdct(S_mus, psy_test.blockType, st_tmp, cfg_64);
        xr_mus = alias_reduction(xr_mus, psy_test.blockType);
    end
end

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
fprintf('--- Inciso (c): Lazo Externo y Curvas de NMR por Banda (64 kbit/s) ---\n');

[gi_test, st_tmp] = outer_loop(xr_mus, psy_test.xmin, st_tmp, cfg_64, 0, psy_test.PE);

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
%% ----------------------------------------------------------------------
%% (d) Entropia empirica y longitud media por tabla Huffman
%% ----------------------------------------------------------------------
fprintf('--- Inciso (d): Entropia y longitud media por tabla ---\n');
hinfo = gi_test.huff_info;
ix_abs = abs(gi_test.ix(:));
ends = [0, hinfo.reg0_end, hinfo.reg1_end, 2*hinfo.big_values];
ends = max(0, min(numel(ix_abs), ends));
ends = cummax(ends);

fprintf('  Region | Tabla | H (bits/simbolo) | L promedio | L-H | Bits extras\n');
for r = 1:3
    table_id = hinfo.table_select(r);
    first = ends(r) + 1;
    last = ends(r + 1);
    if table_id == 0 || last < first
        continue;
    end
    values = ix_abs(first:last);
    if mod(numel(values), 2) ~= 0
        error('Problema4:OddBigValuesRegion', ...
            'La region Huffman no termina en un limite de par.');
    end
    pairs = double(reshape(values, 2, []).');
    xlen = double(cfg.huff_xlen(table_id + 1));
    ylen = double(cfg.huff_ylen(table_id + 1));
    x_code = min(pairs(:, 1), xlen - 1);
    y_code = min(pairs(:, 2), ylen - 1);
    symbols = [x_code, y_code];
    [~, ~, symbol_id] = unique(symbols, 'rows');
    prob = accumarray(symbol_id, 1) / numel(symbol_id);
    H = -sum(prob .* log2(prob));
    len_mat = double(cfg.(sprintf('huff_len_%d', table_id)));
    code_len = len_mat(sub2ind(size(len_mat), x_code + 1, y_code + 1));
    if any(code_len == 0)
        error('Problema4:InvalidHuffmanPair', ...
            'La tabla seleccionada no contiene un par observado.');
    end
    Lbar = mean(code_len);
    linbits = double(cfg.huff_linbits(table_id + 1));
    extras = nnz(pairs) + linbits * sum(pairs(:, 1) >= xlen - 1 | pairs(:, 2) >= ylen - 1);
    fprintf('  big_values-%d | %5d | %15.4f | %10.4f | %5.4f | %10d\n', ...
        r, table_id, H, Lbar, Lbar - H, extras);
end

% count1 usa una tabla para las cuatruplas con magnitudes 0/1.
if hinfo.count1 > 0
    first = 2*hinfo.big_values + 1;
    last = first + 4*hinfo.count1 - 1;
    quads = double(reshape(ix_abs(first:last), 4, []).');
    if hinfo.count1table_select == 0
        count1_name = 'huff_count1_32';
        count1_table = 32;
    else
        count1_name = 'huff_count1_33';
        count1_table = 33;
    end
    entries = double(cfg.(count1_name));
    [~, ~, symbol_id] = unique(quads, 'rows');
    prob = accumarray(symbol_id, 1) / size(quads, 1);
    H = -sum(prob .* log2(prob));
    code_len = zeros(size(quads, 1), 1);
    for q = 1:size(quads, 1)
        row = find(all(entries(:, 1:4) == quads(q, :), 2), 1);
        if isempty(row)
            error('Problema4:InvalidCount1Quad', ...
                'La tabla count1 no contiene una cuatrupla observada.');
        end
        code_len(q) = entries(row, 5);
    end
    Lbar = mean(code_len);
    fprintf('  count1     | %5d | %15.4f | %10.4f | %5.4f | %10d\n', ...
        count1_table, H, Lbar, Lbar - H, nnz(quads));
end
fprintf('  H y L miden solo los códigos Huffman; Bits extras cuenta signos y linbits.\n\n');

%% ----------------------------------------------------------------------
%% (e) Ahorro de bits por scfsi en musica_densa.wav
%% ----------------------------------------------------------------------
fprintf('--- Inciso (e): Cuantificacion de ahorro por scfsi ---\n');
st_sc = mp3_state_init(cfg);
nFr_mus = floor(length(x_mus) / cfg.samples_per_frame);
scfsi_saved = 0;
scfsi_base = 0;
for fr = 1:nFr_mus
    pcm = get_frame(x_mus, fr, cfg);
    gi_arr = cell(2, 1);
    for gr = 1:2
        [S_m, st_sc] = polyphase_analysis(pcm, gr, st_sc, cfg);
        [psy_m, st_sc] = psymodel2(pcm, gr, st_sc, cfg);
        st_sc.cur_pe = psy_m.PE;
        [xr_m, st_sc] = hybrid_mdct(S_m, psy_m.blockType, st_sc, cfg);
        xr_m = alias_reduction(xr_m, psy_m.blockType);
        if psy_m.blockType == 2, xm = psy_m.xmin_short; else, xm = psy_m.xmin; end
        [gi_arr{gr}, st_sc] = outer_loop(xr_m, xm, st_sc, cfg, psy_m.blockType, psy_m.PE);
    end
    [~, st_sc] = format_frame([gi_arr{1}, gi_arr{2}], st_sc, cfg);
    scfsi_saved = scfsi_saved + st_sc.scfsi_last_saved_bits;
    scfsi_base = scfsi_base + 21 * 4;
end
fprintf('  Tramas musica_densa.wav: %d | Bits scfsi ahorrados: %d / %d (%.2f%%)\n\n', ...
    nFr_mus, scfsi_saved, scfsi_base, 100 * scfsi_saved / max(1, scfsi_base));

%% ----------------------------------------------------------------------
%% (f) Reserva de Bits (main_data_begin) y Tracking de PE
%% ----------------------------------------------------------------------
fprintf('--- Inciso (f): Reserva de Bits (main_data_begin) y Entropia Perceptual ---\n');

% Simular codificacion completa de transitorio.wav registrando la reserva de bits, main_data_begin y PE
[x_trans, fs] = audioread(fullfile(datos_dir, 'transitorio.wav'));
x_trans = x_trans(:, 1);

st_sim = mp3_state_init(cfg);
nFr_sim = floor(length(x_trans) / cfg.samples_per_frame);

res_history = [];
pe_history = [];
mdb_history = [];

for fr = 1:nFr_sim
    pcm = get_frame(x_trans, fr, cfg);
    gi_c = cell(2, 1);
    for gr = 1:2
        [S_sim, st_sim] = polyphase_analysis(pcm, gr, st_sim, cfg);
        [psy_sim, st_sim] = psymodel2(pcm, gr, st_sim, cfg);
        st_sim.cur_pe = psy_sim.PE;
        [xr_sim, st_sim] = hybrid_mdct(S_sim, psy_sim.blockType, st_sim, cfg);
        xr_sim = alias_reduction(xr_sim, psy_sim.blockType);
        if psy_sim.blockType == 2, xm_s = psy_sim.xmin_short; else, xm_s = psy_sim.xmin; end
        [gi_c{gr}, st_sim] = outer_loop(xr_sim, xm_s, st_sim, cfg, psy_sim.blockType, psy_sim.PE);
        res_history = [res_history; st_sim.res_bits]; %#ok<AGROW>
        pe_history = [pe_history; psy_sim.PE]; %#ok<AGROW>
    end
    [~, st_sim] = format_frame([gi_c{1}, gi_c{2}], st_sim, cfg);
    mdb_history = [mdb_history; st_sim.last_main_data_begin]; %#ok<AGROW>
end
fprintf('  main_data_begin max observado: %d bytes (%d bits) | Reserva max: %d bits\n', ...
    max(mdb_history), max(mdb_history)*8, max(res_history));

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
