function [gi, st] = outer_loop(xr, xmin, st, cfg, blockType, PE)
% OUTER_LOOP Cuantizacion iterativa por granulo (MPEG-1 Layer III, largo y corto)
%
%   [gi, st] = outer_loop(xr, xmin, st, cfg, blockType, PE)
%
%   Soporta bloques largos (0, 1, 3) y cortos (2) con preflag, scalefac_scale,
%   limites ISO de factores de escala (4 bits sfb 0..10 / 3 bits sfb 11..20),
%   las tres condiciones de parada de la norma y reserva real de bits.

if nargin < 5 || isempty(blockType)
    blockType = 0;
end
if nargin < 6 || isempty(PE)
    if isfield(st, 'cur_pe')
        PE = st.cur_pe;
    else
        PE = 0;
    end
end

xr = xr(:);
if numel(xr) ~= 576
    error('outer_loop:InvalidGranule', 'xr debe contener 576 coeficientes.');
end

if ~isfield(st, 'res_bits'), st.res_bits = 0; end
if ~isfield(cfg, 'pretab')
    pretab = [zeros(11,1); ones(4,1); 2*ones(2,1); 3*ones(3,1); 2; 0];
else
    pretab = cfg.pretab(:);
end

% Presupuesto nominal del contenedor CBR mono y gestion de reserva (max 511 B = 4088 bits)
crc_bytes = 2 * double(isfield(cfg, 'use_crc') && cfg.use_crc);
frame_bytes = floor(144 * cfg.bitrate * 1000 / cfg.fs);
main_slots_bytes = max(0, frame_bytes - 4 - crc_bytes - 17);
mean_gr_bits = floor((main_slots_bytes * 8) / 2);
max_res_bits = 511 * 8;

is_transient = (blockType == 1 || blockType == 2 || PE > 1800);
if is_transient && st.res_bits > 0
    borrow = min([st.res_bits, round(0.75 * mean_gr_bits), max(0, 4095 - mean_gr_bits)]);
    granule_budget = min(4095, mean_gr_bits + borrow);
elseif ~is_transient && st.res_bits < 3400 && mean_gr_bits > 450
    granule_budget = max(120, mean_gr_bits - round(0.18 * mean_gr_bits));
else
    granule_budget = min(4095, mean_gr_bits);
end

if blockType == 2
    % Bloque corto: reordenamiento ISO y 13 bandas x 3 ventanas
    sfb_s = cfg.sfb_short(:);
    nsfb_s = numel(sfb_s) - 1; % 13
    xr_work = short_reorder(xr, sfb_s, false);

    if size(xmin, 1) >= nsfb_s && size(xmin, 2) >= 3
        xmin_s = max(xmin(1:nsfb_s, 1:3), 1e-12);
    else
        % Fallback proporcional si se paso xmin largo [22x1]
        xmin_flat = max(mean(xmin(:)), 1e-12);
        xmin_s = repmat(xmin_flat, nsfb_s, 3);
    end

    sf = zeros(nsfb_s, 3);
    max_sf = [15 * ones(6, 3); 7 * ones(6, 3); zeros(1, 3)];
    pf_list = 0; % En bloques cortos ISO no aplica pretab
else
    % Bloque largo / inicio / parada
    edges = cfg.sfb_long(:).';
    nsfb = numel(edges) - 1; % 22
    if numel(xmin) < nsfb
        error('outer_loop:InvalidThreshold', 'xmin no cubre las bandas largas.');
    end
    xmin_l = max(xmin(1:nsfb), 1e-12);
    if numel(pretab) < nsfb, pretab(end+1:nsfb) = 0; end
    pretab = pretab(1:nsfb);
    xr_work = xr;

    sf = zeros(nsfb, 1);
    max_sf = [15 * ones(11, 1); 7 * ones(10, 1); zeros(nsfb - 21, 1)];
    pf_list = [0, 1];
end

max_iter = 24;
best = struct();
prev_score = Inf;
no_imp_cnt = 0;
NMR_before = [];

