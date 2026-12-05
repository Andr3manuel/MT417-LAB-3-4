function [x_rec, dec_stats] = mp3_decode(mp3In, wavOut)
% MP3_DECODE Decodificador MPEG-1 Layer III completo conforme a ISO/IEC 11172-3
%
%   [x_rec, dec_stats] = mp3_decode(mp3In, wavOut)
%
%   Implementa en orden normativo:
%   1) Sincronizacion y verificacion CRC-16 opcional (x^16 + x^15 + x^2 + 1)
%   2) Lectura de side_info (main_data_begin, scfsi, scalefac_compress, blockType)
%   3) Ensamblado continuo de main_data usando reserva de bits (main_data_begin)
%   4) Decodificacion de factores de escala (slen1/slen2) y Huffman (pares + count1)
%   5) Recuantificacion Eq. (10), reordenamiento inverso de bloques cortos,
%      reconstruccion de alias, IMDCT con OLA e inversion/sintesis polifasica.

fid = fopen(mp3In, 'r');
if fid == -1
    error('No se pudo abrir el archivo MP3: %s', mp3In);
end
raw_bytes = fread(fid, Inf, 'uint8=>uint8');
fclose(fid);

if length(raw_bytes) < 32
    error('Archivo MP3 demasiado corto o corrupto.');
end

bits_all = zeros(length(raw_bytes) * 8, 1);
for b = 1:length(raw_bytes)
    bits_all((b - 1) * 8 + (1:8)) = bitget(raw_bytes(b), 8:-1:1)';
end

cfg = mp3_config(44100, 128);
st_dec = mp3_state_init(cfg);

ptr = 1;
total_bits = length(bits_all);
pcm_frames = {};
frame_count = 0;
crc_checked = 0;
crc_errors = 0;

% Buffer continuo de bytes de main_data (para main_data_begin)
res_bits_buf = zeros(0, 1);

br_map = [0 32 40 48 56 64 80 96 112 128 160 192 224 256 320 0];
fs_map = [44100 48000 32000 44100];
slen1_tab = cfg.slen1_tab;
slen2_tab = cfg.slen2_tab;

