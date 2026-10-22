function [global_gain, is, bits_needed, huff_info, it_count] = inner_loop(xr, scalefac, bit_budget, cfg, use_binary)
% INNER_LOOP Lazo interno de cuantificacion y ajuste de ganancia global
%
%   [global_gain, is, bits_needed, huff_info, it_count] = inner_loop(xr, scalefac, bit_budget, cfg, use_binary)
%
%   Entrada:
%     xr:          Vector de 576 coeficientes espectrales MDCT
%     scalefac:    Vector de factores de escala por banda sfb
%     bit_budget:  Presupuesto maximo de bits para el granulo
%     cfg:         Estructura de configuracion y tablas
%     use_binary:  Booleano (true: busqueda binaria, false: busqueda lineal)
%
%   Salida:
%     global_gain: Ganancia global optima [0, 255]
%     is:          Coeficientes cuantificados enteros
%     bits_needed: Numero de bits consumidos por Huffman
%     huff_info:   Metadatos de codificacion
%     it_count:    Numero de iteraciones realizadas

if nargin < 5
    use_binary = true;
end

sfb_edges = cfg.sfb_long;
num_sfb = length(sfb_edges) - 1;

% Expandir factores de escala a las 576 posiciones
sf_vec = zeros(576, 1);
for k = 1:num_sfb
    idx = (sfb_edges(k) + 1) : sfb_edges(k + 1);
    sf_vec(idx) = scalefac(k);
end

if use_binary
    % Busqueda binaria en el rango de global_gain [0, 255]
    low = 0;
    high = 255;
    best_gain = 255;
    best_is = zeros(576, 1);
    best_bits = Inf;
    best_info = [];
    it_count = 0;
    
    while low <= high
        it_count = it_count + 1;
        mid = floor((low + high) / 2);
        
        % Cuantificar con mid
        step = 2^(0.25 * (mid - 210)) * 2.^(-sf_vec);
        val_norm = abs(xr) ./ max(step, 1e-12);
        is_cur = sign(xr) .* round(max(0, val_norm.^(0.75) - 0.0946));
        
        % Restriccion norma ISO: ningun coeficiente debe exceder 8191
        if max(abs(is_cur)) > 8191
            % Ganancia demasiado baja (paso muy pequeno), forzar aumento de ganancia
            low = mid + 1;
            continue;
        end
        
        [~, bits_cur, info_cur] = huffman_encode(is_cur, cfg);
        
        if bits_cur <= bit_budget
            % Cabe en el presupuesto: intentar ganancia menor (mayor fidelidad)
            best_gain = mid;
            best_is = is_cur;
            best_bits = bits_cur;
            best_info = info_cur;
            high = mid - 1;
        else
            % Excede el presupuesto: aumentar ganancia para reducir bits
            low = mid + 1;
        end
    end
    
    global_gain = best_gain;
    is = best_is;
    bits_needed = best_bits;
    huff_info = best_info;
    
else
    % Busqueda lineal comenzando en estimacion analitica o 210
    it_count = 0;
    gain = 100;
    while gain <= 255
        it_count = it_count + 1;
        step = 2^(0.25 * (gain - 210)) * 2.^(-sf_vec);
        val_norm = abs(xr) ./ max(step, 1e-12);
        is = sign(xr) .* round(max(0, val_norm.^(0.75) - 0.0946));
        
        if max(abs(is)) <= 8191
            [~, bits_needed, huff_info] = huffman_encode(is, cfg);
            if bits_needed <= bit_budget
                global_gain = gain;
                return;
            end
        end
        gain = gain + 1;
    end
    global_gain = 255;
    [~, bits_needed, huff_info] = huffman_encode(is, cfg);
end

end
