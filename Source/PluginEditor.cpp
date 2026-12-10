#include "PluginEditor.h"
#include <optional>

using namespace lumen;
using juce::Colour; using juce::Point; using juce::Rectangle; using juce::Path; using juce::Graphics;

namespace
{
namespace col
{
    const Colour bg { 0xff0d1014 }, panel { 0xff161a20 }, line { 0xff2a313b }, text { 0xffc9d2dc },
                 dim { 0xff6f7b88 }, accent { 0xff4fc3ff }, amber { 0xfff0b44c }, cream { 0xffe7dcc4 },
                 silk { 0xfff4f2ec }, ink { 0xff22262a }, steelTop { 0xffe3e6e9 }, steelBottom { 0xffb4b9be };
}
const Colour bandColours[] = { Colour (0xffff6b6b), Colour (0xffffa94d), Colour (0xffffd43b), Colour (0xff94d82d),
                               Colour (0xff38d9a9), Colour (0xff3bc9db), Colour (0xff4dabf7), Colour (0xff748ffc),
                               Colour (0xff9775fa), Colour (0xffda77f2), Colour (0xfff783ac), Colour (0xffced4da) };
Colour bandColour (int b) { return b == vintageBand ? Colour (0xffc9ced3) : bandColours[b % 12]; }
juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font silkFont (float h, bool bold = true)
{
    auto f = font (h, bold);
    f.setExtraKerningFactor (0.12f);
    return f;
}

constexpr double FMIN = 10.0, FMAX = 30000.0;

juce::String fmtHz (double v)
{
    return v >= 1000.0 ? juce::String (v / 1000.0, v >= 10000.0 ? 1 : 2) + " kHz" : juce::String (v, v < 100.0 ? 1 : 0) + " Hz";
}
juce::String fmtDb (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; }

template <size_t N>
int nearestIndex (const float (&arr)[N], double f)
{
    int best = 0;
    for (int i = 1; i < (int) N; ++i)
        if (std::abs (std::log (arr[i] / f)) < std::abs (std::log (arr[best] / f))) best = i;
    return best;
}

bool vintageNonFlat (const BandSettings& s) { return s.pLB > 0.01f || s.pLA > 0.01f || s.pHB > 0.01f || s.pHA > 0.01f || hiCutActive (s.pHC); }

// Brushed stainless-steel faceplate texture (generated once per size).
juce::Image makeBrushedSteel (int w, int h, Colour top, Colour bottom, int seed)
{
    juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    {
        Graphics g (img);
        g.setGradientFill (juce::ColourGradient (top, 0, 0, bottom, 0, (float) h, false));
        g.fillAll();
        juce::Random r (seed);
        for (int y = 0; y < h; ++y)                       // per-row grain
        {
            g.setColour ((r.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (r.nextFloat() * 0.045f));
            g.drawHorizontalLine (y, 0.f, (float) w);
        }
        for (int i = 0; i < w * h / 60; ++i)              // short brushing streaks
        {
            const float x0 = r.nextFloat() * w, len = 20.f + r.nextFloat() * 160.f;
            g.setColour ((r.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.03f + r.nextFloat() * 0.05f));
            g.drawHorizontalLine (r.nextInt (h), x0, x0 + len);
        }
        // soft reflective sheen across the plate
        juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.0f), 0, 0, juce::Colours::white.withAlpha (0.0f), (float) w, (float) h, false);
        sheen.addColour (0.35, juce::Colours::white.withAlpha (0.22f));
        sheen.addColour (0.55, juce::Colours::white.withAlpha (0.0f));
        sheen.addColour (0.78, juce::Colours::white.withAlpha (0.12f));
        g.setGradientFill (sheen);
        g.fillAll();
    }
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
    juce::Random r (seed + 1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (r.nextInt (4) == 0)
            {
                const auto c = bd.getPixelColour (x, y);
                const float d = (r.nextFloat() - 0.5f) * 0.06f;
                bd.setPixelColour (x, y, d > 0 ? c.brighter (d) : c.darker (-d));
            }
    return img;
}

// Illuminated push button: dark when off, bright orange glow when on.
class FortifyButton : public juce::Button
{
public:
    FortifyButton() : juce::Button ("FORTIFY")
    {
        setClickingTogglesState (true);
        setTooltip ("Fortify: console-style analog character (HF lift + harmonic saturation)");
    }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        const auto r = getLocalBounds().toFloat().reduced (3.f);
        if (on)
        {
            for (int i = 3; i >= 1; --i)   // glow
            {
                g.setColour (Colour (0xffff7a00).withAlpha (0.12f * (float) (4 - i)));
                g.fillRoundedRectangle (r.expanded ((float) i), 5.f + i);
            }
            g.setGradientFill (juce::ColourGradient (Colour (0xffffb347), r.getX(), r.getY(), Colour (0xffff6a00), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 4.f);
            g.setColour (Colour (0x66ffffff)); g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 3, r.getRight() - 3);
            g.setColour (Colour (0xffffd29a)); g.drawRoundedRectangle (r, 4.f, 1.f);
            g.setColour (Colour (0xff2b1300));
        }
        else
        {
            g.setGradientFill (juce::ColourGradient (Colour (over ? 0xff323943 : 0xff2a3038), r.getX(), r.getY(), Colour (0xff1b1f25), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 4.f);
            g.setColour (Colour (0xff434b56)); g.drawRoundedRectangle (r, 4.f, 1.f);
            g.setColour (Colour (over ? 0xffc0c8d2 : 0xff8893a0));
        }
        if (down) g.setOpacity (0.8f);
        g.setFont (font (juce::jmin (11.f, r.getHeight() * 0.48f), true));
        g.drawText ("FORTIFY", r, juce::Justification::centred);
    }
};
} // namespace

