#include "PluginProcessor.h"
#include "PluginEditor.h"

PitchKingProcessor::PitchKingProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "PITCHKING", ParameterManager::createLayout())
{
    state.state.setProperty("preset", "Custom", nullptr);
    startTimerHz(10);
}

bool PitchKingProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return out == l.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

int PitchKingProcessor::activeNoteMask() const
{
    const int scale = (int) value("scale");
    if (scale == pk::kNumScales - 1)
    {
        int mask = 0;
        for (int i = 0; i < 12; ++i)
            if (state.getRawParameterValue("note" + juce::String(i))->load() > 0.5f) mask |= 1 << i;
        return mask;
    }
    return pk::rotateMask(pk::scaleMask(scale), (int) value("key"));
}

pk::EngineSettings PitchKingProcessor::readSettings() const
{
    pk::EngineSettings s;
    auto& c = s.correction;
    c.retuneMs = value("retune");
    c.humanize = value("humanize") * 0.01;
    c.flex = value("flex") * 0.01;
    c.amount = value("amount") * 0.01;
    c.transitionMs = value("transition");
    c.smoothing = value("smoothing") * 0.01;
    c.vibratoKeep = value("vibkeep") * 0.01;
    c.vibratoDepthCents = value("vibdepth");
    c.vibratoRate = value("vibrate");
    c.vibratoDelayMs = value("vibdelay");
    s.formantPreserve = value("formantkeep") > 0.5f;
    s.formantShift = value("formant");
    s.sensitivity = value("sensitivity") * 0.01;
    s.octaveGuard = value("octaveguard") * 0.01;
    s.range = (pk::VoiceRange) (int) value("range");
    s.customMinHz = value("rangemin");
    s.customMaxHz = value("rangemax");
    s.studioQuality = value("quality") > 0.5f;
    return s;
}

void PitchKingProcessor::applySettings()
{
    // activeNoteMask() builds Strings only for the Custom scale; avoid that here.
    static const char* ids[12] = { "note0", "note1", "note2", "note3", "note4", "note5",
                                   "note6", "note7", "note8", "note9", "note10", "note11" };
    auto& selector = engine->corrector.selector;
    const int scale = (int) value("scale");
    int mask = pk::rotateMask(pk::scaleMask(scale), (int) value("key"));
    if (scale == pk::kNumScales - 1)
    {
        mask = 0;
        for (int i = 0; i < 12; ++i)
            if (value(ids[i]) > 0.5f) mask |= 1 << i;
    }
    selector.pitchClassMask = mask;
    selector.mode = (pk::TargetMode) (int) value("target");
    selector.manualNote = (int) value("manualnote");
    std::copy(std::begin(held), std::end(held), std::begin(selector.midiHeld));
    engine->configure(readSettings());
    latency = engine->latencySamples();
}

void PitchKingProcessor::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    engine->prepare(sampleRate);
    std::fill(std::begin(held), std::end(held), false);
    applySettings();
    gain.reset(sampleRate, 0.02);
    wet.reset(sampleRate, 0.02);
    gain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain((double) value("output")));
    wet.setCurrentAndTargetValue(value("bypass") > 0.5f ? 0.0 : 1.0);
    setLatencySamples(latency);
    prepared = true;
}

void PitchKingProcessor::reset()
{
    if (prepared) engine->reset();
    std::fill(std::begin(held), std::end(held), false);
}

void PitchKingProcessor::timerCallback()
{
    // Latency changes are reported from the message thread.
    if (prepared && latency.load() != getLatencySamples())
        setLatencySamples(latency.load());
}

template <typename T>
void PitchKingProcessor::run(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi, bool hostBypass)
{
    juce::ScopedNoDenormals noDenormals;
    const int channels = juce::jmin(2, getTotalNumInputChannels(), buffer.getNumChannels());
    const int samples = buffer.getNumSamples();
    if (channels == 0 || ! prepared) return;

    applySettings();
    gain.setTargetValue(juce::Decibels::decibelsToGain((double) value("output")));
    wet.setTargetValue(hostBypass || value("bypass") > 0.5f ? 0.0 : 1.0);

    T* left = buffer.getWritePointer(0);
    T* right = channels > 1 ? buffer.getWritePointer(1) : nullptr;
    auto event = midi.begin();
    double inPk = 0, outPk = 0;

    for (int n = 0; n < samples; ++n)
    {
        bool midiChanged = false;
        for (; event != midi.end() && (*event).samplePosition <= n; ++event)
        {
            const auto m = (*event).getMessage();
            if (m.isNoteOn())       { held[m.getNoteNumber()] = true;  midiChanged = true; }
            else if (m.isNoteOff()) { held[m.getNoteNumber()] = false; midiChanged = true; }
            else if (m.isAllNotesOff() || m.isAllSoundOff()) { std::fill(std::begin(held), std::end(held), false); midiChanged = true; }
        }
        if (midiChanged)
            std::copy(std::begin(held), std::end(held), std::begin(engine->corrector.selector.midiHeld));

        const double inL = (double) left[n];
        const double inR = right != nullptr ? (double) right[n] : inL;
        double l, r, dl, dr;
        if (engine->processSample(inL, inR, l, r, dl, dr))
        {
            const auto scope = fifo.write(1);
            if (scope.blockSize1 > 0) queue[(size_t) scope.startIndex1] = engine->lastTelemetry();
        }
        const double w = wet.getNextValue(), g = gain.getNextValue();
        const double outL = w * g * l + (1.0 - w) * dl;
        const double outR = w * g * r + (1.0 - w) * dr;
        left[n] = (T) outL;
        if (right != nullptr) right[n] = (T) outR;
        inPk = std::max(inPk, std::abs(inL));
        outPk = std::max(outPk, std::abs(outL));
    }
    for (int c = channels; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, samples);
    inputPeak = std::max(inputPeak.load(), (float) inPk);
    outputPeak = std::max(outputPeak.load(), (float) outPk);
}

void PitchKingProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { run(b, m, false); }
void PitchKingProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { run(b, m, false); }
void PitchKingProcessor::processBlockBypassed(juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { run(b, m, true); }
void PitchKingProcessor::processBlockBypassed(juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { run(b, m, true); }

bool PitchKingProcessor::popTelemetry(pk::Telemetry& t)
{
    const auto scope = fifo.read(1);
    if (scope.blockSize1 == 0) return false;
    t = queue[(size_t) scope.startIndex1];
    return true;
}

void PitchKingProcessor::getStateInformation(juce::MemoryBlock& data)
{
    if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, data);
}

void PitchKingProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(state.state.getType()))
            state.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* PitchKingProcessor::createEditor() { return new PitchKingEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PitchKingProcessor(); }
