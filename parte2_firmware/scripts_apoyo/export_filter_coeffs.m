%% MT417 - Laboratorio 3-4 (Problema 8d)
% Diseno de filtro paso-bajo FIR orden N=64 (Hamming, fc=4 kHz) y biquad
% Butterworth de 2.o orden (fc=4 kHz, fs=16 kHz). Compara magnitud, fase y
% retardo de grupo, y exporta los coeficientes en float32 a filter_coeffs.h
% (alineado a 16 bytes y relleno a 68 taps para dsps_fir_f32_aes3 en ESP32-S3).

function export_filter_coeffs()
    scriptDir = fileparts(mfilename('fullpath'));
    outHeader = fullfile(scriptDir, '..', 'mt417_audio_dsp', 'filter_coeffs.h');

    N = 64;          % Orden 64 -> 65 taps reales
    TAPS_PAD = 68;   % Multiplo de 4 exigido por dsps_fir_f32_aes3 en ESP32-S3
    fc = 4000;
    rates = [16000, 22050, 44100];

    % 1) FIR orden N=64 con ventana de Hamming para las 3 frecuencias del sistema
    h_fir = zeros(numel(rates), TAPS_PAD);
    n = (0:N)';
    win = 0.54 - 0.46 * cos(2 * pi * n / N);
    for r = 1:numel(rates)
        fs = rates(r);
        wc = 2 * fc / fs; % Frecuencia normalizada (Nyquist = 1)
        m = n - N / 2;
        h_ideal = wc * sinc(wc * m);
        h = h_ideal .* win;
        h = h / sum(h); % Ganancia DC unitaria
        h_fir(r, 1:N+1) = h';
    end

    % 2) Biquad Butterworth paso-bajo de 2.o orden (fc=4 kHz, fs=16 kHz)
    % Transformacion bilineal con predistorsion: K = tan(pi * fc / fs)
    fs16 = 16000;
    K = tan(pi * fc / fs16);
    Q = 1 / sqrt(2);
    norm = 1 / (1 + K / Q + K^2);
    b0 = K^2 * norm;
    b1 = 2 * b0;
    b2 = b0;
    a1 = 2 * (K^2 - 1) * norm;
    a2 = (1 - K / Q + K^2) * norm;
    biquad16 = [b0, b1, b2, a1, a2];

    % 3) Comparacion grafica a fs = 16 kHz (Magnitud, Fase y Retardo de Grupo)
    [Hf, f] = freqz(h_fir(1, 1:N+1), 1, 2048, fs16);
    [Hi, ~] = freqz([b0 b1 b2], [1 a1 a2], 2048, fs16);
    [gf, fg] = grpdelay(h_fir(1, 1:N+1), 1, 1024, fs16);
    [gi, ~]  = grpdelay([b0 b1 b2], [1 a1 a2], 1024, fs16);

    fig = figure('Name', 'Problema 8d: FIR N=64 vs Biquad Butterworth', 'Color', 'w');
    subplot(3,1,1);
    plot(f, 20*log10(abs(Hf)+1e-12), 'b', 'LineWidth', 1.3); hold on;
    plot(f, 20*log10(abs(Hi)+1e-12), 'r--', 'LineWidth', 1.3);
    grid on; ylim([-90 5]); ylabel('Magnitud [dB]');
    title('Comparacion FIR N=64 (Hamming) vs IIR Butterworth 2.o orden (f_c=4 kHz, f_s=16 kHz)');
    legend('FIR N=64 (Hamming)', 'IIR Butterworth 2.o orden', 'Location', 'southwest');

    subplot(3,1,2);
    plot(f, unwrap(angle(Hf))*180/pi, 'b', 'LineWidth', 1.2); hold on;
    plot(f, unwrap(angle(Hi))*180/pi, 'r--', 'LineWidth', 1.2);
    grid on; ylabel('Fase [grados]');

    subplot(3,1,3);
    plot(fg, gf, 'b', 'LineWidth', 1.2); hold on;
    plot(fg, gi, 'r--', 'LineWidth', 1.2);
    grid on; xlabel('Frecuencia [Hz]'); ylabel('Retardo de grupo [muestras]');
    legend('FIR (constante = 32 muestras)', 'IIR Butterworth (no lineal)');

    figOut = fullfile(scriptDir, '..', '..', 'datos', 'mediciones_parte2', 'fig_problema8d_fir_vs_iir.png');
    if ~exist(fileparts(figOut), 'dir'), mkdir(fileparts(figOut)); end
    exportgraphics(fig, figOut, 'Resolution', 200);

    % 4) Exportar cabecera C en precision simple (float32)
    fid = fopen(outHeader, 'w');
    fprintf(fid, '#pragma once\n#include <stddef.h>\n\n');
    fprintf(fid, '// Generado por parte2_firmware/scripts_apoyo/export_filter_coeffs.m (Prob. 8d)\n');
    fprintf(fid, '// FIR paso-bajo orden N=64 (65 taps Hamming, fc=4 kHz) rellenado con 3 ceros a 68 taps\n');
    fprintf(fid, '// para cumplir alineacion de 16 bytes y longitud multiplo de 4 en dsps_fir_f32_aes3.\n\n');
    fprintf(fid, 'static constexpr int FIR_LPF64_ORDER = 64;\n');
    fprintf(fid, 'static constexpr int FIR_LPF64_TAPS  = %d;\n\n', TAPS_PAD);

    names = {'kFirLpf64_16k', 'kFirLpf64_22k', 'kFirLpf64_44k'};
    for r = 1:numel(rates)
        fprintf(fid, 'alignas(16) static float %s[FIR_LPF64_TAPS] = {\n', names{r});
        for k = 1:TAPS_PAD
            if mod(k-1, 4) == 0, fprintf(fid, '    '); end
            fprintf(fid, '% .9ef', single(h_fir(r, k)));
            if k < TAPS_PAD, fprintf(fid, ','); end
            if mod(k, 4) == 0 || k == TAPS_PAD, fprintf(fid, '\n'); else, fprintf(fid, ' '); end
        end
        fprintf(fid, '};\n\n');
    end

    fprintf(fid, '// Biquad paso-bajo Butterworth 2.o orden (fc=4 kHz, fs=16 kHz): {b0, b1, b2, a1, a2}\n');
    fprintf(fid, 'static const float kButterLpf2_16k[5] = {\n');
    fprintf(fid, '    %.9ef, %.9ef, %.9ef, %.9ef, %.9ef\n};\n', single(biquad16));
    fclose(fid);

    fprintf('[OK] Exportado %s y figura %s\n', outHeader, figOut);
end
