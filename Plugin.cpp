#include <JuceHeader.h>
using APVTS = juce::AudioProcessorValueTreeState;

static const char* NAMES[10] = { "Plate", "Room", "Hall", "Chamber", "Shimmer",
                                 "Stereo Spread", "Analog", "Digital", "Lo-Fi", "Ping Pong" };
static const juce::StringArray DIVS { "Free", "1/1", "1/2", "1/4", "1/4 puntillo", "1/4 tresillo",
                                      "1/8", "1/8 puntillo", "1/8 tresillo", "1/16", "Slap 110 ms" };
static const double BEATS[10] = { 0, 4, 2, 1, 1.5, 2.0 / 3, .5, .75, 1.0 / 3, .25 };
enum { ON, LVL, PAR, LC, HC, WID, DKON, DUCK, PRE, DIV, TIM, RVB, COUNT };
static const char* KEY[COUNT] = { "on","lvl","par","lc","hc","wid","dkon","duck","pre","div","tim","rvb" };

static APVTS::ParameterLayout layout()
{
    APVTS::ParameterLayout l;
    auto f = [&](juce::String id, float lo, float hi, float def, float skew = 1.f) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, id,
              juce::NormalisableRange<float>(lo, hi, 0.f, skew), def)); };
    auto b = [&](juce::String id, bool def) {
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id, 1}, id, def)); };
    const float lc[10] = { 250,200,220,200,300, 150,200,120,250,200 };
    const float hc[10] = { 11000,8000,7500,9000,12000, 6000,5000,12000,3500,8000 };
    const float pre[5] = { 30,8,45,25,0 };
    const int div[5] = { 3,3,3,3,3 };
    for (int i = 0; i < 10; ++i) {
        juce::String n(i);
        b("on" + n, true);
        f("lvl" + n, 0, 1, i == 0 ? .22f : i == 7 ? .15f : 0.f);
        f("par" + n, 0, 1, i < 5 ? .45f : i == 5 ? .08f : .3f);
        f("lc" + n, 20, 1000, lc[i], .5f);
        f("hc" + n, 1000, 20000, hc[i], .4f);
        f("wid" + n, 0, 1, .6f);
        b("dkon" + n, true);
        f("duck" + n, 0, 1, i == 0 ? .2f : i < 5 ? .55f : .65f);
        if (i < 5) f("pre" + n, 0, 200, pre[i], .6f);
        else {
            l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"div" + n, 1}, "div" + n, DIVS, div[i - 5]));
            f("tim" + n, 20, 2000, 350, .5f);
            f("rvb" + n, 0, 1, .15f);
        }
    }
    f("in", -24, 12, 0); f("rvol", -24, 6, 0); f("dvol", -24, 6, 0); f("ceil", -12, 0, -1); f("rsend", 0, 1, 1); f("dsend", 0, 1, 1);
    b("vox", true); f("vhp", 20, 300, 80); f("comp", 0, 1, .35f); f("deess", 0, 1, .35f); f("air", 0, 8, 2);
    f("dry", 0, 1, 1); f("thr", -60, 0, -30); f("rel", 50, 1000, 250); f("out", -24, 12, 0); b("lim", true);
    return l;
}

// Reverb FDN de 8 lineas con difusion de entrada y modulacion
struct FDN {
    std::vector<float> line[8], ap[4];
    int w[8] = {}, aw[4] = {};
    float len[8] = {}, g[8] = {}, lp[8] = {}, damp = .3f, phase = 0, inc = 0;
    void prepare(double sr, float size) {
        const float ms[8] = { 29.7f,37.1f,41.1f,43.7f,53.f,59.9f,67.7f,73.3f };
        const float am[4] = { 4.7f,3.6f,12.7f,9.3f };
        for (int i = 0; i < 8; ++i) { len[i] = (float) (ms[i] * size * .001 * sr);
            line[i].assign((size_t) len[i] + 32, 0.f); w[i] = 0; lp[i] = 0; }
        for (int i = 0; i < 4; ++i) { ap[i].assign((size_t) (am[i] * .001 * sr) + 1, 0.f); aw[i] = 0; }
        inc = (float) (0.7 * 6.283185 / sr);
    }
    void set(double sr, float rt60, float d) {
        damp = d;
        for (int i = 0; i < 8; ++i) g[i] = std::pow(10.f, -3.f * len[i] / (float) (rt60 * sr));
    }
    void tick(float x, float& L, float& R) {
        for (int i = 0; i < 4; ++i) {
            const float d = ap[i][(size_t) aw[i]], v = x + .65f * d;
            ap[i][(size_t) aw[i]] = v; x = d - .65f * v;
            aw[i] = (aw[i] + 1) % (int) ap[i].size();
        }
        phase += inc; if (phase > 6.283185f) phase -= 6.283185f;
        float y[8];
        for (int i = 0; i < 8; ++i) {
            const int size = (int) line[i].size();
            float pos = (float) w[i] - len[i] - 6.f * std::sin(phase + i * .785f);
            while (pos < 0) pos += (float) size;
            const int a = (int) pos % size; const float frac = pos - std::floor(pos);
            const float s = line[i][(size_t) a] * (1 - frac) + line[i][(size_t) ((a + 1) % size)] * frac;
            lp[i] = s + damp * (lp[i] - s);
            y[i] = lp[i] * g[i];
        }
        L = .35f * (y[0] - y[1] + y[2] - y[3] + y[4] - y[5] + y[6] - y[7]);
        R = .35f * (y[0] + y[1] - y[2] - y[3] + y[4] + y[5] - y[6] - y[7]);
        for (int h = 1; h < 8; h *= 2)
            for (int i = 0; i < 8; i += h * 2)
                for (int j = i; j < i + h; ++j) { const float a = y[j], b = y[j + h]; y[j] = a + b; y[j + h] = a - b; }
        for (int i = 0; i < 8; ++i) {
            line[i][(size_t) w[i]] = x + y[i] * .353553f;
            w[i] = (w[i] + 1) % (int) line[i].size();
        }
    }
};

