function st = mp3_state_init(cfg)
% MP3_STATE_INIT Inicializa las estructuras de estado y memorias FIFO
%
%   st = mp3_state_init(cfg)

if nargin < 1
    cfg = mp3_config();
end

% Memoria FIFO de 512 muestras para el banco polifasico de analisis
st.fifo_ana = zeros(512, 1);

% Memoria FIFO de 1024 muestras para el banco polifasico de sintesis
st.fifo_syn = zeros(1024, 1);

% Buffer circular de PCM para FFT de 1024 puntos (centrado en el granulo)
st.pcm_buf = zeros(1024, 1);

% Estados previos para el predictor de impredictibilidad (magnitud y fase)
st.psy_r_prev1 = zeros(513, 1);
st.psy_r_prev2 = zeros(513, 1);
st.psy_phi_prev1 = zeros(513, 1);
st.psy_phi_prev2 = zeros(513, 1);

% Umbrales previos por particion para pre-enmascaramiento temporal
st.psy_thr_prev1 = zeros(63, 1);
st.psy_thr_prev2 = zeros(63, 1);

% Tipo de bloque anterior: 0: Normal, 1: Start, 2: Short, 3: Stop
st.psy_blockType_prev = 0;

% Buffer previo para MDCT (32 subbandas x 18 muestras de subbanda)
st.mdct_prev = zeros(32, 18);

% Buffer previo para IMDCT en sintesis
st.imdct_prev = zeros(32, 18);

% Reserva de bits
st.res_bits = 0;

end
