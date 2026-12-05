%% TEST_PROBLEMA2 - Validacion y Analisis del Modelo Psicoacustico II
% Resuelve y valida los incisos (a), (b), (c), (d), (e) y (f) del Problema 2 (MT417).

clear;
close all; clc;

fprintf('=================================================================\n');
fprintf('MT417 - PROBLEMA 2: MODELO PSICOACUSTICO II (ISO/IEC 11172-3)\n');
fprintf('=================================================================\n\n');

%% 0. Inicializacion
this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');

cfg = mp3_config(44100, 128);

%% ----------------------------------------------------------------------
%% (a) Escala Bark y Umbral Absoluto Tq(f)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (a): Escala Bark y Umbral Absoluto de Audicion Tq(f) ---\n');

f = logspace(log10(20), log10(20000), 2000); % 20 Hz a 20 kHz

% Ecuacion (2): Tasa de bandas criticas z(f) [Bark]
z_bark = 13 * atan(0.00076 * f) + 3.5 * atan((f / 7500).^2);

% Ecuacion (3): Umbral absoluto de audicion Tq(f) [dB SPL]
f_khz = f / 1000;
Tq_spl = 3.64 * (f_khz).^(-0.8) - 6.5 * exp(-0.6 * (f_khz - 3.3).^2) + 1e-3 * (f_khz).^4;

fprintf('  Rango de escala Bark calculado: %.2f Bark (a 20 Hz) hasta %.2f Bark (a 20 kHz)\n', min(z_bark), max(z_bark));
fprintf('  Umbral minimo Tq(f):            %.2f dB SPL en f = %.0f Hz\n', min(Tq_spl), f(Tq_spl == min(Tq_spl)));

% Grafica Inciso (a)
h_fig_a = figure('Visible', 'off', 'Position', [100, 100, 1000, 700]);
subplot(2, 1, 1);
semilogx(f, z_bark, 'b', 'LineWidth', 2); grid on;
title('Escala de Bandas Criticas de Zwicker y Terhardt z(f)');
xlabel('Frecuencia (Hz)'); ylabel('Tasa Critica (Bark)');
xlim([20, 20000]); ylim([0, 26]);

subplot(2, 1, 2);
semilogx(f, Tq_spl, 'r', 'LineWidth', 2); grid on;
title('Umbral Absoluto de Audicion T_q(f) en Silencio');
xlabel('Frecuencia (Hz)'); ylabel('Nivel de Presion Sonora (dB SPL)');
xlim([20, 20000]); ylim([-10, 80]);

fig_a_path = fullfile(datos_dir, 'fig_problema2_bark_tq.png');
saveas(h_fig_a, fig_a_path);
close(h_fig_a);
fprintf('  Figura guardada en: %s\n\n', fig_a_path);

%% ----------------------------------------------------------------------
%% (b) Medida de Impredictibilidad c: Tono Estacionario vs Ruido
%% ----------------------------------------------------------------------
fprintf('--- Inciso (b): Validacion de Medida de Impredictibilidad c ---\n');

% Simular 3 bloques de 1024 muestras para tono estacionario de 1 kHz
N_fft = 1024;
w_hann = cfg.hann_1024;
t_block = (0:N_fft-1)' / cfg.fs;

% 1. Tono puro estacionario
f_tone = 1000;
st_tone = mp3_state_init(cfg);
t_tone = (0:10000)' / cfg.fs;
x_tone = 0.5 * sin(2 * pi * f_tone * t_tone);
c_tone_history = [];
for b = 1:6
    pcm_frame = x_tone((b-1)*576 + (1:1152));
    [psy_tmp, st_tone] = psymodel2(pcm_frame, 1, st_tone, cfg);
    c_tone_history = [c_tone_history, psy_tmp.c];
end
% Evaluar c en la linea del tono (f = 1 kHz -> linea 24)
line_1k = round(1000 * 1024 / cfg.fs) + 1;
c_tone_val = c_tone_history(line_1k, end);
fprintf('  Valor de c para tono estacionario en 1 kHz: c = %.4e (esperado -> 0)\n', c_tone_val);

% 2. Ruido blanco aleatorio
st_noise = mp3_state_init(cfg);
c_noise_history = [];
rng(42);
for b = 1:5
    block_pcm = 0.2 * randn(1152, 1);
    [psy_tmp, st_noise] = psymodel2(block_pcm, 1, st_noise, cfg);
    c_noise_history = [c_noise_history, psy_tmp.c];
end
% Medir c medio en lineas de baja/media frecuencia (lineas 10 a 100)
c_noise_val = mean(c_noise_history(10:100, end));
fprintf('  Valor medio de c para ruido blanco (lineas 10 a 100): c = %.4f (esperado >= 0.5)\n', c_noise_val);
assert(c_tone_val < 0.05, 'c para tono debe ser proximo a cero');
assert(c_noise_val >= 0.45, 'c para ruido debe ser elevado (>= 0.45)');

% 3. Verificacion de FFT de bloque corto (256 puntos) y corte en 6 kHz
cut_s = psy_tmp.short_cutoff_bin;
c_short_tone_1k = c_tone_history; %#ok<NASGU>
st_short_t = mp3_state_init(cfg);
for b = 1:6
    pcm_frame = x_tone((b-1)*576 + (1:1152));
    [psy_st_t, st_short_t] = psymodel2(pcm_frame, 1, st_short_t, cfg);
end
line_1k_s = round(1000 * 256 / cfg.fs) + 1;
c_short_tone_val = psy_st_t.c_short(line_1k_s, end);
c_short_noise_val = mean(psy_tmp.c_short(3:cut_s-1, end));
assert(all(abs(psy_tmp.c_short(cut_s:end, :) - 0.4) < 1e-12, 'all'), ...
    'En bloque corto, c debe fijarse en 0.4 sobre el rango de corte (~6 kHz)');
