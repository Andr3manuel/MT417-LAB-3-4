function main_parte1()
%% MAIN_PARTE1 - Script Maestro de Ejecucion y Verificacion de Parte I (MP3)
% Asignatura: MT417 - Procesamiento Digital de Senales
% Laboratorio 3-4: Codificacion Perceptual de Audio (ISO/IEC 11172-3 Layer III)
%
% Este script maestro orquesta la ejecucion secuencial de los 6 problemas
% de la Parte I, verificando cada subsistema de procesamiento y regenerando
% todas las graficas, tablas y archivos de audio en el directorio /datos/.
%
% Requisitos: MATLAB R2021b o superior (Signal Processing Toolbox)
%
% Uso:
%   Simplemente ejecutar: main_parte1;
%   (funciona independientemente del directorio actual de MATLAB).

close all; clc;

fprintf('================================================================================\n');
fprintf('   MT417 - LABORATORIO 3-4: CODIFICACION PERCEPTUAL DE AUDIO MPEG-1 LAYER III   \n');
fprintf('                 EJECUCION INTEGRAL Y VERIFICACION - PARTE I                    \n');
fprintf('================================================================================\n\n');

%% 1. Deteccion de Rutas y Configuracion del Entorno
master_file = mfilename('fullpath');
if isempty(master_file)
    root_dir = pwd;
else
    root_dir = fileparts(master_file);
end

parte1_dir = fullfile(root_dir, 'parte1_mp3');
datos_dir  = fullfile(root_dir, 'datos');

if ~exist(datos_dir, 'dir')
    mkdir(datos_dir);
end

% Anadir parte1_mp3 al path de MATLAB
addpath(parte1_dir);
fprintf('Directorio raiz : %s\n', root_dir);
fprintf('Modulo MP3      : %s\n', parte1_dir);
fprintf('Directorio datos: %s\n\n', datos_dir);

%% 2. Verificacion de Tablas Normativas ISO/IEC 11172-3
mat_tables = fullfile(parte1_dir, 'tables', 'tables_iso11172_3.mat');
if ~exist(mat_tables, 'file')
    error('No se encontro el archivo de tablas normativas: %s', mat_tables);
else
    fprintf('[OK] Tablas normativas ISO/IEC 11172-3 verificadas correctamente.\n\n');
end

t_global_start = tic;

%% 3. Ejecucion de los Problemas 1 a 6
problemas = {
    'test_problema1.m', 'Problema 1: Banco Polifasico de Filtros (32 subbandas)';
    'test_problema2.m', 'Problema 2: Modelo Psicoacustico II y Conmutacion de Bloques';
    'test_problema3.m', 'Problema 3: Transformada Hibrida MDCT y Cancelacion de Alias';
    'test_problema4.m', 'Problema 4: Cuantificacion, Lazos Iterativos y Codificacion Huffman';
    'test_problema5.m', 'Problema 5: Formateo de Trama ISO y Decodificador MP3';
    'test_problema6.m', 'Problema 6: Evaluacion Tasa-Distorsion, Espectrogramas y Perfilador'
};

total_probs = size(problemas, 1);
status_ok = true(total_probs, 1);
elapsed_times = zeros(total_probs, 1);

for p = 1:total_probs
    prob_file = problemas{p, 1};
    prob_desc = problemas{p, 2};
    prob_path = fullfile(parte1_dir, prob_file);
    
    fprintf('********************************************************************************\n');
    fprintf('EJECUTANDO [%d/%d]: %s\n', p, total_probs, prob_desc);
    fprintf('Script: %s\n', prob_file);
    fprintf('********************************************************************************\n\n');
    
    t_start = tic;
    try
        % Ejecutar en el espacio de trabajo base de forma aislada
        evalin('base', sprintf('run(''%s'');', prob_path));
        elapsed_times(p) = toc(t_start);
        fprintf('\n--> [EXITO] %s finalizado en %.2f s.\n\n', prob_desc, elapsed_times(p));
    catch ME
        elapsed_times(p) = toc(t_start);
        status_ok(p) = false;
        fprintf(2, '\n--> [ERROR] Fallo en %s:\n%s\n\n', prob_desc, ME.message);
    end
end

t_global_elapsed = toc(t_global_start);

%% 4. Resumen Final de Ejecucion
fprintf('================================================================================\n');
fprintf('                    RESUMEN DE EJECUCION DE LA PARTE I                         \n');
fprintf('================================================================================\n');
fprintf('Problema                                                 | Estado  | Tiempo (s)\n');
fprintf('---------------------------------------------------------+---------+-----------\n');
for p = 1:total_probs
    if status_ok(p)
        st_str = 'EXITO ';
    else
        st_str = 'FALLO ';
    end
    fprintf('%-56s | %s  | %8.2f\n', problemas{p, 2}, st_str, elapsed_times(p));
end
fprintf('---------------------------------------------------------+---------+-----------\n');
fprintf('Tiempo total de ejecucion: %.2f segundos (%.2f minutos)\n', t_global_elapsed, t_global_elapsed/60);

% Listado de graficas generadas en datos/
fig_files = dir(fullfile(datos_dir, 'fig_*.png'));
fprintf('\nGraficas normativas generadas en /datos (%d archivos):\n', length(fig_files));
for f = 1:length(fig_files)
    fprintf('  [%d] %s (%.1f KB)\n', f, fig_files(f).name, fig_files(f).bytes / 1024);
end

if all(status_ok)
    fprintf('\n>>> TODA LA PARTE I HA SIDO VALIDADA CON EXITO <<<\n');
    fprintf('================================================================================\n');
else
    fprintf(2, '\n>>> ALGUNOS PROBLEMAS FALLARON EN LA VALIDACION <<<\n');
    fprintf('================================================================================\n');
    error('main_parte1:ValidationFailed', 'Uno o mas scripts de validacion fallaron.');
end

end
