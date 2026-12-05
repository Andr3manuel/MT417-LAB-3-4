%% TEST_PROBLEMA6 - Evaluacion Integral del Codec (Tasa, Distorsion, Calidad y Complejidad)
% Resuelve y valida los incisos (a), (b), (c), (d-estimulos), (e) y (f) del Problema 6 (MT417).

clear; close all; clc;

fprintf('=================================================================\n');
fprintf('MT417 - PROBLEMA 6: EVALUACION DEL CODEC (TASA, DISTORSION, COMPLEJIDAD)\n');
fprintf('=================================================================\n\n');

%% 0. Inicializacion de rutas
this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');
mushra_dir = fullfile(datos_dir, 'pruebas_escucha');
if ~exist(mushra_dir, 'dir'), mkdir(mushra_dir); end

cfg_ref = mp3_config(44100, 128);
signals = {'tono_puro.wav', 'musica_densa.wav', 'transitorio.wav'};
sig_names = {'Tono Puro (1 kHz)', 'Musica Densa', 'Transitorio'};
bitrates = [64, 96, 128, 192]; % kbit/s

[ff_st, ~] = system('ffmpeg -version');
has_ffmpeg = (ff_st == 0);

%% ----------------------------------------------------------------------
%% (a, b, e) Evaluacion Tasa-Distorsion Real y Comparacion con LAME/FFmpeg
%% ----------------------------------------------------------------------
fprintf('--- Incisos (a, b, e): Tasa, SNR, segSNR, NMR Perceptual Real y LAME/FFmpeg ---\n\n');

results_table = struct();
eval_idx = 0;

tmp_dir = tempname;
mkdir(tmp_dir);

