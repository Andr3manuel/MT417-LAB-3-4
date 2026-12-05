function [bits, st] = format_frame(gi, st, cfg)
% FORMAT_FRAME Formatea una trama MPEG-1 Layer III mono conforme a ISO/IEC 11172-3
%
%   Incluye: cabecera de 32 bits, CRC-16 opcional (cfg.use_crc), side_info ISO
%   (main_data_begin, scfsi, scalefac_compress, window_switching_flag, block_type,
%   region0_count/region1_count en sfb-1) y reserva de bits real entre tramas.

% 1. Dimension de trama segun tasa y regla de relleno (padding)
R = cfg.bitrate * 1000;
frame_slots = (144 * R) / cfg.fs;
base_bytes = floor(frame_slots);
rem_slots = frame_slots - base_bytes;

if isfield(st, 'padding_accum')
    st.padding_accum = st.padding_accum + rem_slots;
else
    st.padding_accum = rem_slots;
end
if st.padding_accum >= 1.0 - 1e-12
    padding_bit = 1;
    st.padding_accum = st.padding_accum - 1.0;
else
    padding_bit = 0;
end

frame_bytes = base_bytes + padding_bit;
use_crc = isfield(cfg, 'use_crc') && cfg.use_crc;
crc_bytes = 2 * double(use_crc);
side_bytes = 17; % Mono: 136 bits
slots_cur = frame_bytes - 4 - crc_bytes - side_bytes;

% 2. Cabecera MPEG-1 Layer III (32 bits)
sync = ones(11, 1);
id = [1; 1];         % 11 = MPEG-1
layer = [0; 1];      % 01 = Layer III
prot = double(~use_crc); % 0 = CRC presente, 1 = sin CRC

switch cfg.bitrate
    case 64,  br_idx = 5;
    case 96,  br_idx = 7;
    case 128, br_idx = 9;
    case 192, br_idx = 11;
    otherwise, br_idx = 9;
end
header = [sync; id; layer; prot; int_to_bits(br_idx, 4); [0; 0]; padding_bit; 0; ...
          [1; 1]; [0; 0]; 0; 1; [0; 0]];

% 3. Tipos de bloque y scfsi (ISO prohibe scfsi cuando gr2 es bloque corto)
bt1 = 0; if isfield(gi(1), 'blockType'), bt1 = gi(1).blockType; end
bt2 = 0; if isfield(gi(2), 'blockType'), bt2 = gi(2).blockType; end

groups = {1:6, 7:11, 12:16, 17:21};
scfsi = zeros(4, 1);
if bt1 ~= 2 && bt2 ~= 2
    sf1 = gi(1).scalefac(1:21);
    sf2 = gi(2).scalefac(1:21);
    for k = 1:4
        scfsi(k) = all(sf1(groups{k}) == sf2(groups{k}));
    end
end

% 4. Codificar Huffman y factores de escala de ambos granulos
slen1_tab = cfg.slen1_tab;
slen2_tab = cfg.slen2_tab;

gr_huff_bits = cell(2, 1);
scalefac_bits = cell(2, 1);
gr_side_cell = cell(2, 1);

