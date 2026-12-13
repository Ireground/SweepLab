#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// Parameter layout. Every module has a prefix so the bigger 2 osc + 2 noise version only adds entries to modules():
//   o1 = oscillator 1, o1f = the filter after it, n1 = noise 1, n1f = the filter after it  (later: o2, o2f, n2, n2f)
namespace sl
{
    using namespace juce;

    enum class Kind { osc, noise, filter };

    struct ModuleDef
    {
        String prefix, title;
        Kind kind;
        Colour accent;
    };

    inline const std::vector<ModuleDef>& modules()
    {
        static const std::vector<ModuleDef> m {
            { "o1",  "OSC",    Kind::osc,    Colour (0xff5ab4e8) },
            { "o1f", "FILTER", Kind::filter, Colour (0xfff2c14e) },
            { "n1",  "NOISE",  Kind::noise,  Colour (0xffff6f7d) },
            { "n1f", "FILTER", Kind::filter, Colour (0xfff2c14e) } };
        return m;
    }

    inline String pid (const String& prefix, const char* name) { return prefix + "_" + name; }

    // per-module parameter names, in a fixed order (the engine reads them by index)
    inline const std::vector<const char*>& oscNames()    { static const std::vector<const char*> v { "blend", "pw", "voices", "detune", "width", "pitch", "fine", "level", "pan", "attack", "release", "glide" }; return v; }
    inline const std::vector<const char*>& noiseNames()  { static const std::vector<const char*> v { "level", "pan", "width", "attack", "release" }; return v; }
    inline const std::vector<const char*>& filterNames() { static const std::vector<const char*> v { "freq", "res", "drive", "mix" }; return v; }
    inline const std::vector<const char*>& lfoNames()    { static const std::vector<const char*> v { "lfoRate", "lfoDiv", "lfoA1", "lfoA2" }; return v; }
    enum OscP { oBlend, oPw, oVoices, oDetune, oWidth, oPitch, oFine, oLevel, oPan, oAttack, oRelease, oGlide };
    enum NoiseP { nLevel, nPan, nWidth, nAttack, nRelease };
    enum FiltP { fFreq, fRes, fDrive, fMix };
    enum LfoP { lRate, lDiv, lA1, lA2 };

    inline const std::vector<const char*>& namesFor (Kind k) { return k == Kind::osc ? oscNames() : k == Kind::noise ? noiseNames() : filterNames(); }

    // LFO targets per module kind, and the parameter each one moves (for the knob rings)
    inline StringArray lfoTargets (Kind k)
    {
        if (k == Kind::osc)   return { "None", "Pitch", "Level", "Pan", "Saw / Sq", "Pulse width", "Detune", "Width" };
        if (k == Kind::noise) return { "None", "Level", "Pan", "Width" };
        return { "None", "Frequency", "Resonance", "Drive", "Mix" };
    }
    inline std::vector<const char*> lfoTargetParams (Kind k)
    {
        if (k == Kind::osc)   return { "", "pitch", "level", "pan", "blend", "pw", "detune", "width" };
        if (k == Kind::noise) return { "", "level", "pan", "width" };
        return { "", "freq", "res", "drive", "mix" };
    }
    // how far 100 % LFO amount reaches, as a fraction of the knob's travel (for drawing only)
    inline float lfoReach (Kind k, int target)
    {
        if (k == Kind::osc)    return target == 1 ? 0.25f : target == 3 ? 0.5f : 1.0f;
        if (k == Kind::noise)  return target == 2 ? 0.5f : 1.0f;
        return target == 1 ? 0.55f : 1.0f;
    }

