#include "PluginEditor.h"

namespace th = pvst::theme;
using namespace strand;

namespace
{
constexpr int kW = 1120, kH = 730, kPad = 12, kHeader = 46, kSelBar = 30, kRowH = 49;
}

pvst::ScrubBox& StrandEditor::box (const char* id, const juce::String& label, int intDigits, int decimals, double step,
                                   const juce::String& help, std::vector<pvst::ScrubBox*>& row)
{
    auto* b = boxes.add (new pvst::ScrubBox (proc.param (id), label, intDigits, decimals, step));
    b->setTooltip (help);
    addAndMakeVisible (b);
    row.push_back (b);
    return *b;
}

StrandEditor::StrandEditor (StrandProcessor& p) : AudioProcessorEditor (p), proc (p), view (p)
{
    addAndMakeVisible (view);
    view.onSelectionChanged = [this] { selectionLine = view.selectionText(); repaint(); };

    // ---- header ----------------------------------------------------------------------------
    loadBtn.setTooltip ("Load a recording (WAV, AIFF, FLAC, OGG, MP3; up to 60 seconds are used). You can also drop a file anywhere on this window.");
    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a recording", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().existsAsFile()) proc.loadFile (fc.getResult());
        });
    };
    demoBtn.setTooltip ("Back to the built-in demo voice (a sung glide that sits between the piano keys on purpose).");
    demoBtn.onClick = [this] { proc.loadDemo(); };
    playBtn.setTooltip ("Play the sound at its recorded pitch (the ROOT KEY). Click again to stop. Notes from FL's piano roll / your keyboard play it too.");
    playBtn.onClick = [this] { setPlaying (! playing); };
    snapBtn.setTooltip ("THE main switch: pull every detected partial onto the nearest note of the scale (12 equal steps per octave by default). Orange = where each partial sounds now, faint white = where it was recorded.");
    snapBtn.onClick = [this]
    {
        auto& prm = proc.param (ids::snap);
        prm.beginChangeGesture();
        prm.setValueNotifyingHost (prm.getValue() > 0.5f ? 0.0f : 1.0f);
        prm.endChangeGesture();
    };
    for (auto* b : { &loadBtn, &demoBtn, &playBtn, &snapBtn }) addAndMakeVisible (b);

    // ---- selection bar ---------------------------------------------------------------------
    muteBtn.setTooltip ("Mute / unmute the selected partials (also: double-click a partial).");
    muteBtn.onClick = [this] { view.toggleFlagOnSelection (Edits::mute); };
    soloBtn.setTooltip ("Hear only the selected partials: mutes all the others.");
    soloBtn.onClick = [this] { view.soloSelection(); };
    unmuteBtn.setTooltip ("Unmute every partial.");
    unmuteBtn.onClick = [this] { view.unmuteAll(); };
    quieterBtn.setTooltip ("Selected partials 3 dB quieter (also: Alt + drag a partial up / down).");
    quieterBtn.onClick = [this] { view.gainSelection (-3.0f); };
    louderBtn.setTooltip ("Selected partials 3 dB louder.");
    louderBtn.onClick = [this] { view.gainSelection (3.0f); };
    freeBtn.setTooltip ("Keep the selected partials OUT of the snap, so you can place them freely between the notes while everything else is snapped. Click again to snap them again.");
    freeBtn.onClick = [this] { view.toggleFlagOnSelection (Edits::noSnap); };
    resetBtn.setTooltip ("Selected partials back to how they were recorded (position, level, mute).");
    resetBtn.onClick = [this] { view.resetSelection(); };
    allBtn.setTooltip ("Select every partial (then drag one to move them all, or use the buttons).");
    allBtn.onClick = [this] { view.selectAll(); };
    zoomBtn.setTooltip ("Show the whole sound again. Zoom: mouse wheel = pitch, Ctrl + wheel = time, Shift + wheel = scroll, middle-button drag = move.");
    zoomBtn.onClick = [this] { view.resetZoom(); };
    for (auto* b : { &muteBtn, &soloBtn, &unmuteBtn, &quieterBtn, &louderBtn, &freeBtn, &resetBtn, &allBtn, &zoomBtn }) addAndMakeVisible (b);

    // ---- snap row ----------------------------------------------------------------------------
    box (ids::snapAmt, "Amount %", 3, 1, 5.0, "How far the partials are pulled onto the scale. 100 = exactly on the notes, 50 = half way, 0 = as recorded.", snapRow);
    modeChoice = std::make_unique<pvst::SegmentedChoice> (proc.param (ids::snapMode), "How to snap", juce::StringArray { "Whole partial", "Every moment" });
    modeChoice->setTooltip ("WHOLE PARTIAL: each partial is shifted as one piece so that its average lands on a note; its slides and vibrato stay (see KEEP MOTION).\n"
                            "EVERY MOMENT: each partial is forced onto the nearest note at every instant, so slides become stairs (hard auto-tune, but for every overtone separately).");
    addAndMakeVisible (*modeChoice);
    box (ids::edo, "Steps / octave", 2, 0, 1.0, "The scale: how many equal steps per octave. 12 = normal piano tuning. Try 5, 7, 19, 24, 31... The grid in the picture follows. The keyboard plays one step per key.", snapRow);
    box (ids::glide, "Glide ms", 3, 1, 5.0, "EVERY MOMENT mode: how quickly a partial moves when it changes to another note. 0 = hard steps, higher = it slides.", snapRow);
    box (ids::motion, "Keep motion %", 3, 1, 5.0, "WHOLE PARTIAL mode: how much of each partial's own movement (slides, vibrato) is kept. 0 = every partial becomes a perfectly flat line on its note.", snapRow);
    box (ids::spread, "Spread %", 3, 1, 5.0, "Distance between the partials. 100 = as recorded. Below 100 squeezes the overtones together, above 100 pulls them apart (around the sound's lowest tone). With SNAP on, the result still lands on the scale.", snapRow);

    // ---- sampler row -----------------------------------------------------------------------
    box (ids::start, "Start %", 3, 2, 1.0, "Where playback starts (also: drag the left handle above the picture). With SPEED 0 this is the frozen moment: move it to scrub through the sound.", samplerRow);
    box (ids::end, "End %", 3, 2, 1.0, "Where playback ends (right handle above the picture).", samplerRow);
    loopToggle = std::make_unique<pvst::SegmentedToggle> (proc.param (ids::loop), "Loop", "off", "on");
    loopToggle->setTooltip ("Repeat the part between START and END for as long as the key is held.");
    addAndMakeVisible (*loopToggle);
    box (ids::speed, "Speed %", 3, 1, 5.0, "Playback speed WITHOUT changing the pitch. 100 = as recorded, 50 = half speed, 0 = frozen on START, negative = backwards.", samplerRow);
    auto& root = box (ids::rootKey, "Root key", 3, 0, 1.0, "The key that plays the sound at its recorded pitch. Other keys transpose it (the timing stays the same).", samplerRow);
    root.suffix = [] (double v) { return juce::MidiMessage::getMidiNoteName ((int) v, true, true, 5); };
    box (ids::tune, "Tune st", 2, 2, 1.0, "Transpose everything, in semitones (before the snap).", samplerRow);
    box (ids::noise, "Breath %", 3, 1, 5.0, "Level of everything that is NOT a partial: breath, consonants, hiss. It is never retuned. 0 = only the pure partials.", samplerRow);
    box (ids::width, "Width %", 3, 1, 5.0, "Stereo: sends every other partial left / right. 0 = mono.", samplerRow);
    box (ids::attack, "Attack ms", 4, 1, 5.0, "Fade-in time of a note.", samplerRow);
    box (ids::release, "Release ms", 4, 1, 10.0, "Fade-out time after the key is released.", samplerRow);
    box (ids::gain, "Gain dB", 2, 1, 1.0, "Output level. (A safety limiter at -1 dB is always on.)", samplerRow);

    setSize (kW, kH);
    startTimerHz (20);
    timerCallback();
}

