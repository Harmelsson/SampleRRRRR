#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

// A fixed-capacity circular audio recorder.
//
// The audio thread is the only writer. It appends samples forever; once the
// buffer is full the oldest audio is overwritten, so nothing ever "restarts".
// Every sample has an absolute position (0, 1, 2, ...) counted from the first
// sample written, which lets the UI keep selections stable while audio scrolls.
//
// Alongside the raw audio, a min/max summary per kPeakBlock samples is kept so
// the UI can draw minutes of audio without scanning millions of samples.
class RollingBuffer
{
public:
    static constexpr int kNumChannels = 2;
    static constexpr int kPeakBlock = 256;

    struct Peak
    {
        float min = 0.0f, max = 0.0f;
    };

    // Not thread-safe with respect to readers or the writer; call while neither runs.
    void prepare (int64_t minimumCapacitySamples)
    {
        const int64_t blocks = (minimumCapacitySamples + kPeakBlock - 1) / kPeakBlock;
        capacity = blocks * kPeakBlock;
        numBlocks = blocks;

        for (int c = 0; c < kNumChannels; ++c)
        {
            audio[c].assign ((size_t) capacity, 0.0f);
            peaks[c].assign ((size_t) numBlocks, Peak {});
            accMin[c] = std::numeric_limits<float>::max();
            accMax[c] = std::numeric_limits<float>::lowest();
        }

        total.store (0, std::memory_order_release);
    }

    bool isPrepared() const noexcept { return capacity > 0; }
    int64_t getCapacity() const noexcept { return capacity; }

    // Absolute position one past the newest sample.
    int64_t getTotalWritten() const noexcept { return total.load (std::memory_order_acquire); }

    // Oldest absolute position that still holds valid audio.
    int64_t getOldestValid() const noexcept { return std::max<int64_t> (0, getTotalWritten() - capacity); }

    // Audio thread. numInputChannels may be 1 (mono is duplicated) or 0 (silence).
    void write (const float* const* input, int numInputChannels, int numSamples) noexcept
    {
        if (capacity == 0 || numSamples <= 0)
            return;

        const int64_t start = total.load (std::memory_order_relaxed);

        for (int c = 0; c < kNumChannels; ++c)
        {
            const float* src = numInputChannels > 0 ? input[std::min (c, numInputChannels - 1)] : nullptr;
            float* dst = audio[c].data();

            const int64_t pos = start % capacity;
            const int64_t first = std::min<int64_t> (numSamples, capacity - pos);

            if (src != nullptr)
            {
                std::memcpy (dst + pos, src, (size_t) first * sizeof (float));
                std::memcpy (dst, src + first, (size_t) (numSamples - first) * sizeof (float));
            }
            else
            {
                std::fill (dst + pos, dst + pos + first, 0.0f);
                std::fill (dst, dst + (numSamples - first), 0.0f);
            }

            float mn = accMin[c], mx = accMax[c];

            for (int i = 0; i < numSamples; ++i)
            {
                const float s = src != nullptr ? src[i] : 0.0f;
                mn = std::min (mn, s);
                mx = std::max (mx, s);

                const int64_t abs = start + i;

                if ((abs + 1) % kPeakBlock == 0)
                {
                    peaks[c][(size_t) ((abs / kPeakBlock) % numBlocks)] = { mn, mx };
                    mn = std::numeric_limits<float>::max();
                    mx = std::numeric_limits<float>::lowest();
                }
            }

            accMin[c] = mn;
            accMax[c] = mx;
        }

        total.store (start + numSamples, std::memory_order_release);
    }

    // Any thread. Returns 0 for positions that are not (or no longer) recorded.
    float getSample (int channel, int64_t abs) const noexcept
    {
        if (abs < getOldestValid() || abs >= getTotalWritten())
            return 0.0f;

        return audio[channel][(size_t) (abs % capacity)];
    }

    // Copies [start, start + numSamples) into dest[channel], zero-filling anything not recorded.
    void read (int64_t start, int numSamples, float* const* dest) const noexcept
    {
        const int64_t now = getTotalWritten();
        const int64_t oldest = std::max<int64_t> (0, now - capacity);

        for (int c = 0; c < kNumChannels; ++c)
            for (int i = 0; i < numSamples; ++i)
            {
                const int64_t abs = start + i;
                dest[c][i] = (abs >= oldest && abs < now) ? audio[c][(size_t) (abs % capacity)] : 0.0f;
            }
    }

    // Min/max of one channel over [start, end).
    Peak getPeak (int channel, int64_t start, int64_t end) const noexcept
    {
        const int64_t now = getTotalWritten();
        const int64_t oldest = std::max<int64_t> (0, now - capacity);

        start = std::max (start, oldest);
        end = std::min (end, now);

        if (end <= start)
            return {};

        float mn = std::numeric_limits<float>::max();
        float mx = std::numeric_limits<float>::lowest();

        auto scanRaw = [&] (int64_t a, int64_t b)
        {
            for (int64_t i = a; i < b; ++i)
            {
                const float s = audio[channel][(size_t) (i % capacity)];
                mn = std::min (mn, s);
                mx = std::max (mx, s);
            }
        };

        if (end - start < 2 * kPeakBlock)
        {
            scanRaw (start, end);
        }
        else
        {
            const int64_t completeBlocksEnd = (now / kPeakBlock) * kPeakBlock;
            const int64_t firstFull = ((start + kPeakBlock - 1) / kPeakBlock) * kPeakBlock;
            const int64_t lastFull = std::min ((end / kPeakBlock) * kPeakBlock, completeBlocksEnd);

            scanRaw (start, std::min (firstFull, end));

            for (int64_t b = firstFull; b < lastFull; b += kPeakBlock)
            {
                const Peak& p = peaks[channel][(size_t) ((b / kPeakBlock) % numBlocks)];
                mn = std::min (mn, p.min);
                mx = std::max (mx, p.max);
            }

            scanRaw (std::max (lastFull, firstFull), end);
        }

        return { mn, mx };
    }

private:
    int64_t capacity = 0, numBlocks = 0;
    std::vector<float> audio[kNumChannels];
    std::vector<Peak> peaks[kNumChannels];
    float accMin[kNumChannels] {}, accMax[kNumChannels] {};
    std::atomic<int64_t> total { 0 };
};
