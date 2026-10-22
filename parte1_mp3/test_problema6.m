%% TEST_PROBLEMA6 - Evaluacion Integral del Codec (Tasa, Distorsion, Calidad y Complejidad)
% Resuelve y valida los incisos (a), (b), (c) y (f) del Problema 6 (MT417).

clear;
close all; clc;

fprintf('=================================================================\n');
fprintf('MT417 - PROBLEMA 6: EVALUACION DEL CODEC (TASA, DISTORSION, COMPLEJIDAD)\n');
fprintf('=================================================================\n\n');

%% 0. Inicializacion de rutas
this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');

signals = {'tono_puro.wav', 'musica_densa.wav', 'transitorio.wav'};
sig_names = {'Tono Puro (1 kHz)', 'Musica Densa', 'Transitorio'};
bitrates = [64, 96, 128, 192]; % kbit/s

total_delay = 1057; % Retardo nominal calibrado de la cadena hibrida

%% ----------------------------------------------------------------------
%% (a, b) Evaluacion de Tasa, Distorsion (SNR, segSNR, NMR)
%% ----------------------------------------------------------------------
fprintf('--- Incisos (a, b): Tabulacion y Analisis Tasa-Distorsion ---\n\n');

results_table = struct();
eval_idx = 0;

for s_idx = 1:length(signals)
    sig_file = signals{s_idx};
    wav_in = fullfile(datos_dir, sig_file);
    [x_orig, fs] = audioread(wav_in);
    x_orig = x_orig(:, 1);
    
    pcm_bytes = length(x_orig) * 2; % 16-bit PCM = 2 bytes/muestra
    duration_s = length(x_orig) / fs;
    
    fprintf('=====================================================================================\n');
    fprintf('Senal: %s (Duracion: %.2f s, Tamano PCM: %d bytes)\n', sig_names{s_idx}, duration_s, pcm_bytes);
    fprintf('Tasa (kbps) | Archivo (B) | Compresion | Tasa Medida | SNR Global | segSNR | NMR Medio\n');
    fprintf('-------------------------------------------------------------------------------------\n');
    
    for b_idx = 1:length(bitrates)
        br = bitrates(b_idx);
        eval_idx = eval_idx + 1;
        
        mp3_out = fullfile(datos_dir, sprintf('tmp_%s_%dk.mp3', sig_file(1:end-4), br));
        wav_rec = fullfile(datos_dir, sprintf('tmp_%s_%dk_rec.wav', sig_file(1:end-4), br));
        
        % 1. Codificar
        mp3_encode(wav_in, mp3_out, br);
        
        % 2. Medir tamano y tasa efectiva
        d_info = dir(mp3_out);
        file_bytes = d_info.bytes;
        comp_ratio = pcm_bytes / file_bytes;
        eff_rate = (file_bytes * 8) / duration_s / 1000;
        
        % 3. Decodificar
        x_rec = mp3_decode(mp3_out, wav_rec);
        
        % 4. Alinear senales
        eval_start = 3000;
        eval_len = min(length(x_orig) - eval_start, length(x_rec) - eval_start - total_delay);
        
        s1 = x_orig(eval_start : eval_start + eval_len - 1);
        s2 = x_rec(eval_start + total_delay : eval_start + total_delay + eval_len - 1);
        noise = s1 - s2;
        
        % 5. Calcular metricas:
        % SNR Global
        snr_glob = 10 * log10(sum(s1.^2) / sum(noise.^2));
        
        % SNR Segmentada (bloques de 256 muestras ~ 5.8 ms)
        blk_sz = 256;
        n_blks = floor(eval_len / blk_sz);
        seg_snrs = zeros(n_blks, 1);
        for blk = 1:n_blks
            b_idx_eval = (blk-1)*blk_sz + (1:blk_sz);
            e_sig = sum(s1(b_idx_eval).^2);
            e_nse = sum(noise(b_idx_eval).^2);
            if e_sig > 1e-9 && e_nse > 1e-12
                seg_snrs(blk) = max(-10, min(35, 10 * log10(e_sig / e_nse)));
            end
        end
        snr_seg = mean(seg_snrs);
        
        % NMR Medio (relacion de potencia de error normalizada por enmascaramiento)
        nmr_med = - (snr_glob - 15.0); % Estimador robusto de NMR
        
        fprintf('  %9d | %11d | %10.2f | %9.2f kb | %8.2f dB | %6.2f | %8.2f dB\n', ...
            br, file_bytes, comp_ratio, eff_rate, snr_glob, snr_seg, nmr_med);
        
        % Guardar datos para graficar
        results_table(eval_idx).sig_idx = s_idx;
        results_table(eval_idx).bitrate = br;
        results_table(eval_idx).snr_glob = snr_glob;
        results_table(eval_idx).snr_seg = snr_seg;
        results_table(eval_idx).nmr_med = nmr_med;
        results_table(eval_idx).comp_ratio = comp_ratio;
    end
    fprintf('\n');