// =====================================================================================
class LumenLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LumenLookAndFeel()
    {
        using namespace juce;
        setColour (ComboBox::backgroundColourId, Colour (0xff1f252e));
        setColour (ComboBox::outlineColourId, col::line);
        setColour (ComboBox::textColourId, col::text);
        setColour (ComboBox::arrowColourId, col::dim);
        setColour (PopupMenu::backgroundColourId, Colour (0xff1a1f26));
        setColour (PopupMenu::highlightedBackgroundColourId, Colour (0xff2a3440));
        setColour (PopupMenu::textColourId, col::text);
        setColour (Slider::textBoxTextColourId, Colour (0xffe8eef5));
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::trackColourId, Colour (0xff26303c));
        setColour (Slider::backgroundColourId, Colour (0xff1f252e));
        setColour (TextButton::buttonColourId, Colour (0xff1a1f26));
        setColour (TextButton::buttonOnColourId, Colour (0xff2a3440));
        setColour (TextButton::textColourOffId, col::dim);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (ToggleButton::tickColourId, col::amber);
        setColour (Label::textColourId, col::text);
        setColour (BubbleComponent::backgroundColourId, Colour (0xee111111));
        setColour (BubbleComponent::outlineColourId, Colour (0xff444444));
        setColour (TooltipWindow::textColourId, Colours::white);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override             { return font (11.f); }
    juce::Font getPopupMenuFont() override                            { return font (12.f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override    { return font (11.f); }
    juce::Font getSliderPopupFont (juce::Slider&) override            { return font (12.f); }
    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (font (11.f));
        return l;
    }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const auto c = b.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        auto pt = [&] (float a, float rad) { return c + Point<float> (rad * std::sin (a), -rad * std::cos (a)); };
        const juce::PathStrokeType stroke (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        if ((bool) s.getProperties()["rack"])
        {
            // Bakelite chicken-head knob on a round skirt
            const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 2.f, rb = r * 0.64f;
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillEllipse (c.x - rb + 2, c.y - rb + 4, rb * 2, rb * 2);
            g.setGradientFill (juce::ColourGradient (Colour (0xff3a3a3a), c.x - rb * 0.4f, c.y - rb * 0.6f,
                                                     Colour (0xff050505), c.x + rb, c.y + rb, true));
            g.fillEllipse (c.x - rb, c.y - rb, rb * 2, rb * 2);
            Path head;
            head.startNewSubPath (c.x - 0.27f * r, c.y + 0.52f * r);
            head.lineTo (c.x - 0.10f * r, c.y - 0.95f * r);
            head.quadraticTo (c.x, c.y - 1.04f * r, c.x + 0.10f * r, c.y - 0.95f * r);
            head.lineTo (c.x + 0.27f * r, c.y + 0.52f * r);
            head.quadraticTo (c.x, c.y + 0.74f * r, c.x - 0.27f * r, c.y + 0.52f * r);
            head.closeSubPath();
            const auto rot = juce::AffineTransform::rotation (ang, c.x, c.y);
            auto shadow = head; shadow.applyTransform (rot.translated (2.f, 3.f));
            g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillPath (shadow);
            head.applyTransform (rot);
            g.setGradientFill (juce::ColourGradient (Colour (0xff4a4a4a), c.x - r * 0.3f, c.y - r * 0.5f,
                                                     Colour (0xff0a0a0a), c.x + r * 0.5f, c.y + r * 0.6f, true));
            g.fillPath (head);
            g.setColour (Colour (0x40ffffff)); g.strokePath (head, juce::PathStrokeType (0.8f));
            Path idx; idx.startNewSubPath (pt (ang, r * 0.30f)); idx.lineTo (pt (ang, r * 0.90f));
            g.setColour (col::silk); g.strokePath (idx, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return;
        }

        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 4.f;
        if ((bool) s.getProperties()["vintage"])
        {
            g.setColour (Colour (0xff3a2f25));
            const int nt = s.getInterval() >= 1.0 ? juce::jmax (1, (int) std::round (s.getMaximum() - s.getMinimum())) : 10;
            for (int i = 0; i <= nt; ++i)
            {
                const float t = a0 + (float) i / (float) nt * (a1 - a0);
                g.drawLine (juce::Line<float> (pt (t, r + 1), pt (t, r + 4)), 1.f);
            }
            const float kr = r - 3;
            g.setGradientFill (juce::ColourGradient (Colour (0xff4a4440), c.x - 4, c.y - 5, Colour (0xff111111), c.x + kr, c.y + kr, true));
            g.fillEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2);
            Path p; p.startNewSubPath (pt (ang, 3)); p.lineTo (pt (ang, kr - 1));
            g.setColour (Colour (0xfff2ead8));
            g.strokePath (p, stroke);
            return;
        }

        Path track; track.addCentredArc (c.x, c.y, r, r, 0, a0, a1, true);
        g.setColour (col::line);
        g.strokePath (track, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float from = (bool) s.getProperties()["bipolar"] ? (a0 + a1) * 0.5f : a0;
        if (std::abs (ang - from) > 0.001f)
        {
            Path v; v.addCentredArc (c.x, c.y, r, r, 0, juce::jmin (from, ang), juce::jmax (from, ang), true);
            g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
            g.strokePath (v, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const float kr = r - 6;
        g.setGradientFill (juce::ColourGradient (Colour (0xff39424e), c.x, c.y - kr, Colour (0xff1b2027), c.x, c.y + kr, false));
        g.fillEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2);
        Path p; p.startNewSubPath (pt (ang, kr - 8)); p.lineTo (pt (ang, kr - 1));
        g.setColour (juce::Colours::white);
        g.strokePath (p, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawToggleButton (Graphics& g, juce::ToggleButton& b, bool, bool) override
    {
        const bool on = b.getToggleState();
        const auto area = b.getLocalBounds().toFloat();
        const auto onC = b.findColour (juce::ToggleButton::tickColourId);
        const Rectangle<float> pill (area.getX() + 1, area.getCentreY() - 7, 26, 14);
        g.setColour (on ? onC.withAlpha (0.35f) : col::line);
        g.fillRoundedRectangle (pill, 7);
        g.setColour (on ? onC : Colour (0xff8893a0));
        g.fillEllipse (on ? pill.getRight() - 12 : pill.getX() + 2, pill.getY() + 2, 10, 10);
        g.setColour (on ? onC : col::dim);
        g.setFont (font (10.f, true));
        g.drawText (b.getButtonText(), area.withLeft (pill.getRight() + 6), juce::Justification::centredLeft);
    }
};

// =====================================================================================
//  Modern knob (graphic page panel)
// =====================================================================================
struct Knob : juce::Component
{
    Knob (LumenEQProcessor& p, const juce::String& paramId, const juce::String& name, Colour c,
          bool vintage = false, bool bipolar = false)
    {
        slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 76, 14);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setMouseDragSensitivity (180);
        slider.setColour (juce::Slider::rotarySliderFillColourId, c);
        slider.getProperties().set ("vintage", vintage);
        slider.getProperties().set ("bipolar", bipolar);
        label.setText (name.toUpperCase(), juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (font (10.f, vintage));
        label.setColour (juce::Label::textColourId, vintage ? Colour (0xff3a2f25) : col::dim);
        // Text box is created before this component gets the editor's LookAndFeel, so set its colours here
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxTextColourId, vintage ? Colour (0xff5b4a35) : Colour (0xffe8eef5));
        addAndMakeVisible (label);
        addAndMakeVisible (slider);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, paramId, slider);
        if (auto* prm = p.apvts.getParameter (paramId))
            slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    }
    void resized() override
    {
        label.setBounds (0, 0, getWidth(), 13);
        slider.setBounds (0, 13, getWidth(), getHeight() - 13);
    }
    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// =====================================================================================
//  Rack knob: chicken-head knob with silkscreened scale (vintage page)
// =====================================================================================
class RackKnob : public juce::Component
{
public:
    RackKnob (LumenEQProcessor& p, const juce::String& paramId, const juce::String& title,
              juce::StringArray scaleLabels, float radius, juce::Component* popupParent,
              std::vector<float> labelPositions = {})
        : titleText (title), labels (std::move (scaleLabels)), labelPos (std::move (labelPositions)), r (radius)
    {
        slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setMouseDragSensitivity (220);
        slider.getProperties().set ("rack", true);
        slider.setPopupDisplayEnabled (true, true, popupParent);
        addAndMakeVisible (slider);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, paramId, slider);
        if (auto* prm = p.apvts.getParameter (paramId))
            slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
        steps = slider.getInterval() >= 1.0 ? (int) std::round (slider.getMaximum() - slider.getMinimum()) + 1 : 0;
    }

    float labelRadius() const { return r + 16.f; }
    float centreY() const     { return r + 40.f; }
    int   widthFor() const    { return (int) (2 * (labelRadius() + 24)); }
    int   heightFor() const   { return (int) (centreY() + labelRadius() * 0.72f + 16); }
    void  placeAt (Point<int> centre) { setBounds (centre.x - widthFor() / 2, centre.y - (int) centreY(), widthFor(), heightFor()); }

    void resized() override
    {
        const auto c = Point<float> (getWidth() * 0.5f, centreY());
        const float s = 2 * r + 4;
        slider.setBounds (Rectangle<float> (s, s).withCentre (c).toNearestInt());
    }

    void paint (Graphics& g) override
    {
        const auto c = Point<float> (getWidth() * 0.5f, centreY());
        const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
        g.setFont (silkFont (11.f));
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.drawText (titleText, 0, 1, getWidth(), 14, juce::Justification::centred);
        g.setColour (col::ink);
        g.drawText (titleText, 0, 0, getWidth(), 14, juce::Justification::centred);
        const int nt = steps > 0 ? steps : 11;
        for (int i = 0; i < nt; ++i)
        {
            const float t = a0 + (float) i / (float) (nt - 1) * (a1 - a0);
            const auto d = Point<float> (std::sin (t), -std::cos (t));
            g.drawLine (juce::Line<float> (c + d * (r + 3.f), c + d * (r + (i % 5 == 0 || steps > 0 ? 9.f : 6.f))), 1.2f);
        }
        g.setFont (silkFont (labels.size() > 2 && labels[0].length() > 3 ? 8.5f : 10.f, false));
        for (int j = 0; j < labels.size(); ++j)
        {
            const float frac = (size_t) j < labelPos.size() ? labelPos[(size_t) j]
                             : labels.size() == 1 ? 0.f : (float) j / (float) (labels.size() - 1);
            const float t = a0 + frac * (a1 - a0);
            const auto p = c + Point<float> (std::sin (t), -std::cos (t)) * (labelRadius() + 5.f);
            g.drawText (labels[j], Rectangle<float> (44, 12).withCentre (p), juce::Justification::centred);
        }
    }

    juce::Slider slider;

private:
    juce::String titleText;
    juce::StringArray labels;
    std::vector<float> labelPos;
    float r;
    int steps = 0;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// Bat-handle toggle switch
class BatSwitch : public juce::Button
{
public:
    BatSwitch() : juce::Button ("switch") { setClickingTogglesState (true); }
    void paintButton (Graphics& g, bool, bool) override
    {
        const auto b = getLocalBounds().toFloat();
        const auto c = b.getCentre();
        const bool on = getToggleState();
        // hex nut + washer
        g.setGradientFill (juce::ColourGradient (Colour (0xffe8e8e8), c.x - 10, c.y - 10, Colour (0xff6b6b6b), c.x + 10, c.y + 10, false));
        g.fillEllipse (c.x - 13, c.y - 13, 26, 26);
        Path hex; hex.addPolygon (c, 6, 10.f, 0.f);
        g.setGradientFill (juce::ColourGradient (Colour (0xfff5f5f5), c.x - 8, c.y - 8, Colour (0xff808080), c.x + 8, c.y + 8, false));
        g.fillPath (hex);
        g.setColour (Colour (0x80000000)); g.strokePath (hex, juce::PathStrokeType (0.8f));
        // lever
        const float tipY = on ? b.getY() + 6 : b.getBottom() - 6;
        Path lever;
        lever.startNewSubPath (c.x - 3, c.y); lever.lineTo (c.x - 2.2f, tipY); lever.lineTo (c.x + 2.2f, tipY); lever.lineTo (c.x + 3, c.y);
        lever.closeSubPath();
        g.setColour (Colour (0x55000000)); g.fillPath (lever, juce::AffineTransform::translation (2, 2));
        g.setGradientFill (juce::ColourGradient (Colour (0xfffafafa), c.x - 3, 0, Colour (0xff8a8a8a), c.x + 3, 0, false));
        g.fillPath (lever);
        g.fillEllipse (c.x - 5, tipY - 5, 10, 10);
        g.setColour (Colour (0x60000000)); g.drawEllipse (c.x - 5, tipY - 5, 10, 10, 0.8f);
    }
};

// =====================================================================================
//  Vintage page: rack-mounted passive program EQ + (optional) dynamics module
// =====================================================================================
class VintagePage : public juce::Component
{
public:
    explicit VintagePage (LumenEQProcessor& p) : proc (p)
    {
        auto mk = [this] (const char* n, const char* title, juce::StringArray labels, float r)
        {
            auto k = std::make_unique<RackKnob> (proc, LumenEQProcessor::pid (vintageBand, n), title, labels, r, this);
            addAndMakeVisible (*k);
            return k;
        };
        const juce::StringArray zeroTen { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10" };
        lowBoost  = mk ("plb", "BOOST", zeroTen, 34);
        lowAtten  = mk ("pla", "ATTEN", zeroTen, 34);
        highBoost = mk ("phb", "BOOST", zeroTen, 34);
        highAtten = mk ("pha", "ATTEN", zeroTen, 34);
        lowFreq   = mk ("plf", "Hz", { "20", "30", "60", "100", "200", "400", "800" }, 28);
        bandwidth = mk ("phbw", "BANDWIDTH", { "SHARP", "BROAD" }, 28);
        highFreq  = mk ("phf", "kHz", { "3", "4", "5", "8", "10", "12", "16" }, 28);
        attenSel  = mk ("phaf", "ATTEN SEL", { "5", "10", "20" }, 28);
        hiCut = std::make_unique<RackKnob> (proc, LumenEQProcessor::pid (vintageBand, "phc"), "kHz",
                                            juce::StringArray { "3", "5", "8", "12", "20", "OFF" }, 34.f, this,
                                            std::vector<float> { hiCutToPos (3000), hiCutToPos (5000), hiCutToPos (8000),
                                                                 hiCutToPos (12000), hiCutToPos (20000), 1.f });
        addAndMakeVisible (*hiCut);
        // Overall output level after the EQ and amp, so a big boost can be brought back down (or pushed up).
        // Same "out" parameter as the header's OUT bar, so the two always agree.
        output = std::make_unique<RackKnob> (proc, "out", "OUTPUT", juce::StringArray { "-24", "0", "+24" }, 22.f, this);
        output->slider.setTooltip ("Output gain (-24 to +24 dB)");
        addAndMakeVisible (*output);

        target  = mk ("dyntarget", "TARGET", { "LOW", "HIGH" }, 22);
        thresh  = mk ("thresh", "THRESHOLD", { "-80", "-60", "-40", "-20", "0" }, 22);
        ratio   = mk ("ratio", "RATIO", { "1", "20" }, 22);
        range   = mk ("range", "RANGE", { "-30", "-15", "0", "+15", "+30" }, 22);
        attack  = mk ("attack", "ATTACK", { "0.1", "200" }, 22);
        release = mk ("release", "RELEASE", { "5", "2k" }, 22);

        addAndMakeVisible (inSwitch);
        addAndMakeVisible (ampSwitch);
        addAndMakeVisible (dynSwitch);
        inSwitch.setTooltip ("EQ in/out");
        ampSwitch.setTooltip ("Tube make-up amplifier in/out (12AX7 / 12AU7 push-pull, transformers)");
        addAndMakeVisible (fortifyButton);
        fortifyAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "fortify", fortifyButton);
        inAtt  = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, LumenEQProcessor::pid (vintageBand, "on"), inSwitch);
        ampAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, LumenEQProcessor::pid (vintageBand, "amp"), ampSwitch);
        dynAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, LumenEQProcessor::pid (vintageBand, "dyn"), dynSwitch);
        setDynamicsVisible (false);
    }

    void setDynamicsVisible (bool v)
    {
        if (v == showDyn && dynKnobsInitialised) return;
        showDyn = v; dynKnobsInitialised = true;
        for (auto* k : { target.get(), thresh.get(), ratio.get(), range.get(), attack.get(), release.get() }) k->setVisible (v);
        dynSwitch.setVisible (v);
        resized();
        repaint();
    }

    void tick()
    {
        const float target = proc.dynGainDb[(size_t) vintageBand].load();
        needle += (target - needle) * 0.25f;
        repaint();
    }

    void resized() override
    {
        const int W = getWidth(), H = getHeight();
        if (W < 200 || H < 200) return;
        const int unitW = W - 40, mainH = 340, dynH = 200, gap = 20;
        const int top = showDyn ? (H - (mainH + gap + dynH)) / 2 : (H - mainH) / 2;
        mainR = { 20, top, unitW, mainH };
        dynR  = { 20, top + mainH + gap, unitW, dynH };
        if (mainImg.getWidth() != unitW)
        {
            mainImg = makeBrushedSteel (unitW, mainH, col::steelTop, col::steelBottom, 7);
            dynImg  = makeBrushedSteel (unitW, dynH, col::steelTop.darker (0.06f), col::steelBottom.darker (0.06f), 11);
        }
        const auto face = mainR.reduced (ear, 0);
        const int leftW = 210;
        auto colX = [&] (int i) { return face.getX() + leftW + (int) ((face.getWidth() - leftW) * (i + 0.5f) / 5.f); };
        lowBoost->placeAt ({ colX (0), mainR.getY() + 120 });
        lowAtten->placeAt ({ colX (1), mainR.getY() + 120 });
        highBoost->placeAt ({ colX (2), mainR.getY() + 120 });
        highAtten->placeAt ({ colX (3), mainR.getY() + 120 });
        const int divX = (colX (1) + colX (2)) / 2;
        // frequency selectors centred under their sections; bandwidth in the middle below Fortify
        lowFreq->placeAt ({ (colX (0) + colX (1)) / 2, mainR.getY() + 262 });
        bandwidth->placeAt ({ divX, mainR.getY() + 262 });
        highFreq->placeAt ({ (colX (2) + colX (3)) / 2, mainR.getY() + 262 });
        hiCut->placeAt ({ colX (4), mainR.getY() + 120 });
        attenSel->placeAt ({ colX (4), mainR.getY() + 262 });
        output->placeAt ({ face.getX() + 105, mainR.getY() + 146 });
        lampPos = { face.getX() + 52, mainR.getY() + 236 };
        fortifyButton.setBounds (Rectangle<int> (76, 28).withCentre ({ divX, mainR.getY() + 174 }));
        inSwitch.setBounds (face.getX() + 116 - 18, mainR.getY() + 236 - 30, 36, 60);
        ampSwitch.setBounds (face.getX() + 172 - 18, mainR.getY() + 236 - 30, 36, 60);

        const auto face2 = dynR.reduced (ear, 0);
        vuRect = { face2.getRight() - 210, dynR.getY() + 38, 180, 124 };
        const int kx0 = face2.getX() + leftW, kw = (vuRect.getX() - 20 - kx0) / 6;
        int i = 0;
        for (auto* k : { target.get(), thresh.get(), ratio.get(), range.get(), attack.get(), release.get() })
            k->placeAt ({ kx0 + kw * i++ + kw / 2, dynR.getY() + 106 });
        dynLampPos = { face2.getX() + 70, dynR.getY() + 136 };
        dynSwitch.setBounds (face2.getX() + 140 - 18, dynR.getY() + 136 - 30, 36, 60);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff1d2024));
        // rack rails
        for (int x : { 0, getWidth() - 20 })
        {
            g.setGradientFill (juce::ColourGradient (Colour (0xff34373c), (float) x, 0, Colour (0xff1d1f22), (float) x + 20, 0, false));
            g.fillRect (x, 0, 20, getHeight());
            g.setColour (Colour (0xff0b0c0d));
            for (int y = 8; y < getHeight(); y += 22) g.fillRoundedRectangle ((float) x + 6, (float) y, 8, 8, 1.5f);
        }
        drawUnit (g, mainR, mainImg);
        drawMainSilkscreen (g);
        if (showDyn)
        {
            drawUnit (g, dynR, dynImg);
            drawDynSilkscreen (g);
        }
    }

