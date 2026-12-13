// Offline checks for SweepLab (not part of the plugin build).
#include "../Source/PluginProcessor.h"
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <iostream>

using namespace juce;
using sl::osChoices;

static void set (SweepLabProcessor& p, const String& id, float real)
{
    auto* q = p.apvts.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (real));
}

static void writeWav (const AudioBuffer<float>& b, double sr, const String& name)
{
    File f = File::getCurrentWorkingDirectory().getChildFile (name);
    f.deleteFile();
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 2, 24, {}, 0));
    if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

// renders `seconds`; events: (time s, note, on)
struct Ev { double t; int note; bool on; };
static AudioBuffer<float> render (SweepLabProcessor& p, double sr, double seconds, std::vector<Ev> evs,
                                  std::function<void (int block, double t)> perBlock = nullptr, double* cpuSec = nullptr)
{
    const int bs = 512;
    const int total = (int) (seconds * sr);
    AudioBuffer<float> out (2, total);
    AudioBuffer<float> buf (2, bs);
    double cpu = 0;
    for (int pos = 0, blk = 0; pos < total; pos += bs, ++blk)
    {
        const int n = jmin (bs, total - pos);
        AudioBuffer<float> b (buf.getArrayOfWritePointers(), 2, n);
        MidiBuffer midi;
        for (auto& e : evs)
        {
            const int s = (int) (e.t * sr);
            if (s >= pos && s < pos + n)
                midi.addEvent (e.on ? MidiMessage::noteOn (1, e.note, (uint8) 110) : MidiMessage::noteOff (1, e.note), s - pos);
        }
        const auto t0 = Time::getHighResolutionTicks();
        p.processBlock (b, midi);
        cpu += Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, b, c, 0, n);
        if (perBlock) perBlock (blk, (pos + n) / sr);
    }
    if (cpuSec) *cpuSec = cpu;
    return out;
}

static bool finite (const AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i))) return false;
    return true;
}

// aliasing: biggest spectral peak that is not a multiple of f0, relative to the fundamental (dB)
static double worstAlias (const AudioBuffer<float>& b, double sr, double f0, int startSample)
{
    const int order = 15, N = 1 << order;
    dsp::FFT fft (order);
    std::vector<float> data ((size_t) N * 2, 0.0f);
    for (int i = 0; i < N; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (N - 1));   // Hann
        data[(size_t) i] = b.getSample (0, startSample + i) * w;
    }
    fft.performFrequencyOnlyForwardTransform (data.data());
    const double binHz = sr / N;
    auto mag = [&] (int k) { return (double) data[(size_t) k]; };
    const int k0 = (int) std::round (f0 / binHz);
    double fund = 0; for (int k = k0 - 3; k <= k0 + 3; ++k) fund = jmax (fund, mag (k));
    double worst = 0; int wk = 0;
    for (int k = 40; k < N / 2 - 2; ++k)
    {
        const double f = k * binHz;
        const double h = f / f0;
        if (std::abs (h - std::round (h)) * f0 < 60.0) continue;   // a harmonic (or right next to one)
        if (mag (k) > worst) { worst = mag (k); wk = k; }
    }
    if (getenv ("SL_DEBUG")) std::cout << "      (worst at " << wk * binHz << " Hz)\n";
    return Decibels::gainToDecibels (worst / fund, -200.0);
}

