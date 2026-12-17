#pragma once
#include <cmath>
#include <algorithm>

// All filters run at 4x the sample rate (see MultiFilterProcessor). g = tan(pi * fc / fsOversampled).
namespace Filters
{
    enum Type { moog = 0, sallenKey, stateVariable, acid, scream };
    enum Mode { lowPass = 0, highPass, bandPass };
    enum Slope { s6 = 0, s12, s24 };

    inline float sat (float x) { return std::tanh (x); }
    inline float soft (float x, float room) { return room * std::tanh (x / room); }      // nearly a straight line far below 'room'

    // Holds the resonance in check by turning it down a little when it rings loudly, instead of clipping it on every swing.
    // Clipping inside the loop is what made noise sound gritty at high resonance; the Drive knob is there for grit.
    struct Calm
    {
        float e = 0.0f;
        float gain (float signal, float coeff, float level = 0.3f)
        {
            e += (signal * signal - e) * coeff;
            return 1.0f - 0.2f * e / (e + level * level * 0.5f);
        }
    };
    // louder resonance, same loudness overall
    inline float makeup (float res, float dB) { return std::pow (10.0f, -dB * 0.05f * res * res); }

    //==========================================================================
    // Anti-aliased tanh (first-order antiderivative method): the drive stage. Instead of tanh(x) it uses the
    // average of tanh over the step between samples, which removes most of the harmonics that would fold back.
    struct AdaaTanh
    {
        double xp = 0.0, Fp = 0.0;
        static double F (double x) { const double a = std::fabs (x); return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453; }
        float run (float in)
        {
            const double x = in, Fx = F (x), d = x - xp;
            const double y = std::fabs (d) > 1.0e-5 ? (Fx - Fp) / d : std::tanh (0.5 * (x + xp));
            xp = x; Fp = Fx;
            return (float) y;
        }
        void follow (float in) { xp = in; Fp = F (in); }   // keeps the state current while drive is off
    };

    //==========================================================================
    struct OnePole   // TPT one-pole
    {
        float s = 0.0f;
        float lp (float x, float G) { const float v = (x - s) * G; const float y = v + s; s = y + v; return y; }
        float hp (float x, float G) { return x - lp (x, G); }
        float run (float x, float G, int mode) { return mode == highPass ? hp (x, G) : lp (x, G); }
    };

    //==========================================================================
    struct Svf   // Simper/Zavalishin TPT state variable
    {
        float ic1 = 0.0f, ic2 = 0.0f;
        float run (float x, float g, float k, int mode)
        {
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            switch (mode)
            {
                case highPass: return x - k * v1 - v2;
                case bandPass: return v1 * k;
                default:       return v2;
            }
        }
    };

    //==========================================================================
    // Moog ladder, zero-delay feedback, saturating input. Slopes from the stage taps (Xpander style).
    struct Ladder
    {
        float s[4] {};
        Calm calm;
        float run (float x, float g, float res, int mode, int slope, float slow)
        {
            const float G = g / (1.0f + g), b = 1.0f / (1.0f + g);
            const float k0 = res * 4.08f, k = k0 * calm.gain (s[3], slow, 0.45f);   // just past 4: it starts to sing at 100 %
            const float sigma = G * G * G * b * s[0] + G * G * b * s[1] + G * b * s[2] + b * s[3];
            float u = (x - k * sigma) / (1.0f + k * G * G * G * G);
            u = soft (u, 4.0f);
            float y[5]; y[0] = u;
            for (int i = 0; i < 4; ++i)
            {
                const float v = (y[i] - s[i]) * G;
                y[i + 1] = v + s[i];
                s[i] = y[i + 1] + v;
            }
            const float comp = (1.0f + k0 * 0.85f);   // keeps the level steady as resonance goes up
            if (mode == lowPass)  return (slope == s6 ? y[1] : slope == s12 ? y[2] : y[4]) * comp;
            if (mode == highPass) return slope == s6 ? (y[0] - y[1]) * comp
                                       : slope == s12 ? (y[0] - 2 * y[1] + y[2]) * comp
                                       : (y[0] - 4 * y[1] + 6 * y[2] - 4 * y[3] + y[4]);
            return slope == s24 ? 4.0f * (y[2] - 2 * y[3] + y[4]) * (1.0f + k0 * 0.2f)
                                : 2.0f * (y[1] - y[2]) * (1.0f + k0 * 0.3f);
        }
    };

