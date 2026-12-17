#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;
using namespace sl;

SweepLabProcessor::SweepLabProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SweepLab", createLayout())
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
            if (isAssignable (*r)) modParams.push_back (r);
    assigns = std::make_unique<Assign[]> (modParams.size());
    effNorm = std::make_unique<std::atomic<float>[]> (modParams.size());
    for (size_t i = 0; i < modParams.size(); ++i) effNorm[i] = modParams[i]->getValue();
    eff.assign (modParams.size(), 0.0f);

    for (size_t m = 0; m < modules().size(); ++m)
    {
        const auto& def = modules()[m];
        auto& x = mi[m];
        for (auto* n : namesFor (def.kind)) x.p.push_back (modIndexOf (pid (def.prefix, n)));
        for (auto* n : lfoNames()) x.lfo.push_back (modIndexOf (pid (def.prefix, n)));
        x.on = raw (pid (def.prefix, "on"));
        x.shape = raw (pid (def.prefix, "lfoShape"));
        x.mode = raw (pid (def.prefix, "lfoMode"));
        x.t1 = raw (pid (def.prefix, "lfoT1"));
        x.t2 = raw (pid (def.prefix, "lfoT2"));
        for ([[maybe_unused]] int v : x.p) jassert (v >= 0);
        for ([[maybe_unused]] int v : x.lfo) jassert (v >= 0);
    }

    pc.master = raw ("master"); pc.autoRun = raw ("autoRun"); pc.autoLen = raw ("autoLen"); pc.autoEnd = raw ("autoEnd");
    pc.volume = raw ("volume"); pc.osLive = raw ("osLive"); pc.osRender = raw ("osRender");
    for (int k = 0; k < numMacros; ++k) pc.macro[(size_t) k] = raw ("macro" + String (k + 1));
    pc.o1fType = raw ("o1f_type"); pc.o1fMode = raw ("o1f_mode"); pc.o1fSlope = raw ("o1f_slope");
    pc.n1fType = raw ("n1f_type"); pc.n1fMode = raw ("n1f_mode"); pc.n1fSlope = raw ("n1f_slope");
    pc.n1Channels = raw ("n1_channels"); pc.n1Colour = raw ("n1_colour");

    loadFactoryPreset (1);   // start with a ready-to-play riser
}

// fills the display values before any audio has run (new instance, preset or state loaded)
void SweepLabProcessor::refreshDisplayValues()
{
    for (size_t i = 0; i < modParams.size(); ++i)
    {
        const int a = assigns[i].macro.load();
        if (a < 0) { effNorm[i] = modParams[i]->getValue(); continue; }
        auto& m = macros[(size_t) a];
        const float v = m.follow.load() ? m.effective.load() : pc.macro[(size_t) a]->load();
        effNorm[i] = assigns[i].lo.load() + (assigns[i].hi.load() - assigns[i].lo.load()) * v;
    }
}

bool SweepLabProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

int SweepLabProcessor::modIndexOf (const String& id) const
{
    for (size_t i = 0; i < modParams.size(); ++i)
        if (modParams[i]->getParameterID() == id) return (int) i;
    return -1;
}

String SweepLabProcessor::modDisplayName (int i) const
{
    if (i < 0 || i >= (int) modParams.size()) return {};
    const auto id = modParams[(size_t) i]->getParameterID();
    for (auto& d : modules())
        if (id.startsWith (d.prefix + "_"))
        {
            const String lane = d.kind == Kind::filter ? (d.prefix.startsWith ("o") ? "OSC FLT" : "NOISE FLT") : d.title;
            auto p = modParams[(size_t) i]->getName (64);
            // the parameter names start with the lane name; keep only the control part
            for (auto pre : { "Osc Filter ", "Noise Filter ", "Osc ", "Noise " })
                if (p.startsWith (pre)) { p = p.fromFirstOccurrenceOf (pre, false, false); break; }
            return lane + "  " + p;
        }
    return modParams[(size_t) i]->getName (64);
}

