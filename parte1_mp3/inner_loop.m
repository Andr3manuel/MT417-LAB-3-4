function [global_gain, is, bits_needed, huff_info, it_count] = inner_loop(xr, scalefac, bit_budget, cfg, use_binary, blockType)
% INNER_LOOP Lazo interno de cuantificacion y ajuste de ganancia global
%
%   [global_gain, is, bits_needed, huff_info, it_count] = inner_loop(xr, scalefac, bit_budget, cfg, use_binary, blockType)
%
%   Entrada:
%     xr:          Vector de 576 coeficientes espectrales MDCT (reordenados si blockType==2)
%     scalefac:    Vector de factores de escala ([22x1] largo o [13x3] corto)
%     bit_budget:  Presupuesto maximo de bits para Huffman del granulo
%     cfg:         Estructura de configuracion y tablas
%     use_binary:  Booleano (true: busqueda binaria, false: busqueda lineal)
%     blockType:   Tipo de bloque (0: Normal, 1: Start, 2: Short, 3: Stop)

if nargin < 5 || isempty(use_binary)
    use_binary = true;
end
if nargin < 6 || isempty(blockType)
    blockType = 0;
end

% Expandir factores de escala a las 576 posiciones
sf_vec = zeros(576, 1);
if blockType == 2
    sfb_s = cfg.sfb_short;
    pos = 1;
    for b = 1:(length(sfb_s) - 1)
        n_w = sfb_s(b + 1) - sfb_s(b);
        for w = 1:3
            sf_vec(pos : pos + n_w - 1) = scalefac(b, w);
            pos = pos + n_w;
        end
    end
else
    sfb_edges = cfg.sfb_long;
    num_sfb = length(sfb_edges) - 1;
    for k = 1:num_sfb
        idx = (sfb_edges(k) + 1) : sfb_edges(k + 1);
        sf_vec(idx) = scalefac(k);
    end
end

if use_binary
    low = 0;
    high = 255;
    best_gain = 255;
    best_is = zeros(576, 1);
    best_bits = Inf;
    [~, ~, best_info] = huffman_encode(best_is, cfg, blockType);
    it_count = 0;

    while low <= high
        it_count = it_count + 1;
        mid = floor((low + high) / 2);

        step = 2^(0.25 * (mid - 210)) * 2.^(-sf_vec);
        val_norm = abs(xr) ./ max(step, 1e-12);
        is_cur = sign(xr) .* round(max(0, val_norm.^(0.75) - 0.0946));

        if max(abs(is_cur)) > 8191
            low = mid + 1;
            continue;
        end

        [~, bits_cur, info_cur] = huffman_encode(is_cur, cfg, blockType);

        if bits_cur <= bit_budget
            best_gain = mid;
            best_is = is_cur;
            best_bits = bits_cur;
            best_info = info_cur;
            high = mid - 1;
        else
            low = mid + 1;
        end
    end

    if isinf(best_bits)
        best_bits = 0;
    end
    global_gain = best_gain;
    is = best_is;
    bits_needed = best_bits;
    huff_info = best_info;
else
    it_count = 0;
    gain = 100;
    is = zeros(576, 1);
    while gain <= 255
        it_count = it_count + 1;
        step = 2^(0.25 * (gain - 210)) * 2.^(-sf_vec);
        val_norm = abs(xr) ./ max(step, 1e-12);
        is = sign(xr) .* round(max(0, val_norm.^(0.75) - 0.0946));

        if max(abs(is)) <= 8191
            [~, bits_needed, huff_info] = huffman_encode(is, cfg, blockType);
            if bits_needed <= bit_budget
                global_gain = gain;
                return;
            end
        end
        gain = gain + 1;
    end
    global_gain = 255;
    [~, bits_needed, huff_info] = huffman_encode(is, cfg, blockType);
end

end
