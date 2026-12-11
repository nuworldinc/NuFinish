#pragma once
#include "Analysis.h"
#include <juce_core/juce_core.h>
#include <vector>

//==============================================================================
/** ENGINE SLOT — now occupied by DUKE THE ENGINEER (Sonny's decision,
    Dec 11, 2026, stated twice: "Put Duke inside of the new finisher. I
    do want his ear and him sitting inside of new finisher." This
    supersedes Marcus's earlier OUT call; the engine is IN v1 scope.)

    Duke is a REAL, conservative, measurement-driven corrective pass
    that runs inside the mastering flow AFTER the reference match and
    BEFORE the final loudness / true-peak staging. He judges the
    candidate master against plain engineering standards — NOT against
    the reference (that is the match's job; this is Duke's ear).

    THE CONTRACT (unchanged from the slot's original terms, now kept by
    a real engine):
      1. ANNOUNCED + VISIBLE — every move is listed in plain language
         with its measured amount in the result panel; the progress
         stage line names the pass ("Duke is listening..." / "Duke is
         shaping..."). Nothing silent, nothing hidden. If nothing
         exceeds a threshold, Duke makes NO moves and says so plainly.
      2. UNDOABLE — the mastering result keeps the pre-Duke renders;
         UNDO DUKE restores them bit-exactly (see MasterResult in
         MatchEngine.h). A/B ORIGINAL remains the ultimate override —
         the user's ear outranks the engine.
      3. BIT-CLEAN DRY COPY — the user's original audio/file is never
         modified; Duke works on the in-memory candidate copy only.
      4. OFFLINE ONLY — everything is computed locally from the local
         analysis; no network access, ever (the app is built with
         JUCE_WEB_BROWSER=0 and JUCE_USE_CURL=0).

    WHAT DUKE CHECKS (thresholds + caps are the constants below and in
    the README; moves are SMALL, full-mix appropriate, and fire only
    when a measured threshold is honestly exceeded):
      - Harshness:    presence band (4-8 kHz) sitting too far above the
                      mid bands -> gentle bell cut at 5 kHz.
      - Sibilance:    8-16 kHz band spiking above the 2-4 kHz band ->
                      gentle bell cut at 10 kHz (retuned in fix pass
                      #4: the old 8.5 kHz / Q 1.2 bell only partially
                      reached sibilant energy at ~10.5 kHz).
      - Low-mid mud:  a LOCAL low-mid BULGE — the 120-500 Hz densities
                      sitting above the spectral-slope line drawn
                      between the neighbouring bands (60-120 Hz and
                      500-1k) — -> gentle bell cut at 280 Hz, scaled
                      to the measured bulge. (Fix pass #4 recalibration:
                      the old test, low-mid density vs the mids, fired
                      on the natural ~3 dB/octave slope of almost every
                      real mix; a bulge above the track's OWN slope is
                      what mud actually is.)
      - Thin / light: low bands (20-120 Hz) far below the track's own
                      average balance -> gentle low-shelf lift at 90 Hz.
      - Width:        side energy ABOVE the mid (+1 dB — genuinely
                      over-wide) -> side trimmed toward -3 dB, capped.
                      A collapsed / near-mono record is LEFT ALONE and
                      Duke says why: widening it would mean inventing
                      content, and Duke never invents content.
      - Dynamics:     crest below the sane floor (6 dB — over-crushed)
                      -> gentle expansion relief (max +2 dB), the
                      in-chain equivalent of easing the limiter drive.
    Duke never re-arranges, never adds content, never touches the
    performance. On silence / near-silence he never fires at all. */
namespace nufinish
{
namespace duke
{
// Thresholds (a move fires only past these) and caps (a move never
// exceeds these), all dB unless noted. Documented in README.md too.
constexpr double kHarshExcessDb   = 3.0;   // presence vs mids
constexpr double kHarshCapDb      = 3.0;
constexpr double kSibExcessDb     = 3.5;   // 8-16k vs 2-4k
constexpr double kSibCapDb        = 2.5;
constexpr double kMudBulgeDb      = 1.8;   // low-mid bulge over the track's own slope line
constexpr double kMudCapDb        = 3.0;
constexpr double kThinDeficitDb   = 5.0;   // lows vs own average
constexpr double kThinCapDb       = 2.5;
constexpr double kWideCeilingDb   = 1.0;   // side/mid ratio ceiling
constexpr double kWideTargetDb    = -3.0;  // trim toward here
constexpr double kWideCapDb       = 4.0;
constexpr double kCrestFloorDb    = 6.0;   // below this = over-crushed
constexpr double kReliefCapDb     = 2.0;   // max expansion relief
constexpr double kSilenceRmsDbfs  = -60.0; // near-silence: never fire
} // namespace duke

struct DukeMove
{
    juce::String id;         // "harshness" / "sibilance" / "mud" / "weight" / "width" / "dynamics"
    juce::String line;       // plain language, shown in the result panel
    double amountDb = 0.0;   // signed, as announced (EQ gain / side trim / relief)
    double freqHz = 0.0;     // EQ centre, 0 when not an EQ move
};

struct DukeReport
{
    bool listened = false;        // the pass ran on real (non-silent) audio
    bool skippedSilent = false;   // silence / near-silence: never fires
    std::vector<DukeMove> moves;  // applied moves only (empty = nothing needed touching)
    juce::StringArray lines;      // every announced line, incl. "left alone" notes
    TrackAnalysis before;         // candidate analysis before the pass
    TrackAnalysis after;          // candidate analysis after the pass
    bool applied() const { return ! moves.empty(); }
};

/** Run Duke's pass on a candidate master buffer IN PLACE (the buffer
    is already a copy — the user's original is never passed here).
    Returns the announced report; re-measurement is included. */
DukeReport runDukePass (juce::AudioBuffer<float>& candidate, double sampleRate);
} // namespace nufinish