void SweepLabProcessor::assignToMacro (int i, int macro)
{
    if (i < 0 || i >= (int) modParams.size()) return;
    auto& a = assigns[(size_t) i];
    if (macro < 0) { a.macro = -1; return; }
    if (a.macro.load() < 0)
    {
        // start where the knob is now; end at the far side (pitch: one octave up)
        auto* p = modParams[(size_t) i];
        const float lo = p->getValue();
        float hi = lo < 0.5f ? 1.0f : 0.0f;
        if (p->getParameterID().endsWith ("_pitch")) hi = p->convertTo0to1 (jmin (48.0f, p->convertFrom0to1 (lo) + 12.0f));
        a.lo = lo; a.hi = hi;
    }
    a.macro = macro;
}

void SweepLabProcessor::reverseFall()
{
    const double bpm = lastBpm.load();
    bool allSynced = true;
    double maxMs = 0.0, maxBeats = 0.0;
    for (auto& m : macros)
        if (m.follow.load())
        {
            if (m.riseMode.load() == 1 && m.riseVal.load() > 0.0f) allSynced = false;
            maxMs = jmax (maxMs, Cascade::delayMs (m.riseMode.load(), m.riseVal.load(), bpm));
            if (m.riseMode.load() == 0) maxBeats = jmax (maxBeats, (double) m.riseVal.load());
        }
    for (auto& m : macros)
        if (m.follow.load())
        {
            if (allSynced) { m.fallMode = 0; m.fallVal = (float) (maxBeats - m.riseVal.load()); }
            else { m.fallMode = 1; m.fallVal = (float) (maxMs - Cascade::delayMs (m.riseMode.load(), m.riseVal.load(), bpm)); }
        }
}

void SweepLabProcessor::fallTogether()
{
    for (auto& m : macros) { m.fallMode = 0; m.fallVal = 0.0f; }
}

//==============================================================================
void SweepLabProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    baseRate = sampleRate;
    maxBlock = jmax (samplesPerBlock, 32);
    for (int i = 0; i < 3; ++i)
    {
        // same filters for both, so the noise and the oscillator stay in step
        osMain[(size_t) i] = std::make_unique<dsp::Oversampling<float>> (2, (size_t) (i + 1), dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        osNoise[(size_t) i] = std::make_unique<dsp::Oversampling<float>> (2, (size_t) (i + 1), dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        osMain[(size_t) i]->initProcessing ((size_t) maxBlock);
        osNoise[(size_t) i]->initProcessing ((size_t) maxBlock);
    }
    noiseBuf.setSize (2, maxBlock);
    noiseFilterChunks.resize ((size_t) (maxBlock / chunk + 2));
    osIndex = -1;
    applyOversampling();
    prepareEngines();
    noise.prepare (sampleRate);
    for (auto& l : lfos) l.prepare (sampleRate);
    cascade.prepare (sampleRate);
    keyDown.fill (false);
    heldCount = 0;
    sweepState = 0;
    filterKnob.assign (modParams.size(), 0);
    glided.assign (modParams.size(), 0.0f);
    for (size_t i = 0; i < modParams.size(); ++i)
    {
        const auto id = modParams[i]->getParameterID();
        for (auto* k : { "_freq", "_res", "_drive", "_mix" }) if (id.endsWith (k)) filterKnob[i] = 1;
    }
    glideK = (float) (1.0 - std::exp (-(double) chunk / (0.015 * sampleRate)));
    gliding = false;
    outGain.reset (sampleRate, 0.03);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (pc.volume->load(), -35.9f));
}

void SweepLabProcessor::prepareEngines()
{
    const double r = baseRate * (1 << osIndex);
    osc.prepare (r);
    oscFilter.prepare (r);
    noiseFilter.prepare (r);
    for (auto& o : osMain) if (o) o->reset();
    for (auto& o : osNoise) if (o) o->reset();
}

// picks the Live or the Render setting; true if it changed
bool SweepLabProcessor::applyOversampling()
{
    const int want = jlimit (0, 3, (int) std::round ((isNonRealtime() ? pc.osRender : pc.osLive)->load()));
    if (want == osIndex) return false;
    osIndex = want;
    osNow = want;
    setLatencySamples (osIndex == 0 ? 0 : roundToInt (osMain[(size_t) osIndex - 1]->getLatencyInSamples()));
    return true;
}

LfoCtl SweepLabProcessor::lfoCtlFor (int m) const
{
    const auto& x = mi[(size_t) m];
    LfoCtl c;
    c.shape = (int) std::round (x.shape->load());
    c.synced = x.mode->load() < 0.5f;
    c.div = (int) std::round (eff[(size_t) x.lfo[lDiv]]);
    c.rate = eff[(size_t) x.lfo[lRate]];
    c.t1 = (int) std::round (x.t1->load());
    c.t2 = (int) std::round (x.t2->load());
    c.a1 = eff[(size_t) x.lfo[lA1]];
    c.a2 = eff[(size_t) x.lfo[lA2]];
    return c;
}

