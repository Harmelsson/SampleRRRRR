#include "RollingBuffer.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

static int failures = 0;

#define CHECK(cond) do { if (! (cond)) { std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// Writes a ramp where sample n has value n * 0.001 (left) and -n * 0.001 (right).
static void writeRamp (RollingBuffer& rb, int64_t& counter, int numSamples)
{
    std::vector<float> l ((size_t) numSamples), r ((size_t) numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        l[(size_t) i] = (float) ((counter + i) % 1000) * 0.001f;
        r[(size_t) i] = -l[(size_t) i];
    }
    const float* chans[] = { l.data(), r.data() };
    rb.write (chans, 2, numSamples);
    counter += numSamples;
}

static float rampValue (int64_t n) { return (float) (n % 1000) * 0.001f; }

int main()
{
    RollingBuffer rb;
    rb.prepare (1000);
    CHECK (rb.getCapacity() == 1024); // rounded up to whole peak blocks

    int64_t counter = 0;

    // Before wrapping, everything is kept.
    writeRamp (rb, counter, 700);
    CHECK (rb.getTotalWritten() == 700);
    CHECK (rb.getOldestValid() == 0);
    CHECK (rb.getSample (0, 0) == rampValue (0));
    CHECK (rb.getSample (0, 699) == rampValue (699));
    CHECK (rb.getSample (0, 700) == 0.0f);

    // After wrapping, the oldest audio is dropped and the newest is intact (no reset).
    for (int i = 0; i < 37; ++i)
        writeRamp (rb, counter, 113);

    const int64_t total = rb.getTotalWritten();
    CHECK (total == 700 + 37 * 113);
    CHECK (rb.getOldestValid() == total - 1024);
    CHECK (rb.getSample (0, rb.getOldestValid() - 1) == 0.0f);

    bool allMatch = true;
    for (int64_t n = rb.getOldestValid(); n < total; ++n)
        allMatch = allMatch && rb.getSample (0, n) == rampValue (n) && rb.getSample (1, n) == -rampValue (n);
    CHECK (allMatch);

    // read() copies a range across the wrap point.
    std::vector<float> l (600), r (600);
    float* dest[] = { l.data(), r.data() };
    rb.read (total - 600, 600, dest);
    bool readMatch = true;
    for (int i = 0; i < 600; ++i)
        readMatch = readMatch && l[(size_t) i] == rampValue (total - 600 + i) && r[(size_t) i] == -rampValue (total - 600 + i);
    CHECK (readMatch);

    // Peaks from the summary must match a brute-force scan.
    for (int64_t start = rb.getOldestValid(); start < total - 10; start += 37)
        for (int64_t len : { 5, 200, 513, 900 })
        {
            const int64_t end = std::min (total, start + len);
            float mn = 1e9f, mx = -1e9f;
            for (int64_t n = start; n < end; ++n) { mn = std::min (mn, rampValue (n)); mx = std::max (mx, rampValue (n)); }
            const auto p = rb.getPeak (0, start, end);
            CHECK (p.min == mn && p.max == mx);
        }

    // Mono input is duplicated to both channels.
    RollingBuffer mono;
    mono.prepare (256);
    float m[4] = { 0.1f, 0.2f, 0.3f, 0.4f };
    const float* mc[] = { m };
    mono.write (mc, 1, 4);
    CHECK (mono.getSample (1, 2) == 0.3f);

    if (failures == 0)
        std::printf ("All RollingBuffer tests passed\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