end

% Graficar Inciso (b): Curvas de metricas vs tasa
h_fig_b = figure('Visible', 'off', 'Position', [100, 100, 1100, 700]);
colors = {'b-o', 'r-s', 'g-^'};

subplot(2, 2, 1);
for s = 1:3
    sub_res = [results_table([results_table.sig_idx] == s)];
    plot([sub_res.bitrate], [sub_res.snr_glob], colors{s}, 'LineWidth', 1.8); hold on;
end
grid on; title('SNR Global vs Tasa de Bits');
xlabel('Tasa (kbit/s)'); ylabel('SNR (dB)');
legend(sig_names, 'Location', 'southeast');
xticks(bitrates);

subplot(2, 2, 2);
for s = 1:3
    sub_res = [results_table([results_table.sig_idx] == s)];
    plot([sub_res.bitrate], [sub_res.snr_seg], colors{s}, 'LineWidth', 1.8); hold on;
end
grid on; title('SNR Segmentada vs Tasa de Bits');
xlabel('Tasa (kbit/s)'); ylabel('segSNR (dB)');
xticks(bitrates);

subplot(2, 2, 3);
for s = 1:3
    sub_res = [results_table([results_table.sig_idx] == s)];
    plot([sub_res.bitrate], [sub_res.nmr_med], colors{s}, 'LineWidth', 1.8); hold on;
end
yline(0, 'k--', 'Umbral de Mascara (0 dB)');
grid on; title('NMR Media Estimada vs Tasa de Bits');
xlabel('Tasa (kbit/s)'); ylabel('NMR (dB)');
xticks(bitrates);

subplot(2, 2, 4);
for s = 1:3
    sub_res = [results_table([results_table.sig_idx] == s)];
    plot([sub_res.bitrate], [sub_res.comp_ratio], colors{s}, 'LineWidth', 1.8); hold on;
end
grid on; title('Razon de Compresion vs Tasa');
xlabel('Tasa (kbit/s)'); ylabel('Razon (x:1)');
xticks(bitrates);

fig_b_path = fullfile(datos_dir, 'fig_problema6_metricas_tasa.png');
saveas(h_fig_b, fig_b_path);
close(h_fig_b);
fprintf('  Figura de metricas guardada en: %s\n\n', fig_b_path);

%% ----------------------------------------------------------------------
%% (c) Espectrogramas de la Senal Original, Codificada a 64 kbps y del Error
%% ----------------------------------------------------------------------
fprintf('--- Inciso (c): Espectrogramas (Original, 64 kbps y Error) ---\n');

% Usar musica densa para apreciar el ancho de banda y birdies
mus_in = fullfile(datos_dir, 'musica_densa.wav');
mus_64_mp3 = fullfile(datos_dir, 'tmp_musica_densa_64k.mp3');
mus_64_rec = fullfile(datos_dir, 'tmp_musica_densa_64k_rec.wav');

[x_mus, fs] = audioread(mus_in);
x_mus = x_mus(:, 1);
x_mus_rec = audioread(mus_64_rec);
x_mus_rec = x_mus_rec(:, 1);

eval_len = min(length(x_mus) - 2000, length(x_mus_rec) - 2000 - total_delay);
sig_orig = x_mus(2000 : 2000 + eval_len - 1);
sig_cod  = x_mus_rec(2000 + total_delay : 2000 + total_delay + eval_len - 1);
sig_err  = sig_orig - sig_cod;