//==============================================================================
void SweepLabProcessor::startSweep()
{
    sweepState = 1;
    sweepVal = 0.0f;
    masterAtStart = pc.master->load();
}

void SweepLabProcessor::releaseSweep()
{
    if (sweepState == 0) return;
    const int end = (int) std::round (pc.autoEnd->load());
    if (end == 0) sweepState = 0;          // drop: back to the knob
    else if (end == 1) sweepState = 3;     // sweep down over the same length
    // end == 2: stay at the top until the next start
}

void SweepLabProcessor::handleMidi (const MidiMessage& m)
{
    const int autoMode = (int) std::round (pc.autoRun->load());
    if (m.isNoteOn())
    {
        const int k = m.getNoteNumber();
        if (autoMode == 2 && k == 0) { startSweep(); return; }   // trigger note: never makes sound
        if (! keyDown[(size_t) k])
        {
            if (heldCount == 0 && autoMode == 1) startSweep();
            keyDown[(size_t) k] = true;
            ++heldCount;
        }
        osc.noteOn (k, m.getFloatVelocity());
    }
    else if (m.isNoteOff())
    {
        const int k = m.getNoteNumber();
        if (autoMode == 2 && k == 0) { releaseSweep(); return; }
        if (keyDown[(size_t) k]) { keyDown[(size_t) k] = false; heldCount = jmax (0, heldCount - 1); }
        osc.noteOff (k);
        if (heldCount == 0 && autoMode == 1) releaseSweep();
    }
    else if (m.isPitchWheel())
        osc.setBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        keyDown.fill (false);
        heldCount = 0;
        osc.allOff();
        if (m.isAllSoundOff()) osc.kill();
        if (autoMode != 0) releaseSweep();
    }
}

void SweepLabProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();
    if (numSamples == 0) return;

    if (numSamples > maxBlock)   // host sent a bigger block than announced: grow (rare)
        prepareToPlay (baseRate, numSamples);
    if (applyOversampling()) prepareEngines();   // live <-> render switch

    // host info
    double bpm = 120.0, ppq = 0.0, beatsPerBar = 4.0;
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            if (auto q = pos->getPpqPosition()) ppq = *q;
            if (auto ts = pos->getTimeSignature()) beatsPerBar = ts->numerator * 4.0 / jmax (1, ts->denominator);
            playing = pos->getIsPlaying();
        }
    lastBpm = bpm;
    for (auto& l : lfos) l.beginBlock (bpm, playing, ppq);
    sweepLenSamples = jmax (1.0, autoLenBars ((int) std::round (pc.autoLen->load())) * beatsPerBar * 60.0 / jmax (20.0, bpm) * baseRate);

    const bool oscOn = mi[0].on->load() > 0.5f, oscFltOn = mi[1].on->load() > 0.5f;
    const bool noiseOn = mi[2].on->load() > 0.5f, noiseFltOn = mi[3].on->load() > 0.5f;
    const int factor = 1 << osIndex;

    // work buffers: the oversampled block (or the output itself with oversampling off)
    dsp::AudioBlock<float> outBlock (buffer);
    float* L; float* R;
    std::optional<dsp::AudioBlock<float>> up;
    if (osIndex > 0)
    {
        up = osMain[(size_t) osIndex - 1]->processSamplesUp (outBlock.getSubsetChannelBlock (0, 2));
        L = up->getChannelPointer (0); R = up->getChannelPointer (1);
        FloatVectorOperations::clear (L, (int) up->getNumSamples());
        FloatVectorOperations::clear (R, (int) up->getNumSamples());
    }
    else { L = buffer.getWritePointer (0); R = buffer.getWritePointer (1); }

    auto* nL = noiseBuf.getWritePointer (0);
    auto* nR = noiseBuf.getWritePointer (1);
    FloatVectorOperations::clear (nL, numSamples);
    FloatVectorOperations::clear (nR, numSamples);

    const int numChunks = (numSamples + chunk - 1) / chunk;
    if ((int) noiseFilterChunks.size() < numChunks) noiseFilterChunks.resize ((size_t) numChunks);

    auto it = midi.begin();
    for (int ci = 0, start = 0; start < numSamples; ++ci, start += chunk)
    {
        const int len = jmin (chunk, numSamples - start);

        // MIDI in this chunk is applied at its start (32 samples, under 1 ms)
        while (it != midi.end() && (*it).samplePosition < start + len)
        {
            handleMidi ((*it).getMessage());
            ++it;
        }

        //== Master: the knob, or the auto-run sweep
        const float masterKnob = pc.master->load();
        if ((int) std::round (pc.autoRun->load()) == 0) sweepState = 0;
        if (sweepState != 0 && std::abs (masterKnob - masterAtStart) > 0.01f) sweepState = 0;   // knob/automation takes over
        if (sweepState == 1) sweepVal = jmin (1.0f, sweepVal + (float) (len / sweepLenSamples));
        else if (sweepState == 3) { sweepVal -= (float) (len / sweepLenSamples); if (sweepVal <= 0.0f) { sweepVal = 0.0f; sweepState = 0; } }
        const float master = sweepState == 0 ? masterKnob : sweepVal;
        masterEffective = master;
        autoState = sweepState == 1 ? (sweepVal >= 1.0f ? 2 : 1) : sweepState;

        //== macros (cascade) and the values every parameter really has
        float mv[numMacros];
        for (int k = 0; k < numMacros; ++k) mv[k] = pc.macro[(size_t) k]->load();
        cascade.process (len, bpm, master, macros, mv);
        for (size_t i = 0; i < modParams.size(); ++i)
        {
            const int a = assigns[i].macro.load();
            float norm;
            if (a < 0) norm = modParams[i]->getValue();
            else { const float lo = assigns[i].lo.load(), hi = assigns[i].hi.load(); norm = lo + (hi - lo) * mv[a]; }
            if (filterKnob[i])
            {
                // a filter knob moved by hand, a macro or automation arrives in steps: glide over about 15 ms, or a sweep sounds grainy.
                // The LFOs are added later and stay quick.
                if (gliding) norm = glided[i] + (norm - glided[i]) * (len == chunk ? glideK : 1.0f - std::pow (1.0f - glideK, (float) len / (float) chunk));
                glided[i] = norm;
            }
            eff[i] = modParams[i]->convertFrom0to1 (jlimit (0.0f, 1.0f, norm));
            effNorm[i].store (norm, std::memory_order_relaxed);
        }
        gliding = true;

        //== LFOs
        float lv[4];
        for (int m = 0; m < 4; ++m)
        {
            lv[m] = lfos[(size_t) m].advance (len, lfoCtlFor (m));
            lfoPhase[(size_t) m] = lfos[(size_t) m].displayPhase();
            lfoValue[(size_t) m] = lv[m];
        }
        auto E = [this] (int module, int p) { return eff[(size_t) mi[(size_t) module].p[(size_t) p]]; };

        //== oscillator + its filter
        {
            const auto& lf = lfos[0];
            OscControls c;
            c.voices = (int) std::round (E (0, oVoices));
            c.blend = jlimit (0.0f, 1.0f, E (0, oBlend) + lf.amountFor (4, lv[0]));
            c.pw = jlimit (0.05f, 0.95f, E (0, oPw) + lf.amountFor (5, lv[0]) * 0.9f);
            c.detune = jlimit (0.0f, 1.0f, E (0, oDetune) + lf.amountFor (6, lv[0]));
            c.width = jlimit (0.0f, 1.0f, E (0, oWidth) + lf.amountFor (7, lv[0]));
            c.pitchOffset = E (0, oPitch) + E (0, oFine) * 0.01f + lf.amountFor (1, lv[0]) * 24.0f;
            c.level = jlimit (0.0f, 1.0f, E (0, oLevel) + lf.amountFor (2, lv[0]));
            c.pan = jlimit (-1.0f, 1.0f, E (0, oPan) + lf.amountFor (3, lv[0]));
            c.attack = E (0, oAttack); c.release = E (0, oRelease); c.glide = E (0, oGlide);
            osc.setControls (c);
            if (oscOn) osc.render (L + start * factor, R + start * factor, len * factor);
            else osc.kill();

            const auto& ff = lfos[1];
            FilterControls f;
            f.on = oscFltOn;
            f.type = (int) std::round (pc.o1fType->load());
            f.mode = (int) std::round (pc.o1fMode->load());
            f.slope = (int) std::round (pc.o1fSlope->load());
            f.freqOct = jlimit (std::log2 (20.0f), std::log2 (20000.0f), std::log2 (E (1, fFreq)) + ff.amountFor (1, lv[1]) * 5.0f);
            f.res = jlimit (0.0f, 1.0f, E (1, fRes) + ff.amountFor (2, lv[1]));
            f.drive = jlimit (0.0f, 24.0f, E (1, fDrive) + ff.amountFor (3, lv[1]) * 24.0f);
            f.mix = jlimit (0.0f, 1.0f, E (1, fMix) + ff.amountFor (4, lv[1]));
            if (oscOn) oscFilter.process (L + start * factor, R + start * factor, len * factor, f);
        }

        //== noise (normal rate); its filter runs below, after the noise is oversampled
        {
            const auto& lf = lfos[2];
            NoiseControls c;
            c.level = jlimit (0.0f, 1.0f, E (2, nLevel) + lf.amountFor (1, lv[2]));
            c.pan = jlimit (-1.0f, 1.0f, E (2, nPan) + lf.amountFor (2, lv[2]));
            c.width = jlimit (0.0f, 2.0f, E (2, nWidth) + lf.amountFor (3, lv[2]) * 2.0f);
            c.attack = E (2, nAttack); c.release = E (2, nRelease);
            c.mono = pc.n1Channels->load() > 0.5f;
            c.colour = (int) std::round (pc.n1Colour->load());
            if (noiseOn) noise.render (nL + start, nR + start, len, c, heldCount > 0);
            else noise.kill();

            const auto& ff = lfos[3];
            FilterControls f;
            f.on = noiseFltOn;
            f.type = (int) std::round (pc.n1fType->load());
            f.mode = (int) std::round (pc.n1fMode->load());
            f.slope = (int) std::round (pc.n1fSlope->load());
            f.freqOct = jlimit (std::log2 (20.0f), std::log2 (20000.0f), std::log2 (E (3, fFreq)) + ff.amountFor (1, lv[3]) * 5.0f);
            f.res = jlimit (0.0f, 1.0f, E (3, fRes) + ff.amountFor (2, lv[3]));
            f.drive = jlimit (0.0f, 24.0f, E (3, fDrive) + ff.amountFor (3, lv[3]) * 24.0f);
            f.mix = jlimit (0.0f, 1.0f, E (3, fMix) + ff.amountFor (4, lv[3]));
            noiseFilterChunks[(size_t) ci] = f;
        }
    }
    while (it != midi.end()) { handleMidi ((*it).getMessage()); ++it; }

    //== noise: up to the oversampled rate, filter, add to the oscillator
    if (noiseOn)
    {
        float* uL = nL; float* uR = nR;
        if (osIndex > 0)
        {
            dsp::AudioBlock<float> nb (noiseBuf.getArrayOfWritePointers(), 2, (size_t) numSamples);
            auto nUp = osNoise[(size_t) osIndex - 1]->processSamplesUp (nb);
            uL = nUp.getChannelPointer (0); uR = nUp.getChannelPointer (1);
        }
        for (int ci = 0, start = 0; start < numSamples; ++ci, start += chunk)
        {
            const int len = jmin (chunk, numSamples - start);
            noiseFilter.process (uL + start * factor, uR + start * factor, len * factor, noiseFilterChunks[(size_t) ci]);
        }
        const int total = numSamples * factor;
        FloatVectorOperations::add (L, uL, total);
        FloatVectorOperations::add (R, uR, total);
    }

    if (osIndex > 0)
    {
        auto out = outBlock.getSubsetChannelBlock (0, 2);
        osMain[(size_t) osIndex - 1]->processSamplesDown (out);
    }

    // volume
    const float vdb = pc.volume->load();
    outGain.setTargetValue (vdb <= -35.9f ? 0.0f : Decibels::decibelsToGain (vdb));
    auto* oL = buffer.getWritePointer (0);
    auto* oR = buffer.getWritePointer (1);
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = outGain.getNextValue();
        oL[i] *= g; oR[i] *= g;
    }
}

