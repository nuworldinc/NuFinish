#include "EngineSlot.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>

namespace nufinish
{
namespace
{
// One IIR stage (bell or low shelf) over the whole buffer — the same
// proven JUCE dsp path the match EQ uses.
void applyBellOrShelf (juce::AudioBuffer<float>& buf, double sr, double freq, double q,
                       double gainDb, bool lowShelf)
{
    if (std::abs (gainDb) < 0.05 || buf.getNumSamples() == 0) return;
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, buf.getNumSamples()),
                                  (juce::uint32) juce::jmax (1, buf.getNumChannels()) };
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                   juce::dsp::IIR::Coefficients<float>> filter;
    if (lowShelf)
        *filter.state = *juce::dsp::IIR::Coefficients<float>::makeLowShelf (
            sr, (float) freq, (float) q, juce::Decibels::decibelsToGain ((float) gainDb));
    else
        *filter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (
            sr, (float) freq, (float) q, juce::Decibels::decibelsToGain ((float) gainDb));
    filter.prepare (spec);
    juce::dsp::AudioBlock<float> block (buf);
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    filter.process (ctx);
}

// Scale the side signal by a gain (stereo only).
void scaleSide (juce::AudioBuffer<float>& buf, double sideGain)
{
    if (buf.getNumChannels() < 2) return;
    auto* L = buf.getWritePointer (0);
    auto* R = buf.getWritePointer (1);
    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        const double m = 0.5 * (L[i] + R[i]);
        const double s = 0.5 * (L[i] - R[i]) * sideGain;
        L[i] = (float) (m + s);
        R[i] = (float) (m - s);
    }
}

// Gentle expansion relief for an over-crushed candidate: a slow
// envelope follower lifts louder moments by up to capDb — the in-chain
// equivalent of easing the limiter drive. Never invents content; it
// only gives back air the crush took away, and only a little.
void applyRelief (juce::AudioBuffer<float>& buf, double sr, double capDb)
{
    const int n = buf.getNumSamples(), chans = buf.getNumChannels();
    if (n == 0) return;
    const double attack  = std::exp (-1.0 / (0.010 * sr));  // 10 ms
    const double release = std::exp (-1.0 / (0.240 * sr));  // 240 ms
    double env = 0.0;
    for (int i = 0; i < n; ++i)
    {
        double peak = 0.0;
        for (int c = 0; c < chans; ++c)
            peak = juce::jmax (peak, (double) std::abs (buf.getReadPointer (c)[i]));
        env = peak > env ? attack * env + (1.0 - attack) * peak
                         : release * env + (1.0 - release) * peak;
        const double envDb = juce::Decibels::gainToDecibels (env, -80.0);
        // Relief grows with level above -30 dBFS, capped.
        const double t = juce::jlimit (0.0, 1.0, (envDb + 30.0) / 24.0);
        const double g = juce::Decibels::decibelsToGain (capDb * t * t);
        for (int c = 0; c < chans; ++c)
            buf.getWritePointer (c)[i] = (float) (buf.getReadPointer (c)[i] * g);
    }
}

juce::String signedDb (double v)
{
    return (v < 0.0 ? juce::String::charToString ((juce::juce_wchar) 0x2212) : "+")
         + juce::String (std::abs (v), 1) + " dB";
}
} // namespace

