#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "FogDSP.h"

static const int N = 26;
static const char* ids[N] = {"drive","wobble","echo","fog","noise","tone","mix","grit","swell","shimmer","squash",
    "radio","reverse","sub","duck","tremor","in","out","lofi","sweep","bloom","warp","haunt","siren","irmix","other"};
static const char* names[N] = {"Drive","Wobble","Echo","Fog","Noise","Tone","Mix","Grit","Swell","Shimmer","Squash",
    "Radio","Reverse","Sub","Duck","Tremor","In","Out","Lo-Fi","Sweep","Bloom","Warp","Haunt","Siren","IR Mix","Otherworld"};
static const juce::StringArray roomNames{"Room", "Hall", "Cave", "Tunnel", "Plate"};
static const juce::StringArray syncNames{"Free", "1/4", "1/8", "1/8 dotted", "1/2"};

static std::array<float*, N> fields(FogParams& p) {
    return {&p.drive,&p.wobble,&p.echo,&p.fog,&p.noise,&p.tone,&p.mix,&p.grit,&p.swell,&p.shimmer,&p.squash,
            &p.radio,&p.reverse,&p.sub,&p.duck,&p.tremor,&p.inG,&p.outG,&p.lofi,&p.sweep,&p.bloom,&p.warp,&p.haunt,&p.siren,&p.irmix,&p.other};
}

struct Preset { const char* name; float v[N]; bool freeze; int room; };
static const Preset presets[] = {
    {"Fog Town (sad)",  {.10f,.45f,.40f,.60f,.10f,.40f,.80f,.30f,.60f,.25f,.40f, 0,0,0,.2f,0,.5f,.5f, 0,0,.2f,.15f,.3f,.1f,0,0}, false, 1},
    {"Rusty World",     {.80f,.25f,.20f,.35f,.60f,.35f,.85f,.75f,.30f,.10f,.60f, .2f,0,0,0,0,.5f,.5f, .3f,.3f,0,.1f,.15f,0,0,.35f}, false, 3},
    {"Dream Distant",   {.15f,.70f,.60f,.85f,.20f,.30f,.80f,.20f,.70f,.50f,.30f, 0,.3f,.3f,.3f,0,.5f,.5f, 0,0,.4f,.35f,.5f,.25f,0,0}, false, 2},
    {"Radio Static",    {.35f,.55f,.25f,.40f,.70f,.50f,.90f,.50f,.30f,0,.50f, .85f,0,0,0,.3f,.5f,.5f, .45f,.2f,0,.2f,.2f,0,0,0}, false, 0},
    {"Nightmare Pad",   {.20f,.50f,.50f,.90f,.15f,.30f,.90f,.25f,.80f,.40f,.50f, 0,.5f,.5f,.5f,0,.5f,.5f, 0,0,.5f,.3f,.6f,.35f,0,.5f}, true, 2},
    {"Clean Haunt",     {0,.30f,.35f,.50f,.05f,.60f,.60f,0,.30f,.20f,.20f, 0,0,.1f,.3f,0,.5f,.5f, 0,0,.15f,.1f,.4f,.15f,0,0}, false, 4},
};
static const int numPresets = (int)(sizeof(presets) / sizeof(presets[0]));

