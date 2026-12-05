%% TEST_SCFSi - Ahorro medido con musica_densa.wav
% Compara scalefactors de cada par de granulos y cuenta los bits omitidos.
clear; close all; clc;
this_dir=fileparts(mfilename('fullpath'));
datos_dir=fullfile(this_dir,'..','datos');
[x,fs]=audioread(fullfile(datos_dir,'musica_densa.wav'));
x=x(:,1); cfg=mp3_config(fs,128); st=mp3_state_init(cfg);
n_frames=floor(length(x)/cfg.samples_per_frame);
saved=zeros(n_frames,1); baseline=0;
for fr=1:n_frames
    pcm=get_frame(x,fr,cfg); gi=struct();
    for gr=1:2
        [S,st]=polyphase_analysis(pcm,gr,st,cfg);
        [psy,st]=psymodel2(pcm,gr,st,cfg);
        [xr,st]=hybrid_mdct(S,psy.blockType,st,cfg);
        xr=alias_reduction(xr,psy.blockType);
        [gi_tmp,st]=outer_loop(xr,psy.xmin,st,cfg);
        if gr==1, gi=gi_tmp; else, gi(2)=gi_tmp; end
    end
    [~,st]=format_frame(gi,st,cfg);
    saved(fr)=st.scfsi_last_saved_bits;
    baseline=baseline+84;
end
fprintf('Archivo: musica_densa.wav (%d Hz)\n',fs);
fprintf('Tramas analizadas: %d\n',n_frames);
fprintf('Bits de scalefactor sin scfsi (solo granulo 2): %d\n',baseline);
fprintf('Bits ahorrados por scfsi: %d\n',sum(saved));
fprintf('Reduccion de bits de scalefactor: %.2f %%\n',100*sum(saved)/max(1,baseline));
