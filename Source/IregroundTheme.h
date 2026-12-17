#pragma once
#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif

// =============================================================================
// Ireground shared theme (same file in every Ireground plugin).
//
// Four skins (Midnight / Silver / Graphite / Simple) plus the VerseCut-style adjusters:
// brightness, accent colour, background tint and tint strength. Each skin keeps its
// own adjustments. Everything is saved in one file, so changing the theme in one
// plugin changes it in all of them (open windows follow within about a second).
//   %APPDATA%/Ireground/PluginTheme.json   (full theme)
//   %APPDATA%/Ireground/PluginSkin.txt     (skin name only, read by older builds)
//
// A plugin can also have one skin of its own (PlugRack's Grid look): set localSkin() before
// ensureLoaded(). It stays in that plugin's own file until a shared skin is picked anywhere.
// Drawing only: no effect on audio or CPU.
// =============================================================================
namespace ith
{
    using juce::Colour;
    namespace Colours = juce::Colours;

    struct TintSwatch { float hue, sat; const char* name; };
    inline const TintSwatch tints[] = {
        { 0, 0, "Grey" }, { 211, 32, "Blue" }, { 212, 14, "Slate" }, { 30, 30, "Warm" }, { 140, 22, "Green" },
        { 265, 28, "Purple" }, { 345, 28, "Rose" }, { 45, 35, "Sand" }, { 357, 70, "Red" } };
    constexpr int numTints = 9;

    inline const juce::uint32 accents[] = { 0xff5ab4e8, 0xff4cc9b0, 0xff6fd08c, 0xffb08cf0, 0xffe86aa8, 0xfff0784a, 0xffff5f55 };
    constexpr int numAccents = 7;

    // knob looks: 0 = dark gradient, 1 = black (tape machine), 2 = silver with accent ring, 3 = flat dark with accent ring and pointer (Graphite),
    // 4 = an arc with a round handle (Simple: flat panels, one colour per plugin)
    struct SkinDef { const char* name; float bright; juce::uint32 accent; int tint; juce::uint32 highlight; int knobStyle; float shadow; float tintStrength = 1.0f; };
    inline const SkinDef skins[] = {
        { "Midnight", 0.85f, 0xff5ab4e8, 1, 0xfff2c14e, 0, 0.50f },
        { "Silver",   0.05f, 0xff5ab4e8, 2, 0xff7c62d8, 1, 0.22f },
        { "Graphite", 0.85f, 0xff6bdecb, 2, 0xff6e9de8, 3, 0.50f, 0.45f },
        { "Simple",   0.85f, 0x00000000, 1, 0xffffffff, 4, 0.35f },      // no accent of its own: each plugin brings its colour
    };
    constexpr int numSkins = 4;

    // The plugin's own colour, used by the Simple skin until the user picks another accent. Set it before ensureLoaded().
    inline Colour& ownAccent() { static Colour c { 0xff5cc4ff }; return c; }

    struct Adjust { float bright; Colour accent; int tint; float tintStrength; };

    // the plugin's own skin, if it has one: index numSkins
    struct LocalSkin { bool used = false; SkinDef def { "", 0.85f, 0xffffffff, 0, 0xffffffff, 0, 0.5f }; juce::File file; };
    inline LocalSkin& localSkin() { static LocalSkin l; return l; }
    inline int skinCount() { return numSkins + (localSkin().used ? 1 : 0); }
    inline const SkinDef& skinDef (int i) { return i < numSkins ? skins[i] : localSkin().def; }

    struct State
    {
        int skin = 0;
        Adjust adj[numSkins + 1];
        State() { for (int i = 0; i <= numSkins; ++i) adj[i] = defaults (i); }
        static Adjust defaults (int i) { const auto& s = skinDef (i); return { s.bright, Colour (s.accent), s.tint, s.tintStrength }; }
        Adjust& cur() { return adj[skin]; }
        Colour accentNow() const { const auto c = adj[skin].accent; return c.isTransparent() ? ownAccent() : c; }
    };

    struct Palette
    {
        bool dark = true;
        Colour bgTop, bg, panel, inset, inset2, line, track, beat, text, label, hover, accent, highlight,
               knobTop, knobBottom, knobFace, knobPointer, teal, purple, green, orange, red;
        float shadow = 0.5f;
        int knobStyle = 0;
        int version = 0;   // bumps on every change, so editors know when to repaint
    };

    inline State& state()     { static State s; return s; }
    inline Palette& palette() { static Palette p; return p; }

    // text/icon colour that reads well on top of a filled colour
    inline Colour onColour (Colour fill) { return fill.getPerceivedBrightness() > 0.6f ? Colour (0xff10161d) : Colour (0xfffafbfc); }

    inline Colour hsl (float h, float s, float l)
    {
        return Colour::fromHSL (h / 360.0f, juce::jlimit (0.0f, 1.0f, s / 100.0f), juce::jlimit (0.0f, 1.0f, l / 100.0f), 1.0f);
    }