//==============================================================================
std::unique_ptr<XmlElement> SweepLabProcessor::stateToXml()
{
    auto xml = apvts.copyState().createXml();
    if (xml == nullptr) return nullptr;
    auto* extra = xml->createNewChildElement ("SWEEPLAB");
    extra->setAttribute ("editorW", editorWidth);
    for (int k = 0; k < numMacros; ++k)
    {
        auto& m = macros[(size_t) k];
        auto* e = extra->createNewChildElement ("MACRO");
        e->setAttribute ("index", k);
        e->setAttribute ("name", m.name);
        e->setAttribute ("follow", m.follow.load());
        e->setAttribute ("riseMode", m.riseMode.load());
        e->setAttribute ("riseVal", m.riseVal.load());
        e->setAttribute ("fallMode", m.fallMode.load());
        e->setAttribute ("fallVal", m.fallVal.load());
        e->setAttribute ("startAt", m.startAt.load());
    }
    for (size_t i = 0; i < modParams.size(); ++i)
        if (assigns[i].macro.load() >= 0)
        {
            auto* e = extra->createNewChildElement ("ASSIGN");
            e->setAttribute ("id", modParams[i]->getParameterID());
            e->setAttribute ("macro", assigns[i].macro.load());
            e->setAttribute ("lo", assigns[i].lo.load());
            e->setAttribute ("hi", assigns[i].hi.load());
        }
    return xml;
}

