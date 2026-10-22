function [S, st] = polyphase_analysis(pcm, gr, st, cfg)
% POLYPHASE_ANALYSIS Banco de filtros polifasico de analisis MPEG-1 Layer III
%
%   [S, st] = polyphase_analysis(pcm, gr, st, cfg)
%
%   Entrada:
%     pcm: Trama de 1152 muestras PCM
%     gr:  Indice de granulo (1 o 2)
%     st:  Estructura de estados (contiene st.fifo_ana de 512 muestras)
%     cfg: Estructura de configuracion (contiene tablas C y matriz M)
%
%   Salida:
%     S:  Matriz de 18 x 32 muestras de subbanda para el granulo
%     st: Estructura de estados actualizada

% Seleccionar las 576 muestras correspondientes al granulo
if gr == 1
    gr_pcm = pcm(1:576);
elseif gr == 2
    gr_pcm = pcm(577:1152);
else
    error('El indice de granulo debe ser 1 o 2.');
end

% Preasignar matriz de salida: 18 iteraciones x 32 subbandas
S = zeros(18, 32);

for s = 1:18
    % 1. Extraer 32 nuevas muestras PCM
    idx_start = (s - 1) * 32 + 1;
    x_new = gr_pcm(idx_start : idx_start + 31);
    
    % 2. Actualizar memoria FIFO de 512 posiciones (desplazamiento e insercion invertida)
    st.fifo_ana(33:512) = st.fifo_ana(1:480);
    st.fifo_ana(1:32) = x_new(32:-1:1);
    
    % 3. Enventanado con los coeficientes C[i] de la norma
    Z = cfg.C .* st.fifo_ana;
    
    % 4. Sumas parciales de 64 muestras: Y[k] = sum_{j=0..7} Z[k + 64j]
    Y = sum(reshape(Z, 64, 8), 2);
    
    % 5. Modulacion coseno: S[m] = sum_{k=0..63} M[m][k] * Y[k]
    % cfg.M es de dimensiones 32 x 64, Y es de 64 x 1 -> S_sub es 32 x 1
    S_sub = cfg.M * Y;
    
    % Almacenar fila en la matriz de subbandas
    S(s, :) = S_sub.';
end

end
