#include "MatchEngine.h"
#include "AudioFileIO.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>

namespace nufinish
{
double strengthAmount (Strength s)
{
    switch (s)
    {
        case Strength::gentle:   return 0.4;
        case Strength::balanced: return 0.7;
        case Strength::strong:   return 1.0;
    }
    return 0.7;
}

juce::String strengthName (Strength s)
{
    switch (s)
    {
        case Strength::gentle:   return "GENTLE";
        case Strength::balanced: return "BALANCED";
        case Strength::strong:   return "STRONG";
    }
    return "BALANCED";
}

namespace
{
//==============================================================================
// Small measured helpers (sample statistics + the shared true-peak
// estimator) so every stage below works from the candidate as it
// actually is after the previous stages — not from the user's original
// analysis. (Duke's bench, Dec 11 2026: the old chain staged dynamics
// and width from the pre-EQ analysis, so EQ peak boosts and width
// changes made downstream of those decisions were invisible to them.)
double ampToDbSafe (double amp) { return amp > 1.0e-9 ? 20.0 * std::log10 (amp) : -180.0; }

double samplePeakDb (const juce::AudioBuffer<float>& buf)
{
    double p = 0.0;
    for (int c = 0; c < buf.getNumChannels(); ++c)
    {
        const auto* d = buf.getReadPointer (c);
        for (int i = 0; i < buf.getNumSamples(); ++i) p = juce::jmax (p, (double) std::abs (d[i]));
    }
    return ampToDbSafe (p);
}

double midRmsDb (const juce::AudioBuffer<float>& buf)
{
    const int n = buf.getNumSamples();
    if (n == 0) return -180.0;
    double s = 0.0;
    if (buf.getNumChannels() == 1)
    {
        const auto* d = buf.getReadPointer (0);
        for (int i = 0; i < n; ++i) s += (double) d[i] * d[i];
    }
    else
    {
        const auto* L = buf.getReadPointer (0);
        const auto* R = buf.getReadPointer (1);
        for (int i = 0; i < n; ++i) { const double m = 0.5 * (L[i] + R[i]); s += m * m; }
    }
    return ampToDbSafe (std::sqrt (s / n));
}

double crestOf (const juce::AudioBuffer<float>& buf, double sr)
{
    return truePeakDbtp (buf, sr) - midRmsDb (buf);
}

double widthDbOf (const juce::AudioBuffer<float>& buf)
{
    if (buf.getNumChannels() < 2) return -60.0;
    const int n = buf.getNumSamples();
    const auto* L = buf.getReadPointer (0);
    const auto* R = buf.getReadPointer (1);
    double mE = 0.0, sE = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double m = 0.5 * (L[i] + R[i]), s = 0.5 * (L[i] - R[i]);
        mE += m * m; sE += s * s;
    }
    if (mE <= 0.0) return -60.0;
    const double ratio = (sE / n) / (mE / n);
    return ratio > 1.0e-12 ? 10.0 * std::log10 (ratio) : -120.0;
}

//==============================================================================
// Match EQ: six IIR peaking/shelf correction points mapped from the 10
// analysis bands. Stage gains are computed once from the band diffs,
// then the overshoot guard (below) may trim individual stages and
// re-render.
struct EqStageDef { double freq; double q; bool shelfLow; bool shelfHigh; int bandLo; int bandHi; };
constexpr EqStageDef kEqStages[6] = {
    {   90.0, 0.7, true,  false, 0, 1 },
    {  300.0, 1.0, false, false, 2, 3 },
    {  800.0, 1.0, false, false, 4, 4 },
    { 2000.0, 1.0, false, false, 5, 6 },
    { 5000.0, 1.0, false, false, 7, 7 },
    {10000.0, 0.7, false, true,  8, 9 },
};
// Analysis band -> EQ stage that covers it.
constexpr int kBandStage[kNumBands] = { 0, 0, 1, 1, 2, 3, 3, 4, 5, 5 };

std::array<double, 6> computeStageGains (const std::array<double, kNumBands>& diffDb, double amount)
{
    std::array<double, 6> gains {};
    for (int s = 0; s < 6; ++s)
    {
        const auto& def = kEqStages[s];
        double sum = 0.0;
        for (int b = def.bandLo; b <= def.bandHi; ++b) sum += diffDb[(size_t) b];
        gains[(size_t) s] = juce::jlimit (-8.0, 8.0, sum / (def.bandHi - def.bandLo + 1) * amount);
    }
    return gains;
}

void applyEqStages (juce::AudioBuffer<float>& buf, double sr, const std::array<double, 6>& gainsDb)
{
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, buf.getNumSamples()),
                                  (juce::uint32) juce::jmax (1, buf.getNumChannels()) };
    for (int s = 0; s < 6; ++s)
    {
        const auto& def = kEqStages[s];
        const double gainDb = gainsDb[(size_t) s];
        if (std::abs (gainDb) < 0.05) continue;
        juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                       juce::dsp::IIR::Coefficients<float>> filter;
        if (def.shelfLow)
            *filter.state = *juce::dsp::IIR::Coefficients<float>::makeLowShelf (
                sr, (float) def.freq, (float) def.q, juce::Decibels::decibelsToGain ((float) gainDb));
        else if (def.shelfHigh)
            *filter.state = *juce::dsp::IIR::Coefficients<float>::makeHighShelf (
                sr, (float) def.freq, (float) def.q, juce::Decibels::decibelsToGain ((float) gainDb));
        else
            *filter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (
                sr, (float) def.freq, (float) def.q, juce::Decibels::decibelsToGain ((float) gainDb));
        filter.prepare (spec);
        juce::dsp::AudioBlock<float> block (buf);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        filter.process (ctx);
    }
}

