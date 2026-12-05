#!/usr/bin/env python3
"""
MT417 - Laboratorio 3-4 (Problema 10c)
Implementacion de referencia bit-exacta de IMA ADPCM en contenedor RIFF/WAV
estandar (wFormatTag = 0x0011, nBlockAlign = 256 bytes, 505 muestras/bloque).

Uso:
  python ima_adpcm_ref.py --self-test
  python ima_adpcm_ref.py encode entrada_pcm16.wav salida_adpcm.wav
  python ima_adpcm_ref.py decode entrada_adpcm.wav salida_recon.wav
"""

import argparse
import math
import struct
import sys
import wave
from pathlib import Path
import numpy as np

IMA_BLOCK_ALIGN = 256
IMA_HEADER_BYTES = 4
IMA_DATA_BYTES = IMA_BLOCK_ALIGN - IMA_HEADER_BYTES  # 252 bytes -> 504 nibbles
IMA_SAMPLES_PER_BLOCK = 1 + IMA_DATA_BYTES * 2       # 505 muestras por bloque

IMA_INDEX_TABLE = (
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
)

IMA_STEP_TABLE = (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
)


def clamp_s16(v: int) -> int:
    if v > 32767:
        return 32767
    if v < -32768:
        return -32768
    return v


def clamp_idx(idx: int) -> int:
    if idx < 0:
        return 0
    if idx > 88:
        return 88
    return idx


def encode_nibble(sample: int, predictor: int, step_index: int):
    step = IMA_STEP_TABLE[step_index]
    diff = sample - predictor
    sign = 0
    if diff < 0:
        sign = 8
        diff = -diff

    code = 0
    vpdiff = step >> 3
    if diff >= step:
        code |= 4
        diff -= step
        vpdiff += step
    step >>= 1
    if diff >= step:
        code |= 2
        diff -= step
        vpdiff += step
    step >>= 1
    if diff >= step:
        code |= 1
        vpdiff += step

    if sign:
        predictor = clamp_s16(predictor - vpdiff)
    else:
        predictor = clamp_s16(predictor + vpdiff)

    nibble = code | sign
    step_index = clamp_idx(step_index + IMA_INDEX_TABLE[nibble])
    return nibble, predictor, step_index


def decode_nibble(nibble: int, predictor: int, step_index: int):
    step = IMA_STEP_TABLE[step_index]
    vpdiff = step >> 3
    if nibble & 4:
        vpdiff += step
    if nibble & 2:
        vpdiff += step >> 1
    if nibble & 1:
        vpdiff += step >> 2

    if nibble & 8:
        predictor = clamp_s16(predictor - vpdiff)
    else:
        predictor = clamp_s16(predictor + vpdiff)

    step_index = clamp_idx(step_index + IMA_INDEX_TABLE[nibble & 0x0F])
    return predictor, step_index


def encode_block(samples: np.ndarray, init_step_index: int = 0):
    """Codifica hasta 505 muestras int16 en un bloque IMA ADPCM de 256 bytes."""
    n = len(samples)
    if n == 0:
        return bytes(IMA_BLOCK_ALIGN), init_step_index
    buf = bytearray(IMA_BLOCK_ALIGN)
    predictor = int(samples[0])
    step_index = clamp_idx(init_step_index)

    # Cabecera del bloque: int16 predictor, uint8 step_index, uint8 reserved=0
    struct.pack_into("<hBB", buf, 0, predictor, step_index, 0)

    out_pos = IMA_HEADER_BYTES
    for pair in range(IMA_DATA_BYTES):
        idx0 = 1 + 2 * pair
        idx1 = idx0 + 1
        s0 = int(samples[idx0]) if idx0 < n else predictor
        n0, predictor, step_index = encode_nibble(s0, predictor, step_index)
        s1 = int(samples[idx1]) if idx1 < n else predictor
        n1, predictor, step_index = encode_nibble(s1, predictor, step_index)
        # LSN primero (estandar Microsoft WAVE 0x0011)
        buf[out_pos] = (n0 & 0x0F) | ((n1 & 0x0F) << 4)
        out_pos += 1

    return bytes(buf), step_index


def decode_block(block: bytes) -> np.ndarray:
    """Decodifica un bloque IMA ADPCM de hasta 256 bytes en muestras int16."""
    if len(block) < IMA_HEADER_BYTES:
        return np.zeros(0, dtype=np.int16)
    predictor, step_index, _ = struct.unpack_from("<hBB", block, 0)
    step_index = clamp_idx(step_index)

    data_bytes = len(block) - IMA_HEADER_BYTES
    out = np.empty(1 + data_bytes * 2, dtype=np.int16)
    out[0] = predictor
    k = 1
    for b in block[IMA_HEADER_BYTES:]:
        predictor, step_index = decode_nibble(b & 0x0F, predictor, step_index)
        out[k] = predictor
        k += 1
        predictor, step_index = decode_nibble((b >> 4) & 0x0F, predictor, step_index)
        out[k] = predictor
        k += 1
    return out


