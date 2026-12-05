function [gi, st] = outer_loop(xr, xmin, st, cfg)
% OUTER_LOOP Cuantizacion iterativa por granulo (mono, MPEG-1 Layer III).
% Se prueban las cuatro combinaciones ISO de preflag/scalefac_scale. El
% reservorio se gestiona al serializar la trama, no mediante una cuenta
% contable independiente en este lazo.
xr = xr(:);
if numel(xr) ~= 576
    error('outer_loop:InvalidGranule','xr debe contener 576 coeficientes.');
end
edges = cfg.sfb_long(:).';
nsfb = numel(edges)-1;
if numel(xmin) < nsfb
    error('outer_loop:InvalidThreshold','xmin no cubre las bandas largas.');
end
xmin = max(xmin(1:nsfb),1e-12);
if isfield(cfg,'pretab')
    pretab = cfg.pretab(:);
else
    pretab = [zeros(11,1);ones(4,1);2*ones(2,1);3*ones(3,1);2];
end
if numel(pretab) < nsfb, pretab(end+1:nsfb)=0; end
pretab = pretab(1:nsfb);

% Presupuesto compatible con el contenedor CBR mono. La asignacion final
% de bytes y el prestamo entre tramas se resuelven en format_frame.
frame_bytes = floor(144*cfg.bitrate*1000/cfg.fs);
frame_bits = 8*frame_bytes;
main_bits = max(0,frame_bits-32-136);
granule_budget = floor(main_bits/2);
scalefac_budget = 21*4;
huff_budget = max(0,granule_budget-scalefac_budget);

sf = zeros(nsfb,1);
max_sf = 15;
max_iter = 32;
best = struct();
prev_score = Inf;
NMR_before = [];
for iter = 1:max_iter
    candidates = cell(4,1);
    cidx = 0;
    for pf = 0:1
        for ss = 0:1
            cidx = cidx+1;
            sf_effective = (sf + pf*pretab) * (0.5*(1+ss));
            [gg,ix,bits,hi] = inner_loop(xr,sf_effective,huff_budget,cfg,true);
            exp_sf = (sf + pf*pretab) * (0.5*(1+ss));
            step = 2^(0.25*(gg-210))*2.^(-expand_sf(exp_sf,edges));
            xr_rec = sign(ix).*abs(ix).^(4/3).*step;
            D = zeros(nsfb,1); nmr = zeros(nsfb,1);
            for k=1:nsfb
                ind=(edges(k)+1):edges(k+1);
                D(k)=sum((xr(ind)-xr_rec(ind)).^2);
                nmr(k)=10*log10(max(D(k),1e-12)/xmin(k));
            end
            score=sum(max(nmr,0));
            candidates{cidx}=struct('global_gain',gg,'ix',ix,'bits_needed',bits, ...
                'huff_info',hi,'xr_rec',xr_rec,'NMR_after',nmr,'D',D, ...
                'preflag',pf,'scalefac_scale',ss,'scalefac',sf, ...
                'scalefac_effective',sf_effective,'score',score);
        end
    end
    [~,ixbest]=min(cellfun(@(q) q.score,candidates));
    current=candidates{ixbest};
    if iter==1, NMR_before=current.NMR_after; end
    current.NMR_before=NMR_before;
    current.iterations=iter;
    best=current;
    violated=current.NMR_after>0;

    % Condicion 1: todas las bandas cumplen el umbral psicoacustico.
    if ~any(violated), break; end
    % Condicion 2: el lazo no reduce la distorsion excedente en esta vuelta.
    if isfinite(prev_score) && current.score >= prev_score-1e-9, break; end
    prev_score=current.score;
    % Condicion 3: no queda margen de escala o de ganancia global.
    if all(sf(violated)>=max_sf) || current.global_gain>=255, break; end
    sf(violated)=min(max_sf,sf(violated)+1);
end
gi=best;
gi.stop_reason='iteration_limit';
if ~any(gi.NMR_after>0), gi.stop_reason='noise_threshold_met';
elseif gi.global_gain>=255, gi.stop_reason='global_gain_limit';
elseif all(sf(gi.NMR_after>0)>=max_sf), gi.stop_reason='scalefactor_limit';
elseif iter>1 && gi.score>=prev_score-1e-9, gi.stop_reason='no_improvement'; end
% Preserve state fields. The actual reservoir byte count is set by frame assembly.
if ~isfield(st,'res_bits'), st.res_bits=0; end
end

function v = expand_sf(sf,edges)
v=zeros(576,1);
for k=1:numel(sf)
    idx=(edges(k)+1):edges(k+1);
    v(idx)=sf(k);
end
end