fprintf('  Bloque corto (256 pts): corte c=0.4 en linea %d (%.1f Hz)\n', ...
    cut_s, (cut_s-1)*cfg.fs/256);
fprintf('    - c_short tono 1 kHz: %.4e | c_short ruido (<6 kHz): %.4f\n', ...
    c_short_tone_val, c_short_noise_val);
fprintf('    - Dimension xmin_short (cfg.sfb_short): [%d x %d]\n', ...
    size(psy_tmp.xmin_short, 1), size(psy_tmp.xmin_short, 2));
fprintf('  Verificacion analitica de predictibilidad: EXITOSA\n\n');

%% ----------------------------------------------------------------------
%% (c, d, e, f) Evaluacion de las Tres Senales de Prueba
%% ----------------------------------------------------------------------
fprintf('--- Incisos (c, d, e, f): Procesamiento Completo de las 3 Senales ---\n');

signals = {'tono_puro.wav', 'musica_densa.wav', 'transitorio.wav'};
sig_names = {'Tono Puro (1 kHz)', 'Musica Densa', 'Transitorio (Castanuelas/Percusion)'};

results = struct();

for s_idx = 1:length(signals)
    wav_path = fullfile(datos_dir, signals{s_idx});
    [x, fs] = audioread(wav_path);
    x = x(:, 1);
    
    st_psy = mp3_state_init(cfg);
    nFr = floor(length(x) / cfg.samples_per_frame);
    
    PE_trace = [];
    blockType_trace = [];
    
    psy_last_gr = [];
    
    for fr = 1:nFr
        pcm = get_frame(x, fr, cfg);
        for gr = 1:2
            [psy, st_psy] = psymodel2(pcm, gr, st_psy, cfg);
            PE_trace = [PE_trace; psy.PE];
            blockType_trace = [blockType_trace; psy.blockType];
            if fr == round(nFr / 2) && gr == 1
                psy_sample = psy; % Granulo representativo para espectro y umbrales
            end
        end
    end
    
    results(s_idx).name = sig_names{s_idx};
    results(s_idx).PE = PE_trace;
    results(s_idx).blockType = blockType_trace;
    results(s_idx).psy_sample = psy_sample;
    
    num_short = sum(blockType_trace == 2);
    fprintf('  Senal: %-35s -> Max PE = %7.1f | Bloques cortos detectados: %d\n', ...
        sig_names{s_idx}, max(PE_trace), num_short);
end

% Graficar la comparativa integral del Inciso (f)
h_fig_f = figure('Visible', 'off', 'Position', [50, 50, 1200, 900]);

for s_idx = 1:3
    res = results(s_idx);
    psy_s = res.psy_sample;
    bval = cfg.psy_part_long(:, 6);
    
    % Columna s_idx, Fila 1: Espectro de potencia, Umbral de enmascaramiento y Tq
    subplot(3, 3, s_idx);
    semilogy(bval, psy_s.eb + 1e-6, 'b', 'LineWidth', 1.2); hold on;
    semilogy(bval, psy_s.thr + 1e-6, 'r--', 'LineWidth', 1.5);
    semilogy(bval, cfg.psy_part_long(:, 4) + 1e-6, 'k:', 'LineWidth', 1.0);
    grid on;
    title(sprintf('%s: Espectro y Umbral', res.name));
    xlabel('Bark'); ylabel('Energia / Umbral');
    xlim([0, 25]);
    if s_idx == 1
        legend('Energia e_b', 'Umbral thr_b', 'T_q', 'Location', 'northeast');
    end
    
    % Columna s_idx, Fila 2: Indice de Tonalidad por Particion tb
    subplot(3, 3, 3 + s_idx);
    stem(bval, psy_s.tb, 'filled', 'MarkerSize', 4, 'Color', [0.2, 0.6, 0.2]); grid on;
    title(sprintf('Indice de Tonalidad t_b (t_b \\in [0, 1])'));
    xlabel('Bark'); ylabel('t_b');
    xlim([0, 25]); ylim([-0.05, 1.05]);
    
    % Columna s_idx, Fila 3: Evolucion temporal de PE y Tipos de Bloque
    subplot(3, 3, 6 + s_idx);
    gr_indices = 1:length(res.PE);
    yyaxis left;
    plot(gr_indices, res.PE, 'm', 'LineWidth', 1.2);
    hold on;
    yline(1800, 'k--', 'PE = 1800 (Umbral)', 'LineWidth', 1.0);
    ylabel('Entropia Perceptual (PE)');
    ylim([0, max(2500, max(res.PE)*1.1)]);
    
    yyaxis right;
    stem(gr_indices, res.blockType, 'filled', 'MarkerSize', 3, 'Color', [0.1, 0.2, 0.8]);
    ylabel('Tipo Bloque');
    ylim([-0.5, 3.5]);
    yticks(0:3);
    yticklabels({'Norm(0)', 'Start(1)', 'Short(2)', 'Stop(3)'});
    
    grid on;
    title('Evolucion Temporal de PE y Conmutacion');
    xlabel('Indice de Granulo');
end

fig_f_path = fullfile(datos_dir, 'fig_problema2_senales.png');
saveas(h_fig_f, fig_f_path);
close(h_fig_f);
fprintf('\n  Figura comparativa guardada en: %s\n', fig_f_path);

fprintf('\n>>> PROBLEMA 2 COMPLETADO EXITOSAMENTE <<<\n');