class AtmosVox : public juce::AudioProcessor
{
public:
    APVTS apvts { *this, nullptr, "state", layout() };
    AtmosVox() : AudioProcessor(BusesProperties()
        .withInput("In", juce::AudioChannelSet::stereo(), true)
        .withOutput("Out", juce::AudioChannelSet::stereo(), true)) {
        for (int i = 0; i < 10; ++i)
            for (int k = 0; k < COUNT; ++k)
                P[i][k] = apvts.getRawParameterValue(KEY[k] + juce::String(i));
        const char* id[16] = { "rsend","dsend","vox","vhp","comp","deess","air","dry","thr","rel","out","lim","in","rvol","dvol","ceil" };
        for (int i = 0; i < 16; ++i) G[i] = apvts.getRawParameterValue(id[i]);
    }
    enum { RSEND, DSEND, VOX, VHP, COMP, DEESS, AIR, DRY, THR, REL, OUTG, LIM, IN, RVOL, DVOL, CEIL };
    std::atomic<float> reduction { 0.f };

    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        auto in = b.getMainInputChannelSet();
        return b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }
    void prepareToPlay(double rate, int) override {
        sr = rate;
        const float size[5] = { .7f, .45f, 1.4f, .9f, 1.5f };
        juce::dsp::ProcessSpec spec { sr, 512, 2 };
        for (int i = 0; i < 5; ++i) {
            rev[i].prepare(sr, size[i]);
            pre[i].setMaximumDelayInSamples((int) (sr * .25)); pre[i].prepare(spec);
            dl[i].setMaximumDelayInSamples((int) (sr * 6.0)); dl[i].prepare(spec);
            curTime[i] = (float) (.3 * sr); curSpread[i] = 0;
        }
        dRev.prepare(sr, .9f);
        for (auto& m : filt) for (auto& c : m) for (auto& x : c) x.reset();
        for (int c = 0; c < 2; ++c) { vhpF[c].reset(); sibF[c].reset(); airF[c].reset(); }
        env = cEnv = sEnv = wow = 0; limGain = 1;
        for (auto& g : lastGain) g = 0;
    }
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (getTotalNumInputChannels() == 1) buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm()) bpm = juce::jmax(40.0, *b);
        for (int s = 0; s < buffer.getNumSamples(); s += 512)
            chunk(buffer.getWritePointer(0) + s, buffer.getWritePointer(1) + s,
                  juce::jmin(512, buffer.getNumSamples() - s), bpm);
    }

    float coef(double ms) const { return (float) std::exp(-1.0 / (ms * .001 * sr)); }

    // Cadena de voz: corte de graves, de-esser, compresor y aire
    void voice(float* L, float* R, int n) {
        if (G[VOX]->load() < .5f) return;
        float* ch[2] = { L, R };
        const float comp = G[COMP]->load(), dee = G[DEESS]->load();
        for (int c = 0; c < 2; ++c) {
            vhpF[c].setCoefficients(juce::IIRCoefficients::makeHighPass(sr, G[VHP]->load()));
            sibF[c].setCoefficients(juce::IIRCoefficients::makeHighPass(sr, 5500.0));
            airF[c].setCoefficients(juce::IIRCoefficients::makeHighShelf(sr, 10000.0, .707,
                                    juce::Decibels::decibelsToGain(G[AIR]->load())));
        }
        const float att = coef(8), rel = coef(120), sAtt = coef(1), sRel = coef(60);
        const float cThr = -12.f - 18.f * comp, slope = 1.f - 1.f / (1.f + 3.f * comp);
        const float makeup = juce::Decibels::decibelsToGain(6.f * comp);
        for (int s = 0; s < n; ++s) {
            float x[2], sib[2];
            for (int c = 0; c < 2; ++c) { x[c] = vhpF[c].processSingleSampleRaw(ch[c][s]); sib[c] = sibF[c].processSingleSampleRaw(x[c]); }
            const float sp = juce::jmax(std::abs(sib[0]), std::abs(sib[1]));
            sEnv = sp + (sp > sEnv ? sAtt : sRel) * (sEnv - sp);
            const float over = juce::jmax(0.f, juce::Decibels::gainToDecibels(sEnv) + 30.f);
            const float cut = 1.f - juce::Decibels::decibelsToGain(-juce::jmin(12.f, over) * dee);
            for (int c = 0; c < 2; ++c) x[c] -= sib[c] * cut;
            const float p = juce::jmax(std::abs(x[0]), std::abs(x[1]));
            cEnv = p + (p > cEnv ? att : rel) * (cEnv - p);
            const float gr = juce::jmax(0.f, juce::Decibels::gainToDecibels(cEnv) - cThr) * slope;
            const float gain = juce::Decibels::decibelsToGain(-gr) * makeup;
            for (int c = 0; c < 2; ++c) ch[c][s] = airF[c].processSingleSampleRaw(x[c] * gain);
        }
    }

    void filters(int i, float* a, float* b, int n) {
        const auto hp = juce::IIRCoefficients::makeHighPass(sr, P[i][LC]->load());
        const auto lp = juce::IIRCoefficients::makeLowPass(sr, juce::jmin((double) P[i][HC]->load(), sr * .45));
        float* ch[2] = { a, b };
        for (int c = 0; c < 2; ++c) {
            filt[i][c][0].setCoefficients(hp); filt[i][c][1].setCoefficients(lp);
            filt[i][c][0].processSamples(ch[c], n); filt[i][c][1].processSamples(ch[c], n);
        }
    }

    float octave(float x) {
        const float win = (float) juce::jmin(16000.0, sr * .06);
        shift[(size_t) shiftW] = x;
        shiftPh += 1.f / win; if (shiftPh >= 1.f) shiftPh -= 1.f;
        float out = 0;
        for (int k = 0; k < 2; ++k) {
            const float ph = std::fmod(shiftPh + .5f * k, 1.f);
            const int r = (shiftW - (int) ((1.f - ph) * win) + 16384) % 16384;
            const float w = std::sin(ph * 3.14159265f);
            out += shift[(size_t) r] * w * w;
        }
        shiftW = (shiftW + 1) % 16384;
        return out;
    }

    // ancho + nivel + ducking y suma a la mezcla
    void mixIn(int i, const float* a, const float* b, float* outL, float* outR, const float* key,
               float* send, int n) {
        const float g = P[i][ON]->load() > .5f ? P[i][LVL]->load() : lastGain[i];
        const float duck = P[i][DKON]->load() > .5f ? P[i][DUCK]->load() : 0.f;
        const float wid = P[i][WID]->load(), rv = send ? P[i][RVB]->load() : 0.f;
        for (int s = 0; s < n; ++s) {
            const float gain = (lastGain[i] + (g - lastGain[i]) * (float) s / (float) n) * (1.f - duck * key[s]);
            const float mid = .5f * (a[s] + b[s]) * gain, side = (a[s] - b[s]) * gain * wid;
            outL[s] += mid + side; outR[s] += mid - side;
            if (send) send[s] += mid * rv;
        }
        lastGain[i] = g;
    }

    void chunk(float* L, float* R, int n, double bpm) {
        const float ig = juce::Decibels::decibelsToGain(G[IN]->load());
        for (int s = 0; s < n; ++s) { L[s] *= ig; R[s] *= ig; }
        voice(L, R, n);
        float dwL[512] = {}, dwR[512] = {};
        float key[512], wetL[512] = {}, wetR[512] = {}, send[512] = {}, a[512], b[512];
        const float att = coef(5), rel = coef(G[REL]->load()), thr = G[THR]->load();
        for (int s = 0; s < n; ++s) {
            const float x = juce::jmax(std::abs(L[s]), std::abs(R[s]));
            env = x + (x > env ? att : rel) * (env - x);
            key[s] = juce::jlimit(0.f, 1.f, (juce::Decibels::gainToDecibels(env) - thr) / 12.f);
        }
        for (int i = 0; i < 5; ++i) {
            const int m = i + 5;
            const int div = (int) P[m][DIV]->load();
            const double sec = div == 0 ? P[m][TIM]->load() * .001 : div == 10 ? .11 : BEATS[div] * 60.0 / bpm;
            const float target = (float) juce::jmin(sec * sr, sr * 5.9);
            const float fb = P[m][PAR]->load() * .85f, in = P[m][ON]->load() > .5f ? G[DSEND]->load() : 0.f;
            const float spread = juce::jmax(0.f, P[m][WID]->load() - .5f) * .036f * (float) sr;
            const float drive = i == 1 ? 1.8f : i == 3 ? 1.4f : 1.f;
            for (int s = 0; s < n; ++s) {
                curTime[i] += .0005f * (target - curTime[i]);
                curSpread[i] += .0005f * (spread - curSpread[i]);
                float mod = 0;
                if (i == 1) { wow += (float) (5.0 / sr); if (wow > 6.283185f) wow -= 6.283185f; mod = (float) (.0006 * sr) * std::sin(wow); }
                const float o0 = dl[i].popSample(0, curTime[i] + mod);
                const float o1 = dl[i].popSample(1, curTime[i] + mod + curSpread[i] + (i == 0 ? (float) (.025 * sr) : 0.f));
                float x0 = L[s] * in, x1 = R[s] * in, f0 = o0, f1 = o1;
                if (i == 4) { x0 = .5f * (x0 + x1); x1 = 0; f0 = o1; f1 = o0; }
                dl[i].pushSample(0, std::tanh((x0 + f0 * fb) * drive) / drive);
                dl[i].pushSample(1, std::tanh((x1 + f1 * fb) * drive) / drive);
                a[s] = o0; b[s] = o1;
                if (i == 3) {
                    if (++holdN >= 4) { holdN = 0; held[0] = std::round(o0 * 48.f) / 48.f; held[1] = std::round(o1 * 48.f) / 48.f; }
                    a[s] = held[0]; b[s] = held[1];
                }
            }
            filters(m, a, b, n);
            mixIn(m, a, b, dwL, dwR, key, send, n);
        }
        dRev.set(sr, 1.6f, .35f);
        for (int s = 0; s < n; ++s) { float x, y; dRev.tick(send[s], x, y); dwL[s] += x; dwR[s] += y; }

        const float lo[5] = { .8f, .25f, 1.2f, .7f, 2.f }, hi[5] = { 3.5f, 1.2f, 6.f, 2.8f, 8.f };
        const float damp[5] = { .15f, .5f, .4f, .3f, .35f };
        for (int i = 0; i < 5; ++i) {
            rev[i].set(sr, lo[i] + (hi[i] - lo[i]) * P[i][PAR]->load(), damp[i]);
            pre[i].setDelay((float) (P[i][PRE]->load() * .001 * sr));
            const float in = P[i][ON]->load() > .5f ? .5f * G[RSEND]->load() : 0.f;
            for (int s = 0; s < n; ++s) {
                pre[i].pushSample(0, (L[s] + R[s]) * in);
                float x = pre[i].popSample(0);
                if (i == 4) x = .6f * x + .6f * octave(x);
                rev[i].tick(x, a[s], b[s]);
            }
            filters(i, a, b, n);
            mixIn(i, a, b, wetL, wetR, key, nullptr, n);
        }
        const float dry = G[DRY]->load(), out = juce::Decibels::decibelsToGain(G[OUTG]->load());
        const bool lim = G[LIM]->load() > .5f;
        const float rv = juce::Decibels::decibelsToGain(G[RVOL]->load()), dv = juce::Decibels::decibelsToGain(G[DVOL]->load());
        const float ceil = juce::Decibels::decibelsToGain(G[CEIL]->load()), back = 1.f - coef(50);
        for (int s = 0; s < n; ++s) {
            L[s] = (L[s] * dry + wetL[s] * rv + dwL[s] * dv) * out; R[s] = (R[s] * dry + wetR[s] * rv + dwR[s] * dv) * out;
            if (lim) {
                const float peak = juce::jmax(std::abs(L[s]), std::abs(R[s]));
                const float t = peak > ceil ? ceil / peak : 1.f;
                limGain = t < limGain ? t : limGain + back * (t - limGain);
                L[s] *= limGain; R[s] *= limGain;
                reduction.store(juce::Decibels::gainToDecibels(limGain));
            }
        }
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "RD MAXX"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override {
        if (auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, d);
    }
    void setStateInformation(const void* d, int size) override {
        if (auto xml = getXmlFromBinary(d, size)) apvts.replaceState(juce::ValueTree::fromXml(*xml));
    }
private:
    std::atomic<float>* P[10][COUNT] = {};
    std::atomic<float>* G[16] = {};
    std::vector<float> shift = std::vector<float>(16384, 0.f);
    int shiftW = 0; float shiftPh = 0;
    float held[2] = {}; int holdN = 0;
    double sr = 44100;
    float env = 0, cEnv = 0, sEnv = 0, wow = 0, limGain = 1, lastGain[10] = {}, curTime[5] = {}, curSpread[5] = {};
    FDN rev[5], dRev;
    juce::IIRFilter filt[10][2][2], vhpF[2], sibF[2], airF[2];
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> pre[5], dl[5];
};

