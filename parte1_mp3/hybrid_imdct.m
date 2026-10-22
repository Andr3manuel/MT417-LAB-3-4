function [S, st] = hybrid_imdct(xr, blockType, st, cfg)
% HYBRID_IMDCT Transformada Coseno Discreta Modificada Inversa (MPEG-1 Layer III)
%
%   [S, st] = hybrid_imdct(xr, blockType, st, cfg)
%
%   Entrada:
%     xr:        Vector de 576 coeficientes espectrales
%     blockType: Tipo de bloque (0: Normal, 1: Start, 2: Short, 3: Stop)
%     st:        Estructura de estados (contiene st.imdct_prev de 32 x 18)
%     cfg:       Estructura de configuracion
%
%   Salida:
%     S:  Matriz de 18 x 32 muestras de subbanda reconstruidas
%     st: Estructura de estados actualizada

if nargin < 2 || isempty(blockType)
    blockType = 0;
end

% 1. Ventanas de sintesis IMDCT
w0 = sin(pi / 36 * ((0:35)' + 0.5));

w1 = zeros(36, 1);
w1(1:18)  = sin(pi / 36 * ((0:17)' + 0.5));
w1(19:24) = 1.0;
w1(25:30) = sin(pi / 12 * ((0:5)' + 0.5 + 6));
w1(31:36) = 0.0;

w2 = sin(pi / 12 * ((0:11)' + 0.5));

w3 = zeros(36, 1);
w3(1:6)   = 0.0;
w3(7:12)  = sin(pi / 12 * ((0:5)' + 0.5));
w3(13:18) = 1.0;
w3(19:36) = sin(pi / 36 * ((18:35)' + 0.5));

windows = {w0, w1, w2, w3};
current_win = windows{blockType + 1};

% Matrices de coseno IMDCT (Normalizacion ISO dist10: ganancia unitaria)
n_l = (0:35)';
k_l = (0:17);
cos_imdct_l = cos(pi / 72 * (2*n_l + 19) .* (2*k_l + 1));

n_s = (0:11)';
m_s = (0:5);
cos_imdct_s = cos(pi / 24 * (2*n_s + 7) .* (2*m_s + 1));

S = zeros(18, 32);

for band = 1:32
    idx_start = (band - 1) * 18 + 1;
    xr_band = xr(idx_start : idx_start + 17);
    
    if blockType == 2
        % Bloques cortos: 3 ventanas de 12 muestras solapadas por 6 muestras
        raw_short = zeros(36, 1);
        for l = 0:2
            % Desentrelazar coeficientes
            X_s = zeros(6, 1);
            for m_idx = 0:5
                X_s(m_idx + 1) = xr_band(3 * m_idx + l + 1);
            end
            y_s = (cos_imdct_s * X_s) .* w2;
            shift = l * 6 + 6;
            raw_short(shift + (1:12)) = raw_short(shift + (1:12)) + y_s;
        end
        y_win = raw_short;
    else
        % Bloques largos
        y_raw = cos_imdct_l * xr_band;
        y_win = y_raw .* current_win;
    end
    
    % Solapamiento y suma con la segunda mitad del bloque previo
    S(:, band) = y_win(1:18) + st.imdct_prev(band, :).';
    
    % Guardar la segunda mitad para el proximo granulo
    st.imdct_prev(band, :) = y_win(19:36).';
end

% 2. Inversion de signo de muestras impares en subbandas impares
for band = 1:32
    if mod(band - 1, 2) == 1
        for k = 1:18
            if mod(k - 1, 2) == 1
                S(k, band) = -S(k, band);
            end
        end
    end
end

end