    //==========================================================================
    // Korg-35 (MS-20) low-pass core. maxK > 2 lets it self-oscillate (the saturator keeps it in check).
    struct Korg35
    {
        float z1 = 0, z2 = 0, z3 = 0;
        float lastLp1 = 0.0f;
        Calm calm;
        float run (float x, float g, float K0, float room, float slow)
        {
            const float K = K0 * calm.gain (z2, slow, 0.6f);
            const float G = g / (1.0f + g);
            const float lpf2Beta = (K - K * G) / (1.0f + g);
            const float hpf1Beta = -1.0f / (1.0f + g);
            const float alpha0 = 1.0f / (1.0f - K * G + K * G * G);
            float v = (x - z1) * G; const float y1 = v + z1; z1 = y1 + v;
            lastLp1 = y1;
            const float s35 = hpf1Beta * z3 + lpf2Beta * z2;
            float u = alpha0 * (y1 + s35);
            u = soft (u, room);
            v = (u - z2) * G; const float lp2 = v + z2; z2 = lp2 + v;
            const float y = K * lp2;
            v = (y - z3) * G; const float lp3 = v + z3; z3 = lp3 + v;
            return y / K;
        }
    };

    //==========================================================================
    // Diode ladder ("Acid", 303-style): four coupled stages, solved implicitly (trapezoidal) so it stays
    // stable and in tune up to the top; saturating input and feedback, with a 150 Hz high-pass in the
    // feedback path, which makes the resonance thin and squelchy at low cutoffs.
    struct DiodeCoeffs
    {
        float P[4][4] {}, Q[4] {};
        float k = 0.0f;
        void set (float a /* = tan(w/2fs) */, float res)
        {
            // y' = w (A y + B u)
            const float A[4][4] = { { -2, 2, 0, 0 }, { 1, -2, 1, 0 }, { 0, 1, -2, 1 }, { 0, 0, 1, -2 } };
            const float B[4] = { 2, 0, 0, 0 };
            float M[4][8];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                {
                    M[r][c] = (r == c ? 1.0f : 0.0f) - a * A[r][c];
                    M[r][c + 4] = (r == c ? 1.0f : 0.0f);
                }
            for (int c = 0; c < 4; ++c)   // Gauss-Jordan inverse of (I - aA)
            {
                int piv = c;
                for (int r = c + 1; r < 4; ++r) if (std::fabs (M[r][c]) > std::fabs (M[piv][c])) piv = r;
                if (piv != c) for (int j = 0; j < 8; ++j) std::swap (M[c][j], M[piv][j]);
                const float d = M[c][c];
                for (int j = 0; j < 8; ++j) M[c][j] /= d;
                for (int r = 0; r < 4; ++r)
                    if (r != c)
                    {
                        const float f = M[r][c];
                        for (int j = 0; j < 8; ++j) M[r][j] -= f * M[c][j];
                    }
            }
            for (int r = 0; r < 4; ++r)
            {
                for (int c = 0; c < 4; ++c)
                {
                    float sum = 0.0f;   // inv * (I + aA)
                    for (int j = 0; j < 4; ++j) sum += M[r][j + 4] * ((j == c ? 1.0f : 0.0f) + a * A[j][c]);
                    P[r][c] = sum;
                }
                float q = 0.0f;
                for (int j = 0; j < 4; ++j) q += M[r][j + 4] * 2.0f * a * B[j];
                Q[r] = q;
            }
            k = res;
        }
    };

    // resonance amount for the diode ladder: 100 % sits just past the point where it starts to self-oscillate.
    // That point depends on the cutoff relative to the (oversampled) rate, measured for a = tan(pi * fc * 0.71 / fs),
    // so Acid behaves the same with oversampling off, 2x, 4x or 8x.
    inline float acidK (float fc, float res, float a)
    {
        static const float as[]  = { 0.02f, 0.05f, 0.1f, 0.2f, 0.3f, 0.5f, 0.8f, 1.2f, 2.0f, 3.0f, 5.0f };
        static const float thr[] = { 22.2f, 17.6f, 15.1f, 12.5f, 10.7f, 8.4f, 6.3f, 4.8f, 3.2f, 2.25f, 1.41f };
        float t;
        if (a <= as[0])
            t = std::max (thr[0], 19.1f * std::pow (std::max (fc, 20.0f) / 1000.0f, -0.21f));   // low cutoffs: the feedback high-pass takes over
        else if (a >= as[10]) t = thr[10];
        else
        {
            int i = 0;
            while (a > as[i + 1]) ++i;
            const float u = (std::log (a) - std::log (as[i])) / (std::log (as[i + 1]) - std::log (as[i]));
            t = thr[i] + (thr[i + 1] - thr[i]) * u;
        }
        return std::pow (std::max (0.0f, res), 0.7f) * t * 1.03f;
    }
    inline float acidA (float fc, double fsOs) { return (float) std::tan (3.14159265358979 * std::min ((double) fc * 0.71, fsOs * 0.45) / fsOs); }
    constexpr float acidFeedbackHpHz = 100.0f;