for gr = 1:2
    g = gi(gr);
    bt = 0; if isfield(g, 'blockType'), bt = g.blockType; end
    [h_bits, ~, h_info] = huffman_encode(g.ix, cfg, bt);
    gr_huff_bits{gr} = h_bits;

    if bt == 2
        sf_s = min([15*ones(6,3); 7*ones(6,3)], max(0, round(g.scalefac(1:12, 1:3))));
        m1 = max(sf_s(1:6, :), [], 'all');
        m2 = max(sf_s(7:12, :), [], 'all');
        b1 = 0; if m1 > 0, b1 = floor(log2(m1)) + 1; end
        b2 = 0; if m2 > 0, b2 = floor(log2(m2)) + 1; end
        comp_idx = find(slen1_tab >= b1 & slen2_tab >= b2, 1) - 1;
        if isempty(comp_idx), comp_idx = 14; end
        slen1 = slen1_tab(comp_idx + 1);
        slen2 = slen2_tab(comp_idx + 1);

        sc_b = zeros(0, 1);
        if slen1 > 0
            for sfb = 1:6
                for w = 1:3
                    sc_b = [sc_b; int_to_bits(sf_s(sfb, w), slen1)]; %#ok<AGROW>
                end
            end
        end
        if slen2 > 0
            for sfb = 7:12
                for w = 1:3
                    sc_b = [sc_b; int_to_bits(sf_s(sfb, w), slen2)]; %#ok<AGROW>
                end
            end
        end
        scalefac_bits{gr} = sc_b;
    else
        sf_l = min([15*ones(11,1); 7*ones(10,1)], max(0, round(g.scalefac(1:21))));
        send = true(21, 1);
        if gr == 2
            for k = 1:4
                if scfsi(k), send(groups{k}) = false; end
            end
        end
        m1 = 0; if any(send(1:11)), m1 = max(sf_l(send(1:11))); end
        m2 = 0; if any(send(12:21)), m2 = max(sf_l(11 + find(send(12:21)))); end
        b1 = 0; if m1 > 0, b1 = floor(log2(m1)) + 1; end
        b2 = 0; if m2 > 0, b2 = floor(log2(m2)) + 1; end
        comp_idx = find(slen1_tab >= b1 & slen2_tab >= b2, 1) - 1;
        if isempty(comp_idx), comp_idx = 14; end
        slen1 = slen1_tab(comp_idx + 1);
        slen2 = slen2_tab(comp_idx + 1);

        sc_b = zeros(0, 1);
        if slen1 > 0
            vals1 = sf_l(1:11);
            vals1 = vals1(send(1:11));
            if ~isempty(vals1)
                sc_b = [sc_b; int_to_bits(vals1, slen1)];
            end
        end
        if slen2 > 0
            vals2 = sf_l(12:21);
            vals2 = vals2(send(12:21));
            if ~isempty(vals2)
                sc_b = [sc_b; int_to_bits(vals2, slen2)];
            end
        end
        scalefac_bits{gr} = sc_b;
    end

    part2_3_length = length(scalefac_bits{gr}) + length(h_bits);
    p23_bits = int_to_bits(min(4095, part2_3_length), 12);
    bv_bits  = int_to_bits(h_info.big_values, 9);
    gg_bits  = int_to_bits(min(255, max(0, round(g.global_gain))), 8);
    scf_comp = int_to_bits(comp_idx, 4);

    if bt == 0
        win_flag = 0;
        t0_b = int_to_bits(h_info.table_select(1), 5);
        t1_b = int_to_bits(h_info.table_select(2), 5);
        t2_b = int_to_bits(h_info.table_select(3), 5);
        reg0_cnt = int_to_bits(min(15, h_info.region0_count), 4);
        reg1_cnt = int_to_bits(min(7, h_info.region1_count), 3);
        win_bits = [win_flag; t0_b; t1_b; t2_b; reg0_cnt; reg1_cnt];
    else
        win_flag = 1;
        bt_bits  = int_to_bits(bt, 2);
        mixed_f  = 0;
        t0_b = int_to_bits(h_info.table_select(1), 5);
        t1_b = int_to_bits(h_info.table_select(2), 5);
        sbg_bits = zeros(9, 1); % subblock_gain = [0, 0, 0]
        win_bits = [win_flag; bt_bits; mixed_f; t0_b; t1_b; sbg_bits];
    end

    preflag = 0;
    if bt ~= 2 && isfield(g, 'preflag'), preflag = double(g.preflag ~= 0); end
    sc_scale = 0;
    if isfield(g, 'scalefac_scale'), sc_scale = double(g.scalefac_scale ~= 0); end
    count1_tab = double(h_info.count1table_select ~= 0);

    gr_side_cell{gr} = [p23_bits; bv_bits; gg_bits; scf_comp; win_bits; ...
                        preflag; sc_scale; count1_tab];
end

% 5. Reserva de bits real (main_data_begin en bytes, 0..511)
main_bits_raw = [scalefac_bits{1}; gr_huff_bits{1}; scalefac_bits{2}; gr_huff_bits{2}];
rem_pad = mod(8 - mod(length(main_bits_raw), 8), 8);
main_bits_padded = [main_bits_raw; zeros(rem_pad, 1)];
main_bytes_vec = pack_bits_msb(main_bits_padded);
n_main_bytes = length(main_bytes_vec);

