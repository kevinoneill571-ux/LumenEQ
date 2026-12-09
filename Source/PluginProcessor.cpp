#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace lumen;

namespace
{
juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float s, float e, float n) { return s * std::pow (e / s, n); },
             [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
             [] (float s, float e, float v) { return juce::jlimit (s, e, v); } };
}
juce::String fmtHz (float v)
{
    return v >= 1000.f ? juce::String (v / 1000.f, v >= 10000.f ? 1 : 2) + " kHz"
                       : juce::String (v, v < 100.f ? 1 : 0) + " Hz";
}
juce::String fmtDb (float v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; }

const char* bandParamNames[] = { "used", "on", "type", "freq", "gain", "q", "slope", "place",
                                 "dyn", "thresh", "ratio", "range", "attack", "release", "knee", "dynmode", "dyntarget",
                                 "plf", "plb", "pla", "phf", "phbw", "phb", "phaf", "pha" };   // phc (high cut) exists on the vintage unit only

inline float runCascade (const Coeffs* c, int n, double (&z)[maxStages][2], float in) noexcept
{
    double y = in;
    for (int k = 0; k < n; ++k)
    {
        const double out = c[k].b0 * y + z[k][0];
        z[k][0] = c[k].b1 * y - c[k].a1 * out + z[k][1];
        z[k][1] = c[k].b2 * y - c[k].a2 * out;
        y = out;
    }
    return (float) y;
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout LumenEQProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    using F = juce::AudioParameterFloat;  using C = juce::AudioParameterChoice;  using B = juce::AudioParameterBool;
    using A = juce::AudioParameterFloatAttributes;
    auto id = [] (const juce::String& s) { return juce::ParameterID { s, 1 }; };

    auto lin = [] (float lo, float hi) { return juce::NormalisableRange<float> (lo, hi); };
    auto withText = [] (std::function<juce::String (float)> f) { return A().withStringFromValueFunction ([f] (float v, int) { return f (v); }); };
    auto one = [] (float v) { return juce::String (v, 1); };
    auto ms  = [] (float v) { return juce::String (v, v < 10.f ? 1 : 0) + " ms"; };

    juce::StringArray slopeNames, lfN, hfN, hafN;
    for (int s : slopes)     slopeNames.add (juce::String (s) + " dB/oct");
    for (float f : pultecLF)  lfN.add (juce::String ((int) f) + " Hz");
    for (float f : pultecHF)  hfN.add (juce::String ((int) (f / 1000)) + " k");
    for (float f : pultecHAF) hafN.add (juce::String ((int) (f / 1000)) + " k");

    auto addDyn = [&] (auto P, const juce::String& n)
    {
        layout.add (std::make_unique<B> (id (P ("dyn")), n + "Dynamic", false));
        layout.add (std::make_unique<F> (id (P ("thresh")), n + "Threshold", lin (-80.f, 0.f), -30.f, withText ([] (float v) { return juce::String (v, 1) + " dB"; })));
        layout.add (std::make_unique<F> (id (P ("ratio")), n + "Ratio", logRange (1.f, 20.f), 3.f, withText ([] (float v) { return juce::String (v, 1) + ":1"; })));
        layout.add (std::make_unique<F> (id (P ("range")), n + "Range", lin (-30.f, 30.f), -6.f, withText (fmtDb)));
        layout.add (std::make_unique<F> (id (P ("attack")), n + "Attack", logRange (0.1f, 200.f), 10.f, withText (ms)));
        layout.add (std::make_unique<F> (id (P ("release")), n + "Release", logRange (5.f, 2000.f), 120.f, withText (ms)));
        layout.add (std::make_unique<F> (id (P ("knee")), n + "Knee", lin (0.f, 24.f), 6.f, withText ([] (float v) { return juce::String (v, 1) + " dB"; })));
        layout.add (std::make_unique<C> (id (P ("dynmode")), n + "Dynamic Mode", juce::StringArray { "Above", "Below" }, 0));
        layout.add (std::make_unique<C> (id (P ("dyntarget")), n + "Dynamic Target", juce::StringArray { "Low Boost", "High Boost" }, 0));
    };
    auto addPultec = [&] (auto P, const juce::String& n)
    {
        layout.add (std::make_unique<C> (id (P ("plf")), n + "Low Freq", lfN, 2));
        layout.add (std::make_unique<F> (id (P ("plb")), n + "Low Boost", lin (0.f, 10.f), 0.f, withText (one)));
        layout.add (std::make_unique<F> (id (P ("pla")), n + "Low Atten", lin (0.f, 10.f), 0.f, withText (one)));
        layout.add (std::make_unique<C> (id (P ("phf")), n + "High Freq", hfN, 4));
        layout.add (std::make_unique<F> (id (P ("phbw")), n + "Bandwidth", lin (0.f, 10.f), 5.f,
                                         withText ([] (float v) { return (v < 3 ? "Sharp " : v > 7 ? "Broad " : "") + juce::String (v, 1); })));
        layout.add (std::make_unique<F> (id (P ("phb")), n + "High Boost", lin (0.f, 10.f), 0.f, withText (one)));
        layout.add (std::make_unique<C> (id (P ("phaf")), n + "Atten Sel", hafN, 2));
        layout.add (std::make_unique<F> (id (P ("pha")), n + "High Atten", lin (0.f, 10.f), 0.f, withText (one)));
    };

    // Vintage EQP-style unit (its own page; always first in the chain)
    {
        auto V = [] (const char* s) { return pid (vintageBand, s); };
        layout.add (std::make_unique<B> (id (V ("on")), "EQP In", true));
        addPultec (V, "EQP ");
        layout.add (std::make_unique<F> (id (V ("phc")), "EQP High Cut",
            juce::NormalisableRange<float> (hiCutMin, hiCutOff,
                [] (float, float, float t) { return hiCutFromPos (t); },
                [] (float, float, float f) { return hiCutToPos (f); },
                [] (float, float, float f) { return hiCutActive (f) ? juce::jlimit (hiCutMin, hiCutMax, f) : hiCutOff; }),
            hiCutOff,
            withText ([] (float v) { return hiCutActive (v) ? juce::String (v / 1000.f, v < 10000.f ? 2 : 1) + " kHz" : juce::String ("Off"); })));
        layout.add (std::make_unique<B> (id (V ("amp")), "EQP Tube Amp", true));
        addDyn (V, "EQP ");
    }

    for (int b = 0; b < maxBands; ++b)
    {
        const juce::String n = "Band " + juce::String (b + 1) + " ";
        auto P = [b] (const char* s) { return pid (b, s); };
        layout.add (std::make_unique<B> (id (P ("used")), n + "Used", false));
        layout.add (std::make_unique<B> (id (P ("on")), n + "Enabled", true));
        layout.add (std::make_unique<C> (id (P ("type")), n + "Shape", shapeNames(), 0));
        layout.add (std::make_unique<F> (id (P ("freq")), n + "Frequency", logRange (10.f, 30000.f), 1000.f, withText (fmtHz)));
        layout.add (std::make_unique<F> (id (P ("gain")), n + "Gain", lin (-30.f, 30.f), 0.f, withText (fmtDb)));
        layout.add (std::make_unique<F> (id (P ("q")), n + "Q", logRange (0.025f, 40.f), 1.f, withText ([] (float v) { return juce::String (v, 2); })));
        layout.add (std::make_unique<C> (id (P ("slope")), n + "Slope", slopeNames, 3));
        layout.add (std::make_unique<C> (id (P ("place")), n + "Placement", placementNames(), 0));
        addDyn (P, n);
        addPultec (P, n + "EQP ");
    }
    layout.add (std::make_unique<B> (id ("dynenable"), "Dynamics Enabled", false));
    layout.add (std::make_unique<B> (id ("fortify"), "Fortify", false));
    layout.add (std::make_unique<F> (id ("out"), "Output Gain", lin (-24.f, 24.f), 0.f, withText (fmtDb)));
    layout.add (std::make_unique<C> (id ("character"), "Character", juce::StringArray { "Clean", "Subtle", "Warm" }, 0));
    return layout;
}