DukeReport runDukePass (juce::AudioBuffer<float>& candidate, double sampleRate)
{
    DukeReport rep;
    rep.before = analyseTrack (candidate, sampleRate);
    rep.after = rep.before;

    // Silence / near-silence: Duke never fires. (Bench check f.)
    if (! rep.before.valid || rep.before.silent || rep.before.rmsDbfs < duke::kSilenceRmsDbfs)
    {
        rep.skippedSilent = true;
        return rep;
    }
    rep.listened = true;

    // IMPORTANT: TrackAnalysis.bandDb is each band's SHARE of total
    // band energy, and the bands have very different widths — a
    // spectrally flat track reads ~9 dB hotter in the 4-8 kHz band
    // than in the 500-1k band on shares alone. Duke judges DENSITY
    // (share per Hz), which is what an ear actually hears as balance.
    std::array<double, kNumBands> d {};
    for (int i = 0; i < kNumBands; ++i)
        d[(size_t) i] = rep.before.bandDb[(size_t) i]
                      - 10.0 * std::log10 (kBandEdges[i + 1] - kBandEdges[i]);
    const double mids   = 0.5 * (d[4] + d[5]);            // 500 Hz - 2 kHz
    const double lows   = 0.5 * (d[0] + d[1]);            // 20 - 120 Hz
    double allMean = 0.0;
    for (double v : d) allMean += v;
    allMean /= kNumBands;

    bool topTouched = false;

    // Post-move verification on an ABSOLUTE basis (Fix pass #4, R5):
    // after a top-end bell, re-measure the ABSOLUTE level of the
    // narrow band the bell is aimed at (share densities renormalise
    // and can hide a real move — Duke's re-bench). If the bell
    // delivered less than half its announced cut there — its skirt
    // missed the energy — top it up ONCE at the same centre, keeping
    // the total inside the cap, and correct the announced amount so
    // the report stays honest.
    auto verifyTopMove = [&] (DukeMove& m, double centreHz, double q,
                              double loHz, double hiHz, double capDb, double absBeforeDb) {
        const double drop = absBeforeDb - absoluteBandDb (candidate, sampleRate, loHz, hiHz);
        const double announced = std::abs (m.amountDb);
        if (drop >= 0.5 * announced || announced <= 0.05) return;
        const double topUp = juce::jmin (announced - drop, capDb - announced);
        if (topUp <= 0.05) return;
        applyBellOrShelf (candidate, sampleRate, centreHz, q, -topUp, false);
        m.amountDb -= topUp;
    };

    // -- Harshness: presence band (4-8 kHz, band 7) vs the mids. ------
    {
        const double excess = d[7] - mids;
        if (excess > duke::kHarshExcessDb)
        {
            const double cut = -juce::jmin (duke::kHarshCapDb, juce::jmax (0.8, excess - 1.5));
            const double absBefore = absoluteBandDb (candidate, sampleRate, 4200.0, 6200.0);
            applyBellOrShelf (candidate, sampleRate, 5000.0, 1.0, cut, false);
            DukeMove m; m.id = "harshness"; m.amountDb = cut; m.freqHz = 5000.0;
            verifyTopMove (m, 5000.0, 1.0, 4200.0, 6200.0, duke::kHarshCapDb, absBefore);
            m.line = "Duke eased the harshness: " + signedDb (m.amountDb) + " at 5 kHz";
            rep.moves.push_back (m);
            topTouched = true;
        }
    }
    // -- Sibilance: 8-16 kHz (band 8) spiking over 2-4 kHz (band 6). ---
    // Bell retuned (fix pass #4, R5): centre 10 kHz / Q 1.0 — sibilant
    // energy clusters around 9-11 kHz, and the old 8.5 kHz / Q 1.2
    // bell's skirt only partially reached a 10.5 kHz tone (Duke's
    // re-bench could not verify the move at its tone at all).
    {
        const double excess = d[8] - d[6];
        if (excess > duke::kSibExcessDb)
        {
            const double cut = -juce::jmin (duke::kSibCapDb, juce::jmax (0.8, excess - 2.0));
            const double absBefore = absoluteBandDb (candidate, sampleRate, 9000.0, 11000.0);
            applyBellOrShelf (candidate, sampleRate, 10000.0, 1.0, cut, false);
            DukeMove m; m.id = "sibilance"; m.amountDb = cut; m.freqHz = 10000.0;
            verifyTopMove (m, 10000.0, 1.0, 9000.0, 11000.0, duke::kSibCapDb, absBefore);
            m.line = "Duke softened the sibilance: " + signedDb (m.amountDb) + " at 10 kHz";
            rep.moves.push_back (m);
            topTouched = true;
        }
    }
    if (! topTouched)
        rep.lines.add ("Duke left the top end alone");

    // -- Low-mid mud: a LOCAL BULGE, not the spectral slope. ------------
    // RECALIBRATED (fix pass #4, R1). The old test — 120-500 Hz density
    // vs the mids, +2.5 dB — fired at the full cap on 6 of 7 non-silent
    // probes in Duke's re-bench, including clean-ish material: real
    // programme energy falls roughly 3 dB per octave with frequency,
    // so the low-mids legitimately sit several dB over the mids on a
    // per-Hz basis. That is the track's SLOPE, not mud. Mud is a local
    // bulge ABOVE the slope, so Duke now draws the slope line in
    // log-frequency between the two neighbouring anchors (60-120 Hz
    // below, 500-1k above) and judges how far the 120-500 Hz densities
    // sit above THAT line. A smooth slope (pink noise, a dark mix, a
    // bright mix) reads ~0 dB of bulge at any overall tilt; a genuine
    // low-mid pile-up reads its true excess. (Bench calibration:
    // spectrally smooth pink noise reads a bulge of ~0.5 dB; a
    // deliberate +6 dB bell at 280 Hz reads ~2.9 dB — the bell's own
    // skirt lifts the upper anchor, so the bulge understates the
    // pile-up.) The cut scales with the measured bulge (0.75 x the
    // bulge past a 0.8 dB allowance), capped at -3.0 dB —
    // proportionate, never automatically the cap.
    {
        auto bandCentre = [] (int b) {
            return std::sqrt (kBandEdges[b] * kBandEdges[b + 1]);
        };
        const double span = std::log (bandCentre (4) / bandCentre (1));
        double bulge = 0.0;
        for (int b : { 2, 3 })
        {
            const double f = std::log (bandCentre (b) / bandCentre (1)) / span;
            bulge += d[(size_t) b] - (d[1] + f * (d[4] - d[1]));
        }
        bulge /= 2.0;
        if (bulge > duke::kMudBulgeDb)
        {
            const double cut = -juce::jmin (duke::kMudCapDb, 0.75 * (bulge - 0.8));
            applyBellOrShelf (candidate, sampleRate, 280.0, 1.0, cut, false);
            DukeMove m; m.id = "mud"; m.amountDb = cut; m.freqHz = 280.0;
            m.line = "Duke tightened the low mud: " + signedDb (cut) + " at 280 Hz";
            rep.moves.push_back (m);
        }
    }
    // -- Thin / light: lows far below the track's own average. ---------
    {
        const double deficit = allMean - lows;
        if (deficit > duke::kThinDeficitDb)
        {
            const double lift = juce::jmin (duke::kThinCapDb, juce::jmax (0.8, (deficit - 3.5) * 0.5));
            applyBellOrShelf (candidate, sampleRate, 90.0, 0.7, lift, true);
            DukeMove m; m.id = "weight"; m.amountDb = lift; m.freqHz = 90.0;
            m.line = "Duke added a little low weight: " + signedDb (lift) + " at 90 Hz";
            rep.moves.push_back (m);
        }
    }
    // -- Width: genuinely over-wide only; collapsed is left alone. -----
    if (candidate.getNumChannels() >= 2)
    {
        if (rep.before.widthDb > duke::kWideCeilingDb)
        {
            const double trimDb = -juce::jmin (duke::kWideCapDb,
                                               rep.before.widthDb - duke::kWideTargetDb);
            scaleSide (candidate, juce::Decibels::decibelsToGain (trimDb));
            DukeMove m; m.id = "width"; m.amountDb = trimDb; m.freqHz = 0.0;
            m.line = "Duke pulled the width in: side " + signedDb (trimDb);
            rep.moves.push_back (m);
        }
        else if (rep.before.widthDb < -25.0 && rep.before.correlation > 0.995)
        {
            rep.lines.add ("Duke left the width alone (near-mono record)");
        }
    }
    // -- Dynamics: crest below the sane floor = over-crushed. ----------
    if (rep.before.crestDb < duke::kCrestFloorDb && rep.before.crestDb > 0.5)
    {
        applyRelief (candidate, sampleRate, duke::kReliefCapDb);
        DukeMove m; m.id = "dynamics"; m.amountDb = duke::kReliefCapDb; m.freqHz = 0.0;
        m.line = "Duke gave the dynamics some air (crest was "
               + juce::String (rep.before.crestDb, 1) + " dB)";
        rep.moves.push_back (m);
    }

    rep.after = analyseTrack (candidate, sampleRate);

    // Announced lines: applied moves first (in the order applied),
    // then the "left alone" notes gathered along the way.
    juce::StringArray moveLines;
    for (const auto& m : rep.moves) moveLines.add (m.line);
    if (rep.moves.empty())
    {
        rep.lines.clear();
        rep.lines.add ("Duke listened \u2014 nothing needed touching.");
    }
    else
    {
        juce::StringArray all;
        all.addArray (moveLines);
        all.addArray (rep.lines);
        rep.lines = all;
    }
    return rep;
}
} // namespace nufinish
