#pragma once
// KeyStrip — the piano keyboard along the bottom of Seed's window (v0.8, user backlog 2026-10-17:
// "keys show the tuned scale degrees and light up on press / fade on release", like Sane's mockup).
//
// Seed's keys do NOT play 12-tone pitches: key (base key + d) plays playable note d of the scale,
// wrapping every N keys into the next period (SeedEngine::keyTarget, KeysScale). So the strip writes
// on every piano key WHICH scale note it plays: the degree number as the Scale table shows it
// (0 = unison, "c1".."c8" = custom notes) and its cents above the unison. A bright bar on a key's
// left edge marks where a new period starts (that key plays the unison again, one period up), so a
// 7-note scale shows a bar every 7 keys, not every 12.
//
// Light: a held key is lit fully; released keys fade out (~0.5 s). Keys shorter than one refresh
// still flash, because the processor counts note-ons per key (uiKeyHits).
// Mouse: click / drag = play (higher on the key = softer), wheel = shift by an octave,
// double-click on the label area = back to the default range.
#include "PluginProcessor.h"
#include "ui/Theme.h"

class KeyStrip : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    static constexpr int kKeys = 61; // 5 octaves + 1, starts on a C
    static constexpr int kMaxFirst = 60; // highest first key (a C) that keeps the last key <= 127
    static constexpr float kBlackFrac = 0.52f; // black keys cover the top half; labels of white keys sit below

    explicit KeyStrip (SeedProcessor& p) : proc (p)
    {
        light.fill (0.0f);
        for (int key = 0; key < 128; ++key) hitsSeen[(size_t) key] = proc.uiKeyHits[(size_t) key].load(); // no flash on open
        startTimerHz (30);
    }
    ~KeyStrip() override { release(); }

    /// The notes the keyboard plays, in key order (same as FinalScale::playable) + the period.
    /// Called by the editor's timer; repaints only when something changed.
    void setScale (const xen::FinalScale& fin, int baseKeyNow)
    {
        std::vector<Entry> next;
        if (fin.valid)
            for (int i = 0; i < fin.count; ++i)
            {
                const auto& n = fin.notes[(size_t) i];
                if (! n.enabled || n.kind == xen::ScaleNote::Period) continue;
                next.push_back ({ n.custom ? "c" + juce::String (-n.degree) : juce::String (n.degree), n.cents });
            }
        const bool changed = baseKeyNow != baseKey || std::abs (fin.period - period) > 1e-6 || next.size() != notes.size()
                          || ! std::equal (next.begin(), next.end(), notes.begin(),
                                           [] (const Entry& a, const Entry& b) { return a.label == b.label && std::abs (a.cents - b.cents) < 0.05; });
        if (! changed) return;
        notes = std::move (next);
        period = fin.period;
        baseKey = baseKeyNow;
        if (! userScrolled) firstKey = defaultFirstKey();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        namespace th = pvst::theme;
        const float H = (float) getHeight(), blackH = H * kBlackFrac;
        const float ww = whiteWidth();
        // White keys first, then the black ones on top.
        for (int pass = 0; pass < 2; ++pass)
            for (int k = 0; k < kKeys; ++k)
            {
                const int key = firstKey + k;
                if (isBlack (key) != (pass == 1)) continue;
                const auto r = keyRect (k, ww, H, blackH);
                const float l = light[(size_t) k];
                const auto base = isBlack (key) ? th::mix (0.10f) : th::mix (0.20f);
                g.setColour (base.interpolatedWith (th::fg, 0.85f * l));
                g.fillRect (r);
                g.setColour (th::bg);
                g.drawRect (r, 1.0f);

                const auto info = describe (key);
                if (! info.valid) continue;
                const auto ink = l > 0.45f ? th::bg : (isBlack (key) ? th::mix (0.75f) : th::text());
                if (info.periodStart) // a new period starts on this key
                {
                    g.setColour (l > 0.45f ? th::bg : th::fg);
                    g.fillRect (r.withWidth (3.0f).reduced (0.0f, 1.0f));
                }
                g.setColour (ink);
                if (isBlack (key))
                {
                    g.setFont (th::mono (10.0f));
                    g.drawText (info.label, r.reduced (1.0f, 3.0f).removeFromBottom (12.0f), juce::Justification::centred, false);
                }
                else
                {
                    // Below the black keys: degree (big), cents (small) under it.
                    auto t = r.withTrimmedTop (blackH).reduced (1.0f, 2.0f);
                    g.setFont (th::mono (12.0f));
                    g.drawText (info.label, t.removeFromTop (t.getHeight() * 0.55f), juce::Justification::centred, false);
                    g.setFont (th::mono (9.0f));
                    g.setColour (ink.withMultipliedAlpha (0.65f));
                    g.drawText (juce::String (juce::roundToInt (info.cents)), t, juce::Justification::centredTop, false);
                }
                if (key % 12 == 0) // octave names in the C key's free top-left corner, so the user finds FL's keys
                {
                    g.setColour (l > 0.45f ? th::bg : th::dim());
                    g.setFont (th::sans (9.5f));
                    g.drawText ("C" + juce::String (key / 12 - 1), r.withHeight (14.0f).withTrimmedLeft (5.0f).withTrimmedTop (4.0f),
                                juce::Justification::topLeft, false);
                }
                if (key == baseKey)
                {
                    g.setColour (pvst::theme::modified);
                    g.fillRect (r.withTop (r.getY() + 1.0f).withHeight (3.0f).reduced (1.0f, 0.0f));
                }
            }
    }

    void mouseDown (const juce::MouseEvent& e) override { play (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (keyAt (e.position) != down) play (e); }
    void mouseUp (const juce::MouseEvent&) override { release(); }
    void mouseMove (const juce::MouseEvent& e) override { updateTooltip (keyAt (e.position)); }
    void mouseDoubleClick (const juce::MouseEvent&) override { userScrolled = false; firstKey = defaultFirstKey(); repaint(); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
        if (std::abs (d) < 1e-4f) return;
        firstKey = juce::jlimit (0, kMaxFirst, firstKey + (d > 0 ? -12 : 12)); // stays a C
        userScrolled = true;
        light.fill (0.0f);
        updateTooltip (keyAt (e.position));
        repaint();
    }

    // ---- for tests -------------------------------------------------------------------------------
    struct KeyInfo { bool valid = false; juce::String label; double cents = 0.0; int period = 0; bool periodStart = false; };
    /// Which scale note a MIDI key plays (same arithmetic as SeedEngine::keyTarget, Scale mode).
    KeyInfo describe (int key) const
    {
        KeyInfo k;
        const int N = (int) notes.size();
        if (N == 0) return k;
        const int d = key - baseKey;
        const int o = d >= 0 ? d / N : -((-d + N - 1) / N);
        const int i = d - o * N;
        k.valid = true;
        k.label = notes[(size_t) i].label;
        k.cents = notes[(size_t) i].cents;
        k.period = o;
        k.periodStart = i == 0;
        return k;
    }
    int firstVisibleKey() const { return firstKey; }

private:
    struct Entry { juce::String label; double cents = 0.0; };

    static bool isBlack (int key) { const int n = ((key % 12) + 12) % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
    static int whiteIndex (int keyFromC) // white keys before this key, counting from a C
    {
        static constexpr int before[12] = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
        return keyFromC / 12 * 7 + before[keyFromC % 12];
    }
    float whiteWidth() const { return (float) getWidth() / (float) (whiteIndex (kKeys - 1) + 1); } // 36 white keys
    juce::Rectangle<float> keyRect (int k, float ww, float H, float blackH) const
    {
        const float x = (float) whiteIndex (k) * ww;
        if (! isBlack (firstKey + k)) return { x, 0.0f, ww, H };
        const float bw = ww * 0.62f;
        return { x - bw * 0.5f, 0.0f, bw, blackH };
    }
    int keyAt (juce::Point<float> p) const
    {
        const float H = (float) getHeight(), blackH = H * kBlackFrac, ww = whiteWidth();
        for (int k = 0; k < kKeys; ++k) // black keys lie on top
            if (isBlack (firstKey + k) && keyRect (k, ww, H, blackH).contains (p)) return k;
        for (int k = 0; k < kKeys; ++k)
            if (! isBlack (firstKey + k) && keyRect (k, ww, H, blackH).contains (p)) return k;
        return -1;
    }
    int defaultFirstKey() const { return juce::jlimit (0, kMaxFirst, (baseKey / 12) * 12 - 24); } // base key's octave = the 3rd

    void updateTooltip (int k)
    {
        if (k < 0) { setTooltip ({}); return; }
        const int key = firstKey + k;
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        juce::String t = juce::String (names[key % 12]) + juce::String (key / 12 - 1) + " (key " + juce::String (key) + ")";
        const auto info = describe (key);
        if (! info.valid) t << ": no scale yet";
        else
        {
            t << " plays scale note " << info.label << ", " << juce::String (info.cents, 1) << " c above the unison";
            if (info.period != 0) t << ", " << (info.period > 0 ? "+" : "") << info.period << (std::abs (info.period) == 1 ? " period" : " periods");
            if (key == baseKey) t << ". This is the Base key.";
        }
        setTooltip (t);
    }

    void play (const juce::MouseEvent& e)
    {
        release();
        const int k = keyAt (e.position);
        if (k < 0) return;
        down = k;
        downKey = firstKey + k;
        const float vel = juce::jlimit (0.15f, 1.0f, 0.25f + 0.75f * e.position.y / (float) getHeight());
        proc.uiKeys.noteOn (1, downKey, vel);
    }
    void release()
    {
        if (downKey >= 0) proc.uiKeys.noteOff (1, downKey, 0.0f);
        down = -1; downKey = -1;
    }

    void timerCallback() override
    {
        bool changed = false;
        for (int k = 0; k < kKeys; ++k)
        {
            const int key = firstKey + k;
            if (key < 0 || key > 127) continue;
            const uint32_t hits = proc.uiKeyHits[(size_t) key].load (std::memory_order_relaxed);
            const bool struck = hits != hitsSeen[(size_t) key];
            hitsSeen[(size_t) key] = hits;
            float& l = light[(size_t) k];
            const float nl = (proc.uiKeyDown (key) || struck) ? 1.0f : (l < 0.01f ? 0.0f : l * 0.86f); // fade ~0.5 s
            if (std::abs (nl - l) > 0.002f || (nl <= 0.0f && l > 0.0f)) { l = nl; changed = true; }
        }
        if (changed) repaint();
    }

    SeedProcessor& proc;
    std::vector<Entry> notes;
    double period = 1200.0;
    int baseKey = 60, firstKey = 36;
    bool userScrolled = false;
    std::array<float, kKeys> light {};
    std::array<uint32_t, 128> hitsSeen {};
    int down = -1, downKey = -1;
};