    inline void rebuild()
    {
        auto& st = state(); auto& p = palette();
        const auto& sk = skinDef (st.skin);
        const auto& a = st.adj[st.skin];
        const float b = juce::jlimit (0.0f, 1.0f, a.bright);
        p.dark = b >= 0.5f;
        const auto& t = tints[juce::jlimit (0, numTints - 1, a.tint)];
        const float h = t.hue, ts = t.sat * juce::jlimit (0.0f, 1.0f, a.tintStrength);

        // lightness per role: dark-side values are Midnight's at its default brightness,
        // light-side values are the Silver look; brightness slides them darker/lighter.
        const float off = p.dark ? 14.0f - 40.0f * (b - 0.5f) : -36.0f * b;
        auto L = [&] (float dark, float light) { return (p.dark ? dark : light) + off; };
        p.bgTop  = hsl (h, ts,        L (19, 94));
        p.bg     = hsl (h, ts * 1.1f, L (10, 82));
        p.panel  = hsl (h, ts * 1.15f, L (9, 97));
        p.inset  = hsl (h, ts,        L (13, 92));
        p.inset2 = hsl (h, ts,        L (19, 86));
        p.hover  = hsl (h, ts,        L (16, 90));
        p.line   = hsl (h, ts * 0.9f, L (23, 78));
        p.track  = hsl (h, ts * 0.75f, L (30, 76));
        p.beat   = hsl (h, ts * 0.75f, L (28, 72));
        if (p.dark && sk.knobStyle == 3)
        {
            // Graphite: charcoal panels on a near-black centre
            auto G = [&] (float l) { return hsl (h, ts, l + off); };
            p.bgTop = G (14.5f); p.bg = G (4.9f); p.panel = G (15.8f); p.inset = G (10.0f); p.inset2 = G (20.0f);
            p.hover = G (24.0f); p.line = G (22.0f); p.track = G (31.0f); p.beat = G (28.0f);
        }
        if (p.dark && sk.knobStyle == 4)
        {
            // Simple: a flat navy body, a lighter header, dark wells. inset2 = header, panel = body, inset = well.
            auto S = [&] (float l, float s) { return hsl (h, ts * s, l + off); };
            p.bg = S (8.6f, 1.0f); p.bgTop = S (12.5f, 0.95f); p.inset = S (12.9f, 1.0f); p.panel = S (19.2f, 0.97f); p.inset2 = S (27.3f, 0.79f);
            p.hover = S (24.0f, 0.9f); p.line = S (23.5f, 0.8f); p.track = S (36.0f, 0.65f); p.beat = S (30.0f, 0.7f);
        }
        p.text   = p.dark ? hsl (h, std::min (ts, 30.0f), 93) : hsl (h, std::min (ts, 20.0f), 17);
        p.label  = p.dark ? hsl (h, std::min (ts, 22.0f), 62) : hsl (h, std::min (ts, 14.0f), 42);

        // accent and the other section colours: darker on light backgrounds so they stay readable
        auto fit = [&] (Colour c)
        {
            if (p.dark) return c;
            return Colour::fromHSL (c.getHue(), std::min (1.0f, c.getSaturation() * 0.95f), std::min (c.getLightness(), 0.48f), 1.0f);
        };
        if (p.dark && sk.knobStyle == 4) p.label = hsl (h, std::min (ts, 22.0f), 76);
        p.accent    = fit (st.accentNow());
        p.highlight = fit (Colour (sk.highlight));
        p.teal   = fit (Colour (0xff4cc9b0));
        p.purple = fit (Colour (0xffb08cf0));
        p.green  = fit (Colour (0xff6fd08c));
        p.orange = fit (Colour (0xfff0a04e));
        p.red    = fit (Colour (0xffe8615a));

        p.knobStyle = sk.knobStyle;
        p.shadow = sk.shadow;
        switch (sk.knobStyle)
        {
            case 1:  p.knobTop = Colour (0xff3d4046); p.knobBottom = Colour (0xff0e0f11); p.knobFace = Colour (0xff17181b); p.knobPointer = Colours::white; break;
            case 2:  p.knobTop = Colour (0xfff6f8fa); p.knobBottom = Colour (0xffa3adb8); p.knobFace = Colour (0xffe9edf1); p.knobPointer = hsl (h, 70, 24); break;
            case 3:  p.knobTop = hsl (h, ts, 25); p.knobBottom = hsl (h, ts, 17); p.knobFace = hsl (h, ts, 19); p.knobPointer = p.accent; break;
            default: p.knobTop = hsl (h, ts * 0.7f, 30); p.knobBottom = hsl (h, ts * 0.9f, 13); p.knobFace = hsl (h, ts, 11); p.knobPointer = Colours::white; break;
        }
        ++p.version;
    }

