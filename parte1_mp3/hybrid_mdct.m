function [xr, st] = hybrid_mdct(S, blockType, st, cfg)
% HYBRID_MDCT Transformada Coseno Discreta Modificada Hibrida (MPEG-1 Layer III)
%
%   [xr, st] = hybrid_mdct(S, blockType, st, cfg)
%
%   Entrada:
%     S:         Matriz de 18 x 32 muestras de subbanda del banco polifasico
%     blockType: Tipo de bloque (0: Normal, 1: Start, 2: Short, 3: Stop)
%     st:        Estructura de estados (contiene st.mdct_prev de 32 x 18)
%     cfg:       Estructura de configuracion
%
%   Salida:
%     xr: Vector de 576 coeficientes espectrales de frecuencia
%     st: Estructura de estados actualizada con las muestras actuales de subbanda

if nargin < 2 || isempty(blockType)
    blockType = 0;
end

% 1. Inversion de signo de muestras impares en subbandas impares
%    Debido al diezmado por 32 en el banco polifasico, el espectro de las
%    subbandas impares esta invertido en frecuencia. La inversion de signo
%    corrige dicha reflexion espectral.
S_corr = S;
for band = 1:32
    if mod(band - 1, 2) == 1 % Subbanda impar (en 0-based: 1, 3, 5...)
        for k = 1:18
            if mod(k - 1, 2) == 1 % Muestra impar
                S_corr(k, band) = -S_corr(k, band);
            end
        end
    end
end

% 2. Precomputo de ventanas MDCT
% Ventana normal (tipo 0)
w0 = sin(pi / 36 * ((0:35)' + 0.5));

% Ventana inicio / start (tipo 1)
w1 = zeros(36, 1);
w1(1:18)  = sin(pi / 36 * ((0:17)' + 0.5));
w1(19:24) = 1.0;
w1(25:30) = sin(pi / 12 * ((0:5)' + 0.5 + 6)); % Cae con seno de 12
w1(31:36) = 0.0;

% Ventana corta (tipo 2)
w2 = sin(pi / 12 * ((0:11)' + 0.5));

% Ventana parada / stop (tipo 3)
w3 = zeros(36, 1);
w3(1:6)   = 0.0;
w3(7:12)  = sin(pi / 12 * ((0:5)' + 0.5));     % Sube con seno de 12
w3(13:18) = 1.0;
w3(19:36) = sin(pi / 36 * ((18:35)' + 0.5));

windows = {w0, w1, w2, w3};
current_win = windows{blockType + 1};

% Matrices de coseno MDCT (Normalizacion ISO dist10: dividido por N/4)
% Bloque largo (N = 18, entrada 2N = 36, N/4 = 9)
n_l = (0:35);
k_l = (0:17)';
cos_l = cos(pi / 72 * (2*n_l + 19) .* (2*k_l + 1)) / 9;

% Bloque corto (N = 6, entrada 2N = 12, N/4 = 3)
n_s = (0:11);
m_s = (0:5)';
cos_s = cos(pi / 24 * (2*n_s + 7) .* (2*m_s + 1)) / 3;

% 3. Aplicar MDCT por subbanda (32 subbandas x 18 = 576 coeficientes)
xr = zeros(576, 1);

for band = 1:32
    % Concatenar 18 muestras del granulo previo + 18 muestras actuales
    mdct_in = [st.mdct_prev(band, :).'; S_corr(:, band)];
    
    if blockType == 2
        % Bloques cortos: 3 transformadas de 12 muestras
        % Muestras enventanadas a intervalos de 6 muestras con desplazamiento de 6
        xr_band = zeros(18, 1);
        for l = 0:2
            in_short = mdct_in(l * 6 + 6 + (1:12));
            win_short_in = in_short .* w2;
            X_s = cos_s * win_short_in; % 6 x 1
            % Reordenamiento / entrelazado segun norma: 3 * m + l
            for m_idx = 0:5
                xr_band(3 * m_idx + l + 1) = X_s(m_idx + 1);
            end
        end
    else
        % Bloques largos (Normal, Start, Stop)
        win_in = mdct_in .* current_win;
        xr_band = cos_l * win_in; % 18 x 1
    end
    
    idx_start = (band - 1) * 18 + 1;
    xr(idx_start : idx_start + 17) = xr_band;
end

% 4. Actualizar estado previo para el siguiente granulo
st.mdct_prev = S_corr.';

end