static float hash2(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u; return (float)((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
static float vnoise(float x, float y) {
    const int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float fx = x - (float)xi, fy = y - (float)yi; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    const float a = hash2(xi, yi), b = hash2(xi + 1, yi), c2 = hash2(xi, yi + 1), d = hash2(xi + 1, yi + 1);
    const float top = a + (b - a) * fx, bot = c2 + (d - c2) * fx; return top + (bot - top) * fy;
}
static float fbm(float x, float y) { float v = 0, a = .5f; for (int o = 0; o < 4; ++o) { v += a * vnoise(x, y); x *= 2.03f; y *= 2.03f; a *= .5f; } return v; }

static juce::Font pickFont(std::initializer_list<const char*> opts, float h, int style) {
    static const juce::StringArray all = juce::Font::findAllTypefaceNames();
    for (auto* n : opts) if (all.contains(n)) return juce::Font(juce::FontOptions(juce::String(n), h, style));
    return juce::Font(juce::FontOptions(h, style));
}
static juce::Font typeFont(float h, int st = 0) { return pickFont({"Courier New", "Lucida Console", "American Typewriter", "Courier", "Consolas"}, h, st); }
static juce::Font serifFont(float h, int st = 0) { return pickFont({"Palatino Linotype", "Georgia", "Book Antiqua", "Baskerville", "Didot", "Times New Roman"}, h, st); }
static void drawSpaced(juce::Graphics& g, const juce::String& s, float x, float y, float spacing, const juce::Font& f) {
    g.setFont(f);
    for (auto ch : s) {
        const auto str = juce::String::charToString(ch);
        g.drawText(str, juce::Rectangle<float>(x, y, 90.f, f.getHeight() * 1.4f), juce::Justification::topLeft, false);
        x += f.getStringWidthFloat(str) + spacing;
    }
}
static float spacedWidth(const juce::String& s, float spacing, const juce::Font& f) {
    float w = 0; for (auto ch : s) w += f.getStringWidthFloat(juce::String::charToString(ch)) + spacing; return w - spacing;
}

struct FogLook : juce::LookAndFeel_V4 {
    float other = 0;
    juce::Colour pal(juce::uint32 fog, juce::uint32 rust) const { return juce::Colour(fog).interpolatedWith(juce::Colour(rust), other); }
    FogLook() {
        const juce::Colour txt(0xffc9c4bc), bg(0xff12161a), edge(0xff3d4a53);
        setColour(juce::ComboBox::textColourId, txt);
        setColour(juce::PopupMenu::backgroundColourId, bg);      setColour(juce::PopupMenu::textColourId, txt);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff3a2a24));
        setColour(juce::PopupMenu::headerTextColourId, juce::Colour(0xff7f8f99));
        setColour(juce::TextButton::textColourOffId, txt);       setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xff8f9ca5));
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::AlertWindow::backgroundColourId, bg);    setColour(juce::AlertWindow::textColourId, txt);
        setColour(juce::AlertWindow::outlineColourId, edge);
        setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0b0f12));
        setColour(juce::TextEditor::textColourId, txt);          setColour(juce::TextEditor::outlineColourId, edge);
    }
    juce::Font getLabelFont(juce::Label&) override { return typeFont(12.f); }
    juce::Font getComboBoxFont(juce::ComboBox&) override { return typeFont(13.f); }
    juce::Font getPopupMenuFont() override { return typeFont(14.f); }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return typeFont(13.f, juce::Font::bold); }

    void plate(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool hi, bool down) {
        const auto acc = pal(0xffa9c4d4, 0xffd9643a);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2b3339), r.getX(), r.getY(), juce::Colour(0xff0f1316), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 2.f);
        if (on) { g.setColour(acc.withAlpha(.13f)); g.fillRoundedRectangle(r, 2.f); }
        g.setColour((on ? acc : pal(0xff46535c, 0xff6b4033)).withAlpha(hi ? 1.f : .85f));
        g.drawRoundedRectangle(r, 2.f, on ? 1.6f : 1.f);
        g.setColour(juce::Colours::white.withAlpha(.06f)); g.drawLine(r.getX() + 2, r.getY() + 1.5f, r.getRight() - 2, r.getY() + 1.5f);
        if (down) { g.setColour(juce::Colours::black.withAlpha(.3f)); g.fillRoundedRectangle(r, 2.f); }
    }
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hi, bool down) override {
        plate(g, b.getLocalBounds().toFloat().reduced(1.f), b.getToggleState(), hi, down);
    }
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool hi, bool down) override {
        const auto r = b.getLocalBounds().toFloat().reduced(1.f);
        const bool on = b.getToggleState(); const auto acc = pal(0xffa9c4d4, 0xffd9643a);
        plate(g, r, on, hi, down);
        const float cx = r.getX() + 18, cy = r.getCentreY();
        if (on) { g.setColour(acc.withAlpha(.3f)); g.fillEllipse(cx - 9, cy - 9, 18, 18); }
        g.setColour(on ? acc : juce::Colour(0xff2a3238)); g.fillEllipse(cx - 5, cy - 5, 10, 10);
        g.setColour(juce::Colour(0xff0a0d0f)); g.drawEllipse(cx - 5, cy - 5, 10, 10, 1.f);
        g.setColour(juce::Colour(0xffc9c4bc)); g.setFont(typeFont(14.f, juce::Font::bold));
        g.drawText(b.getButtonText(), r.withTrimmedLeft(32), juce::Justification::centredLeft, false);
    }
    void drawComboBox(juce::Graphics& g, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override {
        plate(g, juce::Rectangle<float>(0.f, 0.f, (float)w, (float)h).reduced(1.f), false, false, down);
        juce::Path a; const float cx = (float)w - 16.f, cy = (float)h * .5f;
        a.addTriangle(cx - 5, cy - 2, cx + 5, cy - 2, cx, cy + 4);
        g.setColour(pal(0xffa9c4d4, 0xffd9643a)); g.fillPath(a);
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override {
        const auto r = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(4.f);
        const auto c = r.getCentre(); const float rad = std::min(r.getWidth(), r.getHeight()) / 2;
        const auto acc = pal(0xffb8d4e6, 0xffe0693c), dim = pal(0xff29333a, 0xff3b211b);
        auto dir = [](float ang) { return juce::Point<float>(std::sin(ang), -std::cos(ang)); };
        for (int i = 0; i < 21; ++i) {                       // etched scale
            const float tp = (float)i / 20.f, ang = a0 + tp * (a1 - a0);
            const auto p1 = c + dir(ang) * (rad * .80f), p2 = c + dir(ang) * (rad * (i % 5 == 0 ? 1.f : .94f));
            if (tp <= pos + .001f) {
                g.setColour(acc.withAlpha(.25f)); g.drawLine(p1.x, p1.y, p2.x, p2.y, 5.f);
                g.setColour(acc); g.drawLine(p1.x, p1.y, p2.x, p2.y, 2.f);
            } else { g.setColour(dim); g.drawLine(p1.x, p1.y, p2.x, p2.y, 2.f); }
        }
        const float kr = rad * .66f;
        g.setColour(juce::Colours::black.withAlpha(.5f)); g.fillEllipse(c.x - kr - 2, c.y - kr + 3, kr * 2 + 4, kr * 2 + 2);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff535d64), c.x - kr * .5f, c.y - kr * .6f, juce::Colour(0xff0f1316), c.x + kr, c.y + kr, true));
        g.fillEllipse(c.x - kr, c.y - kr, kr * 2, kr * 2);
        juce::Random rnd(42);
        for (int k = 0; k < 16; ++k) {                       // rust speckle
            const float ra = rnd.nextFloat() * 6.2832f, rd = std::sqrt(rnd.nextFloat()) * kr * .92f, sz = 1.f + rnd.nextFloat() * 3.f;
            g.setColour(juce::Colour(0xff7a3a1c).withAlpha(.12f + .3f * other + rnd.nextFloat() * .15f));
            g.fillEllipse(c.x + std::cos(ra) * rd, c.y + std::sin(ra) * rd, sz, sz);
        }
        g.setColour(juce::Colour(0xff050708)); g.drawEllipse(c.x - kr, c.y - kr, kr * 2, kr * 2, 1.5f);
        g.setColour(juce::Colours::white.withAlpha(.08f)); g.drawEllipse(c.x - kr + 2, c.y - kr + 2, kr * 2 - 4, kr * 2 - 4, 1.f);
        const auto d = dir(a0 + pos * (a1 - a0));
        g.setColour(juce::Colour(0xffe6e0d4));
        const auto s1 = c + d * (kr * .28f), e1 = c + d * (kr * .52f), s2 = c + d * (kr * .6f), e2 = c + d * (kr * .9f);
        g.drawLine(s1.x, s1.y, e1.x, e1.y, 3.f); g.drawLine(s2.x, s2.y, e2.x, e2.y, 3.f);   // chipped paint
        g.setColour(juce::Colour(0xff0b0e10)); g.fillEllipse(c.x - kr * .12f, c.y - kr * .12f, kr * .24f, kr * .24f);
    }
};

class FogEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    static constexpr int W = 900, H = 620;
    FogEditor(juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& s, std::atomic<float>& meter,
              std::function<void(const juce::File&)> irCb)
        : AudioProcessorEditor(&p), proc(p), st(s), level(meter), onIR(std::move(irCb)) {
        setLookAndFeel(&look);
        for (int i = 0; i < N; ++i) {
            sl[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            sl[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
            sl[i].setNumDecimalPlacesToDisplay(2);
            if (i == 16 || i == 17) sl[i].textFromValueFunction = [](double v) { return juce::String((v - .5) * 24, 1) + " dB"; };
            addAndMakeVisible(sl[i]);
            at[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(s, ids[i], sl[i]);
        }
        roomBox.addItemList(roomNames, 1); syncBox.addItemList(syncNames, 1);
        roomAt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(s, "room", roomBox);
        syncAt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(s, "sync", syncBox);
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
        for (auto* c : std::initializer_list<juce::Component*>{&roomBox, &syncBox, &irBtn}) addChildComponent(c);
        freeze.setButtonText("FREEZE");
        freezeAt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(s, "freeze", freeze);
        const char* tn[2] = {"SOUND", "SPACE"};
        for (int t2 = 0; t2 < 2; ++t2) {
            tabBtn[t2].setButtonText(tn[t2]); tabBtn[t2].setClickingTogglesState(true);
            tabBtn[t2].setRadioGroupId(1001); tabBtn[t2].onClick = [this, t2] { setTab(t2); };
            addAndMakeVisible(tabBtn[t2]);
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
        buildTextures();
        setSize(W, H);
        setTab(0);
        startTimerHz(30);
    }
    ~FogEditor() override { stopTimer(); setLookAndFeel(nullptr); }

    void timerCallback() override {
        t += .033f;
        fogLv += (std::min(1.f, level.load()) - fogLv) * .12f;
        otherS += ((float)sl[25].getValue() - otherS) * .08f; look.other = otherS;
        if (flick > 0) { --flick; flickA = .3f + .7f * rnd.nextFloat(); }
        else { flickA = 1.f; if (rnd.nextInt(200) == 0) flick = 4 + rnd.nextInt(8); }
        if ((++frameNo & 1) == 0) grainIdx = rnd.nextInt(4);
        repaint();
    }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat(); const float o = otherS;
        g.setGradientFill(juce::ColourGradient(look.pal(0xff151b20, 0xff1f100c), 0, 0, look.pal(0xff0a0d0f, 0xff0b0504), 0, b.getHeight(), false));
        g.fillAll();
        const float a = .05f + .22f * std::sqrt(fogLv) + .05f * o;
        for (int i = 0; i < 6; ++i) {
            const float fi = (float)i;
            const float cx = b.getWidth() * (.5f + .45f * std::sin(t * (.11f + .03f * fi) + fi * 1.9f));
            const float cy = b.getHeight() * (.5f + .4f * std::cos(t * (.09f + .025f * fi) + fi * 2.7f));
            g.setGradientFill(juce::ColourGradient(look.pal(0xff8fa8b8, 0xffb04a2c).withAlpha(a), cx, cy,
                                                   juce::Colours::transparentBlack, cx + 320.f, cy, true));
            g.fillRect(b);
        }
        g.setOpacity(.4f + .6f * o); g.drawImageAt(stains, 0, 0); g.setOpacity(1.f);
        g.setColour(juce::Colour(0xff8a1c10).withAlpha(o * (.04f + .04f * std::sin(t * 2.3f)))); g.fillRect(b);
        // title
        const auto tf = serifFont(46.f, juce::Font::bold);
        const float tw = spacedWidth("FOGAMP", 14.f, tf);
        g.setColour(look.pal(0xffc3d6e2, 0xffe0693c).withAlpha(.18f * flickA)); drawSpaced(g, "FOGAMP", 31.f, 13.f, 14.f, tf);
        g.setColour(look.pal(0xffc3d6e2, 0xffe0693c).withAlpha(flickA)); drawSpaced(g, "FOGAMP", 30.f, 12.f, 14.f, tf);
        g.setColour(look.pal(0xff6f8493, 0xff9a604b)); g.setFont(typeFont(12.f));
        g.drawText("heard through the static", 32, 70, (int)tw, 18, juce::Justification::centredLeft);
        drawDial(g, juce::Rectangle<float>(740.f, 16.f, 126.f, 66.f), std::min(1.f, level.load()));
        // knob names
        g.setColour(look.pal(0xffc9c4bc, 0xffe2c9b4));
        for (int i = 0; i < N; ++i) {
            if (!sl[i].isVisible()) continue;
            if (i == 25) {
                const auto of = serifFont(17.f, juce::Font::bold);
                g.setColour(look.pal(0xffc3d6e2, 0xffe0693c));
                drawSpaced(g, "OTHERWORLD", (float)nameR[i].getCentreX() - spacedWidth("OTHERWORLD", 4.f, of) * .5f, (float)nameR[i].getY(), 4.f, of);
                g.setColour(look.pal(0xffc9c4bc, 0xffe2c9b4));
            } else { g.setFont(typeFont(13.f, juce::Font::bold)); g.drawText(juce::String(names[i]).toUpperCase(), nameR[i], juce::Justification::centred, false); }
        }
    }
    void paintOverChildren(juce::Graphics& g) override {
        g.drawImageAt(frame, 0, 0);
        g.drawImageAt(grain[grainIdx], 0, 0);
    }
    void resized() override {
        const int cw = 140, ch = 140, left = (W - 6 * cw) / 2;
        auto place = [&](int idx, int x, int y, int w, int h) { nameR[idx] = {x, y, w, 20}; sl[idx].setBounds(x, y + 20, w, h - 20); };
        for (int k = 0; k < 10; ++k) place(soundIdx[k], left + (k % 6) * cw, 148 + (k / 6) * ch, cw, ch);
        for (int k = 0; k < 12; ++k) place(spaceIdx[k], left + (k % 6) * cw, 148 + (k / 6) * ch, cw, ch);
        const int fl = (W - 5 * 150) / 2, cell[4] = {0, 1, 2, 4};
        for (int k = 0; k < 4; ++k) place(footIdx[k], fl + cell[k] * 150, footIdx[k] == 25 ? 438 : 448, 150, footIdx[k] == 25 ? 176 : 116);
        freeze.setBounds(fl + 3 * 150 + 15, 502, 120, 38);
        box.setBounds(330, 22, 200, 28); saveBtn.setBounds(538, 22, 52, 28); randBtn.setBounds(596, 22, 52, 28); abBtn.setBounds(654, 22, 40, 28);
        tabBtn[0].setBounds(330, 60, 100, 28); tabBtn[1].setBounds(436, 60, 100, 28);
        roomBox.setBounds(left, 106, 120, 28); syncBox.setBounds(left + 134, 106, 130, 28); irBtn.setBounds(left + 278, 106, 150, 28);
    }
private:
    static constexpr int soundIdx[10] = {0, 7, 18, 10, 8, 20, 19, 11, 15, 5};
    static constexpr int spaceIdx[12] = {2, 14, 9, 13, 12, 3, 1, 21, 22, 23, 4, 24};
    static constexpr int footIdx[4] = {16, 6, 25, 17};

    void buildTextures() {
        stains = juce::Image(juce::Image::ARGB, W, H, true);
        {
            juce::Image::BitmapData bd(stains, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                const float nx = (float)x / W, ny = (float)y / H;
                const float edge = std::min(std::min(nx, 1 - nx), std::min(ny, 1 - ny)) * 2.f;
                const float n = fbm((float)x * .012f, (float)y * .012f), m = fbm((float)x * .05f + 50, (float)y * .05f + 50);
                float amt = std::max(0.f, n * 1.25f - .42f - edge * .55f); amt = std::min(1.f, amt * 2.2f) * (.6f + .4f * m);
                float streak = std::max(0.f, vnoise((float)x * .09f, (float)y * .004f) - .62f) * 2.2f * (1.f - ny * .6f) * (edge < .5f ? 1.f : .3f);
                const float al = std::min(1.f, amt + streak * .5f) * .6f;
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(.35f + .25f * m, .15f + .1f * m, .08f, al));
            }
        }
        frame = juce::Image(juce::Image::ARGB, W, H, true);
        {
            juce::Graphics fg(frame);
            fg.setColour(juce::Colours::white.withAlpha(.03f));
            for (float k = -(float)H; k < (float)W; k += 34.f) { fg.drawLine(k, 0, k + (float)H, (float)H, 1.f); fg.drawLine(k + (float)H, 0, k, (float)H, 1.f); }
            juce::Random r(11);
            for (int i = 0; i < 45; ++i) {
                const float x = r.nextFloat() * W, y = r.nextFloat() * H, ang = r.nextFloat() * 6.28f, len = 15.f + r.nextFloat() * 100.f;
                fg.setColour(juce::Colours::white.withAlpha(.02f + r.nextFloat() * .05f));
                fg.drawLine(x, y, x + std::cos(ang) * len, y + std::sin(ang) * len, .8f);
            }
            fg.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, W * .5f, H * .5f, juce::Colours::black.withAlpha(.72f), 0, 0, true));
            fg.fillRect(0, 0, W, H);
            fg.setColour(juce::Colour(0xff050708)); fg.drawRect(0, 0, W, H, 3);
            fg.setColour(juce::Colour(0xff3a444b).withAlpha(.6f)); fg.drawRect(6, 6, W - 12, H - 12, 1);
            fg.setColour(juce::Colour(0xff39434a)); fg.drawLine(30.f, 100.f, W - 30.f, 100.f, 1.f); fg.drawLine(30.f, 436.f, W - 30.f, 436.f, 1.f);
            fg.setColour(juce::Colours::black.withAlpha(.6f)); fg.drawLine(30.f, 101.f, W - 30.f, 101.f, 1.f); fg.drawLine(30.f, 437.f, W - 30.f, 437.f, 1.f);
            auto rivet = [&](float x, float y) {
                fg.setColour(juce::Colours::black.withAlpha(.6f)); fg.fillEllipse(x - 5, y - 4, 10, 10);
                fg.setGradientFill(juce::ColourGradient(juce::Colour(0xff6a757c), x - 2, y - 3, juce::Colour(0xff161b1f), x + 4, y + 4, true));
                fg.fillEllipse(x - 4, y - 4, 8, 8);
            };
            for (float x : {18.f, (float)W - 18.f}) for (float y : {18.f, (float)H - 18.f}) rivet(x, y);
            for (float x = 90.f; x < (float)W - 60.f; x += 120.f) { rivet(x, 100.f); rivet(x, 436.f); }
        }
        for (int k = 0; k < 4; ++k) {
            grain[k] = juce::Image(juce::Image::ARGB, W, H, true);
            juce::Graphics gg(grain[k]); juce::Random r(100 + k);
            for (int i = 0; i < 2800; ++i) {
                gg.setColour((r.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha(r.nextFloat() * .10f));
                gg.fillRect(r.nextInt(W), r.nextInt(H), 1 + r.nextInt(2), 1);
            }
        }
    }
    void drawDial(juce::Graphics& g, juce::Rectangle<float> r, float lv) {
        g.setColour(juce::Colour(0xff0a0d10)); g.fillRoundedRectangle(r, 3.f);
        g.setGradientFill(juce::ColourGradient(look.pal(0xff1c2328, 0xff2a1710), r.getX(), r.getY(), juce::Colour(0xff0a0d10), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r.reduced(2.f), 2.f);
        g.setColour(look.pal(0xff46535c, 0xff6b4033)); g.drawRoundedRectangle(r, 3.f, 1.5f);
        const juce::Point<float> piv(r.getCentreX(), r.getBottom() - 8.f); const float len = r.getHeight() - 20.f;
        for (int i = 0; i <= 8; ++i) {
            const float ang = -1.f + (float)i * .25f; const juce::Point<float> d(std::sin(ang), -std::cos(ang));
            const auto p1 = piv + d * (len * .78f), p2 = piv + d * (len * (i % 2 ? .9f : 1.f));
            g.setColour(i >= 7 ? juce::Colour(0xffc0584a) : juce::Colour(0xff9aa8b0)); g.drawLine(p1.x, p1.y, p2.x, p2.y, 1.2f);
        }
        const float na = -1.f + 2.f * lv; const juce::Point<float> nd(std::sin(na), -std::cos(na)), tip = piv + nd * (len * .96f);
        g.setColour(look.pal(0xffd8e6ee, 0xffe0693c)); g.drawLine(piv.x, piv.y, tip.x, tip.y, 1.6f);
        g.setColour(juce::Colour(0xff050708)); g.fillEllipse(piv.x - 4, piv.y - 4, 8, 8);
    }
    void setTab(int tab) {
        for (int k : soundIdx) sl[k].setVisible(tab == 0);
        for (int k : spaceIdx) sl[k].setVisible(tab == 1);
        for (auto* c : std::initializer_list<juce::Component*>{&roomBox, &syncBox, &irBtn}) c->setVisible(tab == 1);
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
    void loadUser(const juce::File& f) { if (auto xml = juce::parseXML(f)) st.replaceState(juce::ValueTree::fromXml(*xml)); }
    void randomise() {
        juce::Random r2;
        for (int i = 0; i < N; ++i)
            if (i != 6 && i != 16 && i != 17 && i != 24 && i != 25)
                if (auto* par = st.getParameter(ids[i])) par->setValueNotifyingHost(r2.nextFloat() * .75f);
        if (auto* par = st.getParameter("room")) par->setValueNotifyingHost((float)r2.nextInt(5) / 4.f);
    }

    juce::AudioProcessor& proc;
    juce::AudioProcessorValueTreeState& st;
    std::atomic<float>& level;
    std::function<void(const juce::File&)> onIR;
    FogLook look;
    float t = 0, fogLv = 0, otherS = 0, flickA = 1.f; int cur = 0, flick = 0, frameNo = 0, grainIdx = 0;
    juce::Random rnd;
    juce::Image stains, frame, grain[4];
    juce::Rectangle<int> nameR[N];
    juce::ValueTree ab[2];
    std::vector<juce::File> userFiles;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComboBox box, roomBox, syncBox;
    juce::TextButton tabBtn[2], saveBtn, randBtn, abBtn, irBtn;
    juce::ToggleButton freeze;
    std::array<juce::Slider, N> sl;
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
