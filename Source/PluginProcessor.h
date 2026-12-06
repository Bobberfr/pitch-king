#pragma once
#include "Parameters.h"
#include "PresetManager.h"
#include "dsp/VocalEngine.h"

class PitchKingProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    PitchKingProcessor();
    ~PitchKingProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    void reset() override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }

    const juce::String getName() const override { return "PITCH KING"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState state;

    // Audio thread -> editor
    bool popTelemetry(pk::Telemetry&);
    std::atomic<float> inputPeak { 0 }, outputPeak { 0 };
    std::atomic<int> latency { 0 };
    std::atomic<double> rate { 48000.0 };
    /** Pitch classes currently allowed, bit 0 = C. */
    int activeNoteMask() const;

private:
    float value(const char* id) const { return state.getRawParameterValue(id)->load(); }
    pk::EngineSettings readSettings() const;
    void applySettings();
    template <typename T> void run(juce::AudioBuffer<T>&, juce::MidiBuffer&, bool hostBypass);
    void timerCallback() override;

    std::unique_ptr<pk::VocalEngine> engine = std::make_unique<pk::VocalEngine>();
    bool held[128] = {};
    juce::LinearSmoothedValue<double> gain, wet;
    bool prepared = false;

    static constexpr int fifoSize = 1024;
    juce::AbstractFifo fifo { fifoSize };
    std::array<pk::Telemetry, fifoSize> queue {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PitchKingProcessor)
};
