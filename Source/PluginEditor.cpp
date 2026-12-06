#include "PluginEditor.h"

using namespace pkui;

KingLookAndFeel::KingLookAndFeel()
{
    setColour(juce::Slider::textBoxTextColourId, text);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::textColourId, dim);
    setColour(juce::ComboBox::backgroundColourId, panel);
    setColour(juce::ComboBox::outlineColourId, line);
    setColour(juce::ComboBox::textColourId, text);
    setColour(juce::ComboBox::arrowColourId, violet);
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, violetDim);
    setColour(juce::TextButton::buttonColourId, panel);
    setColour(juce::TextButton::buttonOnColourId, violetDim);
    setColour(juce::TextButton::textColourOffId, dim);
    setColour(juce::TextButton::textColourOnId, text);
    setColour(juce::TooltipWindow::backgroundColourId, panel);
    setColour(juce::TooltipWindow::textColourId, text);
}

void KingLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
                                       float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(4.0f);
    const float radius = juce::jmin(area.getWidth(), area.getHeight()) / 2.0f;
    const auto c = area.getCentre();
    const float angle = start + pos * (end - start);
    const float thick = juce::jmax(3.0f, radius * 0.11f);
    const float alpha = s.isEnabled() ? 1.0f : 0.3f;

    juce::Path track, value;
    track.addCentredArc(c.x, c.y, radius - thick, radius - thick, 0, start, end, true);
    value.addCentredArc(c.x, c.y, radius - thick, radius - thick, 0, start, angle, true);
    const juce::PathStrokeType stroke(thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour(line.withMultipliedAlpha(alpha));        g.strokePath(track, stroke);
    g.setColour(violet.withAlpha(0.22f * alpha));
    g.strokePath(value, juce::PathStrokeType(thick * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(violet.withMultipliedAlpha(alpha));      g.strokePath(value, stroke);

    const float r = radius - thick * 2.4f;
    g.setColour(juce::Colour(0xff1d1a27).withMultipliedAlpha(alpha));
    g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
    g.setColour(text.withMultipliedAlpha(alpha));
    g.drawLine({ c.getPointOnCircumference(r * 0.45f, angle), c.getPointOnCircumference(r * 0.92f, angle) }, 2.2f);
}

PitchKingEditor::PitchKingEditor(PitchKingProcessor& p) : AudioProcessorEditor(p), proc(p), graph(p)
{
    setLookAndFeel(&look);
    addAndMakeVisible(canvas);
    canvas.setSize(baseW, baseH);
    canvas.onPaint = [this](juce::Graphics& g) { paintCanvas(g); };
    canvas.addAndMakeVisible(graph);

    addKnob(retune, "retune", "RETUNE SPEED", "How fast the voice is pulled to the note. 0 ms is instant hard tune.");
    addKnob(humanize, "humanize", "HUMANIZE", "On held notes, keeps your small natural pitch movements. Note changes stay tight.");
    addKnob(flex, "flex", "FLEX TUNE", "Higher values only correct pitches already close to a note.");
    addKnob(amount, "amount", "CORRECTION", "Overall strength of the pitch correction.");
    addKnob(formant, "formant", "FORMANT", "Moves vocal character up or down without changing pitch.");
    addKnob(vibkeep, "vibkeep", "VIB KEEP", "Your own vibrato: 0% removes it, 100% keeps it, 200% doubles it.");
    addKnob(vibdepth, "vibdepth", "VIB DEPTH", "Amount of synthetic vibrato added.");
    addKnob(vibrate, "vibrate", "VIB RATE", "Speed of the synthetic vibrato.");
    addKnob(vibdelay, "vibdelay", "VIB DELAY", "How long a note is held before synthetic vibrato fades in.");
    addKnob(transition, "transition", "TRANSITION", "Glide time between target notes.");
    addKnob(smoothing, "smoothing", "SMOOTHING", "Steadies the pitch reading that correction reacts to.");
    addKnob(sensitivity, "sensitivity", "SENSITIVITY", "Higher values track quieter and breathier singing.");
    addKnob(guard, "octaveguard", "OCTAVE GUARD", "Resists sudden false octave jumps.");
    addKnob(rangemin, "rangemin", "MIN", "Lowest pitch the detector looks for (Custom range).");
    addKnob(rangemax, "rangemax", "MAX", "Highest pitch the detector looks for (Custom range).");
    addKnob(manual, "manualnote", "NOTE", "The note to tune to in Manual target mode.");
    addKnob(output, "output", "OUTPUT", "Output level.");
    for (auto* k : { &rangemin, &rangemax, &manual, &output })
    {
        k->slider.setSliderStyle(juce::Slider::LinearBar);
        k->slider.setColour(juce::Slider::trackColourId, violetDim);
    }

    addChoice(key, "key", "KEY", "Root note of the song.");
    addChoice(scale, "scale", "SCALE", "Notes the correction may use. Click the note buttons to make your own.");
    addChoice(quality, "quality", "MODE", "Live: lowest latency. Studio: wider range and finer resampling.");
    addChoice(range, "range", "VOICE RANGE", "Restricts pitch detection. Higher ranges also lower latency.");
    addChoice(target, "target", "TARGET", "Tune to the scale, to held MIDI notes, or to one fixed note.");

    formantKeep.setClickingTogglesState(true);
    formantKeep.setTooltip("On: your voice keeps its size when pitch moves. Off: formants follow the pitch.");
    bypass.setClickingTogglesState(true);
    keepLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, "formantkeep", formantKeep);
    bypassLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, "bypass", bypass);
    preset.onClick = [this] { showPresetMenu(); };
    preset.setColour(juce::TextButton::textColourOffId, text);
    for (auto* b : { &preset, &formantKeep, &bypass }) canvas.addAndMakeVisible(*b);

    for (int i = 0; i < 12; ++i)
    {
        notes[(size_t) i].setButtonText(noteNames[i]);
        notes[(size_t) i].onClick = [this, i] { toggleNote(i); };
        canvas.addAndMakeVisible(notes[(size_t) i]);
    }

    setResizable(true, true);
    setResizeLimits(baseW * 3 / 4, baseH * 3 / 4, baseW * 2, baseH * 2);
    getConstrainer()->setFixedAspectRatio((double) baseW / baseH);
    setSize(baseW, baseH);
    resized();
    timerCallback();
    startTimerHz(30);
}