for s_idx = 1:length(signals)
    sig_file = signals{s_idx};
    wav_in = fullfile(datos_dir, sig_file);
    [x_orig, fs] = audioread(wav_in);
    x_orig = x_orig(:, 1);

    pcm_bytes = length(x_orig) * 2;
    duration_s = length(x_orig) / fs;

    fprintf('=============================================================================================================\n');
    fprintf('Senal: %s (Duracion: %.2f s, PCM 16-bit: %d B)\n', sig_names{s_idx}, duration_s, pcm_bytes);
    fprintf('Codec | Tasa | Tamano (B) | Compresion | Tasa Medida | SNR Global | SNR Norm | segSNR | NMR Real (dB)\n');
    fprintf('----------------------------------------------------------------------------------------------------------------------\n');

    for b_idx = 1:length(bitrates)
        br = bitrates(b_idx);
        eval_idx = eval_idx + 1;

        mp3_out = fullfile(tmp_dir, sprintf('our_%s_%dk.mp3', sig_file(1:end-4), br));
        wav_rec = fullfile(tmp_dir, sprintf('our_%s_%dk.wav', sig_file(1:end-4), br));

        % 1. Nuestro codificador y decodificador
        mp3_encode(wav_in, mp3_out, br, struct('quiet', true));
        d_info = dir(mp3_out);
        file_bytes = d_info.bytes;
        comp_ratio = pcm_bytes / file_bytes;
        eff_rate = (file_bytes * 8) / duration_s / 1000;
        x_rec = mp3_decode(mp3_out);
        audiowrite(wav_rec, x_rec, fs);

        [snr_glob, snr_norm, snr_seg, nmr_real, delay_our, alpha_our] = eval_metrics(x_orig, x_rec, fs, cfg_ref, 1057);

        fprintf(' Propio | %4d | %10d | %8.2f:1 | %8.2f kb | %8.2f dB | %7.2f | %6.2f | %10.2f dB\n', ...
            br, file_bytes, comp_ratio, eff_rate, snr_glob, snr_norm, snr_seg, nmr_real);

        % 2. Codificador maduro de referencia (FFmpeg / libmp3lame)
        lame_bytes = NaN; lame_comp = NaN; lame_rate = NaN;
        lame_snr = NaN; lame_snr_norm = NaN; lame_seg = NaN; lame_nmr = NaN; lame_alpha = NaN;
        if has_ffmpeg
            lame_mp3 = fullfile(tmp_dir, sprintf('lame_%s_%dk.mp3', sig_file(1:end-4), br));
            lame_wav = fullfile(tmp_dir, sprintf('lame_%s_%dk.wav', sig_file(1:end-4), br));
            cmd_enc = sprintf('ffmpeg -y -v error -i "%s" -codec:a libmp3lame -b:a %dk "%s"', wav_in, br, lame_mp3);
            cmd_dec = sprintf('ffmpeg -y -v error -i "%s" "%s"', lame_mp3, lame_wav);
            st1 = system(cmd_enc);
            st2 = system(cmd_dec);
            if st1 == 0 && st2 == 0 && exist(lame_wav, 'file')
                dl = dir(lame_mp3);
                lame_bytes = dl.bytes;
                lame_comp = pcm_bytes / lame_bytes;
                lame_rate = (lame_bytes * 8) / duration_s / 1000;
                [x_lame, ~] = audioread(lame_wav);
                x_lame = x_lame(:, 1);
                [lame_snr, lame_snr_norm, lame_seg, lame_nmr, ~, lame_alpha] = eval_metrics(x_orig, x_lame, fs, cfg_ref, 0);
                fprintf(' LAME   | %4d | %10d | %8.2f:1 | %8.2f kb | %8.2f dB | %7.2f | %6.2f | %10.2f dB\n', ...
                    br, lame_bytes, lame_comp, lame_rate, lame_snr, lame_snr_norm, lame_seg, lame_nmr);
            end
        end

        % Guardar resultados
        results_table(eval_idx).signal = sig_file;
        results_table(eval_idx).sig_idx = s_idx;
        results_table(eval_idx).bitrate = br;
        results_table(eval_idx).file_bytes = file_bytes;
        results_table(eval_idx).comp_ratio = comp_ratio;
        results_table(eval_idx).eff_rate = eff_rate;
        results_table(eval_idx).snr_glob = snr_glob;
        results_table(eval_idx).snr_norm = snr_norm;
        results_table(eval_idx).snr_seg = snr_seg;
        results_table(eval_idx).nmr_med = nmr_real;
        results_table(eval_idx).delay_our = delay_our;
        results_table(eval_idx).alpha_our = alpha_our;
        results_table(eval_idx).lame_bytes = lame_bytes;
        results_table(eval_idx).lame_comp = lame_comp;
        results_table(eval_idx).lame_rate = lame_rate;
        results_table(eval_idx).lame_snr = lame_snr;
        results_table(eval_idx).lame_snr_norm = lame_snr_norm;
        results_table(eval_idx).lame_seg = lame_seg;
        results_table(eval_idx).lame_nmr = lame_nmr;
        results_table(eval_idx).lame_alpha = lame_alpha;

        % Conservar copias de 64 kbps para espectrogramas y estimulos MUSHRA
        if br == 64 && strcmp(sig_file, 'musica_densa.wav')
            mus_64_rec = x_rec;
            mus_64_delay = delay_our;
        elseif br == 64 && strcmp(sig_file, 'transitorio.wav')
            tr_64_rec = x_rec;
            tr_64_delay = delay_our;
        end
    end
    fprintf('\n');
end

% Exportar tabla CSV con resultados exactos para el informe
T_out = struct2table(results_table);
writetable(T_out, fullfile(datos_dir, 'tabla_problema6_comparativa.csv'));

% Graficar Incisos (b, e): Curvas comparativas Propio vs LAME
h_fig_b = figure('Visible', 'off', 'Position', [80, 80, 1200, 750]);
colors = {'b-o', 'r-s', 'g-^'};
colors_lame = {'b--o', 'r--s', 'g--^'};

subplot(2, 2, 1);
h_leg = gobjects(3, 1);
for s = 1:3
    sub_res = results_table([results_table.sig_idx] == s);
    h_leg(s) = plot([sub_res.bitrate], [sub_res.snr_norm], colors{s}, 'LineWidth', 1.8); hold on;
    if has_ffmpeg
        plot([sub_res.bitrate], [sub_res.lame_snr_norm], colors_lame{s}, 'LineWidth', 1.2);
    end
