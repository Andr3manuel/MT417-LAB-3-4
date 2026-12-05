%% TEST_PROBLEMA5 - Validacion de Formateo, CRC-16, FFmpeg y Errores BER
% Resuelve y valida los incisos (a), (b), (c) y (d) del Problema 5 (MT417).

clear; close all; clc;
fprintf('=================================================================\n');
fprintf('MT417 - PROBLEMA 5: FORMATEO DEL FLUJO, DECODIFICADOR Y ROBUSTEZ\n');
fprintf('=================================================================\n\n');

this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');
cfg = mp3_config(44100, 128);

%% ----------------------------------------------------------------------
%% (a) Regla de Padding y Verificacion CRC-16 (x^16 + x^15 + x^2 + 1)
%% ----------------------------------------------------------------------
fprintf('--- Inciso (a): Regla de Padding y CRC-16 Opcional ---\n');
bitrates = [64, 96, 128, 192];
fs = 44100;
fprintf('  Tasa (kbps) | Slots Teoricos | Base (bytes) | Fraccion Padding\n');
for r = bitrates
    slots = 144 * r * 1000 / fs;
    fprintf('  %11d | %14.3f | %12d | %16.4f\n', r, slots, floor(slots), slots - floor(slots));
end

% Validar CRC-16 con archivo dedicado
wav_in = fullfile(datos_dir, 'tono_puro.wav');
mp3_crc = fullfile(datos_dir, 'tmp_tono_crc_128k.mp3');
mp3_encode(wav_in, mp3_crc, 128, struct('use_crc', true, 'quiet', true));
[~, st_crc] = mp3_decode(mp3_crc);
assert(st_crc.crc_checked > 0 && st_crc.crc_errors == 0, 'CRC-16 valido debe pasar sin errores.');
fprintf('  Verificacion CRC-16 (sin error): %d tramas verificadas, %d errores.\n', ...
    st_crc.crc_checked, st_crc.crc_errors);
if exist(mp3_crc, 'file'), delete(mp3_crc); end

%% ----------------------------------------------------------------------
%% (b, c) Comparacion con Reconstruccion Local e Interoperabilidad FFmpeg
%% ----------------------------------------------------------------------
fprintf('\n--- Incisos (b, c): Reconstruccion Local vs Decodificador y FFmpeg ---\n');
mp3_out = fullfile(datos_dir, 'salida_tono_128k.mp3');
wav_out = fullfile(datos_dir, 'reconstruido_tono_128k.wav');

local_rec = mp3_encode(wav_in, mp3_out, 128, struct('return_local_rec', true));
[x_rec, dec_stats] = mp3_decode(mp3_out, wav_out);

n_cmp = min(length(local_rec), length(x_rec));
diff_local = local_rec(1:n_cmp) - x_rec(1:n_cmp);
max_abs_err = max(abs(diff_local));
rms_err = sqrt(mean(diff_local.^2));
fprintf('  Tramas decodificadas: %d\n', dec_stats.frames);
fprintf('  Error max |local - decoder|: %.3e | Error RMS: %.3e\n', max_abs_err, rms_err);
assert(max_abs_err < 1e-6, 'El decodificador debe coincidir con la reconstruccion local.');

[x_orig, fs_orig] = audioread(wav_in);
x_orig = x_orig(:, 1);
assert(fs_orig == cfg.fs, 'La frecuencia de muestreo no coincide.');
d_nominal = 1057;
eval_start = 3000;
eval_len = min([25000, length(x_orig) - eval_start + 1, length(x_rec) - eval_start - d_nominal]);
s_orig = x_orig(eval_start : eval_start + eval_len - 1);
best_snr = -Inf; best_d = d_nominal;
for d_try = (d_nominal - 25) : (d_nominal + 25)
    i0 = eval_start + d_try;
    if i0 + eval_len - 1 <= length(x_rec)
        cand = x_rec(i0 : i0 + eval_len - 1);
        snr_try = 10 * log10(sum(s_orig.^2) / max(sum((s_orig - cand).^2), eps));
        if snr_try > best_snr, best_snr = snr_try; best_d = d_try; end
    end
end
fprintf('  SNR frente al original a 128 kbit/s: %.2f dB (retardo %d muestras)\n', best_snr, best_d);

% Interoperabilidad con FFmpeg
[ff_status, ff_out] = system(sprintf('ffmpeg -v error -i "%s" -f null -', mp3_out));
if ff_status == 0 && isempty(strtrim(ff_out))
    fprintf('  Validacion FFmpeg (salida_tono_128k.mp3): SIN ERRORES (exit=0)\n\n');
else
    fprintf('  Validacion FFmpeg (exit=%d): %s\n\n', ff_status, strtrim(ff_out));
end

%% ----------------------------------------------------------------------
%% (d) Inyeccion de BER solo en main_data (10^-5 y 10^-4) y Grafica
%% ----------------------------------------------------------------------
fprintf('--- Inciso (d): Errores BER solo en main_data ---\n');
fid = fopen(mp3_out, 'r');
raw_bytes = fread(fid, Inf, 'uint8=>uint8');
fclose(fid);
raw_bits = zeros(8 * numel(raw_bytes), 1);
for k = 1:numel(raw_bytes)
    raw_bits((k - 1)*8 + (1:8)) = bitget(raw_bytes(k), 8:-1:1)';