struct PM { int i; float lvl, par, duck; int div = -1; };
struct Preset { const char* name; std::vector<PM> mods; };
static const std::vector<Preset> PRESETS = {
    { "Estandar",           {{0,.22f,.45f,.2f},{7,.15f,.30f,.65f,3}} },
    { "Pop moderno",        {{0,.25f,.45f,.5f},{5,.12f,.05f,.2f},{7,.16f,.30f,.7f}} },
    { "Balada intima",      {{3,.28f,.55f,.4f},{2,.15f,.6f,.65f},{6,.14f,.35f,.75f,3}} },
    { "Trap / Urbano",      {{4,.2f,.4f,.2f},{7,.22f,.4f,.75f,7},{9,.14f,.35f,.8f,3}} },
    { "Reggaeton",          {{0,.2f,.3f,.5f},{8,.18f,.25f,.7f,6},{5,.15f,.08f,.2f}} },
    { "Rock vintage",       {{1,.25f,.5f,.25f},{5,.3f,.15f,.15f}} },
    { "Atmosfera enorme",   {{2,.35f,.85f,.65f},{9,.2f,.55f,.7f,2},{6,.16f,.5f,.7f,4}} },
    { "Seca con presencia", {{4,.22f,.3f,.15f},{5,.1f,0.f,.1f}} },
};
static void setParam(APVTS& a, const juce::String& id, float v) {
    auto* p = a.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(v));
}
static void applyPreset(APVTS& a, const Preset& pr) {
    for (int i = 0; i < 10; ++i) {
        for (auto* k : KEY)
            if (auto* p = a.getParameter(k + juce::String(i))) p->setValueNotifyingHost(p->getDefaultValue());
        setParam(a, "lvl" + juce::String(i), 0);
    }
    for (auto& m : pr.mods) {
        const juce::String n(m.i);
        setParam(a, "on" + n, 1); setParam(a, "lvl" + n, m.lvl);
        setParam(a, "par" + n, m.par); setParam(a, "duck" + n, m.duck);
        if (m.div >= 0) setParam(a, "div" + n, (float) m.div);
    }
}