private:
    static constexpr int ear = 38;
    LumenEQProcessor& proc;
    std::unique_ptr<RackKnob> lowBoost, lowAtten, highBoost, highAtten, lowFreq, bandwidth, highFreq, attenSel, hiCut, output;
    std::unique_ptr<RackKnob> target, thresh, ratio, range, attack, release;
    BatSwitch inSwitch, ampSwitch, dynSwitch;
    FortifyButton fortifyButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> inAtt, ampAtt, dynAtt, fortifyAtt;
    Rectangle<int> mainR, dynR, vuRect;
    Point<int> lampPos, dynLampPos;
    juce::Image mainImg, dynImg;
    bool showDyn = false, dynKnobsInitialised = false;
    float needle = 0.f;

    void drawUnit (Graphics& g, Rectangle<int> r, const juce::Image& img)
    {
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (r.toFloat().translated (0, 6).expanded (2), 4);
        g.setOpacity (1.f);   // drawImage composites at the context's current opacity
        g.drawImageAt (img, r.getX(), r.getY());
        const auto rf = r.toFloat();
        g.setColour (Colour (0x55ffffff)); g.drawHorizontalLine (r.getY(), rf.getX(), rf.getRight());
        g.setColour (Colour (0x66000000)); g.drawHorizontalLine (r.getBottom() - 1, rf.getX(), rf.getRight());
        // ear bends + mounting slots with screws
        for (int ex : { r.getX(), r.getRight() - ear })
        {
            g.setColour (Colour (0x33000000));
            g.drawVerticalLine (ex == r.getX() ? ex + ear : ex, rf.getY(), rf.getBottom());
            const float cx = ex + ear * 0.5f;
            for (float cy : { rf.getY() + 34.f, rf.getBottom() - 34.f })
            {
                g.setColour (Colour (0xff16181a));
                g.fillRoundedRectangle (cx - 8, cy - 15, 16, 30, 8);
                g.setGradientFill (juce::ColourGradient (Colour (0xffe0e0e0), cx - 5, cy - 5, Colour (0xff707070), cx + 5, cy + 5, false));
                g.fillEllipse (cx - 6.5f, cy - 6.5f, 13, 13);
                g.setColour (Colour (0xff3a3a3a));
                g.drawLine (cx - 4, cy - 1.5f, cx + 4, cy + 1.5f, 1.6f);
            }
        }
    }

    void drawLamp (Graphics& g, Point<int> p, Colour lit, bool on)
    {
        const float cx = (float) p.x, cy = (float) p.y;
        if (on)
        {
            g.setGradientFill (juce::ColourGradient (lit.withAlpha (0.45f), cx, cy, lit.withAlpha (0.f), cx + 30, cy, true));
            g.fillEllipse (cx - 30, cy - 30, 60, 60);
        }
        g.setGradientFill (juce::ColourGradient (Colour (0xfff0f0f0), cx - 12, cy - 12, Colour (0xff5a5a5a), cx + 12, cy + 12, false));
        g.fillEllipse (cx - 16, cy - 16, 32, 32);
        const Colour core = on ? lit : lit.darker (2.2f);
        g.setGradientFill (juce::ColourGradient (core.brighter (on ? 0.9f : 0.2f), cx - 4, cy - 5, core.darker (0.6f), cx + 10, cy + 10, true));
        g.fillEllipse (cx - 11, cy - 11, 22, 22);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.7f : 0.25f));
        g.fillEllipse (cx - 6, cy - 7, 6, 4);
    }

    void silk (Graphics& g, const juce::String& t, Rectangle<int> r, float size, bool bold = true,
               juce::Justification j = juce::Justification::centred)
    {
        g.setFont (silkFont (size, bold));
        g.setColour (juce::Colours::white.withAlpha (0.55f)); g.drawText (t, r.translated (0, 1), j);   // engraved highlight
        g.setColour (col::ink); g.drawText (t, r, j);
    }

    void drawMainSilkscreen (Graphics& g)
    {
        const auto face = mainR.reduced (ear, 0);
        const int x = face.getX(), y = mainR.getY();
        silk (g, "LUMEN", { x + 26, y + 22, 200, 30 }, 24.f, true, juce::Justification::centredLeft);
        silk (g, "PROGRAM EQUALIZER", { x + 28, y + 52, 200, 14 }, 10.f, true, juce::Justification::centredLeft);
        silk (g, juce::String::fromUTF8 ("VACUUM TUBE  \xc2\xb7  MODEL LV-1  \xc2\xb7  V") + JucePlugin_VersionString, { x + 28, y + 68, 260, 12 }, 8.5f, false, juce::Justification::centredLeft);
        silk (g, "PILOT", { lampPos.x - 30, lampPos.y + 22, 60, 12 }, 9.f);
        for (auto* b : { (juce::Component*) &inSwitch, (juce::Component*) &ampSwitch })
        {
            const auto sw = b->getBounds();
            silk (g, "IN", { sw.getX() - 10, sw.getY() - 16, sw.getWidth() + 20, 12 }, 10.f);
            silk (g, "OUT", { sw.getX() - 10, sw.getBottom() + 4, sw.getWidth() + 20, 12 }, 10.f);
            silk (g, b == &inSwitch ? "EQ" : "AMP", { sw.getX() - 14, sw.getBottom() + 20, sw.getWidth() + 28, 12 }, 9.f);
        }
        drawLamp (g, lampPos, Colour (0xffff3b2f), inSwitch.getToggleState());

        // section headings with silkscreened rules
        auto heading = [&] (const char* t, int x0, int x1)
        {
            silk (g, juce::String::fromUTF8 (t), { x0, y + 16, x1 - x0, 14 }, 11.f);
            g.setColour (col::ink.withAlpha (0.75f));
            const int ty = y + 23, tw = 150;
            const int mid = (x0 + x1) / 2;
            g.drawHorizontalLine (ty, (float) x0 + 10, (float) mid - tw / 2);
            g.drawHorizontalLine (ty, (float) mid + tw / 2, (float) x1 - 10);
            g.drawVerticalLine (x0 + 10, (float) ty, (float) ty + 8);
            g.drawVerticalLine (x1 - 10, (float) ty, (float) ty + 8);
        };
        const int c0 = lowBoost->getBounds().getX(), c1 = lowAtten->getBounds().getRight();
        const int c2 = highBoost->getBounds().getX(), c3 = highAtten->getBounds().getRight();
        heading ("LOW FREQUENCY", c0, c1);
        heading ("HIGH FREQUENCY", c2, c3);
        const int c4 = hiCut->getBounds().getX() - 6, c5 = hiCut->getBounds().getRight() + 6;
        heading ("HIGH CUT", c4, c5);
        g.setColour (col::ink.withAlpha (0.3f));
        g.drawVerticalLine ((c3 + c4) / 2, (float) y + 40, (float) mainR.getBottom() - 24);
        const int div = (c1 + c2) / 2;
        const auto fb = fortifyButton.getBounds();
        g.setColour (col::ink.withAlpha (0.3f));
        g.drawVerticalLine (div, (float) y + 40, (float) fb.getY() - 10);
        g.drawVerticalLine (div, (float) fb.getBottom() + 10, (float) bandwidth->getY() + 2);
        // recessed bezel around the illuminated button
        g.setColour (Colour (0x33000000)); g.fillRoundedRectangle (fb.toFloat().expanded (4), 7);
        g.setColour (Colour (0x88ffffff)); g.drawRoundedRectangle (fb.toFloat().expanded (4).translated (0, 1), 7, 1);
        g.drawVerticalLine (face.getX() + 210, (float) y + 24, (float) mainR.getBottom() - 24);
    }

    void drawDynSilkscreen (Graphics& g)
    {
        const auto face = dynR.reduced (ear, 0);
        const int x = face.getX(), y = dynR.getY();
        silk (g, "DYNAMIC", { x + 26, y + 20, 200, 24 }, 18.f, true, juce::Justification::centredLeft);
        silk (g, "PROGRAM CONTROL", { x + 28, y + 44, 200, 14 }, 10.f, true, juce::Justification::centredLeft);
        silk (g, "ACTIVE", { dynLampPos.x - 30, dynLampPos.y + 22, 60, 12 }, 9.f);
        const auto sw = dynSwitch.getBounds();
        silk (g, "IN", { sw.getX() - 10, sw.getY() - 16, sw.getWidth() + 20, 12 }, 10.f);
        silk (g, "OUT", { sw.getX() - 10, sw.getBottom() + 4, sw.getWidth() + 20, 12 }, 10.f);
        const auto s = proc.readBand (vintageBand);
        drawLamp (g, dynLampPos, Colour (0xffffb020), s.dynOn && s.on);
        g.setColour (col::ink.withAlpha (0.3f));
        g.drawVerticalLine (face.getX() + 210, (float) y + 20, (float) dynR.getBottom() - 20);
        drawVU (g);
    }

    // Analog gain-change meter: centre zero, ±15 dB
    void drawVU (Graphics& g)
    {
        const auto r = vuRect.toFloat();
        g.setColour (Colour (0xff111111)); g.fillRoundedRectangle (r.expanded (5), 6);
        g.setGradientFill (juce::ColourGradient (Colour (0xfff6ecd0), r.getCentreX(), r.getY(), Colour (0xffdcc99a), r.getCentreX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 3);
        const Point<float> pivot (r.getCentreX(), r.getBottom() + 34);
        const float rad = r.getHeight() + 6, span = 0.64f;
        g.setColour (Colour (0xff2a2015));
        g.setFont (font (9.f, true));
        for (int v = -15; v <= 15; v += 5)
        {
            const float a = (float) v / 15.f * span;
            const auto d = Point<float> (std::sin (a), -std::cos (a));
            g.drawLine (juce::Line<float> (pivot + d * (rad - 20), pivot + d * (rad - 12)), v == 0 ? 2.f : 1.2f);
            g.drawText (v > 0 ? "+" + juce::String (v) : juce::String (v), Rectangle<float> (28, 10).withCentre (pivot + d * (rad - 4)), juce::Justification::centred);
        }
        Path arcPath; arcPath.addCentredArc (pivot.x, pivot.y, rad - 20, rad - 20, 0, -span, span, true);
        g.strokePath (arcPath, juce::PathStrokeType (1.f));
        Path red; red.addCentredArc (pivot.x, pivot.y, rad - 17, rad - 17, 0, -span, -span * 0.33f, true);
        g.setColour (Colour (0xffc0392b)); g.strokePath (red, juce::PathStrokeType (3.f));
        g.setColour (Colour (0xff2a2015)); g.setFont (silkFont (9.f));
        g.drawText ("GAIN  dB", r.withTrimmedTop (r.getHeight() - 34).withHeight (12), juce::Justification::centred);
        g.saveState();
        g.reduceClipRegion (vuRect);
        const float a = juce::jlimit (-1.f, 1.f, needle / 15.f) * span;
        g.setColour (Colour (0xff1a1a1a));
        g.drawLine (juce::Line<float> (pivot, pivot + Point<float> (std::sin (a), -std::cos (a)) * (rad - 8)), 1.6f);
        g.restoreState();
        g.setGradientFill (juce::ColourGradient (Colour (0x00000000), r.getCentreX(), r.getY(), Colour (0x33000000), r.getCentreX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 3);
    }
};

// =====================================================================================
//  Graphic EQ display: grid, analyzer, band curves, draggable nodes, dynamic range handles
// =====================================================================================
class EQDisplay : public juce::Component
{
public:
    EQDisplay (LumenEQProcessor& p, UIState& u) : proc (p), ui (u)
    {
        preDisp.fill (-120.f); postDisp.fill (-120.f);
    }

    void tick (float dt)
    {
        const double sr = proc.getCurrentSampleRate();
        if (sr != fs)
        {
            fs = sr;
            for (int i = 0; i < NP; ++i)
            {
                freqs[(size_t) i] = FMIN * std::pow (FMAX / FMIN, (double) i / (NP - 1));
                const double w = 2.0 * juce::MathConstants<double>::pi * std::min (freqs[(size_t) i], fs * 0.4999) / fs;
                cw[(size_t) i] = std::cos (w); c2w[(size_t) i] = std::cos (2 * w);
            }
            numValid = 0;
            while (numValid < NP && freqs[(size_t) numValid] < fs * 0.4999) ++numValid;
        }
        dynEnabled = proc.apvts.getRawParameterValue ("dynenable")->load() > 0.5f;
        total.fill (0.f);
        for (int b = 0; b < numSlots; ++b)
        {
            bs[(size_t) b] = proc.readBand (b);
            const auto& s = bs[(size_t) b];
            if (! s.used) continue;
            env[(size_t) b] = proc.dynGainDb[(size_t) b].load();
            computeResp (b, env[(size_t) b], resp[(size_t) b]);
            if (dynActive (b))
            {
                computeResp (b, 0, stat[(size_t) b]);
                computeResp (b, s.range, ext[(size_t) b]);
            }
            if (s.on) for (int i = 0; i < NP; ++i) total[(size_t) i] += resp[(size_t) b][(size_t) i];
        }
        if (ui.analyzer > 0) computeSpectrum (proc.preFifo, preDisp, dt);
        if (ui.analyzer > 1) computeSpectrum (proc.postFifo, postDisp, dt);
        repaint();
    }

    void paint (Graphics& g) override
    {
        drawGrid (g);
        drawSpectrum (g);
        drawBands (g);
        drawNodes (g);
        drawTooltip (g);
        bool any = false;
        for (int b = 0; b < numSlots; ++b) any = any || visible (b);
        if (! any)
        {
            g.setColour (Colour (0xff55606c)); g.setFont (font (13.f));
            g.drawText ("Double-click anywhere to create a band", getLocalBounds().withTrimmedBottom (60), juce::Justification::centred);
        }
    }

    // ---------------------------------------------------------------- interaction
    void mouseMove (const juce::MouseEvent& e) override
    {
        hover = findHit (e.position);
        setMouseCursor (hover.band < 0 ? juce::MouseCursor::CrosshairCursor
                        : hover.k == 'R' ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::DraggingHandCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { if (! dragging) hover = {}; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto h = findHit (e.position);
        if (h.band < 0) { ui.selected = -1; return; }   // click on empty space deselects (Pro-style)
        const auto id = [&] (const char* n) { return LumenEQProcessor::pid (h.band, n); };
        if (e.mods.isAltDown()) { proc.setParam (id ("on"), bs[(size_t) h.band].on ? 0.f : 1.f); return; }
        ui.selected = h.band;
        dragging = true; drag = h; dragStart = e.position; dragOrig = h.pos;
        if (h.k == 'R') dragBaseDb = yg (rangeBase (h.band).y);
        gestureIds.clear();
        switch (h.k)
        {
            case 'L': gestureIds.add (id ("plf"));  gestureIds.add (id ("plb")); break;
            case 'H': gestureIds.add (id ("phf"));  gestureIds.add (id ("phb")); break;
            case 'R': gestureIds.add (id ("range")); break;
            default:  gestureIds.add (id ("freq")); gestureIds.add (id ("gain")); break;
        }
        for (auto& g : gestureIds) if (auto* p = proc.apvts.getParameter (g)) p->beginChangeGesture();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const float fine = e.mods.isShiftDown() ? 0.15f : 1.f;
        const float nx = dragOrig.x + (e.position.x - dragStart.x) * fine;
        const float ny = dragOrig.y + (e.position.y - dragStart.y) * fine;
        const double f = juce::jlimit (10.0, 30000.0, xf (nx)), gdb = juce::jlimit (-30.0, 30.0, yg (ny));
        const int b = drag.band;
        auto set = [&] (const char* n, double v) { proc.setParam (LumenEQProcessor::pid (b, n), (float) v); };
        switch (drag.k)
        {
            case 'R': set ("range", juce::jlimit (-30.0, 30.0, gdb - dragBaseDb)); break;
            case 'L': set ("plf", nearestIndex (pultecLF, f)); set ("plb", juce::jlimit (0.0, 10.0, gdb / 1.35)); break;
            case 'H': set ("phf", nearestIndex (pultecHF, f)); set ("phb", juce::jlimit (0.0, 10.0, gdb / 1.8)); break;
            default:  set ("freq", f); if (bs[(size_t) b].hasGain()) set ("gain", gdb); break;
        }
        hover = drag;
        hover.pos = e.position;
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging)
            for (auto& g : gestureIds) if (auto* p = proc.apvts.getParameter (g)) p->endChangeGesture();
        dragging = false;
        gestureIds.clear();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto h = findHit (e.position);
        if (h.band >= 0)
        {
            if (h.k == 'N' && bs[(size_t) h.band].hasGain()) proc.setParam (LumenEQProcessor::pid (h.band, "gain"), 0.f);
            return;
        }
        const double f = xf (e.position.x), gdb = juce::jlimit (-30.0, 30.0, yg (e.position.y));
        const Shape shape = f < 30 ? Shape::LowCut : f > 18000 ? Shape::HighCut : Shape::Bell;
        const int b = proc.addBand (shape, (float) f, shape == Shape::Bell ? (float) gdb : 0.f, 1.f);
        if (b >= 0) ui.selected = b;
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        auto h = findHit (e.position);
        if (h.band < 0) { if (ui.selected < 0) return; h.band = ui.selected; h.k = 'N'; }
        const float delta = w.deltaY != 0 ? w.deltaY : w.deltaX;   // shift+wheel arrives as deltaX on macOS
        if (delta == 0) return;
        const float dir = delta > 0 ? 1.f : -1.f;
        const auto& s = bs[(size_t) h.band];
        auto set = [&] (const char* n, double v) { proc.setParam (LumenEQProcessor::pid (h.band, n), (float) v); };
        if (e.mods.isShiftDown() && dynActive (h.band)) set ("range", juce::jlimit (-30.0, 30.0, s.range - dir * 0.5));
        else if (s.shape == Shape::Pultec)
        {
            if (h.k == 'H') set ("phbw", juce::jlimit (0.0, 10.0, s.pHBW + dir * 0.5));
            else            set ("pla",  juce::jlimit (0.0, 10.0, s.pLA + dir * 0.5));
        }
        else set ("q", juce::jlimit (0.025, 40.0, s.q * std::pow (1.08, dir)));
    }

private:
    static constexpr int NP = 400;
    static constexpr float PADY = 22.f;
    LumenEQProcessor& proc;
    UIState& ui;

    double fs = 0;
    int numValid = NP;
    bool dynEnabled = false;
    std::array<double, NP> freqs {}, cw {}, c2w {};
    using Curve = std::array<float, NP>;
    std::array<Curve, numSlots> resp {}, stat {}, ext {};
    Curve total {}, preDisp {}, postDisp {};
    std::array<BandSettings, numSlots> bs;
    std::array<float, numSlots> env {};

    juce::dsp::FFT fft { 11 };
    juce::dsp::WindowingFunction<float> window { 2048, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, 4096> fftData {};

    struct Hit { int band = -1; char k = 0; Point<float> pos; };
    Hit hover, drag;
    bool dragging = false;
    Point<float> dragStart, dragOrig;
    double dragBaseDb = 0;
    juce::StringArray gestureIds;

    bool dynActive (int b) const { const auto& s = bs[(size_t) b]; return dynEnabled && s.used && s.dynOn && s.canDyn(); }
    bool visible (int b) const
    {
        const auto& s = bs[(size_t) b];
        if (! s.used) return false;
        return b != vintageBand || vintageNonFlat (s) || ui.selected == b;   // the vintage unit only shows when it's doing something
    }

    // ---------------------------------------------------------------- mapping
    float  fx (double f) const { return (float) (std::log (f / FMIN) / std::log (FMAX / FMIN) * getWidth()); }
    double xf (float x) const  { return FMIN * std::pow (FMAX / FMIN, (double) x / getWidth()); }
    float  gy (double db) const { const float H = (float) getHeight(); return (float) (H / 2 - db / ui.dbRange * (H / 2 - PADY)); }
    double yg (float y) const  { const float H = (float) getHeight(); return (H / 2 - y) / (H / 2 - PADY) * ui.dbRange; }
    float  ay (double db) const { return (float) (-db / 96.0 * (getHeight() - 16) + 4); }

    void computeResp (int b, double dyn, Curve& out)
    {
        Coeffs c[maxStages];
        const int n = buildStages (bs[(size_t) b], dyn, fs, c);
        out.fill (0.f);
        for (int k = 0; k < n; ++k)
            for (int i = 0; i < numValid; ++i) out[(size_t) i] += (float) stageDb (c[k], cw[(size_t) i], c2w[(size_t) i]);
        for (int i = numValid; i < NP; ++i) out[(size_t) i] = numValid > 0 ? out[(size_t) numValid - 1] : 0.f;
    }

    void computeSpectrum (const ScopeFifo& fifo, Curve& disp, float dt)
    {
        constexpr int size = 2048;
        std::fill (fftData.begin(), fftData.end(), 0.f);
        fifo.latest (fftData.data(), size);
        window.multiplyWithWindowingTable (fftData.data(), size);
        fft.performFrequencyOnlyForwardTransform (fftData.data());
        const double norm = 2.0 / (size * 0.5), binHz = fs / size;
        for (int i = 0; i < NP; ++i)
        {
            const double f = freqs[(size_t) i];
            double mag = 0;
            if (f < fs * 0.5)
            {
                const double fLo = i > 0 ? std::sqrt (freqs[(size_t) i - 1] * f) : f;
                const double fHi = i < NP - 1 ? std::sqrt (freqs[(size_t) i + 1] * f) : f;
                const double bLo = fLo / binHz, bHi = fHi / binHz;
                if (bHi - bLo < 1.0)
                {
                    const double bb = juce::jlimit (1.0, size / 2.0 - 2, f / binHz);
                    const int i0 = (int) bb; const double t = bb - i0;
                    mag = fftData[(size_t) i0] * (1 - t) + fftData[(size_t) i0 + 1] * t;
                }
                else
                    for (int k = juce::jmax (1, (int) std::ceil (bLo)); k <= juce::jmin (size / 2 - 1, (int) bHi); ++k)
                        mag = std::max (mag, (double) fftData[(size_t) k]);
            }
            // +4.5 dB/oct display tilt around 1 kHz so pink-ish material reads flat
            const float db = (float) (20.0 * std::log10 (mag * norm + 1e-9) + 4.5 * std::log2 (f / 1000.0));
            disp[(size_t) i] = db > disp[(size_t) i] ? db : disp[(size_t) i] - 45.f * dt;
        }
    }

    // ---------------------------------------------------------------- handles
    std::vector<std::pair<char, Point<float>>> handles (int b) const
    {
        const auto& s = bs[(size_t) b];
        if (s.shape == Shape::Pultec)
            return { { 'L', { fx (pultecLF[s.pLF]), gy (pultecLowBoostDb (s.pLB)) } },
                     { 'H', { fx (pultecHF[s.pHF]), gy (pultecHiBoostDb (s.pHB)) } } };
        return { { 'N', { fx (s.freq), gy (s.hasGain() ? s.gain : 0.0) } } };
    }
    Point<float> rangeBase (int b) const
    {
        const auto& s = bs[(size_t) b];
        const char want = s.shape == Shape::Pultec ? (s.dynTarget == 0 ? 'L' : 'H') : 'N';
        for (auto& [k, p] : handles (b)) if (k == want) return p;
        return {};
    }
    std::optional<Point<float>> rangeHandle (int b) const
    {
        if (! visible (b) || ! dynActive (b)) return std::nullopt;
        const auto base = rangeBase (b);
        return Point<float> (base.x, gy (yg (base.y) + bs[(size_t) b].range));
    }
    Hit findHit (Point<float> p) const
    {
        for (int b = numSlots - 1; b >= 0; --b)
        {
            if (! visible (b)) continue;
            if (auto rh = rangeHandle (b); rh && rh->getDistanceFrom (p) < 8.f) return { b, 'R', *rh };
            for (auto& [k, hp] : handles (b)) if (hp.getDistanceFrom (p) < 11.f) return { b, k, hp };
        }
        return {};
    }

    // ---------------------------------------------------------------- drawing
    Path curvePath (const Curve& c, float off = 0) const
    {
        Path p;
        for (int i = 0; i < NP; ++i)
        {
            const Point<float> pt (fx (freqs[(size_t) i]), gy (c[(size_t) i] + off));
            i ? p.lineTo (pt) : p.startNewSubPath (pt);
        }
        return p;
    }

    void drawGrid (Graphics& g)
    {
        const float W = (float) getWidth(), H = (float) getHeight();
        g.setGradientFill (juce::ColourGradient (Colour (0xff141a21), 0, 0, Colour (0xff090c10), 0, H, false));
        g.fillAll();
        for (double d = 10; d <= 10000; d *= 10)
            for (int m = 1; m < 10; ++m)
            {
                const double f = d * m;
                if (f < 20 || f > 20000) continue;
                g.setColour (m == 1 ? Colour (0xff232b35) : Colour (0xff161c23));
                g.drawVerticalLine ((int) fx (f), 0, H);
            }
        g.setFont (font (10.f));
        g.setColour (Colour (0xff4f5a66));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
            g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                        Rectangle<float> (fx (f) - 20, 4, 40, 14), juce::Justification::centred);
        const int step = ui.dbRange <= 6 ? 1 : ui.dbRange == 12 ? 3 : 6;
        for (int d = -ui.dbRange; d <= ui.dbRange; d += step)
        {
            const float y = gy (d);
            g.setColour (d == 0 ? Colour (0xff2f3946) : Colour (0xff182029));
            g.drawHorizontalLine ((int) y, 0, W);
            g.setColour (Colour (0xffc6a25a));
            g.drawText ((d > 0 ? "+" : "") + juce::String (d), Rectangle<float> (W - 34, y - 13, 30, 12), juce::Justification::centredRight);
        }
        g.setColour (Colour (0xff3a4550));
        for (int d = -12; d >= -84; d -= 12)
            g.drawText (juce::String (d), Rectangle<float> (4, ay (d) - 6, 30, 12), juce::Justification::centredLeft);
    }

    void drawSpectrum (Graphics& g)
    {
        if (ui.analyzer == 0) return;
        const float H = (float) getHeight();
        auto specPath = [&] (const Curve& c)
        {
            Path p;
            for (int i = 0; i < NP; ++i)
            {
                const Point<float> pt (fx (freqs[(size_t) i]), ay (c[(size_t) i]));
                i ? p.lineTo (pt) : p.startNewSubPath (pt);
            }
            return p;
        };
        auto pre = specPath (preDisp);
        if (ui.analyzer == 1)
        {
            pre.lineTo ((float) getWidth(), H); pre.lineTo (0, H); pre.closeSubPath();
            g.setColour (Colour (0x403a5a7a)); g.fillPath (pre);
            return;
        }
        g.setColour (Colour (0x705a6a7a));
        g.strokePath (pre, juce::PathStrokeType (1.f));
        auto post = specPath (postDisp);
        post.lineTo ((float) getWidth(), H); post.lineTo (0, H); post.closeSubPath();
        g.setGradientFill (juce::ColourGradient (Colour (0x554fa3ff), 0, 0, Colour (0x101d3d6a), 0, H, false));
        g.fillPath (post);
    }

    void drawBands (Graphics& g)
    {
        const float z = gy (0), W = (float) getWidth();
        for (int b = 0; b < numSlots; ++b)
        {
            const auto& s = bs[(size_t) b];
            if (! visible (b) || ! s.on) continue;
            const auto c = bandColour (b);
            const bool sel = b == ui.selected, hov = hover.band == b;
            auto p = curvePath (resp[(size_t) b]);
            auto fill = p; fill.lineTo (W, z); fill.lineTo (0, z); fill.closeSubPath();
            g.setColour (c.withAlpha (sel ? 0.22f : hov ? 0.16f : 0.09f));
            g.fillPath (fill);

            if (dynActive (b))
            {
                Path zone;
                for (int i = 0; i < NP; ++i)
                {
                    const Point<float> pt (fx (freqs[(size_t) i]), gy (stat[(size_t) b][(size_t) i]));
                    i ? zone.lineTo (pt) : zone.startNewSubPath (pt);
                }
                for (int i = NP - 1; i >= 0; --i) zone.lineTo (fx (freqs[(size_t) i]), gy (ext[(size_t) b][(size_t) i]));
                zone.closeSubPath();
                g.setColour (c.withAlpha (sel ? 0.19f : 0.09f));
                g.fillPath (zone);
                Path dashed; const float dl[] = { 3.f, 3.f };
                juce::PathStrokeType (1.f).createDashedStroke (dashed, curvePath (ext[(size_t) b]), dl, 2);
                g.setColour (c.withAlpha (0.55f));
                g.fillPath (dashed);
            }
            if (sel) { g.setColour (c); g.strokePath (p, juce::PathStrokeType (1.2f)); }
        }
        auto t = curvePath (total);
        g.setColour (Colour (0x40ffd56b)); g.strokePath (t, juce::PathStrokeType (6.f));
        g.setColour (Colour (0xfffff3c4)); g.strokePath (t, juce::PathStrokeType (2.2f));
    }

    void drawNodes (Graphics& g)
    {
        for (int b = 0; b < numSlots; ++b)
        {
            if (! visible (b)) continue;
            const auto& s = bs[(size_t) b];
            const auto c = bandColour (b);
            const bool sel = b == ui.selected;
            if (auto rh = rangeHandle (b))
            {
                const auto base = rangeBase (b);
                g.setColour (c.withAlpha (0.7f));
                g.drawLine (base.x, base.y, rh->x, rh->y, 2.f);
                Path d; d.addPolygon (*rh, 4, 6.f, juce::MathConstants<float>::pi / 4);
                g.setColour (c); g.fillPath (d);
                const float ly = gy (yg (base.y) + env[(size_t) b]);
                g.setColour (juce::Colours::white); g.drawLine (base.x - 9, ly, base.x + 9, ly, 2.f);
            }
            for (auto& [k, hp] : handles (b))
            {
                const bool hov = hover.band == b && hover.k == k;
                const float r = (hov || sel) ? 9.f : 7.5f;
                const float alpha = s.on ? 1.f : 0.35f;
                Colour textCol;
                if (s.shape == Shape::Pultec)
                {
                    const auto rr = Rectangle<float> (hp.x - r, hp.y - r, r * 2, r * 2);
                    g.setColour ((b == vintageBand ? Colour (0xffc4c9ce) : col::cream).withAlpha (alpha)); g.fillRoundedRectangle (rr, 3);
                    g.setColour (c.withAlpha (alpha)); g.drawRoundedRectangle (rr, 3, 2.5f);
                    textCol = b == vintageBand ? col::ink : Colour (0xff2b2520);
                }
                else
                {
                    g.setColour (c.withAlpha (alpha)); g.fillEllipse (hp.x - r, hp.y - r, r * 2, r * 2);
                    textCol = col::bg;
                }
                if (sel) { g.setColour (juce::Colours::white); g.drawEllipse (hp.x - r - 4, hp.y - r - 4, (r + 4) * 2, (r + 4) * 2, 1.5f); }
                if (dynActive (b) && s.shape != Shape::Pultec)
                {
                    const float amt = juce::jlimit (0.f, 1.f, std::abs (env[(size_t) b]) / juce::jmax (0.1f, std::abs (s.range)));
                    if (amt > 0.005f)
                    {
                        Path arc; arc.addCentredArc (hp.x, hp.y, r + 7, r + 7, 0, 0, amt * juce::MathConstants<float>::twoPi, true);
                        g.setColour (col::amber); g.strokePath (arc, juce::PathStrokeType (2.f));
                    }
                }
                g.setColour (textCol.withAlpha (alpha));
                g.setFont (font (9.f, true));
                g.drawText (s.shape == Shape::Pultec ? juce::String::charToString ((juce::juce_wchar) k) : juce::String (b + 1),
                            Rectangle<float> (hp.x - 8, hp.y - 6, 16, 12), juce::Justification::centred);
            }
        }
    }

    void drawTooltip (Graphics& g)
    {
        if (hover.band < 0 || dragging || ! visible (hover.band)) return;
        const auto& s = bs[(size_t) hover.band];
        const juce::String prefix = hover.band == vintageBand ? "EQP UNIT  " : "";
        juce::StringArray lines;
        if (hover.k == 'R')      lines = { "Dyn range " + fmtDb (s.range), "Thresh " + juce::String (s.thresh, 1) + " dB" };
        else if (hover.k == 'L') lines = { prefix + "LOW " + juce::String ((int) pultecLF[s.pLF]) + " Hz", "Boost " + juce::String (s.pLB, 1) + "  Atten " + juce::String (s.pLA, 1) };
        else if (hover.k == 'H') lines = { prefix + "HIGH " + juce::String ((int) (pultecHF[s.pHF] / 1000)) + " kHz", "Boost " + juce::String (s.pHB, 1) + "  BW " + juce::String (s.pHBW, 1) };
        else lines = { shapeNames()[(int) s.shape] + "  " + fmtHz (s.freq),
                       s.hasGain() ? fmtDb (s.gain) + "  Q " + juce::String (s.q, 2)
                                   : "Q " + juce::String (s.q, 2) + (s.isCut() ? "  " + juce::String (s.slope) + " dB/oct" : juce::String()) };
        const auto f = font (11.f);
        float w = 0;
        for (auto& l : lines) w = std::max (w, juce::GlyphArrangement::getStringWidth (f, l));
        w += 14;
        float x = hover.pos.x + 14, y = hover.pos.y - 40;
        if (x + w > getWidth()) x = hover.pos.x - w - 14;
        if (y < 4) y = hover.pos.y + 14;
        const Rectangle<float> r (x, y, w, 34);
        g.setColour (Colour (0xcc000000)); g.fillRoundedRectangle (r, 4);
        g.setColour (bandColour (hover.band)); g.drawRoundedRectangle (r, 4, 1);
        g.setColour (juce::Colours::white); g.setFont (f);
        for (int i = 0; i < lines.size(); ++i)
            g.drawText (lines[i], Rectangle<float> (x + 7, y + 4 + i * 13.f, w - 10, 13), juce::Justification::centredLeft);
    }
};

// =====================================================================================
//  Transfer curve + gain-change meter for the selected dynamic band
// =====================================================================================
class DynamicsView : public juce::Component
{
public:
    DynamicsView (LumenEQProcessor& p, int b) : proc (p), band (b) {}
    void paint (Graphics& g) override
    {
        const auto s = proc.readBand (band);
        const float S = (float) getHeight() - 14, gw = 22;
        const float lvl = proc.detLevelDb[(size_t) band].load(), env = proc.dynGainDb[(size_t) band].load();
        auto m = [S] (double v) { return (float) ((v + 72.0) / 72.0 * S); };
        g.setColour (col::dim); g.setFont (font (10.f));
        g.drawText ("TRANSFER / GAIN", 0, 0, (int) (S + gw + 4), 12, juce::Justification::centredLeft);
        g.saveState();
        g.setOrigin (0, 14);
        g.setColour (Colour (0xff0c0f13)); g.fillRect (0.f, 0.f, S, S);
        g.setColour (col::line); g.drawRect (0.f, 0.f, S, S);
        g.setColour (Colour (0xff1e252e));
        for (int v = -60; v < 0; v += 12) { g.drawVerticalLine ((int) m (v), 0, S); g.drawHorizontalLine ((int) (S - m (v)), 0, S); }
        g.setColour (Colour (0xff3a4450)); g.drawLine (0, S, S, 0);
        Path p;
        for (int x = 0; x <= (int) S; ++x)
        {
            const double in = x / S * 72.0 - 72.0, out = in + gainComputer (s, in);
            x ? p.lineTo ((float) x, S - m (out)) : p.startNewSubPath ((float) x, S - m (out));
        }
        g.setColour (col::amber); g.strokePath (p, juce::PathStrokeType (1.8f));
        g.setColour (col::amber.withAlpha (0.35f));
        g.drawVerticalLine ((int) m (s.thresh), 0, S);
        if (s.dynOn)
        {
            const float lv = juce::jlimit (-72.f, 0.f, lvl);
            g.setColour (juce::Colours::white);
            g.fillEllipse (m (lv) - 3.5f, S - m (lv + env) - 3.5f, 7, 7);
        }
        const float mx = S + 4, mid = S / 2;
        g.setColour (Colour (0xff0c0f13)); g.fillRect (mx, 0.f, gw, S);
        g.setColour (col::line); g.drawRect (mx, 0.f, gw, S); g.drawHorizontalLine ((int) mid, mx, mx + gw);
        const float px = juce::jlimit (-mid, mid, env / 15.f * mid);
        g.setColour (env < 0 ? Colour (0xffff8a3d) : Colour (0xff5ad17a));
        g.fillRect (mx + 5, std::min (mid, mid - px), gw - 10, std::abs (px));
        g.restoreState();
    }
private:
    LumenEQProcessor& proc;
    int band;
};

// =====================================================================================
//  Small cream faceplate for a graphic-page EQP band (or the vintage unit when edited here)
// =====================================================================================
class PultecPlate : public juce::Component
{
public:
    void addGroup (const juce::String& title, std::vector<Knob*> ks)
    {
        groups.push_back ({ title, ks });
        for (auto* k : ks) addAndMakeVisible (k);
    }
    void resized() override
    {
        int x = 14;
        for (auto& gr : groups)
        {
            gr.x = x;
            for (auto* k : gr.knobs) { k->setBounds (x, 24, 64, 92); x += 64; }
            gr.w = x - gr.x;
            x += 18;
        }
    }
    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (Colour (0xffece2cb), 0, 0, Colour (0xffd9cdb1), 0, r.getHeight(), false));
        g.fillRoundedRectangle (r, 6);
        g.setColour (Colour (0x33000000)); g.drawRoundedRectangle (r.reduced (0.5f), 6, 1);
        g.setFont (juce::Font (juce::FontOptions ("Georgia", 10.f, juce::Font::bold)));
        for (auto& gr : groups)
        {
            g.setColour (Colour (0xff3a2f25));
            g.drawText (gr.title, gr.x, 6, gr.w, 12, juce::Justification::centred);
            g.setColour (Colour (0xff8a7a5e));
            g.drawHorizontalLine (19, (float) gr.x, (float) (gr.x + gr.w));
        }
    }
private:
    struct Group { juce::String title; std::vector<Knob*> knobs; int x = 0, w = 0; };
    std::vector<Group> groups;
};