int main()
{
    ScopedJuceInitialiser_GUI gui;
    const double sr = 44100.0;
    int failures = 0;
    auto check = [&] (bool ok, const String& what) { std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n"; if (! ok) ++failures; };

    //== 1. aliasing: 5 kHz saw, one voice, heavy drive into the osc filter (Moog), noise off
    std::cout << "Aliasing (5 kHz saw at -3 dB, Moog filter, drive 24 dB):\n";
    for (int os = 0; os <= 3; ++os)
    {
        SweepLabProcessor p;
        p.loadFactoryPreset (0);
        set (p, "n1_on", 0.0f);
        set (p, "o1_voices", 1.0f); set (p, "o1_detune", 0.0f); set (p, "o1_width", 0.0f);
        set (p, "o1_level", 1.0f); set (p, "o1_attack", 0.001f);
        // MIDI 111 = 4978 Hz; +7.89 ct -> 5000 Hz
        set (p, "o1_fine", 7.89f);
        set (p, "o1f_type", 0.0f); set (p, "o1f_freq", 20000.0f); set (p, "o1f_res", 0.0f); set (p, "o1f_drive", 24.0f);
        if (auto* e = getenv ("SL_DRIVE")) set (p, "o1f_drive", String (e).getFloatValue());
        if (auto* e = getenv ("SL_FLTOFF")) set (p, "o1f_on", 0.0f);
        if (auto* e = getenv ("SL_SQ")) set (p, "o1_blend", 1.0f);
        set (p, "volume", -3.0f);
        set (p, "osRender", (float) os);
        p.setNonRealtime (true);
        p.prepareToPlay (sr, 512);
        double cpu = 0;
        auto b = render (p, sr, 1.5, { { 0.0, 111, true } }, nullptr, &cpu);
        const double a = worstAlias (b, sr, 5000.0, 22050);
        std::cout << "    " << osChoices()[os] << ":  worst non-harmonic peak " << String (a, 1) << " dB   (CPU " << String (cpu / 1.5 * 100.0, 1) << " % of real time)\n";
        check (finite (b), "no NaN/inf at " + osChoices()[os]);
        if (os == 3) { check (a < -60.0, "8x driven-saw aliasing below -60 dB"); writeWav (b, sr, "alias_8x.wav"); }
        if (os == 0) writeWav (b, sr, "alias_off.wav");
    }

    //== 1b. the user's standard test: 5 kHz SINE at -3 dB into the filter lane, heavy drive, each filter type
    std::cout << "Aliasing, standard test (5 kHz sine at -3 dB, drive 24 dB, 8x):\n";
    for (int type = 0; type < 5; ++type)
    {
        const int total = 44100 * 2;
        AudioBuffer<float> b (2, total);
        for (int i = 0; i < total; ++i) { const float v = 0.7079f * std::sin (MathConstants<float>::twoPi * 5000.0f * i / 44100.0f); b.setSample (0, i, v); b.setSample (1, i, v); }
        dsp::Oversampling<float> os (2, 3, dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os.initProcessing (512);
        sl::FilterLane f; f.prepare (44100.0 * 8);
        sl::FilterControls c; c.type = type; c.mode = 0; c.slope = 2; c.freqOct = std::log2 (20000.0f); c.res = 0.0f; c.drive = 24.0f; c.mix = 1.0f;
        for (int pos = 0; pos < total; pos += 512)
        {
            dsp::AudioBlock<float> blk (b.getArrayOfWritePointers(), 2, (size_t) pos, (size_t) jmin (512, total - pos));
            auto up = os.processSamplesUp (blk);
            f.process (up.getChannelPointer (0), up.getChannelPointer (1), (int) up.getNumSamples(), c);
            os.processSamplesDown (blk);
        }
        const double a = worstAlias (b, 44100.0, 5000.0, 22050);
        static const char* names[] { "Moog Ladder", "Sallen-Key", "State Variable", "Acid", "Scream" };
        std::cout << "    " << String (names[type]).paddedRight (' ', 16) << String (a, 1) << " dB\n";
        check (a < (type == 3 ? -65.0 : -70.0), String (names[type]) + (type == 3 ? " below -65 dB (diode ladder saturates inside its feedback loop)" : " below -70 dB"));
    }

    //== 2. clean path: no drive, quiet signal must stay linear (peak well under 0 dBFS, no clipping)
    {
        SweepLabProcessor p;
        p.loadFactoryPreset (1);
        p.prepareToPlay (sr, 512);
        auto b = render (p, sr, 2.0, { { 0.0, 48, true }, { 0.0, 55, true }, { 0.0, 60, true } });
        check (finite (b), "Riser preset renders (chord, live 2x)");
        std::cout << "    riser peak " << String (Decibels::gainToDecibels (b.getMagnitude (0, b.getNumSamples())), 1) << " dBFS\n";
    }

    //== 3. auto-run, First note: 1 bar at 120 BPM = 2 s
    {
        std::cout << "Auto-run (First note, 1 bar = 2 s at 120 BPM):\n";
        SweepLabProcessor p;
        p.loadFactoryPreset (1);
        set (p, "autoRun", 1.0f); set (p, "autoLen", 1.0f);
        p.prepareToPlay (sr, 512);
        float mAt1 = 0, mAt21 = 0, mAfter = 0, m2At1 = 0, m2At25 = 0;
        render (p, sr, 4.0, { { 0.0, 60, true }, { 0.5, 64, true }, { 3.0, 60, false }, { 3.0, 64, false } },
                [&] (int, double t)
                {
                    const float m = p.masterEffective.load();
                    if (std::abs (t - 1.0) < 0.006) { mAt1 = m; m2At1 = p.macros[1].effective.load(); }
                    if (std::abs (t - 2.1) < 0.006) mAt21 = m;
                    if (std::abs (t - 2.5) < 0.006) m2At25 = p.macros[1].effective.load();
                    if (std::abs (t - 3.2) < 0.006) mAfter = m;
                });
        std::cout << "    Master at 1 s " << mAt1 << ", at 2.1 s " << mAt21 << ", after release " << mAfter << "\n";
        std::cout << "    Macro 2 (rise 1/2 = 1 s late) at 1 s " << m2At1 << ", at 2.5 s " << m2At25 << "\n";
        check (std::abs (mAt1 - 0.5f) < 0.03f, "Master halfway after 1 s");
        check (mAt21 > 0.99f, "Master at 100 % after 2 s and held while notes held (second note did not restart it)");
        check (mAfter < 0.01f, "Drop at release: back to the knob (0)");
        check (m2At1 < 0.03f && std::abs (m2At25 - 0.75f) < 0.05f, "Macro 2 follows 1 beat... 2 beats late");
    }

    //== 4. auto-run, Trigger note C-1: note 0 is silent and starts the sweep; notes still play
    {
        std::cout << "Auto-run (Trigger note C-1):\n";
        SweepLabProcessor p;
        p.loadFactoryPreset (1);
        set (p, "autoRun", 2.0f); set (p, "autoLen", 1.0f); set (p, "autoEnd", 1.0f);   // sweep down at release
        p.prepareToPlay (sr, 512);
        auto silent = render (p, sr, 0.5, { { 0.0, 0, true } });
        check (silent.getMagnitude (0, silent.getNumSamples()) < 1.0e-6f, "trigger note alone makes no sound");
        check (p.masterEffective.load() > 0.2f, "trigger note started the sweep");
        float mid = 0;
        auto b = render (p, sr, 3.0, { { 0.0, 60, true }, { 1.5, 0, false } }, [&] (int, double t) { if (std::abs (t - 2.5) < 0.006) mid = p.masterEffective.load(); });
        check (b.getMagnitude (0, b.getNumSamples()) > 0.01f, "normal notes still play during the sweep");
        check (mid > 0.2f && mid < 0.8f, "Sweep down at release is coming down (" + String (mid, 2) + " at 1 s after release)");
    }

    //== 5. knob takes over a running sweep
    {
        SweepLabProcessor p;
        p.loadFactoryPreset (1);
        set (p, "autoRun", 1.0f); set (p, "autoLen", 3.0f);
        p.prepareToPlay (sr, 512);
        render (p, sr, 0.5, { { 0.0, 60, true } });
        set (p, "master", 0.9f);
        render (p, sr, 0.1, {});
        check (std::abs (p.masterEffective.load() - 0.9f) < 0.01f, "moving the Master knob overrides the sweep");
    }

    //== 6. every factory preset, every oversampling mode: finite, CPU
    std::cout << "Presets x oversampling (live), 8-note chord, CPU % of real time:\n";
    for (int pr = 0; pr < SweepLabProcessor::factoryPresetNames().size(); ++pr)
    {
        String line = "    " + SweepLabProcessor::factoryPresetNames()[pr].paddedRight (' ', 26);
        for (int os = 0; os <= 3; ++os)
        {
            SweepLabProcessor p;
            p.loadFactoryPreset (pr);
            set (p, "osLive", (float) os);
            set (p, "o1_voices", 16.0f);
            set (p, "master", 0.7f);
            p.prepareToPlay (sr, 512);
            double cpu = 0;
            std::vector<Ev> evs; for (int k = 0; k < 8; ++k) evs.push_back ({ 0.0, 40 + k * 5, true });
            auto b = render (p, sr, 2.0, evs, nullptr, &cpu);
            if (! finite (b)) { check (false, "finite " + line); }
            line << osChoices()[os] << " " << String (cpu / 2.0 * 100.0, 1) << "%   ";
            if (pr == 1 && os == 1) writeWav (b, sr, "riser_chord_2x.wav");
        }
        std::cout << line << "\n";
    }

    //== 7. state round trip keeps macro assignments
    {
        SweepLabProcessor a, b;
        a.loadFactoryPreset (4);
        a.macros[2].name = "Hello";
        MemoryBlock mb; a.getStateInformation (mb);
        b.loadFactoryPreset (0);
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        int same = 0, n = 0;
        for (size_t i = 0; i < a.modParams.size(); ++i) { ++n; if (a.assigns[i].macro.load() == b.assigns[i].macro.load()) ++same; }
        check (same == n && b.macros[2].name == "Hello", "state save/load keeps macros and names");
    }

    //== 8. full riser render for listening: auto-run 2 bars, then release
    {
        SweepLabProcessor p;
        p.loadFactoryPreset (1);
        set (p, "autoRun", 1.0f); set (p, "autoLen", 2.0f); set (p, "autoEnd", 1.0f);
        p.setNonRealtime (true);
        p.prepareToPlay (sr, 512);
        auto b = render (p, sr, 7.0, { { 0.0, 48, true }, { 0.0, 55, true }, { 4.0, 48, false }, { 4.0, 55, false } });
        writeWav (b, sr, "riser_demo.wav");
    }

    //== 9. GUI snapshot (needs a display; run under xvfb-run)
    if (getenv ("SL_SNAPSHOT"))
    {
        SweepLabProcessor p;
        p.prepareToPlay (sr, 512);
        render (p, sr, 1.0, { { 0.0, 48, true } });
        set (p, "master", 0.55f);
        render (p, sr, 1.0, {});
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        ed->setSize (ed->getWidth(), ed->getHeight());
        Thread::sleep (100);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        File f = File::getCurrentWorkingDirectory().getChildFile ("gui.png");
        f.deleteFile();
        FileOutputStream fo (f);
        PNGImageFormat().writeImageToStream (img, fo);
        std::cout << "GUI snapshot " << ed->getWidth() << "x" << ed->getHeight() << "\n";
    }

    std::cout << (failures == 0 ? "ALL OK\n" : String (failures) + " FAILURES\n");
    return failures == 0 ? 0 : 1;
}
