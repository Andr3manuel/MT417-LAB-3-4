%% TEST_PROBLEMA5 - Validacion del flujo y errores de canal
% Evalua formateo, reconstruccion local y errores solo en main_data.
clear; close all; clc;
this_dir = fileparts(mfilename('fullpath'));
root_dir = fullfile(this_dir, '..');
datos_dir = fullfile(root_dir, 'datos');
cfg = mp3_config(44100, 128);

%% (a) Regla de padding a 44.1 kHz
bitrates = [64 96 128 192];
fs = 44100;
fprintf('Tasa | bytes base | fraccion de padding\n');
for r = bitrates
    slots = 144 * r * 1000 / fs;
    fprintf('%4d | %10d | %.4f\n', r, floor(slots), slots-floor(slots));
end

%% (b,c) Codificacion, decodificacion y comparacion
wav_in = fullfile(datos_dir, 'tono_puro.wav');
mp3_out = fullfile(datos_dir, 'salida_tono_128k.mp3');
wav_out = fullfile(datos_dir, 'reconstruido_tono_128k.wav');
mp3_encode(wav_in, mp3_out, 128);
x_rec = mp3_decode(mp3_out, wav_out);
[x_orig, fs_orig] = audioread(wav_in);
x_orig = x_orig(:,1);
assert(fs_orig == cfg.fs, 'La frecuencia de muestreo no coincide con la configuracion.');
d_nominal = 1057;
eval_start = 3000;
eval_len = min([25000, length(x_orig)-eval_start+1, length(x_rec)-eval_start-d_nominal]);
assert(eval_len > 0, 'No hay suficientes muestras para comparar la reconstruccion.');
s_orig = x_orig(eval_start:eval_start+eval_len-1);
best_snr = -Inf; best_d = d_nominal;
for d_try = d_nominal-25:d_nominal+25
    i0 = eval_start + d_try;
    if i0+eval_len-1 <= length(x_rec)
        candidate = x_rec(i0:i0+eval_len-1);
        err = s_orig-candidate;
        snr_try = 10*log10(sum(s_orig.^2)/max(sum(err.^2),eps));
        if snr_try > best_snr, best_snr=snr_try; best_d=d_try; end
    end
end
fprintf('SNR local a 128 kbit/s: %.2f dB (retardo %d muestras)\n',best_snr,best_d);

%% (d) BER solo dentro de main_data
fid=fopen(mp3_out,'r');
assert(fid~=-1,'No se pudo abrir el MP3 generado.');
raw_bytes=fread(fid,Inf,'uint8=>uint8'); fclose(fid);
raw_bits=zeros(8*numel(raw_bytes),1);
for k=1:numel(raw_bytes)
    raw_bits((k-1)*8+(1:8))=bitget(raw_bytes(k),8:-1:1)';
end
main_data_mask=false(size(raw_bits));
ptr=1; frame_count=0;
while ptr+31 <= numel(raw_bits)
    while ptr+10 <= numel(raw_bits) && ~all(raw_bits(ptr:ptr+10)==1), ptr=ptr+1; end
    if ptr+31 > numel(raw_bits), break; end
    h=raw_bits(ptr:ptr+31);
    br_idx=sum(h(17:20)'.*[8 4 2 1]);
    br_kbps=[0 32 40 48 56 64 80 96 112 128 160 192 224 256 320];
    if br_idx<1 || br_idx>14 || br_kbps(br_idx+1)==0
        ptr=ptr+1; continue;
    end
    fs_idx=sum(h(21:22)'.*[2 1]);
    fs_table=[44100 48000 32000];
    if fs_idx>2, ptr=ptr+1; continue; end
    frame_bytes=floor(144*br_kbps(br_idx+1)*1000/fs_table(fs_idx+1)+h(23));
    frame_end=ptr+8*frame_bytes-1;
    data_start=ptr+32+136;
    if frame_end>numel(raw_bits), break; end
    if data_start<=frame_end, main_data_mask(data_start:frame_end)=true; end
    frame_count=frame_count+1;
    ptr=frame_end+1;
end
assert(frame_count>0 && any(main_data_mask),'No se encontraron tramas MPEG validas para BER.');
main_positions=find(main_data_mask);
ber_list=[1e-5 1e-4]; snr_ber=zeros(size(ber_list));
rng(456);
for k=1:numel(ber_list)
    corrupted_bits=raw_bits;
    num_errors=round(ber_list(k)*numel(main_positions));
    if num_errors>0
        chosen=main_positions(randperm(numel(main_positions),num_errors));
        corrupted_bits(chosen)=1-corrupted_bits(chosen);
    end
    corrupted_bytes=pack_bits_msb(corrupted_bits);
    corrupt_path=fullfile(datos_dir,sprintf('corrupt_ber_%.0e.mp3',ber_list(k)));
    fid=fopen(corrupt_path,'w'); assert(fid~=-1,'No se pudo crear el archivo corrupto.');
    fwrite(fid,corrupted_bytes,'uint8'); fclose(fid);
    try
        x_bad=mp3_decode(corrupt_path);
        i0=eval_start+best_d;
        n=min([eval_len,length(x_bad)-i0+1,length(x_orig)-eval_start+1]);
        n=max(0,n);
        if n>0
            s_bad=x_bad(i0:i0+n-1);
            err=s_orig(1:n)-s_bad;
            snr_ber(k)=10*log10(sum(s_orig(1:n).^2)/max(sum(err.^2),eps));
        else
            snr_ber(k)=NaN;
        end
    catch ME
        warning('No se pudo decodificar BER %.0e: %s',ber_list(k),ME.message);
        snr_ber(k)=NaN;
    end
    fprintf('BER %.0e: %d bits alterados en main_data; SNR %.2f dB\n',ber_list(k),num_errors,snr_ber(k));
end
fprintf('Tramas examinadas: %d; bits elegibles: %d. Cabeceras y side info quedaron intactos.\n',frame_count,numel(main_positions));
