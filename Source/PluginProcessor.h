#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Engine.h"

class SweepLabProcessor : public juce::AudioProcessor
{
public:
    SweepLabProcessor();
    ~SweepLabProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SweepLab"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    std::unique_ptr<juce::XmlElement> stateToXml();
    void stateFromXml (const juce::XmlElement&);

    juce::AudioProcessorValueTreeState apvts;

    //== macro assignments: every assignable parameter belongs to at most one macro, with a start/end range (0..1 of its travel)
    struct Assign
    {
        std::atomic<int> macro { -1 };
        std::atomic<float> lo { 0.0f }, hi { 1.0f };
    };
    std::vector<juce::RangedAudioParameter*> modParams;   // assignable parameters, fixed order
    std::unique_ptr<Assign[]> assigns;
    std::unique_ptr<std::atomic<float>[]> effNorm;        // value each one really has right now (0..1, for the knob rings)
    int modIndexOf (const juce::String& paramId) const;
    void assignToMacro (int modIndex, int macro);         // -1 = remove
    void refreshDisplayValues();
    juce::String modDisplayName (int modIndex) const;

    std::array<sl::MacroState, sl::numMacros> macros;
    void reverseFall();
    void fallTogether();

    //== factory presets
    static juce::StringArray factoryPresetNames();
    void loadFactoryPreset (int index);

    //== display
    std::atomic<float> masterEffective { 0.0f };
    std::atomic<int> autoState { 0 };                     // 0 idle, 1 rising, 2 at top, 3 falling
    std::array<std::atomic<float>, 4> lfoPhase {}, lfoValue {};
    std::atomic<int> osNow { 0 };
    std::atomic<double> lastBpm { 120.0 };
    int editorWidth = 0;                                  // 0 = default size (remembered between opens)

private:
    static constexpr int chunk = 32;

    bool applyOversampling();
    void prepareEngines();
    void handleMidi (const juce::MidiMessage&);
    void startSweep();
    void releaseSweep();
    void setParam (const juce::String& id, float realValue);
    void resetToDefaults();

    std::atomic<float>* raw (const juce::String& id) const { return apvts.getRawParameterValue (id); }

    // cached indices into modParams for each module, in the order of oscNames()/noiseNames()/filterNames() + lfoNames()
    struct ModIdx { std::vector<int> p, lfo; std::atomic<float>* on; std::atomic<float>* shape; std::atomic<float>* mode; std::atomic<float>* t1; std::atomic<float>* t2;
};
    std::array<ModIdx, 4> mi;   // o1, o1f, n1, n1f
    struct Cached
    {
        std::atomic<float>* master; std::atomic<float>* autoRun; std::atomic<float>* autoLen; std::atomic<float>* autoEnd;
        std::atomic<float>* volume; std::atomic<float>* osLive; std::atomic<float>* osRender;
        std::array<std::atomic<float>*, sl::numMacros> macro;
        std::atomic<float>* o1fType; std::atomic<float>* o1fMode; std::atomic<float>* o1fSlope;
        std::atomic<float>* n1fType; std::atomic<float>* n1fMode; std::atomic<float>* n1fSlope;
        std::atomic<float>* n1Channels; std::atomic<float>* n1Colour;
    } pc {};
    sl::LfoCtl lfoCtlFor (int module) const;

    double baseRate = 48000.0;
    int maxBlock = 512, osIndex = -1;
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> osMain, osNoise;
    juce::AudioBuffer<float> noiseBuf;
    std::vector<sl::FilterControls> noiseFilterChunks;

    sl::OscLane osc;
    sl::NoiseLane noise;
    sl::FilterLane oscFilter, noiseFilter;
    std::array<sl::Lfo, 4> lfos;
    sl::Cascade cascade;
    std::vector<float> eff, glided;        // glided: filter knobs on their way to a new value
    std::vector<char> filterKnob;
    float glideK = 1.0f;
    bool gliding = false;

    std::array<bool, 128> keyDown {};
    int heldCount = 0;
    int sweepState = 0;           // 0 idle, 1 rising (holds at the top), 3 falling
    float sweepVal = 0.0f, masterAtStart = 0.0f;
    double sweepLenSamples = 48000.0;
    juce::LinearSmoothedValue<float> outGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SweepLabProcessor)
};