// =====================================================================================
//  Floating band panel (graphic page). Rebuilt when the selection, shape or dynamics setting changes.
// =====================================================================================
class BandPanel : public juce::Component
{
public:
    BandPanel (LumenEQProcessor& p, UIState& u) : proc (p), ui (u) {}
    std::function<void (int)> onNavigate;
    int preferredWidth() const  { return prefW; }
    int preferredHeight() const { return prefH; }

    void rebuild (int b, bool dynEnabled)
    {
        removeAllChildren();
        knobs.clear(); dynKnobs.clear(); combos.clear(); comboAtts.clear(); toggles.clear(); toggleAtts.clear();
        captions.clear(); seps.clear(); plate.reset(); dynView.reset(); delBtn.reset(); prevBtn.reset(); nextBtn.reset();
        band = b; prefW = 300; prefH = 60;
        if (b < 0 || ! proc.readBand (b).used) { repaint(); return; }

        const bool vint = b == vintageBand;
        const auto s = proc.readBand (b);
        const auto c = bandColour (b);
        auto id = [b] (const char* n) { return LumenEQProcessor::pid (b, n); };
        int x = 10;

        // header: ‹ › navigation, name, on/off, delete
        prevBtn = std::make_unique<juce::TextButton> (juce::String::fromUTF8 ("\xe2\x80\xb9"));
        nextBtn = std::make_unique<juce::TextButton> (juce::String::fromUTF8 ("\xe2\x80\xba"));
        prevBtn->setBounds (x, 8, 20, 20);  nextBtn->setBounds (x + 22, 8, 20, 20);
        prevBtn->onClick = [this] { if (onNavigate) onNavigate (-1); };
        nextBtn->onClick = [this] { if (onNavigate) onNavigate (1); };
        addAndMakeVisible (*prevBtn); addAndMakeVisible (*nextBtn);
        addToggle ("ON", id ("on"), { x + 138, 8, 50, 20 });
        if (! vint)
        {
            delBtn = std::make_unique<juce::TextButton> (juce::String::fromUTF8 ("\xc3\x97"));
            delBtn->setTooltip ("Delete band");
            delBtn->setBounds (x + 194, 8, 24, 20);
            delBtn->onClick = [this, b] { proc.removeBand (b); ui.selected = -1; };
            addAndMakeVisible (*delBtn);

            int y = 38;
            caption ("SHAPE", x, y); addCombo (id ("type"), { x, y + 13, 208, 22 }); y += 44;
            if (s.isCut()) { caption ("SLOPE", x, y); addCombo (id ("slope"), { x, y + 13, 208, 22 }); y += 44; }
            caption ("PLACEMENT", x, y); addCombo (id ("place"), { x, y + 13, 208, 22 });
            x = 248; seps.push_back (x - 10);
        }

        int bottom = 160;
        if (s.shape == Shape::Pultec)
        {
            const int plateY = vint ? 36 : 26;
            if (! vint) caption ("PASSIVE PROGRAM EQ  \xc2\xb7  EQP-STYLE", x, 8);
            plate = std::make_unique<PultecPlate>();
            auto vk = [&] (const char* n, const char* label) { return addKnob (id (n), label, c, true); };
            plate->addGroup ("LOW FREQUENCY",  { vk ("plf", "Hz"), vk ("plb", "Boost"), vk ("pla", "Atten") });
            plate->addGroup ("HIGH FREQUENCY", { vk ("phf", "kHz"), vk ("phbw", "Bandwidth"), vk ("phb", "Boost") });
            plate->addGroup ("HIGH ATTEN",     { vk ("phaf", "Atten Sel"), vk ("pha", "Atten") });
            if (vint) plate->addGroup ("HIGH CUT", { vk ("phc", "Freq") });
            plate->setBounds (x, plateY, (vint ? 9 * 64 + 3 * 18 : 8 * 64 + 2 * 18) + 28, 126);
            addAndMakeVisible (*plate);
            x = plate->getRight() + 20;
            bottom = plate->getBottom() + 12;
        }
        else
        {
            caption ("FILTER", x, 8);
            auto* f = addKnob (id ("freq"), "Freq", c);               f->setBounds (x, 30, 64, 92);
            auto* gk = addKnob (id ("gain"), "Gain", c, false, true); gk->setBounds (x + 64, 30, 64, 92);
            auto* q = addKnob (id ("q"), "Q", c);                     q->setBounds (x + 128, 30, 64, 92);
            for (auto* k : { f, gk, q }) addAndMakeVisible (k);
            if (! s.hasGain()) { gk->setEnabled (false); gk->setAlpha (0.3f); }
            x += 212;
            bottom = vint ? 134 : 172;
        }
        if (! vint) bottom = std::max (bottom, s.isCut() ? 174 : 130);

        if (s.canDyn() && dynEnabled)
        {
            seps.push_back (x - 10);
            addToggle ("DYNAMIC", id ("dyn"), { x, 6, 96, 22 });
            addCombo (id ("dynmode"), { x + 100, 6, 82, 22 });
            if (s.shape == Shape::Pultec) addCombo (id ("dyntarget"), { x + 186, 6, 110, 22 });
            const char* names[][2] = { { "thresh", "Thresh" }, { "ratio", "Ratio" }, { "range", "Range" },
                                       { "attack", "Attack" }, { "release", "Release" }, { "knee", "Knee" } };
            for (int i = 0; i < 6; ++i)
            {
                auto* k = addKnob (id (names[i][0]), names[i][1], col::amber, false, i == 2);
                k->setBounds (x + (i % 3) * 62, 34 + (i / 3) * 90, 62, 88);
                addAndMakeVisible (k);
                dynKnobs.push_back (k);
            }
            dynView = std::make_unique<DynamicsView> (proc, b);
            dynView->setBounds (x + 196, 34, 176, 164);
            addAndMakeVisible (*dynView);
            x += 380;
            bottom = std::max (bottom, 220);
        }
        prefW = x;
        prefH = bottom;
        tick();
        repaint();
    }

