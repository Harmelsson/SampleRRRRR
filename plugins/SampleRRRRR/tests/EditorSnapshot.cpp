#include "../Source/PluginProcessor.h"
#include "../Source/WaveformView.h"
#include "../Source/ClipExporter.h"

struct FakePlayHead : juce::AudioPlayHead
{
    double bpm = 140.0, ppq = 0.0;
    bool playing = true;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        info.setTimeSignature (TimeSignature { 4, 4 });
        info.setIsPlaying (playing);
        info.setPpqPosition (ppq);
        return info;
    }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outDir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());

    const double sr = 48000.0;
    const int block = 512;
    SampleRRRRRProcessor proc;
    FakePlayHead head;
    proc.setPlayHead (&head);
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);

    // Start mid-song (bar 9) so the grid anchor isn't at zero.
    head.ppq = 32.0;
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (1);
    const double samplesPerBeat = sr * 60.0 / head.bpm;
    int64_t n = 0;

    // 40 s of a simple beat: kick on every beat, hats on off-beats.
    for (int b = 0; b < (int) (40 * sr / block); ++b)
    {
        for (int i = 0; i < block; ++i, ++n)
        {
            const double beatPos = std::fmod ((double) n / samplesPerBeat, 1.0) * samplesPerBeat / sr; // seconds since beat
            const double offPos = std::fmod ((double) n / samplesPerBeat + 0.5, 1.0) * samplesPerBeat / sr;
            float s = (float) (0.8 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * beatPos) * std::exp (-beatPos * 12.0));
            s += (float) ((rng.nextFloat() * 2.0f - 1.0f) * 0.3 * std::exp (-offPos * 60.0));
            buffer.setSample (0, i, s);
            buffer.setSample (1, i, s * 0.7f);
        }
        proc.processBlock (buffer, midi);
        head.ppq += block / samplesPerBeat;
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setSize (1000, 380);
    auto* view = dynamic_cast<WaveformView*> (editor->findChildWithID ("waveform"));
    view->zoomToFit();

    auto save = [&] (const juce::String& name)
    {
        auto img = editor->createComponentSnapshot (editor->getLocalBounds());
        juce::FileOutputStream out (outDir.getChildFile (name));
        out.setPosition (0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream (img, out);
    };

    save ("snapshot_full.png");

    // Select bars: snapped to beats from the grid.
    const auto grid = proc.getGridInfo();
    const auto barStart = (int64_t) std::llround (grid.ppqToSample (std::floor (grid.sampleToPpq ((double) proc.getBuffer().getTotalWritten())) - 8.0));
    view->setSelection (barStart, barStart + (int64_t) std::llround (4.0 * samplesPerBeat));
    save ("snapshot_selected.png");

    // Export the selection and check it.
    auto file = view->saveSelection();
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    std::printf ("window samples=%lld visibleStart=%lld total=%lld\n", (long long) proc.getWindowLengthSamples(),
                 (long long) proc.getVisibleStart(), (long long) proc.getBuffer().getTotalWritten());
    std::printf ("clip=%s length=%lld (expected %lld) channels=%d rate=%.0f bits=%d\n", file.getFullPathName().toRawUTF8(),
                 reader ? (long long) reader->lengthInSamples : -1LL, (long long) std::llround (4.0 * samplesPerBeat),
                 reader ? (int) reader->numChannels : 0, reader ? reader->sampleRate : 0.0, reader ? (int) reader->bitsPerSample : 0);

    // Compare a few samples against the buffer.
    if (reader)
    {
        juce::AudioBuffer<float> clip ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&clip, 0, clip.getNumSamples(), 0, true, true);
        float maxErr = 0.0f;
        for (int i = 0; i < clip.getNumSamples(); ++i)
            maxErr = std::max (maxErr, std::abs (clip.getSample (0, i) - proc.getBuffer().getSample (0, barStart + i)));
        std::printf ("max error vs buffer: %g\n", (double) maxErr);
    }

    // Beats mode: 2 bars at 140 BPM.
    proc.params.getParameter (ParamIDs::lengthMode)->setValueNotifyingHost (1.0f);
    proc.params.getParameter (ParamIDs::beats)->setValueNotifyingHost (proc.params.getParameter (ParamIDs::beats)->convertTo0to1 (8.0f));
    std::printf ("beats mode window=%lld expected=%lld\n", (long long) proc.getWindowLengthSamples(), (long long) std::llround (8 * samplesPerBeat));
    view->zoomToFit();
    save ("snapshot_beats.png");

    editor.reset();
    return 0;
}
