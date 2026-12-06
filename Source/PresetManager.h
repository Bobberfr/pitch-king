#pragma once
#include "Parameters.h"

/** Factory presets plus user presets saved as XML files.
    Presets shape the sound; they never change the song's key or scale. */
class PresetManager
{
public:
    struct Factory
    {
        const char* name;
        float retune, humanize, flex, amount, transition, smoothing, vibkeep, formant, sensitivity, octaveguard;
        int range, quality;
    };

    static const std::vector<Factory>& factory()
    {
        static const std::vector<Factory> list {
            // name                   retune hum flex amt trans smooth vib form sens guard range quality
            { "Underground Hard Tune",   0,    0,   0, 100,   0,   10,    0,  0,  50,  70, 0, 0 },
            { "Pluggnb Float",          35,   55,  15, 100,  60,   20,  110,  0,  55,  70, 0, 0 },
            { "Rage Lock",               2,    0,   0, 100,   0,   15,    0,  0,  45,  85, 0, 0 },
            { "Melodic Trap",           15,   30,   5, 100,  25,   20,   60,  0,  50,  70, 0, 0 },
            { "Dreamy Vocals",         110,   70,  35,  85, 120,   30,  120,  0,  60,  70, 0, 1 },
            { "Robotic",                 0,    0,   0, 100,   0,   40,    0,  0,  50,  90, 0, 0 },
            { "Natural Studio",         90,   60,  45,  80,  80,   20,  100,  0,  55,  75, 0, 1 },
            { "High Pitch",             12,   20,   0, 100,  15,   20,   70,  0,  50,  70, 5, 0 },
            { "Low Voice",              20,   30,   5, 100,  30,   35,   80,  0,  55,  90, 1, 1 },
        };
        return list;
    }

    static void set(juce::AudioProcessorValueTreeState& s, const juce::String& id, float value)
    {
        if (auto* p = s.getParameter(id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(value));
            p->endChangeGesture();
        }
    }

    static void apply(juce::AudioProcessorValueTreeState& s, int index)
    {
        if (index < 0 || index >= (int) factory().size()) return;
        const auto& f = factory()[(size_t) index];
        set(s, "retune", f.retune);       set(s, "humanize", f.humanize); set(s, "flex", f.flex);
        set(s, "amount", f.amount);       set(s, "transition", f.transition);
        set(s, "smoothing", f.smoothing); set(s, "vibkeep", f.vibkeep);   set(s, "formant", f.formant);
        set(s, "sensitivity", f.sensitivity); set(s, "octaveguard", f.octaveguard);
        set(s, "range", (float) f.range); set(s, "quality", (float) f.quality);
        set(s, "vibdepth", 0);            set(s, "formantkeep", 1);
        set(s, "vibrate", 5.5f);          set(s, "vibdelay", 250);
        s.state.setProperty("preset", f.name, nullptr);
    }

    static juce::File userFolder()
    {
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("PITCH KING Presets");
    }

    static bool save(juce::AudioProcessorValueTreeState& s, const juce::File& file)
    {
        s.state.setProperty("preset", file.getFileNameWithoutExtension(), nullptr);
        if (auto xml = s.copyState().createXml()) return xml->writeTo(file);
        return false;
    }

    static bool load(juce::AudioProcessorValueTreeState& s, const juce::File& file)
    {
        auto xml = juce::XmlDocument::parse(file);
        if (xml == nullptr || ! xml->hasTagName(s.state.getType())) return false;
        s.replaceState(juce::ValueTree::fromXml(*xml));
        s.state.setProperty("preset", file.getFileNameWithoutExtension(), nullptr);
        return true;
    }
};
