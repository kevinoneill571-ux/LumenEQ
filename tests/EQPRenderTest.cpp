// Offline test of the vintage (EQP-1A) unit through the real processor:
//  1. frequency response at 44.1 / 48 / 96 kHz vs the exact circuit transfer function
//  2. knob sweeps while audio runs: no clicks
//  3. all controls at zero: bit-for-bit transparent
//  4. CPU cost
// Build with -DLUMEN_BUILD_TESTS=ON, run build/.../LumenEQRenderTest
#include "PluginProcessor.h"
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>

using namespace lumen;

static void setP (LumenEQProcessor& p, const char* name, float plain)
{
    auto* prm = p.apvts.getParameter (LumenEQProcessor::pid (vintageBand, name));
    jassert (prm != nullptr);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

static void prep (LumenEQProcessor& p, double fs, int block, bool amp = false)
{
    p.setRateAndBufferSizeDetails (fs, block);
    p.prepareToPlay (fs, block);
    setP (p, "amp", amp ? 1.f : 0.f);
}

static double measure (LumenEQProcessor& p, double fs, double f)
{
    const int block = 256, total = (int) (fs * 0.6), skip = (int) (fs * 0.35);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    double a = 0, b = 0, ref = 0; int cnt = 0;
    for (int pos = 0; pos < total; pos += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const float x = 0.05f * (float) std::sin (2 * juce::MathConstants<double>::pi * f * (pos + i) / fs);
            buf.setSample (0, i, x); buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i)
            if (pos + i >= skip)
            {
                const double ph = 2 * juce::MathConstants<double>::pi * f * (pos + i) / fs;
                a += buf.getSample (0, i) * std::sin (ph); b += buf.getSample (0, i) * std::cos (ph); ++cnt;
            }
    }
    (void) ref;
    return 20 * std::log10 (2 * std::sqrt (a * a + b * b) / cnt / 0.05);
}

