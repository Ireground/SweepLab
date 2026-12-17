#pragma once
#include "Params.h"
#include "Filters.h"

// Sound engine: same DSP as the PlugRackModules (SuperOsc, Noise, MultiFilter), rebuilt as lanes inside one plugin.
namespace sl
{
    namespace Dsp
    {
        inline float levelGain (float v) { return v * v * v; }   // 100 % = 0 dB, 50 % ~ -18 dB: natural fades
        inline void panGains (float pan, float& gl, float& gr)  // constant power, centre = 0 dB on both sides
        {
            const float a = (jlimit (-1.0f, 1.0f, pan) + 1.0f) * MathConstants<float>::pi * 0.25f;
            gl = jmin (1.0f, std::cos (a) * MathConstants<float>::sqrt2);
            gr = jmin (1.0f, std::sin (a) * MathConstants<float>::sqrt2);
        }
        struct Xorshift
        {
            uint32_t s = 0x9E3779B9u;
            float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (int32_t) s * (1.0f / 2147483648.0f); }
        };
    }

    //==========================================================================
    // One LFO per module, two targets. Synced mode locks to the song position while playing.
    struct LfoCtl { int shape = 0; bool synced = true; int div = 7; float rate = 2.0f; int t1 = 0, t2 = 0; float a1 = 0.0f, a2 = 0.0f; };

    class Lfo
    {
    public:
        void prepare (double sampleRate) { fs = sampleRate; phase = 0.0; }

        void beginBlock (double bpmNow, bool isPlaying, double ppqNow)
        {
            bpm = bpmNow; playing = isPlaying; ppq = ppqNow; resync = true;
        }

        // advance by n samples, return the value (-1..1)
        float advance (int n, const LfoCtl& c)
        {
            ctl = c;
            const auto& divs = lfoDivisions();
            const int di = jlimit (0, (int) divs.size() - 1, c.div);
            if (c.synced)
            {
                const double beats = divs[(size_t) di].beats;
                inc = bpm / 60.0 / beats / fs;
                if (playing && (resync || di != lastDiv))
                {
                    const double p = std::fmod (ppq / beats, 1.0);
                    setPhase (p < 0.0 ? p + 1.0 : p);
                }
                ppq += n * bpm / 60.0 / fs;
            }
            else inc = c.rate / fs;
            resync = false;
            lastDiv = di;

            double p = phase + inc * n;
            if (p >= 1.0) { p -= std::floor (p); newCycle(); }
            phase = p;
            last = value();
            return last;
        }

        float amountFor (int target, float v) const
        {
            if (target == 0) return 0.0f;
            float s = 0.0f;
            if (ctl.t1 == target) s += ctl.a1 * 0.01f * v;
            if (ctl.t2 == target) s += ctl.a2 * 0.01f * v;
            return s;
        }

        float displayPhase() const { return (float) phase; }
        float lastValue() const { return last; }

    private:
        float value() const
        {
            const float p = (float) phase;
            switch (ctl.shape)
            {
                case 0: return std::sin (p * MathConstants<float>::twoPi);
                case 1: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
                case 2: return 2.0f * p - 1.0f;
                case 3: return 1.0f - 2.0f * p;
                case 4: return p < 0.5f ? 1.0f : -1.0f;
                case 5: return held;
                case 6: { const float x = 0.5f - 0.5f * std::cos (p * MathConstants<float>::pi); return held + (nextV - held) * x; }
                default: return 0.0f;
            }
        }
        void setPhase (double p) { if (p < phase - 0.5) newCycle(); phase = p; }
        void newCycle() { held = nextV; nextV = random.nextFloat() * 2.0f - 1.0f; }

        LfoCtl ctl;
        double fs = 48000.0, phase = 0.0, inc = 0.0, bpm = 120.0, ppq = 0.0;
        bool playing = false, resync = true;
        int lastDiv = -1;
        float held = 0.0f, nextV = 0.0f, last = 0.0f;
        Random random;
    };

    //==========================================================================
    // Macros following the Master knob (PlugRack's cascade): while the Master rises a macro uses its Rise delay,
    // while it falls its Fall delay; around a turn the two delayed curves are joined without jumps.
    struct MacroState
    {
        std::atomic<bool> follow { true };
        std::atomic<int> riseMode { 0 }, fallMode { 0 };          // 0 = beats (synced), 1 = milliseconds
        std::atomic<float> riseVal { 0.0f }, fallVal { 0.0f };    // beats or ms, 0 = no delay
        std::atomic<float> startAt { 0.0f };                      // 0..0.95
        std::atomic<float> effective { 0.0f };                    // what the audio actually uses (display)
        String name;                                              // message thread only

        void resetCascade() { follow = true; riseMode = 0; fallMode = 0; riseVal = 0.0f; fallVal = 0.0f; startAt = 0.0f; }
    };

    class Cascade
    {
    public:
        static constexpr int ticksPerSecond = 1000;
        static constexpr int historySize = 1 << 16;   // ~65 s of delay

        void prepare (double sampleRate)
        {
            fs = sampleRate > 0 ? sampleRate : 48000.0;
            samplesPerTick = fs / ticksPerSecond;
            hist.assign ((size_t) historySize, 0.0f);
            tick = 0; acc = 0.0; started = false; haveTurn = false; rising = true;
            smooth.fill (-1.0f);
        }

        static double delayMs (int mode, float value, double bpm)
        {
            if (value <= 0.0f) return 0.0;
            return mode == 1 ? (double) value : (double) value * 60000.0 / jmax (20.0, bpm);
        }

        void process (int numSamples, double bpm, float master, std::array<MacroState, numMacros>& macros, float* vals)
        {
            if (hist.empty()) prepare (fs);
            if (! started)
            {
                std::fill (hist.begin(), hist.end(), master);
                lastMaster = extreme = turnVal = master;
                started = true;
            }
            acc += numSamples;
            const int newTicks = (int) (acc / samplesPerTick);
            acc -= newTicks * samplesPerTick;
            for (int k = 1; k <= newTicks; ++k)
            {
                const float m = lastMaster + (master - lastMaster) * (float) k / (float) newTicks;
                ++tick;
                hist[(size_t) (tick & (historySize - 1))] = m;
                trackDirection (m);
            }
            lastMaster = master;

            const float coeff = (float) std::exp (-(double) numSamples / (fs * 0.006));
            for (int i = 0; i < numMacros; ++i)
            {
                auto& m = macros[(size_t) i];
                if (! m.follow.load()) { smooth[(size_t) i] = -1.0f; m.effective.store (vals[i]); continue; }
                const auto dR = (int64) std::round (delayMs (m.riseMode.load(), m.riseVal.load(), bpm));
                const auto dF = (int64) std::round (delayMs (m.fallMode.load(), m.fallVal.load(), bpm));
                const float A = at (tick - dR), B = at (tick - dF);
                float f;
                if (! haveTurn) f = rising ? A : B;
                else if (rising)
                {
                    const float a = (tick - dR < turnTick) ? turnVal : A;
                    const float b = (tick - dF > turnTick) ? turnVal : B;
                    f = jmax (a, b);
                }
                else
                {
                    const float a = (tick - dR > turnTick) ? turnVal : A;
                    const float b = (tick - dF < turnTick) ? turnVal : B;
                    f = jmin (a, b);
                }
                const float s = jlimit (0.0f, 0.95f, m.startAt.load());
                if (s > 0.0f) f = jlimit (0.0f, 1.0f, (f - s) / (1.0f - s));
                float& sm = smooth[(size_t) i];
                sm = sm < 0.0f ? f : f + (sm - f) * coeff;
                vals[i] = sm;
                m.effective.store (sm);
            }
        }

    private:
        float at (int64 t) const
        {
            const int64 oldest = jmax ((int64) 0, tick - historySize + 1);
            t = jlimit (oldest, tick, t);
            return hist[(size_t) (t & (historySize - 1))];
        }
        void trackDirection (float m)
        {
            constexpr float eps = 0.003f;
            if (rising)
            {
                if (m > extreme) { extreme = m; extremeTick = tick; }
                else if (m < extreme - eps) { turnVal = extreme; turnTick = extremeTick; haveTurn = true; rising = false; extreme = m; extremeTick = tick; }
            }
            else
            {
                if (m < extreme) { extreme = m; extremeTick = tick; }
                else if (m > extreme + eps) { turnVal = extreme; turnTick = extremeTick; haveTurn = true; rising = true; extreme = m; extremeTick = tick; }
            }
        }

        double fs = 48000.0, samplesPerTick = 48.0, acc = 0.0;
        std::vector<float> hist;
        int64 tick = 0, extremeTick = 0, turnTick = 0;
        float lastMaster = 0.0f, extreme = 0.0f, turnVal = 0.0f;
        bool rising = true, haveTurn = false, started = false;
        std::array<float, numMacros> smooth {};
    };

    //==========================================================================
    // Supersaw / square oscillator (SuperOsc): band-limited PolyBLEP, rendered at the oversampled rate.
    struct OscControls
    {
        int voices = 7;
        float blend = 0, pw = 0.5f, detune = 0.35f, width = 0.8f, pitchOffset = 0, level = 0.8f, pan = 0, attack = 0.005f, release = 0.3f, glide = 0;
    };

    class OscLane
    {
    public:
        static constexpr int maxNotes = 8, maxUnison = 16;

        void prepare (double oversampledRate)
        {
            osRate = oversampledRate;
            for (auto& n : notes) n.active = false;
            curGain = -1.0f;
        }

        void noteOn (int key, float vel)
        {
            Note* slot = nullptr;
            for (auto& nt : notes) if (nt.active && nt.key == key) { slot = &nt; break; }
            const bool fresh = slot == nullptr;
            if (slot == nullptr) for (auto& nt : notes) if (! nt.active) { slot = &nt; break; }
            if (slot == nullptr)
            {
                slot = &notes[0];
                for (auto& nt : notes) if (nt.age < slot->age) slot = &nt;
            }
            const bool wasActive = slot->active;
            slot->active = true; slot->releasing = false;
            slot->key = key; slot->vel = vel;
            slot->age = ++ageCounter;
            slot->target = (float) key;
            const bool glideOn = ctl.glide > 0.001f && lastKey >= 0;
            slot->pitch = glideOn ? (float) lastKey : (float) key;
            lastKey = key;
            if (fresh && ! wasActive)
            {
                slot->env = 0.0f;
                for (auto& p : slot->phase) p = random.nextDouble();   // free-running supersaw phases
            }
        }
        void noteOff (int key) { for (auto& nt : notes) if (nt.active && nt.key == key) nt.releasing = true; }
        void allOff() { for (auto& nt : notes) nt.releasing = true; }
        void kill() { for (auto& nt : notes) nt.active = false; }
        void setBend (float semis) { bend = semis; }

        void setControls (const OscControls& c)
        {
            ctl = c;
            voices = jlimit (1, maxUnison, c.voices);
            const float maxCents = 60.0f * std::pow (jlimit (0.0f, 1.0f, c.detune), 1.6f);
            const float norm = 0.5f / std::sqrt ((float) voices);
            for (int k = 0; k < voices; ++k)
            {
                const float o = voices == 1 ? 0.0f : (2.0f * (float) k / (float) (voices - 1) - 1.0f);
                ratio[(size_t) k] = std::pow (2.0, o * maxCents / 1200.0);
                float gl, gr;
                Dsp::panGains (o * c.width, gl, gr);
                uniL[(size_t) k] = gl * norm;
                uniR[(size_t) k] = gr * norm;
            }
            attackStep = 1.0f / (float) (jmax (0.001f, c.attack) * osRate);
            relCoeff = (float) std::exp (std::log (0.0001) / (jmax (0.005f, c.release) * osRate));
            glideCoeff = c.glide < 0.001f ? 0.0f : (float) std::exp (-1.0 / (c.glide * 0.25 * osRate));
        }

        bool isActive() const { for (auto& n : notes) if (n.active) return true; return false; }

        // adds into L/R; count = oversampled samples of this chunk
        void render (float* L, float* R, int count)
        {
            const float targetGain = Dsp::levelGain (jlimit (0.0f, 1.0f, ctl.level));
            if (curGain < 0.0f) { curGain = targetGain; curPan = ctl.pan; }
            const float g0 = curGain, p0 = curPan;
            curGain += (targetGain - curGain) * 0.35f;
            curPan += (ctl.pan - curPan) * 0.35f;
            float gl0, gr0, gl1, gr1;
            Dsp::panGains (p0, gl0, gr0);
            Dsp::panGains (curPan, gl1, gr1);
            const float g1 = curGain;

            const float sqAmt = jlimit (0.0f, 1.0f, ctl.blend), sawAmt = 1.0f - sqAmt;
            const float pw = jlimit (0.05f, 0.95f, ctl.pw);
            const float dc = 2.0f * pw - 1.0f;
            const float pitchOffset = ctl.pitchOffset + bend;

            for (auto& nt : notes)
            {
                if (! nt.active) continue;
                const float velGain = 0.25f + 0.75f * nt.vel;
                double baseInc = 0.0;
                for (int i = 0; i < count; ++i)
                {
                    nt.pitch = glideCoeff > 0.0f ? nt.target + (nt.pitch - nt.target) * glideCoeff : nt.target;
                    if (nt.releasing) nt.env *= relCoeff;
                    else nt.env = jmin (1.0f, nt.env + attackStep);
                    if (nt.releasing && nt.env < 0.0001f) { nt.active = false; break; }

                    if ((i & 15) == 0)
                    {
                        const double hz = 440.0 * std::pow (2.0, (nt.pitch + pitchOffset - 69.0) / 12.0);
                        baseInc = jlimit (0.0, 0.45, hz / osRate);
                    }

                    float l = 0.0f, r = 0.0f;
                    for (int k = 0; k < voices; ++k)
                    {
                        const double dt = jmin (0.45, baseInc * ratio[(size_t) k]);
                        double& ph = nt.phase[(size_t) k];
                        ph += dt;
                        if (ph >= 1.0) ph -= 1.0;
                        float v = 0.0f;
                        if (sawAmt > 0.0f) v += sawAmt * ((float) (2.0 * ph - 1.0) - blep (ph, dt));
                        if (sqAmt > 0.0f)
                        {
                            float sq = ph < pw ? 1.0f : -1.0f;
                            sq += blep (ph, dt);
                            double t2 = ph + 1.0 - pw; if (t2 >= 1.0) t2 -= 1.0;
                            sq -= blep (t2, dt);
                            v += sqAmt * (sq - dc);
                        }
                        l += v * uniL[(size_t) k];
                        r += v * uniR[(size_t) k];
                    }
                    const float t = (float) i / (float) count;
                    const float g = (g0 + (g1 - g0) * t) * nt.env * velGain;
                    L[i] += l * g * (gl0 + (gl1 - gl0) * t);
                    R[i] += r * g * (gr0 + (gr1 - gr0) * t);
                }
            }
        }

    private:
        static inline float blep (double t, double dt)
        {
            if (t < dt) { const double x = t / dt; return (float) (x + x - x * x - 1.0); }
            if (t > 1.0 - dt) { const double x = (t - 1.0) / dt; return (float) (x * x + x + x + 1.0); }
            return 0.0f;
        }

        struct Note
        {
            bool active = false, releasing = false;
            int key = 0;
            float vel = 1.0f, env = 0.0f, pitch = 0.0f, target = 0.0f;
            uint32_t age = 0;
            std::array<double, maxUnison> phase {};
        };

        OscControls ctl;
        double osRate = 96000.0;
        std::array<Note, maxNotes> notes;
        uint32_t ageCounter = 0;
        int lastKey = -1, voices = 7;
        float bend = 0.0f, attackStep = 0.001f, relCoeff = 0.999f, glideCoeff = 0.0f, curGain = -1.0f, curPan = 0.0f;
        std::array<double, maxUnison> ratio {};
        std::array<float, maxUnison> uniL {}, uniR {};
        Random random;
    };

    //==========================================================================
    // Noise (white / pink / brown), generated at the normal rate (so the colours sound exactly like the Noise module),
    // gated by the held MIDI notes with its own attack and release.
    struct NoiseControls { float level = 0.8f, pan = 0, width = 1, attack = 0.005f, release = 0.3f; bool mono = false; int colour = 0; };

    class NoiseLane
    {
    public:
        void prepare (double sampleRate)
        {
            fs = sampleRate;
            env = 0.0f;
            for (auto& p : pink) std::fill (std::begin (p), std::end (p), 0.0f);
            brown[0] = brown[1] = 0.0f;
            curGain = -1.0f;
        }
        bool isSilent() const { return env < 1.0e-5f; }
        void kill() { env = 0.0f; }

        // writes (does not add) len samples
        void render (float* L, float* R, int len, const NoiseControls& c, bool gateOpen)
        {
            const float attackStep = 1.0f / (float) (jmax (0.001f, c.attack) * fs);
            const float relCoeff = (float) std::exp (std::log (0.0001) / (jmax (0.005f, c.release) * fs));
            const float tg = Dsp::levelGain (jlimit (0.0f, 1.0f, c.level));
            if (curGain < 0.0f) { curGain = tg; curPan = c.pan; curWidth = c.width; }
            const float g0 = curGain, p0 = curPan, w0 = curWidth;
            curGain += (tg - curGain) * 0.35f;
            curPan += (c.pan - curPan) * 0.35f;
            curWidth += (c.width - curWidth) * 0.35f;
            for (int i = 0; i < len; ++i)
            {
                if (gateOpen) env = jmin (1.0f, env + attackStep);
                else env *= relCoeff;
                const float t = (float) i / (float) len;
                float a = gen (0, c.colour);
                float b = c.mono ? a : gen (1, c.colour);
                const float w = w0 + (curWidth - w0) * t;
                const float mid = 0.5f * (a + b), side = 0.5f * (a - b) * w;
                a = mid + side; b = mid - side;
                float gl, gr;
                Dsp::panGains (p0 + (curPan - p0) * t, gl, gr);
                const float g = (g0 + (curGain - g0) * t) * env;
                L[i] = a * g * gl;
                R[i] = b * g * gr;
            }
        }

    private:
        float gen (int ch, int colour)
        {
            const float w = rng[ch].next();
            switch (colour)
            {
                case 1:
                {
                    float* p = pink[ch];
                    p[0] = 0.99886f * p[0] + w * 0.0555179f;
                    p[1] = 0.99332f * p[1] + w * 0.0750759f;
                    p[2] = 0.96900f * p[2] + w * 0.1538520f;
                    p[3] = 0.86650f * p[3] + w * 0.3104856f;
                    p[4] = 0.55000f * p[4] + w * 0.5329522f;
                    p[5] = -0.7616f * p[5] - w * 0.0168980f;
                    const float out = p[0] + p[1] + p[2] + p[3] + p[4] + p[5] + p[6] + w * 0.5362f;
                    p[6] = w * 0.115926f;
                    return out * 0.11f;
                }
                case 2:
                    brown[ch] = (brown[ch] + 0.02f * w) / 1.02f;
                    return brown[ch] * 3.5f;
                default:
                    return w * 0.5f;
            }
        }

        double fs = 48000.0;
        Dsp::Xorshift rng[2] { { 0x12345678u }, { 0x9abcdef1u } };
        float pink[2][7] {};
        float brown[2] {};
        float env = 0.0f, curGain = -1.0f, curPan = 0.0f, curWidth = 1.0f;
    };

    //==========================================================================
    // MultiFilter as a lane: 5 types, 6/12/24 dB, anti-aliased (ADAA) drive, Mix. Runs at the oversampled rate,
    // in place. Off = bypassed (no CPU).
    struct FilterControls { bool on = true; int type = 2, mode = 0, slope = 2; float freqOct = 10.0f, res = 0.3f, drive = 0.0f, mix = 1.0f; };

    class FilterLane
    {
    public:
        void prepare (double oversampledRate)
        {
            osRate = oversampledRate;
            for (auto& c : ch) c.reset();
            primed = false;
            hpCoeff = (float) (1.0 - std::exp (-MathConstants<double>::twoPi * Filters::acidFeedbackHpHz / osRate));
            smoothK = (float) (1.0 - std::exp (-8.0 / (osRate * 0.005)));        // ~5 ms, per 8 samples
            slow = (float) (1.0 - std::exp (-1.0 / (0.004 * osRate)));
            mixK = (float) (1.0 - std::exp (-1.0 / (osRate * 0.01)));
            // ultrasonic pre-filter for the drive (4-pole Butterworth at 24 kHz): what the drive is fed above 20 kHz
            // only comes back as aliasing, so it is removed first. Only when oversampled (below 20 kHz: flat within 0.5 dB).
            preOn = osRate > 80000.0;
            preG = (float) std::tan (MathConstants<double>::pi * jmin (24000.0, osRate * 0.4) / osRate);
            for (auto& s : pre) s = {};
        }

        void process (float* L, float* R, int count, const FilterControls& c)
        {
            if (! c.on) { wasOn = false; return; }
            if (! wasOn) { for (auto& f : ch) f.reset(); wasOn = true; }
            if (! primed) { sFreq = c.freqOct; sRes = c.res; sDrive = c.drive; sMix = c.mix; primed = true; }

            for (int i = 0; i < count; i += 8)
            {
                sFreq += (c.freqOct - sFreq) * smoothK;
                sRes += (c.res - sRes) * smoothK;
                sDrive += (c.drive - sDrive) * smoothK;
                const double fc = jmin (std::pow (2.0, (double) sFreq), osRate * 0.45);
                const float g = (float) std::tan (MathConstants<double>::pi * fc / osRate);
                if (c.type == Filters::acid) { const float a = Filters::acidA ((float) fc, osRate); diode.set (a, Filters::acidK ((float) fc, sRes, a)); }
                const float dg = Decibels::decibelsToGain (sDrive);
                const float comp = 1.0f / std::sqrt (dg);
                const int end = jmin (count, i + 8);
                for (int k = i; k < end; ++k)
                {
                    sMix += (c.mix - sMix) * mixK;
                    for (int cIdx = 0; cIdx < 2; ++cIdx)
                    {
                        float* d = cIdx == 0 ? L : R;
                        auto& f = ch[(size_t) cIdx];
                        const float dry = d[k];
                        float x = dry;
                        if (preOn)
                        {
                            auto& pf = pre[(size_t) cIdx];
                            const float lp = pf.b.run (pf.a.run (dry, preG, 0.765f, Filters::lowPass), preG, 1.848f, Filters::lowPass);
                            x = dry + (lp - dry) * jmin (1.0f, sDrive * (1.0f / 3.0f));   // fades in over the first 3 dB of drive
                        }
                        if (sDrive > 0.001f) x += (f.drive.run (x * dg) * comp * 1.2f - x) * jmin (1.0f, sDrive);      // fades in over the first dB, so sweeping Drive up from 0 can't click
                        else f.drive.follow (x);
                        const float wet = f.process (x, c.type, c.mode, c.slope, g, sRes, diode, hpCoeff, slow);
                        d[k] = dry + (wet - dry) * sMix;
                    }
                }
            }
        }

    private:
        double osRate = 96000.0;
        std::array<Filters::Channel, 2> ch;
        Filters::DiodeCoeffs diode;
        float hpCoeff = 0.0f, slow = 0.01f, smoothK = 0.1f, mixK = 0.001f;
        float sFreq = 10.0f, sRes = 0.3f, sDrive = 0.0f, sMix = 1.0f;
        bool primed = false, wasOn = true, preOn = false;
        struct Pre { Filters::Svf a, b; };
        std::array<Pre, 2> pre {};
        float preG = 0.5f;
    };
}