for iter = 1:max_iter
    part2_bits = calc_part2_bits(sf, blockType, cfg);
    huff_budget = max(0, granule_budget - part2_bits);

    candidates = {};
    for pf = pf_list
        for ss = 0:1
            if blockType == 2
                sf_eff = sf * (0.5 * (1 + ss));
                [gg, ix, bits, hi] = inner_loop(xr_work, sf_eff, huff_budget, cfg, true, blockType);
                xr_rec_work = dequant_work(ix, gg, sf_eff, cfg, blockType);
                D = zeros(nsfb_s, 3);
                nmr_mat = zeros(nsfb_s, 3);
                pos = 1;
                for b = 1:nsfb_s
                    n_w = sfb_s(b + 1) - sfb_s(b);
                    for w = 1:3
                        ind = pos : (pos + n_w - 1);
                        D(b, w) = sum((xr_work(ind) - xr_rec_work(ind)).^2);
                        nmr_mat(b, w) = 10 * log10(max(D(b, w), 1e-12) / xmin_s(b, w));
                        pos = pos + n_w;
                    end
                end
                nmr = nmr_mat(:);
                score = sum(max(reshape(nmr_mat(1:12, :), [], 1), 0));
                xr_rec_out = short_reorder(xr_rec_work, sfb_s, true);
            else
                sf_eff = (sf + pf * pretab) * (0.5 * (1 + ss));
                [gg, ix, bits, hi] = inner_loop(xr_work, sf_eff, huff_budget, cfg, true, blockType);
                xr_rec_out = dequant_work(ix, gg, sf_eff, cfg, blockType);
                D = zeros(nsfb, 1);
                nmr = zeros(nsfb, 1);
                for k = 1:nsfb
                    ind = (edges(k) + 1) : edges(k + 1);
                    D(k) = sum((xr_work(ind) - xr_rec_out(ind)).^2);
                    nmr(k) = 10 * log10(max(D(k), 1e-12) / xmin_l(k));
                end
                score = sum(max(nmr(1:21), 0));
            end

            candidates{end+1} = struct('global_gain', gg, 'ix', ix, 'bits_needed', bits, ...
                'part2_bits', part2_bits, 'granule_budget', granule_budget, ...
                'huff_info', hi, 'xr_rec', xr_rec_out, 'NMR_after', nmr, 'D', D, ...
                'preflag', pf, 'scalefac_scale', ss, 'scalefac', sf, ...
                'scalefac_effective', sf_eff, 'blockType', blockType, 'PE', PE, 'score', score); %#ok<AGROW>
        end
    end

    [~, ixbest] = min(cellfun(@(q) q.score, candidates));
    current = candidates{ixbest};
    if iter == 1
        NMR_before = current.NMR_after;
        best = current;
    end
    current.NMR_before = NMR_before;
    current.iterations = iter;
    if current.score <= best.score
        best = current;
        best.NMR_before = NMR_before;
    end

    if blockType == 2
        viol_mat = reshape(current.NMR_after > 0, nsfb_s, 3);
        viol_mat(13, :) = false;
        violated = viol_mat(:);
    else
        violated = current.NMR_after > 0;
        violated(22:end) = false;
    end

    % Condicion 1: todas las bandas con factor de escala cumplen el umbral psicoacustico
    if ~any(violated), best = current; best.NMR_before = NMR_before; break; end
    % Condicion 2: estancamiento sostenido (sin mejora de distorsion excedente)
    if isfinite(prev_score) && current.score >= prev_score - 1e-9
        no_imp_cnt = no_imp_cnt + 1;
        if no_imp_cnt >= 2, break; end
    else
        no_imp_cnt = 0;
    end
    prev_score = min(prev_score, current.score);

    if blockType == 2
        if all(sf(viol_mat) >= max_sf(viol_mat)) || current.global_gain >= 255
            break;
        end
        sf(viol_mat) = min(max_sf(viol_mat), sf(viol_mat) + 1);
    else
        % Condicion 3: factores de escala o ganancia global saturados
        if all(sf(violated) >= max_sf(violated)) || current.global_gain >= 255
            break;
        end
        sf(violated) = min(max_sf(violated), sf(violated) + 1);
    end
end

gi = best;
gi.stop_reason = 'iteration_limit';
if ~any(gi.NMR_after > 0)
    gi.stop_reason = 'noise_threshold_met';
elseif gi.global_gain >= 255
    gi.stop_reason = 'global_gain_limit';
elseif (blockType == 2 && all(sf(gi.NMR_after > 0) >= max_sf(gi.NMR_after > 0))) || ...
       (blockType ~= 2 && all(sf(gi.NMR_after > 0) >= max_sf(gi.NMR_after > 0)))
    gi.stop_reason = 'scalefactor_limit';
elseif iter > 1 && gi.score >= prev_score - 1e-9
    gi.stop_reason = 'no_improvement';
end

% Actualizar reserva disponible para el siguiente granulo
total_used = gi.part2_bits + gi.bits_needed;
st.res_bits = max(0, min(max_res_bits, st.res_bits + (mean_gr_bits - total_used)));

end

%% Subfunciones auxiliares
function part2_bits = calc_part2_bits(sf, blockType, cfg)
slen1_tab = cfg.slen1_tab;
slen2_tab = cfg.slen2_tab;
if blockType == 2
    m1 = max(sf(1:6, :), [], 'all');
    m2 = max(sf(7:12, :), [], 'all');
else
    m1 = max(sf(1:11));
    m2 = max(sf(12:21));
end
b1 = 0; if m1 > 0, b1 = floor(log2(m1)) + 1; end
b2 = 0; if m2 > 0, b2 = floor(log2(m2)) + 1; end
idx = find(slen1_tab >= b1 & slen2_tab >= b2, 1);
if isempty(idx), idx = 15; end
s1 = slen1_tab(idx);
s2 = slen2_tab(idx);
if blockType == 2
    part2_bits = 3 * (6 * s1 + 6 * s2);
else
    part2_bits = 11 * s1 + 10 * s2;
end
end

function xr_rec = dequant_work(ix, gg, sf_eff, cfg, blockType)
sf_vec = zeros(576, 1);
if blockType == 2
    sfb_s = cfg.sfb_short;
    pos = 1;
    for b = 1:(length(sfb_s) - 1)
        n_w = sfb_s(b + 1) - sfb_s(b);
        for w = 1:3
            sf_vec(pos : pos + n_w - 1) = sf_eff(b, w);
            pos = pos + n_w;
        end
    end
else
    edges = cfg.sfb_long;
    for k = 1:(length(edges) - 1)
        idx = (edges(k) + 1) : edges(k + 1);
        sf_vec(idx) = sf_eff(k);
    end
end
step = 2^(0.25 * (gg - 210)) * 2.^(-sf_vec);
xr_rec = sign(ix) .* abs(ix).^(4/3) .* step;
end