LumenEQProcessor::LumenEQProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "LumenEQ", createLayout())
{
    for (int b = 0; b < numSlots; ++b)
    {
        // The vintage slot has no used/type/freq/gain/q/slope/place params: those pointers stay null.
        auto g = [&] (const char* n) { return apvts.getRawParameterValue (pid (b, n)); };
        bp[(size_t) b] = { g ("used"), g ("on"), g ("type"), g ("freq"), g ("gain"), g ("q"), g ("slope"), g ("place"),
                           g ("dyn"), g ("thresh"), g ("ratio"), g ("range"), g ("attack"), g ("release"), g ("knee"),
                           g ("dynmode"), g ("dyntarget"), g ("plf"), g ("plb"), g ("pla"), g ("phf"), g ("phbw"),
                           g ("phb"), g ("phaf"), g ("pha"), g ("phc"), g ("amp") };
    }
    outGain   = apvts.getRawParameterValue ("out");
    character = apvts.getRawParameterValue ("character");
    dynEnable = apvts.getRawParameterValue ("dynenable");
    fortify   = apvts.getRawParameterValue ("fortify");
    for (auto& a : dynGainDb) a = 0.f;
    for (auto& a : detLevelDb) a = -100.f;
    // New instances start flat: every band parameter defaults to unused, output 0 dB, Clean.
}

