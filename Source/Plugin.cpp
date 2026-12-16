#include <juce_audio_utils/juce_audio_utils.h>
#include "FogDSP.h"

static const char* ids[7]   = {"drive","wobble","echo","fog","noise","tone","mix"};
static const char* names[7] = {"Drive","Wobble","Echo","Fog","Noise","Tone","Mix"};

class FogAmp : public juce::AudioProcessor {
public:
    FogAmp() : AudioProcessor(BusesProperties()
          .withInput("In", juce::AudioChannelSet::stereo(), true)
          .withOutput("Out", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "FogAmp", layout()) {}

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        const FogParams d;
        const float def[7] = {d.drive,d.wobble,d.echo,d.fog,d.noise,d.tone,d.mix};
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        for (int i = 0; i < 7; ++i)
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
        float v[7];
        for (int i = 0; i < 7; ++i) v[i] = state.getRawParameterValue(ids[i])->load();
        const FogParams p{v[0],v[1],v[2],v[3],v[4],v[5],v[6]};
        dsp.process(buf.getWritePointer(0), buf.getWritePointer(1), buf.getNumSamples(), p);
    }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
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