def write_ima_adpcm_wav(path: Path, samples: np.ndarray, sample_rate: int):
    samples = np.asarray(samples, dtype=np.int16).reshape(-1)
    total_samples = len(samples)
    blocks = []
    step_idx = 0
    for start in range(0, total_samples, IMA_SAMPLES_PER_BLOCK):
        chunk = samples[start:start + IMA_SAMPLES_PER_BLOCK]
        blk, step_idx = encode_block(chunk, step_idx)
        blocks.append(blk)

    data_bytes = b"".join(blocks)
    data_size = len(data_bytes)
    avg_bytes_per_sec = int(round(sample_rate * IMA_BLOCK_ALIGN / IMA_SAMPLES_PER_BLOCK))

    # RIFF(12) + fmt(28) + fact(12) + data_hdr(8) = 60 bytes
    riff_size = 4 + (8 + 20) + (8 + 4) + (8 + data_size)
    with open(path, "wb") as f:
        f.write(b"RIFF")
        f.write(struct.pack("<I", riff_size))
        f.write(b"WAVE")
        # fmt chunk (20 bytes body)
        f.write(b"fmt ")
        f.write(struct.pack(
            "<IHHIIHHHH",
            20,                     # chunk size
            0x0011,                 # wFormatTag = WAVE_FORMAT_IMA_ADPCM
            1,                      # nChannels = mono
            sample_rate,            # nSamplesPerSec
            avg_bytes_per_sec,      # nAvgBytesPerSec
            IMA_BLOCK_ALIGN,        # nBlockAlign = 256
            4,                      # wBitsPerSample = 4
            2,                      # cbSize = 2
            IMA_SAMPLES_PER_BLOCK,  # wSamplesPerBlock = 505
        ))
        # fact chunk (obligatorio en formatos no-PCM)
        f.write(b"fact")
        f.write(struct.pack("<II", 4, total_samples))
        # data chunk
        f.write(b"data")
        f.write(struct.pack("<I", data_size))
        f.write(data_bytes)