void SweepLabProcessor::stateFromXml (const XmlElement& src)
{
    if (! src.hasTagName (apvts.state.getType())) return;
    XmlElement xml (src);
    std::unique_ptr<XmlElement> extra;
    if (auto* e = xml.getChildByName ("SWEEPLAB"))
    {
        extra = std::make_unique<XmlElement> (*e);
        xml.removeChildElement (e, true);
    }
    apvts.replaceState (ValueTree::fromXml (xml));

    for (size_t i = 0; i < modParams.size(); ++i) assigns[i].macro = -1;
    for (int k = 0; k < numMacros; ++k) { macros[(size_t) k].resetCascade(); macros[(size_t) k].name = "Macro " + String (k + 1); }
    if (extra == nullptr) { refreshDisplayValues(); return; }
    editorWidth = extra->getIntAttribute ("editorW", editorWidth);
    for (auto* e : extra->getChildWithTagNameIterator ("MACRO"))
    {
        const int k = e->getIntAttribute ("index", -1);
        if (k < 0 || k >= numMacros) continue;
        auto& m = macros[(size_t) k];
        m.name = e->getStringAttribute ("name", "Macro " + String (k + 1));
        m.follow = e->getBoolAttribute ("follow", true);
        m.riseMode = e->getIntAttribute ("riseMode");
        m.riseVal = (float) e->getDoubleAttribute ("riseVal");
        m.fallMode = e->getIntAttribute ("fallMode");
        m.fallVal = (float) e->getDoubleAttribute ("fallVal");
        m.startAt = (float) e->getDoubleAttribute ("startAt");
    }
    for (auto* e : extra->getChildWithTagNameIterator ("ASSIGN"))
    {
        const int i = modIndexOf (e->getStringAttribute ("id"));
        const int k = e->getIntAttribute ("macro", -1);
        if (i < 0 || k < 0 || k >= numMacros) continue;
        assigns[(size_t) i].lo = (float) e->getDoubleAttribute ("lo");
        assigns[(size_t) i].hi = (float) e->getDoubleAttribute ("hi", 1.0);
        assigns[(size_t) i].macro = k;
    }
    refreshDisplayValues();
}

void SweepLabProcessor::getStateInformation (MemoryBlock& dest)
{
    if (auto xml = stateToXml()) copyXmlToBinary (*xml, dest);
}

void SweepLabProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size)) stateFromXml (*xml);
}

//==============================================================================
void SweepLabProcessor::setParam (const String& id, float realValue)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (realValue));
}

void SweepLabProcessor::resetToDefaults()
{
    for (auto* p : getParameters()) p->setValueNotifyingHost (p->getDefaultValue());
    for (size_t i = 0; i < modParams.size(); ++i) assigns[i].macro = -1;
    for (int k = 0; k < numMacros; ++k) { macros[(size_t) k].resetCascade(); macros[(size_t) k].name = "Macro " + String (k + 1); }
}

StringArray SweepLabProcessor::factoryPresetNames()
{
    return { "Init", "Riser", "Riser (auto-run 8 bars)", "Downer", "Wobble build" };
}

