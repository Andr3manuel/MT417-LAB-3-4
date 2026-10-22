function [bits, st] = format_frame(gi, st, cfg)
% FORMAT_FRAME Formatea una trama completa MPEG-1 Layer III en bits binarios
%
%   [bits, st] = format_frame(gi, st, cfg)
%
%   Entrada:
%     gi:  Arreglo de estructuras [1 x 2] con datos de los dos granulos
%     st:  Estructura de estados
%     cfg: Estructura de configuracion (fs, bitrate, etc.)
%
%   Salida:
%     bits: Vector binario con todos los bits de la trama (cabecera, side info y main data)
%     st:   Estructura de estados actualizada

% 1. Calcular dimension de trama segun tasa de bits y regla de relleno (padding)
% N_bytes = floor(144 * R / fs + padding)
R = cfg.bitrate * 1000;
frame_slots = (144 * R) / cfg.fs;
base_bytes = floor(frame_slots);
rem_slots = frame_slots - base_bytes;

% Relleno adaptativo para mantener la tasa exacta media
if isfield(st, 'padding_accum')
    st.padding_accum = st.padding_accum + rem_slots;
else
    st.padding_accum = rem_slots;
end

if st.padding_accum >= 1.0
    padding_bit = 1;
    st.padding_accum = st.padding_accum - 1.0;
else
    padding_bit = 0;
end

frame_bytes = base_bytes + padding_bit;
total_frame_bits = frame_bytes * 8;

% 2. Cabecera MPEG-1 Layer III (32 bits)
sync = ones(11, 1);
id = [1; 1];         % 11 = MPEG-1
layer = [0; 1];      % 01 = Layer III
prot = 1;            % 1 = sin CRC

switch cfg.bitrate
    case 64,  br_idx = 5;
    case 96,  br_idx = 7;
    case 128, br_idx = 9;
    case 192, br_idx = 11;
    otherwise, br_idx = 9;
end
bitrate_bits = int_to_bits(br_idx, 4);
sr_bits = [0; 0];
pad_bit = padding_bit;
priv_bit = 0;
mode_bits = [1; 1];
mode_ext = [0; 0];
copy_bit = 0;
orig_bit = 1;
emph_bits = [0; 0];

header = [sync; id; layer; prot; bitrate_bits; sr_bits; pad_bit; priv_bit; ...
          mode_bits; mode_ext; copy_bit; orig_bit; emph_bits];

% 3. Informacion Lateral / Side Info (Mono: 17 bytes = 136 bits)
main_data_begin = zeros(9, 1);
priv_side = zeros(5, 1);
scfsi = zeros(4, 1);

side_info = [main_data_begin; priv_side; scfsi];

gr_huff_bits = cell(2, 1);
for gr = 1:2
    g = gi(gr);
    [h_bits, h_len, h_info] = huffman_encode(g.ix, cfg);
    gr_huff_bits{gr} = h_bits;
    
    sc_bits = int_to_bits(g.scalefac(1:21), 4);
    part2_length = length(sc_bits);
    part3_length = length(h_bits);
    part2_3_length = part2_length + part3_length;
    
    p23_bits = int_to_bits(part2_3_length, 12);
    bv_bits  = int_to_bits(h_info.big_values, 9);
    gg_bits  = int_to_bits(g.global_gain, 8);
    scf_comp = [0; 0; 0; 0];
    win_flag = 0;
    
    t0_b = int_to_bits(h_info.table_select(1), 5);
    t1_b = int_to_bits(h_info.table_select(2), 5);
    t2_b = int_to_bits(h_info.table_select(3), 5);
    
    reg0_end = 0;
    if isfield(h_info, 'reg0_end'), reg0_end = h_info.reg0_end; end
    reg1_end = 0;
    if isfield(h_info, 'reg1_end'), reg1_end = h_info.reg1_end; end
    
    reg0_cnt = int_to_bits(min(15, floor(reg0_end / 2)), 4);
    reg1_cnt = int_to_bits(min(7, floor(max(0, reg1_end - reg0_end) / 2)), 3);
    
    preflag = 0;
    sc_scale = 0;
    count1_tab = h_info.count1table_select;
    
    gr_side = [p23_bits; bv_bits; gg_bits; scf_comp; win_flag; ...
               t0_b; t1_b; t2_b; reg0_cnt; reg1_cnt; preflag; sc_scale; count1_tab];
           
    side_info = [side_info; gr_side];
end

% 4. Datos Principales (Main Data: Factores de escala y bits de Huffman)
main_data = [];
for gr = 1:2
    g = gi(gr);
    sc_bits = int_to_bits(g.scalefac(1:21), 4);
    main_data = [main_data; sc_bits; gr_huff_bits{gr}];
end

% 5. Ensamblar y rellenar hasta la dimension fija de la trama
fixed_part = [header; side_info; main_data];
padding_len = total_frame_bits - length(fixed_part);

if padding_len >= 0
    bits = [fixed_part; zeros(padding_len, 1)];
else
    bits = fixed_part(1:total_frame_bits);
end

end

%% Funcion auxiliar para convertir valores a bits MSB
function b = int_to_bits(vals, n_bits)
vals = vals(:);
b_mat = zeros(length(vals), n_bits);
for col = 1:n_bits
    b_mat(:, col) = bitget(vals, n_bits - col + 1);
end
b = reshape(b_mat', [], 1);
end