// --curves out.csv: the factory-sheet curve families, measured through the plug-in at 48 kHz
static int writeCurves (const char* path)
{
    FILE* out = std::fopen (path, "w");
    if (out == nullptr) return 1;
    std::fprintf (out, "family,label,f,plugin_db,circuit_db\n");
    const double fs = 48000, lfs[] = { 20, 30, 60, 100 };
    const char* hfN[] = { "3k", "4k", "5k", "8k", "10k", "12k", "16k" };
    const char* hafN[] = { "5k", "10k", "20k" };
    auto run = [&] (const char* fam, const char* label, std::function<void (LumenEQProcessor&, eqp::Settings&)> cfg)
    {
        LumenEQProcessor p; prep (p, fs, 256);
        eqp::Settings e; cfg (p, e);
        for (double f = 20; f <= 20001; f *= std::pow (1000.0, 1.0 / 48))
            std::fprintf (out, "\"%s\",\"%s\",%.2f,%.4f,%.4f\n", fam, label, f, measure (p, fs, f), 20 * std::log10 (std::abs (eqp::analogResponse (e, f))));
    };
    for (int lf = 0; lf < 4; ++lf)
    {
        const std::string l = std::to_string ((int) lfs[lf]) + " Hz";
        run ("LF boost (10)", l.c_str(), [&] (auto& p, auto& e) { setP (p, "plf", (float) lf); setP (p, "plb", 10); e.lfHz = lfs[lf]; e.lowBoost = 10; });
        run ("LF atten (10)", l.c_str(), [&] (auto& p, auto& e) { setP (p, "plf", (float) lf); setP (p, "pla", 10); e.lfHz = lfs[lf]; e.lowAtten = 10; });
        run ("LF boost + atten (10 + 10)", l.c_str(), [&] (auto& p, auto& e) { setP (p, "plf", (float) lf); setP (p, "plb", 10); setP (p, "pla", 10); e.lfHz = lfs[lf]; e.lowBoost = 10; e.lowAtten = 10; });
    }
    for (int hf = 0; hf < 7; ++hf)
    {
        run ("HF boost (10), sharp", hfN[hf], [&] (auto& p, auto& e) { setP (p, "phf", (float) hf); setP (p, "phbw", 0); setP (p, "phb", 10); e.hf = hf; e.bandwidth = 0; e.highBoost = 10; e.lowSpread = pultecLowQScale (0); });
        run ("HF boost (10), broad", hfN[hf], [&] (auto& p, auto& e) { setP (p, "phf", (float) hf); setP (p, "phbw", 10); setP (p, "phb", 10); e.hf = hf; e.bandwidth = 10; e.highBoost = 10; e.lowSpread = pultecLowQScale (10); });
    }
    for (int haf = 0; haf < 3; ++haf)
        run ("HF atten (10)", hafN[haf], [&] (auto& p, auto& e) { setP (p, "phaf", (float) haf); setP (p, "pha", 10); e.haf = haf; e.highAtten = 10; });
    for (float k : { 2.f, 4.f, 6.f, 8.f, 10.f })
    {
        const std::string l = "boost " + juce::String (k, 0).toStdString();
        run ("HF boost 10 kHz by step", l.c_str(), [&] (auto& p, auto& e) { setP (p, "phf", 4); setP (p, "phb", k); e.hf = 4; e.highBoost = k; });
        run ("LF boost 60 Hz by step", l.c_str(), [&] (auto& p, auto& e) { setP (p, "plf", 2); setP (p, "plb", k); e.lfHz = 60; e.lowBoost = k; });
    }
    std::fclose (out);
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && std::string (argv[1]) == "--curves") return writeCurves (argv[2]);
    if (argc > 1 && std::string (argv[1]) == "--ampdebug")
    {
        const bool ampOn = argc <= 2 || std::string (argv[2]) != "net";
        for (double A : { 0.0251, 0.0794, 0.2512 })
            for (double f : { 1000.0, 50.0 })
            {
                LumenEQProcessor p; prep (p, 48000, 256, ampOn);
                if (! ampOn) setP (p, "plb", 0.5f);
                const int block = 256, total = 48000 * 4, skip = 48000 * 3;
                juce::AudioBuffer<float> buf (2, block); juce::MidiBuffer midi;
                double cs[4] {}, cc[4] {}, dc = 0; int cnt = 0;
                for (int pos = 0; pos < total; pos += block)
                {
                    for (int i = 0; i < block; ++i) { const float x = (float) (A * std::sin (2 * juce::MathConstants<double>::pi * f * (pos + i) / 48000)); buf.setSample (0, i, x); buf.setSample (1, i, x); }
                    p.processBlock (buf, midi);
                    for (int i = 0; i < block; ++i) if (pos + i >= skip)
                    {
                        for (int k = 1; k <= 3; ++k) { const double ph = 2 * juce::MathConstants<double>::pi * k * f * (pos + i) / 48000; cs[k] += buf.getSample (0, i) * std::sin (ph); cc[k] += buf.getSample (0, i) * std::cos (ph); }
                        dc += buf.getSample (0, i); ++cnt;
                    }
                }
                double h[4]; for (int k = 1; k <= 3; ++k) h[k] = 2 * std::sqrt (cs[k] * cs[k] + cc[k] * cc[k]) / cnt;
                std::printf ("A %.4f f %5.0f: H2 %.4f%% H3 %.4f%% DC %.2e\n", A, f, 100 * h[2] / h[1], 100 * h[3] / h[1], dc / cnt);
            }
        return 0;
    }
    int failures = 0;
    const double lfs[] = { 20, 30, 60, 100 };
    struct Case { int lf; float lb, la; int hf; float bw, hb; int haf; float ha; };
    const Case cases[] = {
        { 1, 10, 0, 4, 5, 0, 2, 0 },  { 0, 0, 10, 4, 5, 0, 2, 0 },  { 2, 10, 10, 4, 5, 0, 2, 0 },
        { 3, 0, 0, 6, 0, 10, 2, 0 },  { 3, 0, 0, 0, 10, 10, 2, 0 }, { 2, 0, 0, 4, 5, 0, 0, 10 },
        { 2, 0, 0, 4, 5, 0, 2, 10 },  { 1, 6, 4, 5, 3, 7, 1, 5 },   { 0, 3, 8, 3, 8, 5, 0, 2 } };
    const double freqs[] = { 20, 30, 50, 80, 120, 200, 350, 600, 1000, 2000, 3000, 5000, 8000, 10000, 12000, 14000, 16000, 18000 };

    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        double worst = 0, worstLow = 0;
        for (const auto& c : cases)
        {
            LumenEQProcessor p;
            prep (p, fs, 256);
            setP (p, "plf", (float) c.lf); setP (p, "plb", c.lb); setP (p, "pla", c.la); setP (p, "phf", (float) c.hf);
            setP (p, "phbw", c.bw); setP (p, "phb", c.hb); setP (p, "phaf", (float) c.haf); setP (p, "pha", c.ha);
            eqp::Settings e; e.lfHz = lfs[c.lf]; e.lowBoost = c.lb; e.lowAtten = c.la; e.hf = c.hf; e.bandwidth = c.bw;
            e.highBoost = c.hb; e.haf = c.haf; e.highAtten = c.ha;
            e.lowSpread = pultecLowQScale (c.bw);   // Lumen's bandwidth-on-low extension (1 at bw 5)
            for (double f : freqs)
            {
                const double got = measure (p, fs, f), want = 20 * std::log10 (std::abs (eqp::analogResponse (e, f)));
                const double err = std::abs (got - want);
                (f <= 10000 ? worstLow : worst) = std::max (f <= 10000 ? worstLow : worst, err);
                if (err > (f <= 10000 ? 0.5 : 1.5))
                {
                    std::printf ("  FAIL fs %.0f case lf%d lb%.0f la%.0f hf%d bw%.0f hb%.0f haf%d ha%.0f @ %.0f Hz: got %.2f want %.2f\n",
                                 fs, c.lf, c.lb, c.la, c.hf, c.bw, c.hb, c.haf, c.ha, f, got, want);
                    ++failures;
                }
            }
        }
        std::printf ("fs %.0f: worst |plugin - circuit|  20 Hz-10 kHz %.3f dB,  10-18 kHz %.3f dB\n", fs, worstLow, worst);
    }

    // knob sweeps under audio: largest sample-to-sample jump vs the static case
    {
        const double fs = 48000;
        for (auto* knob : { "plb", "pla", "phb", "pha", "phbw" })
        {
            LumenEQProcessor p;
            prep (p, fs, 128);
            setP (p, "plb", 4); setP (p, "pla", 3); setP (p, "phb", 5); setP (p, "pha", 3); setP (p, "phf", 5);
            juce::AudioBuffer<float> buf (2, 128); juce::MidiBuffer midi;
            double prev = 0, prev2 = 0, worst = 0, peak = 0;
            const int blocks = (int) (fs * 3 / 128);
            for (int k = 0; k < blocks; ++k)
            {
                setP (p, knob, 10.f * (float) std::abs (std::sin (k * 0.01)));
                for (int i = 0; i < 128; ++i)
                {
                    const float x = 0.25f * (float) std::sin (2 * juce::MathConstants<double>::pi * 110.0 * (k * 128 + i) / fs);
                    buf.setSample (0, i, x); buf.setSample (1, i, x);
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < 128; ++i)
                {
                    const double y = buf.getSample (0, i);
                    if (k > 40) { worst = std::max (worst, std::abs (y - 2 * prev + prev2)); peak = std::max (peak, std::abs (y)); }
                    prev2 = prev; prev = y;
                }
            }
            const double smooth = peak * std::pow (2 * juce::MathConstants<double>::pi * 110.0 / fs, 2);
            const bool ok = worst < 4 * smooth + 1e-5;
            std::printf ("sweep %-5s: max 2nd difference %.2e (clean sine %.2e) %s\n", knob, worst, smooth, ok ? "ok" : "CLICK");
            failures += ok ? 0 : 1;
        }
    }

    // everything at zero: transparent
    {
        LumenEQProcessor p; prep (p, 48000, 256);
        juce::AudioBuffer<float> buf (2, 256), ref (2, 256); juce::MidiBuffer midi; juce::Random r (1);
        double diff = 0;
        for (int k = 0; k < 200; ++k)
        {
            for (int i = 0; i < 256; ++i) { const float x = r.nextFloat() - 0.5f; buf.setSample (0, i, x); buf.setSample (1, i, x); }
            ref.makeCopyOf (buf);
            p.processBlock (buf, midi);
            for (int i = 0; i < 256; ++i) diff = std::max (diff, (double) std::abs (buf.getSample (0, i) - ref.getSample (0, i)));
        }
        std::printf ("all controls at zero: max difference from input %.3g %s\n", diff, diff == 0 ? "ok" : "FAIL");
        failures += diff == 0 ? 0 : 1;
    }

    // CPU: vintage unit active, stereo, 48 kHz
    {
        LumenEQProcessor p; prep (p, 48000, 256);
        setP (p, "plb", 5); setP (p, "pla", 3); setP (p, "phb", 6); setP (p, "pha", 2);
        juce::AudioBuffer<float> buf (2, 256); juce::MidiBuffer midi; juce::Random r (2);
        const int blocks = 48000 * 10 / 256;
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < blocks; ++k)
        {
            for (int i = 0; i < 256; ++i) { const float x = r.nextFloat() - 0.5f; buf.setSample (0, i, x); buf.setSample (1, i, x); }
            p.processBlock (buf, midi);
        }
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("CPU: 10 s of stereo audio at 48 kHz in %.3f s (%.2f%% of one core)\n", sec, sec * 10);
    }

    // tube make-up amplifier (on by default): response, distortion, noise, switching
    {
        auto harmonics = [] (LumenEQProcessor& p, double fs, double f, double amp, double* h)
        {
            const int block = 256, total = (int) (fs * 4.0), skip = (int) (fs * 3.0);   // let the LF parts settle
            juce::AudioBuffer<float> buf (2, block); juce::MidiBuffer midi;
            double cs[6] {}, cc[6] {}; int cnt = 0;
            for (int pos = 0; pos < total; pos += block)
            {
                for (int i = 0; i < block; ++i)
                {
                    const float x = (float) (amp * std::sin (2 * juce::MathConstants<double>::pi * f * (pos + i) / fs));
                    buf.setSample (0, i, x); buf.setSample (1, i, x);
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < block; ++i)
                    if (pos + i >= skip)
                    {
                        for (int k = 1; k <= 5; ++k)
                        {
                            const double ph = 2 * juce::MathConstants<double>::pi * k * f * (pos + i) / fs;
                            cs[k] += buf.getSample (0, i) * std::sin (ph); cc[k] += buf.getSample (0, i) * std::cos (ph);
                        }
                        ++cnt;
                    }
            }
            for (int k = 1; k <= 5; ++k) h[k] = 2 * std::sqrt (cs[k] * cs[k] + cc[k] * cc[k]) / cnt;
        };
        const double fs = 48000, ref = eqp::AmpModel::refPeak;   // +10 dBm
        double worstResp = 0;
        for (double f : { 20.0, 50.0, 1000.0, 10000.0, 15000.0, 20000.0 })
        {
            LumenEQProcessor p; prep (p, fs, 256, true);
            double h[6]; harmonics (p, fs, f, 0.01, h);
            const double g = 20 * std::log10 (h[1] / 0.01);
            worstResp = std::min (worstResp, g);
            const bool ok = g <= 0.05 && g >= -1.0;
            std::printf ("amp response %5.0f Hz: %+.2f dB %s\n", f, g, ok ? "ok (spec +0/-1)" : "FAIL");
            failures += ok ? 0 : 1;
        }
        for (double f : { 1000.0, 50.0, 20.0 })
        {
            LumenEQProcessor p; prep (p, fs, 256, true);
            double h[6]; harmonics (p, fs, f, ref, h);
            const double thd = std::sqrt (h[2] * h[2] + h[3] * h[3] + h[4] * h[4] + h[5] * h[5]) / h[1] * 100;
            const bool ok = f != 1000.0 || std::abs (thd - 0.15) < 0.03;
            std::printf ("amp THD at +10 dBm (-12 dBFS), %4.0f Hz: %.3f%% (2nd %.3f%%, 3rd %.3f%%) %s\n", f, thd, h[2] / h[1] * 100, h[3] / h[1] * 100,
                         f == 1000.0 ? (ok ? "ok (spec 0.15%)" : "FAIL") : "");
            failures += ok ? 0 : 1;
        }
        {
            LumenEQProcessor p; prep (p, fs, 256, true);
            juce::AudioBuffer<float> buf (2, 256); juce::MidiBuffer midi; double s2 = 0; int cnt = 0;
            for (int k = 0; k < 400; ++k)
            {
                buf.clear(); p.processBlock (buf, midi);
                if (k > 100) for (int i = 0; i < 256; ++i) { s2 += buf.getSample (0, i) * buf.getSample (0, i); ++cnt; }
            }
            const double below = 20 * std::log10 (ref / std::sqrt (2.0)) - 10 * std::log10 (s2 / cnt);
            const bool ok = std::abs (below - 92) < 2;
            std::printf ("amp noise: %.1f dB below +10 dBm %s\n", below, ok ? "ok (spec 92 dB)" : "FAIL");
            failures += ok ? 0 : 1;
        }
        {
            LumenEQProcessor p; prep (p, fs, 128, true);
            juce::AudioBuffer<float> buf (2, 128); juce::MidiBuffer midi;
            double prev = 0, prev2 = 0, worst = 0, peak = 0;
            for (int k = 0; k < 1500; ++k)
            {
                if (k % 100 == 50) setP (p, "amp", (k / 100) % 2 ? 1.f : 0.f);
                for (int i = 0; i < 128; ++i)
                {
                    const float x = 0.25f * (float) std::sin (2 * juce::MathConstants<double>::pi * 110.0 * (k * 128 + i) / fs);
                    buf.setSample (0, i, x); buf.setSample (1, i, x);
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < 128; ++i)
                {
                    const double y = buf.getSample (0, i);
                    if (k > 40) { worst = std::max (worst, std::abs (y - 2 * prev + prev2)); peak = std::max (peak, std::abs (y)); }
                    prev2 = prev; prev = y;
                }
            }
            const double smooth = peak * std::pow (2 * juce::MathConstants<double>::pi * 110.0 / fs, 2);
            const bool ok = worst < 4 * smooth + 1e-5;
            std::printf ("amp in/out switching: max 2nd difference %.2e (clean sine %.2e) %s\n", worst, smooth, ok ? "ok" : "CLICK");
            failures += ok ? 0 : 1;
        }
    }

    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