end
grid on; title('SNR Compensada vs Tasa (Solido: Propio, Punteado: LAME)');
xlabel('Tasa (kbit/s)'); ylabel('SNR (dB)'); xticks(bitrates);
legend(h_leg, sig_names, 'Location', 'southeast');

subplot(2, 2, 2);
for s = 1:3
    sub_res = results_table([results_table.sig_idx] == s);
    plot([sub_res.bitrate], [sub_res.snr_seg], colors{s}, 'LineWidth', 1.8); hold on;
    if has_ffmpeg
        plot([sub_res.bitrate], [sub_res.lame_seg], colors_lame{s}, 'LineWidth', 1.2);
    end
end
grid on; title('SNR Segmentada vs Tasa (Solido: Propio, Punteado: LAME)');
xlabel('Tasa (kbit/s)'); ylabel('segSNR (dB)'); xticks(bitrates);

subplot(2, 2, 3);
for s = 1:3
    sub_res = results_table([results_table.sig_idx] == s);
    plot([sub_res.bitrate], [sub_res.nmr_med], colors{s}, 'LineWidth', 1.8); hold on;
    if has_ffmpeg
        plot([sub_res.bitrate], [sub_res.lame_nmr], colors_lame{s}, 'LineWidth', 1.2);
    end
end
yline(0, 'k--', 'Umbral de Mascara (0 dB)', 'LineWidth', 1.2);
grid on; title('NMR Media Perceptual Real vs Tasa');
xlabel('Tasa (kbit/s)'); ylabel('NMR Real (dB)'); xticks(bitrates);

subplot(2, 2, 4);
for s = 1:3
    sub_res = results_table([results_table.sig_idx] == s);
    plot([sub_res.bitrate], [sub_res.comp_ratio], colors{s}, 'LineWidth', 1.8); hold on;
end
grid on; title('Razon de Compresion vs Tasa');
xlabel('Tasa (kbit/s)'); ylabel('Razon (x:1)'); xticks(bitrates);

fig_b_path = fullfile(datos_dir, 'fig_problema6_metricas_tasa.png');
saveas(h_fig_b, fig_b_path);
close(h_fig_b);
fprintf('  Figura de metricas guardada en: %s\n\n', fig_b_path);

%% ----------------------------------------------------------------------
%% (c) Espectrogramas a 64 kbps: Musica Densa y Transitorio (Pre-eco)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (c): Espectrogramas (Musica Densa y Transitorio a 64 kbps) ---\n');

[x_mus, fs] = audioread(fullfile(datos_dir, 'musica_densa.wav')); x_mus = x_mus(:, 1);
[x_tr, ~]   = audioread(fullfile(datos_dir, 'transitorio.wav'));  x_tr  = x_tr(:, 1);

eval_len_m = min(length(x_mus) - 2000, length(mus_64_rec) - 2000 - mus_64_delay);
m_orig = x_mus(2000 : 2000 + eval_len_m - 1);
m_cod  = mus_64_rec(2000 + mus_64_delay : 2000 + mus_64_delay + eval_len_m - 1);
m_err  = m_orig - m_cod;

eval_len_t = min(length(x_tr) - 2000, length(tr_64_rec) - 2000 - tr_64_delay);
t_orig = x_tr(2000 : 2000 + eval_len_t - 1);
t_cod  = tr_64_rec(2000 + tr_64_delay : 2000 + tr_64_delay + eval_len_t - 1);
t_err  = t_orig - t_cod;

nwin = 512; nov = 384; nfft = 1024;
h_fig_spec = figure('Visible', 'off', 'Position', [40, 40, 1280, 860]);