def read_ima_adpcm_wav(path: Path):
    with open(path, "rb") as f:
        raw = f.read()
    if raw[0:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise ValueError("No es un archivo RIFF/WAVE valido")

    pos = 12
    fmt_tag = None
    sample_rate = None
    block_align = IMA_BLOCK_ALIGN
    total_samples = None
    data = None

    while pos + 8 <= len(raw):
        cid = raw[pos:pos + 4]
        csz = struct.unpack_from("<I", raw, pos + 4)[0]
        body = raw[pos + 8:pos + 8 + csz]
        if cid == b"fmt ":
            fmt_tag, ch, sample_rate, _, block_align, bits = struct.unpack_from("<HHIIHH", body, 0)
            if fmt_tag != 0x0011 or ch != 1 or bits != 4:
                raise ValueError(f"Formato no soportado: tag=0x{fmt_tag:04x}, ch={ch}, bits={bits}")
        elif cid == b"fact" and len(body) >= 4:
            total_samples = struct.unpack_from("<I", body, 0)[0]
        elif cid == b"data":
            data = body
        pos += 8 + csz + (csz & 1)

    if data is None or sample_rate is None:
        raise ValueError("Faltan bloques fmt o data")

    decoded_chunks = []
    for off in range(0, len(data), block_align):
        decoded_chunks.append(decode_block(data[off:off + block_align]))
    pcm = np.concatenate(decoded_chunks) if decoded_chunks else np.zeros(0, dtype=np.int16)
    if total_samples is not None:
        pcm = pcm[:total_samples]
    return pcm, sample_rate


def compute_snr_metrics(ref: np.ndarray, rec: np.ndarray, frame_len: int = 256):
    n = min(len(ref), len(rec))
    x = ref[:n].astype(np.float64)
    y = rec[:n].astype(np.float64)
    err = x - y
    snr_db = 10.0 * math.log10((np.sum(x ** 2) + 1e-12) / (np.sum(err ** 2) + 1e-12))

    segs = []
    for i in range(0, n - frame_len + 1, frame_len):
        sx = np.sum(x[i:i + frame_len] ** 2)
        se = np.sum(err[i:i + frame_len] ** 2)
        if sx > 1e-6:
            s = 10.0 * math.log10(sx / (se + 1e-12))
            segs.append(max(-10.0, min(60.0, s)))
    seg_snr_db = float(np.mean(segs)) if segs else snr_db
    return snr_db, seg_snr_db


def run_self_test() -> int:
    fs = 22050
    t = np.arange(fs * 2, dtype=np.float64) / fs
    # Senal 1: Tono puro 1 kHz (-3 dBFS)
    sine = np.round(0.7 * 32767.0 * np.sin(2.0 * np.pi * 1000.0 * t)).astype(np.int16)
    # Senal 2: Compuesta tipo voz/musica (multiples armonicos + modulacion)
    env = 0.5 + 0.45 * np.sin(2.0 * np.pi * 3.0 * t)
    voice = np.round(
        env * 24000.0 * (0.6 * np.sin(2.0 * np.pi * 240.0 * t) + 0.4 * np.sin(2.0 * np.pi * 720.0 * t))
    ).astype(np.int16)

    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        p1 = Path(tmp) / "test_sine_adpcm.wav"
        write_ima_adpcm_wav(p1, sine, fs)
        rec1, fs1 = read_ima_adpcm_wav(p1)
        assert fs1 == fs
        assert len(rec1) == len(sine)
        snr1, seg1 = compute_snr_metrics(sine, rec1)
        raw_bytes = len(sine) * 2
        comp_bytes = p1.stat().st_size - 60
        ratio = raw_bytes / comp_bytes

        p2 = Path(tmp) / "test_voice_adpcm.wav"
        write_ima_adpcm_wav(p2, voice, fs)
        rec2, _ = read_ima_adpcm_wav(p2)
        snr2, seg2 = compute_snr_metrics(voice, rec2)

        assert IMA_SAMPLES_PER_BLOCK == 505
        assert abs(ratio - (505 * 2 / 256)) < 0.05, f"Unexpected ratio {ratio}"
        assert snr1 > 29.0, f"1 kHz sine SNR @ 22.05 kHz too low: {snr1:.2f} dB"
        assert snr2 > 33.0, f"Speech-like SNR too low: {snr2:.2f} dB"

        print(f"PASS: IMA ADPCM ref verified (nBlockAlign={IMA_BLOCK_ALIGN}, samples/block={IMA_SAMPLES_PER_BLOCK})")
        print(f"  Compression ratio: {ratio:.3f}:1 (exact theoretical {1010/256:.3f}:1)")
        print(f"  1 kHz sine  -> SNR={snr1:.2f} dB, segSNR={seg1:.2f} dB")
        print(f"  Speech-like -> SNR={snr2:.2f} dB, segSNR={seg2:.2f} dB")
    return 0


def main():
    parser = argparse.ArgumentParser(description="Referencia IMA ADPCM (MT417 Prob. 10c)")
    parser.add_argument("--self-test", action="store_true", help="Ejecuta autoprueba de verificacion")
    sub = parser.add_subparsers(dest="cmd")

    p_enc = sub.add_parser("encode", help="Codificar WAV PCM 16-bit mono -> IMA ADPCM WAV")
    p_enc.add_argument("input_wav", type=Path)
    p_enc.add_argument("output_wav", type=Path)

    p_dec = sub.add_parser("decode", help="Decodificar IMA ADPCM WAV -> WAV PCM 16-bit mono")
    p_dec.add_argument("input_wav", type=Path)
    p_dec.add_argument("output_wav", type=Path)

    args = parser.parse_args()
    if args.self_test:
        sys.exit(run_self_test())

    if args.cmd == "encode":
        with wave.open(str(args.input_wav), "rb") as w:
            fs = w.getframerate()
            ch = w.getnchannels()
            pcm = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16)
            if ch > 1:
                pcm = pcm.reshape(-1, ch).mean(axis=1).astype(np.int16)
        write_ima_adpcm_wav(args.output_wav, pcm, fs)
        rec, _ = read_ima_adpcm_wav(args.output_wav)
        snr, seg = compute_snr_metrics(pcm, rec)
        print(f"Codificado -> {args.output_wav} | SNR={snr:.2f} dB | segSNR={seg:.2f} dB")
    elif args.cmd == "decode":
        pcm, fs = read_ima_adpcm_wav(args.input_wav)
        with wave.open(str(args.output_wav), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(fs)
            w.writeframes(pcm.tobytes())
        print(f"Decodificado -> {args.output_wav} ({len(pcm)} muestras @ {fs} Hz)")
    else:
        parser.print_help()


if __name__ == "__main__":
    main()
