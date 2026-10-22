function bytes = pack_bits_msb(bits)
% PACK_BITS_MSB Empaqueta un vector de bits binarios en un vector uint8 (MSB primero)
%
%   bytes = pack_bits_msb(bits)
%
%   bits: Vector columna o fila de ceros y unos

bits = double(bits(:));
n_bits = length(bits);
n_pad = mod(8 - mod(n_bits, 8), 8);
if n_pad > 0
    bits = [bits; zeros(n_pad, 1)];
end

n_bytes = length(bits) / 8;
bits_mat = reshape(bits, 8, n_bytes);
weights = [128; 64; 32; 16; 8; 4; 2; 1];

bytes = uint8(sum(bits_mat .* weights, 1))';

end