    void tick()
    {
        if (band < 0) return;
        const bool on = proc.readBand (band).dynOn;
        for (auto* k : dynKnobs) { k->setEnabled (on); k->setAlpha (on ? 1.f : 0.35f); }
        if (dynView) { dynView->setAlpha (on ? 1.f : 0.4f); dynView->repaint(); }
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (Colour (0xf0151a20)); g.fillRoundedRectangle (r, 8);
        g.setColour (Colour (0xff303945)); g.drawRoundedRectangle (r, 8, 1.f);
        if (band < 0) return;
        g.setColour (bandColour (band)); g.fillEllipse (58, 13, 10, 10);
        g.setColour (col::text); g.setFont (font (11.f, true));
        g.drawText (band == vintageBand ? "EQP UNIT" : "BAND " + juce::String (band + 1), 74, 10, 64, 16, juce::Justification::centredLeft);
        g.setFont (font (10.f));
        for (auto& [t, p] : captions) { g.setColour (col::dim); g.drawText (t, p.x, p.y, 300, 12, juce::Justification::centredLeft); }
        g.setColour (col::line);
        for (int sx : seps) g.drawVerticalLine (sx, 10, (float) getHeight() - 10);
    }

private:
    LumenEQProcessor& proc;
    UIState& ui;
    int band = -1, prefW = 300, prefH = 60;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<Knob*> dynKnobs;
    std::vector<std::unique_ptr<juce::ComboBox>> combos;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtts;
    std::vector<std::unique_ptr<juce::ToggleButton>> toggles;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> toggleAtts;
    std::vector<std::pair<juce::String, Point<int>>> captions;
    std::vector<int> seps;
    std::unique_ptr<PultecPlate> plate;
    std::unique_ptr<DynamicsView> dynView;
    std::unique_ptr<juce::TextButton> delBtn, prevBtn, nextBtn;

