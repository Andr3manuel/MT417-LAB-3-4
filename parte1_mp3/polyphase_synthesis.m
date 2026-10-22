function [pcm_rec, st] = polyphase_synthesis(S, st, cfg)
% POLYPHASE_SYNTHESIS Banco de filtros polifasico de sintesis MPEG-1 Layer III
%
%   [pcm_rec, st] = polyphase_synthesis(S, st, cfg)
%
%   Entrada:
%     S:   Matriz de 18 x 32 muestras de subbanda (por granulo) o vector de 32 subbandas
%     st:  Estructura de estados (contiene st.fifo_syn de 1024 elementos)
%     cfg: Estructura de configuracion (contiene matriz N y ventana D)
%
%   Salida:
%     pcm_rec: Muestras PCM reconstruidas (576 x 1 si S es 18x32, o 32x1 si S es 1x32)
%     st:      Estructura de estados actualizada

if size(S, 2) == 32 && size(S, 1) == 18
    num_sub_blocks = 18;
elseif numel(S) == 32
    num_sub_blocks = 1;
    S = reshape(S, 1, 32);
else
    error('S debe tener dimension 18x32 o 1x32.');
end

pcm_rec = zeros(num_sub_blocks * 32, 1);

for s = 1:num_sub_blocks
    S_sub = S(s, :).'; % 32 x 1
    
    % 1. Modulacion matricial de sintesis: V = N * S_sub (64 x 1)
    V = cfg.N * S_sub;
    
    % 2. Desplazamiento de la FIFO de 1024 muestras
    st.fifo_syn(65:1024) = st.fifo_syn(1:960);
    st.fifo_syn(1:64) = V;
    
    % 3. Construccion del vector U de 512 muestras
    U = zeros(512, 1);
    for j = 0:7
        U(j*64 + (1:32))      = st.fifo_syn(j*128 + (1:32));
        U(j*64 + 32 + (1:32)) = st.fifo_syn(j*128 + 96 + (1:32));
    end
    
    % 4. Enventanado con los coeficientes D[i] de sintesis de la norma
    W = U .* cfg.D;
    
    % 5. Sumas parciales para reconstruir 32 muestras PCM
    x_block = zeros(32, 1);
    for j = 1:32
        % k = 0..15 -> j + 32*k
        k_indices = j + 32 * (0:15);
        x_block(j) = sum(W(k_indices));
    end
    
    idx_out = (s - 1) * 32 + 1;
    pcm_rec(idx_out : idx_out + 31) = x_block;
end

end
