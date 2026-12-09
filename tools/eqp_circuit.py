"""
Reference model of the EQP-1A passive network (Pulse Techniques drawing, SPICE redraw p.9 of the
service PDF). Exact complex nodal analysis; used to validate the plug-in's DSP.

Topology (node names):
  Vs -- Rth -- A                      source: 600 ohm line into input transformer, 620 ohm termination
  A  -- Ra -- W1 -- Rb -- C           HF boost pot (10k lin), Ra + Rb = 10k, boost k: Rb = k*10k
           W1 -- Cb -- Lb -- Rbw -- C HF boost series resonator, bandwidth pot 0..2.5k
  C  -- [ (Rlc + 1k) || Clc ] -- D    LF atten: 100k log pot + 1k, caps per CPS selector (+ .012 fixed)
  C  -- R1 -- W2 -- R2 -- F           HF atten pot (1k lin), atten t: R1 = (1-t)*1k, R2 = t*1k
           W2 -- 75 -- Chc -- F       HF atten caps per ATTEN SEL (+ .068 fixed)
  F  -- [ Rlb || Clb ] -- GND         LF boost: 10k log pot, caps per CPS selector (+ .33 fixed)
  F  -- 10k -- D
  D  -- RL -- GND                     output: interstage transformer / grid load
"""
import numpy as np

LF_FREQS = [20, 30, 60, 100]
HF_FREQS = [3000, 4000, 5000, 8000, 10000, 12000, 16000]
HA_FREQS = [5000, 10000, 20000]

# HF boost selector: (C, L)
HF_LC = {3000: (0.018e-6, 150e-3), 4000: (0.018e-6, 82e-3), 5000: (0.015e-6, 68e-3),
         8000: (0.0082e-6, 47e-3), 10000: (0.0082e-6, 33e-3), 12000: (0.0056e-6, 33e-3),
         16000: (0.0033e-6, 27e-3)}
LF_CUT_C = {20: 0.058e-6, 30: 0.027e-6, 60: 0.0082e-6, 100: 0.0}
LF_CUT_FIXED = 0.012e-6
LF_BOOST_C = {20: 1.5e-6, 30: 0.82e-6, 60: 0.22e-6, 100: 0.0}
LF_BOOST_FIXED = 0.33e-6
HA_C = {5000: 0.22e-6, 10000: 0.068e-6, 20000: 0.0}
HA_FIXED = 0.068e-6

def audio_taper(x):          # A taper: 10% resistance at 50% rotation
    a = 81.0
    return (a ** x - 1.0) / (a - 1.0)

def response(f, lf=100, lb=0.0, la=0.0, hf=10000, bw=5.0, hb=0.0, haf=20000, ha=0.0,
             Rs=600.0, Rterm=620.0, RL=1e5, normalise=True):
    """Complex response at frequencies f (Hz). Knobs 0..10 like the front panel."""
    s = 2j * np.pi * np.asarray(f, dtype=float)
    Rth = Rs * Rterm / (Rs + Rterm)
    k, t = hb / 10.0, ha / 10.0
    Rb, Ra = max(k * 1e4, 0.5), max((1 - k) * 1e4, 0.5)
    Cb, Lb = HF_LC[hf]
    Rbw = max(bw / 10.0 * 2500.0, 0.0)
    Zlcr = Rbw + s * Lb + 1.0 / (s * Cb)
    Z1 = Rth + Ra + Rb * Zlcr / (Rb + Zlcr)
    Rlc = 1e5 * audio_taper(la / 10.0) + 1000.0
    Clc = LF_CUT_C[lf] + LF_CUT_FIXED
    Zlc = Rlc / (1 + s * Rlc * Clc)
    R1, R2 = max((1 - t) * 1000.0, 0.5), max(t * 1000.0, 0.5)
    Chc = HA_C[haf] + HA_FIXED
    Zr = 75.0 + 1.0 / (s * Chc)
    Ztc = R1 + R2 * Zr / (R2 + Zr)
    Rlb = max(1e4 * audio_taper(lb / 10.0), 0.5)
    Clb = LF_BOOST_C[lf] + LF_BOOST_FIXED
    yb = 1.0 / Rlb + s * Clb
    y1, yt, yc, yf, yL = 1 / Z1, 1 / Ztc, 1 / Zlc, 1 / 1e4, 1 / RL
    out = np.empty_like(s)
    for i in range(len(s)):
        M = np.array([[y1[i] + yt[i] + yc[i], -yt[i], -yc[i]],
                      [-yt[i], yt[i] + yf + yb[i], -yf],
                      [-yc[i], -yf, yc[i] + yf + yL]])
        v = np.linalg.solve(M, np.array([y1[i], 0, 0]))
        out[i] = v[2]
    if normalise:   # relative to the same unit with every boost/atten at zero (= the IN/OUT key "out")
        ref = response(f, lf, 0, 0, hf, bw, 0, haf, 0, Rs, Rterm, RL, normalise=False)
        out = out / ref
    return out

def db(x): return 20 * np.log10(np.abs(x))

if __name__ == "__main__":
    f = np.logspace(np.log10(10), np.log10(30000), 2000)
    for RL in [1e4, 2e4, 5e4, 1e5, 1e6]:
        lbm = max(db(response([lfq], lf=lfq, lb=10, RL=RL))[0] for lfq in LF_FREQS)
        lam = min(db(response([lfq], lf=lfq, la=10, RL=RL))[0] for lfq in LF_FREQS)
        hbm = max(db(response(f, hf=h, hb=10, bw=0, RL=RL)).max() for h in HF_FREQS)
        ham = min(db(response([haf], haf=haf, ha=10, RL=RL))[0] for haf in HA_FREQS)
        print(f"RL={RL:8.0f}  LF boost@f {lbm:6.2f}  LF atten@f {lam:7.2f}  HF boost max {hbm:6.2f}  HF atten@f {ham:7.2f}")
