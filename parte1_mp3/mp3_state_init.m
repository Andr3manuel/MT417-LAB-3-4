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

% Estados previos para el predictor de impredictibilidad (bloque largo, 1024 pts)
st.psy_r_prev1 = zeros(513, 1);
st.psy_r_prev2 = zeros(513, 1);
st.psy_phi_prev1 = zeros(513, 1);
st.psy_phi_prev2 = zeros(513, 1);

% Estados previos para el predictor de impredictibilidad (bloque corto, 256 pts)
st.psy_r_short_prev1 = zeros(129, 1);
st.psy_r_short_prev2 = zeros(129, 1);
st.psy_phi_short_prev1 = zeros(129, 1);
st.psy_phi_short_prev2 = zeros(129, 1);

% Umbrales previos por particion para pre-enmascaramiento temporal
st.psy_thr_prev1 = zeros(63, 1);
st.psy_thr_prev2 = zeros(63, 1);
st.psy_thr_short_prev = zeros(39, 1);

% Tipo de bloque anterior: 0: Normal, 1: Start, 2: Short, 3: Stop
st.psy_blockType_prev = 0;

% Buffer previo para MDCT (32 subbandas x 18 muestras de subbanda)
st.mdct_prev = zeros(32, 18);

% Buffer previo para IMDCT en sintesis
st.imdct_prev = zeros(32, 18);

% Reserva de bits y buffer de ensamblado ISO (main_data_begin)
st.res_bits = 0;
st.res_bytes = 0;
st.cur_pe = 0;
st.frames = {};
st.frame_slots = [];

end
