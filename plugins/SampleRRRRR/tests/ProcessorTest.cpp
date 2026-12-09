// Headless checks of the real SampleRRRRRProcessor (runs in CI on Windows and in-session on Linux).
//   1. Pass-through is bit-identical: whatever goes in comes out unchanged (incl. loud peaks above 0 dBFS,
//      DC and silence), because SampleRRRRR usually sits on the master and must never colour the mix.
//   2. Non-finite samples from upstream (NaN / Inf) come out as silence and are recorded as silence.
//   3. The recording holds exactly what passed through (spot check), and the version label exists.
#include "../Source/PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (! (cond)) { std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double sr = 48000.0;
    const int block = 480;

    SampleRRRRRProcessor proc;
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);

    juce::AudioBuffer<float> buf (2, block), ref (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (7);

    // 1. Pass-through: noise up to +6 dBFS, a DC offset and a stretch of silence.
    bool identical = true;
    for (int b = 0; b < 200; ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
            {
                float v = (rng.nextFloat() * 2.0f - 1.0f) * 2.0f;  // peaks up to 2.0 = +6 dBFS
                if (b >= 50 && b < 60) v = 0.25f;                 // DC
                if (b >= 60 && b < 70) v = 0.0f;                  // silence
                ref.setSample (ch, i, v);
            }
        buf.makeCopyOf (ref);
        proc.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                identical = identical && buf.getSample (ch, i) == ref.getSample (ch, i);
    }
    CHECK (identical);
    CHECK (proc.scrubbedSamples() == 0);

    // The newest recorded samples are the last block that passed through.
    {
        const auto& ring = proc.getBuffer();
        const int64_t end = ring.getTotalWritten();
        bool same = true;
        for (int i = 0; i < block; ++i)
            same = same && ring.getSample (0, end - block + i) == ref.getSample (0, i)
                        && ring.getSample (1, end - block + i) == ref.getSample (1, i);
        CHECK (same);
    }

    // 2. NaN / Inf from upstream: replaced by silence, neighbours untouched, recording clean.
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < block; ++i)
            ref.setSample (ch, i, 0.5f);
    ref.setSample (0, 10, std::numeric_limits<float>::quiet_NaN());
    ref.setSample (1, 20, std::numeric_limits<float>::infinity());
    ref.setSample (1, 21, -std::numeric_limits<float>::infinity());
    buf.makeCopyOf (ref);
    proc.processBlock (buf, midi);
    CHECK (buf.getSample (0, 10) == 0.0f);
    CHECK (buf.getSample (1, 20) == 0.0f);
    CHECK (buf.getSample (1, 21) == 0.0f);
    CHECK (buf.getSample (0, 11) == 0.5f);
    CHECK (buf.getSample (1, 19) == 0.5f);
    CHECK (proc.scrubbedSamples() == 3);
    {
        const auto& ring = proc.getBuffer();
        const int64_t start = ring.getTotalWritten() - block;
        bool finite = true;
        for (int i = 0; i < block; ++i)
            finite = finite && std::isfinite (ring.getSample (0, start + i)) && std::isfinite (ring.getSample (1, start + i));
        CHECK (finite);
        CHECK (ring.getSample (0, start + 10) == 0.0f);
    }

    // 3. Version label.
    CHECK (juce::String (kVersion).isNotEmpty());

    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
