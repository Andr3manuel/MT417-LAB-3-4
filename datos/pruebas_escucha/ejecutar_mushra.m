%% EJECUTAR_MUSHRA - Protocolo Interactivo Simplificado MUSHRA (ITU-R BS.1534)
% Uso: ejecutar en MATLAB con audifonos para registrar >= 5 oyentes reales.
% Los estimulos se generan automaticamente al correr parte1_mp3/test_problema6.m.

clear; clc;
mushra_dir = fileparts(mfilename('fullpath'));
csv_path = fullfile(mushra_dir, 'resultados_mushra.csv');

signals = {'musica_densa', 'transitorio'};
conditions = {'referencia', 'propio_128k', 'lame_128k', 'propio_64k', 'lame_64k', 'ancla_3k5'};
cond_labels = {'Ref. Oculta', 'Propio 128k', 'LAME 128k', 'Propio 64k', 'LAME 64k', 'Ancla 3.5 kHz'};

oyente = input('Nombre o ID del oyente (ej. Oyente_1): ', 's');
if isempty(strtrim(oyente))
    error('Debe ingresar un identificador de oyente.');
end

rows = {};
rng('shuffle');
for s = 1:numel(signals)
    sig = signals{s};
    ref_file = fullfile(mushra_dir, sprintf('%s_referencia.wav', sig));
    [x_ref, fs] = audioread(ref_file);
    fprintf('\n=== Evaluando senal: %s ===\n', sig);
    fprintf('Reproduciendo REFERENCIA conocida...\n');
    soundsc(x_ref, fs);
    pause(length(x_ref)/fs + 0.5);

    order = randperm(numel(conditions));
    scores = zeros(1, numel(conditions));
    for k = 1:numel(order)
        c_idx = order(k);
        wav_c = fullfile(mushra_dir, sprintf('%s_%s.wav', sig, conditions{c_idx}));
        [xc, fsc] = audioread(wav_c);
        fprintf('  Estimulo ciego %d/%d...\n', k, numel(order));
        soundsc(xc, fsc);
        sc = input('  Puntuacion MUSHRA [0-100] (80-100 Excelente, 60-80 Bueno, <20 Malo): ');
        scores(c_idx) = max(0, min(100, sc));
    end
    rows(end+1, :) = [{oyente, sig}, num2cell(scores)]; %#ok<SAGROW>
end

T_new = cell2table(rows, 'VariableNames', [{'Oyente', 'Senal'}, conditions]);
if exist(csv_path, 'file')
    T_all = [readtable(csv_path); T_new];
else
    T_all = T_new;
end
writetable(T_all, csv_path);
fprintf('\nResultados guardados en: %s (Total filas: %d)\n', csv_path, height(T_all));

% Graficar resumen si hay registros suficientes
if height(T_all) >= 2
    h = figure('Visible', 'off', 'Position', [100, 100, 950, 500]);
    M = table2array(T_all(:, conditions));
    means = mean(M, 1);
    cis = 1.96 * std(M, 0, 1) / sqrt(size(M, 1));
    bar(means); hold on;
    errorbar(1:numel(conditions), means, cis, 'k.', 'LineWidth', 1.5);
    set(gca, 'XTickLabel', cond_labels);
    ylabel('Puntuacion MUSHRA (0-100)');
    title(sprintf('Evaluacion Subjetiva MUSHRA (N=%d evaluaciones)', size(M, 1)));
    ylim([0, 105]); grid on;
    saveas(h, fullfile(mushra_dir, 'fig_mushra_resumen.png'));
    close(h);
end