bool LumenEQProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void LumenEQProcessor::prepareToPlay (double sr, int maxBlock)
{
    sampleRate = sr;
    dry.setSize (2, maxBlock);
    monoTmp.assign ((size_t) maxBlock, 0.f);
    // EQP-1A circuit simulation runs at >= 176.4 kHz: 4x at 44.1/48k, 2x at 88.2/96k
    pultecOSFactor = sr < 64000.0 ? 2 : sr < 128000.0 ? 1 : 0;
    for (auto& s : state)
        for (int c = 0; c < 2; ++c)
        {
            s.os[c] = std::make_unique<juce::dsp::Oversampling<float>> (1, (size_t) pultecOSFactor,
                          juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
            s.os[c]->initProcessing (8);   // processPultec works in 8-sample slices
            s.sim[c].prepare (sr * (1 << pultecOSFactor));
            s.amp[c].prepare (sr * (1 << pultecOSFactor), 1 << pultecOSFactor);
            s.amp[c].seed ((uint32_t) (&s - state.data()) * 2u + (uint32_t) c + 1u);
        }
    for (auto& s : state) s.reset();
    outSmooth.reset (sr, 0.03);
    outSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outGain->load()));

    fortifyOS.reset();
    fortifyOS.initProcessing ((size_t) maxBlock);
    fortifyBuf.setSize (2, maxBlock);
    fortifyEq[0] = design (Kind::Peak, 3200.0, 1.2, 0.8, sr);   // presence lift
    fortifyEq[1] = design (Kind::HS, 7500.0, 2.5, 0.7, sr);     // air / "bite" shelf
    std::memset (fortifyZ, 0, sizeof (fortifyZ));
    dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.f;
    dcR = (float) (1.0 - 2.0 * juce::MathConstants<double>::pi * 10.0 / sr);
    fortifyMix.reset (sr, 0.03);
    fortifyMix.setCurrentAndTargetValue (fortify->load() > 0.5f ? 1.f : 0.f);
}