StrandEditor::~StrandEditor() { setPlaying (false); }

void StrandEditor::setPlaying (bool on)
{
    if (on == playing) return;
    playing = on;
    if (on)
    {
        playingNote = (int) proc.value (ids::rootKey);
        proc.uiKeys.noteOn (1, playingNote, 0.8f);
        playTicks = 0;
    }
    else
        proc.uiKeys.noteOff (1, playingNote, 0.0f);
    playBtn.setText (playing ? "STOP" : "PLAY");
    playBtn.setActive (playing);
}

void StrandEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    if (files.size() > 0) proc.loadFile (juce::File (files[0]));
    repaint();
}

void StrandEditor::timerCallback()
{
    proc.collectGarbage();

    const bool snapOn = proc.value (ids::snap) > 0.5f;
    snapBtn.setActive (snapOn);
    snapBtn.setText ((snapOn ? "SNAPPED TO " : "SNAP TO ") + juce::String ((int) proc.value (ids::edo)) + "-EDO");

    // The PLAY button pops back up when the sound has run to its end.
    if (playing && ++playTicks > 6 && proc.engine.uiPlayhead.load() < 0.0f) setPlaying (false);

    juce::String h;
    if (auto m = proc.getModel())
    {
        h << juce::String (m->name) << th::dot() << juce::String (m->lengthSeconds(), 2) << " s" << th::dot() << (int) m->tracks.size() << " partials found";
        if (m->truncated) h << th::dot() << "only the first 60 s are used";
    }
    else
        h = "Listening to the sound...";
    const auto problem = proc.statusText();
    if (problem.isNotEmpty()) h = problem;
    if (proc.analysisProgress() >= 0.0f) h = "Finding the partials... " + juce::String ((int) (proc.analysisProgress() * 100.0f)) + " %";
    if (proc.modelGeneration() != seenGeneration) { seenGeneration = proc.modelGeneration(); selectionLine = view.selectionText(); repaint(); }
    if (selectionLine.isEmpty()) selectionLine = view.selectionText();
    if (h != headerText) { headerText = h; repaint(); }
}

