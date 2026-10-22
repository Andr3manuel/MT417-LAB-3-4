function x_rec = mp3_decode(mp3In, wavOut)
% MP3_DECODE Decodificador MPEG-1 Layer III completo (CBR, Mono, 44.1 kHz)
%
%   x_rec = mp3_decode(mp3In, wavOut)
%
%   mp3In:  Ruta al archivo MP3 de entrada
%   wavOut: (Opcional) Ruta al archivo WAV reconstruido de salida

fid = fopen(mp3In, 'r');
if fid == -1
    error('No se pudo abrir el archivo MP3: %s', mp3In);
end
raw_bytes = fread(fid, Inf, 'uint8=>uint8');
fclose(fid);

if length(raw_bytes) < 32
    error('Archivo MP3 demasiado corto o corrupto.');
end

% Convertir bytes a flujo binario continuo
bits_all = zeros(length(raw_bytes) * 8, 1);
for b = 1:length(raw_bytes)
    idx = (b - 1) * 8 + (1:8);
    bits_all(idx) = bitget(raw_bytes(b), 8:-1:1)';
end

% Inicializar configuracion y estados del decodificador
cfg = mp3_config(44100, 128);
st_dec = mp3_state_init(cfg);

ptr = 1;
total_bits = length(bits_all);
pcm_frames = {};

