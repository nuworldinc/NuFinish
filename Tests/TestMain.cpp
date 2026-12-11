//==============================================================================
/** NuFinishTest — Duke's bench harness (console, headless).

    1. Synthesizes a user track and a reference with KNOWN different
       tone / loudness / width / dynamics (Tests/Synth.h).
    2. Runs analysis + master at GENTLE / BALANCED / STRONG and asserts
       the match distance to the reference moves monotonically
       (Gentle >= Balanced >= Strong distance-after, each no worse
       than the distance before).
    3. Exports both targets and re-measures them: streaming LUFS within
       +/-0.5 LU of -14, true peak under -1.0 dBTP; CD is 44.1 kHz /
       16-bit with true peak under -0.3 dBTP. CD loudness-vs-target and
       both ceilings are also asserted at EVERY strength (Duke's blind
       spot: the STRONG CD miss used to pass silently).
    3b. High-crest (~25 dB) transient fixture: loudness must REACH -14
       LUFS via limiter drive, and the written files must measure
       at/under both ceilings on an independent in-harness sinc
       true-peak meter (the external-style check, Duke D1/D2).
    3c. Duke-style pair (dark/narrow/dynamic user, bright/wide/tight
       reference), core only: per-axis no-regression assertions —
       tonal bands, width (closing monotonically with strength),
       crest, weight — plus report-wording honesty (no negative
       "closer", Duke D4/D5/D6).
    4. A/B loudness-match check: the original, gain-compensated to the
       master's loudness, re-measures within +/-0.3 LU of the master.
    5. Decode checks: WAV, AIFF, FLAC, MP3 and OGG fixtures (generated
       with ffmpeg into the fixture dir passed as argv[1]); M4A is
       attempted and its status reported honestly (expected: not
       readable with JUCE built-in formats on this platform). A real
       MP3 from the workspace (argv[2], optional, read-only) must also
       decode.
    6. The user's original file checksum must be identical before and
       after mastering (the dry copy stays bit-clean).

    Exit code 0 = all hard checks pass. */
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/Engine/AudioFileIO.h"
#include "../Source/Engine/Analysis.h"
#include "../Source/Engine/MatchEngine.h"
#include "../Source/Engine/EngineSlot.h"
#include "Synth.h"
#include <cstdio>
#include <cstring>

// Per-Hz band density from a TrackAnalysis (what Duke judges).
static double bandDensity (const nufinish::TrackAnalysis& a, int band)
{
    return a.bandDb[(size_t) band]
         - 10.0 * std::log10 (nufinish::kBandEdges[band + 1] - nufinish::kBandEdges[band]);
}

// Known harshness defect, exactly as briefed: a +6 dB presence-band
// boost (bell at 5 kHz, Q 1.0 — the same filter family Duke cuts with).
static void addHarshnessBench (juce::AudioBuffer<float>& buf, double sr)
{
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, buf.getNumSamples()),
                                  (juce::uint32) juce::jmax (1, buf.getNumChannels()) };
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                   juce::dsp::IIR::Coefficients<float>> filter;
    *filter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (
        sr, 5000.0f, 1.0f, juce::Decibels::decibelsToGain (6.0f));
    filter.prepare (spec);
    juce::dsp::AudioBlock<float> block (buf);
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    filter.process (ctx);
}

// Independent "external-style" true-peak meter for the harness ONLY:
// 8x polyphase windowed-sinc (Kaiser beta 5.0, 21-sample span,
// per-phase DC-normalised) written separately from the engine's
// estimator — the in-bench stand-in for Duke's ffmpeg/scipy meter, so
// ceiling assertions are not the engine grading its own homework.
static double sincTruePeakDb (const juce::AudioBuffer<float>& audio)
{
    auto i0 = [] (double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 24; ++k) { term *= (x * x) / (4.0 * k * k); sum += term; }
        return sum;
    };
    constexpr int phases = 8, half = 10;
    static double w[phases][2 * half + 1];
    static bool built = false;
    if (! built)
    {
        built = true;
        constexpr double beta = 5.0;
        const double i0b = i0 (beta);
        for (int f = 0; f < phases; ++f)
        {
            double sum = 0.0;
            for (int m = -half; m <= half; ++m)
            {
                const double pos = m - (double) f / phases;
                const double sinc = std::abs (pos) < 1.0e-9 ? 1.0
                                    : std::sin (juce::MathConstants<double>::pi * pos)
                                          / (juce::MathConstants<double>::pi * pos);
                const double r = (double) (m * phases - f) / (double) ((2 * half * phases) / 2);
                const double win = i0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / i0b;
                w[f][m + half] = sinc * win;
                sum += w[f][m + half];
            }
            for (int m = 0; m < 2 * half + 1; ++m) w[f][m] /= sum;
        }
    }
    double samplePeak = 0.0;
    const int n = audio.getNumSamples();
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        const auto* d = audio.getReadPointer (c);
        for (int i = 0; i < n; ++i) samplePeak = juce::jmax (samplePeak, (double) std::abs (d[i]));
    }
    if (samplePeak <= 0.0) return -180.0;
    double peak = samplePeak;
    const double thr = 0.65 * samplePeak;
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        const auto* d = audio.getReadPointer (c);
        for (int i = 0; i + 1 < n; ++i)
        {
            if (juce::jmax (std::abs (d[i]), std::abs (d[i + 1])) <= thr) continue;
            for (int f = 1; f < phases; ++f)
            {
                double v = 0.0;
                for (int m = -half; m <= half; ++m)
                    v += w[f][m + half] * d[juce::jlimit (0, n - 1, i + m)];
                peak = juce::jmax (peak, std::abs (v));
            }
        }
    }
    return peak > 1.0e-9 ? 20.0 * std::log10 (peak) : -180.0;
}