// One narrow peaking correction at a single analysis band's
// geometric centre (Q 1.1, roughly the band's own width) — the
// overshoot servo's scalpel (see masterTrack).
void applyBandCorrection (juce::AudioBuffer<float>& buf, double sr, int band, double gainDb)
{
    if (std::abs (gainDb) < 0.05) return;
    const double freq = std::sqrt (kBandEdges[band] * kBandEdges[band + 1]);
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, buf.getNumSamples()),
                                  (juce::uint32) juce::jmax (1, buf.getNumChannels()) };
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                   juce::dsp::IIR::Coefficients<float>> filter;
    *filter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (
        sr, (float) freq, 1.1f, juce::Decibels::decibelsToGain ((float) gainDb));
    filter.prepare (spec);
    juce::dsp::AudioBlock<float> block (buf);
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    filter.process (ctx);
}

//==============================================================================
// Bus compression toward the reference crest, measured on the
// candidate as the EQ left it. The threshold is ADAPTIVE — set from
// the candidate's own true peak, deep enough to actually engage: the
// old fixed -16 dBFS threshold barely fired on quiet material, so EQ
// peak boosts raised crest faster than the compressor removed it and
// crest moved AWAY from the reference at every strength (Duke D4).
// Target: reduce crest by (crestNow - refCrest) * amount dB. With
// ratio 3 and the threshold 1.6x the remaining reduction below the
// peak, the gain reduction at the peaks lands close to the target;
// a second, lighter pass runs if the first under-delivered.
void applyDynamics (juce::AudioBuffer<float>& buf, double sr, double refCrest, double amount)
{
    double crestNow = crestOf (buf, sr);
    const double excess = (crestNow - refCrest) * amount;
    if (excess < 0.5) return; // already as tight (or tighter): leave it alone

    const double ratio = 3.0;
    double remaining = excess;
    for (int pass = 0; pass < 2 && remaining > 0.75; ++pass)
    {
        const double tpDb = truePeakDbtp (buf, sr);
        const double thresholdDb = tpDb - 1.6 * remaining;
        const double threshLin = juce::Decibels::decibelsToGain (thresholdDb);
        const double attackCoeff  = std::exp (-1.0 / (0.003 * sr));  // 3 ms
        const double releaseCoeff = std::exp (-1.0 / (0.180 * sr));  // 180 ms
        const int chans = buf.getNumChannels();
        double env = 0.0;
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            double peak = 0.0;
            for (int c = 0; c < chans; ++c) peak = juce::jmax (peak, (double) std::abs (buf.getReadPointer (c)[i]));
            env = peak > env ? attackCoeff * env + (1.0 - attackCoeff) * peak
                             : releaseCoeff * env + (1.0 - releaseCoeff) * peak;
            double gr = 1.0;
            if (env > threshLin)
            {
                const double envDb = juce::Decibels::gainToDecibels (env);
                const double overDb = envDb - thresholdDb;
                const double targetDb = thresholdDb + overDb / ratio;
                gr = juce::Decibels::decibelsToGain (targetDb - envDb);
            }
            for (int c = 0; c < chans; ++c)
                buf.getWritePointer (c)[i] = (float) (buf.getReadPointer (c)[i] * gr);
        }
        const double newCrest = crestOf (buf, sr);
        remaining -= (crestNow - newCrest);
        crestNow = newCrest;
    }
}