PitchKingEditor::~PitchKingEditor() { setLookAndFeel(nullptr); }

void PitchKingEditor::addKnob(Knob& k, const char* id, const char* name, const char* tip)
{
    k.label.setText(name, juce::dontSendNotification);
    k.label.setJustificationType(juce::Justification::centred);
    k.label.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    k.slider.setTooltip(tip);
    k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
    k.link = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state, id, k.slider);
    canvas.addAndMakeVisible(k.slider);
    canvas.addAndMakeVisible(k.label);
}

void PitchKingEditor::addChoice(Choice& c, const char* id, const char* name, const char* tip)
{
    c.label.setText(name, juce::dontSendNotification);
    c.label.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(proc.state.getParameter(id)))
        c.box.addItemList(p->choices, 1);
    c.box.setTooltip(tip);
    c.link = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.state, id, c.box);
    canvas.addAndMakeVisible(c.box);
    canvas.addAndMakeVisible(c.label);
}

void PitchKingEditor::paint(juce::Graphics& g) { g.fillAll(bg); }

void PitchKingEditor::paintCanvas(juce::Graphics& g)
{
    g.fillAll(bg);

    // Wordmark, with a small crown sitting on the I of KING.
    const juce::Font font(juce::FontOptions(28.0f, juce::Font::bold));
    g.setFont(font);
    auto widthOf = [&](const juce::String& s) { return juce::GlyphArrangement::getStringWidth(font, s); };
    g.setColour(text);
    g.drawText("PITCH ", juce::Rectangle<float>(20, 20, 140, 34), juce::Justification::left);
    const float kingX = 20 + widthOf("PITCH ");
    g.setColour(violet.brighter(0.3f));
    g.drawText("KING", juce::Rectangle<float>(kingX, 20, 120, 34), juce::Justification::left);
    const float cx = kingX + widthOf("K") + widthOf("I") / 2.0f;
    juce::Path crown;
    crown.startNewSubPath(cx - 8, 22); crown.lineTo(cx - 9, 11); crown.lineTo(cx - 4, 16);
    crown.lineTo(cx, 8); crown.lineTo(cx + 4, 16); crown.lineTo(cx + 9, 11); crown.lineTo(cx + 8, 22);
    crown.closeSubPath();
    g.fillPath(crown);
    g.setColour(dim);
    g.setFont(10.0f);
    g.drawText("HACHITUNE  |  VOCAL PITCH ENGINE", 20, 52, 220, 14, juce::Justification::left);

    g.setColour(panel);
    g.fillRoundedRectangle(12, 322, 956, 150, 8);
    g.fillRoundedRectangle(12, 480, 956, 110, 8);

    const double sr = proc.rate.load();
    g.setColour(dim);
    g.setFont(11.0f);
    g.drawText("LATENCY  " + juce::String(proc.latency.load()) + " smp  /  "
                   + juce::String(1000.0 * proc.latency.load() / sr, 1) + " ms",
               420, 606, 220, 16, juce::Justification::left);
    auto meter = [&](float yy, const char* name, float level)
    {
        g.setColour(dim);
        g.drawText(name, 420, (int) yy - 5, 28, 14, juce::Justification::left);
        g.setColour(line);
        g.fillRoundedRectangle(450, yy, 180, 5, 2);
        const float db = juce::Decibels::gainToDecibels(level, -60.0f);
        g.setColour(level >= 1.0f ? juce::Colours::red : violet);
        g.fillRoundedRectangle(450, yy, 180 * juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f), 5, 2);
    };
    meter(630, "IN", inLevel);
    meter(644, "OUT", outLevel);
}