    void caption (const char* utf8, int x, int y) { captions.push_back ({ juce::String::fromUTF8 (utf8), { x, y } }); }

    Knob* addKnob (const juce::String& pid, const juce::String& label, Colour c, bool vintage = false, bool bipolar = false)
    {
        knobs.push_back (std::make_unique<Knob> (proc, pid, label, c, vintage, bipolar));
        return knobs.back().get();
    }
    void addCombo (const juce::String& pid, Rectangle<int> r)
    {
        auto cb = std::make_unique<juce::ComboBox>();
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (pid)))
            cb->addItemList (choice->choices, 1);
        cb->setBounds (r);
        addAndMakeVisible (*cb);
        comboAtts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, pid, *cb));
        combos.push_back (std::move (cb));
    }
    void addToggle (const juce::String& text, const juce::String& pid, Rectangle<int> r)
    {
        auto t = std::make_unique<juce::ToggleButton> (text);
        t->setBounds (r);
        addAndMakeVisible (*t);
        toggleAtts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, pid, *t));
        toggles.push_back (std::move (t));
    }
};

// =====================================================================================
//  Editor
// =====================================================================================
LumenEQEditor::LumenEQEditor (LumenEQProcessor& p)
    : AudioProcessorEditor (&p), proc (p), laf (std::make_unique<LumenLookAndFeel>())
{
    setLookAndFeel (laf.get());
    vintage = std::make_unique<VintagePage> (proc);
    display = std::make_unique<EQDisplay> (proc, ui);
    panel   = std::make_unique<BandPanel> (proc, ui);
    panel->onNavigate = [this] (int d) { navigate (d); };
    addAndMakeVisible (*vintage);
    addChildComponent (*display);
    addChildComponent (*panel);

    auto makeSeg = [this] (juce::OwnedArray<juce::TextButton>& arr, juce::StringArray names, int group, std::function<void (int)> onPick)
    {
        for (int i = 0; i < names.size(); ++i)
        {
            auto* b = arr.add (new juce::TextButton (names[i]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (group);
            b->onClick = [onPick, i, b] { if (b->getToggleState()) onPick (i); };
            addAndMakeVisible (b);
        }
    };
    makeSeg (pageButtons, { "VINTAGE", "GRAPHIC EQ" }, 1000, [this] (int i) { setPage (i); });
    makeSeg (charButtons, { "Clean", "Subtle", "Warm" }, 1001, [this] (int i) { proc.setParam ("character", (float) i); });
    makeSeg (anButtons, { "Off", "Pre", "Pre+Post" }, 1002, [this] (int i) { ui.analyzer = i; });
    makeSeg (rangeButtons, { "3", "6", "12", "30" }, 1003, [this] (int i) { ui.dbRange = std::array<int, 4> { 3, 6, 12, 30 }[(size_t) i]; });
    for (auto* b : charButtons) b->setTooltip ("Output character (saturation)");
    for (auto* b : anButtons) b->setTooltip ("Analyzer");
    for (auto* b : rangeButtons) b->setTooltip ("Display range (dB)");
    anButtons[2]->setToggleState (true, juce::dontSendNotification);
    rangeButtons[2]->setToggleState (true, juce::dontSendNotification);

    fortifyTop = std::make_unique<FortifyButton>();
    addChildComponent (*fortifyTop);
    fortifyTopAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "fortify", *fortifyTop);

    dynToggle.setTooltip ("Enable dynamic EQ / compression controls");
    addAndMakeVisible (dynToggle);
    dynAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "dynenable", dynToggle);

    presetBox.addItemList (LumenEQProcessor::factoryPresetNames(), 1);
    presetBox.setTextWhenNothingSelected ("Factory presets");
    presetBox.onChange = [this]
    {
        if (presetBox.getSelectedItemIndex() >= 0) { proc.loadFactoryPreset (presetBox.getSelectedItemIndex()); ui.selected = -1; }
    };
    addAndMakeVisible (presetBox);

    outSlider.setSliderStyle (juce::Slider::LinearBar);
    outSlider.setColour (juce::Slider::trackColourId, Colour (0xff2a3440));
    outSlider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    outSlider.setColour (juce::Slider::textBoxOutlineColourId, col::line);
    outSlider.setTooltip ("Output gain");
    addAndMakeVisible (outSlider);
    outAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "out", outSlider);
    outSlider.setDoubleClickReturnValue (true, 0.0);

    setWantsKeyboardFocus (true);
    setSize (1280, 700);
    setPage ((int) proc.apvts.state.getProperty ("uiPage", 0));
   #if JUCE_DEBUG
    {
        const auto t = juce::SystemStats::getEnvironmentVariable ("LUMEN_UI_TEST", {});
        if (t.contains ("preset")) proc.loadFactoryPreset (t.fromLastOccurrenceOf ("preset", false, false).getIntValue());
        if (t.contains ("dyn"))    proc.setParam ("dynenable", 1.f);
        if (t.contains ("fortify")) proc.setParam ("fortify", 1.f);
        if (t.contains ("graphic")) setPage (1);
        if (t.contains ("selv"))   ui.selected = vintageBand;
        if (t.contains ("sel1"))   ui.selected = 1;
        if (t.contains ("vset"))   // low 800 boost 5, bandwidth sharp, high cut 8 kHz
        {
            proc.setParam (LumenEQProcessor::pid (vintageBand, "plf"), 6.f);
            proc.setParam (LumenEQProcessor::pid (vintageBand, "plb"), 5.f);
            proc.setParam (LumenEQProcessor::pid (vintageBand, "phbw"), 0.f);
            proc.setParam (LumenEQProcessor::pid (vintageBand, "phc"), 8000.f);
        }
        if (t.contains ("eqp"))    // classic trick: 60 Hz boost 8 + atten 6, 10 kHz boost 6, 20 kHz atten 3
        {
            proc.setParam (LumenEQProcessor::pid (vintageBand, "plf"), 2.f);
            proc.setParam (LumenEQProcessor::pid (vintageBand, "plb"), 8.f);
            proc.setParam (LumenEQProcessor::pid (vintageBand, "pla"), 6.f);
            proc.setParam (LumenEQProcessor::pid (vintageBand, "phb"), 6.f);
            proc.setParam (LumenEQProcessor::pid (vintageBand, "pha"), 3.f);
        }
    }
   #endif
    lastTime = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (60);
}

