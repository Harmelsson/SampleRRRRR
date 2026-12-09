#include "PluginEditor.h"

namespace th = pvst::theme;
using namespace strand;

namespace
{
constexpr int kW = 1180, kH = 790, kPad = 12, kHeader = 46, kSelBar = 30, kRowH = 49;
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

    // ---- tools (v0.2.0) ------------------------------------------------------------------------
    selectTool.setTooltip ("SELECT: click / drag the partials to select, move, make louder or quieter (the normal mode).");
    melodyTool.setTooltip ("MELODY PEN: draw the melody you want, right over the picture. The dotted line is the melody that was sung; "
                           "the whole sound follows your line (every overtone moves together, so it stays the same voice). "
                           "Right-drag (or Alt-drag) erases. DRAWN MELODY % fades between the sung and your drawn melody.");
    partialTool.setTooltip ("PARTIAL PEN: draw a brand-new overtone (a pure sine) anywhere, as long and as curvy as you like. "
                            "It plays at once and can be selected, moved, muted and snapped like the detected ones. RESET deletes it.");
    selectTool.onClick = [this] { setTool (PartialView::Tool::select); };
    melodyTool.onClick = [this] { setTool (PartialView::Tool::melodyPen); };
    partialTool.onClick = [this] { setTool (PartialView::Tool::partialPen); };
    for (auto* b : { &selectTool, &melodyTool, &partialTool }) addAndMakeVisible (b);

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
    scaleChoice = std::make_unique<pvst::ChoiceBox> (proc.param (ids::scale), "Scale", juce::StringArray { "Equal steps", "Scala file", "Harmonics of the voice", "Harmonics of the key" });
    scaleChoice->setTooltip ("What the snap pulls onto.\n"
                             "EQUAL STEPS: STEPS / OCTAVE equal notes per octave (12 = piano).\n"
                             "SCALA FILE: any scale from a .scl file (LOAD .SCL). Seed can export its scales as .scl, so this is how a Seed scale gets into Strand. One key = one scale note.\n"
                             "HARMONICS OF THE VOICE: every overtone is pulled onto a whole-number multiple of the sound's own melody, moment by moment: rough or noisy sounds become pure and organ-like.\n"
                             "HARMONICS OF THE KEY: every overtone is pulled onto the overtones of the key you play: any sound turns into that note.");
    addAndMakeVisible (*scaleChoice);
    box (ids::edo, "Steps / octave", 2, 0, 1.0, "EQUAL STEPS scale: how many equal steps per octave. 12 = normal piano tuning. Try 5, 7, 19, 24, 31... The grid in the picture follows. The keyboard plays one step per key.", snapRow);
    sclBtn.setTooltip ("Load a Scala scale (.scl) and switch SCALE to it. Thousands of scales: huygens-fokker.org/scala. Seed's EXPORT .SCL makes one from a Seed scale.");
    sclBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a Scala scale", juce::File(), "*.scl");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            if (proc.setScala (f.loadFileAsString(), f.getFileNameWithoutExtension()))
            {
                auto& prm = proc.param (ids::scale);
                prm.beginChangeGesture();
                prm.setValueNotifyingHost (prm.convertTo0to1 ((float) gridScala));
                prm.endChangeGesture();
            }
            else
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Strand", "That file is not a usable Scala scale.");
        });
    };
    addAndMakeVisible (sclBtn);
    whatChoice = std::make_unique<pvst::SegmentedChoice> (proc.param (ids::snapWhat), "What snaps", juce::StringArray { "Every overtone", "The melody" });
    whatChoice->setTooltip ("EVERY OVERTONE: each partial is snapped on its own (the weird one: the timbre itself gets tuned, voices turn into chords and bells).\n"
                            "THE MELODY: only the voice's fundamental is snapped and all its overtones move with it: a classic auto-tune that keeps the voice natural. "
                            "Works together with the MELODY PEN (draw roughly, the snap makes it exact).");
    addAndMakeVisible (*whatChoice);

    // ---- feel row ------------------------------------------------------------------------------
    modeChoice = std::make_unique<pvst::SegmentedChoice> (proc.param (ids::snapMode), "How to snap", juce::StringArray { "Whole partial", "Every moment" });
    modeChoice->setTooltip ("WHOLE PARTIAL: each partial is shifted as one piece so that its average lands on a note; its slides and vibrato stay (see KEEP MOTION).\n"
                            "EVERY MOMENT: each partial is forced onto the nearest note at every instant, so slides become stairs (hard auto-tune, but for every overtone separately).\n"
                            "(WHAT SNAPS = THE MELODY always snaps moment by moment; GLIDE sets how hard.)");
    addAndMakeVisible (*modeChoice);
    box (ids::glide, "Glide ms", 3, 1, 5.0, "EVERY MOMENT mode (and THE MELODY): how quickly a partial moves when it changes to another note. 0 = hard steps (robot), higher = it slides.", feelRow);
    box (ids::motion, "Keep motion %", 3, 1, 5.0, "WHOLE PARTIAL mode: how much of each partial's own movement (slides, vibrato) is kept. 0 = every partial becomes a perfectly flat line on its note.", feelRow);
    box (ids::spread, "Spread %", 3, 1, 5.0, "Distance between the partials. 100 = as recorded. Below 100 squeezes the overtones together, above 100 pulls them apart (around the sound's lowest tone). With SNAP on, the result still lands on the scale.", feelRow);
    box (ids::melody, "Melody %", 3, 1, 5.0, "Size of the melody's moves. 100 = as sung, 0 = one flat pitch (monotone robot), 200 = every interval twice as big, negative = the melody upside down. The voice's own timbre stays.", feelRow);
    box (ids::tuneAmt, "Drawn melody %", 3, 1, 5.0, "How much the MELODY PEN line is followed. 100 = exactly your drawn line, 0 = the sung melody, in between = part way. Automate it to morph between the two.", feelRow);
    clearLineBtn.setTooltip ("Erase the whole drawn melody line (the sound goes back to its own melody).");
    clearLineBtn.onClick = [this] { view.clearMelodyLine(); };
    clearDrawnBtn.setTooltip ("Delete every partial drawn with the PARTIAL PEN.");
    clearDrawnBtn.onClick = [this] { view.deleteDrawnPartials(); };
    for (auto* b : { &clearLineBtn, &clearDrawnBtn }) addAndMakeVisible (b);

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
    setTool (PartialView::Tool::select);
    startTimerHz (20);
    timerCallback();
}