static const juce::Colour BLUE(0xff22b8ff), GREEN(0xff2dffa0), INK(0xff070d18);

struct RDLook : juce::LookAndFeel_V4 {
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override {
        const float r = juce::jmin(w, h) * .5f - 5.f, cx = x + w * .5f, cy = y + h * .5f, a = a0 + pos * (a1 - a0);
        const auto c = s.findColour(juce::Slider::rotarySliderFillColourId);
        juce::Path arc; arc.addCentredArc(cx, cy, r, r, 0, a0, a, true);
        g.setColour(c.withAlpha(.25f)); g.strokePath(arc, juce::PathStrokeType(10.f));
        g.setColour(c); g.strokePath(arc, juce::PathStrokeType(4.f));
        g.setGradientFill({ juce::Colour(0xff4a5263), cx, cy - r, juce::Colour(0xff0b0e15), cx, cy + r, false });
        g.fillEllipse(cx - r + 7, cy - r + 7, 2 * r - 14, 2 * r - 14);
        g.setColour(c); g.drawLine(cx + std::sin(a) * r * .25f, cy - std::cos(a) * r * .25f,
                                   cx + std::sin(a) * (r - 9), cy - std::cos(a) * (r - 9), 3.5f);
    }
};

// Mosaico de tipo de efecto con icono dibujado
struct Tile : juce::Button {
    juce::Colour c; int icon = 0;
    Tile() : juce::Button({}) { setClickingTogglesState(true); }
    void paintButton(juce::Graphics& g, bool over, bool) override {
        auto r = getLocalBounds().toFloat().reduced(3);
        g.setGradientFill({ c.withAlpha(getToggleState() ? .55f : .2f), 0, 0, INK, 0, r.getBottom(), false });
        g.fillRoundedRectangle(r, 10);
        g.setColour(getToggleState() || over ? c : c.withAlpha(.35f));
        g.drawRoundedRectangle(r, 10, getToggleState() ? 3.f : 1.f);
        g.setColour(juce::Colours::white.withAlpha(.85f));
        const float cx = r.getCentreX(), cy = 36;
        for (int k = 0; k < 5; ++k) {
            const float d = (float) (k - 2);
            if (icon == 0) g.drawRoundedRectangle(cx - 8 - k * 9, cy - 8 - k * 5, 16 + k * 18.f, 40, 8 + k * 9.f, 1.5f);
            if (icon == 1) g.fillRect(cx - 45, cy - 22 + k * 10.f, 90.f, 2.f);
            if (icon == 2) g.drawRect(cx - 12 - k * 10, cy - 6 - k * 5, 24 + k * 20.f, 12 + k * 10.f, 1.f);
            if (icon == 3) g.fillEllipse(cx + d * 24 - 3, cy - 3 + std::abs(d) * 9 - 9, 6, 6);
            if (icon == 4) g.fillRect(cx + d * 18 - 5, cy - 4.f - k * 5, 10.f, 10.f + k * 7);
        }
    }
};

