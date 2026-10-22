function xr = alias_reduction(xr, blockType)
% ALIAS_REDUCTION Atenuacion de componentes de alias en la MDCT (MPEG-1 Layer III)
%
%   xr = alias_reduction(xr, blockType)
%
%   Aplica 8 mariposas ortogonales en cada una de las 31 fronteras entre
%   subbandas. Solo se aplica en bloques largos (blockType ~= 2).
%   En bloques cortos se omite ya que la dispersion temporal es prioritaria.

if blockType == 2
    % No se aplica reduccion de alias en bloques cortos
    return;
end

% Coeficientes normativos c_i (Tabla B.9 de ISO/IEC 11172-3)
c_alias = [-0.6, -0.535, -0.33, -0.185, -0.095, -0.041, -0.0142, -0.0037];
cs = 1 ./ sqrt(1 + c_alias.^2);
ca = c_alias ./ sqrt(1 + c_alias.^2);

% Aplicar 8 mariposas en cada una de las 31 fronteras (s = 1..31)
% Ecuacion (9):
%   x'_{18s-1-i} = x_{18s-1-i} * cs,i + x_{18s+i} * ca,i
%   x'_{18s+i}   = x_{18s+i}   * cs,i - x_{18s-1-i} * ca,i
% En indexacion 1-based de MATLAB:
%   18s - 1 - i  -> 18s - i
%   18s + i      -> 18s + 1 + i
for s = 1:31
    for i = 0:7
        idx_u = 18 * s - i;
        idx_d = 18 * s + 1 + i;
        
        bu = xr(idx_u) * cs(i + 1) + xr(idx_d) * ca(i + 1);
        bd = xr(idx_d) * cs(i + 1) - xr(idx_u) * ca(i + 1);
        
        xr(idx_u) = bu;
        xr(idx_d) = bd;
    end
end

end