//==============================================================================
// Width: scale the side signal so the side/mid ratio moves toward the
// reference by `amount` of the log-domain gap, measured on the
// candidate as the previous stages left it. The clamp is wide
// (+20 dB of side gain): the old 2.2x clamp saturated on any wide-gap
// pairing, making GENTLE / BALANCED / STRONG identical on this axis
// (Duke D5).
void applyWidth (juce::AudioBuffer<float>& buf, double refWidthDb, double amount)
{
    if (buf.getNumChannels() < 2) return;
    const double gapDb = (refWidthDb - widthDbOf (buf)) * amount;
    if (std::abs (gapDb) < 0.2) return;
    const double sideGain = juce::jlimit (0.2, 10.0, juce::Decibels::decibelsToGain (gapDb));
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

//==============================================================================
// Lookahead peak limiter (sample domain), stereo-linked.
// Envelope construction (rewritten after Duke's D1 bench proved the
// original barely limited at all — its lookahead indexing shifted the
// gain dip 128 samples BEFORE each peak and its forward "smoothing"
// line then restored ~unity gain at the peak samples themselves, so
// peaks passed through almost untouched):
//   1. Pointwise target: min(1, ceiling / peak) at every sample.
//   2. Backward pass: requirements propagate backward in time with a
//      slow (~30 ms) recovery, so the gain is already down — smoothly —
//      before each peak arrives (the lookahead).
//   3. Forward pass: instant fall to the required gain, slow
//      (~120 ms) release upward, never exceeding the requirement.
// The envelope therefore satisfies gain[i] <= ceiling / peak[i] at
// every sample by construction.
void limitToCeiling (juce::AudioBuffer<float>& buf, double sr, double ceilingDb)
{
    const double ceiling = juce::Decibels::decibelsToGain (ceilingDb);
    const int n = buf.getNumSamples(), chans = buf.getNumChannels();
    if (n == 0) return;
    std::vector<double> gains ((size_t) n, 1.0);
    for (int i = 0; i < n; ++i)
    {
        double p = 0.0;
        for (int c = 0; c < chans; ++c) p = juce::jmax (p, (double) std::abs (buf.getReadPointer (c)[i]));
        gains[(size_t) i] = p > ceiling ? ceiling / p : 1.0;
    }
    const double backCoeff    = std::exp (-1.0 / (0.030 * sr));  // pre-dip recovery, 30 ms
    const double releaseCoeff = std::exp (-1.0 / (0.120 * sr));  // release, 120 ms
    double g = 1.0;
    for (int i = n - 1; i >= 0; --i)
    {
        g = juce::jmin (gains[(size_t) i], g + (1.0 - g) * (1.0 - backCoeff));
        gains[(size_t) i] = g;
    }
    double e = 1.0;
    for (int i = 0; i < n; ++i)
    {
        e = juce::jmin (gains[(size_t) i], e + (1.0 - e) * (1.0 - releaseCoeff));
        gains[(size_t) i] = e;
    }
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < chans; ++c)
            buf.getWritePointer (c)[i] = (float) (buf.getReadPointer (c)[i] * gains[(size_t) i]);
}

// True-peak limiting: drive the SAMPLE-domain limiter from the
// oversampled measurement. The sample ceiling is set below the target
// by the currently measured intersample overshoot (true peak minus
// sample peak), then re-measured; two or three rounds converge because
// limiting also shrinks the overshoot. This is what keeps written
// masters at/under the ceiling on transient material (Duke D1).
void limitTruePeak (juce::AudioBuffer<float>& buf, double sr, double ceilingDbtp)
{
    for (int iter = 0; iter < 4; ++iter)
    {
        const double tp = truePeakDbtp (buf, sr);
        if (tp <= ceilingDbtp + 0.01) return;
        const double overshoot = juce::jmax (0.0, tp - samplePeakDb (buf));
        limitToCeiling (buf, sr, ceilingDbtp - overshoot - 0.03 * (iter + 1));
    }
}

