function [gi, st] = outer_loop(xr, xmin, st, cfg)
% OUTER_LOOP Lazo externo de distorsion admisible y factores de escala
%
%   [gi, st] = outer_loop(xr, xmin, st, cfg)
%
%   Entrada:
%     xr:   Vector de 576 coeficientes MDCT
%     xmin: Umbral de distorsion admisible por sfb (del modelo psicoacustico)
%     st:   Estructura de estados (contiene reserva de bits)
%     cfg:  Estructura de configuracion (tasa, sfb, etc.)
%
%   Salida:
%     gi: Estructura con la informacion del granulo (global_gain, scalefac, ix, NMR)
%     st: Estructura de estados actualizada

sfb_edges = cfg.sfb_long;
num_sfb = length(sfb_edges) - 1;

% Presupuesto estricto por granulo para encajar en el contenedor CBR
frame_bytes = floor(144 * cfg.bitrate * 1000 / cfg.fs);
total_frame_bits = frame_bytes * 8;
header_side_bits = 32 + 136; % Cabecera (32) + Side Info Mono (136)
avail_main_bits = total_frame_bits - header_side_bits;
granule_budget = floor(avail_main_bits / 2);

scalefac_bits = 21 * 4; % 84 bits de factores de escala por granulo
huff_budget = granule_budget - scalefac_bits;

scalefac = zeros(num_sfb, 1);
max_iterations = 20;

NMR_before = [];
NMR_after = [];

best_gi = [];

for iter = 1:max_iterations
    % 1. Lazo interno: encontrar global_gain que no supere huff_budget
    [global_gain, is, bits_needed, huff_info, it_inner] = inner_loop(xr, scalefac, huff_budget, cfg, true);
    
    % 2. Reconstruir coeficientes en el codificador (decuantificacion)
    sf_vec = zeros(576, 1);
    for k = 1:num_sfb
        idx = (sfb_edges(k) + 1) : sfb_edges(k + 1);
        sf_vec(idx) = scalefac(k);
    end
    step = 2^(0.25 * (global_gain - 210)) * 2.^(-sf_vec);
    xr_rec = sign(is) .* (abs(is).^(4/3)) .* step;
    
    % 3. Calcular distorsion y relacion ruido a mascara (NMR) por banda
    D = zeros(num_sfb, 1);
    NMR = zeros(num_sfb, 1);
    violated = false(num_sfb, 1);
    
    for k = 1:num_sfb
        idx = (sfb_edges(k) + 1) : sfb_edges(k + 1);
        D(k) = sum((xr(idx) - xr_rec(idx)).^2);
        NMR(k) = 10 * log10(max(D(k), 1e-12) / max(xmin(k), 1e-12));
        if NMR(k) > 0
            violated(k) = true;
        end
    end
    
    if iter == 1
        NMR_before = NMR;
    end
    NMR_after = NMR;
    
    % Guardar la mejor configuracion que cabe en los bits
    best_gi.global_gain = global_gain;
    best_gi.scalefac = scalefac;
    best_gi.ix = is;
    best_gi.huff_info = huff_info;
    best_gi.bits_needed = bits_needed;
    best_gi.NMR_before = NMR_before;
    best_gi.NMR_after = NMR_after;
    best_gi.xr_rec = xr_rec;
    
    % 4. Condiciones de parada normativas
    % Condicion 1: Ninguna banda excede la distorsion admisible (NMR <= 0 dB en todas)
    if ~any(violated)
        break;
    end
    % Condicion 2: Todos los factores de escala han alcanzado su limite maximo (15)
    if all(scalefac(violated) >= 15)
        break;
    end
    
    % 5. Amplificar las bandas que superan el umbral admisible
    scalefac(violated) = min(15, scalefac(violated) + 1);
end

gi = best_gi;

% Actualizar reserva de bits: excedente o deficit
bit_diff = huff_budget - gi.bits_needed;
st.res_bits = max(0, min(7680, st.res_bits + bit_diff));

end
