#include <array>
#include <memory>
#include <juce_audio_utils/juce_audio_utils.h>
#include "FogDSP.h"

static const char* ids[11]   = {"drive","wobble","echo","fog","noise","tone","mix","grit","swell","shimmer","squash"};
static const char* names[11] = {"Drive","Wobble","Echo","Fog","Noise","Tone","Mix","Grit","Swell","Shimmer","Squash"};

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

class FogEditor : public juce::AudioProcessorEditor {
public:
    FogEditor(juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& s) : AudioProcessorEditor(&p) {
        setLookAndFeel(&look);
        for (int i = 0; i < 11; ++i) {
            sl[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            sl[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 16);
            sl[i].setNumDecimalPlacesToDisplay(2);
            sl[i].setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffa89a88));
            sl[i].setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            lb[i].setText(names[i], juce::dontSendNotification);
            lb[i].setJustificationType(juce::Justification::centred);
            lb[i].setFont(juce::Font(juce::FontOptions(14.f, juce::Font::bold)));
            lb[i].setColour(juce::Label::textColourId, juce::Colour(0xffe0c9a6));
            addAndMakeVisible(sl[i]); addAndMakeVisible(lb[i]);
            at[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(s, ids[i], sl[i]);
        }
        setSize(760, 380);
    }
    ~FogEditor() override { setLookAndFeel(nullptr); }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1b1715), 0, 0, juce::Colour(0xff0b0a09), 0, b.getHeight(), false));
        g.fillAll();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x30a89a88), b.getCentreX(), 40.f,
                                               juce::Colours::transparentBlack, 0, b.getHeight() * .8f, true));
        g.fillRect(b);
        juce::Random rnd(7);
        for (int i = 0; i < 500; ++i) {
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
        g.drawLine(30.f, 78.f, b.getWidth() - 30.f, 78.f, 1.f);
    }
    void resized() override {
        static const int order[11] = {0, 7, 10, 8, 1, 5, 2, 9, 3, 4, 6};   // dirt + motion, then space
        const int cw = 126, ch = 140;
        for (int k = 0; k < 11; ++k) {
            const int i = order[k], row = k < 6 ? 0 : 1, col = k < 6 ? k : k - 6;
            const int x0 = (getWidth() - (row == 0 ? 6 : 5) * cw) / 2 + col * cw, y0 = 88 + row * ch;
            lb[i].setBounds(x0, y0, cw, 18);
            sl[i].setBounds(x0, y0 + 18, cw, ch - 20);
        }
    }
private:
    RustLook look;
    std::array<juce::Slider, 11> sl;
    std::array<juce::Label, 11> lb;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 11> at;
};

class FogAmp : public juce::AudioProcessor {
public:
    FogAmp() : AudioProcessor(BusesProperties()
          .withInput("In", juce::AudioChannelSet::stereo(), true)
          .withOutput("Out", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "FogAmp", layout()) {}

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        const FogParams d;
        const float def[11] = {d.drive,d.wobble,d.echo,d.fog,d.noise,d.tone,d.mix,d.grit,d.swell,d.shimmer,d.squash};
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        for (int i = 0; i < 11; ++i)
            l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ids[i], 1}, names[i], 0.f, 1.f, def[i]));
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
        float v[11];
        for (int i = 0; i < 11; ++i) v[i] = state.getRawParameterValue(ids[i])->load();
        const FogParams p{v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10]};
        dsp.process(buf.getWritePointer(0), buf.getWritePointer(1), buf.getNumSamples(), p);
    }
    juce::AudioProcessorEditor* createEditor() override { return new FogEditor(*this, state); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FogAmp"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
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
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FogAmp(); }
