#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

//==============================================================================
/** NuFinish's offline analysis: everything the match grade and the
    mastering engine are built on, measured from the actual decoded
    audio on the user's own machine. No mock values anywhere.

    - Tonal balance: average magnitude spectrum (FFT) in 10 bands,
      expressed in dB relative to the track's total band energy.
    - Loudness: BS.1770 integrated LUFS (K-weighted, absolute + relative
      gated, measured on a 48 kHz analysis copy so the published
      48 kHz K-weighting coefficients apply exactly) and an LRA-style
      dynamics spread from 3-second short-term loudness percentiles.
    - Weight: share of total energy in the 20-120 Hz bands.
    - Width: side/mid RMS ratio (dB) and interchannel correlation.
    - Dynamics: crest factor (true peak dBFS - RMS dBFS) + LRA.
    - True peak: 8x oversampled maximum by polyphase windowed-sinc
      (Kaiser) interpolation — the construction external oversampled
      meters use. (The original 4x Lagrange estimator under-read
      transient material by up to ~1.9 dB; see Analysis.cpp.) */
namespace nufinish
{
constexpr int kNumBands = 10;
// Band edges in Hz; band i spans [edges[i], edges[i+1]).
extern const double kBandEdges[kNumBands + 1];
extern const char*  kBandNames[kNumBands];

struct TrackAnalysis
{
    bool valid = false;
    std::array<double, kNumBands> bandDb {};   // relative tonal balance, dB
    double integratedLufs = -70.0;
    double loudnessRange = 0.0;                // LRA-style, LU
    double weightShare = 0.0;                  // 0..1 low-band energy share
    double widthDb = -60.0;                    // side/mid ratio, dB
    double correlation = 0.0;                  // -1..1
    double crestDb = 0.0;                      // true peak - RMS
    double truePeakDbtp = -70.0;
    double rmsDbfs = -70.0;
    bool silent = false;
};

/** Full analysis of a decoded buffer at its own sample rate. */
TrackAnalysis analyseTrack (const juce::AudioBuffer<float>& audio, double sampleRate);

/** BS.1770 integrated LUFS only (used to verify exports). */
double integratedLufs (const juce::AudioBuffer<float>& audio, double sampleRate);

/** 8x-oversampled true peak in dBTP (polyphase windowed-sinc). */
double truePeakDbtp (const juce::AudioBuffer<float>& audio, double sampleRate);

/** Tonal balance only (the FFT band measurement from analyseTrack,
    without the loudness / true-peak work): relative band levels in dB
    plus the low-band weight share. Used by the mastering engine's
    per-band overshoot guard to re-measure a candidate cheaply. */
struct BandBalance
{
    std::array<double, kNumBands> bandDb {};
    double weightShare = 0.0;
};
BandBalance bandBalance (const juce::AudioBuffer<float>& audio, double sampleRate);

/** ABSOLUTE level of one frequency range: mean FFT band power in dB
    (per-block average, mid signal), NOT normalised by the track's
    total energy. Band shares renormalise whenever any other band
    moves, so a share-based re-measure can hide a real cut (Duke's
    re-bench: a real -3.0 dB harshness cut moved the share-density
    yardstick only -0.20 dB). Duke's post-move verification therefore
    uses this absolute measure (Fix pass #4, R5). */
double absoluteBandDb (const juce::AudioBuffer<float>& audio, double sampleRate,
                       double loHz, double hiHz);

/** Composite match distance between a track and a reference: a weighted
    sum of tonal (mean |band dB diff|), width, crest and loudness gaps.
    Lower = closer. This is THE distance the grade and Duke's
    monotonicity bench are built on. */
double matchDistance (const TrackAnalysis& a, const TrackAnalysis& ref);

enum class MatchGrade { strong, fair, poor };

struct PairingReport
{
    MatchGrade grade = MatchGrade::poor;
    juce::String gradeText;      // "STRONG MATCH" / "FAIR MATCH" / "POOR MATCH - RISKY"
    juce::String plainLine;      // one honest sentence about the pairing
    double distance = 0.0;
};

/** Honest pairing grade: steps down from STRONG MATCH; a poor pairing
    says so plainly. */
PairingReport gradePairing (const TrackAnalysis& user, const TrackAnalysis& ref);
} // namespace nufinish
