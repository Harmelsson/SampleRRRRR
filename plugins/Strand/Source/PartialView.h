#pragma once
// Strand — the main picture: time left to right, pitch bottom to top (log scale, like a piano
// roll). Faint background = plain spectrogram of the recording. Lines = the detected partials.
//   white  : a partial where it was recorded
//   orange : where it sounds NOW (after snap / spread / hand moves); the white ghost stays visible
// Horizontal lines are the notes of the current scale, so snapping is visible as lines landing on
// the grid.
//
// Mouse (SELECT tool): click = select, Shift+click = add, drag a partial up/down = retune it,
// Alt+drag = louder / quieter, drag on empty space = box select, double-click a partial = mute,
// right-click = menu. Wheel = zoom pitch, Ctrl+wheel = zoom time, Shift+wheel = scroll pitch,
// middle-drag = move. The strip on top holds the START / END handles.
// v0.2.0 pens (user wish: "draw the overtones" and "an auto-tune I can micro-modify by drawing"):
//   MELODY PEN : draw where the voice's melody should go; the whole recording follows it
//                (right-drag = erase). The detected melody is shown as a dotted line.
//   PARTIAL PEN: draw a new partial (a sine) anywhere; it behaves like a detected one afterwards.
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "ui/Theme.h"

class PartialView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit PartialView (StrandProcessor& p) : proc (p)
    {
        selected.assign (strand::kMaxSlots, 0);
        setOpaque (true);
        startTimerHz (30);
    }

    std::function<void()> onSelectionChanged;

    enum class Tool { select, melodyPen, partialPen };
    void setTool (Tool t) { tool = t; dirty = true; repaint(); if (onSelectionChanged) onSelectionChanged(); }
    Tool getTool() const { return tool; }

    /// Remove the whole drawn melody line (the recording goes back to its own melody).
    void clearMelodyLine()
    {
        if (! model || ! model->tuneLine) return;
        for (int f = 0; f < model->numFrames; ++f) model->tuneLine[(size_t) f].store (0.0f);
        drawChanged();
    }
    /// Remove every hand-drawn partial.
    void deleteDrawnPartials()
    {
        if (! model) return;
        for (int d = 0; d < strand::kMaxDrawn; ++d) deleteDrawn (d);
        drawChanged();
    }
    int numDrawn() const { int n = 0; if (model) for (auto& d : model->drawn) n += d.live() ? 1 : 0; return n; }
    bool hasMelodyLine() const
    {
        if (! model || ! model->tuneLine) return false;
        for (int f = 0; f < model->numFrames; ++f) if (model->tuneAt (f) > 0.0f) return true;
        return false;
    }

    // ---- selection actions (also used by the editor's buttons) -------------------------------------
    int numSelected() const { int n = 0; for (char c : selected) n += c; return n; }
    void selectAll() { forAllSlots ([&] (int i) { selected[(size_t) i] = 1; }); changed (false); }
    void selectNone() { std::fill (selected.begin(), selected.end(), (char) 0); changed (false); }
    void toggleFlagOnSelection (int flag)
    {
        if (! model) return;
        bool allSet = true;
        forSelected ([&] (int i) { allSet = allSet && (model->edits.flags[(size_t) i].load() & flag); });
        forSelected ([&] (int i)
        {
            const int f = model->edits.flags[(size_t) i].load();
            model->edits.flags[(size_t) i].store (allSet ? (f & ~flag) : (f | flag));
        });
        changed (true);
    }
    void gainSelection (float db)
    {
        if (! model) return;
        const float k = std::pow (10.0f, db / 20.0f);
        forSelected ([&] (int i) { model->edits.gain[(size_t) i].store (juce::jlimit (0.0f, 8.0f, model->edits.gain[(size_t) i].load() * k)); });
        changed (true);
    }
    /// Back to as recorded. A DRAWN partial has no "as recorded": it is deleted.
    void resetSelection()
    {
        if (! model) return;
        forSelected ([&] (int i)
        {
            model->edits.offset[(size_t) i].store (0.0f);
            model->edits.gain[(size_t) i].store (1.0f);
            model->edits.flags[(size_t) i].store (0);
            if (strand::Model::isDrawnSlot (i)) deleteDrawn (i - strand::kMaxTracks);
        });
        drawChanged();
    }
    void resetAllEdits() { if (model) { model->edits.clear(); changed (true); } }
    /// Mute everything that is NOT selected (and un-mute the selection): "let me hear just these".
    void soloSelection()
    {
        if (! model || numSelected() == 0) return;
        forAllSlots ([&] (int i)
        {
            const int f = model->edits.flags[(size_t) i].load();
            model->edits.flags[(size_t) i].store (selected[(size_t) i] ? (f & ~strand::Edits::mute) : (f | strand::Edits::mute));
        });
        changed (true);
    }
    void unmuteAll()
    {
        if (! model) return;
        forAllSlots ([&] (int i) { model->edits.flags[(size_t) i].store (model->edits.flags[(size_t) i].load() & ~strand::Edits::mute); });
        changed (true);
    }
    void resetZoom() { fitView(); dirty = true; repaint(); }

    /// One line about the selection for the editor's info bar.
    juce::String selectionText() const
    {
        if (! model) return {};
        if (tool == Tool::melodyPen)
            return "MELODY PEN: draw where the voice should go (dotted line = its own melody). The whole sound follows. Right-drag = erase.";
        if (tool == Tool::partialPen)
            return "PARTIAL PEN: draw a new overtone anywhere (" + juce::String (numDrawn()) + " of " + juce::String (strand::kMaxDrawn)
                 + " used). Afterwards select / move / mute it like any other. RESET deletes it.";
        const int n = numSelected();
        if (n == 0) return "Click a line to select a partial. Drag it up or down to retune it. Drag on empty space to select several.";
        if (n > 1) return juce::String (n) + " partials selected";
        for (int i = 0; i < strand::kMaxSlots; ++i)
            if (selected[(size_t) i] && model->exists (i))
            {
                const float centre = model->centreOf (i);
                const float off = model->edits.offset[(size_t) i].load();
                const float g = model->edits.gain[(size_t) i].load();
                const int f = model->edits.flags[(size_t) i].load();
                juce::String s = (strand::Model::isDrawnSlot (i) ? "Drawn partial " + juce::String (i - strand::kMaxTracks + 1) : "Partial " + juce::String (i + 1))
                               + pvst::theme::dot() + juce::String (std::exp2 (centre), 1) + " Hz (" + noteText (centre) + ")";
                s << pvst::theme::dot() << "moved " << (off >= 0 ? "+" : "") << juce::String (off * 100.0f, 0) << " cents";
                s << pvst::theme::dot() << "level " << (g > 0.0f ? juce::String (20.0f * std::log10 (g), 1) + " dB" : juce::String ("off"));
                if (f & strand::Edits::mute) s << pvst::theme::dot() << "MUTED";
                if (f & strand::Edits::noSnap) s << pvst::theme::dot() << "not snapped";
                return s;
            }
        return {};
    }

    // ---- painting ------------------------------------------------------------------------------
    void resized() override { dirty = true; }

    void paint (juce::Graphics& g) override
    {
        namespace th = pvst::theme;
        g.fillAll (th::bg);
        const auto plot = plotArea();
        if (plot.getWidth() < 10 || plot.getHeight() < 10) return;
        if (! model)
        {
            g.setColour (th::dim()); g.setFont (th::sans (15.0f));
            g.drawText ("Listening to the sound...", plot, juce::Justification::centred);
            return;
        }
        if (dirty || cache.getWidth() != plot.getWidth() || cache.getHeight() != plot.getHeight())
            renderCache (plot.getWidth(), plot.getHeight());
        g.drawImageAt (cache, plot.getX(), plot.getY());
        paintAxis (g, plot);

        // Outside START..END: darkened.
        const float a = proc.value (strand::ids::start) * 0.01f, b = proc.value (strand::ids::end) * 0.01f;
        const float xs = timeToX (std::min (a, b), plot), xe = timeToX (std::max (a, b), plot);
        g.setColour (th::bg.withAlpha (0.62f));
        if (xs > (float) plot.getX()) g.fillRect (juce::Rectangle<float> ((float) plot.getX(), (float) plot.getY(), std::min (xs, (float) plot.getRight()) - (float) plot.getX(), (float) plot.getHeight()));
        if (xe < (float) plot.getRight()) g.fillRect (juce::Rectangle<float> (std::max (xe, (float) plot.getX()), (float) plot.getY(), (float) plot.getRight() - std::max (xe, (float) plot.getX()), (float) plot.getHeight()));

        // Ruler with the START / END handles.
        auto ruler = rulerArea();
        g.setColour (th::mix (0.06f)); g.fillRect (ruler);
        for (int k = 0; k < 2; ++k)
        {
            const float x = k == 0 ? xs : xe;
            if (x < (float) plot.getX() - 1.0f || x > (float) plot.getRight() + 1.0f) continue;
            g.setColour (th::mix (0.75f));
            g.drawVerticalLine ((int) x, (float) ruler.getY(), (float) plot.getBottom());
            juce::Path tri;
            const float top = (float) ruler.getY() + 2.0f, bot = (float) ruler.getBottom() - 2.0f, dir = k == 0 ? 1.0f : -1.0f;
            tri.addTriangle (x, top, x + dir * 9.0f, (top + bot) * 0.5f, x, bot);
            g.fillPath (tri);
        }
        g.setColour (th::dim()); g.setFont (th::sans (10.5f));
        g.drawText (juce::String (model->lengthSeconds() * tLo, 2) + " s", ruler.withTrimmedLeft (4), juce::Justification::centredLeft);
        g.drawText (juce::String (model->lengthSeconds() * tHi, 2) + " s", ruler.withTrimmedRight (4), juce::Justification::centredRight);

        // Playhead.
        const float ph = proc.engine.uiPlayhead.load();
        if (ph >= 0.0f)
        {
            const float x = timeToX (ph, plot);
            if (x >= (float) plot.getX() && x <= (float) plot.getRight())
            {
                g.setColour (th::fg.withAlpha (0.85f));
                g.drawVerticalLine ((int) x, (float) plot.getY(), (float) plot.getBottom());
            }
        }
        if (boxSelecting)
        {
            g.setColour (th::fg.withAlpha (0.10f)); g.fillRect (box);
            g.setColour (th::fg.withAlpha (0.6f)); g.drawRect (box, 1);
        }
        const float prog = proc.analysisProgress();
        if (prog >= 0.0f)
        {
            auto r = plot.withSizeKeepingCentre (260, 30);
            g.setColour (th::bg.withAlpha (0.9f)); g.fillRect (r);
            g.setColour (th::frame()); g.drawRect (r, 1);
            g.setColour (th::mix (0.25f)); g.fillRect (r.reduced (2).withWidth ((int) ((float) (r.getWidth() - 4) * prog)));
            g.setColour (th::text()); g.setFont (th::sans (13.0f));
            g.drawText ("Finding the partials...", r, juce::Justification::centred);
        }
        g.setColour (th::frame());
        g.drawRect (getLocalBounds(), 1);
    }

    // ---- mouse ---------------------------------------------------------------------------------
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! model) return;
        const auto plot = plotArea();
        dragKind = Drag::none;
        leftDown = e.mods.isLeftButtonDown();
        if (e.mods.isMiddleButtonDown())
        {
            dragKind = Drag::pan;
            panStart = { pLo, pHi, tLo, tHi };
            return;
        }
        if (rulerArea().contains (e.getPosition()) && leftDown)
        {
            const float a = proc.value (strand::ids::start) * 0.01f, b = proc.value (strand::ids::end) * 0.01f;
            const float t = xToTime (e.position.x, plot);
            dragParam = std::abs (t - a) <= std::abs (t - b) ? &proc.param (strand::ids::start) : &proc.param (strand::ids::end);
            dragParam->beginChangeGesture();
            dragKind = Drag::handle;
            mouseDrag (e);
            return;
        }
        if (! plot.contains (e.getPosition())) return;
        if (tool == Tool::melodyPen)
        {
            dragKind = (e.mods.isPopupMenu() || e.mods.isAltDown()) ? Drag::erase : Drag::melody;
            penFrame = -1;
            penStroke (e.position, plot);
            return;
        }
        if (tool == Tool::partialPen && leftDown && ! e.mods.isPopupMenu())
        {
            penSlot = -1;
            for (int d = 0; d < strand::kMaxDrawn; ++d) if (! model->drawn[(size_t) d].live()) { penSlot = d; break; }
            if (penSlot < 0) return; // all slots used (the info line says so)
            auto& dp = model->drawn[(size_t) penSlot];
            float peak = 0.0f;
            for (const auto& tr : model->tracks) peak = std::max (peak, tr.peakAmp);
            dp.level.store (peak > 0.0f ? 0.35f * peak : 0.05f); // clearly audible, never louder than the sound
            const int i = strand::kMaxTracks + penSlot;
            model->edits.offset[(size_t) i].store (0.0f);
            model->edits.gain[(size_t) i].store (1.0f);
            model->edits.flags[(size_t) i].store (0);
            dragKind = Drag::partial;
            penFrame = -1;
            penStroke (e.position, plot);
            return;
        }
        const int hit = trackAt (e.position, plot);
        if (e.mods.isPopupMenu())
        {
            if (hit >= 0 && ! selected[(size_t) hit]) { selectNone(); selected[(size_t) hit] = 1; changed (false); }
            showMenu();
            return;
        }
        if (! leftDown) return;
        if (hit >= 0)
        {
            if (e.mods.isShiftDown()) selected[(size_t) hit] = (char) ! selected[(size_t) hit];
            else if (! selected[(size_t) hit]) { std::fill (selected.begin(), selected.end(), (char) 0); selected[(size_t) hit] = 1; }
            changed (false);
            dragKind = e.mods.isAltDown() ? Drag::gain : Drag::pitch;
            dragStart.clear();
            forSelected ([&] (int i) { dragStart.push_back ({ i, dragKind == Drag::gain ? model->edits.gain[(size_t) i].load() : model->edits.offset[(size_t) i].load() }); });
        }
        else
        {
            if (! e.mods.isShiftDown()) std::fill (selected.begin(), selected.end(), (char) 0);
            dragKind = Drag::box;
            boxSelecting = true;
            box = { e.getPosition(), e.getPosition() };
            changed (false);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! model) return;
        const auto plot = plotArea();
        const float dy = (float) e.getDistanceFromDragStartY(), dx = (float) e.getDistanceFromDragStartX();
        switch (dragKind)
        {
            case Drag::pitch:
            {
                // Same scale as the picture: the line follows the mouse. Shift = 10x finer.
                float semis = -dy / (float) plot.getHeight() * (pHi - pLo) * 12.0f;
                if (e.mods.isShiftDown()) semis *= 0.1f;
                for (auto& d : dragStart) model->edits.offset[(size_t) d.first].store (juce::jlimit (-96.0f, 96.0f, d.second + semis));
                changed (true);
                break;
            }
            case Drag::gain:
            {
                const float k = std::pow (10.0f, -dy * 0.25f / 20.0f); // 4 px per dB
                for (auto& d : dragStart) model->edits.gain[(size_t) d.first].store (juce::jlimit (0.0f, 8.0f, d.second * k));
                changed (true);
                break;
            }
            case Drag::box:
                box = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition()).getIntersection (plot);
                repaint();
                break;
            case Drag::pan:
            {
                const float dp = dy / (float) plot.getHeight() * (panStart[1] - panStart[0]);
                const float dt = -dx / (float) plot.getWidth() * (panStart[3] - panStart[2]);
                setView (panStart[0] + dp, panStart[1] + dp, panStart[2] + dt, panStart[3] + dt, true);
                break;
            }
            case Drag::handle:
                dragParam->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, xToTime (e.position.x, plot)));
                repaint();
                break;
            case Drag::melody:
            case Drag::erase:
            case Drag::partial:
                penStroke (e.position, plot);
                break;
            case Drag::none: break;
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragKind == Drag::box && model)
        {
            boxSelecting = false;
            if (box.getWidth() > 2 || box.getHeight() > 2) selectInBox (box.toFloat(), plotArea());
            changed (false);
        }
        if (dragKind == Drag::handle && dragParam != nullptr) dragParam->endChangeGesture();
        if (dragKind == Drag::partial && model && penSlot >= 0)
        {
            model->updateDrawnCentre (penSlot);
            std::fill (selected.begin(), selected.end(), (char) 0);
            selected[(size_t) (strand::kMaxTracks + penSlot)] = 1;
            drawChanged();
        }
        dragKind = Drag::none;
        dragParam = nullptr;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! model || ! leftDown || tool != Tool::select) return; // double clicks arrive from any button (see LESSONS)
        const auto plot = plotArea();
        if (! plot.contains (e.getPosition())) return;
        const int hit = trackAt (e.position, plot);
        if (hit >= 0)
        {
            if (! selected[(size_t) hit]) { std::fill (selected.begin(), selected.end(), (char) 0); selected[(size_t) hit] = 1; }
            toggleFlagOnSelection (strand::Edits::mute);
        }
        else
            resetZoom();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! model) return;
        const auto plot = plotArea();
        const float amount = w.deltaY * (w.isReversed ? -1.0f : 1.0f);
        if (e.mods.isCtrlDown() || e.mods.isCommandDown())
        {
            const float t = xToTime (e.position.x, plot), k = std::pow (0.75f, amount * 4.0f);
            setView (pLo, pHi, t - (t - tLo) * k, t + (tHi - t) * k, false);
        }
        else if (e.mods.isShiftDown())
        {
            const float d = amount * (pHi - pLo) * 0.5f;
            setView (pLo + d, pHi + d, tLo, tHi, true);
        }
        else
        {
            const float p = yToPitch (e.position.y, plot), k = std::pow (0.75f, amount * 4.0f);
            setView (p - (p - pLo) * k, p + (pHi - p) * k, tLo, tHi, false);
        }
    }

