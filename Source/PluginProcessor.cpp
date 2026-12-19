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
            get (params::feedback), get (params::routing),
            get (params::lfoFilter), get (params::oversampling) };
}

bool ZMackityProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void ZMackityProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    baseRate = sampleRate;
    maxChunk = juce::jmax (32, samplesPerBlock);
    lfo.prepare (sampleRate);
    live.sampleRate = sampleRate;

    // Oversamplers for 2x, 4x and 8x, all ready so switching never allocates.
    int maxLatency = 0;
    for (size_t i = 0; i < oversamplers.size(); ++i)
    {
        oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>> (
            2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversamplers[i]->initProcessing ((size_t) maxChunk);
        maxLatency = juce::jmax (maxLatency, (int) std::ceil (oversamplers[i]->getLatencyInSamples()));
    }
    work.setSize (2, maxChunk);
    dryDelay.setSize (2, maxLatency + 1);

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

    activeRouting = pendingRouting = (params::Routing) juce::jlimit (0, 2, (int) raw.routing->load());
    routingGain = 1.0;
    routingFadeStep = 1.0 / (0.01 * sampleRate); // 10 ms each way

    pendingOversampling = juce::jlimit (0, 3, (int) raw.oversampling->load());
    configureOversampling (pendingOversampling);
    oversamplingFade = 1.0;
    oversamplingFadeStep = 1.0 / (0.01 * sampleRate);
    setLatencySamples (dryDelaySamples);
}

void ZMackityProcessor::configureOversampling (int index)
{
    activeOversampling = index;
    const double rate = baseRate * (double) (1 << index);

    filter.prepare (rate);
    postFilter.prepare (rate);
    mackity.prepare (rate);

    feedbackHpCoeff = std::exp (-2.0 * juce::MathConstants<double>::pi * params::feedbackHighpassHz / rate);
    feedbackSample[0] = feedbackSample[1] = 0.0;
    feedbackHpState[0] = feedbackHpState[1] = 0.0;

    dryDelaySamples = 0;
    if (index > 0)
    {
        oversamplers[(size_t) index - 1]->reset();
        dryDelaySamples = juce::roundToInt (oversamplers[(size_t) index - 1]->getLatencyInSamples());
    }
    dryDelay.clear();
    dryWritePos = 0;

    live.processRate = rate;
    live.latencySamples = dryDelaySamples;
    triggerAsyncUpdate(); // report the new latency from the message thread
}

void ZMackityProcessor::handleAsyncUpdate()
{
    setLatencySamples (live.latencySamples.load());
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
    const auto target = (params::LfoTarget) juce::jlimit (0, params::lfoTargetNames.size() - 1, (int) raw.lfoTarget->load());
    const bool sync = raw.lfoSync->load() > 0.5f;
    const auto lfoFilter = (params::LfoFilter) juce::jlimit (0, 2, (int) raw.lfoFilter->load());
    const bool modFilter1 = lfoFilter != params::LfoFilter::Filter2;
    const bool modFilter2 = lfoFilter != params::LfoFilter::Filter1;
    pendingRouting = (params::Routing) juce::jlimit (0, 2, (int) raw.routing->load());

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

    pendingOversampling = juce::jlimit (0, 3, (int) raw.oversampling->load());

    BlockControls controls;
    controls.shape = shape;
    controls.target = target;
    controls.modFilter1 = modFilter1;
    controls.modFilter2 = modFilter2;
    controls.lfoIncrement = lfoIncrement;

    for (int start = 0; start < numSamples; start += maxChunk)
        processChunk (buffer, start, juce::jmin (maxChunk, numSamples - start), controls);

    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);
}

