function x_rec = mp3_decode(mp3In, wavOut)
% MP3_DECODE Decodificador MPEG-1 Layer III mono usado por este proyecto.
fid=fopen(mp3In,'r');
if fid==-1, error('No se pudo abrir el archivo MP3: %s',mp3In); end
raw_bytes=fread(fid,Inf,'uint8=>uint8'); fclose(fid);
if length(raw_bytes)<32, error('Archivo MP3 demasiado corto o corrupto.'); end
bits_all=zeros(length(raw_bytes)*8,1);
for b=1:length(raw_bytes)
    bits_all((b-1)*8+(1:8))=bitget(raw_bytes(b),8:-1:1)';
end
cfg=mp3_config(44100,128);
st_dec=mp3_state_init(cfg);
ptr=1; total_bits=length(bits_all); pcm_frames={}; frame_count=0;
while ptr+31<=total_bits
    sync_found=false;
    while ptr+10<=total_bits
        if all(bits_all(ptr:ptr+10)==1), sync_found=true; break; end
        ptr=ptr+1;
    end
    if ~sync_found, break; end
    header_start=ptr;
    if header_start+31>total_bits, break; end
    br_idx_bits=bits_all(header_start+16:header_start+19);
    br_idx=sum(br_idx_bits.*[8;4;2;1]);
    switch br_idx
        case 5, bitrate=64;
        case 7, bitrate=96;
        case 9, bitrate=128;
        case 11, bitrate=192;
        otherwise, bitrate=128;
    end
    cfg.bitrate=bitrate;
    pad_bit=bits_all(header_start+22);
    frame_bytes=floor(144*bitrate*1000/cfg.fs+pad_bit);
    frame_bits=frame_bytes*8;
    if header_start+frame_bits-1>total_bits, break; end

    % Side information mono (136 bits); this encoder currently uses no scfsi.
    side_start=header_start+32;
    side_bits=bits_all(side_start:side_start+135);
    scfsi=side_bits(15:18);
    gr_info=struct(); s_ptr=19;
    for gr=1:2
        p23_b=side_bits(s_ptr:s_ptr+11); s_ptr=s_ptr+12;
        bv_b=side_bits(s_ptr:s_ptr+8); s_ptr=s_ptr+9;
        gg_b=side_bits(s_ptr:s_ptr+7); s_ptr=s_ptr+8;
        sc_comp=side_bits(s_ptr:s_ptr+3); s_ptr=s_ptr+4; %#ok<NASGU>
        win_f=side_bits(s_ptr); s_ptr=s_ptr+1; %#ok<NASGU>
        t0_b=side_bits(s_ptr:s_ptr+4); s_ptr=s_ptr+5;
        t1_b=side_bits(s_ptr:s_ptr+4); s_ptr=s_ptr+5;
        t2_b=side_bits(s_ptr:s_ptr+4); s_ptr=s_ptr+5;
        reg0_b=side_bits(s_ptr:s_ptr+3); s_ptr=s_ptr+4;
        reg1_b=side_bits(s_ptr:s_ptr+2); s_ptr=s_ptr+3;
        preflag=side_bits(s_ptr); s_ptr=s_ptr+1;
        sc_scale=side_bits(s_ptr); s_ptr=s_ptr+1;
        c1_tab=side_bits(s_ptr); s_ptr=s_ptr+1;
        gr_info(gr).part2_3_length=sum(p23_b.*(2.^(11:-1:0)'));
        gr_info(gr).big_values=sum(bv_b.*(2.^(8:-1:0)'));
        gr_info(gr).global_gain=sum(gg_b.*(2.^(7:-1:0)'));
        gr_info(gr).table_select=[sum(t0_b.*(2.^(4:-1:0)'),1), ...
                                  sum(t1_b.*(2.^(4:-1:0)'),1), ...
                                  sum(t2_b.*(2.^(4:-1:0)'),1)];
        r0=sum(reg0_b.*(2.^(3:-1:0)'));
        r1=sum(reg1_b.*(2.^(2:-1:0)'));
        gr_info(gr).reg0_end=r0*2;
        gr_info(gr).reg1_end=(r0+r1)*2;
        gr_info(gr).preflag=preflag;
        gr_info(gr).scalefac_scale=sc_scale;
        gr_info(gr).count1table_select=c1_tab;
        gr_info(gr).count1=max(0,floor((576-2*gr_info(gr).big_values)/4));
        gr_info(gr).blockType=0;
    end

    % Local format: main_data immediately follows side info; no reservoir.
    m_ptr=side_start+136;
    frame_pcm=zeros(1152,1);
    groups={1:6,7:11,12:16,17:21};
    previous_scalefac=zeros(21,1);
    for gr=1:2
        scalefac=zeros(21,1); send=true(21,1);
        if gr==2
            for k=1:4, if scfsi(k), send(groups{k})=false; end, end
        end
        for sfb=1:21
            if send(sfb) && m_ptr+3<=total_bits
                sf_bits=bits_all(m_ptr:m_ptr+3);
                scalefac(sfb)=sum(sf_bits.*[8;4;2;1]);
                m_ptr=m_ptr+4;
            elseif ~send(sfb)
                scalefac(sfb)=previous_scalefac(sfb);
            end
        end
        previous_scalefac=scalefac;
        part2_length=4*sum(send);
        part3_length=max(0,gr_info(gr).part2_3_length-part2_length);
        if m_ptr+part3_length-1<=total_bits && part3_length>0
            huff_bits_rem=bits_all(m_ptr:m_ptr+part3_length-1);
            [ix,~]=huffman_decode(huff_bits_rem,gr_info(gr),cfg);
            m_ptr=m_ptr+part3_length;
        else
            ix=zeros(576,1);
            m_ptr=m_ptr+part3_length;
        end
        sfb_edges=cfg.sfb_long;
        sf_vec=zeros(576,1);
        for k=1:21
            idx=(sfb_edges(k)+1):sfb_edges(k+1);
            sf_vec(idx)=scalefac(k);
        end
        if isfield(cfg,'pretab'), pretab=cfg.pretab(:); else
            pretab=[zeros(11,1);ones(4,1);2*ones(2,1);3*ones(3,1);2];
        end
        if numel(pretab)<21, pretab(end+1:21)=0; end
        sf_eff=(scalefac(1:21)+gr_info(gr).preflag*pretab(1:21))* ...
               (0.5*(1+gr_info(gr).scalefac_scale));
        for k=1:21
            idx=(sfb_edges(k)+1):sfb_edges(k+1);
            sf_vec(idx)=sf_eff(k);
        end
        step=2^(0.25*(gr_info(gr).global_gain-210))*2.^(-sf_vec);
        xr_dec=sign(ix).*abs(ix).^(4/3).*step;
        xr_rec=alias_reconstruction(xr_dec,gr_info(gr).blockType);
        [S_rec,st_dec]=hybrid_imdct(xr_rec,gr_info(gr).blockType,st_dec,cfg);
        [pcm_gr,st_dec]=polyphase_synthesis(S_rec,st_dec,cfg);
        out_idx=(gr-1)*576+(1:576);
        frame_pcm(out_idx)=pcm_gr;
    end
    frame_count=frame_count+1;
    pcm_frames{frame_count}=frame_pcm;
    ptr=header_start+frame_bits;
end
x_rec=cell2mat(pcm_frames');
if ~isempty(x_rec) && max(abs(x_rec))>10, x_rec=x_rec/32768; end
x_rec=max(-1,min(1,x_rec));
if nargin>=2 && ~isempty(wavOut)
    audiowrite(wavOut,x_rec,cfg.fs);
    fprintf('Archivo WAV reconstruido guardado en: %s\n',wavOut);
end
end
