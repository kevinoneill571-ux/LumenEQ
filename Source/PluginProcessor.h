#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cstring>
#include "DSP.h"

// Lock-free-ish ring of mono samples for the analyzer (display only; tearing is harmless).
struct ScopeFifo
{
    static constexpr int size = 8192;
    std::array<float, size> data {};
    std::atomic<int> write { 0 };

    void push (const float* x, int n) noexcept
    {
        int i = write.load (std::memory_order_relaxed);
        for (int k = 0; k < n; ++k) { data[(size_t) i] = x[k]; i = (i + 1) & (size - 1); }
        write.store (i, std::memory_order_release);
    }
    void latest (float* out, int n) const noexcept
    {
        const int i = write.load (std::memory_order_acquire);
        for (int k = 0; k < n; ++k) out[k] = data[(size_t) ((i - n + k + size) & (size - 1))];
    }
};

class LumenEQProcessor : public juce::AudioProcessor
{
public:
    LumenEQProcessor();
    ~LumenEQProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Lumen EQ"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- shared with the editor ----
    static juce::String pid (int band, const char* name)
    {
        return band == lumen::vintageBand ? "v_" + juce::String (name) : "b" + juce::String (band + 1) + "_" + name;
    }
    lumen::BandSettings readBand (int band) const;
    void setParam (const juce::String& id, float plainValue);
    int  addBand (lumen::Shape shape, float freq, float gain, float q);
    void removeBand (int band);
    void clearBands();
    void resetVintage();
    void loadFactoryPreset (int index);
    static juce::StringArray factoryPresetNames();

    juce::AudioProcessorValueTreeState apvts;
    ScopeFifo preFifo, postFifo;
    std::array<std::atomic<float>, lumen::numSlots> dynGainDb {}, detLevelDb {};
    std::atomic<float> outputPeakDb { -100.f };
    double getCurrentSampleRate() const { return sampleRate; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct BandParams
    {
        std::atomic<float> *used, *on, *type, *freq, *gain, *q, *slope, *placement,
                           *dynOn, *thresh, *ratio, *range, *attack, *release, *knee, *dynMode, *dynTarget,
                           *pLF, *pLB, *pLA, *pHF, *pHBW, *pHB, *pHAF, *pHA, *pHC, *amp;
    };
    std::array<BandParams, lumen::numSlots> bp {};
    std::atomic<float> *outGain = nullptr, *character = nullptr, *dynEnable = nullptr;
    bool dynAllowed = false;
    std::atomic<float>* fortify = nullptr;

    // Fortify: console-style input stage (HF emphasis + level-dependent 2nd/3rd harmonics, 2x oversampled)
    juce::dsp::Oversampling<float> fortifyOS { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true };
    juce::AudioBuffer<float> fortifyBuf;
    lumen::Coeffs fortifyEq[2];
    double fortifyZ[2][lumen::maxStages][2] {};
    float dcX[2] {}, dcY[2] {};
    float dcR = 0.999f;
    juce::SmoothedValue<float> fortifyMix;
    void processFortify (juce::AudioBuffer<float>& buffer, int numCh, int n);

    struct BandState
    {
        lumen::Coeffs c[lumen::maxStages];
        int nStages = 0;
        double z[2][lumen::maxStages][2] {};
        lumen::Coeffs det;
        double detZ[2] {}, detPow = 0, env = 0;
        lumen::BandSettings last;
        bool valid = false;

        // EQP-1A shape: circuit simulation per channel, oversampled, plus IN/OUT crossfade
        eqp::CircuitSim sim[2];
        eqp::AmpModel amp[2];
        double ampMix = 0, engaged = 0;
        std::unique_ptr<juce::dsp::Oversampling<float>> os[2];
        double pultecDyn = 0, knobs[5] {}, mix = 0;
        bool knobsValid = false;

        void reset()
        {
            std::memset (z, 0, sizeof (z)); detZ[0] = detZ[1] = 0; detPow = 0; env = 0; valid = false;
            for (int c = 0; c < 2; ++c) { sim[c].reset(); amp[c].reset(); if (os[c] != nullptr) os[c]->reset(); }
            pultecDyn = 0; knobsValid = false; mix = 0; ampMix = 0; engaged = 0;
        }
    };
    std::array<BandState, lumen::numSlots> state;

    double sampleRate = 48000.0;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outSmooth;
    std::vector<float> monoTmp;

    void processBand (int b, const lumen::BandSettings& s, juce::AudioBuffer<float>& buf, int numSamples, int numCh);
    void processPultec (BandState& st, const lumen::BandSettings& s, float* const* chans, const int* chIdx, int nc, int start, int len);
    int  pultecOSFactor = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LumenEQProcessor)
};
