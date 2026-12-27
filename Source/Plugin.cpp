#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "FogDSP.h"

static const int N = 25;
static const char* ids[N] = {"drive","wobble","echo","fog","noise","tone","mix","grit","swell","shimmer","squash",
    "radio","reverse","sub","duck","tremor","in","out","lofi","sweep","bloom","warp","haunt","siren","irmix"};
static const char* names[N] = {"Drive","Wobble","Echo","Fog","Noise","Tone","Mix","Grit","Swell","Shimmer","Squash",
    "Radio","Reverse","Sub","Duck","Tremor","In","Out","Lo-Fi","Sweep","Bloom","Warp","Haunt","Siren","IR Mix"};
static const juce::StringArray roomNames{"Room", "Hall", "Cave", "Tunnel", "Plate"};
static const juce::StringArray syncNames{"Free", "1/4", "1/8", "1/8 dotted", "1/2"};

static std::array<float*, N> fields(FogParams& p) {
    return {&p.drive,&p.wobble,&p.echo,&p.fog,&p.noise,&p.tone,&p.mix,&p.grit,&p.swell,&p.shimmer,&p.squash,
            &p.radio,&p.reverse,&p.sub,&p.duck,&p.tremor,&p.inG,&p.outG,&p.lofi,&p.sweep,&p.bloom,&p.warp,&p.haunt,&p.siren,&p.irmix};
}

struct Preset { const char* name; float v[N]; bool freeze; int room; };
static const Preset presets[] = {
    {"Fog Town (sad)",  {.10f,.45f,.40f,.60f,.10f,.40f,.80f,.30f,.60f,.25f,.40f, 0,0,0,.2f,0,.5f,.5f, 0,0,.2f,.15f,.3f,.1f,0}, false, 1},
    {"Rusty World",     {.80f,.25f,.20f,.35f,.60f,.35f,.85f,.75f,.30f,.10f,.60f, .2f,0,0,0,0,.5f,.5f, .3f,.3f,0,.1f,.15f,0,0}, false, 3},
    {"Dream Distant",   {.15f,.70f,.60f,.85f,.20f,.30f,.80f,.20f,.70f,.50f,.30f, 0,.3f,.3f,.3f,0,.5f,.5f, 0,0,.4f,.35f,.5f,.25f,0}, false, 2},
    {"Radio Static",    {.35f,.55f,.25f,.40f,.70f,.50f,.90f,.50f,.30f,0,.50f, .85f,0,0,0,.3f,.5f,.5f, .45f,.2f,0,.2f,.2f,0,0}, false, 0},
    {"Nightmare Pad",   {.20f,.50f,.50f,.90f,.15f,.30f,.90f,.25f,.80f,.40f,.50f, 0,.5f,.5f,.5f,0,.5f,.5f, 0,0,.5f,.3f,.6f,.35f,0}, true, 2},
    {"Clean Haunt",     {0,.30f,.35f,.50f,.05f,.60f,.60f,0,.30f,.20f,.20f, 0,0,.1f,.3f,0,.5f,.5f, 0,0,.15f,.1f,.4f,.15f,0}, false, 4},
};
static const int numPresets = (int)(sizeof(presets) / sizeof(presets[0]));