// ABSOLUTE band level (dB, mean band power per FFT block, NOT share-
// normalised) — the R5 yardstick: shares renormalise when other bands
// move, so only an absolute measure can prove a cut landed.
static double absoluteBandDb (const juce::AudioBuffer<float>& audio, double sr, double loHz, double hiHz)
{
    const int n = audio.getNumSamples();
    if (n == 0) return -180.0;
    constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    juce::dsp::FFT fft (fftOrder);
    juce::dsp::WindowingFunction<float> window (fftSize, juce::dsp::WindowingFunction<float>::hann);
    std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);
    const int lo = juce::jmax (1, (int) std::ceil (loHz * fftSize / sr));
    const int hi = juce::jmin (fftSize / 2 - 1, (int) std::floor (hiHz * fftSize / sr));
    double power = 0.0;
    int blocks = 0;
    for (int start = 0; start + fftSize <= n; start += fftSize / 2)
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        for (int i = 0; i < fftSize; ++i)
        {
            const double m = audio.getNumChannels() > 1
                ? 0.5 * (audio.getReadPointer (0)[start + i] + audio.getReadPointer (1)[start + i])
                : audio.getReadPointer (0)[start + i];
            fftData[(size_t) i] = (float) m;
        }
        window.multiplyWithWindowingTable (fftData.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());
        double p = 0.0;
        for (int k = lo; k <= hi; ++k) p += (double) fftData[(size_t) k] * fftData[(size_t) k];
        power += p;
        ++blocks;
    }
    if (blocks == 0) return -180.0;
    return 10.0 * std::log10 (juce::jmax (power / blocks, 1.0e-12));
}

// Low-mid BULGE above the track's own spectral slope (R1 yardstick):
// the 120-500 Hz densities minus their log-frequency interpolation
// between the neighbouring anchors (60-120 Hz and 500-1k).
static double mudBulgeDb (const nufinish::TrackAnalysis& a)
{
    auto dens = [&a] (int b) {
        return a.bandDb[(size_t) b]
             - 10.0 * std::log10 (nufinish::kBandEdges[b + 1] - nufinish::kBandEdges[b]);
    };
    auto centre = [] (int b) {
        return std::sqrt (nufinish::kBandEdges[b] * nufinish::kBandEdges[b + 1]);
    };
    const double dLo = dens (1), dHi = dens (4);
    double bulge = 0.0;
    for (int b : { 2, 3 })
    {
        const double f = std::log (centre (b) / centre (1)) / std::log (centre (4) / centre (1));
        bulge += dens (b) - (dLo + f * (dHi - dLo));
    }
    return bulge / 2.0;
}

// Known low-mid defect: a +6 dB bell at 280 Hz (Q 0.8) — a genuine
// low-mid BULGE, the defect the recalibrated mud check (R1) judges.
static void addLowMidBulge (juce::AudioBuffer<float>& buf, double sr)
{
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, buf.getNumSamples()),
                                  (juce::uint32) juce::jmax (1, buf.getNumChannels()) };
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                   juce::dsp::IIR::Coefficients<float>> filter;
    *filter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (
        sr, 280.0f, 0.8f, juce::Decibels::decibelsToGain (6.0f));
    filter.prepare (spec);
    juce::dsp::AudioBlock<float> block (buf);
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    filter.process (ctx);
}

// Independent "external-style" BS.1770 meter for the harness ONLY
// (R4): K-weighting coefficients DESIGNED at the native sample rate
// from the spec's design equations (DeMan form — shelf fc
// 1681.974450955533 / G 3.999843853973347 / Q 0.7071752369554196; RLB
// fc 38.13547087602444 / Q 0.5003270373238773), native-rate 400 ms /
// 100 ms blocks, no resampling — a genuinely different code path from
// the engine's (published 48 kHz constants on a 48 kHz analysis
// copy), so agreement is a real cross-check, not an echo.
static double independentLufs (const juce::AudioBuffer<float>& audio, double sr)
{
    const int n = audio.getNumSamples();
    if (n == 0 || sr <= 0.0) return -70.0;
    auto design = [] (double fc, double G, double Q, double rate, bool shelf,
                      double& b0, double& b1, double& b2, double& a1, double& a2) {
        const double K = std::tan (juce::MathConstants<double>::pi * fc / rate);
        if (shelf)
        {
            const double Vh = std::pow (10.0, G / 20.0);
            const double Vb = std::pow (Vh, 0.499666774155);
            const double a0 = 1.0 + K / Q + K * K;
            b0 = (Vh + Vb * K / Q + K * K) / a0;
            b1 = 2.0 * (K * K - Vh) / a0;
            b2 = (Vh - Vb * K / Q + K * K) / a0;
            a1 = 2.0 * (K * K - 1.0) / a0;
            a2 = (1.0 - K / Q + K * K) / a0;
        }
        else
        {
            const double den = 1.0 + K / Q + K * K;
            b0 = 1.0; b1 = -2.0; b2 = 1.0;
            a1 = 2.0 * (K * K - 1.0) / den;
            a2 = (1.0 - K / Q + K * K) / den;
        }
    };
    double sb0, sb1, sb2, sa1, sa2, hb0, hb1, hb2, ha1, ha2;
    design (1681.974450955533, 3.999843853973347, 0.7071752369554196, sr, true,  sb0, sb1, sb2, sa1, sa2);
    design (38.13547087602444, 0.0,              0.5003270373238773, sr, false, hb0, hb1, hb2, ha1, ha2);
    const int chans = juce::jmin (2, audio.getNumChannels());
    std::vector<std::vector<double>> ch ((size_t) chans, std::vector<double> ((size_t) n));
    for (int c = 0; c < chans; ++c)
    {
        const auto* in = audio.getReadPointer (c);
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (int i = 0; i < n; ++i)
        {
            const double x = in[i];
            const double y = sb0 * x + sb1 * x1 + sb2 * x2 - sa1 * y1 - sa2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y; ch[(size_t) c][(size_t) i] = y;
        }
        x1 = x2 = y1 = y2 = 0;
        for (int i = 0; i < n; ++i)
        {
            const double x = ch[(size_t) c][(size_t) i];
            const double y = hb0 * x + hb1 * x1 + hb2 * x2 - ha1 * y1 - ha2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y; ch[(size_t) c][(size_t) i] = y;
        }
    }
    const int block = (int) (0.4 * sr), hop = (int) (0.1 * sr);
    if (n < block) return -70.0;
    std::vector<double> energies;
    for (int start = 0; start + block <= n; start += hop)
    {
        double e = 0.0;
        for (int c = 0; c < chans; ++c)
        {
            double s = 0.0;
            for (int i = 0; i < block; ++i) { const double v = ch[(size_t) c][(size_t) (start + i)]; s += v * v; }
            e += s / block;
        }
        energies.push_back (e);
    }
    auto toLufs = [] (double e) { return -0.691 + 10.0 * std::log10 (juce::jmax (e, 1.0e-12)); };
    std::vector<double> abs;
    for (double e : energies) if (toLufs (e) > -70.0) abs.push_back (e);
    if (abs.empty()) return -70.0;
    double mean = 0.0;
    for (double e : abs) mean += e;
    mean /= (double) abs.size();
    const double rel = toLufs (mean) - 10.0;
    double sum = 0.0; int count = 0;
    for (double e : abs) if (toLufs (e) > rel) { sum += e; ++count; }
    return count > 0 ? toLufs (sum / count) : toLufs (mean);
}