BandSettings LumenEQProcessor::readBand (int b) const
{
    const auto& p = bp[(size_t) b];
    auto ld = [] (const std::atomic<float>* a, float def) { return a != nullptr ? a->load() : def; };
    BandSettings s;
    s.used = ld (p.used, 1.f) > 0.5f;   s.on = ld (p.on, 1.f) > 0.5f;
    s.shape = (Shape) juce::jlimit (0, 8, (int) ld (p.type, (float) (int) Shape::Pultec));
    s.freq = ld (p.freq, 1000.f); s.gain = ld (p.gain, 0.f); s.q = ld (p.q, 1.f);
    s.slope = slopes[juce::jlimit (0, 7, (int) ld (p.slope, 3.f))];
    s.placement = (int) ld (p.placement, 0.f);
    s.dynOn = ld (p.dynOn, 0.f) > 0.5f;
    s.thresh = ld (p.thresh, -30.f); s.ratio = ld (p.ratio, 3.f); s.range = ld (p.range, -6.f);
    s.attack = ld (p.attack, 10.f); s.release = ld (p.release, 120.f); s.knee = ld (p.knee, 6.f);
    s.dynMode = (int) ld (p.dynMode, 0.f); s.dynTarget = (int) ld (p.dynTarget, 0.f);
    s.pLF = juce::jlimit (0, (int) std::size (pultecLF) - 1, (int) ld (p.pLF, 2.f)); s.pLB = ld (p.pLB, 0.f); s.pLA = ld (p.pLA, 0.f);
    s.pHF = juce::jlimit (0, 6, (int) ld (p.pHF, 4.f)); s.pHBW = ld (p.pHBW, 5.f); s.pHB = ld (p.pHB, 0.f);
    s.pHAF = juce::jlimit (0, 2, (int) ld (p.pHAF, 2.f)); s.pHA = ld (p.pHA, 0.f);
    s.pHC = ld (p.pHC, hiCutOff);
    s.amp = ld (p.amp, 0.f) > 0.5f;
    return s;
}

void LumenEQProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (2, getTotalNumInputChannels());
    for (int ch = numCh; ch < getTotalNumOutputChannels(); ++ch) buffer.clear (ch, 0, n);
    if (numCh == 0 || n == 0) return;

    if (dry.getNumSamples() < n) { dry.setSize (2, n, false, false, true); monoTmp.resize ((size_t) n); }
    for (int ch = 0; ch < numCh; ++ch) dry.copyFrom (ch, 0, buffer, ch, 0, n);

    auto pushMono = [&] (const juce::AudioBuffer<float>& src, ScopeFifo& fifo)
    {
        for (int i = 0; i < n; ++i)
            monoTmp[(size_t) i] = numCh > 1 ? 0.5f * (src.getSample (0, i) + src.getSample (1, i)) : src.getSample (0, i);
        fifo.push (monoTmp.data(), n);
    };
    pushMono (dry, preFifo);
    processFortify (buffer, numCh, n);

    dynAllowed = dynEnable->load() > 0.5f;
    for (int k = 0; k < numSlots; ++k)
    {
        const int b = k == 0 ? vintageBand : k - 1;   // vintage unit first, then graphic bands
        const auto s = readBand (b);
        if (! s.used || ! s.on)
        {
            state[(size_t) b].reset();
            dynGainDb[(size_t) b] = 0.f; detLevelDb[(size_t) b] = -100.f;
            continue;
        }
        processBand (b, s, buffer, n, numCh);
    }

    // Character: gentle tanh saturation (Warm adds a small asymmetry for even harmonics)
    const int ch = (int) character->load();
    if (ch > 0)
    {
        const float k = ch == 1 ? 1.25f : 2.0f, bias = ch == 2 ? 0.04f : 0.f, off = std::tanh (k * bias) / k;
        for (int c = 0; c < numCh; ++c)
        {
            auto* d = buffer.getWritePointer (c);
            for (int i = 0; i < n; ++i) d[i] = std::tanh (k * (d[i] + bias)) / k - off;
        }
    }

    outSmooth.setTargetValue (juce::Decibels::decibelsToGain (outGain->load()));
    float peak = 0.f;
    for (int i = 0; i < n; ++i)
    {
        const float g = outSmooth.getNextValue();
        for (int c = 0; c < numCh; ++c)
        {
            auto* d = buffer.getWritePointer (c);
            d[i] *= g;
            peak = std::max (peak, std::abs (d[i]));
        }
    }
    outputPeakDb = juce::Decibels::gainToDecibels (peak, -100.f);
    pushMono (buffer, postFifo);
}