    // ---- shared file
    inline juce::File folder() { return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Ireground"); }
    inline juce::File themeFile() { return folder().getChildFile ("PluginTheme.json"); }
    inline juce::File skinFile()  { return folder().getChildFile ("PluginSkin.txt"); }

    inline juce::Time& loadedTime() { static juce::Time t; return t; }

    inline juce::var toVar (const Adjust& a)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("bright", a.bright);
        o->setProperty ("accent", a.accent.isTransparent() ? juce::String ("own") : a.accent.toDisplayString (false));
        o->setProperty ("tint", a.tint);
        o->setProperty ("tintStrength", a.tintStrength);
        return juce::var (o);
    }

    inline void fromVar (const juce::var& o, Adjust& a)
    {
        if (! o.isObject()) return;
        if (o.hasProperty ("bright"))       a.bright = juce::jlimit (0.0f, 1.0f, (float) o["bright"]);
        if (o.hasProperty ("accent"))       a.accent = o["accent"].toString() == "own" ? Colour() : Colour::fromString ("ff" + o["accent"].toString().getLastCharacters (6));
        if (o.hasProperty ("tint"))         a.tint = juce::jlimit (0, numTints - 1, (int) o["tint"]);
        if (o.hasProperty ("tintStrength")) a.tintStrength = juce::jlimit (0.0f, 1.0f, (float) o["tintStrength"]);
    }

    inline int skinIndex (const juce::String& n)
    {
        auto name = n.trim();
        if (name.equalsIgnoreCase ("Crimson")) name = "Graphite";      // Graphite took its place
        for (int i = 0; i < numSkins; ++i) if (name.equalsIgnoreCase (skins[i].name)) return i;
        return -1;
    }

    // the skin chosen for all plugins (as text, so it can be compared)
    inline juce::String sharedSkinName()
    {
        const auto sf = skinFile();
        if (sf.existsAsFile() && sf.getLastModificationTime() > themeFile().getLastModificationTime() + juce::RelativeTime::seconds (1))
            return sf.loadFileAsString().trim();      // picked in an older plugin build
        return juce::JSON::parse (themeFile())["skin"].toString();
    }

    inline void saveLocal()
    {
        auto& l = localSkin();
        if (! l.used) return;
        auto* o = new juce::DynamicObject();
        o->setProperty ("active", state().skin == numSkins);
        o->setProperty ("sharedSkin", sharedSkinName());     // picking another shared skin later switches away
        o->setProperty ("adjust", toVar (state().adj[numSkins]));
        l.file.getParentDirectory().createDirectory();
        l.file.replaceWithText (juce::JSON::toString (juce::var (o)));
    }

    inline void save()
    {
        auto& st = state();
        if (st.skin < numSkins)
        {
            // keep whatever other plugins stored for skins this build doesn't know
            auto* per = new juce::DynamicObject();
            juce::var keep (per);
            const auto stored = juce::JSON::parse (themeFile());
            if (auto* old = stored["skins"].getDynamicObject())
                for (auto& nv : old->getProperties()) per->setProperty (nv.name, nv.value);
            for (int i = 0; i < numSkins; ++i) per->setProperty (skins[i].name, toVar (st.adj[i]));
            auto* root = new juce::DynamicObject();
            juce::var rootVar (root);
            root->setProperty ("skin", skins[st.skin].name);
            root->setProperty ("skins", keep);
            folder().createDirectory();
            themeFile().replaceWithText (juce::JSON::toString (rootVar));
            skinFile().replaceWithText (skins[st.skin].name);
            loadedTime() = juce::jmax (themeFile().getLastModificationTime(), skinFile().getLastModificationTime());
        }
        saveLocal();
    }

    inline void load()
    {
        auto& st = state();
        st = State();
        const auto v = juce::JSON::parse (themeFile());
        if (v.isObject())
            for (int i = 0; i < numSkins; ++i) fromVar (v["skins"][skins[i].name], st.adj[i]);
        const auto shared = sharedSkinName();
        st.skin = juce::jmax (0, skinIndex (shared));

        if (auto& l = localSkin(); l.used)
        {
            const auto o = juce::JSON::parse (l.file);
            fromVar (o["adjust"], st.adj[numSkins]);
            const bool first = ! o.isObject();       // first run: start with the plugin's own look
            if (first || ((bool) o["active"] && o["sharedSkin"].toString() == shared)) st.skin = numSkins;
            if (first) saveLocal();
        }
        loadedTime() = juce::jmax (themeFile().getLastModificationTime(), skinFile().getLastModificationTime());
        rebuild();
    }

    // call about once a second from an editor's timer; true if the theme changed
    inline bool poll()
    {
        const auto t = juce::jmax (themeFile().getLastModificationTime(), skinFile().getLastModificationTime());
        if (t == loadedTime()) return false;
        load();
        return true;
    }

    inline void ensureLoaded() { static bool done = false; if (! done) { done = true; load(); } }
}