//==============================================================================
// Soft clip at a sample ceiling (tanh knee): below the knee (75% of
// the ceiling) samples pass untouched; above it they bend smoothly
// toward the ceiling and never reach it. Per-sample waveshaping is
// the one tool that genuinely reduces the crest INSIDE a transient:
// a smooth-envelope limiter can only scale a whole burst down, so on
// sparse material drive gain + limiting chase each other in circles
// (see the drive loop below). Used ONLY as the drive loop's stall
// breaker, so dense/steady material — which never stalls — is never
// clipped at all.
void softClipToCeiling (juce::AudioBuffer<float>& buf, double ceilingDb)
{
    const double c = juce::Decibels::decibelsToGain (ceilingDb);
    const double knee = 0.75 * c;
    const double range = c - knee;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        auto* d = buf.getWritePointer (ch);
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            const double x = d[i];
            const double ax = std::abs (x);
            if (ax <= knee) continue;
            d[i] = (float) ((x < 0.0 ? -1.0 : 1.0)
                            * (knee + range * std::tanh ((ax - knee) / range)));
        }
    }
}

//==============================================================================
// Loudness staging with limiter drive (Duke D2/D3).
//
// 1. Coarse gain toward the target, capped so raw gain alone never
//    pushes the true peak past the internal ceiling.
// 2. True-peak limit to the internal ceiling.
// 3. DRIVE LOOP: while loudness is still short, add gain INTO the
//    limiter (at most +4 dB a round). The limiter trims only the
//    peak moments back to the ceiling, so the body of the track
//    rises — this is what lets high-crest material actually reach
//    the target instead of stalling wherever the first gain cap
//    stopped.
// 3b. SPARSE STALL BREAKER (fix pass #4, R3): the limiter's smooth
//    envelope (120 ms release) treats a short isolated burst as one
//    unit — it scales the WHOLE burst to the ceiling, so on sparse /
//    very-high-crest material a drive round's gain is mostly undone
//    by the limiter and loudness barely moves (Duke's sparse fixture
//    landed ~5 LU BELOW its own input). When a round keeps less
//    than a third of the gain it pushed in while the gap is still
//    wide, the loop soft-clips at the internal ceiling — shaving
//    the bursts' own crest — and drives again; now the gain sticks.
//    The clipper never engages on material the plain loop can move.
// 4. Honest outcome: the landed LUFS and whether the target was
//    reached (within 0.5 LU) are reported to the caller; a miss is
//    surfaced to the user, never silent.
//
// The internal ceiling sits 0.30 dB under the written ceiling: the
// estimator tracks external meters to ~0.1 dB, and resampling /
// quantisation on write can add a few hundredths more (Duke measured
// +0.06 dB on the CD path) — the margin absorbs both.
//
// maxDriveDb caps the drive loop's total added gain (the crest guard
// below uses it to back the drive off when a render comes out
// over-tight); the default is effectively unlimited.
struct LoudnessOutcome { double landedLufs = -70.0; bool reached = false; };

