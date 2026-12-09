#pragma once
// Circuit model of the EQP-1A passive program-equaliser network.
//
// Component values and topology follow the Pulse Techniques EQP-1A network (see tools/eqp_circuit.py
// for the reference simulation and the schematic notes). Two views of the same circuit:
//
//  * network() / design(): the exact transfer function (matrix-tree theorem), normalised to the
//    network with every boost/atten at zero (the IN/OUT key), turned into biquads. Used to draw the
//    curve, and as the reference the audio path is tested against.
//  * CircuitSim: the audio path. A time-domain simulation of the network itself, run oversampled:
//    every capacitor and the inductor is a trapezoidal companion model, so the filter's state is the
//    circuit's own capacitor voltages / inductor current and turning a pot behaves like the hardware
//    (no zipper noise or clicks, whatever the settings do to the poles and zeros).
//
// Depends only on the C++ standard library so it can be unit-tested on its own.

#include <array>
#include <cmath>
#include <complex>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <cstdint>

namespace eqp
{
using cplx = std::complex<double>;

struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

// ---- component tables ---------------------------------------------------------------------------
constexpr double kPi = 3.14159265358979323846;
constexpr double wn  = 2.0 * kPi * 1000.0;   // frequency normalisation: u = s / wn

struct HFPosition { double C, L; };
constexpr HFPosition hfLC[] = { { 0.018e-6, 150e-3 }, { 0.018e-6, 82e-3 }, { 0.015e-6, 68e-3 },
                                { 0.0082e-6, 47e-3 }, { 0.0082e-6, 33e-3 }, { 0.0056e-6, 33e-3 },
                                { 0.0033e-6, 27e-3 } };                     // 3, 4, 5, 8, 10, 12, 16 kHz
constexpr double haC[] = { 0.22e-6 + 0.068e-6, 0.068e-6 + 0.068e-6, 0.068e-6 };  // 5, 10, 20 kHz

// Low-frequency selector capacitors. 20/30/60/100 Hz are the original values; higher positions
// (a Lumen extension) scale the 100 Hz values, which is how the original positions relate as well.
inline double lfCutC (double f)
{
    if (f <= 20.5)  return 0.058e-6 + 0.012e-6;
    if (f <= 30.5)  return 0.027e-6 + 0.012e-6;
    if (f <= 60.5)  return 0.0082e-6 + 0.012e-6;
    return 0.012e-6 * 100.0 / f;
}
inline double lfBoostC (double f)
{
    if (f <= 20.5)  return 1.5e-6 + 0.33e-6;
    if (f <= 30.5)  return 0.82e-6 + 0.33e-6;
    if (f <= 60.5)  return 0.22e-6 + 0.33e-6;
    return 0.33e-6 * 100.0 / f;
}

constexpr double Rsource = 600.0, Rterm = 620.0, Rload = 1.0e6, Rfd = 10000.0, Rmin = 0.5;

inline double audioTaper (double x) { const double a = 81.0; return (std::pow (a, std::clamp (x, 0.0, 1.0)) - 1.0) / (a - 1.0); }

struct Settings
{
    double lfHz = 60;           // low-frequency selector
    int    hf = 4, haf = 2;     // high-frequency / atten-select indices
    double lowBoost = 0, lowAtten = 0, highBoost = 0, highAtten = 0, bandwidth = 5;   // 0..10 knobs
    double lowSpread = 1;       // Lumen extension: >1 pulls the LF boost and atten corners together
};

// ---- small polynomial helpers (coefficients ascending in u) -------------------------------------
struct Poly
{
    std::array<double, 8> c {};
    int n = 0;   // degree
    static Poly k (double v) { Poly p; p.c[0] = v; return p; }
    static Poly lin (double a0, double a1) { Poly p; p.c[0] = a0; p.c[1] = a1; p.n = 1; return p; }
    static Poly quad (double a0, double a1, double a2) { Poly p; p.c[0] = a0; p.c[1] = a1; p.c[2] = a2; p.n = 2; return p; }
};
inline Poly operator* (const Poly& a, const Poly& b)
{
    Poly r; r.n = std::min (a.n + b.n, 7);
    for (int i = 0; i <= a.n; ++i) for (int j = 0; j <= b.n && i + j <= 7; ++j) r.c[(size_t) (i + j)] += a.c[(size_t) i] * b.c[(size_t) j];
    return r;
}
inline Poly operator+ (const Poly& a, const Poly& b)
{
    Poly r; r.n = std::max (a.n, b.n);
    for (int i = 0; i <= r.n; ++i) r.c[(size_t) i] = (i <= a.n ? a.c[(size_t) i] : 0.0) + (i <= b.n ? b.c[(size_t) i] : 0.0);
    return r;
}
inline cplx evalPoly (const Poly& p, cplx u) { cplx r = 0; for (int i = p.n; i >= 0; --i) r = r * u + p.c[(size_t) i]; return r; }

// Roots by Aberth-Ehrlich iteration (degree <= 7). Returns number of roots written.
inline int roots (Poly p, cplx* out)
{
    double mx = 0; for (int i = 0; i <= p.n; ++i) mx = std::max (mx, std::abs (p.c[(size_t) i]));
    if (mx == 0) return 0;
    while (p.n > 0 && std::abs (p.c[(size_t) p.n]) < 1e-15 * mx) --p.n;     // drop vanishing leading terms
    int nz = 0;
    while (p.n > 0 && p.c[0] == 0.0) { for (int i = 0; i < p.n; ++i) p.c[(size_t) i] = p.c[(size_t) i + 1]; --p.n; out[nz++] = 0.0; }
    const int n = p.n;
    if (n == 0) return nz;
    if (n == 1) { out[nz++] = -p.c[0] / p.c[1]; return nz; }
    // derivative
    Poly d; d.n = n - 1; for (int i = 1; i <= n; ++i) d.c[(size_t) i - 1] = i * p.c[(size_t) i];
    // initial guesses on a circle at the geometric-mean root radius
    const double rad = std::pow (std::abs (p.c[0] / p.c[(size_t) n]), 1.0 / n);
    cplx z[8];
    for (int i = 0; i < n; ++i) z[i] = std::polar (rad, 2 * kPi * (i + 0.25) / n + 0.4);
    for (int it = 0; it < 500; ++it)
    {
        double worst = 0;
        for (int i = 0; i < n; ++i)
        {
            const cplx pv = evalPoly (p, z[i]), dv = evalPoly (d, z[i]);
            if (pv == 0.0) continue;
            const cplx ratio = pv / dv;
            cplx sum = 0; for (int j = 0; j < n; ++j) if (j != i) sum += 1.0 / (z[i] - z[j]);
            const cplx w = ratio / (1.0 - ratio * sum);
            z[i] -= w;
            worst = std::max (worst, std::abs (w) / std::max (std::abs (z[i]), 1e-12));
        }
        if (worst < 1e-14) break;
    }
    for (int i = 0; i < n; ++i)
    {
        if (std::abs (z[i].imag()) < 1e-9 * std::abs (z[i])) z[i] = z[i].real();   // tidy near-real roots
        out[nz++] = z[i];
    }
    return nz;
}

// ---- the network --------------------------------------------------------------------------------
struct Rational { Poly num, den; };

inline Rational network (const Settings& st)
{
    const double Rth = Rsource * Rterm / (Rsource + Rterm);
    // HF boost: 10k linear pot in the series arm, wiper feeds the series LCR to the pot's far end
    const double k  = std::clamp (st.highBoost / 10.0, 0.0, 1.0);
    const double Rb = std::max (k * 1e4, Rmin), Ra = std::max ((1 - k) * 1e4, Rmin);
    const auto  lc  = hfLC[std::clamp (st.hf, 0, 6)];
    const double Rbw = std::clamp (st.bandwidth / 10.0, 0.0, 1.0) * 2500.0;
    // Z1 = (Rth + Ra) + Rb || (Rbw + sL + 1/sC)  ->  NZ1 / DZ1  (in u = s / wn)
    const double LC = lc.L * lc.C * wn * wn;
    const Poly DZ1 = Poly::quad (1.0, (Rbw + Rb) * lc.C * wn, LC);
    const Poly NZ1 = Poly::quad (Rth + Ra + Rb, ((Rth + Ra) * (Rbw + Rb) + Rb * Rbw) * lc.C * wn, (Rth + Ra + Rb) * LC);
    // HF atten: 1k linear pot from the series arm into node F; wiper -> 75 ohm -> selected caps -> F
    const double t  = std::clamp (st.highAtten / 10.0, 0.0, 1.0);
    const double R1 = std::max ((1 - t) * 1000.0, Rmin), R2 = std::max (t * 1000.0, Rmin);
    const double Ct = haC[std::clamp (st.haf, 0, 2)] * wn;
    const Poly DZt = Poly::lin (1.0, (R2 + 75.0) * Ct);
    const Poly NZt = Poly::lin (R1 + R2, (R1 * (R2 + 75.0) + R2 * 75.0) * Ct);
    // LF atten: (100k log pot + 1k) || C, series arm
    const double Rc = 1e5 * audioTaper (st.lowAtten / 10.0) + 1000.0;
    const Poly yc = Poly::lin (1.0 / Rc, lfCutC (st.lfHz) * st.lowSpread * wn);
    // LF boost: 10k log pot || C from node F to ground
    const double Rl = std::max (1e4 * audioTaper (st.lowBoost / 10.0), Rmin);
    const Poly yb = Poly::lin (1.0 / Rl, lfBoostC (st.lfHz) / st.lowSpread * wn);
    const Poly yf = Poly::k (1.0 / Rfd), yL = Poly::k (1.0 / Rload);

    // Admittances: y1 = DZ1/NZ1 (C-gnd, source folded in), yt = DZt/NZt (C-F), yc (C-D), yf (F-D),
    // yb (F-gnd), yL (D-gnd). H = V_D / V_th; every term is multiplied by NZ1 * NZt.
    auto edge = [&] (int i) -> Poly { return i == 2 ? yc : i == 3 ? yf : i == 4 ? yb : yL; };
    Rational r;
    r.den = Poly::k (0.0);
    // Spanning trees of {gnd, C, F, D} with edges 0:y1(C-g) 1:yt(C-F) 2:yc(C-D) 3:yf(F-D) 4:yb(F-g) 5:yL(D-g)
    for (int a = 0; a < 6; ++a)
        for (int b = a + 1; b < 6; ++b)
            for (int c = b + 1; c < 6; ++c)
            {
                const int m = (1 << a) | (1 << b) | (1 << c);
                if (m == 0b001110 || m == 0b010011 || m == 0b100101 || m == 0b111000) continue;  // triangles
                Poly term = ((m & 1) ? DZ1 : NZ1) * ((m & 2) ? DZt : NZt);
                for (int i = 2; i < 6; ++i) if (m & (1 << i)) term = term * edge (i);
                r.den = r.den + term;
            }
    // numerator cofactor: y1 * (yt yf + yt yc + yc yf + yc yb)
    r.num = DZ1 * (DZt * yf + DZt * yc + NZt * (yc * yf) + NZt * (yc * yb));
    return r;
}

// Response of network a relative to network b (the same selectors with every amount at zero).
inline cplx relResponse (const Rational& a, const Rational& b, double hz)
{
    const cplx u (0.0, hz * 2 * kPi / wn);
    return evalPoly (a.num, u) / evalPoly (a.den, u) * evalPoly (b.den, u) / evalPoly (b.num, u);
}

// Analogue response of the network relative to the same network with every amount at zero.
inline cplx analogResponse (const Settings& st, double hz)
{
    Settings z = st; z.lowBoost = z.lowAtten = z.highBoost = z.highAtten = 0;
    return relResponse (network (st), network (z), hz);
}

// ---- poles/zeros -> biquads ---------------------------------------------------------------------
inline cplx biquadResponse (const Biquad& c, double w)
{
    const cplx z1 = std::polar (1.0, -w), z2 = z1 * z1;
    return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
}

// Solves the n x n system M x = v in place (Gaussian elimination, partial pivoting).
inline bool solve (double M[8][8], double* v, int n)
{
    for (int c = 0; c < n; ++c)
    {
        int piv = c;
        for (int r = c + 1; r < n; ++r) if (std::abs (M[r][c]) > std::abs (M[piv][c])) piv = r;
        if (std::abs (M[piv][c]) < 1e-300) return false;
        for (int k = 0; k < n; ++k) std::swap (M[c][k], M[piv][k]);
        std::swap (v[c], v[piv]);
        for (int r = 0; r < n; ++r)
        {
            if (r == c) continue;
            const double f = M[r][c] / M[c][c];
            for (int k = c; k < n; ++k) M[r][k] -= f * M[c][k];
            v[r] -= f * v[c];
        }
    }
    for (int c = 0; c < n; ++c) v[c] /= M[c][c];
    return true;
}

// Groups real-coefficient roots into <= 2nd-order factors: conjugate pairs, then reals by size.
inline int pairRoots (const cplx* r, int n, cplx out[][2], int* cnt)
{
    int m = 0; cplx re[16]; int nre = 0;
    for (int i = 0; i < n; ++i)
    {
        if (r[i].imag() > 0) { out[m][0] = r[i]; out[m][1] = std::conj (r[i]); cnt[m++] = 2; }
        else if (r[i].imag() == 0) re[nre++] = r[i];
    }
    std::sort (re, re + nre, [] (cplx a, cplx b) { return std::abs (a) < std::abs (b); });
    for (int i = 0; i < nre; i += 2)
    {
        out[m][0] = re[i]; cnt[m] = 1;
        if (i + 1 < nre) { out[m][1] = re[i + 1]; cnt[m] = 2; }
        ++m;
    }
    return m;
}

// Multiplies a quadratic (in z^-1) by (a0 + a1 z^-1).
inline void mulTerm (cplx* poly, cplx a0, cplx a1)
{
    const cplx n0 = poly[0] * a0, n1 = poly[1] * a0 + poly[0] * a1, n2 = poly[2] * a0 + poly[1] * a1;
    poly[0] = n0; poly[1] = n1; poly[2] = n2;
}

// Writes the digital filter as biquads (identity-padded to maxSections). Returns maxSections.
//
// Poles/zeros well below Nyquist go through the bilinear transform, each pre-warped at its own
// frequency. Everything above fs/12 (the HF peak, the HF shelf, the network's top-end roll-off)
// is designed as one group: poles mapped exactly (z = e^{sT}) and a numerator fitted by least
// squares to the circuit's magnitude over the upper band, which also absorbs the bilinear
// transform's error there. So the response stays on the circuit's curve right up to Nyquist.
inline int design (const Settings& st, double fs, Biquad* out, int maxSections = 6)
{
    for (int i = 0; i < maxSections; ++i) out[i] = Biquad {};
    if (st.lowBoost <= 0 && st.lowAtten <= 0 && st.highBoost <= 0 && st.highAtten <= 0) return maxSections;

    Settings zs = st; zs.lowBoost = zs.lowAtten = zs.highBoost = zs.highAtten = 0;
    const auto a = network (st), b = network (zs);
    cplx Z[16], P[16];
    int nz = roots (a.num, Z);  nz += roots (b.den, Z + nz);
    int np = roots (a.den, P);  np += roots (b.num, P + np);

    // cancel coincident pole/zero pairs (the zero-setting normalisation shares several roots)
    bool zUsed[16] {}, pUsed[16] {};
    for (int i = 0; i < nz; ++i)
        for (int j = 0; j < np; ++j)
            if (! pUsed[j] && std::abs (Z[i] - P[j]) <= 1e-3 * std::max (std::abs (P[j]), 1e-9)) { zUsed[i] = pUsed[j] = true; break; }

    // Split between the bilinear (low) and fitted (high) groups: the widest gap between root
    // frequencies within fs/16 .. fs/6, so a pole and the zero that nearly cancels it stay together.
    const double T = 1.0 / fs;
    double split = 2 * kPi * fs / 12.0 / wn;   // in u units
    {
        double mags[34]; int nm = 0;
        for (int j = 0; j < np; ++j) if (! pUsed[j]) mags[nm++] = std::abs (P[j]);
        for (int i = 0; i < nz; ++i) if (! zUsed[i]) mags[nm++] = std::abs (Z[i]);
        const double lo = 2 * kPi * fs / 16.0 / wn, hi = 2 * kPi * fs / 6.0 / wn;
        mags[nm++] = lo; mags[nm++] = hi;
        std::sort (mags, mags + nm);
        double best = -1;
        for (int i = 0; i + 1 < nm; ++i)
        {
            const double x0 = std::max (mags[i], lo), x1 = std::min (mags[i + 1], hi);
            if (x1 <= x0) continue;
            const double gap = std::log (x1 / x0);
            if (gap > best) { best = gap; split = std::sqrt (x0 * x1); }
        }
    }
    cplx lp[16], lz[16], hp[16]; int nlp = 0, nlz = 0, nhp = 0;
    const double farAbove = 2 * kPi * fs / wn;   // poles above fs only tilt the audio band: left to the fit
    for (int j = 0; j < np; ++j)
        if (! pUsed[j]) { if (std::abs (P[j]) < split) lp[nlp++] = P[j]; else if (std::abs (P[j]) < farAbove) hp[nhp++] = P[j]; }
    for (int i = 0; i < nz; ++i) if (! zUsed[i] && std::abs (Z[i]) < split) lz[nlz++] = Z[i];
    // more low zeros than low poles: the highest ones go to the high-band fit instead
    std::sort (lz, lz + nlz, [] (cplx x, cplx y) { return std::abs (x) < std::abs (y); });
    int dropped = 0;
    while (nlz > nlp)
    {
        const bool pair = nlz >= 2 && lz[nlz - 1].imag() != 0;
        nlz -= pair ? 2 : 1; dropped += pair ? 2 : 1;
    }

    // ---- low group: pole sections, each zero factor joins the section nearest in log frequency
    cplx pg[8][2], zg[8][2]; int pc[8], zc[8];
    const int nsp = pairRoots (lp, nlp, pg, pc), nzf = pairRoots (lz, nlz, zg, zc);
    struct Sec { cplx p[2], z[2]; int np = 0, nz = 0; } sec[8];
    int ns = 0;
    for (int i = 0; i < nsp; ++i) { sec[ns].np = pc[i]; sec[ns].p[0] = pg[i][0]; sec[ns].p[1] = pg[i][1]; ++ns; }
    auto lg = [] (cplx v) { return std::log (std::max (std::abs (v), 1e-9)); };
    bool zDone[8] {};
    for (int phase = 2; phase >= 1; --phase)
        for (;;)
        {
            int bz = -1, bs = -1; double bd = 1e300;
            for (int f = 0; f < nzf; ++f)
            {
                if (zDone[f] || zc[f] != phase) continue;
                for (int i = 0; i < ns; ++i)
                {
                    if (sec[i].np - sec[i].nz < zc[f]) continue;
                    double d = 1e300;
                    for (int k = 0; k < sec[i].np; ++k) d = std::min (d, std::abs (lg (sec[i].p[k]) - lg (zg[f][0])));
                    if (d < bd) { bd = d; bz = f; bs = i; }
                }
            }
            if (bz < 0) break;
            for (int k = 0; k < zc[bz]; ++k) sec[bs].z[sec[bs].nz++] = zg[bz][k];
            zDone[bz] = true;
        }
    for (int f = 0; f < nzf; ++f) if (! zDone[f]) dropped += zc[f];   // unplaced zeros: left to the fit

    auto Kfor = [&] (cplx r)
    {
        const double w = std::min (std::abs (r) * wn, 2 * kPi * 0.45 * fs);
        return w > 1e-3 ? w / std::tan (w * T * 0.5) : 2.0 / T;
    };
    int nOut = 0;
    for (int i = 0; i < ns && nOut < maxSections; ++i)
    {
        const auto& s = sec[i];
        // (s - r) -> [(K - r) - (K + r) z^-1] / (1 + z^-1), K pre-warped at |r|
        cplx num[3] = { 1.0, 0.0, 0.0 }, den[3] = { 1.0, 0.0, 0.0 };
        for (int k = 0; k < s.np; ++k) { const cplx r = s.p[k] * wn; const double K = Kfor (s.p[k]); mulTerm (den, K - r, -(K + r)); }
        for (int k = 0; k < s.nz; ++k) { const cplx r = s.z[k] * wn; const double K = Kfor (s.z[k]); mulTerm (num, K - r, -(K + r)); }
        // unmatched factors get a constant (2 = (1 + z^-1) at DC) rather than a root at Nyquist;
        // the high-band fit below absorbs the difference near Nyquist
        for (int k = s.nz; k < s.np; ++k) mulTerm (num, 2.0, 0.0);
        for (int k = s.np; k < s.nz; ++k) mulTerm (den, 2.0, 0.0);
        const double a0 = den[0].real();
        out[nOut++] = { num[0].real() / a0, num[1].real() / a0, num[2].real() / a0, den[1].real() / a0, den[2].real() / a0 };
    }

    // ---- high group: exact poles, least-squares numerator over the upper band
    const int room = 2 * (maxSections - nOut);
    std::sort (hp, hp + nhp, [] (cplx x, cplx y) { return std::abs (x) < std::abs (y); });
    if (nhp > room)   // over budget (not expected): keep the lowest poles, never half a conjugate pair
    {
        nhp = room;
        if (nhp > 0 && hp[nhp - 1].imag() != 0 && std::abs (hp[nhp] - std::conj (hp[nhp - 1])) < 1e-9 * std::abs (hp[nhp])) --nhp;
    }
    double A[8] { 1.0 };   // high-group denominator in z^-1 (degree nhp)
    {
        cplx acc[9] { 1.0 };
        for (int j = 0; j < nhp; ++j)
        {
            const cplx zp = std::exp (hp[j] * wn * T);
            for (int k = j + 1; k >= 1; --k) acc[k] -= zp * acc[k - 1];
        }
        for (int k = 0; k <= nhp && k < 8; ++k) A[k] = acc[k].real();
    }
    int nhz = 0;   // zeros the fit has to supply: high-group zeros below fs, plus those handed over
    for (int i = 0; i < nz; ++i) if (! zUsed[i] && std::abs (Z[i]) >= split && std::abs (Z[i]) < farAbove) ++nhz;
    const int N = std::min (std::min (std::max (std::max (nhp, nhz + dropped), 2) + 1, 7), std::max (room, 1));   // numerator order (+1 spare)
    auto lowDigital2 = [&] (double w) { cplx h = 1.0; for (int i = 0; i < nOut; ++i) h *= biquadResponse (out[i], w); return std::norm (h); };
    auto A2 = [&] (double w) { cplx v = 0; for (int k = nhp; k >= 0; --k) v = v * std::polar (1.0, -w) + A[k]; return std::norm (v); };
    // target for |B|^2 = |H_analogue|^2 |A|^2 / |H_lowDigital|^2, fitted as r0 + 2 sum r_k cos(k w)
    double M[8][8] {}, v[8] {};
    const double wLo = std::min (2 * kPi * 400.0 / fs, 0.5 * split * wn * T), wHi = kPi * 0.995;
    const int grid = 72;
    for (int g = 0; g < grid; ++g)
    {
        const double w = wLo * std::pow (wHi / wLo, g / (grid - 1.0));
        const double tgt = std::norm (relResponse (a, b, w * fs / (2 * kPi))) * A2 (w) / std::max (lowDigital2 (w), 1e-30);
        double basis[8];
        for (int k = 0; k <= N; ++k) basis[k] = (k == 0 ? 1.0 : 2.0 * std::cos (k * w)) / tgt;   // relative error
        for (int r = 0; r <= N; ++r) { v[r] += basis[r]; for (int c = 0; c <= N; ++c) M[r][c] += basis[r] * basis[c]; }
    }
    if (solve (M, v, N + 1))
    {
        // R(cos w) = r0 + 2 sum r_k T_k(x): build the polynomial in x = cos w via Chebyshev recurrence
        double Tk[8][8] {}; Tk[0][0] = 1; Tk[1][1] = 1;
        for (int k = 2; k <= N; ++k) for (int i = 0; i <= k; ++i) Tk[k][i] = (i > 0 ? 2 * Tk[k - 1][i - 1] : 0) - Tk[k - 2][i];
        Poly R; R.n = N;
        for (int k = 0; k <= N; ++k) for (int i = 0; i <= k; ++i) R.c[(size_t) i] += (k == 0 ? 1.0 : 2.0) * v[k] * Tk[k][i];
        cplx xr[8]; const int nx = roots (R, xr);
#if defined (EQP_DEBUG)
        printf ("fit N=%d nhp=%d nOut(low)=%d\n", N, nhp, nOut);
        for (int k = 0; k <= N; ++k) printf ("  r%d = %.6g\n", k, v[k]);
        for (int i = 0; i < nx; ++i) printf ("  xroot %.6g%+.6gi\n", xr[i].real(), xr[i].imag());
        for (double f : { 500.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            const double w = 2 * kPi * f / fs;
            double Rv = 0; for (int k = 0; k <= N; ++k) Rv += (k == 0 ? 1.0 : 2.0) * v[k] * std::cos (k * w);
            const double tgt = std::norm (relResponse (a, b, f)) * A2 (w) / std::max (lowDigital2 (w), 1e-30);
            printf ("  f %6.0f  R %.6g  tgt %.6g\n", f, Rv, tgt);
        }
#endif
        // each x root gives z + 1/z = 2x; keep the root inside the unit circle (minimum phase)
        cplx q[8]; int nq = 0;
        for (int i = 0; i < nx; ++i)
        {
            const cplx w2 = 2.0 * xr[i], d = std::sqrt (w2 * w2 - 4.0);
            cplx z = (w2 + d) * 0.5; if (std::abs (z) > 1.0) z = (w2 - d) * 0.5;
            if (std::abs (z.imag()) < 1e-9) z = z.real();
            q[nq++] = z;
        }
        double Rp = 0; for (int k = 0; k <= N; ++k) Rp += (k == 0 ? 1.0 : 2.0) * v[k];   // R at w = 0
        cplx B0 = 1.0; for (int i = 0; i < nq; ++i) B0 *= (1.0 - q[i]);
        double c = std::sqrt (std::max (Rp, 0.0)) / std::max (std::abs (B0), 1e-30);
        if (! (Rp > 0) || ! std::isfinite (c))   // fall back to the Nyquist end for the scale
        {
            double Rn = 0; for (int k = 0; k <= N; ++k) Rn += (k == 0 ? 1.0 : 2.0) * v[k] * (k % 2 ? -1.0 : 1.0);
            cplx Bn = 1.0; for (int i = 0; i < nq; ++i) Bn *= (1.0 + q[i]);
            c = std::sqrt (std::max (Rn, 0.0)) / std::max (std::abs (Bn), 1e-30);
        }
        // group into biquads: pole factors and zero factors in matching order of frequency
        cplx hz[8]; for (int i = 0; i < nq; ++i) hz[i] = q[i];
        cplx pp[8][2], zz[8][2]; int ppc[8], zzc[8];
        cplx hpz[16]; for (int j = 0; j < nhp; ++j) hpz[j] = std::exp (hp[j] * wn * T);
        // pairRoots works on any complex set; for z-domain sort by angle-ish via |log|
        const int npf = pairRoots (hpz, nhp, pp, ppc), nzq = pairRoots (hz, nq, zz, zzc);
        const int nsec = std::max ((nhp + 1) / 2, (nq + 1) / 2);
        for (int i = 0; i < nsec && nOut < maxSections; ++i)
        {
            cplx num[3] = { 1.0, 0.0, 0.0 }, den[3] = { 1.0, 0.0, 0.0 };
            if (i < npf) for (int k = 0; k < ppc[i]; ++k) mulTerm (den, 1.0, -pp[i][k]);
            if (i < nzq) for (int k = 0; k < zzc[i]; ++k) mulTerm (num, 1.0, -zz[i][k]);
            const double g = i == 0 ? c : 1.0;
            out[nOut++] = { g * num[0].real(), g * num[1].real(), g * num[2].real(), den[1].real(), den[2].real() };
        }
    }

    // every section unity at the reference frequency (keeps coefficients well scaled), then the
    // overall gain and polarity of the analogue response there go on the first section
    const double fref = std::min (1000.0, 0.2 * fs), wref = 2 * kPi * fref / fs;
    for (int i = 0; i < nOut; ++i)
    {
        const double m = std::abs (biquadResponse (out[i], wref));
        if (m > 1e-30 && std::isfinite (m)) { out[i].b0 /= m; out[i].b1 /= m; out[i].b2 /= m; }
    }
    cplx dig = 1.0;
    for (int i = 0; i < nOut; ++i) dig *= biquadResponse (out[i], wref);
    const cplx an = relResponse (a, b, fref);
    double g = std::abs (an) / std::max (std::abs (dig), 1e-30);
    if ((an * std::conj (dig)).real() < 0) g = -g;
    out[0].b0 *= g; out[0].b1 *= g; out[0].b2 *= g;
    for (int i = 0; i < nOut; ++i)   // anything non-finite: fall back to a bypass rather than noise
        if (! std::isfinite (out[i].b0 + out[i].b1 + out[i].b2 + out[i].a1 + out[i].a2))
        {
            for (int k = 0; k < maxSections; ++k) out[k] = Biquad {};
            break;
        }
    return maxSections;
}

// ---- time-domain simulation of the network ------------------------------------------------------
class CircuitSim
{
public:
    // fs: the (oversampled) rate the simulation runs at
    void prepare (double sampleRate) { fs = sampleRate; key = {}; built = false; reset(); }
    void reset()
    {
        std::fill (std::begin (J), std::end (J), 0.0); std::fill (std::begin (Jprev), std::end (Jprev), 0.0);
        xPrev = 0; std::memset (compZ, 0, sizeof (compZ));
    }

    // Pots may change every call (state carries over, as in the circuit); selector changes switch
    // capacitors/inductor like the hardware's rotary switches.
    void set (const Settings& st)
    {
        const std::array<double, 10> k { st.lfHz, (double) st.hf, (double) st.haf, st.lowBoost, st.lowAtten,
                                         st.highBoost, st.highAtten, st.bandwidth, st.lowSpread, fs };
        if (built && k == key) return;
        const bool selectorsChanged = ! built || k[0] != key[0] || k[1] != key[1] || k[2] != key[2] || k[9] != key[9];
        // element voltages at the last processed sample, under the old model
        double v[nx] {};
        const bool carry = built;
        if (carry)
            for (int e = 0; e < nx; ++e)
            {
                v[e] = Ev[e][0] * xPrev;
                for (int j = 0; j < nx; ++j) v[e] += Ev[e][j + 1] * Jprev[j];
            }
        double Gold[nx]; std::copy (std::begin (Ge), std::end (Ge), Gold);
        key = k; built = true;
        build (st, A, B, C, D, Ev, Ge);
        // A capacitor (or inductor) whose value changed keeps its voltage and current, as a physical
        // part would: history source J = G v + i, so J moves by (G' - G) v.
        if (carry)
            for (int e = 0; e < nx; ++e)
                if (Ge[e] != Gold[e]) J[e] += (Ge[e] - Gold[e]) * v[e];
        if (selectorsChanged) buildCompensation (st);
    }

    inline double process (double x) noexcept
    {
        double y = D * x;
        for (int i = 0; i < nx; ++i) y += C[i] * J[i];
        double Jn[nx];
        for (int i = 0; i < nx; ++i)
        {
            double a = B[i] * x;
            for (int j = 0; j < nx; ++j) a += A[i][j] * J[j];
            Jn[i] = a;
        }
        for (int i = 0; i < nx; ++i) { Jprev[i] = J[i]; J[i] = Jn[i]; }
        xPrev = x;
        // zero-setting compensation + make-up gain (the job of the EQP-1A's amplifier)
        y *= makeup;
        for (int k = 0; k < nComp; ++k)
        {
            const auto& c = comp[k];
            const double o = c.b0 * y + compZ[k][0];
            compZ[k][0] = c.b1 * y - c.a1 * o + compZ[k][1];
            compZ[k][1] = c.b2 * y - c.a2 * o;
            y = o;
        }
        return y;
    }

    // Digital frequency response of the simulation (without compensation), for tests
    cplx simResponse (double hz) const { return response (A, B, C, D, hz) * makeup * compResponse (hz); }

private:
    static constexpr int nx = 5;        // Cb, Lb, Chc, Clc, Clb
    static constexpr int nn = 8;        // circuit nodes
    double fs = 192000;
    std::array<double, 10> key {};
    bool built = false;
    double A[nx][nx] {}, B[nx] {}, C[nx] {}, D = 0;
    double J[nx] {}, Jprev[nx] {}, xPrev = 0;
    double Ev[nx][nx + 1] {}, Ge[nx] {};   // element voltages in terms of (x, J); companion conductances
    Biquad comp[4]; int nComp = 0; double compZ[4][2] {}; double makeup = 1;

    // Builds the discrete state-space model (state = companion-model history sources).
    void build (const Settings& st, double (&Am)[nx][nx], double (&Bm)[nx], double (&Cm)[nx], double& Dm,
                double (&Evm)[nx][nx + 1], double (&Gm)[nx]) const
    {
        enum { W1, Cn, N1, N2, W2, N3, F, Dn };
        const double T = 1.0 / fs;
        const double Rth = Rsource * Rterm / (Rsource + Rterm);
        const double k  = std::clamp (st.highBoost / 10.0, 0.0, 1.0);
        const double Rb = std::max (k * 1e4, Rmin), Ra = std::max ((1 - k) * 1e4, Rmin);
        const auto   lc = hfLC[std::clamp (st.hf, 0, 6)];
        const double Rbw = std::max (std::clamp (st.bandwidth / 10.0, 0.0, 1.0) * 2500.0, Rmin);
        const double t  = std::clamp (st.highAtten / 10.0, 0.0, 1.0);
        const double R1 = std::max ((1 - t) * 1000.0, Rmin), R2 = std::max (t * 1000.0, Rmin);
        const double Ct = haC[std::clamp (st.haf, 0, 2)];
        const double Rc = 1e5 * audioTaper (st.lowAtten / 10.0) + 1000.0;
        const double Rl = std::max (1e4 * audioTaper (st.lowBoost / 10.0), Rmin);
        const double Cc = lfCutC (st.lfHz) * st.lowSpread, Cl = lfBoostC (st.lfHz) / st.lowSpread;

        auto Kat = [&] (double f) { const double w = 2 * kPi * f; return w / std::tan (w * T * 0.5); };
        const double f0  = 1.0 / (2 * kPi * std::sqrt (lc.L * lc.C));
        const double hafHz[] = { 5000.0, 10000.0, 20000.0 };
        const double K0 = 2.0 / T, Klc = Kat (std::min (f0, 0.45 * fs)), Kt = Kat (std::min (0.7 * hafHz[std::clamp (st.haf, 0, 2)], 0.45 * fs));

        double G[nn][nn] {};
        auto stamp = [&] (int a, int b, double g)
        {
            if (a >= 0) G[a][a] += g;
            if (b >= 0) G[b][b] += g;
            if (a >= 0 && b >= 0) { G[a][b] -= g; G[b][a] -= g; }
        };
        const double gs = 1.0 / (Rth + Ra);
        stamp (W1, -1, gs);
        stamp (W1, Cn, 1 / Rb);
        stamp (N2, Cn, 1 / Rbw);
        stamp (Cn, Dn, 1 / Rc);
        stamp (Cn, W2, 1 / R1);
        stamp (W2, F, 1 / R2);
        stamp (W2, N3, 1 / 75.0);
        stamp (F, -1, 1 / Rl);
        stamp (F, Dn, 1 / Rfd);
        stamp (Dn, -1, 1 / Rload);
        // reactive elements: { node a, node b, conductance, is inductor }
        struct E { int a, b; double g; bool ind; } e[nx] = {
            { W1, N1, Klc * lc.C, false }, { N1, N2, 1.0 / (Klc * lc.L), true },
            { N3, F, Kt * Ct, false }, { Cn, Dn, K0 * Cc, false }, { F, -1, K0 * Cl, false } };
        for (auto& x : e) stamp (x.a, x.b, x.g);

        // right-hand sides: column 0 = input, columns 1..5 = unit history source of each element
        double M[nn][nn] {}, R[nn][nx + 1] {};
        for (int i = 0; i < nn; ++i) for (int j = 0; j < nn; ++j) M[i][j] = G[i][j];
        R[W1][0] = gs;
        for (int i = 0; i < nx; ++i)
        {
            const double sgn = e[i].ind ? -1.0 : 1.0;   // capacitor: J injected into a; inductor: drawn from a
            if (e[i].a >= 0) R[e[i].a][i + 1] += sgn;
            if (e[i].b >= 0) R[e[i].b][i + 1] -= sgn;
        }
        // Gaussian elimination with partial pivoting, all right-hand sides at once
        for (int c = 0; c < nn; ++c)
        {
            int p = c;
            for (int r = c + 1; r < nn; ++r) if (std::abs (M[r][c]) > std::abs (M[p][c])) p = r;
            for (int j = 0; j < nn; ++j) std::swap (M[c][j], M[p][j]);
            for (int j = 0; j <= nx; ++j) std::swap (R[c][j], R[p][j]);
            for (int r = c + 1; r < nn; ++r)
            {
                const double f = M[r][c] / M[c][c];
                if (f == 0.0) continue;
                for (int j = c; j < nn; ++j) M[r][j] -= f * M[c][j];
                for (int j = 0; j <= nx; ++j) R[r][j] -= f * R[c][j];
            }
        }
        double V[nn][nx + 1] {};
        for (int r = nn - 1; r >= 0; --r)
            for (int j = 0; j <= nx; ++j)
            {
                double a = R[r][j];
                for (int k2 = r + 1; k2 < nn; ++k2) a -= M[r][k2] * V[k2][j];
                V[r][j] = a / M[r][r];
            }
        auto vab = [&] (const E& x, int col) { return (x.a >= 0 ? V[x.a][col] : 0.0) - (x.b >= 0 ? V[x.b][col] : 0.0); };
        // J'_e = 2 g_e v_e - J_e (capacitor) or 2 g_e v_e + J_e (inductor)
        for (int i = 0; i < nx; ++i)
        {
            Bm[i] = 2 * e[i].g * vab (e[i], 0);
            for (int j = 0; j < nx; ++j) Am[i][j] = 2 * e[i].g * vab (e[i], j + 1) + (i == j ? (e[i].ind ? 1.0 : -1.0) : 0.0);
        }
        Dm = V[Dn][0];
        for (int j = 0; j < nx; ++j) Cm[j] = V[Dn][j + 1];
        for (int i = 0; i < nx; ++i) { Gm[i] = e[i].g; for (int j = 0; j <= nx; ++j) Evm[i][j] = vab (e[i], j); }
    }

    cplx response (const double (&Am)[nx][nx], const double (&Bm)[nx], const double (&Cm)[nx], double Dm, double hz) const
    {
        // H(z) = D + C (z I - A)^-1 B z^-1 ... with J[n+1] = A J[n] + B x[n], y[n] = C J[n] + D x[n]
        const cplx z = std::polar (1.0, 2 * kPi * hz / fs);
        cplx M[nx][nx + 1];
        for (int i = 0; i < nx; ++i) { for (int j = 0; j < nx; ++j) M[i][j] = (i == j ? z : cplx (0.0)) - Am[i][j]; M[i][nx] = Bm[i]; }
        for (int c = 0; c < nx; ++c)
        {
            int p = c;
            for (int r = c + 1; r < nx; ++r) if (std::abs (M[r][c]) > std::abs (M[p][c])) p = r;
            for (int j = 0; j <= nx; ++j) std::swap (M[c][j], M[p][j]);
            for (int r = 0; r < nx; ++r)
            {
                if (r == c) continue;
                const cplx f = M[r][c] / M[c][c];
                for (int j = c; j <= nx; ++j) M[r][j] -= f * M[c][j];
            }
        }
        cplx y = Dm;
        for (int i = 0; i < nx; ++i) y += Cm[i] * M[i][nx] / M[i][i];
        return y;
    }

    cplx compResponse (double hz) const
    {
        cplx h = 1.0;
        for (int k = 0; k < nComp; ++k) h *= biquadResponse (comp[k], 2 * kPi * hz / fs);
        return h;
    }

    // 1 / (network with every amount at zero): the residual poles/zeros after cancellation, as
    // pre-warped bilinear sections, then a gain that makes the zero setting exactly 0 dB at 1 kHz.
    void buildCompensation (const Settings& st)
    {
        Settings z = st; z.lowBoost = z.lowAtten = z.highBoost = z.highAtten = 0; z.bandwidth = 5; z.lowSpread = 1;
        const auto net = network (z);
        cplx Zr[8], Pr[8];
        const int nzr = roots (net.den, Zr), npr = roots (net.num, Pr);   // inverse: den roots are zeros
        bool zu[8] {}, pu[8] {};
        for (int i = 0; i < nzr; ++i)
            for (int j = 0; j < npr; ++j)
                if (! pu[j] && std::abs (Zr[i] - Pr[j]) <= 1e-3 * std::max (std::abs (Pr[j]), 1e-9)) { zu[i] = pu[j] = true; break; }
        const double T = 1.0 / fs, lim = 0.45 * fs * 2 * kPi / wn;
        cplx zz[8], pp[8]; int nzz = 0, npp = 0;
        for (int i = 0; i < nzr; ++i) if (! zu[i] && std::abs (Zr[i]) < lim) zz[nzz++] = Zr[i];
        for (int j = 0; j < npr; ++j) if (! pu[j] && std::abs (Pr[j]) < lim) pp[npp++] = Pr[j];
        cplx zg[8][2], pg[8][2]; int zc[8], pc[8];
        const int nzs = pairRoots (zz, nzz, zg, zc), nps = pairRoots (pp, npp, pg, pc);
        auto Kfor = [&] (cplx r) { const double w = std::abs (r) * wn; return w > 1e-3 ? w / std::tan (w * T * 0.5) : 2.0 / T; };
        nComp = 0;
        for (int i = 0; i < std::max (nzs, nps) && nComp < 4; ++i)
        {
            cplx num[3] = { 1.0, 0.0, 0.0 }, den[3] = { 1.0, 0.0, 0.0 };
            const int cz = i < nzs ? zc[i] : 0, cp = i < nps ? pc[i] : 0;
            for (int k2 = 0; k2 < cz; ++k2) { const cplx r = zg[i][k2] * wn; const double K = Kfor (zg[i][k2]); mulTerm (num, K - r, -(K + r)); }
            for (int k2 = 0; k2 < cp; ++k2) { const cplx r = pg[i][k2] * wn; const double K = Kfor (pg[i][k2]); mulTerm (den, K - r, -(K + r)); }
            for (int k2 = cz; k2 < cp; ++k2) mulTerm (num, 2.0, 0.0);
            for (int k2 = cp; k2 < cz; ++k2) mulTerm (den, 2.0, 0.0);
            const double a0 = den[0].real();
            comp[nComp++] = { num[0].real() / a0, num[1].real() / a0, num[2].real() / a0, den[1].real() / a0, den[2].real() / a0 };
        }
        std::memset (compZ, 0, sizeof (compZ));
        // make-up: zero setting of this simulation, through the compensation, is 0 dB at 1 kHz
        double Az[nx][nx], Bz[nx], Cz[nx], Dz, Evz[nx][nx + 1], Gz[nx];
        build (z, Az, Bz, Cz, Dz, Evz, Gz);
        makeup = 1.0;
        const double m = std::abs (response (Az, Bz, Cz, Dz, 1000.0) * compResponse (1000.0));
        makeup = m > 1e-12 ? 1.0 / m : 1.0;
    }
};

// ---- the make-up amplifier ------------------------------------------------------------------------
// EQP-1A amplifier (drawing E-72,658-2): Triad HS-29 interstage (damped by 270 pF + 43k) into a
// push-pull 12AX7, RC-coupled (0.25 uF into 200k/1M) to a push-pull 12AU7, Peerless S-217-D output
// transformer with a feedback winding back to the 12AX7 cathodes. Gain makes up the network's
// insertion loss (0 dB overall). Published: 20 Hz-20 kHz +0/-1 dB, 0.15% THD at +10 dBm, noise
// 92 dB below +10 dBm.
//
// Model: the balanced stages cancel most even harmonics, so a symmetric soft saturation (3rd
// harmonic) with a small imbalance term (2nd); output-transformer core saturation from the integrated
// signal (flux), which adds 3rd harmonic that rises towards low frequencies; band limits of the
// transformers / coupling; hiss. Levels: +4 dBu = -18 dBFS, so +10 dBm is a -12 dBFS sine.
class AmpModel
{
public:
    static constexpr double refPeak = 0.2512;   // +10 dBm sine peak in full-scale units (-12 dBFS)

    void prepare (double sampleRate, int oversampling)
    {
        fs = sampleRate;
        noiseGain = noiseRms * std::sqrt ((double) std::max (1, oversampling)) * std::sqrt (12.0);   // uniform [-0.5, 0.5]: rms 1/sqrt(12)
        // interstage + output transformer HF limit (damped), coupling/transformer LF limit
        lp = rbj (false, std::min (48000.0, 0.45 * fs), 0.6);
        hp = rbj (true, 5.0, 0.6);
        fluxGain = 2 * kPi * fluxRef / fs;
        fluxLeak = 1.0 - 2 * kPi * 2.0 / fs;    // the core "forgets" below ~2 Hz
        reset();
    }
    void reset() { std::memset (zl, 0, sizeof (zl)); std::memset (zh, 0, sizeof (zh)); flux = 0; }
    void seed (uint32_t s) { rng = s * 2654435761u + 1u; }

    inline double process (double x) noexcept
    {
        x = run (lp, zl, x);
        // push-pull stages: symmetric saturation (3rd harmonic) + slight imbalance (2nd)
        double y = std::tanh (k3 * x) / k3 + a2 * x * x;
        // output transformer: magnetising non-linearity driven by flux (integral of the voltage)
        flux = flux * fluxLeak + y * fluxGain;
        y += kt * flux * flux * flux;
        y = run (hp, zh, y);   // also removes the 2nd-harmonic term's DC
        rng = rng * 1664525u + 1013904223u;
        y += noiseGain * ((double) (rng >> 8) / 16777216.0 - 0.5);
        return y;
    }

private:
    // 3rd harmonic 0.145% and 2nd 0.03% at +10 dBm (-12 dBFS): H3 = k3^2 A^2 / 12, H2 = a2 A / 2
    static constexpr double k3 = 0.5248, a2 = 0.0024;
    // core: at 20 Hz, +10 dBm the transformer adds ~0.3% 3rd; falls ~ (20 Hz / f)^3 above that
    static constexpr double fluxRef = 20.0, kt = 0.19;
    static constexpr double noiseRms = 0.1776 * 2.512e-5;   // 92 dB below a +10 dBm sine's rms
    double fs = 192000, noiseGain = 0, fluxGain = 0, fluxLeak = 1, flux = 0;
    uint32_t rng = 1;
    Biquad lp, hp; double zl[2] {}, zh[2] {};

    Biquad rbj (bool high, double f, double q) const
    {
        const double w = 2 * kPi * f / fs, cw = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        const double b1 = high ? -(1 + cw) : (1 - cw), b0 = high ? (1 + cw) / 2 : (1 - cw) / 2;
        return { b0 / a0, b1 / a0, b0 / a0, -2 * cw / a0, (1 - al) / a0 };
    }
    static inline double run (const Biquad& c, double* z, double x) noexcept
    {
        const double o = c.b0 * x + z[0];
        z[0] = c.b1 * x - c.a1 * o + z[1];
        z[1] = c.b2 * x - c.a2 * o;
        return o;
    }
};
} // namespace eqp