static const int ORDER[10] = { 2,0,1,3,4, 7,6,9,5,8 };

class Panel : public juce::Component, private juce::Timer
{
public:
    explicit Panel(AtmosVox& p) : proc(p), state(p.apvts) {
        setLookAndFeel(&look);
        const int order[10] = { 2,0,1,3,4, 7,6,9,5,8 };
        for (int k = 0; k < 10; ++k) {
            const int i = order[k], side = k / 5, x = (side ? 772 : 30) + (k % 5) * (side ? 123 : 138);
            const auto col = side ? GREEN : BLUE;
            auto& t = tile[i]; t.c = col; t.icon = k % 5; t.setRadioGroupId(side + 1);
            t.setBounds(x, 172, side ? 123 : 138, 104); addAndMakeVisible(t);
            t.onClick = [this, i, side] { select(side, i); };
            names[k] = { x, 242, side ? 123 : 138, 24 };
            toggle(juce::String("dkon") + juce::String(i), x + 36, 320, 64, col);
            knob("lvl" + juce::String(i), x + 14, 386, 100, 100, col, 0);
        }
        const char* mid[5] = { "in", "dry", "rvol", "dvol", "out" };
        for (int i = 0; i < 5; ++i) knob(mid[i], 45 + i * 138, 830, 100, 120, BLUE, i == 1 ? 0 : 2);
        knob("ceil", 862, 850, 90, 100, GREEN, 2);
        toggle("lim", 752, 862, 80, GREEN);
        knob("thr", 1100, 830, 90, 105, BLUE, 2); knob("rel", 1200, 830, 90, 105, BLUE, 1);
        toggle("vox", 1350, 830, 80, GREEN);
        knob("comp", 1310, 880, 80, 90, BLUE, 0); knob("deess", 1400, 880, 80, 90, BLUE, 0);
        for (auto* b : { &prev, &next, &random, &wild }) addAndMakeVisible(*b);
        prev.setBounds(575, 45, 40, 36); next.setBounds(880, 45, 40, 36);
        random.setBounds(1140, 25, 250, 40); wild.setBounds(1140, 68, 250, 28);
        wild.setClickingTogglesState(true);
        wild.onStateChange = [this] { wild.setButtonText(wild.getToggleState() ? "WILD" : "SAFE"); };
        prev.onClick = [this] { load(preset - 1); }; next.onClick = [this] { load(preset + 1); };
        random.onClick = [this] { randomize(); };
        tile[2].setToggleState(true, juce::dontSendNotification);
        tile[7].setToggleState(true, juce::dontSendNotification);
        select(0, 2); select(1, 7);
        setSize(1536, 1000); startTimerHz(20);
    }
    ~Panel() override { setLookAndFeel(nullptr); }