    struct Div { const char* name; double beats; };
    inline const std::vector<Div>& lfoDivisions()
    {
        static const std::vector<Div> d {
            { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1 bar", 4.0 }, { "1/2D", 3.0 }, { "1/2", 2.0 }, { "1/2T", 4.0 / 3.0 },
            { "1/4D", 1.5 }, { "1/4", 1.0 }, { "1/4T", 2.0 / 3.0 }, { "1/8D", 0.75 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 },
            { "1/16D", 0.375 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 }, { "1/32", 0.125 } };
        return d;
    }
    inline StringArray lfoShapes() { return { "Sine", "Triangle", "Saw up", "Saw down", "Square", "Random steps", "Smooth random" }; }

    inline StringArray osChoices()      { return { "Off", "2x", "4x", "8x" }; }
    inline StringArray autoRunChoices() { return { "Off", "First note", "Trigger note (C-1)" }; }
    inline StringArray autoLenChoices() { return { "1/2 bar", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars" }; }
    inline double autoLenBars (int i)   { static const double b[] { 0.5, 1, 2, 4, 8, 16, 32 }; return b[jlimit (0, 6, i)]; }
    inline StringArray autoEndChoices() { return { "Drop at release", "Sweep down at release", "Stay at 100 %" }; }

    constexpr int numMacros = 4;

    //==========================================================================
    inline AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        AudioProcessorValueTreeState::ParameterLayout l;
        using F = AudioParameterFloat;
        using C = AudioParameterChoice;
        using A = AudioParameterFloatAttributes;
        auto pct  = [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; };
        auto secs = [] (float v, int) { return v < 1.0f ? String (roundToInt (v * 1000.0f)) + " ms" : String (v, 2) + " s"; };
        auto panTxt = [] (float v, int) { const int p = roundToInt (v * 100.0f); return p == 0 ? String ("C") : (p < 0 ? "L" + String (-p) : "R" + String (p)); };
        auto id = [] (const String& s) { return ParameterID { s, 1 }; };

        for (auto& m : modules())
        {
            const auto p = m.prefix;
            const auto nm = m.title == "FILTER" ? (p.startsWith ("o") ? String ("Osc Filter") : String ("Noise Filter"))
                                                : (m.kind == Kind::osc ? String ("Osc") : String ("Noise"));
            l.add (std::make_unique<AudioParameterBool> (id (pid (p, "on")), nm + " On", true));

            if (m.kind == Kind::osc)
            {
                l.add (std::make_unique<F> (id (pid (p, "blend")), nm + " Saw/Sq", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
                                            A().withStringFromValueFunction ([] (float v, int)
                                            {
                                                const int sq = roundToInt (v * 100.0f);
                                                return sq == 0 ? String ("Saw") : sq == 100 ? String ("Square") : String (100 - sq) + " / " + String (sq);
                                            })));
                l.add (std::make_unique<F> (id (pid (p, "pw")), nm + " Pulse Width", NormalisableRange<float> (0.05f, 0.95f), 0.5f, A().withStringFromValueFunction (pct)));
                l.add (std::make_unique<AudioParameterInt> (id (pid (p, "voices")), nm + " Voices", 1, 16, 7));
                l.add (std::make_unique<F> (id (pid (p, "detune")), nm + " Detune", NormalisableRange<float> (0.0f, 1.0f), 0.35f, A().withStringFromValueFunction (pct)));
                l.add (std::make_unique<F> (id (pid (p, "width")), nm + " Width", NormalisableRange<float> (0.0f, 1.0f), 0.8f, A().withStringFromValueFunction (pct)));
                l.add (std::make_unique<F> (id (pid (p, "pitch")), nm + " Pitch", NormalisableRange<float> (-48.0f, 48.0f), 0.0f,
                                            A().withStringFromValueFunction ([] (float v, int)
                                            { return (v > 0.005f ? "+" : "") + String (v, std::abs (v - std::round (v)) < 0.01f ? 0 : 1) + " st"; })));
                l.add (std::make_unique<F> (id (pid (p, "fine")), nm + " Fine", NormalisableRange<float> (-100.0f, 100.0f), 0.0f,
                                            A().withStringFromValueFunction ([] (float v, int) { return (v > 0.5f ? "+" : "") + String (roundToInt (v)) + " ct"; })));
                l.add (std::make_unique<F> (id (pid (p, "level")), nm + " Level", NormalisableRange<float> (0.0f, 1.0f), 0.8f, A().withStringFromValueFunction (pct)));
                l.add (std::make_unique<F> (id (pid (p, "pan")), nm + " Pan", NormalisableRange<float> (-1.0f, 1.0f), 0.0f, A().withStringFromValueFunction (panTxt)));
                l.add (std::make_unique<F> (id (pid (p, "attack")), nm + " Attack", NormalisableRange<float> (0.001f, 10.0f, 0.0f, 0.3f), 0.005f, A().withStringFromValueFunction (secs)));
                l.add (std::make_unique<F> (id (pid (p, "release")), nm + " Release", NormalisableRange<float> (0.005f, 10.0f, 0.0f, 0.3f), 0.3f, A().withStringFromValueFunction (secs)));
                l.add (std::make_unique<F> (id (pid (p, "glide")), nm + " Glide", NormalisableRange<float> (0.0f, 2.0f, 0.0f, 0.4f), 0.0f,
                                            A().withStringFromValueFunction ([] (float v, int)
                                            { return v < 0.001f ? String ("Off") : v < 1.0f ? String (roundToInt (v * 1000.0f)) + " ms" : String (v, 2) + " s"; })));
            }
            else if (m.kind == Kind::noise)
            {
                l.add (std::make_unique<F> (id (pid (p, "level")), nm + " Level", NormalisableRange<float> (0.0f, 1.0f), 0.8f, A().withStringFromValueFunction (pct)));
                l.add (std::make_unique<F> (id (pid (p, "pan")), nm + " Pan", NormalisableRange<float> (-1.0f, 1.0f), 0.0f, A().withStringFromValueFunction (panTxt)));
                l.add (std::make_unique<F> (id (pid (p, "width")), nm + " Width", NormalisableRange<float> (0.0f, 2.0f), 1.0f, A().withStringFromValueFunction (pct)));
                l.add (std::make_unique<C> (id (pid (p, "channels")), nm + " Channels", StringArray { "Stereo", "Mono" }, 0));
                l.add (std::make_unique<C> (id (pid (p, "colour")), nm + " Colour", StringArray { "White", "Pink", "Brown" }, 0));
                l.add (std::make_unique<F> (id (pid (p, "attack")), nm + " Attack", NormalisableRange<float> (0.001f, 10.0f, 0.0f, 0.3f), 0.005f, A().withStringFromValueFunction (secs)));
                l.add (std::make_unique<F> (id (pid (p, "release")), nm + " Release", NormalisableRange<float> (0.005f, 10.0f, 0.0f, 0.3f), 0.3f, A().withStringFromValueFunction (secs)));
            }
            else
            {
                l.add (std::make_unique<C> (id (pid (p, "type")), nm + " Type", StringArray { "Moog Ladder", "Sallen-Key", "State Variable", "Acid", "Scream" }, 2));
                l.add (std::make_unique<C> (id (pid (p, "mode")), nm + " Mode", StringArray { "Low-pass", "High-pass", "Band-pass" }, 0));
                l.add (std::make_unique<C> (id (pid (p, "slope")), nm + " Slope", StringArray { "6 dB", "12 dB", "24 dB" }, 2));
                l.add (std::make_unique<F> (id (pid (p, "freq")), nm + " Frequency", NormalisableRange<float> (20.0f, 20000.0f, 0.0f, 0.25f), 1000.0f,
                                            A().withLabel ("Hz").withStringFromValueFunction ([] (float v, int)
                                            { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz"; })));
                l.add (std::make_unique<F> (id (pid (p, "res")), nm + " Resonance", NormalisableRange<float> (0.0f, 1.0f), 0.3f, A().withStringFromValueFunction (pct)));
                l.add (std::make_unique<F> (id (pid (p, "drive")), nm + " Drive", NormalisableRange<float> (0.0f, 24.0f), 0.0f,
                                            A().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
                l.add (std::make_unique<F> (id (pid (p, "mix")), nm + " Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f, A().withStringFromValueFunction (pct)));
            }

            // this module's LFO
            StringArray divNames;
            for (auto& d : lfoDivisions()) divNames.add (d.name);
            l.add (std::make_unique<C> (id (pid (p, "lfoShape")), nm + " LFO Shape", lfoShapes(), 0));
            l.add (std::make_unique<C> (id (pid (p, "lfoMode")), nm + " LFO Mode", StringArray { "Synced", "Free" }, 0));
            l.add (std::make_unique<C> (id (pid (p, "lfoDiv")), nm + " LFO Division", divNames, 7));
            l.add (std::make_unique<F> (id (pid (p, "lfoRate")), nm + " LFO Rate", NormalisableRange<float> (0.02f, 30.0f, 0.0f, 0.3f), 2.0f,
                                        A().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return String (v, v < 1.0f ? 2 : 1) + " Hz"; })));
            const auto targets = lfoTargets (m.kind);
            for (int k = 1; k <= 2; ++k)
            {
                l.add (std::make_unique<C> (id (pid (p, ("lfoT" + String (k)).toRawUTF8())), nm + " LFO Target " + String (k), targets, 0));
                l.add (std::make_unique<F> (id (pid (p, ("lfoA" + String (k)).toRawUTF8())), nm + " LFO Amount " + String (k), NormalisableRange<float> (-100.0f, 100.0f), 0.0f,
                                            A().withStringFromValueFunction ([] (float v, int) { return (v > 0.5f ? "+" : "") + String (roundToInt (v)) + " %"; })));
            }
        }

        // global
        l.add (std::make_unique<F> (id ("volume"), "Volume", NormalisableRange<float> (-36.0f, 6.0f), 0.0f,
                                    A().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return v <= -35.9f ? String ("-inf") : String (v, 1) + " dB"; })));
        l.add (std::make_unique<C> (id ("osLive"), "Oversampling Live", osChoices(), 1));
        l.add (std::make_unique<C> (id ("osRender"), "Oversampling Render", osChoices(), 3));
        l.add (std::make_unique<F> (id ("master"), "Master", NormalisableRange<float> (0.0f, 1.0f), 0.0f, A().withStringFromValueFunction (pct)));
        for (int i = 1; i <= numMacros; ++i)
            l.add (std::make_unique<F> (id ("macro" + String (i)), "Macro " + String (i), NormalisableRange<float> (0.0f, 1.0f), 0.0f, A().withStringFromValueFunction (pct)));
        l.add (std::make_unique<C> (id ("autoRun"), "Auto-run", autoRunChoices(), 0));
        l.add (std::make_unique<C> (id ("autoLen"), "Auto-run Length", autoLenChoices(), 4));
        l.add (std::make_unique<C> (id ("autoEnd"), "Auto-run End", autoEndChoices(), 0));
        return l;
    }

    // a parameter a macro can move: every knob of the modules, plus the LFO rate/division/amounts
    inline bool isAssignable (const RangedAudioParameter& p)
    {
        const auto id = p.getParameterID();
        if (! id.contains ("_")) return false;   // global ones
        if (dynamic_cast<const AudioParameterChoice*> (&p) != nullptr) return id.endsWith ("_lfoDiv");
        return dynamic_cast<const AudioParameterBool*> (&p) == nullptr;
    }
}
