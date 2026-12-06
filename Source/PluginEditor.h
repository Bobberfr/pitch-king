#pragma once
#include "PitchVisualization.h"

class KingLookAndFeel : public juce::LookAndFeel_V4
{
public:
    KingLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos,
                          float startAngle, float endAngle, juce::Slider&) override;
};

class PitchKingEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PitchKingEditor(PitchKingProcessor&);
    ~PitchKingEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int baseW = 980, baseH = 660;

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> link;
    };
    struct Choice
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> link;
    };

    /** Everything lives on this fixed-size canvas, which is scaled to the window. */
    struct Canvas : juce::Component
    {
        std::function<void(juce::Graphics&)> onPaint;
        void paint(juce::Graphics& g) override { if (onPaint) onPaint(g); }
    };

    void addKnob(Knob&, const char* id, const char* name, const char* tip);
    void addChoice(Choice&, const char* id, const char* name, const char* tip);
    void paintCanvas(juce::Graphics&);
    void toggleNote(int pitchClass);
    void showPresetMenu();
    void timerCallback() override;

    PitchKingProcessor& proc;
    KingLookAndFeel look;
    Canvas canvas;
    juce::TooltipWindow tooltips { this, 500 };
    PitchVisualization graph;

    Knob retune, humanize, flex, amount;
    Knob formant, vibkeep, vibdepth, vibrate, vibdelay, transition, smoothing, sensitivity, guard;
    Knob rangemin, rangemax, manual, output;
    Choice key, scale, quality, range, target;
    juce::TextButton preset { "Custom" }, formantKeep { "FORMANT PRESERVE" }, bypass { "BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> keepLink, bypassLink;
    std::array<juce::TextButton, 12> notes;
    std::unique_ptr<juce::FileChooser> chooser;
    float inLevel = 0, outLevel = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PitchKingEditor)
};