void ZMackityProcessor::processChunk (juce::AudioBuffer<float>& buffer, int start, int numSamples, const BlockControls& controls)
{
    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    float* left = buffer.getWritePointer (0) + start;
    float* right = numChannels > 1 ? buffer.getWritePointer (1) + start : nullptr;

    // Copy the input into the stereo work buffer (mono is duplicated) and oversample it.
    work.copyFrom (0, 0, left, numSamples);
    work.copyFrom (1, 0, right != nullptr ? right : left, numSamples);
    juce::dsp::AudioBlock<float> baseBlock (work.getArrayOfWritePointers(), 2, (size_t) numSamples);
    auto* oversampler = activeOversampling > 0 ? oversamplers[(size_t) activeOversampling - 1].get() : nullptr;
    auto osBlock = oversampler != nullptr ? oversampler->processSamplesUp (baseBlock) : baseBlock;
    float* osL = osBlock.getChannelPointer (0);
    float* osR = osBlock.getChannelPointer (1);

    const int factor = 1 << activeOversampling;
    const double rate = baseRate * factor;

    double cutoffHz = 1000.0, morph = 0.0, mackDriveDb = 0.0, lfoOut = 0.0;
    double postCutoffHz = 4000.0, postMorph = 0.0, feedbackAmount = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        // Controls run at the host rate.
        lfoOut = lfo.tick (controls.shape, controls.lfoIncrement);
        const double mod = lfoOut * smDepth.next();

        cutoffHz = std::exp (smLogCutoff.next());
        morph = smMorph.next();
        mackDriveDb = smMackDrive.next();
        postCutoffHz = std::exp (smLogPostCutoff.next());
        postMorph = smPostMorph.next();
        feedbackAmount = smFeedback.next();
        switch (controls.target)
        {
            case params::LfoTarget::Cutoff:
            {
                const double ratio = std::exp2 (mod * params::lfoCutoffOctaves);
                if (controls.modFilter1) cutoffHz *= ratio;
                if (controls.modFilter2) postCutoffHz *= ratio;
                break;
            }
            case params::LfoTarget::Morph:
                if (controls.modFilter1) morph += mod * params::lfoMorphRange;
                if (controls.modFilter2) postMorph += mod * params::lfoMorphRange;
                break;
            case params::LfoTarget::Drive:
                mackDriveDb += mod * params::lfoDriveDb;
                break;
            case params::LfoTarget::Feedback:
                feedbackAmount += mod * params::lfoFeedbackRange;
                break;
        }
        feedbackAmount = juce::jlimit (0.0, 1.0, feedbackAmount);
        cutoffHz = juce::jlimit (20.0, 20000.0, cutoffHz);
        morph = juce::jlimit (0.0, 1.0, morph);
        postCutoffHz = juce::jlimit (20.0, 20000.0, postCutoffHz);
        postMorph = juce::jlimit (0.0, 1.0, postMorph);

        zm::ZMorphFilter::Params fp;
        fp.stages = smPoles.next();
        fp.inputGain = dbToGain (smFilterDrive.next());
        fp.outputGain = dbToGain (smFilterLevel.next());
        const auto coeffs1 = zm::ZMorphFilter::computeCoeffs (cutoffHz, morph, rate, baseRate);

        zm::ZMorphFilter::Params pp; // filter 2: unity drive and level
        pp.stages = smPostPoles.next();
        const auto coeffs2 = zm::ZMorphFilter::computeCoeffs (postCutoffHz, postMorph, rate, baseRate);
        const double amount = smPostAmount.next();

        const double mackTrim = dbToGain (mackDriveDb);
        const double mackPad = dbToGain (smMackOut.next());
        const double mackOnAmount = smMackOn.next();
        const double fbGain = feedbackAmount * params::feedbackMaxGain;

        // Balance law for the parallel modes: both paths at full level in the middle.
        const double gain1 = juce::jmin (1.0, 2.0 * (1.0 - amount));
        const double gain2 = juce::jmin (1.0, 2.0 * amount);

        // Routing changes: fade out, switch, fade back in.
        if (pendingRouting != activeRouting)
        {
            routingGain -= routingFadeStep;
            if (routingGain <= 0.0)
            {
                routingGain = 0.0;
                activeRouting = pendingRouting;
            }
        }
        else if (routingGain < 1.0)
        {
            routingGain = juce::jmin (1.0, routingGain + routingFadeStep);
        }

        // Mackity always runs so switching it on and off can crossfade without a click.
        auto distort = [&] (double& outL, double& outR) {
            double ml = outL, mr = outR;
            mackity.process (ml, mr, mackTrim, mackPad);
            outL += (ml - outL) * mackOnAmount;
            outR += (mr - outR) * mackOnAmount;

            // Feedback tap (30 Hz highpass keeps the loop from building up rumble/DC).
            feedbackHpState[0] = outL + feedbackHpCoeff * (feedbackHpState[0] - outL);
            feedbackHpState[1] = outR + feedbackHpCoeff * (feedbackHpState[1] - outR);
            feedbackSample[0] = outL - feedbackHpState[0];
            feedbackSample[1] = outR - feedbackHpState[1];
        };

        // Audio runs at the oversampled rate.
        for (int k = 0; k < factor; ++k)
        {
            const int j = i * factor + k;
            const double inL = osL[j], inR = osR[j];

            // Feedback: last sample's Mackity output, highpassed and soft-limited.
            const double fbL = fbGain * std::tanh (feedbackSample[0]);
            const double fbR = fbGain * std::tanh (feedbackSample[1]);

            double l = 0.0, r = 0.0;
            switch (activeRouting)
            {
                case params::Routing::Serial:
                {
                    // Filter 1 -> Mackity -> filter 2 (blended in by amount).
                    l = inL + fbL;
                    r = inR + fbR;
                    filter.process (l, r, fp, coeffs1);
                    distort (l, r);
                    double pl = l, pr = r;
                    postFilter.process (pl, pr, pp, coeffs2);
                    l += (pl - l) * amount;
                    r += (pr - r) * amount;
                    break;
                }
                case params::Routing::Parallel:
                {
                    // Filter 1 + filter 2 side by side, summed into Mackity. Feedback reaches both.
                    double al = inL + fbL, ar = inR + fbR;
                    double bl = al, br = ar;
                    filter.process (al, ar, fp, coeffs1);
                    postFilter.process (bl, br, pp, coeffs2);
                    l = al * gain1 + bl * gain2;
                    r = ar * gain1 + br * gain2;
                    distort (l, r);
                    break;
                }
                case params::Routing::DirtyClean:
                {
                    // Filter 1 -> Mackity (with feedback) alongside filter 2 on the clean input.
                    double al = inL + fbL, ar = inR + fbR;
                    filter.process (al, ar, fp, coeffs1);
                    distort (al, ar);
                    double bl = inL, br = inR;
                    postFilter.process (bl, br, pp, coeffs2);
                    l = al * gain1 + bl * gain2;
                    r = ar * gain1 + br * gain2;
                    break;
                }
            }

            osL[j] = (float) (l * routingGain);
            osR[j] = (float) (r * routingGain);
        }
    }

    if (oversampler != nullptr)
        oversampler->processSamplesDown (baseBlock);

    // Mix with the dry input, delayed to line up with the oversampling latency.
    const int delaySize = dryDelay.getNumSamples();
    for (int i = 0; i < numSamples; ++i)
    {
        const double inL = left[i];
        const double inR = right != nullptr ? right[i] : inL;
        dryDelay.setSample (0, dryWritePos, (float) inL);
        dryDelay.setSample (1, dryWritePos, (float) inR);
        int readPos = dryWritePos - dryDelaySamples;
        if (readPos < 0)
            readPos += delaySize;
        const double dryL = dryDelay.getSample (0, readPos);
        const double dryR = dryDelay.getSample (1, readPos);
        dryWritePos = (dryWritePos + 1) % delaySize;

        // Oversampling changes: fade everything out, switch between chunks, fade back in.
        if (pendingOversampling != activeOversampling)
            oversamplingFade = juce::jmax (0.0, oversamplingFade - oversamplingFadeStep);
        else
            oversamplingFade = juce::jmin (1.0, oversamplingFade + oversamplingFadeStep);

        const double mix = smMix.next();
        const double outGain = dbToGain (smOutput.next()) * oversamplingFade;
        const double wetL = work.getSample (0, i), wetR = work.getSample (1, i);
        left[i] = (float) ((dryL + (wetL - dryL) * mix) * outGain);
        if (right != nullptr)
            right[i] = (float) ((dryR + (wetR - dryR) * mix) * outGain);
    }

    if (pendingOversampling != activeOversampling && oversamplingFade <= 0.0)
        configureOversampling (pendingOversampling);

    live.cutoffHz = (float) cutoffHz;
    live.morph = (float) morph;
    live.postCutoffHz = (float) postCutoffHz;
    live.postMorph = (float) postMorph;
    live.feedback = (float) feedbackAmount;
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
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            presets.stateRestored();
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ZMackityProcessor();
}
