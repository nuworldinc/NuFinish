//==============================================================================
/** NuFinishShot — renders the REAL built app UI to PNGs for the face
    pass, using short synthetic fixtures so every value on the face is
    a real measurement, never the stills' placeholder text:
      empty.png        — fresh app, both zones waiting.
      loaded-match.png — both tracks in, grade + report visible.
      progress.png     — MASTER IT mid-pass, stage line visible
                         ("Duke is shaping..." — Duke's pass is a
                         named stage of the flow).
      result.png       — after a completed master, both exports listed.
      playing.png      — the same result state mid-playback: the one
                         player showing STOP + MASTER selected, the
                         playhead line on your track's waveform.
      duke-result.png  — result state after mastering a track with a
                         KNOWN defect (a harsh presence boost), showing
                         Duke's announced move list + UNDO DUKE.
    Usage: NuFinishShot <outDir> <fixtureDir> */
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "../Source/App/MainComponent.h"
#include "../Source/Engine/AudioFileIO.h"
#include "Synth.h"
#include <cstdio>

static bool snap (MainComponent& c, const juce::File& file)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), false, 1.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    if (! stream.openedOk()) return false;
    juce::PNGImageFormat png;
    return png.writeImageToStream (img, stream);
}

// The known defect for the Duke shot: a +6 dB presence-band boost
// (bell at 5 kHz, Q 1.0) — measurable harshness, exactly what Duke's
// ear is built to catch.
static void addHarshness (juce::AudioBuffer<float>& buf, double sr)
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

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 3) { std::printf ("usage: NuFinishShot <outDir> <fixtureDir>\n"); return 2; }
    juce::File outDir (juce::String (argv[1]).unquoted());
    juce::File fixDir (juce::String (argv[2]).unquoted());
    outDir.createDirectory();
    fixDir.createDirectory();

    nufinish::AudioFileIO io;
    const auto userFile = fixDir.getChildFile ("shot-user.wav");
    const auto refFile  = fixDir.getChildFile ("shot-reference.wav");
    // Shot fixtures are transient-rich, music-like material (see
    // Synth.h): steady-noise fixtures draw as solid blocks no matter
    // how honestly they are rendered, because their per-column peaks
    // never vary. The bench keeps its own fixtures untouched.
    auto shotUser = Synth::makeShotTrack (8.0);
    io.writeWav (userFile, shotUser, Synth::SR, 24);
    // Shot reference: the SAME musical material as the user track,
    // given a real but moderate mastering-style difference (a little
    // brighter, a little wider, ~3.5 LU louder) — a pairing that can
    // honestly earn the STRONG MATCH state the approved still shows.
    // (The bench keeps the extreme pair; the face pass should show a
    // good pairing graded as one, with real measured values.)
    auto shotRef = juce::AudioBuffer<float> (shotUser);
    {
        double lpL = 0.0, lpR = 0.0;
        for (int i = 0; i < shotRef.getNumSamples(); ++i)
        {
            double l = shotRef.getSample (0, i), r = shotRef.getSample (1, i);
            lpL += 0.18 * (l - lpL); lpR += 0.18 * (r - lpR);
            l += 0.32 * (l - lpL);   // brightness
            r += 0.32 * (r - lpR);
            const double m = 0.5 * (l + r), s = 0.5 * (l - r) * 1.3;  // a touch wider
            shotRef.setSample (0, i, (float) ((m + s) * 1.35));
            shotRef.setSample (1, i, (float) ((m - s) * 1.35));
        }
    }
    io.writeWav (refFile, shotRef, Synth::SR, 24);

    int failures = 0;
    MainComponent comp;
    comp.setSize (2048, 1152);

    if (! snap (comp, outDir.getChildFile ("empty.png"))) { std::printf ("empty shot FAILED\n"); ++failures; }
    else std::printf ("empty.png OK\n");

    if (! comp.loadTrackSync (userFile, false)) { std::printf ("user load FAILED\n"); ++failures; }
    if (! comp.loadTrackSync (refFile, true))   { std::printf ("ref load FAILED\n"); ++failures; }
    if (! snap (comp, outDir.getChildFile ("loaded-match.png"))) { std::printf ("loaded shot FAILED\n"); ++failures; }
    else std::printf ("loaded-match.png OK (grade: %s)\n", comp.gradeText().toRawUTF8());

    // Duke asking: the same loaded state, captured under the name
    // the gate review uses for the invitation face (portrait +
    // "WANT A HAND?" + LET DUKE TAKE THE MASTER strip at rest).
    if (! snap (comp, outDir.getChildFile ("duke-asking.png"))) { std::printf ("duke asking shot FAILED\n"); ++failures; }
    else std::printf ("duke-asking.png OK\n");

    // Progress state: MASTER IT mid-pass with Duke's stage line.
    comp.setProgressForShot ("Duke is shaping...", 0.55);
    if (! snap (comp, outDir.getChildFile ("progress.png"))) { std::printf ("progress shot FAILED\n"); ++failures; }
    else std::printf ("progress.png OK\n");
    comp.clearProgressForShot();

    if (! comp.runMasterSync()) { std::printf ("master FAILED\n"); ++failures; }
    if (! snap (comp, outDir.getChildFile ("result.png"))) { std::printf ("result shot FAILED\n"); ++failures; }
    else std::printf ("result.png OK\n");

    // Mid-playback: the player (set to MASTER by the completed
    // pass) started at 35% — the playhead line rides your track's
    // waveform, and the player shows STOP with MASTER selected.
    comp.playAtFractionForShot (0.35);
    if (! snap (comp, outDir.getChildFile ("playing.png"))) { std::printf ("playing shot FAILED\n"); ++failures; }
    else std::printf ("playing.png OK\n");

    // Duke result: a fresh component, a user track with a KNOWN harsh
    // defect, and a reference cut from the same (also harsh) material —
    // so the match itself leaves the harshness in place and Duke's ear
    // (standards, not the reference) is what catches it.
    {
        auto dukeUser = Synth::makeShotCleanTrack (8.0);
        addHarshness (dukeUser, Synth::SR);
        auto dukeRef = juce::AudioBuffer<float> (dukeUser);
        dukeRef.applyGain (1.3f);
        const auto dukeUserFile = fixDir.getChildFile ("shot-duke-user.wav");
        const auto dukeRefFile  = fixDir.getChildFile ("shot-duke-reference.wav");
        io.writeWav (dukeUserFile, dukeUser, Synth::SR, 24);
        io.writeWav (dukeRefFile, dukeRef, Synth::SR, 24);

        MainComponent dukeComp;
        dukeComp.setSize (2048, 1152);
        if (! dukeComp.loadTrackSync (dukeUserFile, false)) { std::printf ("duke user load FAILED\n"); ++failures; }
        if (! dukeComp.loadTrackSync (dukeRefFile, true))   { std::printf ("duke ref load FAILED\n"); ++failures; }
        if (! dukeComp.runMasterSync()) { std::printf ("duke master FAILED\n"); ++failures; }
        if (! snap (dukeComp, outDir.getChildFile ("duke-result.png"))) { std::printf ("duke shot FAILED\n"); ++failures; }
        else std::printf ("duke-result.png OK\n");
        // Duke engaged: the expanded v5 panel — lit portrait, the
        // comparison table, WHAT DUKE DID with his moves listed.
        if (! snap (dukeComp, outDir.getChildFile ("duke-engaged.png"))) { std::printf ("duke engaged shot FAILED\n"); ++failures; }
        else std::printf ("duke-engaged.png OK\n");
    }

    std::printf ("%s (%d failures)\n", failures == 0 ? "ALL SHOTS OK" : "SHOT FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