void PitchKingEditor::resized()
{
    canvas.setTransform(juce::AffineTransform::scale((float) getWidth() / baseW));

    auto choice = [](Choice& c, int x, int y, int w) { c.label.setBounds(x - 4, y, w, 14); c.box.setBounds(x, y + 16, w, 26); };
    preset.setBounds(270, 30, 230, 26);
    choice(key, 516, 14, 80);
    choice(scale, 608, 14, 170);
    choice(quality, 790, 14, 178);

    graph.setBounds(12, 70, 956, 244);

    auto knob = [](Knob& k, int x, int y, int w, int h) { k.label.setBounds(x, y, w, 14); k.slider.setBounds(x, y + 14, w, h - 14); };
    int x = 40;
    for (auto* k : { &retune, &humanize, &flex, &amount }) { knob(*k, x, 330, 165, 136); x += 240; }

    x = 18;
    for (auto* k : { &formant, &vibkeep, &vibdepth, &vibrate, &vibdelay, &transition, &smoothing, &sensitivity, &guard })
    { knob(*k, x, 486, 104, 100); x += 105; }

    for (int i = 0; i < 12; ++i) notes[(size_t) i].setBounds(12 + i * 33, 604, 31, 24);
    formantKeep.setBounds(12, 632, 160, 22);
    bypass.setBounds(180, 632, 80, 22);

    choice(range, 660, 594, 100);
    choice(target, 768, 594, 92);
    auto slim = [](Knob& k, int xx, int y, int w) { k.label.setBounds(xx, y, w, 14); k.slider.setBounds(xx, y + 16, w, 24); };
    slim(output, 868, 594, 100);
    // Custom range and manual note sit under their selectors.
    rangemin.slider.setBounds(660, 638, 49, 17);
    rangemax.slider.setBounds(711, 638, 49, 17);
    manual.slider.setBounds(768, 638, 92, 17);
    for (auto* k : { &rangemin, &rangemax, &manual }) k->label.setVisible(false);
}

void PitchKingEditor::toggleNote(int pc)
{
    const int mask = proc.activeNoteMask() ^ (1 << pc);
    for (int i = 0; i < 12; ++i)
        PresetManager::set(proc.state, "note" + juce::String(i), (mask >> i) & 1 ? 1.0f : 0.0f);
    PresetManager::set(proc.state, "scale", (float) (pk::kNumScales - 1));
    timerCallback();
}

void PitchKingEditor::showPresetMenu()
{
    juce::PopupMenu m;
    const auto& list = PresetManager::factory();
    for (int i = 0; i < (int) list.size(); ++i) m.addItem(i + 1, list[(size_t) i].name);
    m.addSeparator();
    m.addItem(1000, "Save my preset...");
    m.addItem(1001, "Load my preset...");

    juce::Component::SafePointer<PitchKingEditor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(preset), [safe](int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result < 1000) { PresetManager::apply(safe->proc.state, result - 1); return; }

        const bool saving = result == 1000;
        PresetManager::userFolder().createDirectory();
        safe->chooser = std::make_unique<juce::FileChooser>(saving ? "Save preset" : "Load preset",
                                                            PresetManager::userFolder(), "*.pkpreset");
        const int chooserFlags = juce::FileBrowserComponent::canSelectFiles
                        | (saving ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                                  : juce::FileBrowserComponent::openMode);
        safe->chooser->launchAsync(chooserFlags, [safe, saving](const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (safe == nullptr || file == juce::File()) return;
            const bool ok = saving ? PresetManager::save(safe->proc.state, file.withFileExtension("pkpreset"))
                                   : PresetManager::load(safe->proc.state, file);
            if (! ok)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "PITCH KING",
                    saving ? "The preset could not be saved." : "That file is not a PITCH KING preset.");
        });
    });
}

void PitchKingEditor::timerCallback()
{
    graph.update();
    preset.setButtonText(proc.state.state.getProperty("preset", "Custom").toString());

    const int mask = proc.activeNoteMask();
    for (int i = 0; i < 12; ++i) notes[(size_t) i].setToggleState((mask >> i) & 1, juce::dontSendNotification);

    const bool custom = range.box.getSelectedItemIndex() == (int) pk::VoiceRange::Custom;
    rangemin.slider.setEnabled(custom);
    rangemax.slider.setEnabled(custom);
    manual.slider.setEnabled(target.box.getSelectedItemIndex() == (int) pk::TargetMode::Manual);

    inLevel = juce::jmax(proc.inputPeak.exchange(0.0f), inLevel * 0.85f);
    outLevel = juce::jmax(proc.outputPeak.exchange(0.0f), outLevel * 0.85f);
    canvas.repaint(410, 600, 245, 56);
}