struct ColdLook : juce::LookAndFeel_V4 {
    ColdLook() {
        const juce::Colour txt(0xffcfd8de), bg(0xff12171b), edge(0xff2b363e), acc(0xff9fc2d8), sel(0xff2b4254);
        setColour(juce::ComboBox::backgroundColourId, bg);       setColour(juce::ComboBox::textColourId, txt);
        setColour(juce::ComboBox::outlineColourId, edge);        setColour(juce::ComboBox::arrowColourId, acc);
        setColour(juce::PopupMenu::backgroundColourId, bg);      setColour(juce::PopupMenu::textColourId, txt);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, sel);
        setColour(juce::PopupMenu::headerTextColourId, juce::Colour(0xff7f93a1));
        setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1a2127));
        setColour(juce::TextButton::buttonOnColourId, sel);
        setColour(juce::TextButton::textColourOffId, txt);       setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        setColour(juce::ToggleButton::textColourId, txt);        setColour(juce::ToggleButton::tickColourId, acc);
        setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xff93a5b2));
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Label::textColourId, txt);
        setColour(juce::AlertWindow::backgroundColourId, bg);    setColour(juce::AlertWindow::textColourId, txt);
        setColour(juce::AlertWindow::outlineColourId, edge);
        setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0b0f12));
        setColour(juce::TextEditor::textColourId, txt);          setColour(juce::TextEditor::outlineColourId, edge);
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override {
        auto r = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(8.f);
        const auto c = r.getCentre();
        const float rad = std::min(r.getWidth(), r.getHeight()) / 2, ang = a0 + pos * (a1 - a0);
        juce::Path track, val;
        track.addCentredArc(c.x, c.y, rad, rad, 0.f, a0, a1, true);
        val.addCentredArc(c.x, c.y, rad, rad, 0.f, a0, ang, true);
        g.setColour(juce::Colour(0xff222c33));
        g.strokePath(track, juce::PathStrokeType(3.f));
        g.setColour(juce::Colour(0xff9fc2d8).withAlpha(.18f));
        g.strokePath(val, juce::PathStrokeType(9.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(juce::Colour(0xffb8d4e6));
        g.strokePath(val, juce::PathStrokeType(3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float kr = rad - 8;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a444c), c.x - kr, c.y - kr,
                                               juce::Colour(0xff10151a), c.x + kr, c.y + kr, false));
        g.fillEllipse(c.x - kr, c.y - kr, kr * 2, kr * 2);
        g.setColour(juce::Colour(0xff4b5963));
        g.drawEllipse(c.x - kr, c.y - kr, kr * 2, kr * 2, 1.f);
        juce::Path p; p.addRoundedRectangle(-1.5f, -kr + 2, 3.f, kr * .5f, 1.5f);
        g.setColour(juce::Colour(0xffe4eef4));
        g.fillPath(p, juce::AffineTransform::rotation(ang).translated(c.x, c.y));
    }
};

class FogEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    FogEditor(juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& s, std::atomic<float>& meter,
              std::function<void(const juce::File&)> irCb)
        : AudioProcessorEditor(&p), proc(p), st(s), level(meter), onIR(std::move(irCb)) {
        setLookAndFeel(&look);
        for (int i = 0; i < N; ++i) {
            sl[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            sl[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
            sl[i].setNumDecimalPlacesToDisplay(2);
            if (i == 16 || i == 17) sl[i].textFromValueFunction = [](double v) { return juce::String((v - .5) * 24, 1) + " dB"; };
            lb[i].setText(names[i], juce::dontSendNotification);
            lb[i].setJustificationType(juce::Justification::centred);
            lb[i].setFont(juce::Font(juce::FontOptions(14.f, juce::Font::bold)));
            lb[i].setColour(juce::Label::textColourId, juce::Colour(0xffcfd8de));
            addAndMakeVisible(sl[i]); addAndMakeVisible(lb[i]);
            at[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(s, ids[i], sl[i]);
        }
        roomBox.addItemList(roomNames, 1); syncBox.addItemList(syncNames, 1);
        roomAt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(s, "room", roomBox);
        syncAt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(s, "sync", syncBox);
        roomLb.setText("Room", juce::dontSendNotification); syncLb.setText("Echo sync", juce::dontSendNotification);
        irBtn.setButtonText("Load IR...");
        irBtn.onClick = [this] {
            chooser = std::make_unique<juce::FileChooser>("Choose an impulse response", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
            juce::Component::SafePointer<FogEditor> safe(this);
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safe](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (safe != nullptr && f.existsAsFile()) { safe->onIR(f); safe->irBtn.setButtonText(f.getFileNameWithoutExtension().substring(0, 14)); }
                });
        };
        for (auto* c : std::initializer_list<juce::Component*>{&roomBox, &syncBox, &roomLb, &syncLb, &irBtn}) addChildComponent(c);
        freeze.setButtonText("FREEZE");
        freezeAt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(s, "freeze", freeze);
        const char* tn[2] = {"SOUND", "SPACE"};
        for (int t = 0; t < 2; ++t) {
            tabBtn[t].setButtonText(tn[t]); tabBtn[t].setClickingTogglesState(true);
            tabBtn[t].setRadioGroupId(1001); tabBtn[t].onClick = [this, t] { setTab(t); };
            addAndMakeVisible(tabBtn[t]);
        }
        tabBtn[0].setToggleState(true, juce::dontSendNotification);
        saveBtn.setButtonText("Save"); randBtn.setButtonText("Rand"); abBtn.setButtonText("A");
        saveBtn.onClick = [this] { askSave(); };
        randBtn.onClick = [this] { randomise(); };
        abBtn.onClick = [this] {
            ab[cur] = st.copyState(); cur = 1 - cur;
            if (!ab[cur].isValid()) ab[cur] = ab[1 - cur].createCopy();
            st.replaceState(ab[cur]); abBtn.setButtonText(cur ? "B" : "A");
        };
        box.setTextWhenNothingSelected("Presets...");
        box.onChange = [this] {
            const int id = box.getSelectedId();
            if (id >= 1 && id <= numPresets) proc.setCurrentProgram(id - 1);
            else if (id > numPresets && id - numPresets - 1 < (int)userFiles.size()) loadUser(userFiles[(size_t)(id - numPresets - 1)]);
        };
        refreshList();
        for (auto* c : std::initializer_list<juce::Component*>{&box, &saveBtn, &randBtn, &abBtn, &freeze}) addAndMakeVisible(c);
        setSize(860, 560);
        setTab(0);
        startTimerHz(30);
    }
    ~FogEditor() override { stopTimer(); setLookAndFeel(nullptr); }

    void timerCallback() override { t += .033f; fogLv += (std::min(1.f, level.load()) - fogLv) * .12f; repaint(); }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff161c21), 0, 0, juce::Colour(0xff0a0d0f), 0, b.getHeight(), false));
        g.fillAll();
        const float a = .045f + .22f * std::sqrt(fogLv);
        for (int i = 0; i < 6; ++i) {
            const float fi = (float)i;
            const float cx = b.getWidth() * (.5f + .45f * std::sin(t * (.11f + .03f * fi) + fi * 1.9f));
            const float cy = b.getHeight() * (.5f + .4f * std::cos(t * (.09f + .025f * fi) + fi * 2.7f));
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff8fa8b8).withAlpha(a), cx, cy,
                                                   juce::Colours::transparentBlack, cx + 300.f, cy, true));
            g.fillRect(b);
        }
        juce::Random rnd(7);
        for (int i = 0; i < 500; ++i) {
            g.setColour(juce::Colours::white.withAlpha(rnd.nextFloat() * .05f));
            g.fillRect(rnd.nextFloat() * b.getWidth(), rnd.nextFloat() * b.getHeight(), 1.5f, 1.5f);
        }
        g.setColour(juce::Colour(0xffb8d4e6));
        g.setFont(juce::Font(juce::FontOptions(36.f, juce::Font::bold)));
        g.drawText("FOGAMP", 30, 16, 260, 44, juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff6f8493));
        g.setFont(juce::Font(juce::FontOptions(13.f)));
        g.drawText("mist / static / dread", 32, 58, 260, 18, juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff222c33));
        g.fillRoundedRectangle(560.f, 68.f, 270.f, 8.f, 4.f);
        const float lv = std::min(1.f, level.load());
        g.setColour(lv > .9f ? juce::Colour(0xffc0584a) : juce::Colour(0xff9fc2d8));
        g.fillRoundedRectangle(560.f, 68.f, 270.f * lv, 8.f, 4.f);
        g.setColour(juce::Colour(0xff222c33));
        g.drawLine(30.f, 98.f, b.getWidth() - 30.f, 98.f, 1.f);
        g.drawLine(30.f, 436.f, b.getWidth() - 30.f, 436.f, 1.f);
    }
    void resized() override {
        const int cw = 140, ch = 140, left = (getWidth() - 6 * cw) / 2;
        auto place = [&](int idx, int x, int y, int h) { lb[idx].setBounds(x, y, cw, 18); sl[idx].setBounds(x, y + 18, cw, h - 18); };
        for (int k = 0; k < 10; ++k) place(soundIdx[k], left + (k % 6) * cw, 150 + (k / 6) * ch, ch);
        for (int k = 0; k < 12; ++k) place(spaceIdx[k], left + (k % 6) * cw, 150 + (k / 6) * ch, ch);
        for (int k = 0; k < 3; ++k) place(footIdx[k], (getWidth() - 3 * cw) / 2 + k * cw, 440, 116);
        box.setBounds(290, 20, 210, 28); saveBtn.setBounds(508, 20, 56, 28); randBtn.setBounds(570, 20, 56, 28);
        abBtn.setBounds(632, 20, 44, 28); freeze.setBounds(700, 20, 120, 28);
        tabBtn[0].setBounds(290, 58, 100, 28); tabBtn[1].setBounds(396, 58, 100, 28);
        roomLb.setBounds(left, 108, 60, 28); roomBox.setBounds(left + 62, 108, 110, 28);
        syncLb.setBounds(left + 200, 108, 80, 28); syncBox.setBounds(left + 282, 108, 120, 28);
        irBtn.setBounds(left + 430, 108, 150, 28);
    }