void SweepLabProcessor::loadFactoryPreset (int index)
{
    resetToDefaults();
    auto assign = [this] (const String& id, int macro, float loReal, float hiReal)
    {
        const int i = modIndexOf (id);
        if (i < 0) { jassertfalse; return; }
        auto* p = modParams[(size_t) i];
        assigns[(size_t) i].lo = p->convertTo0to1 (loReal);
        assigns[(size_t) i].hi = p->convertTo0to1 (hiReal);
        assigns[(size_t) i].macro = macro;
    };
    auto macro = [this] (int k, const String& name, float riseBeats, float fallBeats)
    {
        auto& m = macros[(size_t) k];
        m.name = name; m.follow = true;
        m.riseMode = 0; m.riseVal = riseBeats;
        m.fallMode = 0; m.fallVal = fallBeats;
    };

    if (index == 1 || index == 2)   // Riser
    {
        setParam ("o1_level", 0.75f);
        setParam ("o1f_freq", 250.0f); setParam ("o1f_res", 0.35f);
        setParam ("n1_level", 0.7f);
        setParam ("n1f_freq", 300.0f); setParam ("n1f_res", 0.2f);
        setParam ("n1_lfoT1", 2.0f); setParam ("n1_lfoDiv", 10.0f);   // noise LFO on Pan, 1/8
        macro (0, "Noise open", 0.0f, 0.0f);   assign ("n1f_freq", 0, 300.0f, 14000.0f);
        macro (1, "Saw open", 2.0f, 0.0f);     assign ("o1f_freq", 1, 250.0f, 8000.0f);
        macro (2, "Pitch up", 4.0f, 0.0f);     assign ("o1_pitch", 2, 0.0f, 12.0f);
        macro (3, "Spin", 4.0f, 0.0f);         assign ("n1_lfoA1", 3, 0.0f, 70.0f); assign ("n1_width", 3, 1.0f, 2.0f);
        if (index == 2) { setParam ("autoRun", 1.0f); setParam ("autoLen", 4.0f); }
    }
    else if (index == 3)   // Downer: the Master going up takes everything down
    {
        setParam ("o1_level", 0.8f);
        setParam ("o1f_freq", 9000.0f);
        setParam ("n1_level", 0.6f); setParam ("n1_colour", 1.0f);
        setParam ("n1f_freq", 12000.0f);
        macro (0, "Pitch down", 0.0f, 0.0f);   assign ("o1_pitch", 0, 0.0f, -24.0f);
        macro (1, "Close", 1.0f, 0.0f);        assign ("o1f_freq", 1, 9000.0f, 200.0f);
        macro (2, "Noise close", 1.0f, 0.0f);  assign ("n1f_freq", 2, 12000.0f, 400.0f);
        macro (3, "Fade", 2.0f, 0.0f);         assign ("o1_level", 3, 0.8f, 0.35f); assign ("n1_level", 3, 0.6f, 0.2f);
    }
    else if (index == 4)   // Wobble build
    {
        setParam ("o1f_type", 0.0f); setParam ("o1f_freq", 600.0f); setParam ("o1f_res", 0.45f);
        setParam ("o1f_lfoT1", 1.0f); setParam ("o1f_lfoA1", 40.0f); setParam ("o1f_lfoDiv", 7.0f);
        setParam ("n1_level", 0.5f);
        setParam ("n1_lfoT1", 2.0f); setParam ("n1_lfoDiv", 7.0f);
        setParam ("n1f_freq", 800.0f);
        macro (0, "Wobble faster", 0.0f, 0.0f); assign ("o1f_lfoDiv", 0, 7.0f, 15.0f);
        macro (1, "Wobble deeper", 0.0f, 0.0f); assign ("o1f_lfoA1", 1, 30.0f, 90.0f);
        macro (2, "Noise spin", 1.0f, 0.0f);    assign ("n1_lfoA1", 2, 0.0f, 100.0f); assign ("n1_lfoDiv", 2, 7.0f, 13.0f);
        macro (3, "Open", 2.0f, 0.0f);          assign ("o1f_freq", 3, 600.0f, 3000.0f); assign ("n1f_freq", 3, 800.0f, 10000.0f);
    }
    refreshDisplayValues();
}

AudioProcessorEditor* SweepLabProcessor::createEditor() { return new SweepLabEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SweepLabProcessor(); }
