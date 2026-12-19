// Loads the real processor and editor without a DAW:
//  - fakes a host transport to check the LFO locks to the beat
//  - throws random parameter values at it and checks the output stays finite
//  - renders the editor to PNG files for a visual check
// Usage: ZMackityHarness <output-folder>

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what, double value)
{
    std::printf ("  [%s] %-56s %10.3f\n", ok ? " ok " : "FAIL", what.toRawUTF8(), value);
    if (! ok)
        ++failures;
}

struct FakeHost : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = true;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        info.setPpqPosition (ppq);
        info.setIsPlaying (playing);
        return info;
    }
};

void setParam (juce::AudioProcessorValueTreeState& state, const char* id, float value)
{
    auto* p = state.getParameter (id);
    p->setValueNotifyingHost (p->convertTo0to1 (value));
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outDir = argc > 1 ? juce::File (argv[1]) : juce::File::getCurrentWorkingDirectory();

    std::unique_ptr<ZMackityProcessor> proc (dynamic_cast<ZMackityProcessor*> (createPluginFilter()));
    auto& state = proc->apvts;
    const double sr = 48000.0;
    const int block = 480; // 10 ms
    FakeHost host;
    proc->setPlayHead (&host);
    proc->setPlayConfigDetails (2, 2, sr, block);
    proc->prepareToPlay (sr, block);

    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (42);

    auto runBlock = [&] {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                buffer.setSample (ch, i, rng.nextFloat() * 0.6f - 0.3f);
        proc->processBlock (buffer, midi);
        host.ppq += block / sr * host.bpm / 60.0;
    };

    std::printf ("LFO sync to host\n");
    {
        setParam (state, params::lfoSync, 1.0f);
        setParam (state, params::lfoDivision, (float) zm::defaultSyncDivision); // 1/4
        setParam (state, params::lfoDepth, 1.0f);
        setParam (state, params::lfoTarget, (float) params::LfoTarget::Cutoff);

        host.ppq = 37.3; // somewhere mid-song
        double worst = 0.0;
        for (int b = 0; b < 200; ++b)
        {
            const double startPpq = host.ppq;
            runBlock();
            const double expected = std::fmod (startPpq + block / sr * host.bpm / 60.0, 1.0);
            double err = std::abs (proc->live.lfoPhase.load() - expected);
            err = std::min (err, 1.0 - err);
            worst = std::max (worst, err);
        }
        check (worst < 0.001, "phase follows host beat (1/4 at 120 BPM), max error", worst);

        // Tempo change: cycle should follow.
        host.bpm = 90.0;
        double worst90 = 0.0;
        for (int b = 0; b < 100; ++b)
        {
            const double startPpq = host.ppq;
            runBlock();
            const double expected = std::fmod (startPpq + block / sr * host.bpm / 60.0, 1.0);
            double err = std::abs (proc->live.lfoPhase.load() - expected);
            worst90 = std::max (worst90, std::min (err, 1.0 - err));
        }
        check (worst90 < 0.001, "phase follows after tempo change to 90 BPM", worst90);

        // Cutoff LFO sweeps 4 octaves each way at full depth.
        float lo = 1e9f, hi = 0.0f;
        for (int b = 0; b < 60; ++b)
        {
            runBlock();
            lo = std::min (lo, proc->live.cutoffHz.load());
            hi = std::max (hi, proc->live.cutoffHz.load());
        }
        check (hi / lo > 100.0f, "cutoff LFO range at 100% depth (ratio hi/lo)", hi / lo);
    }

    std::printf ("LFO targets\n");
    {
        setParam (state, params::cutoff, 1000.0f);
        setParam (state, params::morph, 0.5f);
        setParam (state, params::lfoTarget, (float) params::LfoTarget::Morph);
        float lo = 1.0f, hi = 0.0f;
        for (int b = 0; b < 60; ++b)
        {
            runBlock();
            lo = std::min (lo, proc->live.morph.load());
            hi = std::max (hi, proc->live.morph.load());
        }
        check (lo < 0.05f && hi > 0.95f, "morph LFO at 50% covers LP..HP (span)", hi - lo);

        setParam (state, params::lfoTarget, (float) params::LfoTarget::Drive);
        float dlo = 1e9f, dhi = -1e9f;
        for (int b = 0; b < 60; ++b)
        {
            runBlock();
            dlo = std::min (dlo, proc->live.mackDriveDb.load());
            dhi = std::max (dhi, proc->live.mackDriveDb.load());
        }
        check (dhi - dlo > 40.0f, "drive LFO swings +-24 dB (span)", dhi - dlo);
    }

    // Runs a sine (or silence) through the plugin and returns output RMS over the second half.
    auto runSine = [&] (double hz, float amp, int blocks, float* peakOut = nullptr) {
        double sq = 0.0;
        long count = 0;
        float peak = 0.0f;
        long n = 0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i, ++n)
            {
                const float x = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) n / sr);
                buffer.setSample (0, i, x);
                buffer.setSample (1, i, x);
            }
            proc->processBlock (buffer, midi);
            for (int i = 0; i < block; ++i)
            {
                const float v = buffer.getSample (0, i);
                if (! std::isfinite (v))
                    return std::numeric_limits<double>::quiet_NaN();
                peak = std::max (peak, std::abs (v));
                if (b >= blocks / 2)
                {
                    sq += (double) v * v;
                    ++count;
                }
            }
        }
        if (peakOut)
            *peakOut = peak;
        return std::sqrt (sq / (double) juce::jmax (1L, count));
    };
    auto resetAll = [&] {
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
        proc->prepareToPlay (sr, block);
    };
    auto db = [] (double x) { return 20.0 * std::log10 (std::max (x, 1e-9)); };

    std::printf ("Post filter\n");
    {
        resetAll();
        setParam (state, params::cutoff, 20000.0f); // main filter wide open
        setParam (state, params::postCutoff, 500.0f);
        setParam (state, params::postPoles, 2.0f);
        proc->prepareToPlay (sr, block);
        const double off = runSine (5000.0, 0.1f, 100);
        setParam (state, params::postAmount, 1.0f);
        proc->prepareToPlay (sr, block);
        const double on = runSine (5000.0, 0.1f, 100);
        check (db (on) - db (off) < -30.0, "post LP 500 Hz at 100% cuts a 5 kHz tone (dB change)", db (on) - db (off));

        setParam (state, params::postMorph, 1.0f); // post highpass
        proc->prepareToPlay (sr, block);
        const double hpLow = runSine (100.0, 0.1f, 100);
        check (db (hpLow) - db (off) < -20.0, "post HP 500 Hz cuts a 100 Hz tone (dB vs no post)", db (hpLow) - db (off));
    }

    std::printf ("Feedback\n");
    {
        resetAll();
        setParam (state, params::morph, 0.5f); // bandpass
        setParam (state, params::cutoff, 1000.0f);
        proc->prepareToPlay (sr, block);
        const double noFb = runSine (700.0, 0.1f, 100);
        setParam (state, params::feedback, 0.6f);
        proc->prepareToPlay (sr, block);
        const double withFb = runSine (700.0, 0.1f, 100);
        check (std::abs (db (withFb) - db (noFb)) > 1.0, "60% feedback changes the sound (dB change)", db (withFb) - db (noFb));

        // Worst cases: full feedback with heavy drive, each filter type, hot input.
        bool finite = true;
        float worstPeak = 0.0f;
        for (float morphValue : { 0.0f, 0.5f, 1.0f })
            for (float fc : { 60.0f, 1000.0f, 12000.0f })
            {
                resetAll();
                setParam (state, params::feedback, 1.0f);
                setParam (state, params::mackDrive, 40.0f);
                setParam (state, params::filterDrive, 24.0f);
                setParam (state, params::morph, morphValue);
                setParam (state, params::cutoff, fc);
                proc->prepareToPlay (sr, block);
                float peak = 0.0f;
                const double rms = runSine (110.0, 0.9f, 150, &peak);
                finite = finite && std::isfinite (rms);
                worstPeak = std::max (worstPeak, peak);
            }
        check (finite, "100% feedback + max drive, LP/BP/HP x 3 cutoffs: finite", 0.0);
        check (worstPeak < 3.0f, "100% feedback + max drive: peak bounded", worstPeak);

        // Self-oscillation: bandpass at 100% feedback keeps ringing after the input stops.
        resetAll();
        setParam (state, params::morph, 0.5f);
        setParam (state, params::cutoff, 800.0f);
        setParam (state, params::feedback, 1.0f);
        setParam (state, params::mackDrive, 12.0f);
        proc->prepareToPlay (sr, block);
        runSine (800.0, 0.2f, 20);
        const double ring = runSine (0.0, 0.0f, 200);
        std::printf ("       bandpass 100%% feedback, 2 s after input stops: %.1f dB RMS\n", db (ring));
        check (std::isfinite (ring), "self-oscillation stays finite", db (ring));
    }

    std::printf ("Random parameter torture\n");
    {
        bool finite = true;
        float peak = 0.0f;
        for (int round = 0; round < 400; ++round)
        {
            for (auto* p : proc->getParameters())
                p->setValueNotifyingHost (rng.nextFloat());
            runBlock();
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                {
                    const float v = buffer.getSample (ch, i);
                    finite = finite && std::isfinite (v);
                    peak = std::max (peak, std::abs (v));
                }
        }
        check (finite, "400 random settings, no NaN/inf", 0.0);
        check (peak < 16.0f, "peak bounded (+12 dB output, max drives)", peak);
    }

    std::printf ("Editor snapshots\n");
    {
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
        setParam (state, params::cutoff, 1800.0f);
        setParam (state, params::morph, 0.3f);
        setParam (state, params::poles, 2.5f);
        setParam (state, params::mackDrive, 12.0f);
        setParam (state, params::lfoDepth, 0.45f);
        setParam (state, params::lfoTarget, (float) params::LfoTarget::Morph);
        setParam (state, params::lfoShape, 1.0f);
        setParam (state, params::postAmount, 0.6f);
        setParam (state, params::postCutoff, 6000.0f);
        setParam (state, params::postMorph, 0.0f);
        setParam (state, params::postPoles, 1.5f);
        setParam (state, params::feedback, 0.35f);
        host.bpm = 120.0;
        host.ppq = 16.18;
        proc->prepareToPlay (sr, block);
        for (int b = 0; b < 30; ++b)
            runBlock();

        std::unique_ptr<juce::AudioProcessorEditor> editor (proc->createEditorAndMakeActive());
        for (auto [w, name] : { std::pair { 960, "snapshot.png" }, std::pair { 1440, "snapshot-large.png" } })
        {
            editor->setSize (w, w * 820 / 960);
            auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile (name);
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
            check (out.getStatus().wasOk() && image.getWidth() == w, "wrote " + file.getFullPathName(), w);
        }
        proc->editorBeingDeleted (editor.get());
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