if ~isfield(st, 'res_bytes'), st.res_bytes = 0; end
if ~isfield(st, 'frames'), st.frames = {}; end
if ~isfield(st, 'frame_slots'), st.frame_slots = []; end

prev_free = min(511, st.res_bytes);
if n_main_bytes > slots_cur + prev_free
    n_main_bytes = slots_cur + prev_free;
    main_bytes_vec = main_bytes_vec(1:n_main_bytes);
end

main_data_begin_val = prev_free;
st.res_bytes = min(511, (prev_free + slots_cur) - n_main_bytes);
st.res_bits = st.res_bytes * 8;

mdb_bits = int_to_bits(main_data_begin_val, 9);
priv_side = zeros(5, 1);
side_info = [mdb_bits; priv_side; scfsi; gr_side_cell{1}; gr_side_cell{2}];

if use_crc
    crc_bits = crc16_mp3([header(17:32); side_info]);
    hdr_and_side_bits = [header; crc_bits; side_info];
else
    hdr_and_side_bits = [header; side_info];
end

% 6. Ensamblar trama en st.frames y retroescribir bytes en reserva previa
hdr_side_bytes = pack_bits_msb(hdr_and_side_bits);
new_frame = [hdr_side_bytes; zeros(slots_cur, 1, 'uint8')];
st.frames{end+1} = new_frame;
st.frame_slots(end+1) = slots_cur;

if n_main_bytes > 0
    % Colocar los primeros main_data_begin_val bytes al final de tramas previas
    back_rem = main_data_begin_val;
    src_pos = 1;
    if back_rem > 0 && length(st.frames) > 1
        % Recorrer tramas previas de mas antigua en la ventana hacia la mas reciente
        prev_idx = length(st.frames) - 1;
        alloc = [];
        while back_rem > 0 && prev_idx >= 1
            take = min(back_rem, st.frame_slots(prev_idx));
            alloc = [prev_idx, take; alloc]; %#ok<AGROW>
            back_rem = back_rem - take;
            prev_idx = prev_idx - 1;
        end
        for a = 1:size(alloc, 1)
            f_i = alloc(a, 1);
            t_b = alloc(a, 2);
            n_copy = min(t_b, n_main_bytes - src_pos + 1);
            if n_copy > 0
                dst_start = length(st.frames{f_i}) - t_b + 1;
                st.frames{f_i}(dst_start : dst_start + n_copy - 1) = main_bytes_vec(src_pos : src_pos + n_copy - 1);
                src_pos = src_pos + n_copy;
            end
        end
    end
    % El resto va al inicio de los slots de la trama actual
    n_cur = n_main_bytes - src_pos + 1;
    if n_cur > 0
        dst0 = length(hdr_side_bytes) + 1;
        st.frames{end}(dst0 : dst0 + n_cur - 1) = main_bytes_vec(src_pos : end);
    end
end

% Devolver vector de bits de la trama actual (para compatibilidad de interfaz)
cur_slot_bits = bytes_to_bits(st.frames{end}(length(hdr_side_bytes)+1 : end));
bits = [hdr_and_side_bits; cur_slot_bits];

% Estadistica de ahorro scfsi
saved = 4 * sum(cellfun(@numel, groups(scfsi ~= 0)));
if isfield(st, 'scfsi_saved_bits'), st.scfsi_saved_bits = st.scfsi_saved_bits + saved;
else, st.scfsi_saved_bits = saved; end
st.scfsi_last_saved_bits = saved;
st.last_main_data_begin = main_data_begin_val;

end

function b = int_to_bits(vals, n_bits)
vals = vals(:);
b_mat = zeros(length(vals), n_bits);
for col = 1:n_bits
    b_mat(:, col) = bitget(vals, n_bits - col + 1);
end
b = reshape(b_mat', [], 1);
end

function b = bytes_to_bits(bytes_vec)
bytes_vec = uint8(bytes_vec(:));
b = zeros(length(bytes_vec) * 8, 1);
for k = 1:length(bytes_vec)
    b((k-1)*8 + (1:8)) = bitget(bytes_vec(k), 8:-1:1)';
end
end