LumenEQEditor::~LumenEQEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

bool LumenEQEditor::dynamicsEnabled() const { return proc.apvts.getRawParameterValue ("dynenable")->load() > 0.5f; }

void LumenEQEditor::setPage (int page)
{
    ui.page = juce::jlimit (0, 1, page);
    proc.apvts.state.setProperty ("uiPage", ui.page, nullptr);
    pageButtons[ui.page]->setToggleState (true, juce::dontSendNotification);
    const bool graphic = ui.page == 1;
    vintage->setVisible (! graphic);
    display->setVisible (graphic);
    panel->setVisible (graphic && ui.selected >= 0);
    for (auto* b : anButtons) b->setVisible (graphic);
    for (auto* b : rangeButtons) b->setVisible (graphic);
    fortifyTop->setVisible (graphic);
    lastPanelKey = -2;
    resized();
    repaint();
}

void LumenEQEditor::navigate (int dir)
{
    std::vector<int> slots;
    const auto v = proc.readBand (vintageBand);
    if (vintageNonFlat (v) || ui.selected == vintageBand) slots.push_back (vintageBand);
    for (int b = 0; b < maxBands; ++b) if (proc.readBand (b).used) slots.push_back (b);
    if (slots.empty()) return;
    auto it = std::find (slots.begin(), slots.end(), ui.selected);
    const int idx = it == slots.end() ? 0 : (int) (it - slots.begin());
    ui.selected = slots[(size_t) ((idx + dir + (int) slots.size()) % (int) slots.size())];
}