void StrandEditor::paint (juce::Graphics& g)
{
    g.fillAll (th::bg);
    g.setColour (th::fg);
    g.setFont (th::sans (22.0f, true).withExtraKerningFactor (0.28f));
    g.drawText ("STRAND", kPad, 8, 150, 30, juce::Justification::centredLeft);
    g.setColour (th::dim());
    g.setFont (th::sans (13.0f));
    g.drawText (headerText, 150, 8, loadBtn.getX() - 160, 30, juce::Justification::centredLeft);

    // Selection line (left of the selection buttons).
    g.setColour (th::text());
    g.setFont (th::sans (12.5f));
    g.drawFittedText (selectionLine, kPad, view.getBottom() + 4, muteBtn.getX() - kPad - 10, kSelBar - 4, juce::Justification::centredLeft, 2, 0.85f);

    // Row titles.
    th::drawSectionTitle (g, "Snap", { kPad, snapBtn.getY() - 2, 80, 14 });
    th::drawSectionTitle (g, "Sampler", { kPad, loopToggle->getY() - 2, 80, 14 });

    g.setColour (th::mix (0.42f));
    g.setFont (th::mono (10.5f));
    g.drawText (juce::String ("v") + kVersion + th::dot() + "build " + PVST_BUILD_NUMBER + th::dot() + PVST_GIT_HASH
                    + (proc.safetyFaults() > 0 ? th::dot() + "safety resets: " + juce::String (proc.safetyFaults()) : juce::String()),
                getWidth() - 420, getHeight() - 16, 410, 14, juce::Justification::centredRight);
}

void StrandEditor::paintOverChildren (juce::Graphics& g)
{
    if (! dropHover) return;
    g.setColour (th::bg.withAlpha (0.8f));
    g.fillRect (view.getBounds());
    g.setColour (th::fg);
    g.drawRect (view.getBounds(), 2);
    g.setFont (th::sans (20.0f));
    g.drawText ("Drop the recording here", view.getBounds(), juce::Justification::centred);
}

void StrandEditor::resized()
{
    auto r = getLocalBounds().reduced (kPad, 0);
    auto header = r.removeFromTop (kHeader).reduced (0, 9);
    playBtn.setBounds (header.removeFromRight (90)); header.removeFromRight (6);
    demoBtn.setBounds (header.removeFromRight (110)); header.removeFromRight (6);
    loadBtn.setBounds (header.removeFromRight (120));

    auto bottom = r.removeFromBottom (18);
    juce::ignoreUnused (bottom);

    // Two control rows at the bottom.
    auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w) { c.setBounds (row.removeFromLeft (w)); row.removeFromLeft (11); };
    auto samplerArea = r.removeFromBottom (kRowH); r.removeFromBottom (8);
    auto snapArea = r.removeFromBottom (kRowH); r.removeFromBottom (10);

    snapArea.removeFromLeft (76);
    snapBtn.setBounds (snapArea.removeFromLeft (190).withTrimmedTop (4)); snapArea.removeFromLeft (18);
    place (snapArea, *snapRow[0], snapRow[0]->preferredWidth());            // amount
    place (snapArea, *modeChoice, 230);
    for (size_t i = 1; i < snapRow.size(); ++i) place (snapArea, *snapRow[i], juce::jmax (snapRow[i]->preferredWidth(), 92));

    samplerArea.removeFromLeft (76);
    place (samplerArea, *samplerRow[0], samplerRow[0]->preferredWidth());   // start
    place (samplerArea, *samplerRow[1], samplerRow[1]->preferredWidth());   // end
    place (samplerArea, *loopToggle, 84);
    for (size_t i = 2; i < samplerRow.size(); ++i)
        place (samplerArea, *samplerRow[i], samplerRow[i]->preferredWidth() + (i == 3 ? 34 : 0)); // root key has a note name next to it

    // Selection bar.
    auto sel = r.removeFromBottom (kSelBar).reduced (0, 3);
    for (auto* b : { &zoomBtn, &allBtn, &resetBtn, &freeBtn, &louderBtn, &quieterBtn, &unmuteBtn, &soloBtn, &muteBtn })
    {
        const int w = b == &zoomBtn || b == &unmuteBtn || b == &allBtn ? 96 : 74;
        b->setBounds (sel.removeFromRight (w)); sel.removeFromRight (4);
    }
    view.setBounds (r);
}