void LumenEQProcessor::processBand (int b, const BandSettings& s, juce::AudioBuffer<float>& buf, int n, int numCh)
{
    auto& st = state[(size_t) b];
    const bool stereo = numCh > 1;
    const int place = stereo ? s.placement : 0;
    const bool ms = place >= 3;
    float* L = buf.getWritePointer (0);
    float* R = stereo ? buf.getWritePointer (1) : nullptr;

    if (ms)
        for (int i = 0; i < n; ++i) { const float m = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]); L[i] = m; R[i] = sd; }

    // Which channel buffers this band filters (in LR or MS domain)
    float* chans[2] { nullptr, nullptr }; int chIdx[2] { 0, 1 }; int nc = 0;
    switch (place)
    {
        case 0: chans[nc++] = L; if (stereo) chans[nc++] = R; break;
        case 1: case 3: chans[nc++] = L; chIdx[0] = 0; break;
        case 2: case 4: chans[nc++] = R; chIdx[0] = 1; break;
        default: break;
    }

    const bool pultec = s.shape == Shape::Pultec;
    auto filterRange = [&] (int start, int len)
    {
        if (pultec) { processPultec (st, s, chans, chIdx, nc, start, len); return; }
        for (int c = 0; c < nc; ++c)
        {
            auto& z = st.z[chIdx[c]];
            float* d = chans[c];
            for (int i = start; i < start + len; ++i) d[i] = runCascade (st.c, st.nStages, z, d[i]);
        }
    };
    auto rebuild = [&] (double dynDb)
    {
        const int before = st.nStages;
        if (pultec) st.pultecDyn = dynDb;   // the circuit simulation picks it up; only the high cut is biquads
        st.nStages = pultec ? pultecCutStages (s, sampleRate, st.c) : buildStages (s, dynDb, sampleRate, st.c);
        if (st.nStages != before) std::memset (st.z, 0, sizeof (st.z));
    };

    const bool dyn = dynAllowed && s.dynOn && s.canDyn();
    if (! dyn)
    {
        if (! st.valid || ! s.sameFilter (st.last) || st.env != 0.0) { st.env = 0; rebuild (0); }
        filterRange (0, n);
        dynGainDb[(size_t) b] = 0.f; detLevelDb[(size_t) b] = -100.f;
    }
    else
    {
        st.det = detectorFilter (s, sampleRate);
        const double rmsC = 1.0 - std::exp (-1.0 / (0.005 * sampleRate));
        const double atkC = 1.0 - std::exp (-1.0 / (std::max (0.05, (double) s.attack) * 0.001 * sampleRate));
        const double relC = 1.0 - std::exp (-1.0 / (std::max (1.0, (double) s.release) * 0.001 * sampleRate));
        const float* dL = dry.getReadPointer (0);
        const float* dR = stereo ? dry.getReadPointer (1) : dL;
        double lvl = -100.0;
        constexpr int sub = 16;   // coefficient update interval

        for (int start = 0; start < n; start += sub)
        {
            const int len = std::min (sub, n - start);
            for (int i = start; i < start + len; ++i)
            {
                // Side-chain is the dry input, in the band's channel domain
                const float x = place == 1 ? dL[i] : place == 2 ? dR[i] : place == 4 ? 0.5f * (dL[i] - dR[i]) : 0.5f * (dL[i] + dR[i]);
                const auto& c = st.det;
                const double y = c.b0 * x + st.detZ[0];
                st.detZ[0] = c.b1 * x - c.a1 * y + st.detZ[1];
                st.detZ[1] = c.b2 * x - c.a2 * y;
                st.detPow += (y * y - st.detPow) * rmsC;
                lvl = 10.0 * std::log10 (st.detPow + 1e-12);
                const double target = gainComputer (s, lvl);
                st.env += (target - st.env) * (std::abs (target) > std::abs (st.env) ? atkC : relC);
            }
            rebuild (st.env);
            filterRange (start, len);
        }
        dynGainDb[(size_t) b] = (float) st.env;
        detLevelDb[(size_t) b] = (float) lvl;
    }
    st.last = s; st.valid = true;

    if (ms)
        for (int i = 0; i < n; ++i) { const float m = L[i], sd = R[i]; L[i] = m + sd; R[i] = m - sd; }
}