private:
    static constexpr int soundIdx[10] = {0, 7, 18, 10, 8, 20, 19, 11, 15, 5};
    static constexpr int spaceIdx[12] = {2, 14, 9, 13, 12, 3, 1, 21, 22, 23, 4, 24};
    static constexpr int footIdx[3] = {16, 6, 17};

    void setTab(int tab) {
        for (int k : soundIdx) { sl[k].setVisible(tab == 0); lb[k].setVisible(tab == 0); }
        for (int k : spaceIdx) { sl[k].setVisible(tab == 1); lb[k].setVisible(tab == 1); }
        for (auto* c : std::initializer_list<juce::Component*>{&roomBox, &syncBox, &roomLb, &syncLb, &irBtn}) c->setVisible(tab == 1);
    }
    static juce::File userDir() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("FogAmp");
    }
    void refreshList() {
        box.clear(juce::dontSendNotification);
        for (int i = 0; i < numPresets; ++i) box.addItem(proc.getProgramName(i), i + 1);
        userFiles.clear();
        for (auto& f : userDir().findChildFiles(juce::File::findFiles, false, "*.fogpreset")) userFiles.push_back(f);
        if (!userFiles.empty()) {
            box.addSeparator(); box.addSectionHeading("My presets");
            for (size_t i = 0; i < userFiles.size(); ++i) box.addItem(userFiles[i].getFileNameWithoutExtension(), numPresets + 1 + (int)i);
        }
    }
    void askSave() {
        auto* w = new juce::AlertWindow("Save preset", "Name your preset", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor("name", "", "Name:");
        w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<FogEditor> safe(this);
        w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w](int r) {
            if (r != 1 || safe == nullptr) return;
            const auto nm = w->getTextEditorContents("name").trim();
            if (nm.isEmpty()) return;
            userDir().createDirectory();
            if (auto xml = safe->st.copyState().createXml())
                xml->writeTo(userDir().getChildFile(juce::File::createLegalFileName(nm) + ".fogpreset"));
            safe->refreshList();
        }), true);
    }
    void loadUser(const juce::File& f) {
        if (auto xml = juce::parseXML(f)) st.replaceState(juce::ValueTree::fromXml(*xml));
    }
    void randomise() {
        juce::Random rnd;
        for (int i = 0; i < N; ++i)
            if (i != 6 && i != 16 && i != 17 && i != 24)
                if (auto* par = st.getParameter(ids[i])) par->setValueNotifyingHost(rnd.nextFloat() * .75f);
        if (auto* par = st.getParameter("room")) par->setValueNotifyingHost((float)rnd.nextInt(5) / 4.f);
    }

    juce::AudioProcessor& proc;
    juce::AudioProcessorValueTreeState& st;
    std::atomic<float>& level;
    std::function<void(const juce::File&)> onIR;
    ColdLook look;
    float t = 0, fogLv = 0; int cur = 0;
    juce::ValueTree ab[2];
    std::vector<juce::File> userFiles;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComboBox box, roomBox, syncBox;
    juce::Label roomLb, syncLb;
    juce::TextButton tabBtn[2], saveBtn, randBtn, abBtn, irBtn;
    juce::ToggleButton freeze;
    std::array<juce::Slider, N> sl;
    std::array<juce::Label, N> lb;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, N> at;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> roomAt, syncAt;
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
        for (int i = 0; i < N; ++i)
            l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ids[i], 1}, names[i], 0.f, 1.f, *f[(size_t)i]));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"room", 1}, "Room", roomNames, 1));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"sync", 1}, "Echo Sync", syncNames, 0));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"freeze", 1}, "Freeze", false));
        return l;
    }
    void prepareToPlay(double sr, int maxBlock) override {
        dsp.prepare(sr);
        irBuf.setSize(2, std::max(maxBlock, 512));
        conv.prepare({sr, (juce::uint32)irBuf.getNumSamples(), 2});
        conv.reset();
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        const auto in = b.getMainInputChannelSet(), out = b.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::stereo() && (in == juce::AudioChannelSet::mono() || in == out);
    }
    void loadIR(const juce::File& f) {
        irPath = f.getFullPathName();
        conv.loadImpulseResponse(f, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::yes, 0);
        irLoaded = true;
    }
    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int n = buf.getNumSamples();
        if (getTotalNumInputChannels() == 1) buf.copyFrom(1, 0, buf, 0, 0, n);
        FogParams p; const auto f = fields(p);
        for (int i = 0; i < N; ++i) *f[(size_t)i] = state.getRawParameterValue(ids[i])->load();
        p.freeze = state.getRawParameterValue("freeze")->load() > .5f;
        p.room = (int)state.getRawParameterValue("room")->load();
        p.sync = (int)state.getRawParameterValue("sync")->load();
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto bpm = pos->getBpm()) p.bpm = (float)*bpm;
        float pk = dsp.process(buf.getWritePointer(0), buf.getWritePointer(1), n, p);
        if (irLoaded && p.irmix > .01f && n <= irBuf.getNumSamples()) {
            for (int c = 0; c < 2; ++c) irBuf.copyFrom(c, 0, buf, c, 0, n);
            juce::dsp::AudioBlock<float> blk(irBuf.getArrayOfWritePointers(), 2, (size_t)n);
            conv.process(juce::dsp::ProcessContextReplacing<float>(blk));
            for (int c = 0; c < 2; ++c) { buf.applyGain(c, 0, n, 1.f - p.irmix * .5f); buf.addFrom(c, 0, irBuf, c, 0, n, p.irmix); }
        }
        meter.store(std::max(pk, meter.load() * .85f));
    }
    juce::AudioProcessorEditor* createEditor() override {
        return new FogEditor(*this, state, meter, [this](const juce::File& f) { loadIR(f); });
    }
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
        for (int k = 0; k < N; ++k)
            if (auto* par = state.getParameter(ids[k])) par->setValueNotifyingHost(presets[i].v[k]);
        if (auto* par = state.getParameter("freeze")) par->setValueNotifyingHost(presets[i].freeze ? 1.f : 0.f);
        if (auto* par = state.getParameter("room")) par->setValueNotifyingHost((float)presets[i].room / 4.f);
        if (auto* par = state.getParameter("sync")) par->setValueNotifyingHost(0.f);
    }
    const juce::String getProgramName(int i) override { return (i >= 0 && i < numPresets) ? presets[i].name : ""; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& m) override {
        if (auto xml = state.copyState().createXml()) { xml->setAttribute("irPath", irPath); copyXmlToBinary(*xml, m); }
    }
    void setStateInformation(const void* data, int size) override {
        if (auto xml = getXmlFromBinary(data, size)) {
            state.replaceState(juce::ValueTree::fromXml(*xml));
            const auto path = xml->getStringAttribute("irPath");
            if (path.isNotEmpty() && juce::File(path).existsAsFile()) loadIR(juce::File(path));
        }
    }
private:
    juce::AudioProcessorValueTreeState state;
    FogDSP dsp;
    juce::dsp::Convolution conv;
    juce::AudioBuffer<float> irBuf;
    juce::String irPath;
    std::atomic<bool> irLoaded{false};
    std::atomic<float> meter{0.f};
    int current = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FogAmp(); }