    void paint(juce::Graphics& g) override {
        g.fillAll(INK);
        auto box = [&](int x, int y, int w, int h, juce::Colour c) {
            g.setGradientFill({ c.withAlpha(.16f), (float) x, (float) y, INK, (float) x, (float) (y + h), false });
            g.fillRoundedRectangle((float) x, (float) y, (float) w, (float) h, 14);
            g.setColour(c.withAlpha(.8f)); g.drawRoundedRectangle((float) x, (float) y, (float) w, (float) h, 14, 2);
        };
        auto text = [&](const juce::String& t, int x, int y, int w, float size, juce::Colour c = juce::Colours::white) {
            g.setColour(c); g.setFont(juce::Font(juce::FontOptions(size, juce::Font::bold)));
            g.drawText(t, x, y, w, (int) size + 6, juce::Justification::centred);
        };
        box(16, 10, 1504, 100, BLUE); box(16, 118, 730, 640, BLUE); box(758, 118, 762, 640, GREEN);
        box(16, 772, 708, 210, BLUE); box(736, 772, 320, 210, GREEN); box(1070, 772, 450, 210, BLUE);
        text("RD", 40, 36, 110, 56, BLUE); text(juce::String::fromUTF8("\xe2\x99\x9b"), 40, 12, 110, 30, juce::Colours::gold);
        text("RD MAXX", 170, 22, 360, 52); text("V O C A L   S P A C E", 170, 76, 360, 20, BLUE);
        text("PRESET:", 575, 18, 90, 16); text(PRESETS[(size_t) preset].name, 620, 50, 255, 22);
        text("REVERB", 30, 128, 200, 32, BLUE); text("DELAY", 772, 128, 200, 32, GREEN);
        for (int k = 0; k < 10; ++k) {
            text("DUCKING", names[k].getX(), 292, names[k].getWidth(), 17);
            text("AMOUNT", names[k].getX(), 362, names[k].getWidth(), 17);
        }
        for (auto& l : labels) text(l.second, l.first.getX(), l.first.getY(), l.first.getWidth(), 15);
        text("EDITANDO: " + juce::String(NAMES[sel[0]]), 30, 510, 700, 18, BLUE);
        text("EDITANDO: " + juce::String(NAMES[sel[1]]), 772, 510, 750, 18, GREEN);
        const char* m[5] = { "INPUT", "DRY", "REVERB", "DELAY", "OUTPUT" };
        for (int i = 0; i < 5; ++i) text(m[i], 45 + i * 138, 812, 100, 17);
        text("MIX / MASTER", 30, 780, 220, 22, BLUE); text("LIMITER", 750, 780, 120, 22, GREEN);
        text("CEILING", 862, 828, 90, 16); text("GAIN REDUCTION  " + juce::String(gr, 1) + " dB", 750, 948, 290, 15);
        g.setColour(GREEN); g.fillRect(752.f, 968.f, juce::jlimit(0.f, 288.f, -gr * 24.f), 8.f);
        text("DUCKING / VOZ", 1080, 780, 200, 22, BLUE);
        text("UMBRAL", 1100, 812, 90, 15); text("RELEASE", 1200, 812, 90, 15); text("VOZ PRO", 1350, 808, 80, 15);
        text("COMP", 1310, 963, 80, 14); text("DE-ESS", 1400, 963, 80, 14);
    }
    void paintOverChildren(juce::Graphics& g) override {
        g.setColour(juce::Colours::white); g.setFont(juce::Font(juce::FontOptions(16.f, juce::Font::bold)));
        for (int k = 0; k < 10; ++k) {
            const int i = k < 5 ? ORDER[k];
            g.drawText(juce::String(NAMES[i]).toUpperCase(), names[k], juce::Justification::centred);
        }
    }
private:
    void timerCallback() override {
        gr = proc.reduction.load(); repaint(736, 940, 320, 40);
    }
    // Las perillas de abajo se conectan al tipo seleccionado: cada tipo guarda sus valores
    void select(int side, int i) {
        sel[side] = i;
        auto& a = edit[side]; a.clear();
        if (side == 1) { divAttach.reset(); div.reset(); }
        auto& owned = editSliders[side]; owned.clear();
        editLabels[side].clear();
        const juce::String n(i);
        const auto col = side ? GREEN : BLUE;
        std::vector<std::pair<const char*, const char*>> ids;
        if (side == 0) ids = { {"par","DECAY"}, {"pre","PRE-DELAY"}, {"lc","LOW CUT"}, {"hc","TONE"}, {"wid","WIDE"}, {"duck","DUCK DEPTH"} };
        else ids = { {"tim","FREE (ms)"}, {"par","FEEDBACK"}, {"lc","HP FILTER"}, {"hc","LP FILTER"}, {"wid","WIDE"}, {"rvb","REVERB"}, {"duck","DUCK DEPTH"} };
        const int step = side ? 106 : 118, x0 = side ? 770 : 34;
        for (int k = 0; k < (int) ids.size(); ++k) {
            const juce::String key(ids[(size_t) k].first);
            auto* s = owned.add(new juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow));
            setup(*s, x0 + k * step, 575, 104, 130, col, (key == "pre" || key == "lc" || key == "hc" || key == "tim") ? 1 : 0);
            auto f = s->textFromValueFunction; auto v = s->valueFromTextFunction;
            a.add(new APVTS::SliderAttachment(state, key + n, *s));
            s->textFromValueFunction = f; s->valueFromTextFunction = v; s->updateText();
            editLabels[side].push_back({ { x0 + k * step, 550, 104, 20 }, ids[(size_t) k].second });
        }
        if (side == 1) {
            div = std::make_unique<juce::ComboBox>();
            div->addItemList(DIVS, 1); div->setBounds(1050, 712, 180, 32); addAndMakeVisible(*div);
            auto* time = owned[0];
            div->onChange = [this, time] { const bool f = div->getSelectedItemIndex() == 0;
                                           time->setEnabled(f); time->setAlpha(f ? 1.f : .35f); };
            divAttach = std::make_unique<APVTS::ComboBoxAttachment>(state, "div" + n, *div);
            div->onChange();
        }
        labels = editLabels[0];
        labels.insert(labels.end(), editLabels[1].begin(), editLabels[1].end());
        repaint();
    }
    void setup(juce::Slider& s, int x, int y, int w, int h, juce::Colour c, int kind) {
        s.setColour(juce::Slider::rotarySliderFillColourId, c);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, w, 22);
        s.textFromValueFunction = [kind](double v) {
            return kind == 0 ? juce::String(juce::roundToInt(v * 100)) + "%" : kind == 1 ? juce::String(juce::roundToInt(v)) : juce::String(v, 1); };
        s.valueFromTextFunction = [kind](const juce::String& t) { return t.getDoubleValue() / (kind == 0 ? 100.0 : 1.0); };
        s.setBounds(x, y, w, h); addAndMakeVisible(s);
    }
    void knob(const juce::String& id, int x, int y, int w, int h, juce::Colour c, int kind) {
        auto* s = sliders.add(new juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow));
        setup(*s, x, y, w, h, c, kind);
        auto f = s->textFromValueFunction; auto v = s->valueFromTextFunction;
        attach.add(new APVTS::SliderAttachment(state, id, *s));
        s->textFromValueFunction = f; s->valueFromTextFunction = v; s->updateText();
    }
    void toggle(const juce::String& id, int x, int y, int w, juce::Colour c) {
        auto* b = toggles.add(new juce::TextButton());
        b->setClickingTogglesState(true); b->setColour(juce::TextButton::buttonOnColourId, c.darker(.5f));
        b->setBounds(x, y, w, 30); addAndMakeVisible(b);
        b->onStateChange = [b] { b->setButtonText(b->getToggleState() ? "ON" : "OFF"); };
        buttons.add(new APVTS::ButtonAttachment(state, id, *b)); b->onStateChange();
    }
    void load(int i) {
        preset = (i + (int) PRESETS.size()) % (int) PRESETS.size();
        applyPreset(state, PRESETS[(size_t) preset]); repaint();
    }
    void randomize() {
        auto& r = juce::Random::getSystemRandom();
        const bool w = wild.getToggleState();
        auto rnd = [&](float lo, float hi) { return lo + (hi - lo) * r.nextFloat(); };
        Preset pr { "Random", {} };
        for (int side = 0; side < 2; ++side) {
            const int first = r.nextInt(5);
            for (int k = 0; k < (w ? 3 : 1 + side); ++k)
                pr.mods.push_back({ side * 5 + (first + k) % 5, rnd(.1f, w ? .5f : .25f),
                    rnd(.2f, side ? (w ? .75f : .45f) : (w ? 1.f : .65f)), rnd(.3f, .8f), side ? 2 + r.nextInt(7) : -1 });
        }
        applyPreset(state, pr);
    }
    AtmosVox& proc;
    APVTS& state;
    RDLook look;
    Tile tile[10];
    juce::Rectangle<int> names[10];
    int sel[2] = { 2, 7 }, preset = 0;
    float gr = 0;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> labels, editLabels[2];
    juce::TextButton prev { "<" }, next { ">" }, random { "RANDOMIZE" }, wild { "SAFE" };
    juce::OwnedArray<juce::Slider> sliders, editSliders[2];
    juce::OwnedArray<juce::TextButton> toggles;
    juce::OwnedArray<APVTS::SliderAttachment> attach, edit[2];
    juce::OwnedArray<APVTS::ButtonAttachment> buttons;
    std::unique_ptr<juce::ComboBox> div;
    std::unique_ptr<APVTS::ComboBoxAttachment> divAttach;
};

class Editor : public juce::AudioProcessorEditor {
public:
    explicit Editor(AtmosVox& p) : AudioProcessorEditor(p), panel(p) {
        addAndMakeVisible(panel);
        panel.setTransform(juce::AffineTransform::scale(.8f));
        setSize(1229, 800);
    }
private:
    Panel panel;
};

juce::AudioProcessorEditor* AtmosVox::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AtmosVox(); }
