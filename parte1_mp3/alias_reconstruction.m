function xr = alias_reconstruction(xr, blockType)
% ALIAS_RECONSTRUCTION Reconstruccion de alias en el decodificador (MPEG-1 Layer III)
%
%   xr = alias_reconstruction(xr, blockType)
%
%   Aplica la matriz transpuesta (inversa ortogonal) de las 8 mariposas
%   en las 31 fronteras entre subbandas para bloques largos.

if blockType == 2
    return;
end

% Coeficientes normativos c_i (Tabla B.9 de ISO/IEC 11172-3)
c_alias = [-0.6, -0.535, -0.33, -0.185, -0.095, -0.041, -0.0142, -0.0037];
cs = 1 ./ sqrt(1 + c_alias.^2);
ca = c_alias ./ sqrt(1 + c_alias.^2);

% Aplicar mariposas inversas (signos opuestos en los terminos cruzados)
for s = 1:31
    for i = 0:7
        idx_u = 18 * s - i;
        idx_d = 18 * s + 1 + i;
        
        bu = xr(idx_u) * cs(i + 1) - xr(idx_d) * ca(i + 1);
        bd = xr(idx_d) * cs(i + 1) + xr(idx_u) * ca(i + 1);
        
        xr(idx_u) = bu;
        xr(idx_d) = bd;
    end
end

end