void StrandEditor::setTool (PartialView::Tool t)
{
    view.setTool (t);
    view.setMouseCursor (t == PartialView::Tool::select ? juce::MouseCursor::NormalCursor : juce::MouseCursor::CrosshairCursor);
    selectTool.setActive (t == PartialView::Tool::select);
    melodyTool.setActive (t == PartialView::Tool::melodyPen);
    partialTool.setActive (t == PartialView::Tool::partialPen);
    selectionLine = view.selectionText();
    repaint();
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
    juce::String target;
    switch ((int) proc.value (ids::scale))
    {
        case gridScala:     target = proc.scalaName().isNotEmpty() ? proc.scalaName().toUpperCase() : juce::String ((int) proc.value (ids::edo)) + "-EDO (NO .SCL)"; break;
        case gridHarmVoice: target = "HARMONICS"; break;
        case gridHarmKey:   target = "KEY HARMONICS"; break;
        default:            target = juce::String ((int) proc.value (ids::edo)) + "-EDO"; break;
    }
    snapBtn.setText ((snapOn ? "SNAPPED TO " : "SNAP TO ") + target);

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
    g.drawFittedText (headerText, 150, 8, selectTool.getX() - 160, 30, juce::Justification::centredLeft, 1, 0.8f);

    // Selection line (left of the selection buttons).
    g.setColour (th::text());
    g.setFont (th::sans (12.5f));
    g.drawFittedText (selectionLine, kPad, view.getBottom() + 4, muteBtn.getX() - kPad - 10, kSelBar - 4, juce::Justification::centredLeft, 2, 0.85f);

    // Row titles.
    th::drawSectionTitle (g, "Snap", { kPad, snapBtn.getY() - 2, 80, 14 });
    th::drawSectionTitle (g, "Feel", { kPad, modeChoice->getY() - 2, 80, 14 });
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
    loadBtn.setBounds (header.removeFromRight (120)); header.removeFromRight (22);
    partialTool.setBounds (header.removeFromRight (104)); header.removeFromRight (4);
    melodyTool.setBounds (header.removeFromRight (104)); header.removeFromRight (4);
    selectTool.setBounds (header.removeFromRight (74));

    auto bottom = r.removeFromBottom (18);
    juce::ignoreUnused (bottom);

    // Two control rows at the bottom.
    auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w) { c.setBounds (row.removeFromLeft (w)); row.removeFromLeft (11); };
    auto samplerArea = r.removeFromBottom (kRowH); r.removeFromBottom (8);
    auto feelArea = r.removeFromBottom (kRowH); r.removeFromBottom (8);
    auto snapArea = r.removeFromBottom (kRowH); r.removeFromBottom (10);

    snapArea.removeFromLeft (76);
    snapBtn.setBounds (snapArea.removeFromLeft (230).withTrimmedTop (4)); snapArea.removeFromLeft (18);
    place (snapArea, *snapRow[0], snapRow[0]->preferredWidth());            // amount
    place (snapArea, *scaleChoice, 200);
    place (snapArea, *snapRow[1], juce::jmax (snapRow[1]->preferredWidth(), 92)); // steps / octave
    sclBtn.setBounds (snapArea.removeFromLeft (92).withTrimmedTop (20)); snapArea.removeFromLeft (18);
    place (snapArea, *whatChoice, 240);

    feelArea.removeFromLeft (76);
    place (feelArea, *modeChoice, 230);
    for (auto* b : feelRow) place (feelArea, *b, juce::jmax (b->preferredWidth(), 92));
    feelArea.removeFromLeft (8);
    clearLineBtn.setBounds (feelArea.removeFromLeft (140).withTrimmedTop (20)); feelArea.removeFromLeft (6);
    clearDrawnBtn.setBounds (feelArea.removeFromLeft (110).withTrimmedTop (20));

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
