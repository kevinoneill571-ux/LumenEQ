#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

struct UIState
{
    int selected = -1;   // selected slot on the graphic page (band index or lumen::vintageBand)
    int dbRange  = 12;   // ±dB shown on the EQ scale
    int analyzer = 2;    // 0 off, 1 pre, 2 pre+post
    int page     = 0;    // 0 vintage unit (default), 1 graphic EQ
};

class LumenLookAndFeel;
class EQDisplay;
class BandPanel;
class VintagePage;

class LumenEQEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit LumenEQEditor (LumenEQProcessor&);
    ~LumenEQEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void setPage (int page);
    void layoutPanel();
    void navigate (int dir);
    bool dynamicsEnabled() const;

    LumenEQProcessor& proc;
    UIState ui;
    std::unique_ptr<LumenLookAndFeel> laf;   // declared first: outlives every component below
    std::unique_ptr<VintagePage> vintage;
    std::unique_ptr<EQDisplay> display;
    std::unique_ptr<BandPanel> panel;

    juce::OwnedArray<juce::TextButton> pageButtons, charButtons, anButtons, rangeButtons;
    std::unique_ptr<juce::Button> fortifyTop;   // graphic page only; the vintage page has its own on the faceplate
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> fortifyTopAtt;
    juce::ToggleButton dynToggle { "DYNAMICS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dynAtt;
    juce::ComboBox presetBox;
    juce::Slider outSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outAtt;

    int lastPanelKey = -2;
    float meterLvl = -100.f, meterPeak = -100.f;
    double lastTime = 0;
    juce::Rectangle<int> meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LumenEQEditor)
};