// EQP-1A: the passive network simulated in the time domain (eqp::CircuitSim), oversampled so the
// top octave lands where the circuit puts it. Pots are smoothed over ~15 ms and applied every 8
// samples; with every boost/atten at zero the network crossfades out (the IN/OUT key). The tube
// make-up amplifier (eqp::AmpModel) follows the network inside the oversampled loop; with the amp
// switched off and the controls at zero the unit is bit-transparent.
void LumenEQProcessor::processPultec (BandState& st, const BandSettings& s, float* const* chans, const int* chIdx, int nc, int start, int len)
{
    const double dynLow = s.dynTarget == 0 ? st.pultecDyn : 0.0, dynHigh = s.dynTarget == 1 ? st.pultecDyn : 0.0;
    auto target = pultecCircuitSettings (s, dynLow, dynHigh);
    const double tgt[5] { target.lowBoost, target.lowAtten, target.highBoost, target.highAtten, target.bandwidth };
    const bool active = s.pLB > 0 || s.pLA > 0 || s.pHB > 0 || s.pHA > 0 || std::abs (st.pultecDyn) > 1e-6;
    const double mixStep = 1.0 / (0.02 * sampleRate);

    constexpr int sub = 8;
    float dryTmp[sub];
    for (int pos = start; pos < start + len; pos += sub)
    {
        const int m = std::min (sub, start + len - pos);
        const double a = st.knobsValid ? 1.0 - std::exp (-m / (0.015 * sampleRate)) : 1.0;
        for (int k = 0; k < 5; ++k)
        {
            st.knobs[k] += (tgt[k] - st.knobs[k]) * a;
            if (std::abs (tgt[k] - st.knobs[k]) < 1e-4) st.knobs[k] = tgt[k];   // settle exactly
        }
        st.knobsValid = true;
        auto cur = target;
        cur.lowBoost = st.knobs[0]; cur.lowAtten = st.knobs[1]; cur.highBoost = st.knobs[2]; cur.highAtten = st.knobs[3]; cur.bandwidth = st.knobs[4];

        // per-sample ramps (20 ms): network in/out, amp in/out, and the unit engaged at all
        double rm[sub], ra[sub], re[sub];
        auto ramp = [&] (double& v, bool on) { v = on ? std::min (1.0, v + mixStep) : std::max (0.0, v - mixStep); return v; };
        for (int i = 0; i < m; ++i)
        {
            rm[i] = ramp (st.mix, active);
            ra[i] = ramp (st.ampMix, s.amp);
            re[i] = ramp (st.engaged, active || s.amp);
        }
        const int osf = 1 << pultecOSFactor;
        for (int c = 0; c < nc; ++c)
        {
            const int ch = chIdx[c];
            float* d = chans[c] + pos;
            std::memcpy (dryTmp, d, sizeof (float) * (size_t) m);
            st.sim[ch].set (cur);
            juce::dsp::AudioBlock<float> blk (&d, 1, (size_t) m);
            auto up = st.os[ch]->processSamplesUp (blk);
            float* u = up.getChannelPointer (0);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                const int bi = std::min (m - 1, (int) i / osf);
                const double x = u[i], net = st.sim[ch].process (x);
                const double v = x + rm[bi] * (net - x);
                const double w = ra[bi] > 0 ? v + ra[bi] * (st.amp[ch].process (v) - v) : v;
                u[i] = (float) w;
            }
            st.os[ch]->processSamplesDown (blk);

            for (int i = 0; i < m; ++i)
            {
                float y = dryTmp[i] + (float) re[i] * (d[i] - dryTmp[i]);
                if (st.nStages > 0) y = runCascade (st.c, st.nStages, st.z[ch], y);
                d[i] = y;
            }
        }
    }
}

