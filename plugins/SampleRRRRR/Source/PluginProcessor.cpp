#include "PluginProcessor.h"
#include "PluginEditor.h"

SampleRRRRRProcessor::SampleRRRRRProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "SampleRRRRR", createLayout())
{
    lengthModeParam = params.getRawParameterValue (ParamIDs::lengthMode);
    secondsParam = params.getRawParameterValue (ParamIDs::seconds);
    beatsParam = params.getRawParameterValue (ParamIDs::beats);
    snapParam = params.getRawParameterValue (ParamIDs::snap);
}

juce::AudioProcessorValueTreeState::ParameterLayout SampleRRRRRProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::lengthMode, 1 }, "Length Mode",
                                                        StringArray { "Seconds", "Beats" }, 0));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::seconds, 1 }, "Length (Seconds)", NormalisableRange<float> (10.0f, (float) kMaxSeconds, 1.0f, 0.5f), 30.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            const int s = roundToInt (v);
            return s < 60 ? String (s) + " s" : String (s / 60) + ":" + String (s % 60).paddedLeft ('0', 2) + " min";
        })));

    layout.add (std::make_unique<AudioParameterInt> (
        ParameterID { ParamIDs::beats, 1 }, "Length (Beats)", 4, 32, 16,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int)
        {
            String text = String (v) + " beats";
            if (v % 4 == 0)
                text << " (" << (v / 4) << (v == 4 ? " bar)" : " bars)");
            return text;
        })));

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::snap, 1 }, "Snap",
                                                        StringArray { "Off", "Bar", "Beat", "1/2 Beat", "Step" }, 2));
    return layout;
}

bool SampleRRRRRProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void SampleRRRRRProcessor::prepareToPlay (double sampleRate, int)
{
    // FL calls this often (e.g. on transport changes); only reallocate if the
    // sample rate actually changed, so recorded history survives.
    if (ring.isPrepared() && juce::exactlyEqual (sampleRate, currentSampleRate.load()))
        return;

    const juce::ScopedLock sl (bufferLock);
    currentSampleRate.store (sampleRate);
    // A few seconds of slack beyond the longest window.
    ring.prepare ((int64_t) std::ceil (sampleRate * (kMaxSeconds + 5.0)));
    visibleFloor.store (0);

    const juce::SpinLock::ScopedLockType al (anchorLock);
    anchorSample = 0;
    anchorPpq = 0.0;
    hasAnchor = false;
}

void SampleRRRRRProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // Audio passes through untouched; we only listen.
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // Safety, pass-through edition. The factory rule is "every plugin ends in pvst::SafetyStage"
    // (NaN scrub, DC block, limiter, -1 dBFS ceiling). SampleRRRRR generates no sound of its own and
    // usually sits on the master, where a limiter at -2 dBFS would audibly change the user's mix.
    // So it keeps only the part that can never colour normal audio: a non-finite sample from
    // upstream (NaN / Inf) becomes silence, both in the output and in the recording, so a broken
    // plugin before it can't blast the speakers through it or poison a dragged-out clip.
    // Everything else is bit-identical to the input (checked in tests/RollingBufferTest.cpp).
    int bad = 0;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (! std::isfinite (d[i])) { d[i] = 0.0f; ++bad; }
    }
    if (bad > 0)
        scrubbed.fetch_add (bad);

    const int64_t blockStart = ring.getTotalWritten();

    if (auto* hostPlayHead = getPlayHead())
    {
        if (auto pos = hostPlayHead->getPosition())
        {
            if (auto bpm = pos->getBpm(); bpm.hasValue() && *bpm > 1.0)
                hostBpm.store (*bpm);

            if (auto sig = pos->getTimeSignature(); sig.hasValue() && sig->numerator > 0 && sig->denominator > 0)
            {
                sigNumerator.store (sig->numerator);
                sigDenominator.store (sig->denominator);
            }

            if (pos->getIsPlaying() && ! frozen.load())
            {
                if (auto ppq = pos->getPpqPosition(); ppq.hasValue())
                {
                    const juce::SpinLock::ScopedTryLockType tl (anchorLock);
                    if (tl.isLocked())
                    {
                        anchorSample = blockStart;
                        anchorPpq = *ppq;
                        anchorBpm = hostBpm.load();
                        hasAnchor = true;
                    }
                }
            }
        }
    }

    if (! frozen.load())
        ring.write (buffer.getArrayOfReadPointers(), getTotalNumInputChannels(), buffer.getNumSamples());
}

int64_t SampleRRRRRProcessor::getWindowLengthSamples() const
{
    const double sr = currentSampleRate.load();
    double seconds;

    if (lengthModeParam->load() < 0.5f)
        seconds = secondsParam->load();
    else
        seconds = beatsParam->load() * 60.0 / hostBpm.load() * (4.0 / sigDenominator.load());

    seconds = juce::jlimit (0.1, kMaxSeconds, seconds);
    return (int64_t) std::llround (seconds * sr);
}

int64_t SampleRRRRRProcessor::getVisibleStart() const
{
    const int64_t now = ring.getTotalWritten();
    return std::max ({ now - getWindowLengthSamples(), ring.getOldestValid(), visibleFloor.load(), (int64_t) 0 });
}

GridInfo SampleRRRRRProcessor::getGridInfo() const
{
    GridInfo g;
    g.sampleRate = currentSampleRate.load();
    g.numerator = sigNumerator.load();
    g.denominator = sigDenominator.load();

    const juce::SpinLock::ScopedLockType al (anchorLock);
    g.anchorSample = anchorSample;
    g.anchorPpq = anchorPpq;
    // Before the transport has ever played there's no anchor; follow the host tempo.
    g.bpm = hasAnchor ? anchorBpm : hostBpm.load();
    return g;
}

SnapMode SampleRRRRRProcessor::getSnapMode() const noexcept
{
    return (SnapMode) juce::jlimit (0, 4, (int) std::lround (snapParam->load()));
}

juce::String SampleRRRRRProcessor::describeWindow() const
{
    if (lengthModeParam->load() < 0.5f)
        return params.getParameter (ParamIDs::seconds)->getCurrentValueAsText();
    return params.getParameter (ParamIDs::beats)->getCurrentValueAsText()
         + " @ " + juce::String (hostBpm.load(), 1) + " BPM";
}

void SampleRRRRRProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = params.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SampleRRRRRProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (params.state.getType()))
            params.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SampleRRRRRProcessor();
}

juce::AudioProcessorEditor* SampleRRRRRProcessor::createEditor()
{
    return new SampleRRRRREditor (*this);
}