subplot(3, 2, 1);
spectrogram(m_orig, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Musica Densa: Original'); colorbar; caxis([-90, -10]); ylim([0, 18]);

subplot(3, 2, 2);
spectrogram(t_orig, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Transitorio: Original'); colorbar; caxis([-90, -10]); ylim([0, 18]);

subplot(3, 2, 3);
spectrogram(m_cod, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Musica Densa 64 kbps (Ancho de banda y birdies)'); colorbar; caxis([-90, -10]); ylim([0, 18]);

subplot(3, 2, 4);
spectrogram(t_cod, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Transitorio 64 kbps (Atenuacion pre-eco y banda)'); colorbar; caxis([-90, -10]); ylim([0, 18]);

subplot(3, 2, 5);
spectrogram(m_err, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Musica Densa: Senal de Error'); colorbar; caxis([-90, -10]); ylim([0, 18]);

subplot(3, 2, 6);
spectrogram(t_err, hamming(nwin), nov, nfft, fs, 'yaxis');
title('Transitorio: Senal de Error (Pre-eco residual)'); colorbar; caxis([-90, -10]); ylim([0, 18]);

fig_spec_path = fullfile(datos_dir, 'fig_problema6_espectrogramas.png');
saveas(h_fig_spec, fig_spec_path);
close(h_fig_spec);
fprintf('  Figura de espectrogramas guardada en: %s\n\n', fig_spec_path);

%% ----------------------------------------------------------------------
%% (d) Generacion de Estimulos MUSHRA (Referencia, Ancla 3.5 kHz, Propio, LAME)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (d): Preparacion de Estimulos MUSHRA en datos/pruebas_escucha/ ---\n');
prep_mushra_stimuli(datos_dir, mushra_dir, tmp_dir, fs, has_ffmpeg);

%% ----------------------------------------------------------------------
%% (f) Perfilador Oficial de MATLAB (profile) y Factor de Tiempo Real (RTF)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (f): Perfilador Oficial de MATLAB (profile) ---\n');
prof_mp3 = fullfile(tmp_dir, 'prof_mus_128k.mp3');

profile clear;
profile on;
mp3_encode(fullfile(datos_dir, 'musica_densa.wav'), prof_mp3, 128, struct('quiet', true));
mp3_decode(prof_mp3);
profile off;
p_info = profile('info');
ft = p_info.FunctionTable;

nFr_mus = max(1, floor((length(x_mus) - cfg_ref.delay) / 1152));
t_frame_real = (1152 / fs) * 1000; % 26.12 ms

get_time_ms = @(fname) sum([ft(strcmp({ft.FunctionName}, fname)).TotalTime]) * 1000 / nFr_mus;
% En profile TotalTime incluye hijos; restamos hijos directos conocidos para aislar bloques
t_poly_ana = get_time_ms('polyphase_analysis');
t_psy      = get_time_ms('psymodel2');
t_mdct     = get_time_ms('hybrid_mdct') + get_time_ms('alias_reduction');
t_quant_all = get_time_ms('outer_loop');
t_fmt_all   = get_time_ms('format_frame');
t_enc_all   = get_time_ms('mp3_encode');

t_huff_dec = get_time_ms('huffman_decode');
t_imdct    = get_time_ms('alias_reconstruction') + get_time_ms('hybrid_imdct');
t_poly_syn = get_time_ms('polyphase_synthesis');
t_dec_all  = get_time_ms('mp3_decode');
t_dec_other = max(0, t_dec_all - (t_huff_dec + t_imdct + t_poly_syn));

rtf_enc = t_enc_all / t_frame_real;
rtf_dec = t_dec_all / t_frame_real;

fprintf('  Tramas perfiladas: %d (presupuesto tiempo real = %.2f ms/trama)\n', nFr_mus, t_frame_real);
fprintf('  Codificador Total:   %7.2f ms/trama (RTF = %.3f x)\n', t_enc_all, rtf_enc);
fprintf('    - Banco Polifasico Analisis: %6.2f ms\n', t_poly_ana);
fprintf('    - Modelo Psicoacustico II:   %6.2f ms\n', t_psy);
fprintf('    - MDCT + Reduccion Alias:    %6.2f ms\n', t_mdct);
fprintf('    - Lazos Cuant. (outer_loop): %6.2f ms\n', t_quant_all);
fprintf('    - Formateo (format_frame):   %6.2f ms\n', t_fmt_all);
fprintf('  Decodificador Total: %7.2f ms/trama (RTF = %.3f x)\n', t_dec_all, rtf_dec);
fprintf('    - Decodificacion Huffman:    %6.2f ms\n', t_huff_dec);
fprintf('    - Alias Inv. + IMDCT:        %6.2f ms\n', t_imdct);
fprintf('    - Banco Polifasico Sintesis: %6.2f ms\n', t_poly_syn);
fprintf('    - Parseo/Reserva/Otros:      %6.2f ms\n', t_dec_other);

h_fig_prof = figure('Visible', 'off', 'Position', [100, 100, 1050, 500]);
subplot(1, 2, 1);
bar([t_poly_ana, t_psy, t_mdct, t_quant_all, t_fmt_all]); grid on;
set(gca, 'XTickLabel', {'Polifas.', 'Psicoac.', 'MDCT', 'Lazos/Cuant', 'Formato'});
ylabel('Tiempo por Trama (ms)'); title(sprintf('Perfil Codificador (Total %.1f ms, RTF=%.2fx)', t_enc_all, rtf_enc));

subplot(1, 2, 2);
bar([t_huff_dec, t_imdct, t_poly_syn, t_dec_other, t_frame_real]); grid on;
set(gca, 'XTickLabel', {'Huffman', 'IMDCT', 'Sintesis', 'Parseo', 'Limite 26.1ms'});
ylabel('Tiempo por Trama (ms)'); title(sprintf('Perfil Decodificador (Total %.1f ms, RTF=%.2fx)', t_dec_all, rtf_dec));

fig_prof_path = fullfile(datos_dir, 'fig_problema6_perfilador.png');
saveas(h_fig_prof, fig_prof_path);
close(h_fig_prof);
fprintf('  Figura del perfilador guardada en: %s\n', fig_prof_path);

if exist(tmp_dir, 'dir'), rmdir(tmp_dir, 's'); end
fprintf('\n>>> PROBLEMA 6 COMPLETADO EXITOSAMENTE <<<\n');

%% ----------------------------------------------------------------------
%% Funciones Auxiliares
%% ----------------------------------------------------------------------
function [snr_glob, snr_norm, snr_seg, nmr_real, best_d, alpha] = eval_metrics(x_orig, x_rec, ~, cfg, d_hint)
    if nargin < 5 || isempty(d_hint), d_hint = 0; end
    eval_start = min(3000, max(1, floor(0.05 * length(x_orig))));
    max_d = min(1500, length(x_rec) - eval_start - 10000);
    w_len = min(length(x_orig) - eval_start, length(x_rec) - eval_start - max_d);
    s_ref = x_orig(eval_start : eval_start + w_len - 1);

    % Buscar retardo en ventana fija sin sesgo de longitud (priorizar vecindad de d_hint en senales periodicas)
    best_corr = -Inf;
    best_d = d_hint;
    d_grid = 0:max_d;
    corrs = zeros(size(d_grid));
    ref_norm = norm(s_ref) + 1e-18;
    for ii = 1:length(d_grid)
        d = d_grid(ii);
        seg = x_rec(eval_start + d : eval_start + d + w_len - 1);
        corrs(ii) = (s_ref' * seg) / (ref_norm * (norm(seg) + 1e-18));
    end
    [best_corr, idx_m] = max(corrs);
    best_d = d_grid(idx_m);
    if d_hint >= 0 && d_hint <= max_d && corrs(d_hint + 1) >= best_corr - 5e-4
        best_d = d_hint;
    end

    eval_len = min(length(x_orig) - eval_start, length(x_rec) - eval_start - best_d);
    s1 = x_orig(eval_start : eval_start + eval_len - 1);
    s2 = x_rec(eval_start + best_d : eval_start + best_d + eval_len - 1);
    noise_raw = s1 - s2;
    snr_glob = 10 * log10(sum(s1.^2) / max(sum(noise_raw.^2), 1e-18));

    % Compensacion de escala global (LAME aplica 0.95x por defecto anti-clipping)
    alpha = (s1' * s2) / max(s2' * s2, 1e-18);
    noise = s1 - alpha * s2;
    snr_norm = 10 * log10(sum(s1.^2) / max(sum(noise.^2), 1e-18));

    blk_sz = 256;
    n_blks = floor(eval_len / blk_sz);
    seg_snrs = zeros(n_blks, 1);
    valid_seg = false(n_blks, 1);
    for blk = 1:n_blks
        b_i = (blk - 1) * blk_sz + (1:blk_sz);
        e_sig = sum(s1(b_i).^2);
        e_nse = sum(noise(b_i).^2);
        if e_sig > 1e-8
            seg_snrs(blk) = max(-10, min(35, 10 * log10(e_sig / max(e_nse, 1e-18))));
            valid_seg(blk) = true;
        end
    end
    snr_seg = mean(seg_snrs(valid_seg));

    % NMR Perceptual Real [Brandenburg 1987] por particiones vs umbral thr_b de psymodel2
    st_p = mp3_state_init(cfg);
    nFr = floor(eval_len / 1152);
    part = cfg.psy_part_long;
    num_part = size(part, 1);
    nmr_gr = [];
    for fr = 1:nFr
        pcm_ref = get_frame(s1, fr, cfg);
        pcm_err = get_frame(noise, fr, cfg);
        for gr = 1:2
            [psy, st_p] = psymodel2(pcm_ref, gr, st_p, cfg);
            gr_err = pcm_err((gr-1)*576 + (1:576)) * 32768;
            if gr == 1 && fr == 1
                err_buf = [zeros(448, 1); gr_err];
            else
                err_buf = [prev_err_tail; gr_err];
            end
            prev_err_tail = gr_err(end - 447 : end);
            Xe = fft(err_buf .* cfg.hann_1024, 1024);
            en_e = abs(Xe(1:513)).^2;
            db = zeros(num_part, 1);
            li = 1;
            for b = 1:num_part
                nl = part(b, 2);
                db(b) = sum(en_e(li : li + nl - 1));
                li = li + nl;
            end
            % Particiones audibles (eb > Tq) o todas las bandas ponderadas
            ratio_b = db ./ max(psy.thr, 1e-12);
            nmr_gr(end+1) = 10 * log10(mean(ratio_b) + 1e-12); %#ok<AGROW>
        end
    end
    if isempty(nmr_gr)
        nmr_real = NaN;
    else
        nmr_real = mean(nmr_gr);
    end
end

function prep_mushra_stimuli(datos_dir, mushra_dir, tmp_dir, fs, has_ffmpeg)
    target_sigs = {'musica_densa.wav', 'transitorio.wav'};
    for i = 1:numel(target_sigs)
        sf = target_sigs{i};
        stem_name = sf(1:end-4);
        wav_in = fullfile(datos_dir, sf);
        [x, ~] = audioread(wav_in); x = x(:, 1);
        audiowrite(fullfile(mushra_dir, sprintf('%s_referencia.wav', stem_name)), x, fs);

        % Ancla paso-bajo 3.5 kHz (MUSHRA ITU-R BS.1534)
        [b_lp, a_lp] = butter(6, 3500 / (fs / 2));
        x_anchor = filter(b_lp, a_lp, x);
        audiowrite(fullfile(mushra_dir, sprintf('%s_ancla_3k5.wav', stem_name)), x_anchor, fs);

        for br = [64, 128]
            mp3_our = fullfile(tmp_dir, sprintf('mushra_%s_%dk.mp3', stem_name, br));
            mp3_encode(wav_in, mp3_our, br, struct('quiet', true));
            x_our = mp3_decode(mp3_our);
            audiowrite(fullfile(mushra_dir, sprintf('%s_propio_%dk.wav', stem_name, br)), x_our, fs);

            if has_ffmpeg
                mp3_lm = fullfile(tmp_dir, sprintf('mushra_lame_%s_%dk.mp3', stem_name, br));
                wav_lm = fullfile(mushra_dir, sprintf('%s_lame_%dk.wav', stem_name, br));
                system(sprintf('ffmpeg -y -v error -i "%s" -codec:a libmp3lame -b:a %dk "%s"', wav_in, br, mp3_lm));
                system(sprintf('ffmpeg -y -v error -i "%s" "%s"', mp3_lm, wav_lm));
            end
        end
    end
    fprintf('  Estimulos MUSHRA listos en: %s\n', mushra_dir);
end