LoudnessOutcome loudnessStage (juce::AudioBuffer<float>& buf, double sr,
                               double targetLufs, double ceilingDbtp,
                               double maxDriveDb = 1.0e9)
{
    constexpr double marginDb = 0.30;
    const double internalCeiling = ceilingDbtp - marginDb;
    LoudnessOutcome out;
    const double lufs0 = integratedLufs (buf, sr);
    if (lufs0 <= -69.0) { out.landedLufs = lufs0; return out; }  // silence: nothing to stage

    {
        const double tp0 = truePeakDbtp (buf, sr);
        double gainDb = juce::jmin (targetLufs - lufs0, internalCeiling - tp0);
        if (std::abs (gainDb) > 0.01)
            buf.applyGain (juce::Decibels::decibelsToGain ((float) gainDb));
    }
    if (truePeakDbtp (buf, sr) > internalCeiling)
        limitTruePeak (buf, sr, internalCeiling);

    double driveUsed = 0.0;
    double lastLufs = 0.0, lastStep = 0.0;
    bool haveLast = false;
    bool justClipped = false;
    for (int iter = 0; iter < 16; ++iter)
    {
        const double lufs = integratedLufs (buf, sr);
        const double gap = targetLufs - lufs;
        if (std::abs (gap) <= 0.12) break;
        if (gap < 0.0)
        {
            // Over target: plain gain down (peaks only get safer).
            buf.applyGain (juce::Decibels::decibelsToGain ((float) gap));
            break;
        }
        // Sparse stall: the last round pushed `lastStep` dB of gain
        // in but loudness kept less than a third of it — the limiter
        // is scaling whole bursts back down. Shave the bursts' crest
        // with the soft clipper, re-limit, and let the next round's
        // gain in. (Never twice in a row: a clip round must be
        // followed by a gain round, or the clipper would compound
        // on itself.)
        if (! justClipped && haveLast && lastStep >= 1.0
            && lufs - lastLufs < 0.35 * lastStep && gap > 1.5)
        {
            softClipToCeiling (buf, internalCeiling);
            limitTruePeak (buf, sr, internalCeiling);
            lastLufs = integratedLufs (buf, sr);
            haveLast = true;
            justClipped = true;
            continue;
        }
        const double step = std::min ({ gap, 4.0, maxDriveDb - driveUsed });
        if (step <= 0.01) break;   // drive budget spent (crest guard)
        driveUsed += step;
        buf.applyGain (juce::Decibels::decibelsToGain ((float) step));
        limitTruePeak (buf, sr, internalCeiling);
        lastLufs = lufs;
        lastStep = step;
        haveLast = true;
        justClipped = false;
    }

    out.landedLufs = integratedLufs (buf, sr);
    out.reached = std::abs (out.landedLufs - targetLufs) <= 0.5;
    return out;
}

//==============================================================================
// Crest guard (fix pass #4, R2): render one loudness target, then
// VERIFY the rendered crest against the reference and back off if it
// moved AWAY — the same measure-and-correct discipline as the band
// servo. On Duke's quiet/dark fixture the plain chain's crest gap
// grew with strength (EQ brightening raises crest at a fixed
// LUFS/ceiling, and the pre-loudness dynamics cannot see the final
// render), ending up to ~+2.9 dB FARTHER from the reference at
// STRONG. Two corrections, chosen by direction:
//   - Crest too HIGH (too dynamic): squash-and-regain cycles —
//     limit below the current true peak, then re-stage loudness;
//     the regain restores LUFS with the peaks already shaved, so
//     crest falls while loudness stays on target.
//   - Crest too LOW (over-tight): re-render from the candidate with
//     the drive loop capped — less limiting, crest comes back.
// A correction may never buy crest with loudness: a variant is
// accepted only if its landed loudness stays essentially where the
// first render landed. The first render is kept whenever it does
// not regress (the common case — every previously passing pairing
// is untouched), and the best render by crest gap wins otherwise.
juce::AudioBuffer<float> renderGuarded (const juce::AudioBuffer<float>& work, double sr,
                                        double targetLufs, double ceilingDbtp,
                                        double refCrest, double crestGapBefore,
                                        LoudnessOutcome& out)
{
    juce::AudioBuffer<float> best (work);
    out = loudnessStage (best, sr, targetLufs, ceilingDbtp);
    const double bestCrest = crestOf (best, sr);
    double bestGap = std::abs (bestCrest - refCrest);
    if (bestGap <= crestGapBefore + 0.5) return best;

    // A crest correction may never buy crest with loudness: a
    // variant is only accepted if its loudness stays essentially
    // where the first render landed (within the reached tolerance
    // when the first render reached, or a whisker past the first
    // render's own miss when it did not).
    const double loudBound = juce::jmax (0.45, std::abs (out.landedLufs - targetLufs)) + 0.15;
    auto loudOk = [&] (const LoudnessOutcome& o) {
        return std::abs (o.landedLufs - targetLufs) <= loudBound;
    };

    if (bestCrest > refCrest)
    {
        for (int cycle = 0; cycle < 3; ++cycle)
        {
            juce::AudioBuffer<float> cand (best);
            limitTruePeak (cand, sr, truePeakDbtp (cand, sr) - 1.5);
            LoudnessOutcome o2 = loudnessStage (cand, sr, targetLufs, ceilingDbtp);
            const double gap = std::abs (crestOf (cand, sr) - refCrest);
            if (gap < bestGap - 0.05 && loudOk (o2))
            {
                best = juce::AudioBuffer<float> (cand);
                out = o2;
                bestGap = gap;
                if (gap <= crestGapBefore + 0.5) break;
            }
            else break;
        }
    }
    else
    {
        for (double cap : { 3.0, 0.0 })
        {
            juce::AudioBuffer<float> cand (work);
            LoudnessOutcome o2 = loudnessStage (cand, sr, targetLufs, ceilingDbtp, cap);
            const double gap = std::abs (crestOf (cand, sr) - refCrest);
            if (gap < bestGap - 0.05 && loudOk (o2))
            {
                best = juce::AudioBuffer<float> (cand);
                out = o2;
                bestGap = gap;
                if (gap <= crestGapBefore + 0.5) break;
            }
        }
    }
    return best;
}
} // namespace