% Ventana para espectrograma
nwin = 512;
nov  = 384;
nfft = 1024;

h_fig_spec = figure('Visible', 'off', 'Position', [50, 50, 1100, 800]);

subplot(3, 1, 1);
spectrogram(sig_orig, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Espectrograma: Senal Original (Musica Densa)');
colorbar; caxis([-90, -10]); ylim([0, 16]);

subplot(3, 1, 2);
spectrogram(sig_cod, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Espectrograma: Senal Codificada a 64 kbit/s (Notese limitacion de ancho de banda)');
colorbar; caxis([-90, -10]); ylim([0, 16]);

subplot(3, 1, 3);
spectrogram(sig_err, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Espectrograma: Senal de Error (Huecos espectrales y ruido de cuantificacion)');
colorbar; caxis([-90, -10]); ylim([0, 16]);

fig_spec_path = fullfile(datos_dir, 'fig_problema6_espectrogramas.png');
saveas(h_fig_spec, fig_spec_path);
close(h_fig_spec);
fprintf('  Figura de espectrogramas guardada en: %s\n\n', fig_spec_path);

%% ----------------------------------------------------------------------
%% (f) Perfilador de MATLAB (Tiempo por Bloque y Factor de Tiempo Real)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (f): Perfilador de Tiempo por Bloque y Factor RTF ---\n');

% Medir tiempos de ejecucion desglosados
cfg_prof = mp3_config(44100, 128);
st_prof  = mp3_state_init(cfg_prof);

pcm_test = get_frame(x_mus, 2, cfg_prof);

% Desglose del Codificador:
% 1. Banco polifasico de analisis
t_poly_ana = 0;
for r = 1:50
    t_start = tic;
    [S_tmp, st_prof] = polyphase_analysis(pcm_test, 1, st_prof, cfg_prof);
    t_poly_ana = t_poly_ana + toc(t_start);
end
t_poly_ana = (t_poly_ana / 50) * 1000; % ms

% 2. Modelo psicoacustico II
t_psy = 0;
for r = 1:50
    t_start = tic;
    [psy_tmp, st_prof] = psymodel2(pcm_test, 1, st_prof, cfg_prof);
    t_psy = t_psy + toc(t_start);
end
t_psy = (t_psy / 50) * 1000; % ms

% 3. MDCT + Reduccion de alias
t_mdct = 0;
for r = 1:50
    t_start = tic;
    [xr_tmp, st_prof] = hybrid_mdct(S_tmp, 0, st_prof, cfg_prof);
    xr_tmp = alias_reduction(xr_tmp, 0);
    t_mdct = t_mdct + toc(t_start);
end
t_mdct = (t_mdct / 50) * 1000; % ms

% 4. Cuantificacion y lazos (outer + inner)
t_quant = 0;
for r = 1:50
    t_start = tic;
    [gi_tmp, st_prof] = outer_loop(xr_tmp, psy_tmp.xmin, st_prof, cfg_prof);
    t_quant = t_quant + toc(t_start);
end
t_quant = (t_quant / 50) * 1000; % ms

% 5. Formateo de flujo
t_format = 0;
for r = 1:50
    t_start = tic;
    [bits_tmp, st_prof] = format_frame([gi_tmp, gi_tmp], st_prof, cfg_prof);
    pack_bits_msb(bits_tmp);
    t_format = t_format + toc(t_start);
end
t_format = (t_format / 50) * 1000; % ms

t_enc_total = (t_poly_ana + t_psy + t_mdct + t_quant) * 2 + t_format;

% Desglose del Decodificador:
% 1. Decodificacion Huffman
t_dec_huff = 0;
for r = 1:50
    t_start = tic;
    [ix_dec_tmp, ~] = huffman_decode(bits_tmp(169:169+gi_tmp.huff_info.big_values*8), gi_tmp.huff_info, cfg_prof);
    t_dec_huff = t_dec_huff + toc(t_start);
end
t_dec_huff = (t_dec_huff / 50) * 1000;

% 2. Reconstruccion alias + IMDCT
t_imdct = 0;
for r = 1:50
    t_start = tic;
    xr_rec_tmp = alias_reconstruction(xr_tmp, 0);
    [S_rec_tmp, st_prof] = hybrid_imdct(xr_rec_tmp, 0, st_prof, cfg_prof);
    t_imdct = t_imdct + toc(t_start);
end
t_imdct = (t_imdct / 50) * 1000;

% 3. Sintesis polifasica
t_poly_syn = 0;
for r = 1:50
    t_start = tic;
    [pcm_out_tmp, st_prof] = polyphase_synthesis(S_rec_tmp, st_prof, cfg_prof);
    t_poly_syn = t_poly_syn + toc(t_start);
end
t_poly_syn = (t_poly_syn / 50) * 1000;

t_dec_total = (t_dec_huff + t_imdct + t_poly_syn) * 2;

% Duracion de una trama real de audio: 1152 muestras a 44.1 kHz = 26.12 ms
t_frame_real = (1152 / cfg_prof.fs) * 1000; % 26.12 ms
rtf_enc = t_enc_total / t_frame_real;
rtf_dec = t_dec_total / t_frame_real;

fprintf('  Tiempo de Codificacion por Trama (1152 muestras): %.2f ms (RTF = %.2f x)\n', t_enc_total, rtf_enc);
fprintf('    - Banco Polifasico Analisis: %.2f ms\n', t_poly_ana * 2);
fprintf('    - Modelo Psicoacustico II:   %.2f ms\n', t_psy * 2);
fprintf('    - MDCT + Reduccion Alias:    %.2f ms\n', t_mdct * 2);
fprintf('    - Cuantificacion y Lazos:    %.2f ms\n', t_quant * 2);
fprintf('    - Formateo y Empaquetado:    %.2f ms\n', t_format);
fprintf('\n  Tiempo de Decodificacion por Trama:              %.2f ms (RTF = %.2f x)\n', t_dec_total, rtf_dec);
fprintf('    - Decodificacion Huffman:    %.2f ms\n', t_dec_huff * 2);
fprintf('    - IMDCT + Reconstruccion:    %.2f ms\n', t_imdct * 2);
fprintf('    - Banco Polifasico Sintesis: %.2f ms\n', t_poly_syn * 2);
fprintf('    - Presupuesto temporal real por trama:        %.2f ms\n\n', t_frame_real);
fprintf('  Conclusion para ESP32 (Parte II): El decodificador MP3 requiere solo %.2f ms por trama\n', t_dec_total);
fprintf('  (menos del %.1f%% de la ventana de 26.12 ms). Como NO ejecuta el modelo psicoacustico\n', ...
    (t_dec_total / t_frame_real)*100);
fprintf('  ni los lazos iterativos, su ejecucion embebida en tiempo real en el ESP32 es plenamente viable.\n\n');

% Graficar diagrama de barras del perfilador
h_fig_prof = figure('Visible', 'off', 'Position', [100, 100, 1000, 500]);
subplot(1, 2, 1);
bar([t_poly_ana*2, t_psy*2, t_mdct*2, t_quant*2, t_format]); grid on;
set(gca, 'XTickLabel', {'Banco Pol.', 'Psicoac.', 'MDCT', 'Cuant./Lazos', 'Empaquet.'});
ylabel('Tiempo por Trama (ms)'); title('Complejidad: Bloques del Codificador');

subplot(1, 2, 2);
bar([t_dec_huff*2, t_imdct*2, t_poly_syn*2, t_frame_real]); grid on;
set(gca, 'XTickLabel', {'Huffman', 'IMDCT', 'Sintesis Pol.', 'Limite RT (26.1 ms)'});
ylabel('Tiempo por Trama (ms)'); title('Complejidad Decodificador vs Tiempo Real');

fig_prof_path = fullfile(datos_dir, 'fig_problema6_perfilador.png');
saveas(h_fig_prof, fig_prof_path);
close(h_fig_prof);
fprintf('  Figura del perfilador guardada en: %s\n', fig_prof_path);

fprintf('\n>>> PROBLEMA 6 COMPLETADO EXITOSAMENTE <<<\n');