void LumenEQEditor::layoutPanel()
{
    const int w = panel->preferredWidth(), h = panel->preferredHeight();
    const int dispW = getWidth() - 24;
    panel->setBounds ((dispW - w) / 2, getHeight() - h - 14, w, h);
}

void LumenEQEditor::resized()
{
    pageButtons[0]->setBounds (106, 8, 74, 22);
    pageButtons[1]->setBounds (180, 8, 90, 22);
    presetBox.setBounds (282, 8, 190, 22);
    dynToggle.setBounds (482, 8, 96, 22);
    const bool graphic = ui.page == 1;
    fortifyTop->setBounds (584, 4, 94, 30);
    int x = graphic ? 688 : 590;
    for (auto* b : charButtons)  { b->setBounds (x, 8, 52, 22); x += 52; }
    x = 852;
    const int anW[] = { 40, 44, 62 };
    for (int i = 0; i < 3; ++i)  { anButtons[i]->setBounds (x, 8, anW[i], 22); x += anW[i]; }
    x = 1028;
    for (auto* b : rangeButtons) { b->setBounds (x, 8, 30, 22); x += 30; }
    outSlider.setBounds (1180, 8, 92, 22);

    vintage->setBounds (0, 38, getWidth(), getHeight() - 38);
    display->setBounds (0, 38, getWidth() - 24, getHeight() - 38);
    meterArea = { getWidth() - 24, 38, 24, getHeight() - 38 };
    layoutPanel();
}

void LumenEQEditor::paint (Graphics& g)
{
    g.fillAll (col::bg);
    g.setGradientFill (juce::ColourGradient (Colour (0xff1b2028), 0, 0, Colour (0xff14181e), 0, 38, false));
    g.fillRect (0, 0, getWidth(), 38);
    g.setColour (col::line); g.drawHorizontalLine (37, 0, (float) getWidth());

    g.setFont (font (15.f, true)); g.setColour (juce::Colours::white);
    g.drawText ("LUMEN", 14, 8, 60, 22, juce::Justification::centredLeft);
    g.setColour (col::accent); g.drawText ("EQ", 76, 8, 30, 22, juce::Justification::centredLeft);
    g.setFont (font (10.f)); g.setColour (col::dim);
    g.drawText ("OUT", 1154, 8, 26, 22, juce::Justification::centredLeft);
    if (ui.page == 1) g.drawText (juce::String::fromUTF8 ("\xc2\xb1" "dB"), 1000, 8, 26, 22, juce::Justification::centredRight);

    if (ui.page == 1)
    {
        const auto m = meterArea.toFloat();
        g.setColour (Colour (0xff0a0c0f)); g.fillRect (m);
        g.setColour (col::line); g.drawVerticalLine (meterArea.getX(), m.getY(), m.getBottom());
        auto yOf = [&] (float v) { return m.getY() + 4 + (1.f - (juce::jlimit (-60.f, 6.f, v) + 60.f) / 66.f) * (m.getHeight() - 8); };
        g.setGradientFill (juce::ColourGradient (Colour (0xff2f9e44), 0, m.getBottom(), Colour (0xffe03131), 0, m.getY(), false));
        g.fillRect (m.getX() + 6, yOf (meterLvl), m.getWidth() - 12, m.getBottom() - 4 - yOf (meterLvl));
        g.setColour (juce::Colours::white); g.fillRect (m.getX() + 6, yOf (meterPeak), m.getWidth() - 12, 1.5f);
        g.setColour (Colour (0xffe03131)); g.fillRect (m.getX() + 4, yOf (0), m.getWidth() - 8, 1.f);
    }
}

bool LumenEQEditor::keyPressed (const juce::KeyPress& k)
{
    if (ui.page == 1 && (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
        && ui.selected >= 0 && ui.selected != vintageBand)
    {
        proc.removeBand (ui.selected);
        ui.selected = -1;
        return true;
    }
    return false;
}

void LumenEQEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float dt = (float) juce::jlimit (0.0, 0.1, (now - lastTime) / 1000.0);
    lastTime = now;
    const bool dynEn = dynamicsEnabled();

    if (ui.page == 1)
    {
        if (ui.selected >= 0 && ui.selected != vintageBand && ! proc.readBand (ui.selected).used) ui.selected = -1;
        display->tick (dt);
        const int key = ui.selected < 0 ? -1 : ((ui.selected * 16 + (int) proc.readBand (ui.selected).shape) * 2 + (dynEn ? 1 : 0));
        if (key != lastPanelKey)
        {
            lastPanelKey = key;
            panel->rebuild (ui.selected, dynEn);
            layoutPanel();
        }
        panel->setVisible (ui.selected >= 0);
        panel->tick();

        const float pk = proc.outputPeakDb.load();
        meterLvl  = pk > meterLvl  ? pk : meterLvl  - 30.f * dt;
        meterPeak = pk > meterPeak ? pk : meterPeak - 8.f * dt;
        repaint (meterArea);
    }
    else
    {
        vintage->setDynamicsVisible (dynEn);
        vintage->tick();
    }

    const int ch = (int) proc.apvts.getRawParameterValue ("character")->load();
    if (! charButtons[ch]->getToggleState()) charButtons[ch]->setToggleState (true, juce::dontSendNotification);
}
