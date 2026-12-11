#pragma once
#include "Analysis.h"
#include "EngineSlot.h"
#include <functional>

//==============================================================================
/** The NuFinish match + mastering engine — its own module, deliberately
    decoupled from the UI. This is also the seam the future advisory
    engine (see EngineSlot.h) will slot into: it consumes TrackAnalysis
    values and produces processed audio + a plain-language report; it
    never touches files, the network, or the user's original (the dry
    copy stays bit-clean — processing always works on a copy).

    Chain: match EQ (per-band gain toward the reference, scaled by
    strength) -> gentle bus compression toward the reference crest ->
    width adjustment toward the reference -> loudness / true-peak
    stage per target. The loudness stage's drive loop carries a
    soft-clip stall breaker for sparse / very-high-crest material
    (fix pass #4, R3), and every render passes a crest guard that
    verifies the rendered crest against the reference and backs off
    rather than ending farther from it than the original (R2).

    Strengths scale the computed correction monotonically:
    GENTLE 0.4 / BALANCED 0.7 / STRONG 1.0. */
namespace nufinish
{
enum class Strength { gentle, balanced, strong };
double strengthAmount (Strength s);
juce::String strengthName (Strength s);

/** Targets written by ONE mastering pass.
    STREAMING: -14.0 LUFS integrated, -1.0 dBTP ceiling, WAV 24-bit at
               the source sample rate.
    CD:        44.1 kHz / 16-bit WAV, -0.3 dBTP ceiling; loudness is the
               reference-matched loudness (the user's loudness moved
               toward the reference by the strength amount, clamped to
               [-23, -8] LUFS), NOT the streaming normalization. */
struct MasterTargets
{
    static constexpr double streamingLufs = -14.0;
    static constexpr double streamingCeilingDbtp = -1.0;
    static constexpr double cdCeilingDbtp = -0.3;
    static constexpr double cdSampleRate = 44100.0;
};

struct MasterResult
{
    bool ok = false;
    juce::AudioBuffer<float> streaming;   // at source sample rate
    double streamingRate = 0.0;
    juce::AudioBuffer<float> cd;          // at 44.1 kHz
    TrackAnalysis streamingAnalysis;      // re-measured from the result
    TrackAnalysis cdAnalysis;
    double cdTargetLufs = 0.0;
    double streamingTargetLufs = MasterTargets::streamingLufs;
    // Loudness honesty (Duke D2/D3): whether each target was actually
    // reached (within 0.5 LU) and, when one was not, ONE plain line
    // explaining why — shown on the result panel. Empty when both
    // targets were reached.
    bool streamingReached = false;
    bool cdReached = false;
    juce::String loudnessNote;
    // Plain-language per-item deltas for the report panel.
    juce::StringArray chasedLines;        // "Tonal balance - moved X dB closer"
    double distanceBefore = 0.0;
    double distanceAfter = 0.0;

    // Duke the Engineer (EngineSlot.h): the corrective pass that ran
    // on the candidate after the match, before loudness staging.
    DukeReport duke;
    bool dukeUndone = false;
    // Pre-Duke renders (same loudness staging, no Duke moves) — kept
    // so UNDO DUKE can restore them bit-exactly. Empty when Duke made
    // no moves (nothing to undo).
    juce::AudioBuffer<float> preDukeStreaming;
    juce::AudioBuffer<float> preDukeCd;
    TrackAnalysis preDukeStreamingAnalysis;
    TrackAnalysis preDukeCdAnalysis;
};

using StageCallback = std::function<void (const juce::String& stage, double progress01)>;

/** Run the full mastering pass on a COPY of the user's audio.
    userAudio is never modified. Duke's pass runs by default
    (withDuke); the bench runs withDuke=false to produce the pre-Duke
    master the undo path must reproduce bit-exactly. */
MasterResult masterTrack (const juce::AudioBuffer<float>& userAudio, double sampleRate,
                          const TrackAnalysis& user, const TrackAnalysis& ref,
                          Strength strength, const StageCallback& onStage = {},
                          bool withDuke = true);

/** UNDO DUKE: restore the pre-Duke renders bit-exactly. Returns false
    when there is nothing to undo (Duke made no moves, or already
    undone). After undo, exports written from the result are the
    pre-Duke versions. */
bool undoDuke (MasterResult& r);
} // namespace nufinish
