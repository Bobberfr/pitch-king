// Exercises the real plugin class: latency, automation, state, MIDI, bypass.
// Pass a file name to also save a screenshot of the editor.
#include "../Source/PluginEditor.h"
#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* name)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (! ok) ++failures;
}

/** Runs a 230 Hz tone through and returns the output pitch in Hz. */
template <typename T>
static double run(PitchKingProcessor& p, int blocks, juce::MidiBuffer midi = {}, bool* finite = nullptr, PitchVisualization* view = nullptr)
{
    juce::AudioBuffer<T> b(2, 256);
    double phase = 0, prev = 0, first = -1, last = 0;
    int crossings = 0, n = 0;
    for (int k = 0; k < blocks; ++k)
    {
        for (int i = 0; i < 256; ++i)
        {
            phase += juce::MathConstants<double>::twoPi * 230.0 / 48000.0;
            const auto v = (T) (0.3 * std::sin(phase) + 0.1 * std::sin(2 * phase));
            b.setSample(0, i, v); b.setSample(1, i, v);
        }
        p.processBlock(b, midi);
        midi.clear();
        if (view != nullptr) view->update();
        for (int i = 0; i < 256; ++i, ++n)
        {
            const double v = (double) b.getSample(0, i);
            if (finite != nullptr) *finite &= std::isfinite(v);
            if (k >= blocks / 2 && prev < 0 && v >= 0)
            {
                const double at = n - v / (v - prev);
                if (first < 0) first = at; else { last = at; ++crossings; }
            }
            prev = v;
        }
    }
    return crossings > 0 ? 48000.0 * crossings / (last - first) : 0.0;
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    PitchKingProcessor p;
    p.setPlayConfigDetails(2, 2, 48000, 256);
    p.prepareToPlay(48000, 256);
    auto near = [](double a, double b) { return std::abs(1200 * std::log2(a / b)) < 6; };

    check(p.getLatencySamples() > 0 && p.getLatencySamples() == p.latency.load(), "latency is reported to the host");
    PresetManager::apply(p.state, 0);
    bool finite = true;
    check(near(run<float>(p, 300, {}, &finite), 233.08), "Hard Tune preset: 230 Hz -> A#3 (float)");
    p.reset();
    check(near(run<double>(p, 300), 233.08), "same in double precision");

    PresetManager::set(p.state, "scale", 0);     // C major has no A#
    p.reset();
    check(near(run<float>(p, 300), 220.0), "C major: 230 Hz -> A3");

    PresetManager::set(p.state, "target", 1);    // MIDI
    p.reset();
    check(near(run<float>(p, 300), 230.0), "MIDI mode without held notes leaves pitch alone");
    juce::MidiBuffer on; on.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 0);
    check(near(run<float>(p, 400, on), 261.63), "MIDI mode follows a held C4");
    PresetManager::set(p.state, "target", 2);
    PresetManager::set(p.state, "manualnote", 55);
    p.reset();
    check(near(run<float>(p, 300), 196.0), "Manual mode tunes to G3");

    PresetManager::set(p.state, "bypass", 1);
    check(near(run<float>(p, 100), 230.0), "bypass returns the original pitch");
    PresetManager::set(p.state, "bypass", 0);
    PresetManager::set(p.state, "target", 0);

    // Hammer every parameter while audio runs.
    juce::Random random(5);
    for (int round = 0; round < 200; ++round)
    {
        for (auto* param : p.getParameters())
            if (random.nextInt(6) == 0) param->setValueNotifyingHost(random.nextFloat());
        run<float>(p, 4, {}, &finite);
    }
    check(finite, "random automation never produces NaN or Inf");

    PresetManager::apply(p.state, 1);
    juce::MemoryBlock saved; p.getStateInformation(saved);
    const float before = p.state.getRawParameterValue("retune")->load();
    PresetManager::apply(p.state, 0);
    p.setStateInformation(saved.getData(), (int) saved.getSize());
    check(std::abs(p.state.getRawParameterValue("retune")->load() - before) < 0.01f
              && p.state.state.getProperty("preset").toString() == "Pluggnb Float", "project state saves and restores");
    const auto file = juce::File::createTempFile("pkpreset");
    check(PresetManager::save(p.state, file), "user preset saves");
    PresetManager::apply(p.state, 0);
    check(PresetManager::load(p.state, file)
              && std::abs(p.state.getRawParameterValue("retune")->load() - before) < 0.01f, "user preset loads");
    file.deleteFile();

    if (argc > 1)
    {
        PresetManager::apply(p.state, 3);
        PresetManager::set(p.state, "target", 0);
        PresetManager::set(p.state, "scale", 1);
        PresetManager::set(p.state, "key", 9);
        PresetManager::set(p.state, "output", 0);
        PresetManager::set(p.state, "formant", 0);
        p.reset();
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        for (auto* canvas : editor->getChildren())
            for (auto* child : canvas->getChildren())
                if (auto* view = dynamic_cast<PitchVisualization*>(child))
                    run<float>(p, 600, {}, nullptr, view);
        const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat().writeImageToStream(image, stream);
    }

    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