bool undoDuke (MasterResult& r)
{
    if (r.dukeUndone || ! r.duke.applied() || r.preDukeStreaming.getNumSamples() == 0)
        return false;
    r.streaming = juce::AudioBuffer<float> (r.preDukeStreaming);
    r.cd        = juce::AudioBuffer<float> (r.preDukeCd);
    r.streamingAnalysis = r.preDukeStreamingAnalysis;
    r.cdAnalysis        = r.preDukeCdAnalysis;
    r.dukeUndone = true;
    return true;
}

MasterResult masterTrack (const juce::AudioBuffer<float>& userAudio, double sampleRate,
                          const TrackAnalysis& user, const TrackAnalysis& ref,
                          Strength strength, const StageCallback& onStage, bool withDuke)
{
    MasterResult r;
    const double amount = strengthAmount (strength);
    auto stage = [&] (const char* s, double p) { if (onStage) onStage (s, p); };

    stage ("Reading the reference...", 0.08);
    r.distanceBefore = matchDistance (user, ref);
    // Crest gap before any processing — the crest guard's reference
    // point (fix pass #4, R2): a render may chase the reference
    // crest, but it must not end FARTHER from it than the original.
    const double crestGapBefore = std::abs (user.crestDb - ref.crestDb);

    // ---- Match candidate: EQ -> dynamics -> width, with a per-band
    // overshoot guard (Duke D6). Broad averaged EQ stages can push an
    // individual band PAST the reference (their skirts land in
    // neighbouring bands, and share renormalisation moves bands no
    // stage touched), so the candidate is re-measured per band and a
    // small corrective servo (below) pulls any band that ends FARTHER
    // from the reference than the user's original back toward its
    // intended position.
    std::array<double, kNumBands> diff {};
    for (int b = 0; b < kNumBands; ++b)
        diff[(size_t) b] = ref.bandDb[(size_t) b] - user.bandDb[(size_t) b];
    auto stageGains = computeStageGains (diff, amount);

    // Per-band servo (Duke D6): find the worst offending band on a
    // measured candidate — a band sitting FARTHER from the reference
    // than the user's original — and correct THAT band with one
    // narrow peaking filter at its centre (clamped to +/-3 dB per
    // round), then re-measure. Two earlier forms failed on the bench:
    // trimming the covering stage (the offender is usually share
    // renormalisation from every OTHER stage, not that stage), and
    // stage-averaged residual EQ (neighbouring bands sharing a stage
    // hold opposite-signed residuals, so the average drove the
    // offender the wrong way). One band, one filter, real feedback.
    auto worstOffender = [&] (const BandBalance& cb, int& bandOut, double& corrOut) {
        bandOut = -1; corrOut = 0.0;
        double worst = 0.3;   // must exceed the before-gap by more than this
        for (int b = 0; b < kNumBands; ++b)
        {
            const double gapBefore = std::abs (user.bandDb[(size_t) b] - ref.bandDb[(size_t) b]);
            const double gapAfter  = std::abs (cb.bandDb[(size_t) b] - ref.bandDb[(size_t) b]);
            if (gapAfter - gapBefore > worst)
            {
                worst = gapAfter - gapBefore;
                bandOut = b;
                const double target = user.bandDb[(size_t) b]
                                    + amount * (ref.bandDb[(size_t) b] - user.bandDb[(size_t) b]);
                corrOut = juce::jlimit (-3.0, 3.0, target - cb.bandDb[(size_t) b]);
            }
        }
        return bandOut >= 0 && std::abs (corrOut) > 0.15;
    };

    auto buildCandidate = [&] (const std::array<double, 6>& gains) {
        juce::AudioBuffer<float> work (userAudio);   // the original is never touched
        applyEqStages (work, sampleRate, gains);
        // Servo BEFORE dynamics/width, so those stages see (and are
        // measured on) the corrected spectrum.
        for (int iter = 0; iter < 6; ++iter)
        {
            int band; double corr;
            if (! worstOffender (bandBalance (work, sampleRate), band, corr)) break;
            applyBandCorrection (work, sampleRate, band, corr);
        }
        applyDynamics (work, sampleRate, ref.crestDb, amount);
        applyWidth (work, ref.widthDb, amount);
        return work;
    };

    stage ("Matching tone...", 0.30);
    juce::AudioBuffer<float> work = buildCandidate (stageGains);
    // Final verification — through a loudness-stage PROBE. The
    // limiter is not band-neutral: its gain dips land exactly on the
    // low-frequency peaks, so the low bands' average power falls and
    // their neighbours' shares rise (the 120-250 Hz band grew ~2-4 dB
    // in the loudness stage alone on the Duke pair, invisible to any
    // pre-loudness check). So the offender test runs on a copy of the
    // candidate pushed through the real streaming loudness stage, and
    // the correction is applied to the candidate itself.
    for (int iter = 0; iter < 3; ++iter)
    {
        juce::AudioBuffer<float> probe (work);
        loudnessStage (probe, sampleRate, MasterTargets::streamingLufs,
                       MasterTargets::streamingCeilingDbtp);
        int band; double corr;
        if (! worstOffender (bandBalance (probe, sampleRate), band, corr)) break;
        applyBandCorrection (work, sampleRate, band, corr);
    }
    stage ("Matching tone...", 0.45);

    // CD loudness: reference-matched (partial move toward the reference).
    r.cdTargetLufs = juce::jlimit (-23.0, -8.0,
        user.integratedLufs + (ref.integratedLufs - user.integratedLufs) * amount);
    r.streamingTargetLufs = MasterTargets::streamingLufs;

    // ---- Duke the Engineer -------------------------------------------
    // Duke judges the MATCHED candidate against plain engineering
    // standards (not the reference) and makes small announced moves.
    // He runs BEFORE the loudness / true-peak staging below, so the
    // Streaming -14 LUFS / -1 dBTP and CD targets are staged on the
    // Duke-shaped audio and still measure on target. The pre-Duke
    // candidate is kept so the pre-Duke renders can be produced for
    // UNDO DUKE (bit-exact restore).
    juce::AudioBuffer<float> preDukeWork;
    if (withDuke)
    {
        stage ("Duke is listening...", 0.55);
        preDukeWork = juce::AudioBuffer<float> (work);
        r.duke = runDukePass (work, sampleRate);
        if (r.duke.applied())
            stage ("Duke is shaping...", 0.62);
    }

    stage ("Setting loudness...", 0.72);
    // Streaming master (crest-guarded render, fix pass #4 R2).
    LoudnessOutcome streamOutcome;
    r.streaming = renderGuarded (work, sampleRate, MasterTargets::streamingLufs,
                                 MasterTargets::streamingCeilingDbtp,
                                 ref.crestDb, crestGapBefore, streamOutcome);
    r.streamingRate = sampleRate;
    r.streamingAnalysis = analyseTrack (r.streaming, sampleRate);

    // CD master: same matched processing, CD loudness + rate + ceiling.
    stage ("Setting loudness...", 0.84);
    auto cdWork = AudioFileIO::resampled (work, sampleRate, MasterTargets::cdSampleRate);
    LoudnessOutcome cdOutcome;
    r.cd = renderGuarded (cdWork, MasterTargets::cdSampleRate, r.cdTargetLufs,
                          MasterTargets::cdCeilingDbtp,
                          ref.crestDb, crestGapBefore, cdOutcome);
    r.cdAnalysis = analyseTrack (r.cd, MasterTargets::cdSampleRate);

    r.streamingReached = streamOutcome.reached;
    r.cdReached = cdOutcome.reached;
    if (! r.streamingReached || ! r.cdReached)
        r.loudnessNote = "Held back by the peak ceiling \xe2\x80\x94 NuFinish would not crush your track to force the number.";

    // Pre-Duke renders for UNDO DUKE: identical staging, no Duke moves.
    if (withDuke && r.duke.applied())
    {
        LoudnessOutcome preOutcome;
        r.preDukeStreaming = renderGuarded (preDukeWork, sampleRate, MasterTargets::streamingLufs,
                                            MasterTargets::streamingCeilingDbtp,
                                            ref.crestDb, crestGapBefore, preOutcome);
        r.preDukeStreamingAnalysis = analyseTrack (r.preDukeStreaming, sampleRate);
        auto preCd = AudioFileIO::resampled (preDukeWork, sampleRate, MasterTargets::cdSampleRate);
        LoudnessOutcome preCdOutcome;
        r.preDukeCd = renderGuarded (preCd, MasterTargets::cdSampleRate, r.cdTargetLufs,
                                     MasterTargets::cdCeilingDbtp,
                                     ref.crestDb, crestGapBefore, preCdOutcome);
        r.preDukeCdAnalysis = analyseTrack (r.preDukeCd, MasterTargets::cdSampleRate);
    }

    r.distanceAfter = matchDistance (r.streamingAnalysis, ref);

    // Plain-language chased lines with measured deltas — honest about
    // direction (Duke D4): an axis that moved AWAY says "away", in a
    // positive number. (The old wording printed regressions as a
    // negative "closer", e.g. "crest moved -0.9 dB closer".)
    auto axisLine = [] (const juce::String& name, double gapBefore, double gapAfter,
                        const juce::String& unit) {
        const double moved = gapBefore - gapAfter;   // positive = closer
        if (moved > 0.05)
            return name + " - moved " + juce::String (moved, 1) + unit + " closer to the reference";
        if (moved < -0.05)
            return name + " - moved " + juce::String (-moved, 1) + unit + " away from the reference";
        return name + " - stayed about the same";
    };
    double tonalBefore = 0.0, tonalAfter = 0.0;
    for (int b = 0; b < kNumBands; ++b)
    {
        tonalBefore += std::abs (user.bandDb[(size_t) b] - ref.bandDb[(size_t) b]);
        tonalAfter  += std::abs (r.streamingAnalysis.bandDb[(size_t) b] - ref.bandDb[(size_t) b]);
    }
    tonalBefore /= kNumBands; tonalAfter /= kNumBands;
    r.chasedLines.add (axisLine ("Tonal balance", tonalBefore, tonalAfter, " dB"));
    r.chasedLines.add ("Loudness - streaming master at " + juce::String (r.streamingAnalysis.integratedLufs, 1)
                       + " LUFS (target " + juce::String (r.streamingTargetLufs, 1) + "), CD master at "
                       + juce::String (r.cdAnalysis.integratedLufs, 1) + " LUFS (target "
                       + juce::String (r.cdTargetLufs, 1) + ")"
                       + (r.loudnessNote.isNotEmpty() ? " - held back by the peak ceiling" : ""));
    {
        const double wBefore = std::abs (user.weightShare - ref.weightShare);
        const double wAfter  = std::abs (r.streamingAnalysis.weightShare - ref.weightShare);
        const double moved = wBefore - wAfter;
        if (moved > 0.005)
            r.chasedLines.add ("Weight - low end moved " + juce::String (moved, 2) + " closer in share");
        else if (moved < -0.005)
            r.chasedLines.add ("Weight - low end moved " + juce::String (-moved, 2) + " farther in share");
        else
            r.chasedLines.add ("Weight - low end stayed about the same in share");
    }
    r.chasedLines.add (axisLine ("Width", std::abs (user.widthDb - ref.widthDb),
                                 std::abs (r.streamingAnalysis.widthDb - ref.widthDb), " dB"));
    r.chasedLines.add (axisLine ("Dynamics - crest", std::abs (user.crestDb - ref.crestDb),
                                 std::abs (r.streamingAnalysis.crestDb - ref.crestDb), " dB"));

    stage ("Writing your masters...", 0.95);
    r.ok = true;
    return r;
}
} // namespace nufinish
