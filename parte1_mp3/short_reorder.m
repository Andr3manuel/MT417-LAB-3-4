function xr_out = short_reorder(xr_in, sfb_short, is_inverse)
% SHORT_REORDER Reordenamiento ISO/IEC 11172-3 de bloques cortos por (sfb, ventana)
%
%   xr_out = short_reorder(xr_in, sfb_short, is_inverse)
%
%   hybrid_mdct entrega bloques cortos intercalados por frecuencia:
%   xr(3*f + w + 1), con f = 0..191 y w = 0..2.
%   Antes de Huffman se reordena por banda sfb_short y ventana (is_inverse=false);
%   en el decodificador se aplica la permutacion inversa (is_inverse=true).

if nargin < 3
    is_inverse = false;
end

xr_in = xr_in(:);
xr_out = zeros(576, 1);
num_sfb = length(sfb_short) - 1;

pos = 1;
if ~is_inverse
    for b = 1:num_sfb
        f_start = sfb_short(b);
        f_end   = sfb_short(b + 1) - 1;
        for w = 0:2
            idx = 3 * (f_start:f_end) + w + 1;
            n_el = length(idx);
            xr_out(pos : pos + n_el - 1) = xr_in(idx);
            pos = pos + n_el;
        end
    end
else
    for b = 1:num_sfb
        f_start = sfb_short(b);
        f_end   = sfb_short(b + 1) - 1;
        for w = 0:2
            idx = 3 * (f_start:f_end) + w + 1;
            n_el = length(idx);
            xr_out(idx) = xr_in(pos : pos + n_el - 1);
            pos = pos + n_el;
        end
    end
end

end