// Fortify: a console-style "one button" colour stage, applied at the input before the EQ.
// HF emphasis, then an asymmetric soft saturator (2x oversampled) whose harmonics grow with level,
// DC-blocked and crossfaded in/out over 30 ms so toggling never clicks.
void LumenEQProcessor::processFortify (juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    fortifyMix.setTargetValue (fortify->load() > 0.5f ? 1.f : 0.f);
    if (! fortifyMix.isSmoothing() && fortifyMix.getCurrentValue() <= 0.f)
        return;

    if (fortifyBuf.getNumSamples() < n) fortifyBuf.setSize (2, n, false, false, true);
    for (int c = 0; c < numCh; ++c) fortifyBuf.copyFrom (c, 0, buffer, c, 0, n);

    for (int c = 0; c < numCh; ++c)
    {
        auto* d = fortifyBuf.getWritePointer (c);
        for (int i = 0; i < n; ++i) d[i] = runCascade (fortifyEq, 2, fortifyZ[c], d[i]);
    }

    // Tuned for ~0.9% (2nd-dominant) at -18 dBFS, growing 3rd-harmonic grit and ~1.4 dB soft compression near 0 dBFS
    constexpr float drive = 1.0f, k = 1.0f, bias = 0.15f;
    static const float tb = std::tanh (k * bias);
    static const float norm = 1.f / (k * (1.f - tb * tb));   // unity small-signal gain
    juce::dsp::AudioBlock<float> block (fortifyBuf.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);
    auto up = fortifyOS.processSamplesUp (block);
    for (size_t c = 0; c < up.getNumChannels(); ++c)
    {
        auto* d = up.getChannelPointer (c);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
            d[i] = (std::tanh (k * (drive * d[i] + bias)) - tb) * norm / drive;
    }
    fortifyOS.processSamplesDown (block);

    for (int i = 0; i < n; ++i)
    {
        const float m = fortifyMix.getNextValue();
        for (int c = 0; c < numCh; ++c)
        {
            const float x = fortifyBuf.getSample (c, i);
            const float y = x - dcX[c] + dcR * dcY[c];   // DC blocker for the asymmetric stage
            dcX[c] = x; dcY[c] = y;
            const float wet = y * 0.92f;                 // ~-0.7 dB to offset the emphasis lift
            buffer.setSample (c, i, buffer.getSample (c, i) * (1.f - m) + wet * m);
        }
    }
}

// ---------------------------------------------------------------- message-thread helpers
void LumenEQProcessor::setParam (const juce::String& id, float plain)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
}

int LumenEQProcessor::addBand (Shape shape, float freq, float gain, float q)
{
    for (int b = 0; b < maxBands; ++b)
    {
        if (readBand (b).used) continue;
        for (auto* name : bandParamNames)
            if (auto* p = apvts.getParameter (pid (b, name))) p->setValueNotifyingHost (p->getDefaultValue());
        setParam (pid (b, "type"), (float) (int) shape);
        setParam (pid (b, "freq"), freq);
        setParam (pid (b, "gain"), gain);
        setParam (pid (b, "q"), (shape == Shape::LowCut || shape == Shape::HighCut) ? 0.7071f : q);
        setParam (pid (b, "used"), 1.f);
        return b;
    }
    return -1;
}