private:
    enum class Drag { none, pitch, gain, box, pan, handle, melody, erase, partial };

    // ---- geometry ------------------------------------------------------------------------------
    static constexpr int kGutter = 46, kRuler = 16;
    juce::Rectangle<int> plotArea() const { return getLocalBounds().reduced (1).withTrimmedLeft (kGutter).withTrimmedTop (kRuler); }
    juce::Rectangle<int> rulerArea() const { return getLocalBounds().reduced (1).withTrimmedLeft (kGutter).withHeight (kRuler); }
    float timeToX (float t, juce::Rectangle<int> plot) const { return (float) plot.getX() + (t - tLo) / (tHi - tLo) * (float) plot.getWidth(); }
    float xToTime (float x, juce::Rectangle<int> plot) const { return tLo + (x - (float) plot.getX()) / (float) plot.getWidth() * (tHi - tLo); }
    float pitchToY (float p, juce::Rectangle<int> plot) const { return (float) plot.getBottom() - (p - pLo) / (pHi - pLo) * (float) plot.getHeight(); }
    float yToPitch (float y, juce::Rectangle<int> plot) const { return pLo + ((float) plot.getBottom() - y) / (float) plot.getHeight() * (pHi - pLo); }

    void setView (float lo, float hi, float t0, float t1, bool keepSpan)
    {
        const float minP = std::log2 (25.0f), maxP = std::log2 (20000.0f);
        float span = juce::jlimit (0.2f, maxP - minP, hi - lo);
        if (! keepSpan) { const float mid = 0.5f * (lo + hi); lo = mid - span * 0.5f; }
        lo = juce::jlimit (minP, maxP - span, lo);
        float tspan = juce::jlimit (0.01f, 1.0f, t1 - t0);
        if (! keepSpan) { const float mid = 0.5f * (t0 + t1); t0 = mid - tspan * 0.5f; }
        t0 = juce::jlimit (0.0f, 1.0f - tspan, t0);
        pLo = lo; pHi = lo + span; tLo = t0; tHi = t0 + tspan;
        dirty = true;
        repaint();
    }

    void fitView()
    {
        tLo = 0.0f; tHi = 1.0f;
        float top = std::log2 (1000.0f);
        if (model)
            for (const auto& t : model->tracks) top = std::max (top, t.centre);
        pLo = std::max (std::log2 (40.0f), (model ? model->basePitch : std::log2 (110.0f)) - 0.6f);
        pHi = std::min (std::min (top + 0.2f, pLo + 6.0f), std::log2 (20000.0f));
        if (pHi - pLo < 2.0f) pHi = pLo + 2.0f;
    }

    // ---- what is drawn / heard -----------------------------------------------------------------
    strand::Tuning tuning (double dt) const
    {
        strand::Tuning t;
        t.snapOn = proc.value (strand::ids::snap) > 0.5f;
        t.snapAmt = proc.value (strand::ids::snapAmt) * 0.01f;
        t.mode = (int) proc.value (strand::ids::snapMode);
        t.edo = juce::jmax (1, (int) proc.value (strand::ids::edo));
        t.motion = proc.value (strand::ids::motion) * 0.01f;
        t.spread = proc.value (strand::ids::spread) * 0.01f;
        t.pivot = model ? model->basePitch : 0.0f;
        t.glideCoef = strand::glideCoefFor (proc.value (strand::ids::glide), dt);
        t.grid = (int) proc.value (strand::ids::scale);
        t.scl = sclView.data();
        t.sclCount = (int) sclView.size();
        t.sclPeriod = sclPeriodView;
        // Shown at the ROOT KEY: "harmonics of the key" = the root key's own harmonics.
        t.harmRoot = std::log2 (440.0f) + (proc.value (strand::ids::rootKey) - 69.0f) / 12.0f;
        return t;
    }
    bool melodySnap() const { return proc.value (strand::ids::snap) > 0.5f && (int) proc.value (strand::ids::snapWhat) == 1; }
    float paramFingerprint() const
    {
        float h = 0.0f, k = 1.0f;
        for (auto id : { strand::ids::snap, strand::ids::snapAmt, strand::ids::snapMode, strand::ids::edo, strand::ids::motion, strand::ids::spread, strand::ids::glide,
                         strand::ids::scale, strand::ids::snapWhat, strand::ids::tuneAmt, strand::ids::melody, strand::ids::rootKey })
        { h += proc.value (id) * k; k *= 1.618f; }
        return h + (float) drawGeneration * 0.001f;
    }

    /// The recorded voice's melody, frame by frame, exactly as the engine computes it (at the root key):
    /// curShift = how far the melody pens / Melody % move the recording, curMelPre = the melody after
    /// that (root of "harmonics of the voice"), curMelSnap = the extra move of "What snaps: The melody".
    void computeCurves()
    {
        const int n = model->numFrames;
        curShift.assign ((size_t) n, 0.0f); curMelPre.assign ((size_t) n, 0.0f); curMelSnap.assign ((size_t) n, 0.0f);
        const auto t = tuning (model->frameSeconds());
        const strand::MelodySettings ms { proc.value (strand::ids::tuneAmt) * 0.01f, proc.value (strand::ids::melody) * 0.01f };
        strand::Tuning tm = t;
        tm.mode = 1;
        strand::StepState st;
        const bool msnap = melSnapOn = melodySnap();
        voiceMoved = false;
        for (int f = 0; f < n; ++f)
        {
            const float want = strand::melodyTarget (*model, f, ms);
            curShift[(size_t) f] = want - model->f0At (f);
            curMelPre[(size_t) f] = strand::prePitch (want, 0.0f, t);
            if (msnap) curMelSnap[(size_t) f] = strand::tunedPitch (curMelPre[(size_t) f], curMelPre[(size_t) f], false, tm, st) - curMelPre[(size_t) f];
            voiceMoved = voiceMoved || std::abs (curShift[(size_t) f]) > 1.0e-4f || std::abs (curMelSnap[(size_t) f]) > 1.0e-4f;
        }
        curvesValid = true;
    }

    /// Final pitch of slot i at frame f (the engine's pipeline). `st` carries the snap memory.
    float finalPitch (int i, int f, const strand::Tuning& t, strand::StepState& st) const
    {
        const bool drawnSlot = strand::Model::isDrawnSlot (i);
        const size_t ff = (size_t) juce::jlimit (0, model->numFrames - 1, f);
        const float off = model->edits.offset[(size_t) i].load();
        const bool ex = (model->edits.flags[(size_t) i].load() & strand::Edits::noSnap) != 0;
        const float shift = drawnSlot ? 0.0f : curShift[ff];
        const float pre = strand::prePitch (model->pitchOf (i, f) + shift, off, t);
        if (! drawnSlot && melSnapOn) return ex ? pre : pre + curMelSnap[ff];
        strand::Tuning tt = t;
        if (tt.grid == strand::gridHarmVoice) tt.harmRoot = curMelPre[ff];
        return strand::tunedPitch (pre, strand::prePitch (model->centreOf (i) + shift, off, tt), ex, tt, st);
    }

    /// Shown (= heard, at the root key) pitch of a partial at one frame.
    float shownPitch (int i, int frame, const strand::Tuning& t) const
    {
        strand::StepState st;
        float p = 0.0f;
        const int s0 = model->startOf (i), last = juce::jlimit (s0, model->endOf (i), frame);
        // Mode 1 has memory (glide, hysteresis): replay the partial from its start.
        for (int f = (t.snapOn && t.mode == 1) ? s0 : last; f <= last; ++f)
            p = finalPitch (i, f, t, st);
        return p;
    }

    // ---- pens ------------------------------------------------------------------------------------
    void deleteDrawn (int d)
    {
        model->drawn[(size_t) d].clear();
        selected[(size_t) (strand::kMaxTracks + d)] = 0;
        const size_t i = (size_t) (strand::kMaxTracks + d);
        model->edits.offset[i].store (0.0f); model->edits.gain[i].store (1.0f); model->edits.flags[i].store (0);
    }
    void drawChanged() { ++drawGeneration; curvesValid = false; changed (true); }

    /// One step of a pen stroke: everything between the previous mouse point and this one is filled
    /// (straight line in pitch), so fast strokes leave no holes.
    void penStroke (juce::Point<float> pos, juce::Rectangle<int> plot)
    {
        const int last = model->numFrames - 1;
        const int f = juce::jlimit (0, last, (int) std::round (xToTime (pos.x, plot) * (float) last));
        const float p = juce::jlimit (std::log2 (20.0f), std::log2 (18000.0f), yToPitch (pos.y, plot));
        const int fa = penFrame < 0 ? f : penFrame;
        const float pa = penFrame < 0 ? p : penPitch;
        const int lo = std::min (fa, f), hi = std::max (fa, f);
        auto lerp = [&] (int g) { return fa == f ? p : pa + (p - pa) * (float) (g - fa) / (float) (f - fa); };
        if (dragKind == Drag::melody || dragKind == Drag::erase)
        {
            if (! model->tuneLine) return;
            for (int g = lo; g <= hi; ++g) model->tuneLine[(size_t) g].store (dragKind == Drag::erase ? 0.0f : lerp (g));
        }
        else if (dragKind == Drag::partial && penSlot >= 0)
        {
            auto& dp = model->drawn[(size_t) penSlot];
            for (int g = lo; g <= hi; ++g) dp.pitch[(size_t) g].store (lerp (g));
            // Pitch first, then make the new frames part of the partial (the engine reads start/end first).
            const int s0 = dp.start.load(), e0 = dp.end.load();
            const bool empty = s0 < 0 || e0 < s0;
            const int ns = empty ? lo : std::min (s0, lo), ne = empty ? hi : std::max (e0, hi);
            // Frames between an old end and a new start (or the reverse) get a straight line too.
            if (! empty)
            {
                for (int g = e0 + 1; g < lo; ++g) dp.pitch[(size_t) g].store (dp.pitch[(size_t) e0].load() + (pa - dp.pitch[(size_t) e0].load()) * (float) (g - e0) / (float) std::max (1, lo - e0));
                for (int g = hi + 1; g < s0; ++g) dp.pitch[(size_t) g].store (pa + (dp.pitch[(size_t) s0].load() - pa) * (float) (g - hi) / (float) std::max (1, s0 - hi));
            }
            if (empty) { dp.end.store (ne, std::memory_order_release); dp.start.store (ns, std::memory_order_release); }
            else { dp.start.store (ns, std::memory_order_release); dp.end.store (ne, std::memory_order_release); }
            model->updateDrawnCentre (penSlot);
        }
        penFrame = f; penPitch = p;
        drawChanged();
    }

    int trackAt (juce::Point<float> pos, juce::Rectangle<int> plot) const
    {
        const int frame = juce::jlimit (0, model->numFrames - 1, (int) std::round (xToTime (pos.x, plot) * (float) (model->numFrames - 1)));
        const auto t = tuning (model->frameSeconds());
        int best = -1;
        float bestD = 7.0f; // pixels
        auto consider = [&] (int i)
        {
            if (frame < model->startOf (i) || frame > model->endOf (i)) return;
            const float d = std::abs (pitchToY (shownPitch (i, frame, t), plot) - pos.y);
            if (d < bestD) { bestD = d; best = i; }
        };
        for (int q = model->frameOffsets[(size_t) frame]; q < model->frameOffsets[(size_t) frame + 1]; ++q)
            consider (model->frameTracks[(size_t) q]);
        for (int d = 0; d < strand::kMaxDrawn; ++d)
            if (model->drawn[(size_t) d].live()) consider (strand::kMaxTracks + d);
        return best;
    }

    void selectInBox (juce::Rectangle<float> r, juce::Rectangle<int> plot)
    {
        const float last = (float) (model->numFrames - 1);
        const int f0 = juce::jlimit (0, model->numFrames - 1, (int) (xToTime (r.getX(), plot) * last));
        const int f1 = juce::jlimit (0, model->numFrames - 1, (int) std::ceil (xToTime (r.getRight(), plot) * last));
        const int stride = juce::jmax (1, (f1 - f0) / 40);
        const auto t = tuning (model->frameSeconds());
        forAllSlots ([&] (int i)
        {
            const int s0 = model->startOf (i), e0 = model->endOf (i);
            if (e0 < f0 || s0 > f1) return;
            for (int f = std::max (f0, s0); f <= std::min (f1, e0); f += stride)
            {
                const float y = pitchToY (shownPitch (i, f, t), plot);
                if (y >= r.getY() && y <= r.getBottom()) { selected[(size_t) i] = 1; break; }
            }
        });
    }

    void renderCache (int w, int h)
    {
        namespace th = pvst::theme;
        cache = juce::Image (juce::Image::RGB, w, h, false);
        juce::Graphics g (cache);
        g.fillAll (th::bg);
        const juce::Rectangle<int> plot (0, 0, w, h);
        const float last = (float) (model->numFrames - 1);
        if (! curvesValid) computeCurves();

        // 1. spectrogram (faint)
        if (specImage.isValid())
        {
            const float sx0 = tLo * (float) specImage.getWidth(), sx1 = tHi * (float) specImage.getWidth();
            const float span = model->specHi - model->specLo;
            const float sy0 = (model->specHi - pHi) / span * (float) specImage.getHeight();
            const float sy1 = (model->specHi - pLo) / span * (float) specImage.getHeight();
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.setOpacity (1.0f);
            g.drawImageTransformed (specImage, juce::AffineTransform::translation (-sx0, -sy0)
                                                   .scaled ((float) w / std::max (1.0e-3f, sx1 - sx0), (float) h / std::max (1.0e-3f, sy1 - sy0)));
        }

        // 2. the scale grid
        const auto tun = tuning (model->frameSeconds());
        const float pxPerFrame = (float) w / std::max (1.0f, (tHi - tLo) * last);
        const int stride = juce::jmax (1, (int) std::round (2.5f / pxPerFrame));
        const int fLo = (int) (tLo * last) - stride, fHi = (int) std::ceil (tHi * last) + stride;
        auto frameX = [&] (int f) { return ((float) f / last - tLo) / (tHi - tLo) * (float) w; };
        const int grid = strand::effectiveGrid (tun);
        if (grid == strand::gridHarmVoice)
        {
            // The harmonics move with the melody: draw them as curves above the (moved) fundamental.
            for (int n = 1; n <= 32; ++n)
            {
                const float ln = std::log2 ((float) n);
                const bool pow2 = (n & (n - 1)) == 0;
                g.setColour (pow2 ? th::mix (0.22f) : th::mix (tun.snapOn ? 0.12f : 0.08f));
                juce::Path path;
                bool started = false;
                for (int f = std::max (0, fLo); f <= std::min ((int) last, fHi); f += stride)
                {
                    const float y = pitchToY (curMelPre[(size_t) f] + ln, plot);
                    if (! started) { path.startNewSubPath (frameX (f), y); started = true; }
                    else path.lineTo (frameX (f), y);
                }
                g.strokePath (path, juce::PathStrokeType (1.0f));
            }
        }
        else
        {
            const float s0 = std::floor (strand::gridPos (pLo, tun)) - 1.0f, s1 = std::ceil (strand::gridPos (pHi, tun)) + 1.0f;
            float prevY = 1.0e9f;
            for (float st = s0; st <= s1 && st - s0 < 4000.0f; st += 1.0f)
            {
                const float y = pitchToY (strand::stepPitch (st, tun), plot);
                const bool major = isMajorStep (st, tun);
                if (! major && std::abs (prevY - y) < 5.0f) { continue; } // too dense to be useful
                prevY = y;
                g.setColour (major ? th::mix (0.24f) : th::mix (tun.snapOn ? 0.13f : 0.085f));
                g.drawHorizontalLine ((int) std::round (y), 0.0f, (float) w);
            }
        }

        // 3. partials (detected + drawn)
        const auto t = tuning (model->frameSeconds() * stride);
        float peak = 1.0e-9f;
        for (const auto& tr : model->tracks) peak = std::max (peak, tr.peakAmp);
        auto bright = [peak] (float amp)
        {
            const float db = 20.0f * std::log10 (std::max (amp, 1.0e-9f) / peak);
            return std::pow (juce::jlimit (0.0f, 1.0f, (db + 62.0f) / 62.0f), 1.6f);
        };
        const bool globalMod = (t.snapOn && t.snapAmt > 0.0f) || std::abs (t.spread - 1.0f) > 1.0e-4f;

        for (int pass = 0; pass < 2; ++pass) // selected partials last = on top
            forAllSlots ([&] (int i)
            {
                if ((selected[(size_t) i] != 0) != (pass == 1)) return;
                const bool drawnSlot = strand::Model::isDrawnSlot (i);
                const int ts = model->startOf (i), te = model->endOf (i);
                if (te < fLo || ts > fHi) return;
                const float off = model->edits.offset[(size_t) i].load();
                const int fl = model->edits.flags[(size_t) i].load();
                const float gain = model->edits.gain[(size_t) i].load();
                const bool muted = (fl & strand::Edits::mute) != 0 || gain <= 0.0f;
                const bool ex = (fl & strand::Edits::noSnap) != 0;
                // A drawn partial is "where it sounds" by nature: always drawn in the modified colour.
                const bool modified = ! muted && (drawnSlot || (globalMod && ! (ex && std::abs (t.spread - 1.0f) < 1.0e-4f))
                                                  || (! drawnSlot && voiceMoved) || std::abs (off) > 1.0e-4f);
                const bool sel = selected[(size_t) i] != 0;
                strand::StepState st;

                float px = 0, pyO = 0, pyM = 0, pa = 0;
                bool have = false;
                // Mode 1 has memory, so always walk from the partial's start (cheap: a few numbers per frame).
                for (int f = ts; ; f += stride)
                {
                    const int ff = std::min (f, te);
                    const float raw = model->pitchOf (i, ff);
                    const float mod = finalPitch (i, ff, t, st);
                    if (ff >= fLo && ff <= fHi)
                    {
                        const float x = frameX (ff);
                        const float yO = pitchToY (raw, plot), yM = pitchToY (mod, plot);
                        const float a = model->ampOf (i, ff);
                        if (have)
                        {
                            const float b = drawnSlot ? 1.0f : bright (0.5f * (a + pa));
                            if (muted)
                            {
                                g.setColour (th::fg.withAlpha (sel ? 0.5f : 0.10f));
                                g.drawLine (px, pyO, x, yO, sel ? 1.6f : 1.0f);
                            }
                            else
                            {
                                // The recorded position: full white if nothing moved it, a ghost otherwise.
                                if (! drawnSlot)
                                {
                                    g.setColour (th::fg.withAlpha (modified ? 0.07f + 0.16f * b : 0.10f + 0.85f * b));
                                    g.drawLine (px, pyO, x, yO, (! modified && sel) ? 2.2f : 1.0f);
                                }
                                if (modified)
                                {
                                    const float gb = juce::jlimit (0.0f, 1.0f, b * std::sqrt (std::min (gain, 2.0f)));
                                    g.setColour ((sel ? th::fg : th::modified).withAlpha (sel ? 0.95f : 0.15f + 0.85f * gb));
                                    g.drawLine (px, pyM, x, yM, sel ? 2.2f : (drawnSlot ? 2.0f : 1.3f));
                                }
                                else if (sel)
                                {
                                    g.setColour (th::fg.withAlpha (0.95f));
                                    g.drawLine (px, pyO, x, yO, 2.2f);
                                }
                            }
                        }
                        px = x; pyO = yO; pyM = yM; pa = a; have = true;
                    }
                    if (ff >= te || ff > fHi) break;
                }
            });

        // 4. the melody: detected (dotted, only where it was clear), the drawn line, and where the
        //    fundamental goes now. Always shown with the MELODY PEN; otherwise only once it was changed.
        const bool showMelody = tool == Tool::melodyPen || voiceMoved;
        if (showMelody && ! model->f0.empty())
        {
            const bool penMode = tool == Tool::melodyPen;
            for (int f = std::max (0, fLo); f + stride <= std::min ((int) last, fHi); f += stride)
            {
                const int f2 = f + stride;
                const float x1 = frameX (f), x2 = frameX (f2);
                if (penMode && model->voiced[(size_t) f] && model->voiced[(size_t) f2] && ((f / stride) & 1) == 0)
                {
                    g.setColour (th::fg.withAlpha (0.8f));
                    g.drawLine (x1, pitchToY (model->f0[(size_t) f], plot), x2, pitchToY (model->f0[(size_t) f2], plot), 1.6f);
                }
                const float d1 = model->tuneAt (f), d2 = model->tuneAt (f2);
                if (d1 > 0.0f && d2 > 0.0f)
                {
                    g.setColour (th::modified.withAlpha (penMode ? 0.55f : 0.3f));
                    g.drawLine (x1, pitchToY (d1, plot), x2, pitchToY (d2, plot), penMode ? 5.0f : 3.0f);
                }
                if (voiceMoved && (model->voiced[(size_t) f] || d1 > 0.0f)) // where the melody is real (or drawn)
                {
                    g.setColour (th::modified.withAlpha (penMode ? 1.0f : 0.6f));
                    g.drawLine (x1, pitchToY (curMelPre[(size_t) f] + curMelSnap[(size_t) f], plot), x2, pitchToY (curMelPre[(size_t) f2] + curMelSnap[(size_t) f2], plot), penMode ? 2.0f : 1.2f);
                }
            }
        }
        dirty = false;
    }

    /// Octave lines (or period lines of a Scala scale, or the 1st/2nd/4th/8th... harmonic) are drawn brighter.
    static bool isMajorStep (float step, const strand::Tuning& t)
    {
        const int k = (int) std::lround (step);
        switch (strand::effectiveGrid (t))
        {
            case strand::gridScala: return ((k % t.sclCount) + t.sclCount) % t.sclCount == 0;
            case strand::gridHarmKey: return k >= 1 && (k & (k - 1)) == 0;
            default: return ((k % t.edo) + t.edo) % t.edo == 0;
        }
    }

    static juce::String noteText (float pitch)
    {
        const float semis = (pitch - strand::kGridAnchor) * 12.0f + 60.0f;
        const int note = (int) std::round (semis);
        const int cents = (int) std::round ((semis - (float) note) * 100.0f);
        // FL Studio's naming: MIDI note 60 is "C5".
        return juce::MidiMessage::getMidiNoteName (juce::jlimit (0, 127, note), true, true, 5) + (cents >= 0 ? " +" : " ") + juce::String (cents) + "c";
    }

    void paintAxis (juce::Graphics& g, juce::Rectangle<int> plot)
    {
        namespace th = pvst::theme;
        const auto t = tuning (0.01);
        const int grid = strand::effectiveGrid (t);
        g.setFont (th::mono (10.5f));
        if (grid == strand::gridHarmVoice)
        {
            g.setColour (th::dim());
            g.drawFittedText ("harmonics follow the melody", 2, plot.getY() + 4, kGutter - 4, 40, juce::Justification::centredTop, 3, 0.7f);
            return;
        }
        const float s0 = std::floor (strand::gridPos (pLo, t)), s1 = std::ceil (strand::gridPos (pHi, t));
        float prevY = 1.0e9f;
        for (float st = s0; st <= s1 && st - s0 < 4000.0f; st += 1.0f)
        {
            const int k = (int) std::lround (st);
            const bool major = isMajorStep (st, t);
            const float y = pitchToY (strand::stepPitch (st, t), plot);
            if (y < (float) plot.getY() + 4.0f || y > (float) plot.getBottom() - 4.0f) continue;
            if (std::abs (prevY - y) < (major ? 9.0f : 11.0f)) continue;
            prevY = y;
            juce::String label;
            if (grid == strand::gridHarmKey) label = k >= 1 ? juce::String (k) + "x" : "1/" + juce::String (2 - k);
            else if (grid == strand::gridScala)
            {
                const int n = t.sclCount, inP = ((k % n) + n) % n;
                label = inP == 0 ? "C" + juce::String (5 + (k - inP) / n) : juce::String (inP);
            }
            else if (t.edo == 12) label = juce::MidiMessage::getMidiNoteName (juce::jlimit (0, 127, 60 + k), true, true, 5);
            else
            {
                const int inOct = ((k % t.edo) + t.edo) % t.edo;
                label = inOct == 0 ? "C" + juce::String (5 + (k - inOct) / t.edo) : juce::String (inOct);
            }
            g.setColour (major ? th::text() : th::dim());
            g.drawText (label, 2, (int) y - 7, kGutter - 6, 14, juce::Justification::centredRight);
        }
    }


    void showMenu()
    {
        juce::PopupMenu m;
        const bool any = numSelected() > 0;
        m.addItem (1, "Mute / unmute selected", any);
        m.addItem (2, "Solo selected (mute all others)", any);
        m.addItem (3, "Unmute everything");
        m.addSeparator();
        m.addItem (4, "Keep selected out of the snap (toggle)", any);
        m.addItem (5, "Reset selected (position, level, mute; drawn partials are deleted)", any);
        m.addSeparator();
        m.addItem (6, "Select everything");
        m.addItem (7, "Reset ALL hand edits");
        m.addItem (8, "Reset zoom");
        juce::Component::SafePointer<PartialView> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe] (int r)
        {
            if (safe == nullptr) return;
            switch (r)
            {
                case 1: safe->toggleFlagOnSelection (strand::Edits::mute); break;
                case 2: safe->soloSelection(); break;
                case 3: safe->unmuteAll(); break;
                case 4: safe->toggleFlagOnSelection (strand::Edits::noSnap); break;
                case 5: safe->resetSelection(); break;
                case 6: safe->selectAll(); break;
                case 7: safe->resetAllEdits(); break;
                case 8: safe->resetZoom(); break;
                default: break;
            }
        });
    }

    /// Every partial that exists: detected ones, then the drawn ones (by slot number).
    template <typename Fn> void forAllSlots (Fn&& fn) const
    {
        if (! model) return;
        for (int i = 0; i < (int) model->tracks.size(); ++i) fn (i);
        for (int d = 0; d < strand::kMaxDrawn; ++d)
            if (model->drawn[(size_t) d].live()) fn (strand::kMaxTracks + d);
    }
    template <typename Fn> void forSelected (Fn&& fn) const
    {
        forAllSlots ([&] (int i) { if (selected[(size_t) i]) fn (i); });
    }

    void changed (bool editsChanged)
    {
        if (editsChanged) curvesValid = false;
        dirty = true;
        repaint();
        if (onSelectionChanged) onSelectionChanged();
    }

    void timerCallback() override
    {
        if (proc.modelGeneration() != seenGeneration)
        {
            seenGeneration = proc.modelGeneration();
            model = proc.getModel();
            std::fill (selected.begin(), selected.end(), (char) 0);
            specImage = {};
            if (model && model->specW > 0)
            {
                // Row 0 of the image = highest pitch. Brightness only (two-colour look).
                specImage = juce::Image (juce::Image::RGB, model->specW, model->specH, false);
                juce::Image::BitmapData bd (specImage, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < model->specH; ++y)
                    for (int x = 0; x < model->specW; ++x)
                    {
                        const float v = (float) model->spec[(size_t) ((model->specH - 1 - y) * model->specW + x)] / 255.0f;
                        bd.setPixelColour (x, y, pvst::theme::mix (0.24f * v * v));
                    }
            }
            fitView();
            curvesValid = false;
            changed (false);
        }
        // The Scala scale (copied, so painting never reads half a change).
        {
            std::vector<float> notes;
            float period = 1.0f;
            proc.scalaNotes (notes, period);
            if (notes != sclView || ! juce::exactlyEqual (period, sclPeriodView)) { sclView = notes; sclPeriodView = period; curvesValid = false; dirty = true; repaint(); }
        }
        const float fp = paramFingerprint();
        if (! juce::exactlyEqual (fp, seenParams)) { seenParams = fp; curvesValid = false; dirty = true; repaint(); }
        const float ph = proc.engine.uiPlayhead.load();
        const float region = proc.value (strand::ids::start) + 1000.0f * proc.value (strand::ids::end);
        const float prog = proc.analysisProgress();
        if (! juce::exactlyEqual (ph, seenPlayhead) || ! juce::exactlyEqual (region, seenRegion) || ! juce::exactlyEqual (prog, seenProgress))
        {
            seenPlayhead = ph; seenRegion = region; seenProgress = prog;
            repaint();
        }
    }

    StrandProcessor& proc;
    std::shared_ptr<const strand::Model> model;
    int seenGeneration = -1;
    float seenParams = -1.0f, seenPlayhead = -2.0f, seenRegion = -1.0f, seenProgress = -2.0f;

    float pLo = std::log2 (60.0f), pHi = std::log2 (6000.0f), tLo = 0.0f, tHi = 1.0f;
    juce::Image cache, specImage;
    bool dirty = true;

    std::vector<char> selected;
    Drag dragKind = Drag::none;
    bool leftDown = false, boxSelecting = false;
    juce::Rectangle<int> box;
    std::vector<std::pair<int, float>> dragStart;
    Tool tool = Tool::select;
    int penFrame = -1, penSlot = -1;
    float penPitch = 0.0f;
    int drawGeneration = 0;
    std::vector<float> curShift, curMelPre, curMelSnap; // see computeCurves()
    bool curvesValid = false, voiceMoved = false, melSnapOn = false;
    std::vector<float> sclView;
    float sclPeriodView = 1.0f;
    std::array<float, 4> panStart {};
    juce::RangedAudioParameter* dragParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartialView)
};
