#include <array>
#include <atomic>
#include <memory>
#include <juce_audio_utils/juce_audio_utils.h>
#include "FogDSP.h"

static const char* ids[18] = {"drive","wobble","echo","fog","noise","tone","mix","grit","swell","shimmer","squash",
                              "radio","reverse","sub","duck","tremor","in","out"};
static const char* names[18] = {"Drive","Wobble","Echo","Fog","Noise","Tone","Mix","Grit","Swell","Shimmer","Squash",
                                "Radio","Reverse","Sub","Duck","Tremor","In","Out"};

static std::array<float*, 18> fields(FogParams& p) {
    return {&p.drive,&p.wobble,&p.echo,&p.fog,&p.noise,&p.tone,&p.mix,&p.grit,&p.swell,&p.shimmer,&p.squash,
            &p.radio,&p.reverse,&p.sub,&p.duck,&p.tremor,&p.inG,&p.outG};
}

struct Preset { const char* name; float v[18]; bool freeze; };
static const Preset presets[] = {
    {"Fog Town (sad)",   {.10f,.45f,.40f,.60f,.10f,.40f,.80f,.30f,.60f,.25f,.40f, 0,0,0,.2f,0,.5f,.5f}, false},
    {"Rusty World",      {.80f,.25f,.20f,.35f,.60f,.35f,.85f,.75f,.30f,.10f,.60f, .2f,0,0,0,0,.5f,.5f}, false},
    {"Dream Distant",    {.15f,.70f,.60f,.85f,.20f,.30f,.80f,.20f,.70f,.50f,.30f, 0,.3f,.3f,.3f,0,.5f,.5f}, false},
    {"Radio Static",     {.35f,.55f,.25f,.40f,.70f,.50f,.90f,.50f,.30f,0,.50f, .85f,0,0,0,.3f,.5f,.5f}, false},
    {"Nightmare Pad",    {.20f,.50f,.50f,.90f,.15f,.30f,.90f,.25f,.80f,.40f,.50f, 0,.5f,.5f,.5f,0,.5f,.5f}, true},
    {"Clean Haunt",      {0,.30f,.35f,.50f,.05f,.60f,.60f,0,.30f,.20f,.20f, 0,0,.1f,.3f,0,.5f,.5f}, false},
};
static const int numPresets = (int)(sizeof(presets) / sizeof(presets[0]));

struct RustLook : juce::LookAndFeel_V4 {
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
                          float a0, float a1, juce::Slider&) override {
        auto r = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(6.f);
        const auto c = r.getCentre();
        const float rad = std::min(r.getWidth(), r.getHeight()) / 2, ang = a0 + pos * (a1 - a0);
        juce::Path track, val;
        track.addCentredArc(c.x, c.y, rad, rad, 0.f, a0, a1, true);
        val.addCentredArc(c.x, c.y, rad, rad, 0.f, a0, ang, true);
        g.setColour(juce::Colour(0xff2a2522));
        g.strokePath(track, juce::PathStrokeType(4.f));
        g.setColour(juce::Colour(0xffb5532c));
        g.strokePath(val, juce::PathStrokeType(4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float kr = rad - 9;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a4440), c.x - kr, c.y - kr,
                                               juce::Colour(0xff141210), c.x + kr, c.y + kr, false));
        g.fillEllipse(c.x - kr, c.y - kr, kr * 2, kr * 2);
        juce::Path p; p.addRectangle(-1.5f, -kr, 3.f, kr * .55f);
        g.setColour(juce::Colour(0xffe0c9a6));
        g.fillPath(p, juce::AffineTransform::rotation(ang).translated(c.x, c.y));
    }
};

class FogEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    FogEditor(juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& s, std::atomic<float>& meter)
        : AudioProcessorEditor(&p), proc(p), level(meter) {
        setLookAndFeel(&look);
        for (int i = 0; i < 18; ++i) {
            sl[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            sl[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
            sl[i].setNumDecimalPlacesToDisplay(2);
            if (i >= 16) sl[i].textFromValueFunction = [](double v) { return juce::String((v - .5) * 24, 1) + " dB"; };
            sl[i].setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffa89a88));
            sl[i].setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            lb[i].setText(names[i], juce::dontSendNotification);
            lb[i].setJustificationType(juce::Justification::centred);
            lb[i].setFont(juce::Font(juce::FontOptions(14.f, juce::Font::bold)));
            lb[i].setColour(juce::Label::textColourId, juce::Colour(0xffe0c9a6));
            addAndMakeVisible(sl[i]); addAndMakeVisible(lb[i]);
            at[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(s, ids[i], sl[i]);
        }
        freeze.setButtonText("FREEZE");
        freeze.setColour(juce::ToggleButton::textColourId, juce::Colour(0xffe0c9a6));
        freeze.setColour(juce::ToggleButton::tickColourId, juce::Colour(0xffb5532c));
        addAndMakeVisible(freeze);
        freezeAt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(s, "freeze", freeze);
        for (int i = 0; i < proc.getNumPrograms(); ++i) box.addItem(proc.getProgramName(i), i + 1);
        box.setTextWhenNothingSelected("Presets...");
        box.onChange = [this] { if (box.getSelectedItemIndex() >= 0) proc.setCurrentProgram(box.getSelectedItemIndex()); };
        addAndMakeVisible(box);
        setSize(780, 520);
        startTimerHz(24);
    }
    ~FogEditor() override { stopTimer(); setLookAndFeel(nullptr); }
    void timerCallback() override { repaint(540, 60, 200, 14); }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1b1715), 0, 0, juce::Colour(0xff0b0a09), 0, b.getHeight(), false));
        g.fillAll();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x30a89a88), b.getCentreX(), 40.f,
                                               juce::Colours::transparentBlack, 0, b.getHeight() * .8f, true));
        g.fillRect(b);
        juce::Random rnd(7);
        for (int i = 0; i < 600; ++i) {
            g.setColour(juce::Colours::white.withAlpha(rnd.nextFloat() * .05f));
            g.fillRect(rnd.nextFloat() * b.getWidth(), rnd.nextFloat() * b.getHeight(), 1.5f, 1.5f);
        }
        g.setColour(juce::Colour(0xffb5532c));
        g.setFont(juce::Font(juce::FontOptions(34.f, juce::Font::bold)));
        g.drawText("FOGAMP", 30, 14, 300, 40, juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff7a6e62));
        g.setFont(juce::Font(juce::FontOptions(13.f)));
        g.drawText("fog / rust / static", 32, 50, 300, 18, juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff2a2522));
        g.fillRect(540.f, 62.f, 200.f, 8.f);
        const float lv = std::min(1.f, level.load());
        g.setColour(lv > .9f ? juce::Colour(0xffd13a2a) : juce::Colour(0xffb5532c));
        g.fillRect(540.f, 62.f, 200.f * lv, 8.f);
        g.setColour(juce::Colour(0xff2a2522));
        g.drawLine(30.f, 84.f, b.getWidth() - 30.f, 84.f, 1.f);
    }
    void resized() override {
        static const int order[18] = {0,7,10,8,11,15, 1,5,2,14,9,13, 12,3,4,6,16,17};
        const int cw = 126, ch = 140;
        for (int k = 0; k < 18; ++k) {
            const int i = order[k], row = k / 6, col = k % 6;
            const int x0 = (getWidth() - 6 * cw) / 2 + col * cw, y0 = 94 + row * ch;
            lb[i].setBounds(x0, y0, cw, 18);
            sl[i].setBounds(x0, y0 + 18, cw, ch - 20);
        }
        box.setBounds(300, 24, 200, 28);
        freeze.setBounds(540, 24, 120, 28);
    }
private:
    juce::AudioProcessor& proc;
    std::atomic<float>& level;
    RustLook look;
    juce::ComboBox box;
    juce::ToggleButton freeze;
    std::array<juce::Slider, 18> sl;
    std::array<juce::Label, 18> lb;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 18> at;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAt;
};

class FogAmp : public juce::AudioProcessor {
public:
    FogAmp() : AudioProcessor(BusesProperties()
          .withInput("In", juce::AudioChannelSet::stereo(), true)
          .withOutput("Out", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "FogAmp", layout()) {}

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        FogParams d; const auto f = fields(d);
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        for (int i = 0; i < 18; ++i)
            l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ids[i], 1}, names[i], 0.f, 1.f, *f[(size_t)i]));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"freeze", 1}, "Freeze", false));
        return l;
    }
    void prepareToPlay(double sr, int) override { dsp.prepare(sr); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        const auto in = b.getMainInputChannelSet(), out = b.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::stereo()
            && (in == juce::AudioChannelSet::mono() || in == out);
    }
    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (getTotalNumInputChannels() == 1) buf.copyFrom(1, 0, buf, 0, 0, buf.getNumSamples());
        FogParams p; const auto f = fields(p);
        for (int i = 0; i < 18; ++i) *f[(size_t)i] = state.getRawParameterValue(ids[i])->load();
        p.freeze = state.getRawParameterValue("freeze")->load() > .5f;
        const float pk = dsp.process(buf.getWritePointer(0), buf.getWritePointer(1), buf.getNumSamples(), p);
        meter.store(std::max(pk, meter.load() * .85f));
    }
    juce::AudioProcessorEditor* createEditor() override { return new FogEditor(*this, state, meter); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FogAmp"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return numPresets; }
    int getCurrentProgram() override { return current; }
    void setCurrentProgram(int i) override {
        if (i < 0 || i >= numPresets) return;
        current = i;
        for (int k = 0; k < 18; ++k)
            if (auto* par = state.getParameter(ids[k])) par->setValueNotifyingHost(presets[i].v[k]);
        if (auto* par = state.getParameter("freeze")) par->setValueNotifyingHost(presets[i].freeze ? 1.f : 0.f);
    }
    const juce::String getProgramName(int i) override { return (i >= 0 && i < numPresets) ? presets[i].name : ""; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& m) override {
        if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, m);
    }
    void setStateInformation(const void* data, int size) override {
        if (auto xml = getXmlFromBinary(data, size)) state.replaceState(juce::ValueTree::fromXml(*xml));
    }
private:
    juce::AudioProcessorValueTreeState state;
    FogDSP dsp;
    std::atomic<float> meter{0.f};
    int current = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FogAmp(); }
