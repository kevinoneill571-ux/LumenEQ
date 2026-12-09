#pragma once
#include <juce_core/juce_core.h>
#include <cmath>
#include <algorithm>
#include "EQPCircuit.h"

// Shared filter maths for the audio thread and the editor's curve display.
namespace lumen
{
constexpr int maxBands  = 12;
constexpr int maxStages = 8;   // 96 dB/oct cut = 8 biquads
constexpr int vintageBand = maxBands;      // slot index of the vintage (EQP-style) unit
constexpr int numSlots    = maxBands + 1;  // graphic bands + vintage unit

enum class Shape { Bell, LowShelf, HighShelf, LowCut, HighCut, Notch, BandPass, Tilt, Pultec };

inline const juce::StringArray& shapeNames()
{
    static const juce::StringArray s { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut",
                                       "Notch", "Band Pass", "Tilt Shelf", "Vintage EQP" };
    return s;
}
inline const juce::StringArray& placementNames()
{
    static const juce::StringArray s { "Stereo", "Left", "Right", "Mid", "Side" };
    return s;
}
constexpr int slopes[] = { 6, 12, 18, 24, 36, 48, 72, 96 };

// Pultec-style (EQP-1A) stepped selectors
constexpr float pultecLF[]  = { 20.f, 30.f, 60.f, 100.f, 200.f, 400.f, 800.f };
constexpr float pultecHF[]  = { 3000.f, 4000.f, 5000.f, 8000.f, 10000.f, 12000.f, 16000.f };
constexpr float pultecHAF[] = { 5000.f, 10000.f, 20000.f };

inline double pultecLowBoostDb (double v) { return v * 1.35; }  // 0..10 -> 0..13.5 dB
inline double pultecLowAttDb   (double v) { return v * 1.75; }  // 0..10 -> 0..17.5 dB
inline double pultecHiBoostDb  (double v) { return v * 1.8;  }  // 0..10 -> 0..18 dB
inline double pultecHiAttDb    (double v) { return v * 1.6;  }  // 0..10 -> 0..16 dB
inline double pultecBwQ        (double bw) { return 2.5 * std::pow (0.35 / 2.5, bw / 10.0); } // sharp -> broad
// Bandwidth also scales the low shelves' Q (1.0 at the default mid setting, so the default curve is unchanged).
inline double pultecLowQScale  (double bw) { return std::pow (pultecBwQ (bw) / pultecBwQ (5.0), 0.35); }  // ~1.4x sharp .. 0.7x broad

// Independent high cut (vintage unit): 3 kHz..20 kHz, 24 dB/oct; fully clockwise = off.
constexpr float hiCutMin = 3000.f, hiCutMax = 20000.f, hiCutOff = 22000.f, hiCutOffPos = 0.9f;
inline bool hiCutActive (float f) { return f <= hiCutMax; }
inline float hiCutFromPos (float t) { return t > hiCutOffPos ? hiCutOff : hiCutMin * std::pow (hiCutMax / hiCutMin, t / hiCutOffPos); }
inline float hiCutToPos (float f)   { return f > hiCutMax ? 1.f : hiCutOffPos * std::log (std::max (f, hiCutMin) / hiCutMin) / std::log (hiCutMax / hiCutMin); }

struct Coeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

enum class Kind { Peak, LS, HS, LP, HP, BP, Notch, LP1, HP1 };

// RBJ Audio-EQ-Cookbook designs, normalised by a0.
inline Coeffs design (Kind type, double f, double g, double q, double fs)
{
    f = std::clamp (f, 1.0, fs * 0.49);
    q = std::max (q, 0.01);
    const double A = std::pow (10.0, g / 40.0), w0 = 2.0 * juce::MathConstants<double>::pi * f / fs;
    const double cs = std::cos (w0), sn = std::sin (w0), al = sn / (2.0 * q);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;

    switch (type)
    {
        case Kind::Peak:  b0 = 1 + al * A; b1 = -2 * cs; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cs; a2 = 1 - al / A; break;
        case Kind::LS: {
            const double s = 2 * std::sqrt (A) * al;
            b0 = A * ((A + 1) - (A - 1) * cs + s); b1 = 2 * A * ((A - 1) - (A + 1) * cs); b2 = A * ((A + 1) - (A - 1) * cs - s);
            a0 = (A + 1) + (A - 1) * cs + s;       a1 = -2 * ((A - 1) + (A + 1) * cs);    a2 = (A + 1) + (A - 1) * cs - s;
            break; }
        case Kind::HS: {
            const double s = 2 * std::sqrt (A) * al;
            b0 = A * ((A + 1) + (A - 1) * cs + s); b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - s);
            a0 = (A + 1) - (A - 1) * cs + s;       a1 = 2 * ((A - 1) - (A + 1) * cs);      a2 = (A + 1) - (A - 1) * cs - s;
            break; }
        case Kind::LP:    b0 = (1 - cs) / 2; b1 = 1 - cs; b2 = b0; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
        case Kind::HP:    b0 = (1 + cs) / 2; b1 = -(1 + cs); b2 = b0; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
        case Kind::BP:    b0 = al; b1 = 0; b2 = -al; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
        case Kind::Notch: b0 = 1; b1 = -2 * cs; b2 = 1; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
        case Kind::LP1: { const double K = std::tan (w0 / 2); b0 = K / (K + 1); b1 = b0; b2 = 0; a0 = 1; a1 = (K - 1) / (K + 1); a2 = 0; break; }
        case Kind::HP1: { const double K = std::tan (w0 / 2); b0 = 1 / (K + 1); b1 = -b0; b2 = 0; a0 = 1; a1 = (K - 1) / (K + 1); a2 = 0; break; }
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

// |H|^2 in dB, given cos(w) and cos(2w) of the evaluation frequency.
inline double stageDb (const Coeffs& c, double cw, double c2w)
{
    const double num = c.b0 * c.b0 + c.b1 * c.b1 + c.b2 * c.b2 + 2 * (c.b0 * c.b1 + c.b1 * c.b2) * cw + 2 * c.b0 * c.b2 * c2w;
    const double den = 1 + c.a1 * c.a1 + c.a2 * c.a2 + 2 * (c.a1 + c.a1 * c.a2) * cw + 2 * c.a2 * c2w;
    return 10.0 * std::log10 (std::max (num, 1e-30) / std::max (den, 1e-30));
}

struct BandSettings
{
    bool  used = false, on = true;
    Shape shape = Shape::Bell;
    float freq = 1000.f, gain = 0.f, q = 1.f;
    int   slope = 24, placement = 0;
    bool  dynOn = false;
    float thresh = -30.f, ratio = 3.f, range = -6.f, attack = 10.f, release = 120.f, knee = 6.f;
    int   dynMode = 0;   // 0 = above threshold, 1 = below
    int   dynTarget = 0; // Pultec only: 0 = low boost, 1 = high boost
    int   pLF = 2; float pLB = 0, pLA = 0;
    int   pHF = 4; float pHBW = 5, pHB = 0;
    int   pHAF = 2; float pHA = 0;
    float pHC = hiCutOff;   // vintage unit only
    bool  amp = false;      // vintage unit only: EQP-1A tube make-up amplifier

    bool hasGain() const { return shape == Shape::Bell || shape == Shape::LowShelf || shape == Shape::HighShelf || shape == Shape::Tilt; }
    bool canDyn()  const { return hasGain() || shape == Shape::Pultec; }
    bool isCut()   const { return shape == Shape::LowCut || shape == Shape::HighCut; }

    bool sameFilter (const BandSettings& o) const
    {
        return shape == o.shape && freq == o.freq && gain == o.gain && q == o.q && slope == o.slope
            && pLF == o.pLF && pLB == o.pLB && pLA == o.pLA && pHF == o.pHF && pHBW == o.pHBW
            && pHB == o.pHB && pHAF == o.pHAF && pHA == o.pHA && pHC == o.pHC;
    }
};

inline int cutStages (Kind kind, double f, double q, int slope, double fs, Coeffs* out)
{
    const int n = slope / 6, pairs = n / 2;
    double qs[maxStages] {};
    int hi = 0;
    for (int k = 0; k < pairs; ++k)
    {
        qs[k] = (n % 2 == 0) ? 1.0 / (2.0 * std::sin ((2 * k + 1) * juce::MathConstants<double>::pi / (2.0 * n)))
                             : 1.0 / (2.0 * std::cos ((k + 1) * juce::MathConstants<double>::pi / n));
        if (qs[k] > qs[hi]) hi = k;
    }
    if (pairs > 0) qs[hi] *= q / 0.7071;   // user Q sets resonance of the sharpest stage
    int c = 0;
    for (int k = 0; k < pairs; ++k) out[c++] = design (kind, f, 0, qs[k], fs);
    if (n % 2) out[c++] = design (kind == Kind::HP ? Kind::HP1 : Kind::LP1, f, 0, 0.7071, fs);
    return c;
}

// EQP-1A programme equaliser, modelled from the schematic (see EQPCircuit.h).
// Lumen extensions: LF positions 200/400/800 Hz, the bandwidth knob also tightening/broadening the
// low band (no effect at its centre setting, 5, where the original has none either), and the high
// cut. Dynamics move the boost knobs (dB converted at the panel's nominal dB-per-step).
inline eqp::Settings pultecCircuitSettings (const BandSettings& s, double dynLow, double dynHigh)
{
    eqp::Settings e;
    e.lfHz      = pultecLF[juce::jlimit (0, (int) std::size (pultecLF) - 1, s.pLF)];
    e.hf        = juce::jlimit (0, 6, s.pHF);
    e.haf       = juce::jlimit (0, 2, s.pHAF);
    e.lowBoost  = std::clamp ((double) s.pLB + dynLow / 1.35, 0.0, 10.0);
    e.lowAtten  = std::clamp ((double) s.pLA, 0.0, 10.0);
    e.highBoost = std::clamp ((double) s.pHB + dynHigh / 1.8, 0.0, 10.0);
    e.highAtten = std::clamp ((double) s.pHA, 0.0, 10.0);
    e.bandwidth = std::clamp ((double) s.pHBW, 0.0, 10.0);
    e.lowSpread = pultecLowQScale (s.pHBW);
    return e;
}

// High cut: fixed 24 dB/oct Butterworth, set only by its own frequency knob. Always two stages.
inline int pultecCutStages (const BandSettings& s, double fs, Coeffs* out)
{
    out[0] = out[1] = Coeffs{};
    if (hiCutActive (s.pHC) && s.pHC < fs * 0.49)
    {
        out[0] = design (Kind::LP, s.pHC, 0, 0.5412, fs);
        out[1] = design (Kind::LP, s.pHC, 0, 1.3066, fs);
    }
    return 2;
}

// The unit's response as biquads: the network's exact transfer function (what the curve display
// draws). Audio runs the time-domain circuit simulation instead; both agree within a fraction of a dB.
inline int pultecStages (const BandSettings& s, double dynLow, double dynHigh, double fs, Coeffs* out)
{
    constexpr int eqpSections = maxStages - 2;
    eqp::Biquad bq[eqpSections];
    eqp::design (pultecCircuitSettings (s, dynLow, dynHigh), fs, bq, eqpSections);
    for (int i = 0; i < eqpSections; ++i) out[i] = { bq[i].b0, bq[i].b1, bq[i].b2, bq[i].a1, bq[i].a2 };
    return eqpSections + pultecCutStages (s, fs, out + eqpSections);
}

// Builds the cascade for a band; dynDb is the current dynamic gain offset.
inline int buildStages (const BandSettings& s, double dynDb, double fs, Coeffs* out)
{
    const double g = s.gain + dynDb;
    switch (s.shape)
    {
        case Shape::Bell:      out[0] = design (Kind::Peak, s.freq, g, s.q, fs); return 1;
        case Shape::LowShelf:  out[0] = design (Kind::LS, s.freq, g, s.q, fs); return 1;
        case Shape::HighShelf: out[0] = design (Kind::HS, s.freq, g, s.q, fs); return 1;
        case Shape::Tilt:      out[0] = design (Kind::LS, s.freq, -g / 2, 0.5, fs);
                               out[1] = design (Kind::HS, s.freq,  g / 2, 0.5, fs); return 2;
        case Shape::LowCut:    return cutStages (Kind::HP, s.freq, s.q, s.slope, fs, out);
        case Shape::HighCut:   return cutStages (Kind::LP, s.freq, s.q, s.slope, fs, out);
        case Shape::Notch:     out[0] = design (Kind::Notch, s.freq, 0, s.q, fs); return 1;
        case Shape::BandPass:  out[0] = design (Kind::BP, s.freq, 0, s.q, fs); return 1;
        case Shape::Pultec:    return pultecStages (s, s.dynTarget == 0 ? dynDb : 0.0, s.dynTarget == 1 ? dynDb : 0.0, fs, out);
    }
    return 0;
}

// Side-chain band filter: what the band's dynamics listen to.
inline Coeffs detectorFilter (const BandSettings& s, double fs)
{
    switch (s.shape)
    {
        case Shape::LowShelf:  return design (Kind::LP, s.freq, 0, 0.7071, fs);
        case Shape::HighShelf: return design (Kind::HP, s.freq, 0, 0.7071, fs);
        case Shape::Tilt:      return design (Kind::HP, s.freq, 0, 0.7071, fs);
        case Shape::Pultec:    return s.dynTarget == 0 ? design (Kind::LP, pultecLF[s.pLF] * 1.6, 0, 0.7071, fs)
                                                       : design (Kind::BP, pultecHF[s.pHF], 0, pultecBwQ (s.pHBW), fs);
        default:               return design (Kind::BP, s.freq, 0, std::max (0.3f, s.q), fs);
    }
}

// Soft-knee gain computer. Returns the dynamic gain offset in dB; its sign follows `range`.
inline double gainComputer (const BandSettings& s, double levelDb)
{
    const double over  = s.dynMode == 0 ? levelDb - s.thresh : s.thresh - levelDb;
    const double K     = s.knee, slope = 1.0 - 1.0 / std::max (1.0f, s.ratio);
    double amt;
    if (2 * over < -K)                         amt = 0;
    else if (K > 0 && std::abs (2 * over) <= K) amt = slope * (over + K / 2) * (over + K / 2) / (2 * K);
    else                                        amt = slope * over;
    amt = std::clamp (amt, 0.0, (double) std::abs (s.range));
    return s.range < 0 ? -amt : amt;
}
} // namespace lumen
