#pragma once
// Strand — the main picture: time left to right, pitch bottom to top (log scale, like a piano
// roll). Faint background = plain spectrogram of the recording. Lines = the detected partials.
//   white  : a partial where it was recorded
//   orange : where it sounds NOW (after snap / spread / hand moves); the white ghost stays visible
// Horizontal lines are the notes of the current scale, so snapping is visible as lines landing on
// the grid.
//
// Mouse: click = select, Shift+click = add, drag a partial up/down = retune it, Alt+drag = louder /
// quieter, drag on empty space = box select, double-click a partial = mute, right-click = menu.
// Wheel = zoom pitch, Ctrl+wheel = zoom time, Shift+wheel = scroll pitch, middle-drag = move.
// The strip on top holds the START / END handles.
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "ui/Theme.h"

class PartialView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit PartialView (StrandProcessor& p) : proc (p)
    {
        selected.assign (strand::kMaxTracks, 0);
        setOpaque (true);
        startTimerHz (30);
    }

    std::function<void()> onSelectionChanged;

    // ---- selection actions (also used by the editor's buttons) -------------------------------------
    int numSelected() const { int n = 0; for (char c : selected) n += c; return n; }
    void selectAll() { if (model) for (int i = 0; i < (int) model->tracks.size(); ++i) selected[(size_t) i] = 1; changed (false); }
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
    void resetSelection()
    {
        if (! model) return;
        forSelected ([&] (int i)
        {
            model->edits.offset[(size_t) i].store (0.0f);
            model->edits.gain[(size_t) i].store (1.0f);
            model->edits.flags[(size_t) i].store (0);
        });
        changed (true);
    }
    void resetAllEdits() { if (model) { model->edits.clear(); changed (true); } }
    /// Mute everything that is NOT selected (and un-mute the selection): "let me hear just these".
    void soloSelection()
    {
        if (! model || numSelected() == 0) return;
        for (int i = 0; i < (int) model->tracks.size(); ++i)
        {
            const int f = model->edits.flags[(size_t) i].load();
            model->edits.flags[(size_t) i].store (selected[(size_t) i] ? (f & ~strand::Edits::mute) : (f | strand::Edits::mute));
        }
        changed (true);
    }
    void unmuteAll()
    {
        if (! model) return;
        for (int i = 0; i < (int) model->tracks.size(); ++i)
            model->edits.flags[(size_t) i].store (model->edits.flags[(size_t) i].load() & ~strand::Edits::mute);
        changed (true);
    }
    void resetZoom() { fitView(); dirty = true; repaint(); }

    /// One line about the selection for the editor's info bar.
    juce::String selectionText() const
    {
        if (! model) return {};
        const int n = numSelected();
        if (n == 0) return "Click a line to select a partial. Drag it up or down to retune it. Drag on empty space to select several.";
        if (n > 1) return juce::String (n) + " partials selected";
        for (int i = 0; i < (int) model->tracks.size(); ++i)
            if (selected[(size_t) i])
            {
                const auto& t = model->tracks[(size_t) i];
                const float off = model->edits.offset[(size_t) i].load();
                const float g = model->edits.gain[(size_t) i].load();
                const int f = model->edits.flags[(size_t) i].load();
                juce::String s = "Partial " + juce::String (i + 1) + pvst::theme::dot() + juce::String (std::exp2 (t.centre), 1) + " Hz (" + noteText (t.centre) + ")";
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
        dragKind = Drag::none;
        dragParam = nullptr;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! model || ! leftDown) return; // double clicks arrive from any button (see LESSONS)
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
    enum class Drag { none, pitch, gain, box, pan, handle };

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
        return t;
    }
    float paramFingerprint() const
    {
        float h = 0.0f, k = 1.0f;
        for (auto id : { strand::ids::snap, strand::ids::snapAmt, strand::ids::snapMode, strand::ids::edo, strand::ids::motion, strand::ids::spread, strand::ids::glide })
        { h += proc.value (id) * k; k *= 1.618f; }
        return h;
    }

    /// Shown (= heard, at the root key) pitch of a partial at one frame.
    float shownPitch (int i, int frame, const strand::Tuning& t) const
    {
        const auto& tr = model->tracks[(size_t) i];
        const float off = model->edits.offset[(size_t) i].load();
        const bool ex = (model->edits.flags[(size_t) i].load() & strand::Edits::noSnap) != 0;
        const float cpre = strand::prePitch (tr.centre, off, t);
        strand::StepState st;
        float p = 0.0f;
        const int last = juce::jlimit (tr.start, tr.end(), frame);
        // Mode 1 has memory (glide, hysteresis): replay the partial from its start.
        for (int f = (t.snapOn && t.mode == 1) ? tr.start : last; f <= last; ++f)
            p = strand::tunedPitch (strand::prePitch (tr.pitchAt (f), off, t), cpre, ex, t, st);
        return p;
    }

    int trackAt (juce::Point<float> pos, juce::Rectangle<int> plot) const
    {
        const int frame = juce::jlimit (0, model->numFrames - 1, (int) std::round (xToTime (pos.x, plot) * (float) (model->numFrames - 1)));
        const auto t = tuning (model->frameSeconds());
        int best = -1;
        float bestD = 7.0f; // pixels
        for (int q = model->frameOffsets[(size_t) frame]; q < model->frameOffsets[(size_t) frame + 1]; ++q)
        {
            const int i = model->frameTracks[(size_t) q];
            const auto& tr = model->tracks[(size_t) i];
            if (frame < tr.start || frame > tr.end()) continue;
            const float d = std::abs (pitchToY (shownPitch (i, frame, t), plot) - pos.y);
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }

    void selectInBox (juce::Rectangle<float> r, juce::Rectangle<int> plot)
    {
        const float last = (float) (model->numFrames - 1);
        const int f0 = juce::jlimit (0, model->numFrames - 1, (int) (xToTime (r.getX(), plot) * last));
        const int f1 = juce::jlimit (0, model->numFrames - 1, (int) std::ceil (xToTime (r.getRight(), plot) * last));
        const int stride = juce::jmax (1, (f1 - f0) / 40);
        const auto t = tuning (model->frameSeconds());
        for (int i = 0; i < (int) model->tracks.size(); ++i)
        {
            const auto& tr = model->tracks[(size_t) i];
            if (tr.end() < f0 || tr.start > f1) continue;
            for (int f = std::max (f0, tr.start); f <= std::min (f1, tr.end()); f += stride)
            {
                const float y = pitchToY (shownPitch (i, f, t), plot);
                if (y >= r.getY() && y <= r.getBottom()) { selected[(size_t) i] = 1; break; }
            }
        }
    }

    void renderCache (int w, int h)
    {
        namespace th = pvst::theme;
        cache = juce::Image (juce::Image::RGB, w, h, false);
        juce::Graphics g (cache);
        g.fillAll (th::bg);
        const juce::Rectangle<int> plot (0, 0, w, h);
        const float last = (float) (model->numFrames - 1);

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
        const float stepPx = (float) h / ((pHi - pLo) * (float) tun.edo);
        const int s0 = (int) std::floor ((pLo - strand::kGridAnchor) * (float) tun.edo), s1 = (int) std::ceil ((pHi - strand::kGridAnchor) * (float) tun.edo);
        for (int s = s0; s <= s1; ++s)
        {
            const bool octave = ((s % tun.edo) + tun.edo) % tun.edo == 0;
            if (! octave && stepPx < 5.0f) continue;
            const float y = pitchToY (strand::kGridAnchor + (float) s / (float) tun.edo, plot);
            g.setColour (octave ? th::mix (0.24f) : th::mix (tun.snapOn ? 0.13f : 0.085f));
            g.drawHorizontalLine ((int) std::round (y), 0.0f, (float) w);
        }

        // 3. partials
        const float pxPerFrame = (float) w / std::max (1.0f, (tHi - tLo) * last);
        const int stride = juce::jmax (1, (int) std::round (2.5f / pxPerFrame));
        const auto t = tuning (model->frameSeconds() * stride);
        const int fLo = (int) (tLo * last) - stride, fHi = (int) std::ceil (tHi * last) + stride;
        float peak = 1.0e-9f;
        for (const auto& tr : model->tracks) peak = std::max (peak, tr.peakAmp);
        auto bright = [peak] (float amp)
        {
            const float db = 20.0f * std::log10 (std::max (amp, 1.0e-9f) / peak);
            return std::pow (juce::jlimit (0.0f, 1.0f, (db + 62.0f) / 62.0f), 1.6f);
        };
        const bool globalMod = (t.snapOn && t.snapAmt > 0.0f) || std::abs (t.spread - 1.0f) > 1.0e-4f;

        for (int pass = 0; pass < 2; ++pass) // selected partials last = on top
            for (int i = 0; i < (int) model->tracks.size(); ++i)
            {
                if ((selected[(size_t) i] != 0) != (pass == 1)) continue;
                const auto& tr = model->tracks[(size_t) i];
                if (tr.end() < fLo || tr.start > fHi) continue;
                const float off = model->edits.offset[(size_t) i].load();
                const int fl = model->edits.flags[(size_t) i].load();
                const float gain = model->edits.gain[(size_t) i].load();
                const bool muted = (fl & strand::Edits::mute) != 0 || gain <= 0.0f;
                const bool ex = (fl & strand::Edits::noSnap) != 0;
                const bool modified = ! muted && ((globalMod && ! (ex && std::abs (t.spread - 1.0f) < 1.0e-4f)) || std::abs (off) > 1.0e-4f);
                const bool sel = selected[(size_t) i] != 0;
                const float cpre = strand::prePitch (tr.centre, off, t);
                strand::StepState st;

                float px = 0, pyO = 0, pyM = 0, pa = 0;
                bool have = false;
                // Mode 1 has memory, so always walk from the partial's start (cheap: a few numbers per frame).
                for (int f = tr.start; ; f += stride)
                {
                    const int ff = std::min (f, tr.end());
                    const float raw = tr.pitchAt (ff);
                    const float mod = strand::tunedPitch (strand::prePitch (raw, off, t), cpre, ex, t, st);
                    if (ff >= fLo && ff <= fHi)
                    {
                        const float x = ((float) ff / last - tLo) / (tHi - tLo) * (float) w;
                        const float yO = pitchToY (raw, plot), yM = pitchToY (mod, plot);
                        const float a = tr.ampAt (ff);
                        if (have)
                        {
                            const float b = bright (0.5f * (a + pa));
                            if (muted)
                            {
                                g.setColour (th::fg.withAlpha (sel ? 0.5f : 0.10f));
                                g.drawLine (px, pyO, x, yO, sel ? 1.6f : 1.0f);
                            }
                            else
                            {
                                // The recorded position: full white if nothing moved it, a ghost otherwise.
                                g.setColour (th::fg.withAlpha (modified ? 0.07f + 0.16f * b : 0.10f + 0.85f * b));
                                g.drawLine (px, pyO, x, yO, (! modified && sel) ? 2.2f : 1.0f);
                                if (modified)
                                {
                                    const float gb = juce::jlimit (0.0f, 1.0f, b * std::sqrt (std::min (gain, 2.0f)));
                                    g.setColour ((sel ? th::fg : th::modified).withAlpha (sel ? 0.95f : 0.15f + 0.85f * gb));
                                    g.drawLine (px, pyM, x, yM, sel ? 2.2f : 1.3f);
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
                    if (ff >= tr.end() || ff > fHi) break;
                }
            }
        dirty = false;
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
        const int edo = juce::jmax (1, (int) proc.value (strand::ids::edo));
        const float stepPx = (float) plot.getHeight() / ((pHi - pLo) * (float) edo);
        const int s0 = (int) std::floor ((pLo - strand::kGridAnchor) * (float) edo), s1 = (int) std::ceil ((pHi - strand::kGridAnchor) * (float) edo);
        g.setFont (th::mono (10.5f));
        for (int s = s0; s <= s1; ++s)
        {
            const int inOct = ((s % edo) + edo) % edo;
            const int oct = (s - inOct) / edo;
            const bool octave = inOct == 0;
            if (! octave && stepPx < 11.0f) continue;
            const float y = pitchToY (strand::kGridAnchor + (float) s / (float) edo, plot);
            if (y < (float) plot.getY() + 4.0f || y > (float) plot.getBottom() - 4.0f) continue;
            juce::String label;
            if (edo == 12) label = juce::MidiMessage::getMidiNoteName (juce::jlimit (0, 127, 60 + s), true, true, 5);
            else label = octave ? "C" + juce::String (5 + oct) : juce::String (inOct);
            g.setColour (octave ? th::text() : th::dim());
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
        m.addItem (5, "Reset selected (position, level, mute)", any);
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

    template <typename Fn> void forSelected (Fn&& fn) const
    {
        if (! model) return;
        for (int i = 0; i < (int) model->tracks.size(); ++i)
            if (selected[(size_t) i]) fn (i);
    }

    void changed (bool editsChanged)
    {
        juce::ignoreUnused (editsChanged);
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
            changed (false);
        }
        const float fp = paramFingerprint();
        if (! juce::exactlyEqual (fp, seenParams)) { seenParams = fp; dirty = true; repaint(); }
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
    std::array<float, 4> panStart {};
    juce::RangedAudioParameter* dragParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartialView)
};
