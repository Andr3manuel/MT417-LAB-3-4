function [bits, st] = format_frame(gi, st, cfg)
% FORMAT_FRAME Serializa una trama MPEG-1 Layer III mono del proyecto.
R=cfg.bitrate*1000; frame_slots=144*R/cfg.fs;
base_bytes=floor(frame_slots); rem_slots=frame_slots-base_bytes;
if isfield(st,'padding_accum'), st.padding_accum=st.padding_accum+rem_slots;
else, st.padding_accum=rem_slots; end
if st.padding_accum>=1, padding_bit=1; st.padding_accum=st.padding_accum-1;
else, padding_bit=0; end
frame_bytes=base_bytes+padding_bit; total_frame_bits=8*frame_bytes;
sync=ones(11,1); id=[1;1]; layer=[0;1]; prot=1;
switch cfg.bitrate
    case 64, br_idx=5;
    case 96, br_idx=7;
    case 128, br_idx=9;
    case 192, br_idx=11;
    otherwise, br_idx=9;
end
header=[sync;id;layer;prot;int_to_bits(br_idx,4);[0;0];padding_bit;0; ...
        [1;1];[0;0];0;1;[0;0]];

% scfsi: reuse equal scalefactor groups from granule 1 in granule 2.
groups={1:6,7:11,12:16,17:21};
sf1=gi(1).scalefac(1:21); sf2=gi(2).scalefac(1:21);
scfsi=zeros(4,1);
for k=1:4, scfsi(k)=all(sf1(groups{k})==sf2(groups{k})); end
side_info=[zeros(9,1);zeros(5,1);scfsi];
gr_huff_bits=cell(2,1); scalefac_bits=cell(2,1);
for gr=1:2
    g=gi(gr); [h_bits,~,h_info]=huffman_encode(g.ix,cfg);
    gr_huff_bits{gr}=h_bits;
    send=true(21,1);
    if gr==2
        for k=1:4, if scfsi(k), send(groups{k})=false; end, end
    end
    scalefac_bits{gr}=int_to_bits(g.scalefac(send),4);
    part2_3_length=length(scalefac_bits{gr})+length(h_bits);
    p23_bits=int_to_bits(part2_3_length,12);
    bv_bits=int_to_bits(h_info.big_values,9);
    gg_bits=int_to_bits(g.global_gain,8);
    scf_comp=zeros(4,1); win_flag=0;
    t0_b=int_to_bits(h_info.table_select(1),5);
    t1_b=int_to_bits(h_info.table_select(2),5);
    t2_b=int_to_bits(h_info.table_select(3),5);
    reg0_end=0; if isfield(h_info,'reg0_end'), reg0_end=h_info.reg0_end; end
    reg1_end=0; if isfield(h_info,'reg1_end'), reg1_end=h_info.reg1_end; end
    reg0_cnt=int_to_bits(min(15,floor(reg0_end/2)),4);
    reg1_cnt=int_to_bits(min(7,floor(max(0,reg1_end-reg0_end)/2)),3);
    preflag=0; if isfield(g,'preflag'), preflag=double(g.preflag~=0); end
    sc_scale=0; if isfield(g,'scalefac_scale'), sc_scale=double(g.scalefac_scale~=0); end
    count1_tab=double(h_info.count1table_select~=0);
    gr_side=[p23_bits;bv_bits;gg_bits;scf_comp;win_flag; ...
             t0_b;t1_b;t2_b;reg0_cnt;reg1_cnt;preflag;sc_scale;count1_tab];
    side_info=[side_info;gr_side];
end
main_data=[];
for gr=1:2, main_data=[main_data;scalefac_bits{gr};gr_huff_bits{gr}]; end %#ok<AGROW>
fixed_part=[header;side_info;main_data];
padding_len=total_frame_bits-length(fixed_part);
if padding_len>=0, bits=[fixed_part;zeros(padding_len,1)];
else, bits=fixed_part(1:total_frame_bits); end
saved=4*sum(cellfun(@numel,groups(scfsi~=0)));
if isfield(st,'scfsi_saved_bits'), st.scfsi_saved_bits=st.scfsi_saved_bits+saved;
else, st.scfsi_saved_bits=saved; end
st.scfsi_last_saved_bits=saved;
end

function b=int_to_bits(vals,n_bits)
vals=vals(:); b_mat=zeros(length(vals),n_bits);
for col=1:n_bits, b_mat(:,col)=bitget(vals,n_bits-col+1); end
b=reshape(b_mat',[],1);
end
