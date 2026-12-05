function [bits, total_bits, info] = huffman_encode(ix, cfg, blockType)
% HUFFMAN_ENCODE Codificacion entropica de Huffman de MPEG-1 Layer III
%
%   [bits, total_bits, info] = huffman_encode(ix, cfg, blockType)
%
%   Entrada:
%     ix:        Vector cuantificado de 576 enteros
%     cfg:       Estructura de configuracion y tablas normativas
%     blockType: Tipo de bloque (0: Normal, 1: Start, 2: Short, 3: Stop)

if nargin < 3 || isempty(blockType)
    blockType = 0;
end

ix = ix(:);
N = 576;

% 1. Encontrar region de ceros finales (rzero)
last_nz = find(ix ~= 0, 1, 'last');
if isempty(last_nz)
    bits = zeros(0, 1);
    total_bits = 0;
    info.big_values = 0;
    info.count1 = 0;
    info.table_select = [0, 0, 0];
    info.count1table_select = 0;
    info.reg0_end = 0;
    info.reg1_end = 0;
    info.region0_count = 0;
    info.region1_count = 0;
    return;
end
% Debe terminar en frontera par (pares para big_values o cuadruplas para count1)
if mod(last_nz, 2) == 1
    last_nz = last_nz + 1;
end
if last_nz > N
    last_nz = N;
end

% 2. Encontrar region count1 (cuadruplas de valores en {-1, 0, +1})
idx = last_nz;
count1_pairs = 0;
while idx >= 4
    quad = ix(idx-3 : idx);
    if all(abs(quad) <= 1)
        count1_pairs = count1_pairs + 2; % 2 pares = 1 cuadrupla
        idx = idx - 4;
    else
        break;
    end
end

big_values_end = idx;
big_values = big_values_end / 2;
count1 = count1_pairs / 2; % Numero de cuadruplas

% 3. Subdividir big_values conforme a ISO/IEC 11172-3
if blockType == 0
    sfb_edges = cfg.sfb_long;
    % En ISO, region0_count = sfb_reg0 - 1, region1_count = sfb_reg1 - 1
    region0_count = 4; % sfb 0..4 -> sfb_long(6) = 20
    region1_count = 5; % sfb 5..10 -> sfb_long(12) = 62
    reg0_end = min(big_values_end, sfb_edges(region0_count + 2));
    reg1_end = min(big_values_end, sfb_edges(region0_count + region1_count + 3));
else
    % Conmutacion de ventanas (window_switching_flag = 1):
    % region0 fijo en 36 coeficientes (region0_count=7 largo/start/stop o 8 corto)
    region0_count = 7 + double(blockType == 2);
    region1_count = 0;
    reg0_end = min(big_values_end, 36);
    reg1_end = big_values_end;
end

if mod(reg0_end, 2) == 1, reg0_end = reg0_end + 1; end
if mod(reg1_end, 2) == 1, reg1_end = reg1_end + 1; end
reg0_end = min(big_values_end, reg0_end);
reg1_end = min(big_values_end, max(reg0_end, reg1_end));

r0_pairs = ix(1 : reg0_end);
r1_pairs = ix(reg0_end + 1 : reg1_end);
r2_pairs = ix(reg1_end + 1 : big_values_end);

% 4. Seleccionar la mejor tabla de Huffman para cada region
[t0, bits0, len0] = select_best_huffman_table(r0_pairs, cfg);
[t1, bits1, len1] = select_best_huffman_table(r1_pairs, cfg);
if blockType == 0
    [t2, bits2, len2] = select_best_huffman_table(r2_pairs, cfg);
else
    t2 = 0; bits2 = zeros(0, 1); len2 = 0;
end

% 5. Codificar region count1 (tablas 32 o 33)
count1_vals = ix(big_values_end + 1 : big_values_end + count1 * 4);
[t_c1, bits_c1, len_c1] = encode_count1(count1_vals, cfg);

% Concatenar bits
bits = [bits0; bits1; bits2; bits_c1];
total_bits = len0 + len1 + len2 + len_c1;

info.big_values = big_values;
info.count1 = count1;
info.table_select = [t0, t1, t2];
info.count1table_select = t_c1;
info.reg0_end = reg0_end;
info.reg1_end = reg1_end;
info.region0_count = region0_count;
info.region1_count = region1_count;

end

%% Funcion auxiliar: seleccionar mejor tabla de Huffman para un conjunto de pares
function [best_table, best_bits, min_len] = select_best_huffman_table(pairs, cfg)
if isempty(pairs)
    best_table = 0;
    best_bits = zeros(0, 1);
    min_len = 0;
    return;
end

x = abs(pairs(1:2:end));
y = abs(pairs(2:2:end));
signs_x = pairs(1:2:end) < 0;
signs_y = pairs(2:2:end) < 0;
num_pairs = length(x);

max_val = max([max(x), max(y)]);

% Buscar entre las tablas 1..31 cuales pueden representar max_val
best_table = 1;
min_len = Inf;
best_bits = [];

