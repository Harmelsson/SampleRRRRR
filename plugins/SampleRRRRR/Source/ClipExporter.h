#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"

// Writes part of the rolling buffer to a WAV file so it can be dragged into the
// host (or into any other plugin that accepts dropped audio files).
namespace ClipExporter
{
    // Files are kept, not deleted: FL Studio references dropped audio by path,
    // so a temp file that later disappears would break the project.
    inline juce::File getCaptureFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SampleRRRRR Captures");
    }

    inline juce::File writeClip (SampleRRRRRProcessor& processor, int64_t start, int64_t end)
    {
        if (end <= start)
            return {};

        const double sampleRate = processor.getRecordingSampleRate();
        const int numSamples = (int) (end - start);

        juce::AudioBuffer<float> clip (RollingBuffer::kNumChannels, numSamples);
        {
            const juce::ScopedLock sl (processor.getBufferLock());
            processor.getBuffer().read (start, numSamples, clip.getArrayOfWritePointers());
        }

        auto folder = getCaptureFolder();
        if (! folder.createDirectory())
            return {};

        const auto grid = processor.getGridInfo();
        const auto name = "SampleRRRRR_" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S")
                        + "_" + juce::String (juce::roundToInt (grid.bpm)) + "bpm";
        auto file = folder.getNonexistentChildFile (name, ".wav", false);

        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        if (stream == nullptr)
            return {};

        juce::WavAudioFormat wav;
        // JUCE 8 API: the writer takes the stream over (and sets `stream` to null) only if it succeeds.
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                       .withSampleRate (sampleRate)
                                                       .withNumChannels (clip.getNumChannels())
                                                       .withBitsPerSample (24));
        if (writer == nullptr)
            return {};

        if (! writer->writeFromAudioSampleBuffer (clip, 0, numSamples))
            return {};

        writer.reset(); // flush and close before handing the file to the host
        return file;
    }
}
