function crc_bits = crc16_mp3(protected_bits)
% CRC16_MP3 Calcula CRC-16 ISO/IEC 11172-3 con polinomio x^16 + x^15 + x^2 + 1
%
%   crc_bits = crc16_mp3(protected_bits)
%
%   protected_bits: Vector de 152 bits [header(17:32); side_info(1:136)] (mono)
%   crc_bits:       Vector columna de 16 bits MSB primero

protected_bits = double(protected_bits(:));
crc = uint16(65535); % 0xFFFF
poly = uint16(32773); % 0x8005: x^16 + x^15 + x^2 + 1

for k = 1:numel(protected_bits)
    msb = bitget(crc, 16);
    crc = bitshift(bitand(crc, uint16(32767)), 1);
    if xor(logical(msb), logical(protected_bits(k)))
        crc = bitxor(crc, poly);
    end
end

crc_bits = zeros(16, 1);
for col = 1:16
    crc_bits(col) = double(bitget(crc, 17 - col));
end

end
