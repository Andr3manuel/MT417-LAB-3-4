function [ix, bit_ptr] = huffman_decode(bits, info, cfg)
% HUFFMAN_DECODE Decodificador de Huffman para MPEG-1 Layer III
%
%   [ix, bit_ptr] = huffman_decode(bits, info, cfg)
%
%   Entrada:
%     bits: Vector binario de bits de Huffman
%     info: Estructura de informacion lateral (big_values, count1, table_select, etc.)
%     cfg:  Estructura de configuracion y tablas normativas
%
%   Salida:
%     ix:      Vector de 576 coeficientes cuantificados reconstruidos
%     bit_ptr: Puntero de bits consumidos

ix = zeros(576, 1);
bits = double(bits(:));
bit_ptr = 1;
total_bits = length(bits);

if info.big_values == 0 && info.count1 == 0
    return;
end

% 1. Decodificar big_values en las 3 regiones
reg0_end = 0; if isfield(info, 'reg0_end'), reg0_end = info.reg0_end; end
reg1_end = 0; if isfield(info, 'reg1_end'), reg1_end = info.reg1_end; end
reg_limits = [reg0_end, reg1_end, info.big_values * 2];
reg_tables = info.table_select;

pair_start = 1;
for r = 1:3
    reg_end = reg_limits(r);
    tab = reg_tables(r);
    
    if tab > 0 && pair_start <= reg_end
        xl = double(cfg.huff_xlen(tab + 1));
        yl = double(cfg.huff_ylen(tab + 1));
        linbits = double(cfg.huff_linbits(tab + 1));
        len_mat = double(cfg.(sprintf('huff_len_%d', tab)));
        code_mat = double(cfg.(sprintf('huff_code_%d', tab)));
        
        while pair_start < reg_end && bit_ptr <= total_bits
            % Buscar codigo en len_mat / code_mat
            found = false;
            % Los codigos tienen longitud entre 1 y 19 bits
            for code_len = 1:min(19, total_bits - bit_ptr + 1)
                chunk = double(bits(bit_ptr : bit_ptr + code_len - 1));
                cur_code = sum(chunk .* (2.^(double(code_len)-1 : -1 : 0)'));
                
                % Buscar si coincide con alguna entrada (x, y)
                [matched_x, matched_y] = find(len_mat == code_len & code_mat == cur_code, 1);
                if ~isempty(matched_x)
                    bit_ptr = bit_ptr + code_len;
                    x_val = matched_x - 1;
                    y_val = matched_y - 1;
                    
                    % Linbits para x
                    if linbits > 0 && x_val == xl - 1 && bit_ptr + linbits - 1 <= total_bits
                        lin_chunk = double(bits(bit_ptr : bit_ptr + linbits - 1));
                        bit_ptr = bit_ptr + linbits;
                        x_val = x_val + sum(lin_chunk .* (2.^(double(linbits)-1 : -1 : 0)'));
                    end
                    % Signo de x
                    if x_val > 0 && bit_ptr <= total_bits
                        if bits(bit_ptr) == 1, x_val = -x_val; end
                        bit_ptr = bit_ptr + 1;
                    end
                    
                    % Linbits para y
                    if linbits > 0 && y_val == yl - 1 && bit_ptr + linbits - 1 <= total_bits
                        lin_chunk = double(bits(bit_ptr : bit_ptr + linbits - 1));
                        bit_ptr = bit_ptr + linbits;
                        y_val = y_val + sum(lin_chunk .* (2.^(double(linbits)-1 : -1 : 0)'));
                    end
                    % Signo de y
                    if y_val > 0 && bit_ptr <= total_bits
                        if bits(bit_ptr) == 1, y_val = -y_val; end
                        bit_ptr = bit_ptr + 1;
                    end
                    
                    ix(pair_start)     = x_val;
                    ix(pair_start + 1) = y_val;
                    pair_start = pair_start + 2;
                    found = true;
                    break;
                end
            end
            if ~found
                % Si no encuentra coincidencia en la tabla, avanzar
                pair_start = pair_start + 2;
            end
        end
    else
        pair_start = reg_end + 1;
    end
end

% 2. Decodificar region count1 (cuadruplas)
c1_entries = double(cfg.huff_count1_32);
count1_end = info.big_values * 2 + info.count1 * 4;

while pair_start <= min(576, count1_end) && bit_ptr <= total_bits
    found = false;
    for code_len = 1:min(8, total_bits - bit_ptr + 1)
        chunk = double(bits(bit_ptr : bit_ptr + code_len - 1));
        cur_code = sum(chunk .* (2.^(double(code_len)-1 : -1 : 0)'));
        
        match = find(c1_entries(:, 5) == code_len & c1_entries(:, 6) == cur_code, 1);
        if ~isempty(match)
            bit_ptr = bit_ptr + code_len;
            v = c1_entries(match, 1);
            w = c1_entries(match, 2);
            x = c1_entries(match, 3);
            y = c1_entries(match, 4);
            
            if v > 0 && bit_ptr <= total_bits, if bits(bit_ptr) == 1, v = -v; end; bit_ptr = bit_ptr + 1; end
            if w > 0 && bit_ptr <= total_bits, if bits(bit_ptr) == 1, w = -w; end; bit_ptr = bit_ptr + 1; end
            if x > 0 && bit_ptr <= total_bits, if bits(bit_ptr) == 1, x = -x; end; bit_ptr = bit_ptr + 1; end
            if y > 0 && bit_ptr <= total_bits, if bits(bit_ptr) == 1, y = -y; end; bit_ptr = bit_ptr + 1; end
            
            if pair_start + 3 <= 576
                ix(pair_start : pair_start + 3) = [v; w; x; y];
            end
            pair_start = pair_start + 4;
            found = true;
            break;
        end
    end
    if ~found
        pair_start = pair_start + 4;
    end
end

end
