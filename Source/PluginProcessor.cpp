#include "PluginProcessor.h"
#include "PluginEditor.h"

ZMackityProcessor::ZMackityProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", params::createLayout())
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    raw = { get (params::cutoff),    get (params::morph),     get (params::poles),       get (params::filterDrive),
            get (params::filterLevel), get (params::mackOn),  get (params::mackDrive),   get (params::mackOut),
            get (params::mix),       get (params::output),    get (params::lfoSync),     get (params::lfoRate),
            get (params::lfoDivision), get (params::lfoShape), get (params::lfoDepth),   get (params::lfoTarget),
            get (params::postAmount), get (params::postCutoff), get (params::postMorph), get (params::postPoles),
            get (params::feedback) };
}

bool ZMackityProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void ZMackityProcessor::prepareToPlay (double sampleRate, int)
{
    filter.prepare (sampleRate);
    postFilter.prepare (sampleRate);
    mackity.prepare (sampleRate);
    lfo.prepare (sampleRate);
    live.sampleRate = sampleRate;

    for (auto* s : { &smLogCutoff, &smMorph, &smPoles, &smFilterDrive, &smFilterLevel, &smMackOn, &smMackDrive,
                     &smMackOut, &smMix, &smOutput, &smDepth, &smPostAmount, &smLogPostCutoff, &smPostMorph,
                     &smPostPoles, &smFeedback })
        s->prepare (sampleRate, 0.02);

    smLogCutoff.reset (std::log ((double) raw.cutoff->load()));
    smMorph.reset (raw.morph->load());
    smPoles.reset (raw.poles->load());
    smFilterDrive.reset (raw.filterDrive->load());
    smFilterLevel.reset (raw.filterLevel->load());
    smMackOn.reset (raw.mackOn->load() > 0.5f ? 1.0 : 0.0);
    smMackDrive.reset (raw.mackDrive->load());
    smMackOut.reset (raw.mackOut->load());
    smMix.reset (raw.mix->load());
    smOutput.reset (raw.output->load());
    smDepth.reset (raw.lfoDepth->load());
    smPostAmount.reset (raw.postAmount->load());
    smLogPostCutoff.reset (std::log ((double) raw.postCutoff->load()));
    smPostMorph.reset (raw.postMorph->load());
    smPostPoles.reset (raw.postPoles->load());
    smFeedback.reset (raw.feedback->load());

    feedbackHpCoeff = std::exp (-2.0 * juce::MathConstants<double>::pi * params::feedbackHighpassHz / sampleRate);
    feedbackSample[0] = feedbackSample[1] = 0.0;
    feedbackHpState[0] = feedbackHpState[1] = 0.0;
}

void ZMackityProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    if (numSamples == 0 || numChannels == 0)
        return;

    const double sr = getSampleRate();

    smLogCutoff.setTarget (std::log ((double) raw.cutoff->load()));
    smMorph.setTarget (raw.morph->load());
    smPoles.setTarget (raw.poles->load());
    smFilterDrive.setTarget (raw.filterDrive->load());
    smFilterLevel.setTarget (raw.filterLevel->load());
    smMackOn.setTarget (raw.mackOn->load() > 0.5f ? 1.0 : 0.0);
    smMackDrive.setTarget (raw.mackDrive->load());
    smMackOut.setTarget (raw.mackOut->load());
    smMix.setTarget (raw.mix->load());
    smOutput.setTarget (raw.output->load());
    smDepth.setTarget (raw.lfoDepth->load());
    smPostAmount.setTarget (raw.postAmount->load());
    smLogPostCutoff.setTarget (std::log ((double) raw.postCutoff->load()));
    smPostMorph.setTarget (raw.postMorph->load());
    smPostPoles.setTarget (raw.postPoles->load());
    smFeedback.setTarget (raw.feedback->load());

    const auto shape = (zm::LfoShape) juce::jlimit (0, (int) zm::lfoShapeNames.size() - 1, (int) raw.lfoShape->load());
    const auto target = (params::LfoTarget) juce::jlimit (0, 2, (int) raw.lfoTarget->load());
    const bool sync = raw.lfoSync->load() > 0.5f;

    // LFO rate, and phase lock to the host when synced and playing.
    double lfoIncrement = raw.lfoRate->load() / sr;
    if (sync)
    {
        double bpm = 120.0;
        std::optional<double> ppq;
        bool playing = false;
        if (auto* playHead = getPlayHead())
            if (auto pos = playHead->getPosition())
            {
                if (auto b = pos->getBpm())
                    bpm = *b;
                if (auto p = pos->getPpqPosition())
                    ppq = *p;
                playing = pos->getIsPlaying();
            }

        const int divIndex = juce::jlimit (0, (int) zm::syncDivisions.size() - 1, (int) raw.lfoDivision->load());
        const double cycleQuarters = zm::syncDivisions[(size_t) divIndex].quarterNotes;
        lfoIncrement = (bpm / 60.0) / cycleQuarters / sr;
        if (playing && ppq)
            lfo.setPhase (*ppq / cycleQuarters);
    }

    float* left = buffer.getWritePointer (0);
    float* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    double cutoffHz = 1000.0, morph = 0.0, mackDriveDb = 0.0, lfoOut = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const double dryL = left[i];
        const double dryR = right != nullptr ? right[i] : dryL;

        lfoOut = lfo.tick (shape, lfoIncrement);
        const double mod = lfoOut * smDepth.next();

        cutoffHz = std::exp (smLogCutoff.next());
        morph = smMorph.next();
        mackDriveDb = smMackDrive.next();
        switch (target)
        {
            case params::LfoTarget::Cutoff: cutoffHz *= std::exp2 (mod * params::lfoCutoffOctaves); break;
            case params::LfoTarget::Morph:  morph += mod * params::lfoMorphRange; break;
            case params::LfoTarget::Drive:  mackDriveDb += mod * params::lfoDriveDb; break;
        }
        cutoffHz = juce::jlimit (20.0, 20000.0, cutoffHz);
        morph = juce::jlimit (0.0, 1.0, morph);

        zm::ZMorphFilter::Params fp;
        fp.cutoffHz = cutoffHz;
        fp.morph = morph;
        fp.stages = smPoles.next();
        fp.inputGain = dbToGain (smFilterDrive.next());
        fp.outputGain = dbToGain (smFilterLevel.next());

        // Feedback: last sample's Mackity output, highpassed and soft-limited, added to the filter input.
        const double fbGain = smFeedback.next() * params::feedbackMaxGain;
        double l = dryL + fbGain * std::tanh (feedbackSample[0]);
        double r = dryR + fbGain * std::tanh (feedbackSample[1]);
        filter.process (l, r, fp);

        // Mackity always runs so switching it on and off can crossfade without a click.
        double ml = l, mr = r;
        mackity.process (ml, mr, dbToGain (mackDriveDb), dbToGain (smMackOut.next()));
        const double on = smMackOn.next();
        l += (ml - l) * on;
        r += (mr - r) * on;

        // Feedback tap (30 Hz highpass keeps the loop from building up rumble/DC).
        feedbackHpState[0] = l + feedbackHpCoeff * (feedbackHpState[0] - l);
        feedbackHpState[1] = r + feedbackHpCoeff * (feedbackHpState[1] - r);
        feedbackSample[0] = l - feedbackHpState[0];
        feedbackSample[1] = r - feedbackHpState[1];

        // Post filter: a second, independent Z morph filter after Mackity.
        zm::ZMorphFilter::Params pp;
        pp.cutoffHz = std::exp (smLogPostCutoff.next());
        pp.morph = smPostMorph.next();
        pp.stages = smPostPoles.next();
        double pl = l, pr = r;
        postFilter.process (pl, pr, pp);
        const double postAmount = smPostAmount.next();
        l += (pl - l) * postAmount;
        r += (pr - r) * postAmount;

        const double mix = smMix.next();
        const double outGain = dbToGain (smOutput.next());
        l = (dryL + (l - dryL) * mix) * outGain;
        r = (dryR + (r - dryR) * mix) * outGain;

        left[i] = (float) l;
        if (right != nullptr)
            right[i] = (float) r;
    }

    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    live.cutoffHz = (float) cutoffHz;
    live.morph = (float) morph;
    live.mackDriveDb = (float) mackDriveDb;
    live.lfoValue = (float) lfoOut;
    live.lfoPhase = (float) lfo.getPhase();
    live.lfoHeld = (float) lfo.getHeld();
}

juce::AudioProcessorEditor* ZMackityProcessor::createEditor()
{
    return new ZMackityEditor (*this);
}

void ZMackityProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ZMackityProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ZMackityProcessor();
}