end

main_data_mask = false(size(raw_bits));
ptr = 1; frame_count = 0;
br_kbps = [0 32 40 48 56 64 80 96 112 128 160 192 224 256 320];
fs_table = [44100 48000 32000];
while ptr + 31 <= numel(raw_bits)
    while ptr + 10 <= numel(raw_bits) && ~all(raw_bits(ptr:ptr+10) == 1), ptr = ptr + 1; end
    if ptr + 31 > numel(raw_bits), break; end
    h = raw_bits(ptr : ptr + 31);
    br_idx = sum(h(17:20)' .* [8 4 2 1]);
    fs_idx = sum(h(21:22)' .* [2 1]);
    if br_idx < 1 || br_idx > 14 || fs_idx > 2, ptr = ptr + 1; continue; end
    frame_bytes = floor(144 * br_kbps(br_idx + 1) * 1000 / fs_table(fs_idx + 1) + h(23));
    frame_end = ptr + 8 * frame_bytes - 1;
    crc_bits = 16 * double(h(16) == 0);
    data_start = ptr + 32 + crc_bits + 136;
    if frame_end > numel(raw_bits), break; end
    if data_start <= frame_end, main_data_mask(data_start : frame_end) = true; end
    frame_count = frame_count + 1;
    ptr = frame_end + 1;
end
assert(frame_count > 0 && any(main_data_mask), 'No se encontraron tramas MPEG validas para BER.');
main_positions = find(main_data_mask);

ber_list = [1e-5, 1e-4];
snr_ber = zeros(size(ber_list));
x_ber_rec = cell(size(ber_list));
rng(456);
for k = 1:numel(ber_list)
    corrupted_bits = raw_bits;
    num_errors = max(1, round(ber_list(k) * numel(main_positions)));
    chosen = main_positions(randperm(numel(main_positions), num_errors));
    corrupted_bits(chosen) = 1 - corrupted_bits(chosen);
    corrupted_bytes = pack_bits_msb(corrupted_bits);
    corrupt_path = fullfile(datos_dir, sprintf('corrupt_ber_%.0e.mp3', ber_list(k)));
    fid = fopen(corrupt_path, 'w');
    fwrite(fid, corrupted_bytes, 'uint8');
    fclose(fid);

    try
        x_bad = mp3_decode(corrupt_path);
        i0 = eval_start + best_d;
        n = max(0, min([eval_len, length(x_bad) - i0 + 1, length(x_orig) - eval_start + 1]));
        if n > 0
            s_bad = x_bad(i0 : i0 + n - 1);
            err = s_orig(1:n) - s_bad;
            snr_ber(k) = 10 * log10(sum(s_orig(1:n).^2) / max(sum(err.^2), eps));
        else
            s_bad = zeros(eval_len, 1);
            snr_ber(k) = NaN;
        end
    catch ME
        warning('Error al decodificar BER %.0e: %s', ber_list(k), ME.message);
        s_bad = zeros(eval_len, 1);
        snr_ber(k) = NaN;
    end
    x_ber_rec{k} = s_bad;
    fprintf('  BER %.0e: %d bits alterados en main_data | SNR = %.2f dB\n', ...
        ber_list(k), num_errors, snr_ber(k));
end
fprintf('  Tramas examinadas: %d | Bits elegibles (main_data): %d\n', frame_count, numel(main_positions));

h_fig_ber = figure('Visible', 'off', 'Position', [100, 100, 1000, 600]);
t_ms = (0:499)' / cfg.fs * 1000;
subplot(3, 1, 1);
plot(t_ms, s_orig(1:500), 'k-', 'LineWidth', 1.2); grid on;
title('Senal Original (Sin Ruido de Canal)'); ylabel('Amplitud');

subplot(3, 1, 2);
plot(t_ms, x_ber_rec{1}(1:500), 'b-', 'LineWidth', 1.0); grid on;
title(sprintf('Decodificacion con BER = 10^{-5} solo en main\\_data (SNR = %.2f dB)', snr_ber(1))); ylabel('Amplitud');

subplot(3, 1, 3);
plot(t_ms, x_ber_rec{2}(1:500), 'r-', 'LineWidth', 1.0); grid on;
title(sprintf('Decodificacion con BER = 10^{-4} solo en main\\_data (SNR = %.2f dB)', snr_ber(2)));
xlabel('Tiempo (ms)'); ylabel('Amplitud');

fig_ber_path = fullfile(datos_dir, 'fig_problema5_errores_bits.png');
saveas(h_fig_ber, fig_ber_path);
close(h_fig_ber);
fprintf('  Figura de errores de bit guardada en: %s\n', fig_ber_path);
fprintf('\n>>> PROBLEMA 5 COMPLETADO EXITOSAMENTE <<<\n');