static bool buffersIdentical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples()) return false;
    for (int c = 0; c < a.getNumChannels(); ++c)
        if (std::memcmp (a.getReadPointer (c), b.getReadPointer (c),
                         sizeof (float) * (size_t) a.getNumSamples()) != 0) return false;
    return true;
}

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}
static void info (const juce::String& what) { std::printf ("  %s\n", what.toRawUTF8()); }

//==============================================================================
// Fix pass #4 sections (R1-R5). Also runnable standalone in "quick"
// mode (argv[3] == "quick") for fast iteration; in a full run they
// execute in place with the rest of the bench.
static void runProbes (nufinish::AudioFileIO& io, const juce::File& fixtureDir,
                       const nufinish::TrackAnalysis& refAn)
{
    std::printf ("Fix pass #4 (R1-R5):\n");
    auto moveAmount = [] (const nufinish::DukeReport& rep, const char* id) {
        for (const auto& m : rep.moves) if (m.id == id) return m.amountDb;
        return 0.0;
    };

    // ---- R1: mud recalibration -------------------------------------
    {
        // Balanced/clean-ish: pink noise — natural ~3 dB/oct slope,
        // low-mid density +6.5 dB over the mids on the OLD yardstick
        // (which cut it at the -3.0 cap), but a bulge of only ~0.5 dB.
        auto pink = Synth::makePinkTrack();
        const auto pinkAn = nufinish::analyseTrack (pink, Synth::SR);
        auto pinkWork = juce::AudioBuffer<float> (pink);
        auto repPink = nufinish::runDukePass (pinkWork, Synth::SR);
        info ("R1 pink: lowMid-mids density excess "
              + juce::String (0.5 * (bandDensity (pinkAn, 2) + bandDensity (pinkAn, 3))
                              - 0.5 * (bandDensity (pinkAn, 4) + bandDensity (pinkAn, 5)), 2)
              + " dB (old yardstick), bulge " + juce::String (mudBulgeDb (pinkAn), 2)
              + " dB, mud move " + juce::String (moveAmount (repPink, "mud"), 2) + " dB");
        check (moveAmount (repPink, "mud") == 0.0,
               "R1 balanced pink fixture draws NO mud cut (bulge basis, not slope)");

        // Genuinely muddy: clean track + a deliberate +6 dB low-mid bell.
        auto muddy = Synth::makeCleanTrack();
        {
            juce::dsp::ProcessSpec spec { Synth::SR, (juce::uint32) muddy.getNumSamples(), 2 };
            juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                           juce::dsp::IIR::Coefficients<float>> filter;
            *filter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (
                Synth::SR, 280.0f, 0.8f, juce::Decibels::decibelsToGain (6.0f));
            filter.prepare (spec);
            juce::dsp::AudioBlock<float> block (muddy);
            juce::dsp::ProcessContextReplacing<float> ctx (block);
            filter.process (ctx);
        }
        const auto mudAn = nufinish::analyseTrack (muddy, Synth::SR);
        auto mudWork = juce::AudioBuffer<float> (muddy);
        auto repMud = nufinish::runDukePass (mudWork, Synth::SR);
        const auto mudAfter = nufinish::analyseTrack (mudWork, Synth::SR);
        const double mudCut = moveAmount (repMud, "mud");
        info ("R1 muddy: bulge " + juce::String (mudBulgeDb (mudAn), 2) + " -> "
              + juce::String (mudBulgeDb (mudAfter), 2) + " dB, mud move "
              + juce::String (mudCut, 2) + " dB");
        check (mudCut < -0.5, "R1 genuinely muddy fixture (+6 dB low-mid bell) draws a mud cut");
        check (mudCut > -2.9, "R1 mud cut is proportionate to the bulge, not automatically the -3.0 cap");
        check (mudBulgeDb (mudAfter) < mudBulgeDb (mudAn) - 0.3,
               "R1 the mud cut measurably reduces the low-mid bulge");
    }

    // ---- R5: sibilance on an ABSOLUTE basis -------------------------
    {
        auto sib = Synth::makeSibilantTrack();
        const double sibBefore = absoluteBandDb (sib, Synth::SR, 9000.0, 11000.0);
        auto sibWork = juce::AudioBuffer<float> (sib);
        auto repSib = nufinish::runDukePass (sibWork, Synth::SR);
        const double sibAfter = absoluteBandDb (sibWork, Synth::SR, 9000.0, 11000.0);
        const double announced = moveAmount (repSib, "sibilance");
        const double drop = sibBefore - sibAfter;
        info ("R5 sibilant: absolute 9-11k " + juce::String (sibBefore, 2) + " -> "
              + juce::String (sibAfter, 2) + " dB (drop " + juce::String (drop, 2)
              + "), announced " + juce::String (announced, 2) + " dB");
        for (const auto& line : repSib.lines) info ("  Duke (sib): " + line);
        check (announced < -0.5, "R5 Duke announces a sibilance move on the 10.5 kHz fixture");
        check (drop >= std::abs (announced) - 1.0 && drop <= std::abs (announced) + 1.0,
               "R5 ABSOLUTE 9-11 kHz level falls by roughly the announced amount (+/-1 dB)");
    }

    // ---- R3: sparse / very-high-crest loudness reach ----------------
    {
        auto sparse = Synth::makeSparseBurstTrack();
        const auto spAn = nufinish::analyseTrack (sparse, Synth::SR);
        info ("R3 sparse input: LUFS " + juce::String (spAn.integratedLufs, 2) + ", crest "
              + juce::String (spAn.crestDb, 2) + " dB, TP " + juce::String (spAn.truePeakDbtp, 2));
        check (spAn.crestDb >= 24.0 && spAn.crestDb <= 31.0,
               "R3 sparse fixture crest is ~27 dB (got " + juce::String (spAn.crestDb, 1) + ")");
        auto spM = nufinish::masterTrack (sparse, Synth::SR, spAn, refAn,
                                          nufinish::Strength::balanced, {}, false);
        info ("R3 sparse->ref: streaming " + juce::String (spM.streamingAnalysis.integratedLufs, 2)
              + " LUFS, CD " + juce::String (spM.cdAnalysis.integratedLufs, 2) + " LUFS (target "
              + juce::String (spM.cdTargetLufs, 2) + "), reached S/C "
              + (spM.streamingReached ? "Y" : "N") + "/" + (spM.cdReached ? "Y" : "N")
              + ", note " + (spM.loudnessNote.isEmpty() ? "(none)" : "SET"));
        check (spM.streamingAnalysis.integratedLufs >= spAn.integratedLufs - 0.1,
               "R3 sparse streaming master lands at/above its own input loudness");
        check (spM.cdAnalysis.integratedLufs >= spAn.integratedLufs - 0.1,
               "R3 sparse CD master lands at/above its own input loudness");
        check (std::abs (spM.streamingAnalysis.integratedLufs - nufinish::MasterTargets::streamingLufs) <= 2.5
               || (spM.loudnessNote.isNotEmpty() && ! spM.streamingReached),
               "R3 sparse streaming closes most of the gap to -14 (within 2.5 LU) or the miss note fires");
        check (spM.streamingAnalysis.truePeakDbtp <= nufinish::MasterTargets::streamingCeilingDbtp + 0.05
               && spM.cdAnalysis.truePeakDbtp <= nufinish::MasterTargets::cdCeilingDbtp + 0.05,
               "R3 sparse masters still respect both true-peak ceilings");
        auto spSelf = nufinish::masterTrack (sparse, Synth::SR, spAn, spAn,
                                             nufinish::Strength::balanced, {}, false);
        info ("R3 sparse->self: streaming " + juce::String (spSelf.streamingAnalysis.integratedLufs, 2)
              + " LUFS, CD " + juce::String (spSelf.cdAnalysis.integratedLufs, 2) + " LUFS (target "
              + juce::String (spSelf.cdTargetLufs, 2) + "), note "
              + (spSelf.loudnessNote.isEmpty() ? "(none)" : "SET"));
        check (spSelf.streamingAnalysis.integratedLufs >= spAn.integratedLufs - 0.1,
               "R3 sparse loudness stage alone (self-match) no longer lands below the input");
        check (spSelf.cdAnalysis.integratedLufs >= spAn.integratedLufs - 0.6
               || spSelf.loudnessNote.isNotEmpty(),
               "R3 sparse self-match CD reaches the input loudness (within the 0.5 LU reached tolerance) or the miss note fires");
    }

    // ---- R2 + R4: quiet/dark slow-swell pair -------------------------
    {
        auto qdUser = Synth::makeQuietDarkUser();
        auto qdRef  = Synth::makeQuietDarkRef();
        const auto qdU = nufinish::analyseTrack (qdUser, Synth::SR);
        const auto qdR = nufinish::analyseTrack (qdRef, Synth::SR);
        const double gapBefore = std::abs (qdU.crestDb - qdR.crestDb);
        info ("R2 quiet/dark user: LUFS " + juce::String (qdU.integratedLufs, 2) + ", crest "
              + juce::String (qdU.crestDb, 2) + " | ref: LUFS " + juce::String (qdR.integratedLufs, 2)
              + ", crest " + juce::String (qdR.crestDb, 2) + " | crest gap before "
              + juce::String (gapBefore, 2));
        // R4: engine vs the independent meter on the raw swell material.
        const double indepRaw = independentLufs (qdUser, Synth::SR);
        info ("R4 swell raw: engine " + juce::String (qdU.integratedLufs, 2)
              + " vs independent " + juce::String (indepRaw, 2) + " LUFS");
        check (std::abs (qdU.integratedLufs - indepRaw) <= 0.15,
               "R4 engine LUFS agrees with the independent meter within 0.15 LU on slow-swell material");
        for (auto s : { nufinish::Strength::gentle, nufinish::Strength::balanced, nufinish::Strength::strong })
        {
            auto m = nufinish::masterTrack (qdUser, Synth::SR, qdU, qdR, s, {}, false);
            const double gapAfter = std::abs (m.streamingAnalysis.crestDb - qdR.crestDb);
            info ("R2 " + nufinish::strengthName (s) + ": master crest "
                  + juce::String (m.streamingAnalysis.crestDb, 2) + ", gap "
                  + juce::String (gapAfter, 2) + " | streaming "
                  + juce::String (m.streamingAnalysis.integratedLufs, 2)
                  + " LUFS, CD " + juce::String (m.cdAnalysis.integratedLufs, 2) + " LUFS");
            check (gapAfter <= gapBefore + 0.5,
                   "R2 " + nufinish::strengthName (s) + " crest does not move away from the reference (+0.5 dB tolerance) on quiet/dark material");
            check (std::abs (m.streamingAnalysis.integratedLufs - nufinish::MasterTargets::streamingLufs) <= 0.5,
                   "R2 " + nufinish::strengthName (s) + " streaming loudness still on target with the crest guard active");
            if (s == nufinish::Strength::balanced)
            {
                io.writeWav (fixtureDir.getChildFile ("bench-out-swell-streaming.wav"),
                             m.streaming, m.streamingRate, 24);
                io.writeWav (fixtureDir.getChildFile ("bench-swell-user.wav"),
                             qdUser, Synth::SR, 24);
                const double indepMaster = independentLufs (m.streaming, m.streamingRate);
                info ("R4 swell master: engine " + juce::String (m.streamingAnalysis.integratedLufs, 2)
                      + " vs independent " + juce::String (indepMaster, 2) + " LUFS");
                check (std::abs (m.streamingAnalysis.integratedLufs - indepMaster) <= 0.15,
                       "R4 engine LUFS agrees with the independent meter within 0.15 LU on the swell master");
            }
        }
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2) { std::printf ("usage: NuFinishTest <fixtureDir> [realMp3]\n"); return 2; }
    const juce::File fixtureDir (juce::String (argv[1]).unquoted());
    fixtureDir.createDirectory();
    nufinish::AudioFileIO io;

    // ---- Fixtures on disk (user track as a real file) -------------------
    auto userBuf = Synth::makeUserTrack();
    auto refBuf  = Synth::makeReferenceTrack();
    const auto userFile = fixtureDir.getChildFile ("bench-user.wav");
    const auto refFile  = fixtureDir.getChildFile ("bench-reference.wav");
    io.writeWav (userFile, userBuf, Synth::SR, 24);
    io.writeWav (refFile, refBuf, Synth::SR, 24);
    const auto checksumBefore = nufinish::AudioFileIO::fileChecksum (userFile);

    juce::String err;
    auto userDec = io.decode (userFile, err);
    auto refDec  = io.decode (refFile, err);
    check (userDec.isValid() && refDec.isValid(), "synthetic WAV fixtures decode");

    const auto userAn = nufinish::analyseTrack (userDec.audio, userDec.sampleRate);
    const auto refAn  = nufinish::analyseTrack (refDec.audio, refDec.sampleRate);
    info ("user:      " + juce::String (userAn.integratedLufs, 1) + " LUFS, crest "
          + juce::String (userAn.crestDb, 1) + " dB, width " + juce::String (userAn.widthDb, 1)
          + " dB, weight " + juce::String (userAn.weightShare, 3));
    info ("reference: " + juce::String (refAn.integratedLufs, 1) + " LUFS, crest "
          + juce::String (refAn.crestDb, 1) + " dB, width " + juce::String (refAn.widthDb, 1)
          + " dB, weight " + juce::String (refAn.weightShare, 3));
    check (std::abs (userAn.integratedLufs - refAn.integratedLufs) > 3.0, "fixtures really differ in loudness");
    check (userAn.widthDb < refAn.widthDb - 3.0, "fixtures really differ in width");
    const auto pairing = nufinish::gradePairing (userAn, refAn);
    info ("pairing grade: " + pairing.gradeText + " (distance " + juce::String (pairing.distance, 2) + ")");

    // Quick mode: only the fix-pass-#4 sections (fast iteration).
    if (argc >= 4 && juce::String (argv[3]) == "quick")
    {
        runProbes (io, fixtureDir, refAn);
        std::printf ("%s (%d failures)\n", failures == 0 ? "ALL QUICK CHECKS PASS" : "QUICK FAILURES", failures);
        return failures == 0 ? 0 : 1;
    }

    // ---- Monotonic match at the three strengths --------------------------
    std::printf ("Strength sweep (match distance to reference):\n");
    double prevDistance = 1.0e9;
    bool monotonic = true;
    nufinish::MasterResult balanced;
    for (auto s : { nufinish::Strength::gentle, nufinish::Strength::balanced, nufinish::Strength::strong })
    {
        auto r = nufinish::masterTrack (userDec.audio, userDec.sampleRate, userAn, refAn, s);
        check (r.ok, juce::String (nufinish::strengthName (s)) + " master completes");
        info ("  " + nufinish::strengthName (s) + ": before " + juce::String (r.distanceBefore, 2)
              + " -> after " + juce::String (r.distanceAfter, 2)
              + " | streaming " + juce::String (r.streamingAnalysis.integratedLufs, 2) + " LUFS / TP "
              + juce::String (r.streamingAnalysis.truePeakDbtp, 2) + " dBTP"
              + " | CD " + juce::String (r.cdAnalysis.integratedLufs, 2) + " LUFS (target "
              + juce::String (r.cdTargetLufs, 2) + ") / TP " + juce::String (r.cdAnalysis.truePeakDbtp, 2));
        if (r.distanceAfter > prevDistance + 0.05) monotonic = false;
        if (r.distanceAfter > r.distanceBefore + 0.05) monotonic = false;
        prevDistance = r.distanceAfter;
        if (s == nufinish::Strength::balanced) balanced = r;
        // Duke blind spot closed: CD loudness-vs-target and streaming
        // ceiling are asserted at EVERY strength, not just BALANCED.
        check (std::abs (r.cdAnalysis.integratedLufs - r.cdTargetLufs) <= 0.7,
               juce::String (nufinish::strengthName (s)) + " CD loudness at its target (+/-0.7 LU)");
        check (r.streamingAnalysis.truePeakDbtp <= nufinish::MasterTargets::streamingCeilingDbtp + 0.05,
               juce::String (nufinish::strengthName (s)) + " streaming true peak under the -1.0 dBTP ceiling");
        check (r.cdAnalysis.truePeakDbtp <= nufinish::MasterTargets::cdCeilingDbtp + 0.05,
               juce::String (nufinish::strengthName (s)) + " CD true peak under the -0.3 dBTP ceiling");
    }
    check (monotonic, "match distance moves monotonically Gentle >= Balanced >= Strong toward the reference");

    // ---- Export re-measurement -------------------------------------------
    const auto streamFile = fixtureDir.getChildFile ("bench-out-streaming.wav");
    const auto cdFile     = fixtureDir.getChildFile ("bench-out-cd.wav");
    check (io.writeWav (streamFile, balanced.streaming, balanced.streamingRate, 24), "streaming export writes");
    check (io.writeWav (cdFile, balanced.cd, nufinish::MasterTargets::cdSampleRate, 16), "CD export writes");
    auto streamDec = io.decode (streamFile, err);
    auto cdDec = io.decode (cdFile, err);
    check (streamDec.isValid() && cdDec.isValid(), "exports re-decode");
    if (streamDec.isValid())
    {
        const double l = nufinish::integratedLufs (streamDec.audio, streamDec.sampleRate);
        const double tp = nufinish::truePeakDbtp (streamDec.audio, streamDec.sampleRate);
        info ("streaming re-measured: " + juce::String (l, 2) + " LUFS, TP " + juce::String (tp, 2) + " dBTP");
        check (std::abs (l - nufinish::MasterTargets::streamingLufs) <= 0.5, "streaming LUFS within +/-0.5 LU of -14");
        check (tp <= nufinish::MasterTargets::streamingCeilingDbtp + 0.05, "streaming true peak under -1.0 dBTP ceiling");
    }
    if (cdDec.isValid())
    {
        const double tp = nufinish::truePeakDbtp (cdDec.audio, cdDec.sampleRate);
        const double l = nufinish::integratedLufs (cdDec.audio, cdDec.sampleRate);
        info ("CD re-measured: " + juce::String (l, 2) + " LUFS (target " + juce::String (balanced.cdTargetLufs, 2)
              + "), TP " + juce::String (tp, 2) + " dBTP, " + juce::String (cdDec.sampleRate, 0)
              + " Hz / " + juce::String (cdDec.bitsPerSample) + "-bit");
        check (std::abs (cdDec.sampleRate - 44100.0) < 1.0, "CD is 44.1 kHz");
        check (cdDec.bitsPerSample == 16, "CD is 16-bit");
        check (tp <= nufinish::MasterTargets::cdCeilingDbtp + 0.05, "CD true peak under -0.3 dBTP ceiling");
        check (std::abs (l - balanced.cdTargetLufs) <= 0.7, "CD loudness at the reference-matched target (+/-0.7 LU)");
    }

    // ---- A/B loudness match ------------------------------------------------
    {
        juce::AudioBuffer<float> comp (userDec.audio);
        const double compDb = balanced.streamingAnalysis.integratedLufs - userAn.integratedLufs;
        comp.applyGain (juce::Decibels::decibelsToGain ((float) compDb));
        const double l = nufinish::integratedLufs (comp, userDec.sampleRate);
        info ("A/B check: compensated original " + juce::String (l, 2) + " LUFS vs master "
              + juce::String (balanced.streamingAnalysis.integratedLufs, 2) + " LUFS");
        check (std::abs (l - balanced.streamingAnalysis.integratedLufs) <= 0.3,
               "A/B loudness-matched within +/-0.3 LU");
    }

    // ---- Decode coverage -----------------------------------------------------
    std::printf ("Decode coverage (fixtures generated with ffmpeg beforehand):\n");
    const juce::StringArray mustDecode { "fixture.wav", "fixture.aif", "fixture.flac", "fixture.mp3", "fixture.ogg" };
    for (const auto& name : mustDecode)
    {
        juce::String e;
        auto d = io.decode (fixtureDir.getChildFile (name), e);
        check (d.isValid(), name + " decodes" + (d.isValid() ? " (" + d.formatName + ", "
              + juce::String (d.durationSeconds(), 1) + " s)" : " -- " + e));
    }
    {
        juce::String e;
        auto d = io.decode (fixtureDir.getChildFile ("fixture.m4a"), e);
        info ("M4A status: " + (d.isValid() ? "DECODED (" + d.formatName + ")"
                                           : "NOT READABLE -- " + e));
    }
    if (argc >= 3)
    {
        juce::String e;
        auto d = io.decode (juce::File (juce::String (argv[2]).unquoted()), e);
        check (d.isValid(), "real workspace MP3 decodes" + (d.isValid()
              ? " (" + d.formatName + ", " + juce::String (d.durationSeconds(), 1) + " s, "
                + juce::String (nufinish::integratedLufs (d.audio, d.sampleRate), 1) + " LUFS)" : " -- " + e));
    }

    // ---- Duke the Engineer ------------------------------------------------
    std::printf ("Duke the Engineer:\n");
    {
        // (a) Known defect: +harshness fixture. Duke must announce the
        // harshness move and the re-measured presence density must move
        // toward sane by roughly the announced amount.
        auto defect = Synth::makeCleanTrack();
        addHarshnessBench (defect, Synth::SR);
        const auto defectBefore = nufinish::analyseTrack (defect, Synth::SR);
        const double absPresBefore = absoluteBandDb (defect, Synth::SR, 4200.0, 6200.0);
        auto defectWork = juce::AudioBuffer<float> (defect);
        auto rep = nufinish::runDukePass (defectWork, Synth::SR);
        const auto defectAfter = nufinish::analyseTrack (defectWork, Synth::SR);
        const double absPresAfter = absoluteBandDb (defectWork, Synth::SR, 4200.0, 6200.0);
        const double announced = [&] {
            for (const auto& m : rep.moves) if (m.id == "harshness") return m.amountDb;
            return 0.0;
        }();
        const double densBefore = bandDensity (defectBefore, 7);
        const double densAfter  = bandDensity (defectAfter, 7);
        info ("defect fixture: presence density " + juce::String (densBefore, 1) + " -> "
              + juce::String (densAfter, 1) + " dB/Hz, announced " + juce::String (announced, 1) + " dB");
        for (const auto& line : rep.lines) info ("  Duke: " + line);
        check (rep.listened && announced < -0.5, "(a) Duke announces a harshness move on the defect fixture");
        check (densAfter < densBefore - 1.0, "(a) presence density moves toward sane after Duke");
        check (std::abs ((densAfter - densBefore) - announced) <= 2.0,
               "(a) measured presence move roughly matches the announced amount (+/-2 dB)");
        info ("  (a) ABSOLUTE presence 4.2-6.2k: " + juce::String (absPresBefore, 2) + " -> "
              + juce::String (absPresAfter, 2) + " dB (drop "
              + juce::String (absPresBefore - absPresAfter, 2) + ")");
        check (std::abs ((absPresBefore - absPresAfter) - std::abs (announced)) <= 1.0,
               "(a) ABSOLUTE presence-band drop matches the announced cut (+/-1 dB) — R5 basis");

        // (b) Clean fixture: no moves, and he says so plainly.
        auto clean = Synth::makeCleanTrack();
        auto cleanWork = juce::AudioBuffer<float> (clean);
        auto repClean = nufinish::runDukePass (cleanWork, Synth::SR);
        for (const auto& line : repClean.lines) info ("  Duke (clean): " + line);
        check (repClean.listened && repClean.moves.empty(), "(b) Duke makes NO moves on the clean fixture");
        check (repClean.lines.size() == 1 && repClean.lines[0].contains ("nothing needed touching"),
               "(b) clean result says so plainly");

        // (c)+(e) Full pass on the defect pair: UNDO DUKE restores the
        // pre-Duke master bit-exactly, and with Duke active the exports
        // still re-measure on target. The pair's user carries TWO
        // known defects: the +harshness bell (inaudible to the
        // density check on this dark base — its presence band starts
        // too low) and a genuine +6 dB low-mid bulge, which is the
        // move Duke is expected to catch here since fix pass #4
        // recalibrated mud onto the bulge yardstick (the old density
        // rule fired on this track's smooth dark slope alone).
        auto harshUser = Synth::makeUserTrack (8.0);
        addHarshnessBench (harshUser, Synth::SR);
        addLowMidBulge (harshUser, Synth::SR);
        auto harshRef = juce::AudioBuffer<float> (harshUser);
        harshRef.applyGain (1.3f);
        const auto huAn = nufinish::analyseTrack (harshUser, Synth::SR);
        const auto hrAn = nufinish::analyseTrack (harshRef, Synth::SR);
        auto withDuke = nufinish::masterTrack (harshUser, Synth::SR, huAn, hrAn,
                                               nufinish::Strength::balanced, {}, true);
        auto noDuke   = nufinish::masterTrack (harshUser, Synth::SR, huAn, hrAn,
                                               nufinish::Strength::balanced, {}, false);
        check (withDuke.ok && noDuke.ok, "(c) defect-pair masters complete (Duke on/off)");
        info ("  Duke on defect pair: " + juce::String (withDuke.duke.moves.size()) + " move(s)");
        for (const auto& line : withDuke.duke.lines) info ("  Duke: " + line);
        check (withDuke.duke.applied(), "(c) Duke applied at least one move on the defect pair");
        const double lD = nufinish::integratedLufs (withDuke.streaming, Synth::SR);
        const double tpD = nufinish::truePeakDbtp (withDuke.streaming, Synth::SR);
        const double tpCd = nufinish::truePeakDbtp (withDuke.cd, nufinish::MasterTargets::cdSampleRate);
        info ("  with Duke: streaming " + juce::String (lD, 2) + " LUFS / TP " + juce::String (tpD, 2)
              + " dBTP | CD TP " + juce::String (tpCd, 2) + " dBTP");
        check (std::abs (lD - nufinish::MasterTargets::streamingLufs) <= 0.5,
               "(e) with Duke active, streaming LUFS still on target (+/-0.5)");
        check (tpD <= nufinish::MasterTargets::streamingCeilingDbtp + 0.05,
               "(e) with Duke active, streaming true peak still under ceiling");
        check (tpCd <= nufinish::MasterTargets::cdCeilingDbtp + 0.05,
               "(e) with Duke active, CD true peak still under ceiling");
        check (nufinish::undoDuke (withDuke), "(c) UNDO DUKE runs");
        check (buffersIdentical (withDuke.streaming, noDuke.streaming)
               && buffersIdentical (withDuke.cd, noDuke.cd),
               "(c) after UNDO DUKE, both renders are bit-identical to the pre-Duke master");
        check (! nufinish::undoDuke (withDuke), "(c) a second UNDO DUKE is a no-op (returns false)");

        // (f) Silence / near-silence: Duke never fires.
        juce::AudioBuffer<float> silence (2, (int) Synth::SR * 2);
        silence.clear();
        auto repSil = nufinish::runDukePass (silence, Synth::SR);
        check (repSil.skippedSilent && repSil.moves.empty() && ! repSil.listened,
               "(f) Duke never fires on silence");
        juce::AudioBuffer<float> nearSilence (2, (int) Synth::SR * 2);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < nearSilence.getNumSamples(); ++i)
                nearSilence.setSample (c, i, 1.0e-4f * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / Synth::SR));
        auto repNear = nufinish::runDukePass (nearSilence, Synth::SR);
        check (repNear.skippedSilent && repNear.moves.empty(),
               "(f) Duke never fires on near-silence");
    }

    // ---- High-crest transient fixture (Duke D1/D2) ---------------------------
    std::printf ("High-crest transient fixture (Duke D1/D2):\n");
    {
        auto trans = Synth::makeTransientTrack();
        const auto transAn = nufinish::analyseTrack (trans, Synth::SR);
        const double sincTp = sincTruePeakDb (trans);
        info ("transient fixture: LUFS " + juce::String (transAn.integratedLufs, 2)
              + ", crest " + juce::String (transAn.crestDb, 2) + " dB, engine TP "
              + juce::String (transAn.truePeakDbtp, 2) + " dBTP, harness sinc TP "
              + juce::String (sincTp, 2) + " dBTP");
        check (transAn.crestDb > 21.0 && transAn.crestDb < 30.0,
               "transient fixture crest is ~25 dB (got " + juce::String (transAn.crestDb, 1) + ")");
        check (std::abs (transAn.truePeakDbtp - sincTp) <= 0.4,
               "engine true-peak estimator agrees with the harness sinc meter within 0.4 dB on transient material");
        auto tm = nufinish::masterTrack (trans, Synth::SR, transAn, refAn,
                                         nufinish::Strength::balanced, {}, false);
        check (tm.ok, "transient master completes");
        info ("transient master: streaming " + juce::String (tm.streamingAnalysis.integratedLufs, 2)
              + " LUFS (target -14.0), CD " + juce::String (tm.cdAnalysis.integratedLufs, 2)
              + " LUFS (target " + juce::String (tm.cdTargetLufs, 2) + "), note: "
              + (tm.loudnessNote.isEmpty() ? "(none)" : tm.loudnessNote));
        check (std::abs (tm.streamingAnalysis.integratedLufs - nufinish::MasterTargets::streamingLufs) <= 0.5,
               "transient streaming loudness REACHES -14 LUFS (+/-0.5) via limiter drive");
        check (tm.streamingReached && tm.cdReached && tm.loudnessNote.isEmpty(),
               "transient targets both reached, so no ceiling note is owed");
        const auto tStreamFile = fixtureDir.getChildFile ("bench-out-transient-streaming.wav");
        const auto tCdFile     = fixtureDir.getChildFile ("bench-out-transient-cd.wav");
        check (io.writeWav (tStreamFile, tm.streaming, tm.streamingRate, 24), "transient streaming export writes");
        check (io.writeWav (tCdFile, tm.cd, nufinish::MasterTargets::cdSampleRate, 16), "transient CD export writes");
        juce::String e2;
        auto tStreamDec = io.decode (tStreamFile, e2);
        auto tCdDec = io.decode (tCdFile, e2);
        check (tStreamDec.isValid() && tCdDec.isValid(), "transient exports re-decode");
        if (tStreamDec.isValid())
        {
            const double extTp = sincTruePeakDb (tStreamDec.audio);
            info ("transient streaming written file: harness sinc TP " + juce::String (extTp, 2) + " dBTP");
            check (extTp <= nufinish::MasterTargets::streamingCeilingDbtp + 0.1,
                   "transient streaming file measures at/under the -1.0 dBTP ceiling on the external-style meter");
        }
        if (tCdDec.isValid())
        {
            const double extTp = sincTruePeakDb (tCdDec.audio);
            info ("transient CD written file: harness sinc TP " + juce::String (extTp, 2) + " dBTP");
            check (extTp <= nufinish::MasterTargets::cdCeilingDbtp + 0.1,
                   "transient CD file measures at/under the -0.3 dBTP ceiling on the external-style meter");
        }
    }

    // ---- Duke-style pair: per-axis no-regression (Duke D4/D5/D6) -------------
    std::printf ("Duke-style pair, per-axis (core, Duke pass off):\n");
    {
        auto dUser = Synth::makeDukeStyleUser();
        auto dRef  = Synth::makeDukeStyleRef();
        const auto duAn = nufinish::analyseTrack (dUser, Synth::SR);
        const auto drAn = nufinish::analyseTrack (dRef, Synth::SR);
        info ("duke user: " + juce::String (duAn.integratedLufs, 1) + " LUFS, crest "
              + juce::String (duAn.crestDb, 1) + " dB, width " + juce::String (duAn.widthDb, 1) + " dB");
        info ("duke ref:  " + juce::String (drAn.integratedLufs, 1) + " LUFS, crest "
              + juce::String (drAn.crestDb, 1) + " dB, width " + juce::String (drAn.widthDb, 1) + " dB");
        auto bandGap = [] (const nufinish::TrackAnalysis& a, const nufinish::TrackAnalysis& r, int b) {
            return std::abs (a.bandDb[(size_t) b] - r.bandDb[(size_t) b]);
        };
        auto meanBandGap = [&] (const nufinish::TrackAnalysis& a) {
            double s = 0.0; for (int b = 0; b < nufinish::kNumBands; ++b) s += bandGap (a, drAn, b);
            return s / nufinish::kNumBands;
        };
        double prevWidthGap = 1.0e9;
        for (auto s : { nufinish::Strength::gentle, nufinish::Strength::balanced, nufinish::Strength::strong })
        {
            auto m = nufinish::masterTrack (dUser, Synth::SR, duAn, drAn, s, {}, false);
            check (m.ok, juce::String (nufinish::strengthName (s)) + " duke-pair master completes");
            const auto& ma = m.streamingAnalysis;
            const juce::String sn = nufinish::strengthName (s);
            info ("  " + sn + ": tonal gap " + juce::String (meanBandGap (duAn), 2) + " -> "
                  + juce::String (meanBandGap (ma), 2) + " | width gap "
                  + juce::String (std::abs (duAn.widthDb - drAn.widthDb), 2) + " -> "
                  + juce::String (std::abs (ma.widthDb - drAn.widthDb), 2) + " | crest gap "
                  + juce::String (std::abs (duAn.crestDb - drAn.crestDb), 2) + " -> "
                  + juce::String (std::abs (ma.crestDb - drAn.crestDb), 2));
            check (meanBandGap (ma) <= meanBandGap (duAn) + 0.3,
                   sn + " tonal mean gap does not regress");
            bool bandsOk = true;
            for (int b = 0; b < nufinish::kNumBands; ++b)
            {
                if (bandGap (ma, drAn, b) > bandGap (duAn, drAn, b) + 0.3)
                    info ("    band " + juce::String (nufinish::kBandNames[b]) + ": gap "
                          + juce::String (bandGap (duAn, drAn, b), 1) + " -> "
                          + juce::String (bandGap (ma, drAn, b), 1));
                if (bandGap (ma, drAn, b) > bandGap (duAn, drAn, b) + 1.0) bandsOk = false;
            }
            check (bandsOk, sn + " no single band ends farther from the reference (+1.0 dB tolerance)");
            const double wGap = std::abs (ma.widthDb - drAn.widthDb);
            check (wGap <= std::abs (duAn.widthDb - drAn.widthDb) + 0.3,
                   sn + " width gap does not regress");
            check (wGap <= prevWidthGap + 0.75,
                   sn + " width gap keeps closing (or holds) as strength rises — no clamp saturation");
            prevWidthGap = wGap;
            check (std::abs (ma.crestDb - drAn.crestDb) <= std::abs (duAn.crestDb - drAn.crestDb) + 0.5,
                   sn + " crest gap does not regress");
            check (std::abs (ma.weightShare - drAn.weightShare)
                       <= std::abs (duAn.weightShare - drAn.weightShare) + 0.02,
                   sn + " weight gap does not regress");
            bool wordingOk = true;
            for (const auto& line : m.chasedLines)
                if (line.contains ("moved -") || line.contains ("-0.") && line.contains ("closer"))
                    wordingOk = false;
            check (wordingOk, sn + " report wording never prints a negative 'closer'");
        }
    }

    // ---- Fix pass #4 (R1-R5) --------------------------------------------------
    runProbes (io, fixtureDir, refAn);

    // ---- Original untouched ---------------------------------------------------
    const auto checksumAfter = nufinish::AudioFileIO::fileChecksum (userFile);
    check (checksumBefore.isNotEmpty() && checksumBefore == checksumAfter,
           "original file bit-identical after mastering (dry copy untouched)");

    std::printf ("%s (%d failures)\n", failures == 0 ? "ALL BENCH CHECKS PASS" : "BENCH FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
