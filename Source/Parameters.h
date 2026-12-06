#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace pkui {

inline const juce::StringArray noteNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
inline const juce::StringArray scaleNames { "Major", "Natural Minor", "Harmonic Minor", "Melodic Minor",
    "Major Pentatonic", "Minor Pentatonic", "Chromatic", "Dorian", "Phrygian", "Lydian", "Mixolydian",
    "Locrian", "Whole Tone", "Blues", "Custom" };
inline const juce::StringArray rangeNames { "Auto", "Low", "Baritone", "Tenor", "Alto", "Soprano", "Custom" };
inline const juce::StringArray qualityNames { "Live (low latency)", "Studio (high quality)" };
inline const juce::StringArray targetNames { "Scale", "MIDI", "Manual" };

inline juce::String midiName(int n) { return noteNames[((n % 12) + 12) % 12] + juce::String(n / 12 - 1); }

} // namespace pkui

/** Every automatable parameter of the plugin. */
class ParameterManager
{
public:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        using namespace juce;
        AudioProcessorValueTreeState::ParameterLayout layout;

        auto number = [&](const char* id, const char* name, NormalisableRange<float> range, float def,
                          const char* unit, int decimals = 0)
        {
            layout.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, name, range, def,
                AudioParameterFloatAttributes()
                    .withStringFromValueFunction([unit, decimals](float v, int) { return String(v, decimals) + unit; })
                    .withValueFromStringFunction([](const String& s) { return s.getFloatValue(); })));
        };
        auto choice = [&](const char* id, const char* name, const StringArray& items, int def)
        { layout.add(std::make_unique<AudioParameterChoice>(ParameterID { id, 1 }, name, items, def)); };
        auto toggle = [&](const char* id, const String& name, bool def)
        {
            // Two-item choices restore exactly with the project; hosts see an on/off switch.
            layout.add(std::make_unique<AudioParameterChoice>(ParameterID { id, 1 }, name, StringArray { "Off", "On" }, def ? 1 : 0));
        };

        NormalisableRange<float> retune(0.0f, 500.0f, 0.1f); retune.setSkewForCentre(50.0f);
        number("retune", "Retune Speed", retune, 15.0f, " ms", 1);
        number("humanize", "Humanize", { 0, 100, 1 }, 0, " %");
        number("flex", "Flex Tune", { 0, 100, 1 }, 0, " %");
        number("amount", "Correction Amount", { 0, 100, 1 }, 100, " %");
        number("transition", "Note Transition", { 0, 300, 1 }, 10, " ms");
        number("smoothing", "Pitch Smoothing", { 0, 100, 1 }, 20, " %");
        number("vibkeep", "Vibrato Preserve", { 0, 200, 1 }, 100, " %");
        number("vibdepth", "Vibrato Depth", { 0, 100, 1 }, 0, " ct");
        number("vibrate", "Vibrato Rate", { 3.0f, 8.0f, 0.1f }, 5.5f, " Hz", 1);
        number("vibdelay", "Vibrato Delay", { 0, 1000, 10 }, 250, " ms");
        toggle("formantkeep", "Formant Preserve", true);
        number("formant", "Formant Shift", { -12.0f, 12.0f, 0.1f }, 0, " st", 1);
        number("sensitivity", "Detection Sensitivity", { 0, 100, 1 }, 50, " %");
        number("octaveguard", "Octave Guard", { 0, 100, 1 }, 70, " %");
        choice("range", "Voice Range", pkui::rangeNames, 0);
        number("rangemin", "Custom Min", { 50, 400, 1 }, 80, " Hz");
        number("rangemax", "Custom Max", { 200, 1500, 1 }, 900, " Hz");
        choice("quality", "Processing Mode", pkui::qualityNames, 0);
        choice("key", "Key", pkui::noteNames, 0);
        choice("scale", "Scale", pkui::scaleNames, 6);
        for (int i = 0; i < 12; ++i)
            toggle(("note" + String(i)).toRawUTF8(), "Custom Note " + pkui::noteNames[i], true);
        choice("target", "Target Mode", pkui::targetNames, 0);
        layout.add(std::make_unique<AudioParameterInt>(ParameterID { "manualnote", 1 }, "Manual Note", 36, 84, 60,
            AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) { return pkui::midiName(v); })));
        number("output", "Output Gain", { -24.0f, 12.0f, 0.1f }, 0, " dB", 1);
        layout.add(std::make_unique<AudioParameterBool>(ParameterID { "bypass", 1 }, "Bypass", false));
        return layout;
    }
};
