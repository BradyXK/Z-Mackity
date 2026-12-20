// Loads the real processor and editor without a DAW:
//  - fakes a host transport to check the LFO locks to the beat
//  - throws random parameter values at it and checks the output stays finite
//  - renders the editor to PNG files for a visual check
// Usage: ZMackityHarness <output-folder>

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include "../Source/dsp/FeedbackPredictor.h"

#include <juce_audio_utils/juce_audio_utils.h>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what, double value)
{
    std::printf ("  [%s] %-56s %10.3f\n", ok ? " ok " : "FAIL", what.toRawUTF8(), value);
    if (! ok)
    {
        ++failures;
        // On GitHub Actions, also report it as an annotation so it shows on the run page.
        if (juce::SystemStats::getEnvironmentVariable ("GITHUB_ACTIONS", {}) == "true")
            std::printf ("::error title=Plugin harness::%s (value %g)\n", what.toRawUTF8(), value);
    }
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

        setParam (state, params::feedback, 0.5f);
        setParam (state, params::lfoTarget, (float) params::LfoTarget::Feedback);
        float flo = 1.0f, fhi = 0.0f;
        for (int b = 0; b < 60; ++b)
        {
            runBlock();
            flo = std::min (flo, proc->live.feedback.load());
            fhi = std::max (fhi, proc->live.feedback.load());
        }
        check (flo < 0.05f && fhi > 0.95f, "feedback LFO at 50% sweeps 0..100% (span)", fhi - flo);
        setParam (state, params::feedback, 0.0f);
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
        check (db (ring) > -40.0, "bandpass at 100% feedback self-oscillates (dB RMS)", db (ring));

        // Drive and level don't move the self-oscillation point: with a click in and silence after,
        // 75% feedback dies away for every filter type at every drive setting.
        double worstTail = -200.0;
        for (float morphValue : { 0.0f, 0.5f, 1.0f })
            for (float mackDb : { 0.0f, 12.0f, 40.0f })
                for (float filterDb : { -24.0f, 0.0f, 24.0f })
                {
                    resetAll();
                    setParam (state, params::feedback, 0.75f);
                    setParam (state, params::morph, morphValue);
                    setParam (state, params::mackDrive, mackDb);
                    setParam (state, params::filterDrive, filterDb);
                    setParam (state, params::mix, 1.0f);
                    proc->prepareToPlay (sr, block);
                    runSine (1000.0, 0.5f, 2);
                    runSine (0.0, 0.0f, 100);
                    worstTail = std::max (worstTail, db (runSine (0.0, 0.0f, 100)));
                }
        check (worstTail < -80.0, "75% feedback, any drive (0..+40 dB) / filter type: dies away (dB RMS)", worstTail);

        // The GUI's self-oscillation prediction matches the audio: a little below the predicted
        // onset a click dies away, a little above it the loop keeps ringing.
        struct Case { float morph, cutoff; params::Routing routing; };
        int predictionMisses = 0, predictionCases = 0;
        for (const auto& c : { Case { 0.0f, 1000.0f, params::Routing::Serial }, Case { 0.5f, 300.0f, params::Routing::Serial },
                               Case { 0.5f, 1000.0f, params::Routing::Serial }, Case { 1.0f, 1000.0f, params::Routing::Serial },
                               Case { 1.0f, 5000.0f, params::Routing::Serial }, Case { 0.5f, 2000.0f, params::Routing::DirtyClean },
                               Case { 0.5f, 1000.0f, params::Routing::Parallel }, Case { 0.0f, 300.0f, params::Routing::Parallel },
                               Case { 1.0f, 3000.0f, params::Routing::Parallel } })
        {
            resetAll();
            setParam (state, params::morph, c.morph);
            setParam (state, params::cutoff, c.cutoff);
            setParam (state, params::routing, (float) c.routing);
            setParam (state, params::postAmount, 0.5f);
            setParam (state, params::postMorph, 0.5f);
            setParam (state, params::postCutoff, 1000.0f);
            proc->prepareToPlay (sr, block);
            const double rate = proc->live.processRate.load();
            zm::LoopFilter f1, f2;
            f1.coeffs = zm::ZMorphFilter::computeCoeffs (c.cutoff, c.morph, rate, sr);
            f2.coeffs = zm::ZMorphFilter::computeCoeffs (1000.0, 0.5, rate, sr);
            f1.stages = f2.stages = 2.0;
            f2.stages = 1.0;
            f2.gain = c.routing == params::Routing::Parallel ? 1.0 : 0.0;
            const double pscale = c.routing == params::Routing::Parallel ? zm::FeedbackPredictor::parallelNormalisation (f1, f2, rate) : 1.0;
            const double onset = zm::FeedbackPredictor::onset (f1, f2, 1.0, params::feedbackMaxGain * pscale, params::feedbackHighpassHz, rate);

            auto tail = [&] (double fbAmount) {
                resetAll();
                setParam (state, params::morph, c.morph);
                setParam (state, params::cutoff, c.cutoff);
                setParam (state, params::routing, (float) c.routing);
                setParam (state, params::postAmount, 0.5f);
                setParam (state, params::postMorph, 0.5f);
                setParam (state, params::postCutoff, 1000.0f);
                setParam (state, params::feedback, (float) fbAmount);
                proc->prepareToPlay (sr, block);
                runSine (c.cutoff, 0.3f, 2);
                runSine (0.0, 0.0f, 150);
                return db (runSine (0.0, 0.0f, 100));
            };
            const double below = onset - 0.06 > 0.0 ? tail (onset - 0.06) : -200.0;
            const double above = onset + 0.04 <= 1.0 ? tail (onset + 0.04) : 0.0;
            const bool ok = below < -60.0 && above > -60.0;
            ++predictionCases;
            if (! ok)
                ++predictionMisses;
            std::printf ("       %-11s morph %.1f %5.0f Hz: onset %3.0f%%, -6%% %7.1f dB, +4%% %7.1f dB%s\n",
                         params::routingNames[(int) c.routing].toRawUTF8(), c.morph, c.cutoff, onset * 100.0, below, above, ok ? "" : "  <- miss");
        }
        check (predictionMisses == 0, "predicted self-oscillation onset matches audio (misses)", predictionMisses);
    }

    std::printf ("Routing\n");
    {
        auto setRouting = [&] (params::Routing r) { setParam (state, params::routing, (float) r); };

        // Parallel band split: filter 1 LP 300 Hz + filter 2 HP 5 kHz at 50% balance.
        resetAll();
        setParam (state, params::mackOn, 0.0f);
        setRouting (params::Routing::Parallel);
        setParam (state, params::cutoff, 300.0f);
        setParam (state, params::morph, 0.0f);
        setParam (state, params::postCutoff, 5000.0f);
        setParam (state, params::postMorph, 1.0f);
        setParam (state, params::postPoles, 2.0f);
        setParam (state, params::postAmount, 0.5f);
        proc->prepareToPlay (sr, block);
        const double low = db (runSine (100.0, 0.1f, 100) / (0.1 / std::sqrt (2.0)));
        const double mid = db (runSine (1500.0, 0.1f, 100) / (0.1 / std::sqrt (2.0)));
        const double high = db (runSine (12000.0, 0.1f, 100) / (0.1 / std::sqrt (2.0)));
        check (std::abs (low) < 3.0, "parallel LP+HP: 100 Hz passes (dB)", low);
        check (std::abs (high) < 3.0, "parallel LP+HP: 12 kHz passes (dB)", high);
        check (mid < -12.0, "parallel LP+HP: 1.5 kHz gap attenuated (dB)", mid);

        // At balance 0, parallel and dirty+clean sound the same as serial with no filter 2.
        auto levelFor = [&] (params::Routing r) {
            resetAll();
            setRouting (r);
            setParam (state, params::mackDrive, 18.0f);
            proc->prepareToPlay (sr, block);
            return db (runSine (700.0, 0.2f, 100));
        };
        const double serial = levelFor (params::Routing::Serial);
        check (std::abs (levelFor (params::Routing::Parallel) - serial) < 0.1, "parallel at 0% matches serial (dB diff)",
               levelFor (params::Routing::Parallel) - serial);
        check (std::abs (levelFor (params::Routing::DirtyClean) - serial) < 0.1, "dirty+clean at 0% matches serial (dB diff)",
               levelFor (params::Routing::DirtyClean) - serial);

        // Dirty + clean: clean side stays clean even with Mackity driven hard.
        auto crestFor = [&] (float balance) {
            resetAll();
            setRouting (params::Routing::DirtyClean);
            setParam (state, params::cutoff, 20000.0f);
            setParam (state, params::postCutoff, 20000.0f);
            setParam (state, params::mackDrive, 40.0f);
            setParam (state, params::postAmount, balance);
            proc->prepareToPlay (sr, block);
            float peak = 0.0f;
            const double rms = runSine (200.0, 0.3f, 100, &peak);
            return peak / rms;
        };
        const double cleanCrest = crestFor (1.0f), dirtyCrest = crestFor (0.0f);
        check (std::abs (cleanCrest - std::sqrt (2.0)) < 0.05, "dirty+clean, clean only: sine shape kept (crest)", cleanCrest);
        check (dirtyCrest < 1.25, "dirty+clean, dirty only: +40 dB clips (crest)", dirtyCrest);

        // Switching routing mid-stream doesn't click.
        resetAll();
        setParam (state, params::postAmount, 0.5f);
        setParam (state, params::cutoff, 20000.0f);
        setParam (state, params::postCutoff, 20000.0f);
        proc->prepareToPlay (sr, block);
        double maxStep = 0.0, last = 0.0;
        long n = 0;
        for (int b = 0; b < 300; ++b)
        {
            if (b % 50 == 25)
                setRouting ((params::Routing) ((b / 50) % 3));
            for (int i = 0; i < block; ++i, ++n)
            {
                const float x = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 100.0 * (double) n / sr);
                buffer.setSample (0, i, x);
                buffer.setSample (1, i, x);
            }
            proc->processBlock (buffer, midi);
            for (int i = 0; i < block; ++i)
            {
                const double v = buffer.getSample (0, i);
                if (b > 10)
                    maxStep = std::max (maxStep, std::abs (v - last));
                last = v;
            }
        }
        check (maxStep < 0.02, "routing switches are click-free (max sample step)", maxStep);
    }

    std::printf ("LFO filter selection\n");
    {
        auto spans = [&] (params::LfoFilter which, params::LfoTarget what) {
            resetAll();
            setParam (state, params::lfoDepth, 1.0f);
            setParam (state, params::lfoSync, 0.0f);
            setParam (state, params::lfoRate, 4.0f);
            setParam (state, params::lfoTarget, (float) what);
            setParam (state, params::lfoFilter, (float) which);
            setParam (state, params::morph, 0.5f);
            setParam (state, params::postMorph, 0.5f);
            setParam (state, params::postCutoff, 1000.0f); // same start as filter 1, below the 20 kHz ceiling
            proc->prepareToPlay (sr, block);
            float c1lo = 1e9f, c1hi = 0, c2lo = 1e9f, c2hi = 0, m1lo = 1, m1hi = 0, m2lo = 1, m2hi = 0;
            for (int b = 0; b < 60; ++b)
            {
                runBlock();
                c1lo = std::min (c1lo, proc->live.cutoffHz.load()); c1hi = std::max (c1hi, proc->live.cutoffHz.load());
                c2lo = std::min (c2lo, proc->live.postCutoffHz.load()); c2hi = std::max (c2hi, proc->live.postCutoffHz.load());
                m1lo = std::min (m1lo, proc->live.morph.load()); m1hi = std::max (m1hi, proc->live.morph.load());
                m2lo = std::min (m2lo, proc->live.postMorph.load()); m2hi = std::max (m2hi, proc->live.postMorph.load());
            }
            return std::array<double, 4> { c1hi / c1lo, c2hi / c2lo, m1hi - m1lo, m2hi - m2lo };
        };
        auto f1 = spans (params::LfoFilter::Filter1, params::LfoTarget::Cutoff);
        check (f1[0] > 10.0 && f1[1] < 1.01, "Filter 1: only filter 1 cutoff moves (f1 ratio)", f1[0]);
        auto f2 = spans (params::LfoFilter::Filter2, params::LfoTarget::Cutoff);
        check (f2[1] > 10.0 && f2[0] < 1.01, "Filter 2: only filter 2 cutoff moves (f2 ratio)", f2[1]);
        auto both = spans (params::LfoFilter::Both, params::LfoTarget::Cutoff);
        check (both[0] > 10.0 && std::abs (both[0] - both[1]) < 0.01 * both[0], "Both: cutoffs move by the same ratio", both[1]);
        auto m2 = spans (params::LfoFilter::Filter2, params::LfoTarget::Morph);
        check (m2[3] > 0.9 && m2[2] < 0.001, "Filter 2 morph: only filter 2 morph moves (span)", m2[3]);
        auto mb = spans (params::LfoFilter::Both, params::LfoTarget::Morph);
        check (mb[2] > 0.9 && std::abs (mb[2] - mb[3]) < 0.001, "Both morph: same span on both filters", mb[3]);
    }

    std::printf ("LFO retrigger\n");
    {
        // Runs one block of silence with an optional burst from `burstAt` to the end of the block,
        // and an optional MIDI note-on at `noteAt`. Returns the LFO phase at the end of the block.
        auto runTrigBlock = [&] (int burstAt, float burstAmp, int noteAt) {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    buffer.setSample (ch, i, burstAt >= 0 && i >= burstAt ? burstAmp * (i % 2 ? 1.0f : -1.0f) : 0.0f);
            midi.clear();
            if (noteAt >= 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), noteAt);
            proc->processBlock (buffer, midi);
            midi.clear();
            host.ppq += block / sr * host.bpm / 60.0;
            return (double) proc->live.lfoPhase.load();
        };
        auto setup = [&] (params::LfoRetrig mode, bool sync) {
            resetAll();
            setParam (state, params::lfoDepth, 1.0f);
            setParam (state, params::lfoSync, sync ? 1.0f : 0.0f);
            setParam (state, params::lfoRate, 1.0f);
            setParam (state, params::lfoRetrig, (float) mode);
            setParam (state, params::lfoThreshold, -24.0f);
            proc->prepareToPlay (sr, block);
            for (int b = 0; b < 37; ++b) // let the phase drift somewhere arbitrary
                runTrigBlock (-1, 0.0f, -1);
        };
        // The rate actually in use: 1 Hz through the knob's log scale isn't exactly 1.0 on every platform.
        auto inc = [&] { return (double) state.getRawParameterValue (params::lfoRate)->load() / sr; };
        const double phaseTol = 1.0e-6; // a twentieth of a sample at 1 Hz

        setup (params::LfoRetrig::Transient, false);
        auto count0 = proc->live.retrigCount.load();
        double ph = runTrigBlock (100, 0.5f, -1);
        check (std::abs (ph - (block - 100) * inc()) < phaseTol && proc->live.retrigCount.load() == count0 + 1,
               "transient restarts the LFO at the burst (phase)", ph);

        // Held loud: no more triggers. Silence, then a new hit: triggers again.
        for (int b = 0; b < 20; ++b)
            runTrigBlock (0, 0.5f, -1);
        check (proc->live.retrigCount.load() == count0 + 1, "sustained input doesn't retrigger (count)", proc->live.retrigCount.load() - count0);
        for (int b = 0; b < 30; ++b)
            runTrigBlock (-1, 0.0f, -1);
        ph = runTrigBlock (300, 0.5f, -1);
        check (std::abs (ph - (block - 300) * inc()) < phaseTol && proc->live.retrigCount.load() == count0 + 2,
               "re-arms after the level drops (phase)", ph);

        // Below the threshold (-24 dB = 0.063): no trigger.
        for (int b = 0; b < 30; ++b)
            runTrigBlock (-1, 0.0f, -1);
        runTrigBlock (100, 0.04f, -1);
        check (proc->live.retrigCount.load() == count0 + 2, "input below threshold doesn't trigger (count)", proc->live.retrigCount.load() - count0);

        // MIDI notes don't count in Transient mode.
        runTrigBlock (-1, 0.0f, 50);
        check (proc->live.retrigCount.load() == count0 + 2, "transient mode ignores MIDI (count)", proc->live.retrigCount.load() - count0);

        setup (params::LfoRetrig::Midi, false);
        count0 = proc->live.retrigCount.load();
        ph = runTrigBlock (-1, 0.0f, 200);
        check (std::abs (ph - (block - 200) * inc()) < phaseTol && proc->live.retrigCount.load() == count0 + 1,
               "MIDI note-on restarts the LFO, sample accurate (phase)", ph);
        runTrigBlock (0, 0.5f, -1);
        check (proc->live.retrigCount.load() == count0 + 1, "MIDI mode ignores audio transients (count)", proc->live.retrigCount.load() - count0);

        setup (params::LfoRetrig::Free, false);
        count0 = proc->live.retrigCount.load();
        const double before = proc->live.lfoPhase.load();
        ph = runTrigBlock (100, 0.5f, 100);
        const double expectedFree = std::fmod (before + block * inc(), 1.0);
        check (std::abs (ph - expectedFree) < 1e-6 && proc->live.retrigCount.load() == count0, "Free mode ignores hits and notes (phase error)",
               std::abs (ph - expectedFree));

        // Synced + retrigger: the host bar no longer sets the phase; the rate is still tempo-synced.
        setup (params::LfoRetrig::Midi, true);
        host.ppq = 10.4;
        ph = runTrigBlock (-1, 0.0f, 80);
        const double syncInc = (host.bpm / 60.0) / zm::syncDivisions[(size_t) zm::defaultSyncDivision].quarterNotes / sr;
        check (std::abs (ph - (block - 80) * syncInc) < phaseTol, "synced: MIDI retrigger overrides bar lock (phase)", ph);
        ph = runTrigBlock (-1, 0.0f, -1);
        check (std::abs (ph - (2 * block - 80) * syncInc) < phaseTol, "synced: runs at the tempo rate after the trigger", ph);
        resetAll();
    }

    std::printf ("LFO on/off\n");
    {
        resetAll();
        setParam (state, params::lfoDepth, 1.0f);
        setParam (state, params::lfoSync, 0.0f);
        setParam (state, params::lfoRate, 4.0f);
        setParam (state, params::lfoTarget, (float) params::LfoTarget::Cutoff);
        auto span = [&] {
            float lo = 1e9f, hi = 0.0f;
            for (int b = 0; b < 60; ++b)
            {
                runBlock();
                lo = std::min (lo, proc->live.cutoffHz.load());
                hi = std::max (hi, proc->live.cutoffHz.load());
            }
            return hi / lo;
        };
        const float onSpan = span();
        setParam (state, params::lfoOn, 0.0f);
        for (int b = 0; b < 40; ++b) // fade out
            runBlock();
        const float offSpan = span();
        check (onSpan > 10.0f && offSpan < 1.001f, "LFO off: no modulation (cutoff ratio)", offSpan);
        check (std::abs (proc->live.cutoffHz.load() - 1000.0f) < 1.0f, "LFO off: cutoff back at the knob (Hz)", proc->live.cutoffHz.load());
        setParam (state, params::lfoOn, 1.0f);
        check (span() > 10.0f, "LFO back on: modulation resumes (ratio)", onSpan);

        resetAll();
    }

    std::printf ("Filter link\n");
    {
        resetAll();
        setParam (state, params::cutoff, 2345.0f);
        setParam (state, params::morph, 0.73f);
        setParam (state, params::poles, 3.4f);
        setParam (state, params::postCutoff, 300.0f);
        setParam (state, params::postMorph, 0.1f);
        setParam (state, params::postPoles, 1.0f);
        setParam (state, params::filterLink, 1.0f);
        for (int b = 0; b < 30; ++b)
            runBlock();
        check (std::abs (proc->live.postCutoffHz.load() - 2345.0f) < 2.0f && std::abs (proc->live.postMorph.load() - 0.73f) < 0.002f
                   && std::abs (proc->live.postPoles.load() - 3.4f) < 0.011f,
               "linked: filter 2 uses filter 1's cutoff, morph and poles", proc->live.postCutoffHz.load());

        setParam (state, params::cutoff, 500.0f);
        for (int b = 0; b < 30; ++b)
            runBlock();
        check (std::abs (proc->live.postCutoffHz.load() - 500.0f) < 1.0f, "linked: filter 2 follows filter 1 changes (Hz)", proc->live.postCutoffHz.load());

        // The LFO selection still applies per filter: Filter 1 only leaves filter 2 at the base value.
        setParam (state, params::lfoDepth, 1.0f);
        setParam (state, params::lfoSync, 0.0f);
        setParam (state, params::lfoRate, 4.0f);
        setParam (state, params::lfoFilter, (float) params::LfoFilter::Filter1);
        float lo = 1e9f, hi = 0.0f;
        for (int b = 0; b < 60; ++b)
        {
            runBlock();
            lo = std::min (lo, proc->live.postCutoffHz.load());
            hi = std::max (hi, proc->live.postCutoffHz.load());
        }
        check (hi / lo < 1.01f, "linked + LFO on Filter 1: filter 2 holds the base cutoff (ratio)", hi / lo);

        setParam (state, params::lfoDepth, 0.0f);
        setParam (state, params::filterLink, 0.0f);
        for (int b = 0; b < 30; ++b)
            runBlock();
        check (std::abs (proc->live.postCutoffHz.load() - 300.0f) < 1.0f && std::abs (proc->live.postPoles.load() - 1.0f) < 0.011f,
               "unlinked: filter 2 back to its own settings (Hz)", proc->live.postCutoffHz.load());
        resetAll();
    }

    std::printf ("Oversampling\n");
    {
        auto setOversampling = [&] (int index) {
            setParam (state, params::oversampling, (float) index);
            for (int b = 0; b < 4; ++b) // let the fade-out finish so the switch happens
                runBlock();
        };

        // Latency per setting.
        resetAll();
        int latencies[4] = {};
        for (int os = 0; os < 4; ++os)
        {
            setOversampling (os);
            latencies[os] = proc->live.latencySamples.load();
        }
        std::printf ("       latency (samples @ 48 kHz): off %d, 2x %d, 4x %d, 8x %d\n", latencies[0], latencies[1], latencies[2], latencies[3]);
        check (latencies[0] == 0 && latencies[1] > 0 && latencies[3] >= latencies[1], "latency is 0 when off, reported when on", latencies[3]);

        // Records the output for a sine, after letting it settle.
        auto capture = [&] (double hz, float amp, int samples) {
            std::vector<float> out;
            long n = 0;
            const int settleBlocks = 50;
            for (int b = 0; (int) out.size() < samples; ++b)
            {
                for (int i = 0; i < block; ++i, ++n)
                {
                    const float x = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) n / sr);
                    buffer.setSample (0, i, x);
                    buffer.setSample (1, i, x);
                }
                proc->processBlock (buffer, midi);
                if (b >= settleBlocks)
                    for (int i = 0; i < block && (int) out.size() < samples; ++i)
                        out.push_back (buffer.getSample (0, i));
            }
            return out;
        };
        // Level at one frequency (1 s of audio at 48 kHz gives exact 1 Hz bins).
        auto levelAt = [&] (const std::vector<float>& x, double hz) {
            double re = 0.0, im = 0.0;
            for (size_t n = 0; n < x.size(); ++n)
            {
                const double ph = 2.0 * juce::MathConstants<double>::pi * hz * (double) n / sr;
                re += x[n] * std::cos (ph);
                im -= x[n] * std::sin (ph);
            }
            return db (2.0 * std::sqrt (re * re + im * im) / (double) x.size());
        };

        // Aliasing: 15 kHz into Mackity at +30 dB. Harmonics at 45/105 kHz fold to 3/9 kHz at 48 kHz.
        auto aliasFor = [&] (int os) {
            resetAll();
            setParam (state, params::cutoff, 20000.0f);
            setParam (state, params::poles, 1.0f);
            setParam (state, params::mackDrive, 30.0f);
            setOversampling (os);
            const auto out = capture (15000.0, 0.5f, (int) sr);
            const double fundamental = levelAt (out, 15000.0);
            return std::max (levelAt (out, 3000.0), levelAt (out, 9000.0)) - fundamental;
        };
        const double aliasOff = aliasFor (0), alias2x = aliasFor (1), alias4x = aliasFor (2), alias8x = aliasFor (3);
        std::printf ("       worst alias vs 15 kHz fundamental: off %.1f dB, 2x %.1f dB, 4x %.1f dB, 8x %.1f dB\n",
                     aliasOff, alias2x, alias4x, alias8x);
        check (alias8x < aliasOff - 20.0, "8x cuts aliasing by more than 20 dB", aliasOff - alias8x);
        check (alias2x < aliasOff - 6.0, "2x cuts aliasing by more than 6 dB", aliasOff - alias2x);

        // Dry stays aligned with the wet path. At 200 Hz the filters' phase is the same at every
        // setting, while a 49-65 sample misalignment would shift the wet path by 70-100 degrees
        // and pull a 50% mix down by several dB.
        auto mixedLevel = [&] (int os) {
            resetAll();
            setParam (state, params::mackOn, 0.0f);
            setParam (state, params::cutoff, 20000.0f);
            setParam (state, params::poles, 1.0f);
            setParam (state, params::mix, 0.5f);
            setOversampling (os);
            return levelAt (capture (200.0, 0.1f, (int) sr), 200.0);
        };
        const double mixedOff = mixedLevel (0);
        double worstMix = 0.0;
        for (int os = 1; os < 4; ++os)
            worstMix = std::max (worstMix, std::abs (mixedLevel (os) - mixedOff));
        check (worstMix < 0.5, "50% mix at 200 Hz matches across settings (dB, aligned)", worstMix);

        // Dry only (mix 0): output is the input delayed by exactly the reported latency.
        resetAll();
        setParam (state, params::mix, 0.0f);
        setOversampling (3);
        {
            const int lat = proc->live.latencySamples.load();
            std::vector<float> in, out;
            for (int b = 0; b < 40; ++b)
            {
                for (int i = 0; i < block; ++i)
                {
                    const float x = rng.nextFloat() - 0.5f;
                    buffer.setSample (0, i, x);
                    buffer.setSample (1, i, x);
                    in.push_back (x);
                }
                proc->processBlock (buffer, midi);
                for (int i = 0; i < block; ++i)
                    out.push_back (buffer.getSample (0, i));
            }
            double err = 0.0;
            for (size_t n = (size_t) lat + 10000; n < out.size(); ++n) // after the mix smoothing settles
                err = std::max (err, (double) std::abs (out[n] - in[n - (size_t) lat]));
            check (err < 1e-5, "dry path delayed by exactly the reported latency (max error)", err);
        }

        // Speed: 10 s of audio at 8x, all features on.
        resetAll();
        setParam (state, params::routing, (float) params::Routing::Parallel);
        setParam (state, params::postAmount, 0.5f);
        setParam (state, params::feedback, 0.5f);
        setParam (state, params::lfoDepth, 0.5f);
        setParam (state, params::poles, 4.0f);
        setParam (state, params::postPoles, 4.0f);
        setOversampling (3);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const int blocks10s = (int) (10.0 * sr / block);
        for (int b = 0; b < blocks10s; ++b)
            runBlock();
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::printf ("       8x, everything on: 10 s of stereo audio in %.0f ms (%.1f%% of one core)\n", ms, ms / 100.0);
        check (ms < 10000.0 * 0.5, "8x runs well under real time", ms / 100.0);
    }

    std::printf ("Presets\n");
    {
        resetAll();
        auto& pm = proc->presets;
        const auto folder = outDir.getChildFile ("test-presets"); // never the user's real folder
        folder.deleteRecursively();
        pm.setFolder (folder);
        auto value = [&] (const char* id) { return state.getRawParameterValue (id)->load(); };

        pm.loadDefault();
        check (! pm.isModified() && pm.getCurrentName() == "Default", "starts at Default, unmodified", 0);

        setParam (state, params::cutoff, 2500.0f);
        setParam (state, params::morph, 0.7f);
        setParam (state, params::routing, (float) params::Routing::Parallel);
        setParam (state, params::lfoTarget, (float) params::LfoTarget::Feedback);
        setParam (state, params::oversampling, 3.0f);
        check (pm.isModified(), "changing a setting marks the preset modified", 0);

        check (pm.savePreset ("Bass/Grind: 1"), "save a preset (name has illegal characters)", 0);
        const auto names = pm.getPresetNames();
        check (names.size() == 1 && ! names[0].containsAnyOf ("/:"), "saved with a safe file name: " + names[0], names.size());
        check (pm.getCurrentName() == names[0] && ! pm.isModified(), "current preset is the saved one, unmodified", 0);

        setParam (state, params::cutoff, 300.0f);
        setParam (state, params::morph, 0.0f);
        setParam (state, params::routing, 0.0f);
        setParam (state, params::oversampling, 0.0f);
        check (pm.loadPreset (names[0]), "load it back", 0);
        check (std::abs (value (params::cutoff) - 2500.0f) < 1.0f && std::abs (value (params::morph) - 0.7f) < 0.002f
                   && (int) value (params::routing) == (int) params::Routing::Parallel
                   && (int) value (params::lfoTarget) == (int) params::LfoTarget::Feedback,
               "all settings restored", value (params::cutoff));
        check ((int) value (params::oversampling) == 0, "oversampling left alone by presets", value (params::oversampling));
        check (! pm.isModified(), "unmodified right after loading", 0);

        pm.savePreset ("Another");
        pm.loadPreset ("Another");
        pm.loadNext();
        const bool nextOk = pm.getCurrentName() == names[0];
        pm.loadNext();
        const bool wrapOk = pm.getCurrentName() == "Another";
        pm.loadPrevious();
        check (nextOk && wrapOk && pm.getCurrentName() == names[0], "next / previous step through and wrap", 0);

        // A preset missing settings (e.g. from another version): missing ones go to defaults.
        folder.getChildFile ("Partial.zmpreset")
            .replaceWithText ("<ZMackityPreset version=\"1\"><PARAM id=\"cutoff\" value=\"500\"/></ZMackityPreset>");
        setParam (state, params::morph, 0.9f);
        pm.loadPreset ("Partial");
        check (std::abs (value (params::cutoff) - 500.0f) < 1.0f && value (params::morph) == 0.0f,
               "partial preset: given values set, missing ones default", value (params::morph));
        check (! pm.loadPreset ("Does Not Exist") && pm.getCurrentName() == "Partial", "missing preset fails safely", 0);

        // Session save/restore keeps the preset name and the settings.
        pm.loadPreset ("Another");
        juce::MemoryBlock session;
        proc->getStateInformation (session);
        std::unique_ptr<ZMackityProcessor> restored (dynamic_cast<ZMackityProcessor*> (createPluginFilter()));
        restored->setStateInformation (session.getData(), (int) session.getSize());
        check (restored->presets.getCurrentName() == "Another" && ! restored->presets.isModified()
                   && std::abs (restored->apvts.getRawParameterValue (params::cutoff)->load() - value (params::cutoff)) < 0.01f,
               "DAW session restores preset name and settings", 0);

        check (pm.deletePreset ("Another") && ! pm.presetExists ("Another") && pm.getCurrentName().isEmpty(),
               "delete current preset: file gone, settings kept as Untitled", 0);
        check (! pm.savePreset ("Default") && ! pm.savePreset ("   "), "can't save over Default or with an empty name", 0);
        folder.deleteRecursively();
        resetAll();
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

        // One snapshot per routing mode, with a band-split setup so both filters show.
        setParam (state, params::cutoff, 400.0f);
        setParam (state, params::morph, 0.0f);
        setParam (state, params::lfoDepth, 0.3f);
        setParam (state, params::lfoTarget, (float) params::LfoTarget::Cutoff);
        setParam (state, params::lfoFilter, (float) params::LfoFilter::Both);
        setParam (state, params::postCutoff, 4000.0f);
        setParam (state, params::postMorph, 1.0f);
        setParam (state, params::postAmount, 0.5f);
        const char* modeFiles[] = { "snapshot-serial.png", "snapshot-parallel.png", "snapshot-dirtyclean.png" };
        editor->setSize (960, 820);
        for (int mode = 0; mode < 3; ++mode)
        {
            setParam (state, params::routing, (float) mode);
            if (mode == 2) // show the Feedback target on the last one
            {
                setParam (state, params::lfoTarget, (float) params::LfoTarget::Feedback);
                setParam (state, params::lfoDepth, 0.6f);
            }
            for (int b = 0; b < 10; ++b)
                runBlock();
            if (auto* ed = dynamic_cast<ZMackityEditor*> (editor.get()))
                ed->refreshFromParameters();
            auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile (modeFiles[mode]);
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
            check (out.getStatus().wasOk(), "wrote " + file.getFullPathName(), mode);
        }
        // Filter 2 linked to filter 1.
        {
            setParam (state, params::routing, (float) params::Routing::Serial);
            setParam (state, params::filterLink, 1.0f);
            for (int b = 0; b < 40; ++b)
                runBlock();
            if (auto* ed = dynamic_cast<ZMackityEditor*> (editor.get()))
                ed->refreshFromParameters();
            auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            const auto file = outDir.getChildFile ("snapshot-linked.png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
            check (out.getStatus().wasOk(), "wrote " + file.getFullPathName(), 0);
            setParam (state, params::filterLink, 0.0f);
        }
        // The save dialog, drawn inside the window.
        for (auto* child : editor->getChildren())
            if (auto* dialog = dynamic_cast<ui::Dialog*> (child))
            {
                dialog->show ("Save preset", "Name for this preset:", true, "Acid Wobble", "Save", [] (bool, juce::String) {});
                auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
                const auto file = outDir.getChildFile ("snapshot-save-dialog.png");
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat().writeImageToStream (image, out);
                check (out.getStatus().wasOk(), "wrote " + file.getFullPathName(), 0);
                dialog->setVisible (false);
            }
        proc->editorBeingDeleted (editor.get());
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