while ptr + 31 <= total_bits
    % 1. Sincronizacion (11 unos consecutivos)
    sync_found = false;
    while ptr + 10 <= total_bits
        if all(bits_all(ptr : ptr + 10) == 1)
            sync_found = true;
            break;
        end
        ptr = ptr + 1;
    end
    if ~sync_found, break; end

    header_start = ptr;
    if header_start + 31 > total_bits, break; end
    hdr = bits_all(header_start : header_start + 31);

    if ~isequal(hdr(12:13), [1; 1]) || ~isequal(hdr(14:15), [0; 1])
        ptr = ptr + 1;
        continue;
    end
    prot_bit = hdr(16);
    br_idx = sum(hdr(17:20) .* [8; 4; 2; 1]);
    fs_idx = sum(hdr(21:22) .* [2; 1]);
    pad_bit = hdr(23);

    if br_idx < 1 || br_idx > 14
        ptr = ptr + 1;
        continue;
    end
    bitrate = br_map(br_idx + 1);
    fs_hdr = fs_map(fs_idx + 1);
    cfg.bitrate = bitrate;
    cfg.fs = fs_hdr;

    frame_bytes = floor(144 * bitrate * 1000 / fs_hdr + pad_bit);
    frame_bits = frame_bytes * 8;
    if header_start + frame_bits - 1 > total_bits
        break;
    end

    % 2. Verificacion CRC-16 opcional y lectura de side_info
    has_crc = (prot_bit == 0);
    if has_crc
        crc_rx = bits_all(header_start + 32 : header_start + 47);
        side_start = header_start + 48;
    else
        side_start = header_start + 32;
    end
    if side_start + 135 > header_start + frame_bits - 1
        break;
    end
    side_bits = bits_all(side_start : side_start + 135);

    if has_crc
        crc_calc = crc16_mp3([hdr(17:32); side_bits]);
        crc_checked = crc_checked + 1;
        if ~isequal(crc_rx, crc_calc)
            crc_errors = crc_errors + 1;
        end
    end

    main_data_begin = sum(side_bits(1:9) .* (2.^(8:-1:0)'));
    scfsi = side_bits(15:18);

    gr_info = struct();
    s_ptr = 19;
    for gr = 1:2
        p23_b   = side_bits(s_ptr : s_ptr + 11); s_ptr = s_ptr + 12;
        bv_b    = side_bits(s_ptr : s_ptr + 8);  s_ptr = s_ptr + 9;
        gg_b    = side_bits(s_ptr : s_ptr + 7);  s_ptr = s_ptr + 8;
        sc_comp = side_bits(s_ptr : s_ptr + 3);  s_ptr = s_ptr + 4;
        win_f   = side_bits(s_ptr);              s_ptr = s_ptr + 1;

        gr_info(gr).part2_3_length = sum(p23_b .* (2.^(11:-1:0)'));
        gr_info(gr).big_values     = sum(bv_b .* (2.^(8:-1:0)'));
        gr_info(gr).global_gain    = sum(gg_b .* (2.^(7:-1:0)'));
        gr_info(gr).scalefac_compress = sum(sc_comp .* [8; 4; 2; 1]);
        gr_info(gr).window_switching_flag = win_f;

        if win_f == 0
            t0_b = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
            t1_b = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
            t2_b = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
            r0_b = side_bits(s_ptr : s_ptr + 3); s_ptr = s_ptr + 4;
            r1_b = side_bits(s_ptr : s_ptr + 2); s_ptr = s_ptr + 3;

            r0 = sum(r0_b .* [8; 4; 2; 1]);
            r1 = sum(r1_b .* [4; 2; 1]);
            gr_info(gr).blockType = 0;
            gr_info(gr).table_select = [sum(t0_b .* [16;8;4;2;1]), ...
                                        sum(t1_b .* [16;8;4;2;1]), ...
                                        sum(t2_b .* [16;8;4;2;1])];
            gr_info(gr).reg0_end = cfg.sfb_long(min(length(cfg.sfb_long), r0 + 2));
            gr_info(gr).reg1_end = cfg.sfb_long(min(length(cfg.sfb_long), r0 + r1 + 3));
        else
            bt_b    = side_bits(s_ptr : s_ptr + 1); s_ptr = s_ptr + 2;
            mixed_b = side_bits(s_ptr);             s_ptr = s_ptr + 1; %#ok<NASGU>
            t0_b    = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
            t1_b    = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
            s_ptr   = s_ptr + 9; % subblock_gain (3 x 3 bits)

            bt = sum(bt_b .* [2; 1]);
            gr_info(gr).blockType = bt;
            gr_info(gr).table_select = [sum(t0_b .* [16;8;4;2;1]), ...
                                        sum(t1_b .* [16;8;4;2;1]), 0];
            gr_info(gr).reg0_end = 36;
            gr_info(gr).reg1_end = gr_info(gr).big_values * 2;
        end

        gr_info(gr).preflag        = side_bits(s_ptr); s_ptr = s_ptr + 1;
        gr_info(gr).scalefac_scale = side_bits(s_ptr); s_ptr = s_ptr + 1;
        gr_info(gr).count1table_select = side_bits(s_ptr); s_ptr = s_ptr + 1;
    end

    % 3. Adjuntar slots de la trama al buffer de reserva de bits
    slot_start = side_start + 136;
    slot_end   = header_start + frame_bits - 1;
    cur_slot_bits = bits_all(slot_start : slot_end);

    prev_len_bits = length(res_bits_buf);
    res_bits_buf = [res_bits_buf; cur_slot_bits]; %#ok<AGROW>
    offset_bits = main_data_begin * 8;

    if offset_bits > prev_len_bits
        % Reserva insuficiente al inicio de flujo parcial: avanzar al slot actual
        m_ptr = prev_len_bits + 1;
    else
        m_ptr = prev_len_bits - offset_bits + 1;
    end
    buf_total = length(res_bits_buf);

    % 4. Decodificar cada granulo desde main_data
    frame_pcm = zeros(1152, 1);
    groups = {1:6, 7:11, 12:16, 17:21};
    prev_sf_long = zeros(21, 1);

    for gr = 1:2
        g = gr_info(gr);
        slen1 = slen1_tab(g.scalefac_compress + 1);
        slen2 = slen2_tab(g.scalefac_compress + 1);
        start_gr_ptr = m_ptr;

        if g.blockType == 2
            sf_s = zeros(13, 3);
            if slen1 > 0
                for sfb = 1:6
                    for w = 1:3
                        if m_ptr + slen1 - 1 <= buf_total
                            sf_s(sfb, w) = sum(res_bits_buf(m_ptr : m_ptr + slen1 - 1) .* (2.^(slen1-1:-1:0)'));
                        end
                        m_ptr = m_ptr + slen1;
                    end
                end
            end
            if slen2 > 0
                for sfb = 7:12
                    for w = 1:3
                        if m_ptr + slen2 - 1 <= buf_total
                            sf_s(sfb, w) = sum(res_bits_buf(m_ptr : m_ptr + slen2 - 1) .* (2.^(slen2-1:-1:0)'));
                        end
                        m_ptr = m_ptr + slen2;
                    end
                end
            end
            part2_len = m_ptr - start_gr_ptr;
            part3_len = max(0, g.part2_3_length - part2_len);

            if part3_len > 0 && m_ptr + part3_len - 1 <= buf_total
                huff_bits_rem = res_bits_buf(m_ptr : m_ptr + part3_len - 1);
                [ix, ~] = huffman_decode(huff_bits_rem, g, cfg);
            else
                ix = zeros(576, 1);
            end
            m_ptr = m_ptr + part3_len;

            % Recuantificacion Eq. (10) en dominio reordenado
            sf_eff = sf_s * (0.5 * (1 + g.scalefac_scale));
            sf_vec = zeros(576, 1);
            sfb_s = cfg.sfb_short;
            pos = 1;
            for b = 1:(length(sfb_s) - 1)
                n_w = sfb_s(b + 1) - sfb_s(b);
                for w = 1:3
                    sf_vec(pos : pos + n_w - 1) = sf_eff(b, w);
                    pos = pos + n_w;
                end
            end
            step = 2^(0.25 * (g.global_gain - 210)) * 2.^(-sf_vec);
            xr_reord = sign(ix) .* abs(ix).^(4/3) .* step;

            % Reordenamiento inverso de bloques cortos
            xr_dec = short_reorder(xr_reord, sfb_s, true);
        else
            scalefac = zeros(21, 1);
            send = true(21, 1);
            if gr == 2
                for k = 1:4
                    if scfsi(k), send(groups{k}) = false; end
                end
            end
            for sfb = 1:21
                slen = slen1;
                if sfb >= 12, slen = slen2; end
                if send(sfb)
                    if slen > 0
                        if m_ptr + slen - 1 <= buf_total
                            scalefac(sfb) = sum(res_bits_buf(m_ptr : m_ptr + slen - 1) .* (2.^(slen-1:-1:0)'));
                        end
                        m_ptr = m_ptr + slen;
                    end
                else
                    scalefac(sfb) = prev_sf_long(sfb);
                end
            end
            prev_sf_long = scalefac;

            part2_len = m_ptr - start_gr_ptr;
            part3_len = max(0, g.part2_3_length - part2_len);
            if part3_len > 0 && m_ptr + part3_len - 1 <= buf_total
                huff_bits_rem = res_bits_buf(m_ptr : m_ptr + part3_len - 1);
                [ix, ~] = huffman_decode(huff_bits_rem, g, cfg);
            else
                ix = zeros(576, 1);
            end
            m_ptr = m_ptr + part3_len;

            pretab = cfg.pretab(1:21);
            sf_eff = (scalefac + g.preflag * pretab) * (0.5 * (1 + g.scalefac_scale));
            sfb_edges = cfg.sfb_long;
            sf_vec = zeros(576, 1);
            for k = 1:21
                idx = (sfb_edges(k) + 1) : sfb_edges(k + 1);
                sf_vec(idx) = sf_eff(k);
            end
            step = 2^(0.25 * (g.global_gain - 210)) * 2.^(-sf_vec);
            xr_dec = sign(ix) .* abs(ix).^(4/3) .* step;
        end

        % Reconstruccion de alias, IMDCT y banco polifasico de sintesis
        xr_rec = alias_reconstruction(xr_dec, g.blockType);
        [S_rec, st_dec] = hybrid_imdct(xr_rec, g.blockType, st_dec, cfg);
        [pcm_gr, st_dec] = polyphase_synthesis(S_rec, st_dec, cfg);
        frame_pcm((gr - 1) * 576 + (1:576)) = pcm_gr;
    end

    % Conservar hasta 511 bytes recientes en el buffer de reserva
    max_keep_bits = 511 * 8;
    if length(res_bits_buf) > max_keep_bits
        res_bits_buf = res_bits_buf(end - max_keep_bits + 1 : end);
    end

    frame_count = frame_count + 1;
    pcm_frames{frame_count} = frame_pcm;
    ptr = header_start + frame_bits;
end

x_rec = cell2mat(pcm_frames');
if ~isempty(x_rec) && max(abs(x_rec)) > 10.0
    x_rec = x_rec / 32768.0;
end
x_rec = max(-1.0, min(1.0, x_rec));

dec_stats = struct('frames', frame_count, 'crc_checked', crc_checked, 'crc_errors', crc_errors);

if nargin >= 2 && ~isempty(wavOut)
    audiowrite(wavOut, x_rec, cfg.fs);
    fprintf('Archivo WAV reconstruido guardado en: %s\n', wavOut);
end

end
