function [ix, bit_ptr] = huffman_decode(bits, info, cfg)
% HUFFMAN_DECODE Decodifica big_values y la region count1 de un granulo.
ix=zeros(576,1); bits=double(bits(:)); bit_ptr=1; total_bits=length(bits);
if info.big_values==0 && (~isfield(info,'count1') || info.count1==0), return; end
reg0_end=0; if isfield(info,'reg0_end'), reg0_end=info.reg0_end; end
reg1_end=0; if isfield(info,'reg1_end'), reg1_end=info.reg1_end; end
reg_limits=[reg0_end reg1_end info.big_values*2];
reg_tables=info.table_select(:)'; pair_start=1;
for r=1:3
    reg_end=min(576,reg_limits(r)); tab=reg_tables(r);
    if tab>0 && pair_start<=reg_end
        xl=double(cfg.huff_xlen(tab+1)); yl=double(cfg.huff_ylen(tab+1));
        linbits=double(cfg.huff_linbits(tab+1));
        len_mat=double(cfg.(sprintf('huff_len_%d',tab)));
        code_mat=double(cfg.(sprintf('huff_code_%d',tab)));
        while pair_start<reg_end && bit_ptr<=total_bits
            found=false;
            for code_len=1:min(19,total_bits-bit_ptr+1)
                chunk=bits(bit_ptr:bit_ptr+code_len-1);
                cur_code=sum(chunk.*(2.^(code_len-1:-1:0)'));
                [mx,my]=find(len_mat==code_len & code_mat==cur_code,1);
                if ~isempty(mx)
                    bit_ptr=bit_ptr+code_len; xv=mx-1; yv=my-1;
                    if linbits>0 && xv==xl-1 && bit_ptr+linbits-1<=total_bits
                        xv=xv+read_uint(bits(bit_ptr:bit_ptr+linbits-1)); bit_ptr=bit_ptr+linbits;
                    end
                    if xv>0 && bit_ptr<=total_bits
                        if bits(bit_ptr), xv=-xv; end; bit_ptr=bit_ptr+1;
                    end
                    if linbits>0 && yv==yl-1 && bit_ptr+linbits-1<=total_bits
                        yv=yv+read_uint(bits(bit_ptr:bit_ptr+linbits-1)); bit_ptr=bit_ptr+linbits;
                    end
                    if yv>0 && bit_ptr<=total_bits
                        if bits(bit_ptr), yv=-yv; end; bit_ptr=bit_ptr+1;
                    end
                    ix(pair_start:pair_start+1)=[xv;yv];
                    pair_start=pair_start+2; found=true; break;
                end
            end
            if ~found, break; end
        end
    else
        pair_start=max(pair_start,reg_end+1);
    end
end

% count1table_select=0 selecciona tabla 32; valor 1, tabla 33.
if isfield(info,'count1table_select') && info.count1table_select~=0
    c1_entries=double(cfg.huff_count1_33);
else
    c1_entries=double(cfg.huff_count1_32);
end
if isfield(info,'count1'), count1_end=min(576,info.big_values*2+info.count1*4);
else, count1_end=576; end
while pair_start+3<=576 && pair_start<=count1_end && bit_ptr<=total_bits
    found=false;
    for code_len=1:min(8,total_bits-bit_ptr+1)
        cur_code=read_uint(bits(bit_ptr:bit_ptr+code_len-1));
        match=find(c1_entries(:,5)==code_len & c1_entries(:,6)==cur_code,1);
        if ~isempty(match)
            bit_ptr=bit_ptr+code_len;
            q=c1_entries(match,1:4)';
            for n=1:4
                if q(n)>0 && bit_ptr<=total_bits
                    if bits(bit_ptr), q(n)=-q(n); end
                    bit_ptr=bit_ptr+1;
                end
            end
            ix(pair_start:pair_start+3)=q;
            pair_start=pair_start+4; found=true; break;
        end
    end
    if ~found, break; end
end
end

function value=read_uint(bits)
bits=double(bits(:));
value=sum(bits.*(2.^(numel(bits)-1:-1:0)'));
end