frame_count = 0;
while ptr + 32 <= total_bits
    % 1. Buscar palabra de sincronia (11 unos consecutivos: 0x7FF)
    sync_found = false;
    while ptr + 11 <= total_bits
        if all(bits_all(ptr : ptr + 10) == 1)
            sync_found = true;
            break;
        end
        ptr = ptr + 1;
    end
    if ~sync_found, break; end
    
    header_start = ptr;
    if header_start + 31 > total_bits, break; end
    
    % 2. Parsear cabecera de 32 bits
    br_idx_bits = bits_all(header_start + 16 : header_start + 19);
    br_idx = sum(br_idx_bits .* [8; 4; 2; 1]);
    
    switch br_idx
        case 5,  bitrate = 64;
        case 7,  bitrate = 96;
        case 9,  bitrate = 128;
        case 11, bitrate = 192;
        otherwise, bitrate = 128;
    end
    cfg.bitrate = bitrate;
    
    pad_bit = bits_all(header_start + 22);
    frame_bytes = floor((144 * bitrate * 1000) / cfg.fs + pad_bit);
    frame_bits = frame_bytes * 8;
    
    if header_start + frame_bits - 1 > total_bits
        break;
    end
    
    % 3. Parsear informacion lateral / Side Info (136 bits)
    side_start = header_start + 32;
    side_bits = bits_all(side_start : side_start + 135);
    
    % Extraer informacion de cada granulo (gr 1 y 2)
    % Offset en side_info: 9(begin) + 5(priv) + 4(scfsi) = 18 bits
    gr_info = struct();
    s_ptr = 19;
    for gr = 1:2
        p23_b = side_bits(s_ptr : s_ptr + 11); s_ptr = s_ptr + 12;
        bv_b  = side_bits(s_ptr : s_ptr + 8);  s_ptr = s_ptr + 9;
        gg_b  = side_bits(s_ptr : s_ptr + 7);  s_ptr = s_ptr + 8;
        sc_comp = side_bits(s_ptr : s_ptr + 3); s_ptr = s_ptr + 4;
        win_f = side_bits(s_ptr); s_ptr = s_ptr + 1;
        
        t0_b = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
        t1_b = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
        t2_b = side_bits(s_ptr : s_ptr + 4); s_ptr = s_ptr + 5;
        
        reg0_b = side_bits(s_ptr : s_ptr + 3); s_ptr = s_ptr + 4;
        reg1_b = side_bits(s_ptr : s_ptr + 2); s_ptr = s_ptr + 3;
        
        preflag = side_bits(s_ptr); s_ptr = s_ptr + 1;
        sc_scale = side_bits(s_ptr); s_ptr = s_ptr + 1;
        c1_tab = side_bits(s_ptr); s_ptr = s_ptr + 1;
        
        gr_info(gr).part2_3_length = sum(p23_b .* (2.^(11:-1:0)'));
        gr_info(gr).big_values     = sum(bv_b .* (2.^(8:-1:0)'));
        gr_info(gr).global_gain    = sum(gg_b .* (2.^(7:-1:0)'));
        gr_info(gr).table_select   = [sum(t0_b .* (2.^(4:-1:0)')), ...
                                      sum(t1_b .* (2.^(4:-1:0)')), ...
                                      sum(t2_b .* (2.^(4:-1:0)'))];
        r0 = sum(reg0_b .* (2.^(3:-1:0)'));
        r1 = sum(reg1_b .* (2.^(2:-1:0)'));
        gr_info(gr).reg0_end = r0 * 2;
        gr_info(gr).reg1_end = (r0 + r1) * 2;
        gr_info(gr).count1table_select = c1_tab;
        gr_info(gr).count1 = 0;
        gr_info(gr).blockType = 0; % Bloque normal por defecto
    end
    
    % 4. Parsear Main Data
    main_start = side_start + 136;
    m_ptr = main_start;
    
    frame_pcm = zeros(1152, 1);
    for gr = 1:2
        % Leer factores de escala (21 bandas x 4 bits = 84 bits)
        scalefac = zeros(cfg.num_sfb_long, 1);
        for sfb = 1:21
            if m_ptr + 3 <= total_bits
                sf_bits = bits_all(m_ptr : m_ptr + 3);
                scalefac(sfb) = sum(sf_bits .* [8; 4; 2; 1]);
                m_ptr = m_ptr + 4;
            end
        end
        
        % Decodificar datos de Huffman
        % part3_length es la longitud exacta de los bits de Huffman del granulo
        part3_length = max(0, gr_info(gr).part2_3_length - 84);
        if m_ptr + part3_length - 1 <= total_bits && part3_length > 0
            huff_bits_rem = bits_all(m_ptr : m_ptr + part3_length - 1);
            [ix, bits_read] = huffman_decode(huff_bits_rem, gr_info(gr), cfg);
            m_ptr = m_ptr + part3_length;
        else
            ix = zeros(576, 1);
            m_ptr = m_ptr + part3_length;
        end
        
        % Decuantificacion segun Ecuacion (10)
        sfb_edges = cfg.sfb_long;
        sf_vec = zeros(576, 1);
        for k = 1:22
            idx = (sfb_edges(k) + 1) : sfb_edges(k + 1);
            if k <= 21
                sf_vec(idx) = scalefac(k);
            end
        end
        step = 2^(0.25 * (gr_info(gr).global_gain - 210)) * 2.^(-sf_vec);
        xr_dec = sign(ix) .* (abs(ix).^(4/3)) .* step;
        
        % Reconstruccion de alias (transpuesta)
        xr_rec = alias_reconstruction(xr_dec, gr_info(gr).blockType);
        
        % IMDCT con solapamiento y suma
        [S_rec, st_dec] = hybrid_imdct(xr_rec, gr_info(gr).blockType, st_dec, cfg);
        
        % Banco de filtros de sintesis polifasico
        [pcm_gr, st_dec] = polyphase_synthesis(S_rec, st_dec, cfg);
        
        out_idx = (gr - 1) * 576 + (1:576);
        frame_pcm(out_idx) = pcm_gr;
    end
    
    frame_count = frame_count + 1;
    pcm_frames{frame_count} = frame_pcm;
    
    % Avanzar a la siguiente trama
    ptr = header_start + frame_bits;
end

x_rec = cell2mat(pcm_frames');
% Normalizar rango a [-1.0, 1.0]
if max(abs(x_rec)) > 10.0
    x_rec = x_rec / 32768.0;
end
x_rec = max(-1.0, min(1.0, x_rec));

if nargin >= 2 && ~isempty(wavOut)
    audiowrite(wavOut, x_rec, cfg.fs);
    fprintf('Archivo WAV reconstruido guardado en: %s\n', wavOut);
end

end
