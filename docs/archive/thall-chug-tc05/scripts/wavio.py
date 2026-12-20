"""Minimal stdlib WAV helpers (PCM16/24/32, float32) for TC-05."""
import struct, wave

SR = 48000

def write_mono24(path, x, sr=SR):
    buf = bytearray()
    for v in x:
        v = max(-1.0, min(1.0, v))
        buf += int(round(v * 8388607)).to_bytes(3, "little", signed=True)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(3); w.setframerate(sr); w.writeframes(bytes(buf))

def read_wav(path):
    """Return (sr, [ch0, ch1...]) floats; handles PCM and float32 via RIFF parse."""
    d = open(path, "rb").read()
    pos = 12; fmt = None; data = None
    while pos + 8 <= len(d):
        cid = d[pos:pos+4]; sz = struct.unpack_from("<I", d, pos+4)[0]
        if cid == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", d, pos+8)
        elif cid == b"data":
            data = d[pos+8:pos+8+sz]
        pos += 8 + sz + (sz & 1)
    af, ch, sr, _, ba, bits = fmt
    n = len(data) // ba
    chans = [[0.0]*n for _ in range(ch)]
    bps = bits // 8
    for i in range(n):
        for c in range(ch):
            o = i*ba + c*bps
            if af == 3 and bits == 32: v = struct.unpack_from("<f", data, o)[0]
            elif bits == 16: v = struct.unpack_from("<h", data, o)[0] / 32768.0
            elif bits == 24: v = int.from_bytes(data[o:o+3], "little", signed=True) / 8388608.0
            elif bits == 32: v = struct.unpack_from("<i", data, o)[0] / 2147483648.0
            else: raise ValueError(bits)
            chans[c][i] = v
    return sr, chans