    struct Diode
    {
        float y[4] {};
        float hpS = 0.0f;
        Calm calm;
        float run (float x, const DiodeCoeffs& c, float hpCoeff, int mode, int slope, float slow)
        {
            const float fb = c.k * calm.gain (y[3], slow, 0.1f) * soft (y[3], 2.0f);
            hpS += (fb - hpS) * hpCoeff;
            const float u = soft (x - (fb - hpS), 3.0f);
            float n[4];
            for (int r = 0; r < 4; ++r)
                n[r] = c.P[r][0] * y[0] + c.P[r][1] * y[1] + c.P[r][2] * y[2] + c.P[r][3] * y[3] + c.Q[r] * u;
            for (int r = 0; r < 4; ++r) y[r] = n[r];
            const float comp = 1.0f + c.k * 0.4f;
            float out;
            if (mode == lowPass)  out = (slope == s6 ? y[0] * 0.25f : slope == s12 ? y[1] * (1.0f / 3.0f) : y[3]) * comp;
            else if (mode == highPass) out = slope == s6 ? (u - y[0]) : slope == s12 ? (u - 2 * y[0] + y[1]) : (u - 4 * y[0] + 6 * y[1] - 4 * y[2] + y[3]);
            else out = (slope == s24 ? 4.0f * (y[1] - 2 * y[2] + y[3]) : 0.5f * (y[0] - y[1])) * (1.0f + c.k * 0.07f);
            return soft (out, 3.0f);
        }
    };

    //==========================================================================
    struct Channel
    {
        Ladder ladder;
        Korg35 korg;
        Svf svf, svf2;
        OnePole one, one2;
        Diode diode;
        AdaaTanh drive;
        float made = 1.0f, madeFor = -1.0f;
        int madeKind = -1;

        void reset() { *this = {}; }

        float process (float x, int type, int mode, int slope, float g, float res, const DiodeCoeffs& dc, float hpCoeff, float slow)      // slow: one-pole coefficient of about 4 ms
        {
            float y = 0.0f;
            const float G = g / (1.0f + g);
            switch (type)
            {
                case moog:
                    y = ladder.run (x, g, res, mode, slope, slow);
                    break;
                case acid:
                    // a diode ladder is a low-pass by nature: its high-pass comes from the ladder
                    y = mode == highPass ? ladder.run (x, g, res, highPass, slope, slow) : diode.run (x, dc, hpCoeff, mode, slope, slow);
                    break;
                case stateVariable:
                {
                    const float k = 2.0f - 1.95f * res;
                    if (slope == s6) y = mode == bandPass ? svf.run (x, g, k, bandPass) : one.run (x, G, mode);
                    else if (slope == s12) y = svf.run (x, g, k, mode);
                    else
                    {
                        // 24 dB: a flat Butterworth pair at 0 % resonance, the first stage takes the resonance
                        const float k1 = mode == bandPass ? k : 0.765f + (0.05f - 0.765f) * res;
                        y = svf2.run (svf.run (x, g, k1, mode), g, mode == bandPass ? 1.4f : 1.848f, mode);
                    }
                    break;
                }
                case sallenKey:
                case scream:
                {
                    const bool sc = type == scream;
                    const float K = sc ? 0.01f + res * 2.2f : 0.01f + res * 1.94f;
                    const float lp = korg.run (x, g, K, sc ? 3.0f : 4.0f, slow);
                    float out = mode == highPass ? one2.hp ((x - lp) * 0.9f, G)      // 12 dB high-pass with the resonant peak
                              : mode == bandPass ? (korg.lastLp1 - lp) * 1.6f
                              : lp;
                    if (slope == s6) out = mode == bandPass ? svf.run (x, g, 2.0f - 1.9f * res, bandPass) : one.run (x, G, mode);
                    else if (slope == s24) out = svf2.run (out, g, mode == bandPass ? 1.4f : 1.85f, mode);
                    y = sc ? sat (out * 0.7f) / 0.7f : out;
                    break;
                }
                default: y = x;
            }
            // resonance adds level, most of all on noise: take it back, so a sweep stays even and nothing hits the ceiling below
            static const float less[5][3] = { { 10, 4, 14 }, { 3, 2, 7 }, { 9, 9, 0 }, { 6, 4, 11 }, { 2, 2, 5 } };      // dB at 100 %: low, high, band-pass
            if (res != madeFor || type * 3 + mode != madeKind) { madeFor = res; madeKind = type * 3 + mode; made = makeup (res, less[type][mode]); }
            y *= made;
            if (! std::isfinite (y)) { reset(); y = 0.0f; }
            // safety ceiling: perfectly linear below 0 dBFS, only rounds off peaks above it (max +6 dB)
            const float ay = std::fabs (y);
            return ay <= 1.0f ? y : std::copysign (1.0f + sat (ay - 1.0f), y);
        }
    };
}