void LumenEQProcessor::removeBand (int b) { if (b >= 0 && b < maxBands) setParam (pid (b, "used"), 0.f); }
void LumenEQProcessor::clearBands() { for (int b = 0; b < maxBands; ++b) removeBand (b); }

void LumenEQProcessor::resetVintage()
{
    for (auto* name : { "on", "plf", "plb", "pla", "phf", "phbw", "phb", "phaf", "pha", "phc", "dyn", "thresh",
                        "ratio", "range", "attack", "release", "knee", "dynmode", "dyntarget" })
        if (auto* p = apvts.getParameter (pid (vintageBand, name))) p->setValueNotifyingHost (p->getDefaultValue());
}

juce::StringArray LumenEQProcessor::factoryPresetNames()
{
    return { "Default Setting (Flat)", "Starter Curve", "Kick: EQP Boost + Cut Trick",
             "Vocal: Dynamic De-ess + Air", "Mix Bus: Passive Air + Tame Mids" };
}

void LumenEQProcessor::loadFactoryPreset (int index)
{
    clearBands();
    resetVintage();
    if (index == 0) { setParam ("out", 0.f); setParam ("character", 0.f); return; }
    auto set = [this] (int b, const char* n, float v) { setParam (pid (b, n), v); };
    auto dyn = [&] (int b, float th, float rng, float ratio, float atk = 10.f, float rel = 120.f)
    {
        set (b, "dyn", 1); set (b, "thresh", th); set (b, "range", rng); set (b, "ratio", ratio);
        set (b, "attack", atk); set (b, "release", rel);
    };
    auto pultec = [&] (int b, int lf, float lb, float la, int hf, float bw, float hb, int haf, float ha)
    {
        set (b, "plf", (float) lf); set (b, "plb", lb); set (b, "pla", la); set (b, "phf", (float) hf);
        set (b, "phbw", bw); set (b, "phb", hb); set (b, "phaf", (float) haf); set (b, "pha", ha);
    };
    const int V = vintageBand;
    switch (index)
    {
        case 1: {
            int b = addBand (Shape::LowCut, 30, 0, 0.7071f);   set (b, "slope", 3);
            b = addBand (Shape::Bell, 280, -3, 1.4f);           dyn (b, -34, -5, 3);
            addBand (Shape::HighShelf, 11000, 1.5f, 0.7f);
            pultec (V, 2, 4, 3, 5, 7, 2.5f, 2, 0);
            break; }
        case 2: {
            pultec (V, 2, 7, 5, 2, 4, 2, 2, 0);
            dyn (V, -22, -7, 4, 4, 90); set (V, "dyntarget", 0);
            addBand (Shape::Bell, 420, -2.5f, 1.2f);
            int b = addBand (Shape::LowCut, 22, 0, 0.7071f);    set (b, "slope", 4);
            break; }
        case 3: {
            int b = addBand (Shape::LowCut, 85, 0, 0.7071f);    set (b, "slope", 2);
            b = addBand (Shape::Bell, 320, -2, 1.1f);           dyn (b, -36, -4, 2.5f);
            b = addBand (Shape::Bell, 6800, 0, 3.2f);           dyn (b, -46, -9, 6, 1, 60);
            addBand (Shape::HighShelf, 12000, 3, 0.7f);
            break; }
        case 4: {
            pultec (V, 1, 3, 2, 5, 8, 3, 2, 1);
            int b = addBand (Shape::Bell, 2800, -1.5f, 0.9f);   dyn (b, -40, -3, 2);
            addBand (Shape::Tilt, 1000, 0.8f, 0.5f);
            break; }
        default: break;
    }
}

void LumenEQProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}

void LumenEQProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* LumenEQProcessor::createEditor() { return new LumenEQEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LumenEQProcessor(); }
