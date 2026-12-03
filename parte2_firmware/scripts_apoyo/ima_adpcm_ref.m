%% MT417 - Laboratorio 3-4 (Problema 10c)
% Implementacion de referencia bit-exacta de IMA ADPCM en MATLAB
% Bloques de nBlockAlign = 256 bytes (4 B cabecera + 252 B datos = 505 muestras/bloque)
% Razon de compresion exacta = (505 * 2) / 256 = 3.9453:1

function ima_adpcm_ref()
    fs = 22050;
    t = (0:2*fs-1)' / fs;
    x = int16(round(0.7 * 32767 * sin(2*pi*1000*t)));

    [blocks, totalSamples] = ima_adpcm_encode(x);
    y = ima_adpcm_decode(blocks, totalSamples);

    xd = double(x);
    yd = double(y);
    err = xd - yd;
    snr_db = 10 * log10(sum(xd.^2) / (sum(err.^2) + eps));
    ratio = (numel(x) * 2) / numel(blocks);

    fprintf('[IMA ADPCM MATLAB] Muestras=%d | Bloques=%d | Razon=%.3f:1 | SNR=%.2f dB\n', ...
            totalSamples, numel(blocks)/256, ratio, snr_db);
end

function [stepTable, indexTable] = ima_tables()
    indexTable = [-1 -1 -1 -1 2 4 6 8 -1 -1 -1 -1 2 4 6 8];
    stepTable = [ ...
        7 8 9 10 11 12 13 14 16 17 ...
        19 21 23 25 28 31 34 37 41 45 ...
        50 55 60 66 73 80 88 97 107 118 ...
        130 143 157 173 190 209 230 253 279 307 ...
        337 371 408 449 494 544 598 658 724 796 ...
        876 963 1060 1166 1282 1411 1552 1707 1878 2066 ...
        2272 2499 2749 3024 3327 3660 4026 4428 4871 5358 ...
        5894 6484 7132 7845 8630 9493 10442 11487 12635 13899 ...
        15289 16818 18500 20350 22385 24623 27086 29794 32767];
end

function [bytesOut, totalSamples] = ima_adpcm_encode(pcm)
    [stepTable, indexTable] = ima_tables();
    pcm = int32(pcm(:));
    totalSamples = numel(pcm);
    samplesPerBlock = 505;
    nBlocks = ceil(totalSamples / samplesPerBlock);
    bytesOut = zeros(nBlocks * 256, 1, 'uint8');

    stepIdx = 0; % 0..88
    for b = 1:nBlocks
        s0 = (b - 1) * samplesPerBlock + 1;
        s1 = min(s0 + samplesPerBlock - 1, totalSamples);
        chunk = pcm(s0:s1);
        pred = chunk(1);

        base = (b - 1) * 256;
        p16 = typecast(int16(pred), 'uint8');
        bytesOut(base + 1) = p16(1);
        bytesOut(base + 2) = p16(2);
        bytesOut(base + 3) = uint8(stepIdx);
        bytesOut(base + 4) = uint8(0);

        outPos = base + 5;
        nChunk = numel(chunk);
        for pair = 0:251
            i0 = 2 + 2 * pair;
            i1 = i0 + 1;
            v0 = pred; if i0 <= nChunk, v0 = chunk(i0); end
            [n0, pred, stepIdx] = enc_nibble(v0, pred, stepIdx, stepTable, indexTable);
            v1 = pred; if i1 <= nChunk, v1 = chunk(i1); end
            [n1, pred, stepIdx] = enc_nibble(v1, pred, stepIdx, stepTable, indexTable);
            bytesOut(outPos) = uint8(bitor(bitand(n0, 15), bitshift(bitand(n1, 15), 4)));
            outPos = outPos + 1;
        end
    end
end

function pcmOut = ima_adpcm_decode(bytesIn, totalSamples)
    [stepTable, indexTable] = ima_tables();
    nBlocks = floor(numel(bytesIn) / 256);
    pcmOut = zeros(nBlocks * 505, 1, 'int16');
    k = 1;
    for b = 1:nBlocks
        base = (b - 1) * 256;
        pred = int32(typecast(bytesIn(base+1:base+2), 'int16'));
        stepIdx = double(bytesIn(base + 3));
        stepIdx = min(max(stepIdx, 0), 88);
        pcmOut(k) = int16(pred); k = k + 1;
        for j = 1:252
            by = double(bytesIn(base + 4 + j));
            [pred, stepIdx] = dec_nibble(bitand(by, 15), pred, stepIdx, stepTable, indexTable);
            pcmOut(k) = int16(pred); k = k + 1;
            [pred, stepIdx] = dec_nibble(bitshift(by, -4), pred, stepIdx, stepTable, indexTable);
            pcmOut(k) = int16(pred); k = k + 1;
        end
    end
    if nargin >= 2 && totalSamples < numel(pcmOut)
        pcmOut = pcmOut(1:totalSamples);
    end
end

function [nibble, pred, stepIdx] = enc_nibble(sample, pred, stepIdx, stepTable, indexTable)
    step = stepTable(stepIdx + 1);
    diff = double(sample - pred);
    signBit = 0;
    if diff < 0
        signBit = 8;
        diff = -diff;
    end
    code = 0;
    vpdiff = floor(step / 8);
    if diff >= step, code = code + 4; diff = diff - step; vpdiff = vpdiff + step; end
    step = floor(step / 2);
    if diff >= step, code = code + 2; diff = diff - step; vpdiff = vpdiff + step; end
    step = floor(step / 2);
    if diff >= step, code = code + 1; vpdiff = vpdiff + step; end

    if signBit > 0
        pred = pred - int32(vpdiff);
    else
        pred = pred + int32(vpdiff);
    end
    pred = min(max(pred, int32(-32768)), int32(32767));
    nibble = code + signBit;
    stepIdx = min(max(stepIdx + indexTable(nibble + 1), 0), 88);
end

function [pred, stepIdx] = dec_nibble(nibble, pred, stepIdx, stepTable, indexTable)
    step = stepTable(stepIdx + 1);
    vpdiff = floor(step / 8);
    if bitand(nibble, 4), vpdiff = vpdiff + step; end
    if bitand(nibble, 2), vpdiff = vpdiff + floor(step / 2); end
    if bitand(nibble, 1), vpdiff = vpdiff + floor(step / 4); end
    if bitand(nibble, 8)
        pred = pred - int32(vpdiff);
    else
        pred = pred + int32(vpdiff);
    end
    pred = min(max(pred, int32(-32768)), int32(32767));
    stepIdx = min(max(stepIdx + indexTable(nibble + 1), 0), 88);
end
