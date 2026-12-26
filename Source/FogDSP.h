#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

struct FogParams {
    float drive=.3f, wobble=.4f, echo=.35f, fog=.5f, noise=.15f, tone=.45f, mix=.8f,
          grit=.3f, swell=.5f, shimmer=.25f, squash=.4f,
          radio=0, reverse=0, sub=0, duck=0, tremor=0, inG=.5f, outG=.5f;
    bool freeze = false;
};

struct Line {
    std::vector<float> b; int w = 0;
    void resize(int n) { b.assign((size_t)std::max(n, 4), 0.f); w = 0; }
    void push(float x) { b[(size_t)w] = x; w = (w + 1) % (int)b.size(); }
    float read(float d) const {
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

// Delay-sweep pitch shifter. rate: -1 = octave up, +0.5 = octave down, +2 = reversed playback
struct Shift {
    Line l; float ph = 0, win = 1;
    void init(int n) { l.resize(n); ph = 0; win = (float)n * .9f; }
    float run(float x, float rate) {
        l.push(x); ph += rate / win; ph -= std::floor(ph);
        float b = ph + .5f; if (b >= 1) b -= 1;
        const float sa = std::sin(3.14159265f * ph), sb = std::sin(3.14159265f * b);
        return l.read(ph * win + 2) * sa * sa + l.read(b * win + 2) * sb * sb;
    }
};

class FogDSP {
public:
    void prepare(double rate) {
        sr = (float)rate;
        const int c[8] = {1116,1188,1277,1356,1422,1491,1557,1617}, a[4] = {556,441,341,225};
        for (int ch = 0; ch < 2; ++ch) {
            tape[ch].resize((int)(sr * .05f)); echoLine[ch].resize((int)(sr * .8f));
            up[ch].init((int)(sr * .07f)); down[ch].init((int)(sr * .09f)); rev[ch].init((int)(sr * .6f));
            for (int i = 0; i < 8; ++i) comb[ch][i].init((int)((c[i] + ch * 23) * sr / 44100));
            for (int i = 0; i < 4; ++i) ap[ch][i].init((int)((a[i] + ch * 23) * sr / 44100));
            toneLp[ch] = echoLp[ch] = held[ch] = cabLp[ch] = hpS[ch] = lpS[ch] = 0; hc[ch] = 0;
        }
        wow = flutter = env = hiss = cEnv = fEnv = sEnv = trem = 0; swellG = 1; refr = 0;
    }
    float process(float* L, float* R, int n, const FogParams& p) {   // returns block peak
        const float tau = 6.2831853f;
        const float toneK = 1 - std::exp(-tau * (900 + p.tone * p.tone * 9000) / sr);
        const float gain = 1 + p.drive * 12;
        const float cabK = 1 - std::exp(-tau * (7000 - p.grit * 4500) / sr);
        const float hk = 1 - std::exp(-tau * 350 / sr), lk = 1 - std::exp(-tau * 3200 / sr);
        const float ig = std::pow(10.f, (p.inG - .5f) * 1.2f), og = std::pow(10.f, (p.outG - .5f) * 1.2f);
        const float fb = p.freeze ? .9998f : .80f + p.fog * .17f, damp = p.freeze ? .15f : .45f;
        const float fogA = p.freeze ? std::max(p.fog, .7f) : p.fog;
        float peak = 0;
        for (int s = 0; s < n; ++s) {
            const float raw[2] = { L[s] * ig, (R ? R[s] : L[s]) * ig };
            const float x0 = .5f * (std::fabs(raw[0]) + std::fabs(raw[1]));
            fEnv += (x0 > fEnv ? 1 - std::exp(-1 / (.001f * sr)) : 1 - std::exp(-1 / (.03f * sr))) * (x0 - fEnv);
            sEnv += (x0 > sEnv ? 1 - std::exp(-1 / (.06f * sr)) : 1 - std::exp(-1 / (.12f * sr))) * (x0 - sEnv);
            if (refr > 0) --refr;
            else if (fEnv > sEnv * 1.8f + .01f) { swellG = 0; refr = (int)(.15f * sr); }
            swellG += (1 - swellG) / (sr * (.03f + p.swell * .7f));
            const float sg = 1 - p.swell * (1 - swellG * swellG);
            cEnv += (x0 > cEnv ? 1 - std::exp(-1 / (.005f * sr)) : 1 - std::exp(-1 / (.25f * sr))) * (x0 - cEnv);
            const float cg = (1 - p.squash * (1 - std::min(1.f, .08f / (cEnv + 1e-6f)))) * (1 + p.squash * 2) * sg;
            const float in[2] = { raw[0] * cg, raw[1] * cg };
            wow += .7f / sr; flutter += 5.3f / sr; trem += 4.5f / sr;
            if (wow >= 1) wow -= 1;
            if (flutter >= 1) flutter -= 1;
            if (trem >= 1) trem -= 1;
            const float tg = 1 - p.tremor * .5f * (1 + std::sin(tau * trem));
            env = std::max(std::fabs(in[0]), env * (1 - 3 / sr));
            const float dk = 1 - p.duck * std::min(1.f, env * 6);
            seed = seed * 1664525u + 1013904223u;
            const float white = (float)(seed >> 8) / 8388608.f - 1;
            hiss += .25f * (white - hiss);
            const float crackle = (seed % 9000u) == 0 ? white * 6 : 0;
            const float dirt = (hiss + crackle) * p.noise * .08f * std::min(env * 8, 1.f);
            float wet[2];
            for (int ch = 0; ch < 2; ++ch) {
                float d = std::tanh(in[ch] * gain + .2f * p.drive) - std::tanh(.2f * p.drive);
                if (p.grit > 0) {
                    float g = std::tanh(d * (1 + p.grit * 8) * 1.5f + .3f * p.grit);
                    if (++hc[ch] >= 1 + (int)(p.grit * p.grit * 6)) { hc[ch] = 0; held[ch] = g; }
                    cabLp[ch] += cabK * (held[ch] - cabLp[ch]);
                    d = cabLp[ch] / (1 + p.grit * .5f);
                }
                tape[ch].push(d / (1 + p.drive * 2));
                const float ms = 8 + p.wobble * (3.f * std::sin(tau * wow + ch * 1.6f) + .25f * std::sin(tau * flutter));
                toneLp[ch] += toneK * (tape[ch].read(ms * .001f * sr) - toneLp[ch]);
                wet[ch] = toneLp[ch] + dirt;
            }
            const float e[2] = { echoLine[0].read(.43f * sr), echoLine[1].read(.57f * sr) };
            for (int ch = 0; ch < 2; ++ch) {
                echoLp[ch] += .3f * (e[1 - ch] - echoLp[ch]);
                echoLine[ch].push(wet[ch] + echoLp[ch] * p.echo * .75f
                    + up[ch].run(echoLp[ch], -1.f) * p.shimmer * .5f
                    + down[ch].run(echoLp[ch], .5f) * p.sub * .5f);
            }
            for (int ch = 0; ch < 2; ++ch) {
                const float rv = rev[ch].run(wet[ch], 2.f);
                const float x = wet[ch] + e[ch] * p.echo * dk + rv * p.reverse * .8f;
                float r = 0;
                for (auto& cb : comb[ch]) r += cb.run(p.freeze ? 0.f : x * .015f, fb, damp);
                for (auto& al : ap[ch]) r = al.run(r);
                float y = (x * (1 - fogA * .4f) + r * fogA * 2.2f) * tg;
                if (p.radio > 0) {                       // old-radio band-pass
                    hpS[ch] += hk * (y - hpS[ch]);
                    lpS[ch] += lk * ((y - hpS[ch]) - lpS[ch]);
                    y = y * (1 - p.radio) + lpS[ch] * p.radio * 1.8f;
                }
                const float out = (raw[ch] * (1 - p.mix) + std::tanh(y) * p.mix) * og;
                peak = std::max(peak, std::fabs(out));
                if (ch == 0) L[s] = out; else if (R) R[s] = out;
            }
        }
        return peak;
    }
private:
    float cEnv = 0, fEnv = 0, sEnv = 0, swellG = 1, held[2]{}, cabLp[2]{}, hpS[2]{}, lpS[2]{}, trem = 0;
    int refr = 0, hc[2]{};
    Shift up[2], down[2], rev[2];
    float sr = 44100, wow = 0, flutter = 0, env = 0, hiss = 0, toneLp[2]{}, echoLp[2]{};
    uint32_t seed = 1;
    Line tape[2], echoLine[2]; Comb comb[2][8]; Allpass ap[2][4];
};
