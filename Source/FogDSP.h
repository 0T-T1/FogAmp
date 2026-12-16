#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

struct FogParams { float drive=.3f, wobble=.4f, echo=.35f, fog=.5f, noise=.15f, tone=.45f, mix=.8f; };

struct Line {
    std::vector<float> b; int w = 0;
    void resize(int n) { b.assign((size_t)std::max(n, 4), 0.f); w = 0; }
    void push(float x) { b[(size_t)w] = x; w = (w + 1) % (int)b.size(); }
    float read(float d) const {               // d = samples back, interpolated
        const int n = (int)b.size();
        float p = (float)w - d; while (p < 0) p += (float)n;
        const int i = (int)p; const float f = p - (float)i;
        return b[(size_t)(i % n)] * (1 - f) + b[(size_t)((i + 1) % n)] * f;
    }
};

struct Comb {
    Line l; float lp = 0; int len = 4;
    void init(int n) { len = n; l.resize(n + 1); lp = 0; }
    float run(float x, float fb, float damp) {
        const float y = l.read((float)len);
        lp = y * (1 - damp) + lp * damp;
        l.push(x + lp * fb); return y;
    }
};

struct Allpass {
    Line l; int len = 4;
    void init(int n) { len = n; l.resize(n + 1); }
    float run(float x) { const float y = l.read((float)len); l.push(x + y * .5f); return y - x; }
};

class FogDSP {
public:
    void prepare(double rate) {
        sr = (float)rate;
        const int c[8] = {1116,1188,1277,1356,1422,1491,1557,1617}, a[4] = {556,441,341,225};
        for (int ch = 0; ch < 2; ++ch) {
            tape[ch].resize((int)(sr * .05f)); echoLine[ch].resize((int)(sr * .8f));
            for (int i = 0; i < 8; ++i) comb[ch][i].init((int)((c[i] + ch * 23) * sr / 44100));
            for (int i = 0; i < 4; ++i) ap[ch][i].init((int)((a[i] + ch * 23) * sr / 44100));
            toneLp[ch] = echoLp[ch] = 0;
        }
        wow = flutter = env = hiss = 0;
    }
    void process(float* L, float* R, int n, const FogParams& p) {
        const float tau = 6.2831853f;
        const float toneK = 1 - std::exp(-tau * (900 + p.tone * p.tone * 9000) / sr);
        const float gain = 1 + p.drive * 12;
        for (int s = 0; s < n; ++s) {
            const float in[2] = { L[s], R ? R[s] : L[s] };
            wow += .7f / sr; flutter += 5.3f / sr;
            if (wow >= 1) wow -= 1; if (flutter >= 1) flutter -= 1;
            env = std::max(std::fabs(in[0]), env * (1 - 3 / sr));
            seed = seed * 1664525u + 1013904223u;
            const float white = (float)(seed >> 8) / 8388608.f - 1;
            hiss += .25f * (white - hiss);
            const float crackle = (seed % 9000u) == 0 ? white * 6 : 0;
            const float dirt = (hiss + crackle) * p.noise * .08f * std::min(env * 8, 1.f);
            float wet[2];
            for (int ch = 0; ch < 2; ++ch) {
                const float d = std::tanh(in[ch] * gain + .2f * p.drive) - std::tanh(.2f * p.drive);
                tape[ch].push(d / (1 + p.drive * 2));
                const float ms = 8 + p.wobble * (3.f * std::sin(tau * wow + ch * 1.6f) + .25f * std::sin(tau * flutter));
                toneLp[ch] += toneK * (tape[ch].read(ms * .001f * sr) - toneLp[ch]);
                wet[ch] = toneLp[ch] + dirt;
            }
            const float e[2] = { echoLine[0].read(.43f * sr), echoLine[1].read(.57f * sr) };
            for (int ch = 0; ch < 2; ++ch) {          // dark ping-pong echo
                echoLp[ch] += .3f * (e[1 - ch] - echoLp[ch]);
                echoLine[ch].push(wet[ch] + echoLp[ch] * p.echo * .75f);
            }
            for (int ch = 0; ch < 2; ++ch) {
                const float x = wet[ch] + e[ch] * p.echo;
                float r = 0;
                for (auto& cb : comb[ch]) r += cb.run(x * .015f, .80f + p.fog * .17f, .45f);
                for (auto& al : ap[ch]) r = al.run(r);
                const float y = x * (1 - p.fog * .4f) + r * p.fog * 2.2f;
                const float out = in[ch] * (1 - p.mix) + std::tanh(y) * p.mix;
                if (ch == 0) L[s] = out; else if (R) R[s] = out;
            }
        }
    }
private:
    float sr = 44100, wow = 0, flutter = 0, env = 0, hiss = 0, toneLp[2]{}, echoLp[2]{};
    uint32_t seed = 1;
    Line tape[2], echoLine[2]; Comb comb[2][8]; Allpass ap[2][4];
};
