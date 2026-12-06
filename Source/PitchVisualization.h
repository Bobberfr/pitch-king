#pragma once
#include "PluginProcessor.h"

namespace pkui {
const juce::Colour bg { 0xff0c0b10 }, panel { 0xff15131c }, line { 0xff2a2636 }, violet { 0xff8b5cf6 },
                   violetDim { 0xff4c2f8f }, text { 0xffeceaf4 }, dim { 0xff8d89a0 }, raw { 0xffd9d6e8 };
}

/** Scrolling pitch trace fed by telemetry from the audio thread. */
class PitchVisualization : public juce::Component
{
public:
    explicit PitchVisualization(PitchKingProcessor& p) : processor(p) {}

    void update()
    {
        pk::Telemetry t;
        bool any = false;
        while (processor.popTelemetry(t))
        {
            history[head] = t;
            head = (head + 1) % size;
            if (t.voiced) { last = t; sinceVoiced = 0; } else ++sinceVoiced;
            any = true;
        }
        if (! any) return;
        if (sinceVoiced == 0) centre += 0.08f * (last.inMidi - centre);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace pkui;
        auto area = getLocalBounds().toFloat();
        g.setColour(panel);
        g.fillRoundedRectangle(area, 8.0f);

        auto side = area.removeFromRight(190.0f).reduced(14.0f, 10.0f);
        auto plot = area.reduced(8.0f);
        auto labels = plot.removeFromLeft(36.0f);
        const float span = 14.0f, lo = centre - span / 2, pxPerSt = plot.getHeight() / span;
        auto y = [&](float midi) { return plot.getBottom() - (midi - lo) * pxPerSt; };
        const int mask = processor.activeNoteMask();

        g.setFont(11.0f);
        for (int n = (int) std::ceil(lo); n < lo + span; ++n)
        {
            const bool on = (mask >> (((n % 12) + 12) % 12)) & 1;
            g.setColour(on ? line.brighter(0.25f) : line.withAlpha(0.45f));
            g.fillRect(plot.getX(), y((float) n), plot.getWidth(), 1.0f);
            g.setColour(on ? text.withAlpha(0.85f) : dim.withAlpha(0.45f));
            g.drawText(midiName(n), juce::Rectangle<float>(labels.getX(), y((float) n) - 7, 32, 14),
                       juce::Justification::centredRight);
        }

        {
            juce::Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(plot.toNearestInt());
            juce::Path in, out;
            bool open = false;
            for (int i = 0; i < size; ++i)
            {
                const auto& t = history[(head + i) % size];
                const float x = plot.getX() + plot.getWidth() * (float) i / (size - 1);
                if (! t.voiced) { open = false; continue; }
                if (! open) { in.startNewSubPath(x, y(t.inMidi)); out.startNewSubPath(x, y(t.outMidi)); open = true; }
                else        { in.lineTo(x, y(t.inMidi));          out.lineTo(x, y(t.outMidi)); }
            }
            g.setColour(raw.withAlpha(0.5f));
            g.strokePath(in, juce::PathStrokeType(1.3f));
            g.setColour(violet.withAlpha(0.25f));
            g.strokePath(out, juce::PathStrokeType(7.0f));
            g.setColour(violet.brighter(0.25f));
            g.strokePath(out, juce::PathStrokeType(2.2f));
        }

        const bool live = sinceVoiced < 40 && last.voiced;
        auto row = [&](const juce::String& title, const juce::String& v, float h, juce::Colour c)
        {
            g.setColour(dim); g.setFont(10.5f);
            g.drawText(title, side.removeFromTop(13.0f), juce::Justification::left);
            g.setColour(c); g.setFont(juce::Font(juce::FontOptions(h, juce::Font::bold)));
            g.drawText(v, side.removeFromTop(h + 5.0f), juce::Justification::left);
        };
        const int nearest = (int) std::lround(last.inMidi);
        const float cents = 100.0f * (last.inMidi - (float) nearest);
        row("DETECTED", live ? midiName(nearest) + (cents >= 0 ? " +" : " ") + juce::String((int) std::lround(cents)) + " ct" : "--", 22, text);
        row("PITCH", live ? juce::String(pk::midiToHz(last.inMidi), 1) + " Hz" : "--", 15, text);
        row("TARGET", live && last.target >= 0 ? midiName(last.target) : "--", 22, violet.brighter(0.4f));
        row("CORRECTION", live ? juce::String((int) std::lround(last.shift * 100.0f)) + " ct" : "--", 15, text);
        row("CONFIDENCE", live ? juce::String((int) std::lround(last.confidence * 100.0f)) + " %" : "--", 13, text);

        // Deviation of the input from its target, +-100 cents.
        auto meter = side.removeFromTop(10.0f);
        g.setColour(line); g.fillRoundedRectangle(meter, 3.0f);
        g.setColour(dim); g.fillRect(meter.getCentreX(), meter.getY(), 1.0f, meter.getHeight());
        if (live && last.target >= 0)
        {
            const float d = juce::jlimit(-1.0f, 1.0f, last.inMidi - (float) last.target);
            g.setColour(violet);
            g.fillEllipse(meter.getCentreX() + d * (meter.getWidth() / 2 - 4) - 4, meter.getY() + 1, 8, 8);
        }
    }

private:
    static constexpr int size = 1200;   // about 3 seconds
    PitchKingProcessor& processor;
    std::array<pk::Telemetry, size> history {};
    pk::Telemetry last;
    int head = 0, sinceVoiced = 1000;
    float centre = 60.0f;
};