% Tablas candidatas
for t = 1:31
    if t == 4 || t == 14 % No usadas en ISO
        continue;
    end
    xl = cfg.huff_xlen(t + 1);
    yl = cfg.huff_ylen(t + 1);
    linbits = cfg.huff_linbits(t + 1);
    max_cap = (xl - 1) + (2^linbits - 1);
    
    if max_val <= max_cap
        % Esta tabla es capaz de codificar los pares. Medir su longitud en bits.
        len_mat = cfg.(sprintf('huff_len_%d', t));
        code_mat = cfg.(sprintf('huff_code_%d', t));
        
        cur_len = 0;
        valid = true;
        for p = 1:num_pairs
            xp = x(p);
            yp = y(p);
            
            % Tratamiento de linbits
            x_code = min(xp, xl - 1);
            y_code = min(yp, yl - 1);
            
            h_len = len_mat(x_code + 1, y_code + 1);
            if h_len == 0
                valid = false;
                break;
            end
            cur_len = cur_len + h_len;
            
            % Sign bits (1 bit por cada valor no nulo)
            if xp > 0, cur_len = cur_len + 1; end
            if yp > 0, cur_len = cur_len + 1; end
            
            % Linbits
            if linbits > 0
                if xp >= xl - 1, cur_len = cur_len + linbits; end
                if yp >= yl - 1, cur_len = cur_len + linbits; end
            end
        end
        
        if valid && cur_len < min_len
            min_len = cur_len;
            best_table = t;
        end
    end
end

if isinf(min_len)
    % Fallback a tabla con linbits maximos (ej. tabla 31)
    best_table = 31;
    min_len = 0;
end

% Generar el stream de bits para la mejor tabla
best_bits = generate_huffman_bits(x, y, signs_x, signs_y, best_table, cfg);
min_len = length(best_bits);

end

%% Generar vector binario para pares
function bits = generate_huffman_bits(x, y, signs_x, signs_y, tab, cfg)
bits = [];
if isempty(x), return; end

xl = cfg.huff_xlen(tab + 1);
yl = cfg.huff_ylen(tab + 1);
linbits = cfg.huff_linbits(tab + 1);
len_mat = cfg.(sprintf('huff_len_%d', tab));
code_mat = cfg.(sprintf('huff_code_%d', tab));

bit_cell = cell(length(x), 1);
for p = 1:length(x)
    xp = x(p);
    yp = y(p);
    x_code = min(xp, xl - 1);
    y_code = min(yp, yl - 1);
    
    h_len = len_mat(x_code + 1, y_code + 1);
    h_cod = code_mat(x_code + 1, y_code + 1);
    
    % Convertir codigo a bits
    p_bits = bitget(h_cod, h_len : -1 : 1);
    
    % Linbits si aplica
    if linbits > 0
        if xp >= xl - 1
            x_lin = xp - (xl - 1);
            p_bits = [p_bits, bitget(x_lin, linbits : -1 : 1)];
        end
    end
    if xp > 0
        p_bits = [p_bits, signs_x(p)];
    end
    
    if linbits > 0
        if yp >= yl - 1
            y_lin = yp - (yl - 1);
            p_bits = [p_bits, bitget(y_lin, linbits : -1 : 1)];
        end
    end
    if yp > 0
        p_bits = [p_bits, signs_y(p)];
    end
    
    bit_cell{p} = p_bits(:);
end

bits = cell2mat(bit_cell);
end

%% Codificar cuadruplas count1
%% Codificar cuadruplas count1 con la tabla ISO mas eficiente
function [t_c1, bits, total_len] = encode_count1(quads, cfg)
if isempty(quads)
    t_c1 = 0;
    bits = zeros(0, 1);
    total_len = 0;
    return;
end

quads = quads(:);
if mod(numel(quads), 4) ~= 0 || any(abs(quads) > 1)
    error('huffman_encode:InvalidCount1Input', ...
        'count1 debe contener cuatruplas con valores en {-1, 0, 1}.');
end

names = {'huff_count1_32', 'huff_count1_33'};
flags = [0, 1];
best_len = Inf;
best_bits = zeros(0, 1);
best_flag = 0;
for k = 1:numel(names)
    if ~isfield(cfg, names{k})
        continue;
    end
    entries = cfg.(names{k});
    trial = cell(numel(quads) / 4, 1);
    valid = true;
    for q = 1:numel(trial)
        idx = (q - 1) * 4 + (1:4);
        values = quads(idx);
        magnitudes = abs(values(:)).';
        row = find(all(entries(:, 1:4) == magnitudes, 2), 1);
        if isempty(row)
            valid = false;
            break;
        end
        hlen = entries(row, 5);
        hcode = entries(row, 6);
        word = bitget(hcode, hlen:-1:1).';
        nonzero = find(magnitudes ~= 0);
        signs = double(values(nonzero) < 0);
        trial{q} = [word; signs(:)];
    end
    if valid
        candidate = vertcat(trial{:});
        if numel(candidate) < best_len
            best_len = numel(candidate);
            best_bits = candidate;
            best_flag = flags(k);
        end
    end
end

if isinf(best_len)
    error('huffman_encode:MissingCount1Tables', ...
        'No se encontro una tabla count1 ISO valida en cfg.');
end
t_c1 = best_flag;
bits = best_bits;
total_len = best_len;
end
