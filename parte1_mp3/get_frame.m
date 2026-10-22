function pcm = get_frame(x, fr, cfg)
% GET_FRAME Extrae una trama de 1152 muestras de audio PCM
%
%   pcm = get_frame(x, fr, cfg)
%
%   x: Senal de entrada (vector columna o fila)
%   fr: Indice de la trama actual (1, 2, ..., nFr)
%   cfg: Estructura de configuracion

N = cfg.samples_per_frame; % 1152
idx_start = (fr - 1) * N + 1;
idx_end = idx_start + N - 1;

total_len = numel(x);

if idx_end <= total_len
    pcm = x(idx_start:idx_end);
else
    % Relleno con ceros si excede la longitud
    available = max(0, total_len - idx_start + 1);
    pcm = zeros(N, 1);
    if available > 0
        pcm(1:available) = x(idx_start:end);
    end
end

pcm = pcm(:); % Garantizar vector columna

end
