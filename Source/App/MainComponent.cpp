#include "MainComponent.h"
#include "BinaryData.h"
#include <cmath>

namespace
{
const juce::Colour kGoldLight (0xfff6dc8e);
const juce::Colour kGold      (0xffd9a441);
const juce::Colour kGoldDeep  (0xff9a741f);
const juce::Colour kCream     (0xfff3e5bb);
const juce::Colour kDim       (0xff8a7a52);
const juce::Colour kPanelEdge (0xff6e5a26);
const juce::Colour kSilver    (0xffd7dde6);

juce::Font serif (float h, bool bold = false)
{
    return juce::Font (juce::FontOptions().withName (juce::Font::getDefaultSerifFontName())
                                          .withHeight (h).withStyle (bold ? "Bold" : "Regular"));
}
juce::Font sans (float h, bool bold = false)
{
    return juce::Font (juce::FontOptions().withHeight (h).withStyle (bold ? "Bold" : "Regular"));
}

void goldGradient (juce::Graphics& g, juce::Rectangle<float> r)
{
    juce::ColourGradient grad (juce::Colour (0xffffedb5), r.getCentreX(), r.getY(),
                               juce::Colour (0xffb57f1e), r.getCentreX(), r.getBottom(), false);
    grad.addColour (0.45, juce::Colour (0xfff3cd72));
    g.setGradientFill (grad);
}

// Polished gradient gold for text (title / byline): bright at the top,
// deep at the baseline — depth, not flat cream.
void goldTextGradient (juce::Graphics& g, juce::Rectangle<int> r)
{
    juce::ColourGradient grad (juce::Colour (0xfffff0b8), (float) r.getCentreX(), (float) r.getY(),
                               juce::Colour (0xffc07f22), (float) r.getCentreX(), (float) r.getBottom(), false);
    grad.addColour (0.55, juce::Colour (0xfff6dc8e));
    g.setGradientFill (grad);
}

// Letterspaced caps, drawn character by character (JUCE has no
// tracking control): used for the nameplate and the Duke strip's
// closing line, which the approved v5 faces set in tracked gold caps.
void drawTrackedText (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> r,
                      float tracking, juce::Justification just = juce::Justification::centred)
{
    const auto font = g.getCurrentFont();
    float width = 0.0f;
    for (int i = 0; i < text.length(); ++i)
        width += juce::GlyphArrangement::getStringWidth (font, text.substring (i, i + 1)) + (i > 0 ? tracking : 0.0f);
    float x = (float) r.getX();
    if (just.getFlags() & juce::Justification::horizontallyCentred) x += ((float) r.getWidth() - width) * 0.5f;
    else if (just.getFlags() & juce::Justification::right) x += (float) r.getWidth() - width;
    const float baseline = (float) r.getCentreY() + font.getAscent() * 0.5f - 1.0f;
    for (int i = 0; i < text.length(); ++i)
    {
        const auto ch = text.substring (i, i + 1);
        g.drawSingleLineText (ch, juce::roundToInt (x), juce::roundToInt (baseline));
        x += juce::GlyphArrangement::getStringWidth (font, ch) + tracking;
    }
}

void drawInsetPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::Image& tex)
{
    const auto rf = r.toFloat();
    // Deep-black inset: the panel texture itself carries the blue-black
    // fall-off and brush grain (rebuilt assets); no flat fill on top.
    if (tex.isValid())
    {
        g.saveState();
        g.reduceClipRegion (r);
        g.drawImage (tex, rf);
        g.restoreState();
    }
    else
    {
        g.setColour (juce::Colour (0xff07090e));
        g.fillRoundedRectangle (rf, 10.0f);
    }
    // Glass sheen: a SOFT corner sheen — a diagonal gradient that fades
    // out by the panel's middle, clipped to the rounded inset. (The old
    // hard-edged grey triangle is gone.)
    {
        g.saveState();
        juce::Path clip;
        clip.addRoundedRectangle (rf, 10.0f);
        g.reduceClipRegion (clip);
        juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.075f), rf.getX(), rf.getY(),
                                    juce::Colours::white.withAlpha (0.0f),
                                    rf.getX() + rf.getWidth() * 0.55f, rf.getY() + rf.getHeight() * 0.85f, false);
        g.setGradientFill (sheen);
        g.fillRect (rf);
        g.restoreState();
    }
    g.setColour (kPanelEdge);
    g.drawRoundedRectangle (rf, 10.0f, 1.6f);
    // Recessed-well cues: a soft gold light catching the top inner
    // edge and a dark fall at the bottom, so the panel reads as set
    // INTO the plate rather than pasted on it.
    {
        juce::ColourGradient topLight (kGoldLight.withAlpha (0.20f), rf.getX(), rf.getY(),
                                       kGoldLight.withAlpha (0.0f), rf.getX(), rf.getY() + 26.0f, false);
        g.setGradientFill (topLight);
        g.fillRoundedRectangle (rf.withHeight (26.0f), 10.0f);
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        g.fillRect (rf.withTop (rf.getBottom() - 14.0f).withLeft (rf.getX() + 10.0f).withRight (rf.getRight() - 10.0f));
    }
}

enum class PillStyle { lit, dark, dimmed, faintOutline };

void drawPillStyled (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label,
                     PillStyle style, juce::Font font)
{
    const auto rf = r.toFloat();
    const float radius = rf.getHeight() * 0.5f;
    if (style == PillStyle::lit)
    {
        // Bloom + seat shadow first (OUTSIDE the silhouette): lit
        // gold in the approved faces spills a soft glow onto the dark
        // panel around it and sits proud of the surface. Flat
        // mustard with no spill reads as a wireframe — the send-back.
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (rf.translated (0.0f, 3.0f), radius);
        g.setColour (kGold.withAlpha (0.16f));
        g.fillRoundedRectangle (rf.expanded (7.0f, 7.0f), radius + 7.0f);
        g.setColour (kGold.withAlpha (0.10f));
        g.fillRoundedRectangle (rf.expanded (13.0f, 13.0f), radius + 13.0f);
        // Clean polished gold: everything (gradient, top light, bottom
        // shade) is clipped to the pill silhouette, so no grey notches
        // can appear at the corners.
        g.saveState();
        juce::Path clip;
        clip.addRoundedRectangle (rf, radius);
        g.reduceClipRegion (clip);
        goldGradient (g, rf);
        g.fillRect (rf);
        g.setColour (juce::Colour (0xfffff3c0).withAlpha (0.30f));
        g.fillRect (rf.withHeight (rf.getHeight() * 0.45f));
        g.setColour (juce::Colour (0xff7a5210).withAlpha (0.25f));
        g.fillRect (rf.withTop (rf.getBottom() - rf.getHeight() * 0.22f));
        g.restoreState();
        g.setColour (juce::Colour (0xff8a5f14).withAlpha (0.85f));
        g.drawRoundedRectangle (rf, radius, 1.2f);
        g.setColour (juce::Colour (0xff2a1d05));
    }
    else if (style == PillStyle::faintOutline)
    {
        // Standing default, controls not yet live: dark pill, faint
        // gold outline, dim-cream label (the empty-state BALANCED).
        g.setColour (juce::Colour (0xff11141a));
        g.fillRoundedRectangle (rf, radius);
        g.setColour (kGold.withAlpha (0.55f));
        g.drawRoundedRectangle (rf, radius, 1.4f);
        g.setColour (kCream.withAlpha (0.75f));
    }
    else
    {
        g.setColour (juce::Colour (0xff11141a));
        g.fillRoundedRectangle (rf, radius);
        const bool dim = style == PillStyle::dimmed;
        g.setColour (dim ? kDim.withAlpha (0.5f) : kGoldDeep);
        g.drawRoundedRectangle (rf, radius, 1.4f);
        g.setColour (dim ? kDim.withAlpha (0.55f) : kCream);
    }
    g.setFont (font);
    g.drawText (label, r, juce::Justification::centred, false);
}

void drawPill (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label,
               bool lit, bool dimmed, juce::Font font)
{
    drawPillStyled (g, r, label, lit ? PillStyle::lit
                                 : dimmed ? PillStyle::dimmed : PillStyle::dark, font);
}

// A transport pill: the standard pill body, with the play/stop icon
// drawn as a path next to the word — a path, not a font glyph, so
// the triangle renders identically on every platform. Lit while
// its source is playing (the button is then the STOP button).
void drawPlayButton (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label,
                     bool enabled, bool playing)
{
    const auto style = ! enabled ? PillStyle::dimmed
                       : playing ? PillStyle::lit : PillStyle::dark;
    drawPillStyled (g, r, "", style, sans (22.0f, true));
    const auto ink = style == PillStyle::lit     ? juce::Colour (0xff2a1d05)
                     : style == PillStyle::dimmed ? kDim.withAlpha (0.55f)
                                                  : kCream;
    const auto font = sans (22.0f, true);
    const juce::String word = playing ? "STOP" : label;
    const float iconW = playing ? 13.0f : 14.0f, gap = 9.0f;
    const float textW = juce::GlyphArrangement::getStringWidth (font, word);
    const float ix = (float) r.getCentreX() - (iconW + gap + textW) * 0.5f;
    const float cy = (float) r.getCentreY();
    g.setColour (ink);
    if (playing)
    {
        g.fillRect (juce::Rectangle<float> (ix, cy - 6.5f, 13.0f, 13.0f));
    }
    else
    {
        juce::Path tri;
        tri.addTriangle (ix, cy - 8.0f, ix, cy + 8.0f, ix + 14.0f, cy);
        g.fillPath (tri);
    }
    g.setFont (font);
    const int textX = (int) (ix + iconW + gap);
    g.drawText (word, juce::Rectangle<int> (textX, r.getY(), r.getRight() - textX, r.getHeight()),
                juce::Justification::centredLeft, false);
}

void drawChip (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text)
{
    g.setColour (juce::Colour (0xff14181f));
    g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (kGoldDeep);
    g.drawRoundedRectangle (r.toFloat(), 8.0f, 1.2f);
    g.setColour (kCream);
    g.setFont (sans (21.0f, true));
    g.drawText (text, r, juce::Justification::centred, false);
}

juce::String formatDuration (double seconds)
{
    const int total = (int) std::round (seconds);
    return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
}
juce::String formatSpec (const nufinish::DecodedTrack& t)
{
    const double khz = t.sampleRate / 1000.0;
    juce::String rate = (std::abs (khz - std::round (khz)) < 0.01)
        ? juce::String ((int) std::round (khz)) + " kHz"
        : juce::String (khz, 1) + " kHz";
    return rate + (t.bitsPerSample > 0 ? " / " + juce::String (t.bitsPerSample) + "-bit" : "");
}
} // namespace

MainComponent::MainComponent()
{
    faceBg   = juce::ImageCache::getFromMemory (BinaryData::face_bg_png, BinaryData::face_bg_pngSize);
    panelTex = juce::ImageCache::getFromMemory (BinaryData::panel_tex_png, BinaryData::panel_tex_pngSize);
    screwImg = juce::ImageCache::getFromMemory (BinaryData::screw_png, BinaryData::screw_pngSize);
    dukePortrait = juce::ImageCache::getFromMemory (BinaryData::duke_portrait_png, BinaryData::duke_portrait_pngSize);
    setSize (2048, 1152);

    deviceManager.initialiseWithDefaultDevices (0, 2);
    sourcePlayer.setSource (&player);
    deviceManager.addAudioCallback (&sourcePlayer);
    startTimerHz (8);
}

MainComponent::~MainComponent()
{
    deviceManager.removeAudioCallback (&sourcePlayer);
    sourcePlayer.setSource (nullptr);
}

void MainComponent::timerCallback()
{
    finishLoadIfReady();
    finishMasterIfReady();
    // While the player runs, repaint at 30 Hz so the playhead line
    // rides the waveform smoothly; the standing 8 Hz is plenty for
    // everything else the timer polls.
    const bool playing = player.isPlaying();
    if (playing != fastRepaint)
    {
        fastRepaint = playing;
        startTimerHz (playing ? 30 : 8);
    }
    repaint();
}

//==============================================================================
void MainComponent::chooseFile (bool reference)
{
    chooser = std::make_unique<juce::FileChooser> (
        reference ? "Choose the reference track" : "Choose your track",
        juce::File{}, nufinish::AudioFileIO::filePatterns());
    auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    chooser->launchAsync (flags, [this, reference] (const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (f.existsAsFile()) startLoad (f, reference);
    });
}

void MainComponent::startLoad (const juce::File& file, bool reference)
{
    if (loadPending) return;
    loadPending = true; loadPendingRef = reference;
    loadFuture = std::async (std::launch::async, [this, file, reference]() {
        LoadJob job; job.reference = reference;
        job.track = io.decode (file, job.error);
        if (job.track.isValid()) job.an = nufinish::analyseTrack (job.track.audio, job.track.sampleRate);
        return job;
    });
}

void MainComponent::finishLoadIfReady()
{
    if (! loadPending) return;
    if (loadFuture.wait_for (std::chrono::milliseconds (0)) != std::future_status::ready) return;
    auto job = loadFuture.get();
    loadPending = false;
    auto& slot = job.reference ? refTrack : userTrack;
    auto& slotAn = job.reference ? refAn : userAn;
    auto& slotErr = job.reference ? refError : userError;
    auto& slotPeaks = job.reference ? refPeaks : userPeaks;
    auto& slotRms = job.reference ? refRms : userRms;
    slot = std::move (job.track);
    slotAn = job.an;
    slotErr = job.error;
    if (slot.isValid())
    {
        computePeaks (slot, slotPeaks, slotRms);
        result = {};           // a new track invalidates any old master
        dukeSelected = false;
        playerSource = 1;      // back to the pre-master default: ORIGINAL
    }
    if (userTrack.isValid() && refTrack.isValid())
    {
        report = nufinish::gradePairing (userAn, refAn);
        haveReport = true;
    }
    else
    {
        haveReport = false;
    }
    repaint();
}

bool MainComponent::loadTrackSync (const juce::File& file, bool reference)
{
    juce::String error;
    auto track = io.decode (file, error);
    if (! track.isValid()) { (reference ? refError : userError) = error; return false; }
    auto an = nufinish::analyseTrack (track.audio, track.sampleRate);
    if (reference) { refTrack = std::move (track); refAn = an; computePeaks (refTrack, refPeaks, refRms); }
    else           { userTrack = std::move (track); userAn = an; computePeaks (userTrack, userPeaks, userRms); }
    if (userTrack.isValid() && refTrack.isValid())
    {
        report = nufinish::gradePairing (userAn, refAn);
        haveReport = true;
    }
    repaint();
    return true;
}

void MainComponent::computePeaks (const nufinish::DecodedTrack& t, std::vector<float>& out,
                                  std::vector<float>& outRms) const
{
    // Column count matches the design inner width (805 - 2*26 = 753)
    // exactly, so columns tile 1:1 with pixels — no skipped x offsets
    // (a 750-column pass left 1px background gaps at x 250/501/752,
    // which read as dark vertical lines through the waveform body).
    constexpr int cols = 753;
    out.assign (cols, 0.0f);
    outRms.assign (cols, 0.0f);
    const int n = t.audio.getNumSamples();
    if (n == 0) return;
    for (int c = 0; c < cols; ++c)
    {
        const int lo = (int) ((juce::int64) c * n / cols);
        const int hi = (int) ((juce::int64) (c + 1) * n / cols);
        float peak = 0.0f;
        double sumSq = 0.0;
        int count = 0;
        for (int ch = 0; ch < t.audio.getNumChannels(); ++ch)
        {
            const auto* d = t.audio.getReadPointer (ch);
            for (int i = lo; i < hi; ++i)
            {
                peak = juce::jmax (peak, std::abs (d[i]));
                sumSq += (double) d[i] * d[i];
                ++count;
            }
        }
        out[(size_t) c] = peak;
        outRms[(size_t) c] = count > 0 ? (float) std::sqrt (sumSq / count) : 0.0f;
    }
}

//==============================================================================
void MainComponent::startMaster()
{
    if (masterPending || ! hasBothTracks()) return;
    masterPending = true;
    masterProgress = 0.0;
    saveMessage.clear();
    {
        const juce::ScopedLock sl (stageLock);
        masterStageText = "Reading the reference...";
    }
    auto userAudio = userTrack.audio;   // copy for the worker
    const double sr = userTrack.sampleRate;
    const auto uAn = userAn, rAn = refAn;
    const auto str = strength;
    masterFuture = std::async (std::launch::async, [this, userAudio, sr, uAn, rAn, str]() {
        return nufinish::masterTrack (userAudio, sr, uAn, rAn, str,
            [this] (const juce::String& stage, double p) {
                const juce::ScopedLock sl (stageLock);
                masterStageText = stage;
                masterProgress = p;
            });
    });
}

void MainComponent::finishMasterIfReady()
{
    if (! masterPending || ! masterFuture.valid()) return;
    if (masterFuture.wait_for (std::chrono::milliseconds (0)) != std::future_status::ready) return;
    result = masterFuture.get();
    masterPending = false;
    masterProgress = 1.0;
    if (result.ok)
    {
        const bool wrote = writeResultsToDisk();
        dukeSelected = result.duke.listened || result.duke.applied();
        playerSource = 2;   // spec: the player flips live to MASTER on completion
        if (wrote)
        {
            // The moment a master lands, open the folder it landed
            // in, so the user SEES the two files sitting there —
            // proof on screen, not a line in a manual. (Only here:
            // the undo flow's intermediate write and the shot seam
            // never pop the folder.)
            streamingOutFile.getParentDirectory().startAsProcess();
        }
    }
    repaint();
}

bool MainComponent::runMasterSync()
{
    if (! hasBothTracks()) return false;
    result = nufinish::masterTrack (userTrack.audio, userTrack.sampleRate, userAn, refAn, strength);
    if (result.ok) { writeResultsToDisk(); dukeSelected = result.duke.listened || result.duke.applied(); playerSource = 2; }
    repaint();
    return result.ok;
}

void MainComponent::setProgressForShot (const juce::String& stage, double progress01)
{
    masterPending = true;
    masterProgress = progress01;
    const juce::ScopedLock sl (stageLock);
    masterStageText = stage;
    repaint();
}

bool MainComponent::performUndoDuke()
{
    if (! result.ok) return false;
    if (! nufinish::undoDuke (result)) return false;
    writeResultsToDisk();   // exports on disk become the pre-Duke versions
    dukeSelected = false;
    saveMessage.clear();    // any earlier "Saved:" line named the pre-undo master
    repaint();
    return true;
}

bool MainComponent::writeResultsToDisk()
{
    auto dir = userTrack.file.getParentDirectory().getChildFile ("NuFinish Masters");
    dir.createDirectory();
    const auto base = userTrack.file.getFileNameWithoutExtension();
    streamingOutFile = dir.getChildFile (base + " (Streaming Master).wav");
    cdOutFile        = dir.getChildFile (base + " (CD Master).wav");
    const bool streamOk = io.writeWav (streamingOutFile, result.streaming, result.streamingRate, 24);
    const bool cdOk     = io.writeWav (cdOutFile, result.cd, nufinish::MasterTargets::cdSampleRate, 16);
    return streamOk && cdOk;
}

//==============================================================================
// The one player. Three sources, one PLAY/STOP button, one switch:
//   REFERENCE (tag 2) — the reference file, as-is.
//   ORIGINAL  (tag 1) — the user's track; once a master exists it is
//                       gain-compensated to the master's loudness, so
//                       the ear judges tone, not volume (the A/B
//                       loudness match this face has always done).
//   MASTER    (tag 3) — the streaming master.
bool MainComponent::playerSourceAvailable (int source) const
{
    return source == 0 ? refTrack.isValid()
         : source == 1 ? userTrack.isValid()
                       : result.ok;
}

void MainComponent::startPlayer (int positionSamples)
{
    if (! playerSourceAvailable (playerSource)) return;
    const juce::AudioBuffer<float>* buf = nullptr;
    double gainDb = 0.0;
    int tag = 0;
    if (playerSource == 0)      { buf = &refTrack.audio;    tag = 2; }
    else if (playerSource == 2) { buf = &result.streaming;  tag = 3; }
    else
    {
        buf = &userTrack.audio; tag = 1;
        if (result.ok)
            gainDb = result.streamingAnalysis.integratedLufs - userAn.integratedLufs;
    }
    if (buf == nullptr || buf->getNumSamples() == 0) return;
    player.setBuffer (*buf, gainDb);
    player.setTag (tag);
    if (positionSamples >= buf->getNumSamples()) return;   // at/past the end: stay stopped, cleanly
    if (positionSamples > 0) player.setPositionSamples (positionSamples);
    player.play();
}

void MainComponent::togglePlayer()
{
    const int tag = player.getTag();
    if (player.isPlaying() && tag >= 1 && tag <= 3) { player.stop(); return; }
    startPlayer (0);
}

void MainComponent::selectPlayerSource (int source)
{
    // The source switch. Choosing a new source while the player is
    // running restarts that source at the position the old one had
    // reached — the music keeps going from the same place (clamped
    // to the new source's end by startPlayer if it is shorter).
    if (source == playerSource || ! playerSourceAvailable (source)) return;
    const int tag = player.getTag();
    const bool running = player.isPlaying() && tag >= 1 && tag <= 3;
    const int pos = running ? player.getPositionSamples() : 0;
    playerSource = source;
    if (running) startPlayer (pos);
    repaint();
}

void MainComponent::playAtFractionForShot (double fraction)
{
    if (! playerSourceAvailable (playerSource)) return;
    const int len = playerSource == 0 ? refTrack.audio.getNumSamples()
                  : playerSource == 2 ? result.streaming.getNumSamples()
                                      : userTrack.audio.getNumSamples();
    startPlayer ((int) (fraction * (double) len));
    repaint();
}

void MainComponent::saveResult (bool cd)
{
    if (! result.ok) return;
    const auto src = cd ? cdOutFile : streamingOutFile;
    chooser = std::make_unique<juce::FileChooser> (
        cd ? "Save the CD master as" : "Save the streaming master as", src, "*.wav");
    auto flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
               | juce::FileBrowserComponent::warnAboutOverwriting;
    chooser->launchAsync (flags, [this, cd, src] (const juce::FileChooser& fc) {
        const auto dest = fc.getResult();
        if (dest == juce::File{}) return;   // backed out — nothing to report
        // The automatic copy beside the track IS the master, bit
        // for bit; copy it where the user pointed. If the copy
        // cannot be made, write the master straight from memory —
        // and if that fails too, the face says so, plainly.
        bool ok = dest == src || src.copyFileTo (dest);
        if (! ok)
            ok = io.writeWav (dest, cd ? result.cd : result.streaming,
                              cd ? nufinish::MasterTargets::cdSampleRate : result.streamingRate,
                              cd ? 16 : 24);
        saveMessage = ok ? "Saved: " + dest.getFileName()
                         : "Save failed - that file could not be written.";
        saveMessageIsError = ! ok;
        if (ok) dest.revealToUser();   // show the saved file in its folder
        repaint();
    });
}

//==============================================================================
bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).existsAsFile()) return true;
    return false;
}

void MainComponent::filesDropped (const juce::StringArray& files, int x, int)
{
    if (files.isEmpty()) return;
    startLoad (juce::File (files[0]), x >= 1024);
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    if (result.ok)
    {
        if (result.duke.applied() && ! result.dukeUndone && dukeUndoButton().contains (p))
        {
            performUndoDuke();
            return;
        }
    }
    else if (dukeButton().contains (p))
    {
        dukeSelected = true;   // face state only: Duke is invited in;
        repaint();             // his pass itself runs inside MASTER IT,
        return;                // exactly as the engine already works
    }
    for (int i = 0; i < 3; ++i)
        if (strengthPill (i).contains (p))
        {
            strength = i == 0 ? nufinish::Strength::gentle
                     : i == 2 ? nufinish::Strength::strong : nufinish::Strength::balanced;
            repaint(); return;
        }
    // The one player: PLAY/STOP toggles the chosen source; the
    // REFERENCE | ORIGINAL | MASTER switch selects it (mid-play
    // flips keep the position — see selectPlayerSource).
    if (playerPlayButton().contains (p)) { togglePlayer(); repaint(); return; }
    for (int s = 0; s < 3; ++s)
        if (playerSegment (s).contains (p)) { selectPlayerSource (s); return; }
    // Save-as buttons (result state only).
    if (result.ok && saveStreamingButton().contains (p)) { saveResult (false); return; }
    if (result.ok && saveCdButton().contains (p)) { saveResult (true); return; }
    if (masterButton().contains (p) && hasBothTracks() && ! masterPending) { startMaster(); return; }
    if (userZone().contains (p)) { chooseFile (false); return; }
    if (refZone().contains (p))  { chooseFile (true);  return; }
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    if (faceBg.isValid()) g.drawImage (faceBg, bounds.toFloat());
    else g.fillAll (juce::Colour (0xff0a0e14));

    // Outer plate + corner screws. The plate ends at y=1088; the
    // footer line sits BELOW it, clear of the bottom screws, as in
    // the approved faces.
    const auto frame = juce::Rectangle<int> (26, 26, 1996, 1062);
    g.setColour (kGoldDeep.withAlpha (0.8f));
    g.drawRoundedRectangle (frame.toFloat(), 14.0f, 1.6f);
    if (screwImg.isValid())
    {
        const int s = 28;
        for (auto centre : { juce::Point<int> (75, 60), juce::Point<int> (1973, 60),
                             juce::Point<int> (75, 1060), juce::Point<int> (1973, 1060) })
            g.drawImage (screwImg, centre.x - s / 2, centre.y - s / 2, s, s,
                         0, 0, screwImg.getWidth(), screwImg.getHeight());
    }

    // Header — polished gradient gold, refined serif weight (the
    // approved title is elegant, not a heavy slab), with clear
    // breathing room between the tagline and the drop zones below.
    {
        const auto titleRect = juce::Rectangle<int> (0, 34, 2048, 72);
        goldTextGradient (g, titleRect);
        g.setFont (serif (64.0f));
        g.drawText ("NuFinish", titleRect, juce::Justification::centred, false);
        const auto byRect = juce::Rectangle<int> (0, 104, 2048, 34);
        goldTextGradient (g, byRect);
        g.setFont (serif (26.0f));
        g.drawText ("by Nu Legacy", byRect, juce::Justification::centred, false);
    }
    g.setColour (kCream);
    g.setFont (juce::Font (juce::FontOptions().withName (juce::Font::getDefaultSerifFontName())
                                              .withHeight (24.0f).withStyle ("Italic")));
    g.drawText ("Master toward the sound of the record you brought " + juce::String::charToString ((juce::juce_wchar) 0x2014) + " your song stays your song.",
                juce::Rectangle<int> (0, 140, 2048, 32), juce::Justification::centred, false);

    // Drop zones.
    auto drawZone = [&] (juce::Rectangle<int> z, const nufinish::DecodedTrack& t,
                         const nufinish::TrackAnalysis& an, const std::vector<float>& peaks,
                         const std::vector<float>& rms,
                         const juce::String& heading, const juce::String& prompt,
                         juce::Colour waveColour, bool reference) {
        drawInsetPanel (g, z, panelTex);
        g.setColour (kGoldLight);
        g.setFont (sans (30.0f, true));
        g.drawText (heading, z.withHeight (56).translated (0, 10), juce::Justification::centred, false);
        const bool tall = z.getHeight() > 400;
        const auto inner = z.reduced (26, 0).withY (z.getY() + (tall ? 84 : 62)).withHeight (tall ? 250 : 152);
        if (t.isValid())
        {
            // Waveform, as in the approved still: individual MIRRORED
            // peak SPIKES with real background showing between them,
            // even in the loudest passage. Three rules make that true
            // on continuous material (redo pass 3, Nia's send-back):
            //
            // 1. PITCH IS DECOUPLED FROM PIXELS. The 753 per-pixel
            //    peak columns are aggregated into buckets of ~3 px;
            //    each bucket draws ONE 1 px spike centred in the
            //    bucket, so ~2 px of panel background survives
            //    between every pair of spikes at any density. (At
            //    1 spike per pixel the lines touched and fused into
            //    one solid silhouette.)
            // 2. HEIGHTS KEEP THE TRACK'S DYNAMIC RANGE. Heights are
            //    normalised to ONE global reference — the track's own
            //    loudest moment, never a per-bucket reference — and
            //    run through an expansive curve (pow 2.2). Continuous
            //    material sits at a near-constant fraction of the peak
            //    (median ~0.43 here), so a near-linear curve draws it
            //    as a tall solid body; the expansive curve pulls the
            //    body down toward the centre line, lets quiet
            //    stretches fall away to almost nothing, and keeps the
            //    true transients standing at up to ~half the panel.
            // 3. THE GOLD GLOW IS A BLUR, NOT A FILL. On the reference
            //    side the tall spikes are first drawn into a small
            //    offscreen image and upscaled back with high-quality
            //    resampling, which blurs them into a soft low-alpha
            //    halo BEHIND the crisp spikes. The old per-spike 3 px
            //    rects at full pitch tiled edge-to-edge and read as
            //    flat fill, not bloom.
            //
            // Each spike's colour is graded by its own (uncurved)
            // height: dim steel -> bright silver-white on the left,
            // deep gold -> pale glowing gold on the right. Silence is
            // skipped, so honest gaps stay gaps, over a thin centre
            // line. There is no filled body and no RMS layer.
            juce::ignoreUnused (rms);
            float maxPeak = 0.05f;
            for (float p : peaks) maxPeak = juce::jmax (maxPeak, p);
            const float midY = (float) inner.getCentreY();
            const float halfH = inner.getHeight() * 0.46f;
            const int cols = (int) peaks.size();
            constexpr int bucketPitch = 3;   // px per bucket; spike is 1 px, centred
            const int buckets = juce::jmax (1, inner.getWidth() / bucketPitch);
            auto bucketNorm = [&] (int b) {
                const int c0 = (int) ((juce::int64) b * cols / buckets);
                const int c1 = juce::jmax (c0 + 1, (int) ((juce::int64) (b + 1) * cols / buckets));
                float peak = 0.0f;
                for (int c = c0; c < c1 && c < cols; ++c)
                    peak = juce::jmax (peak, peaks[(size_t) c]);
                return juce::jlimit (0.0f, 1.0f, peak / maxPeak);
            };
            auto heightFor = [&] (float norm) {
                return std::pow (norm, 2.2f) * halfH;
            };
            auto colourFor = [&] (float norm) {
                if (reference)
                {
                    // Deep gold -> gold -> pale glowing gold.
                    return norm < 0.5f ? kGoldDeep.interpolatedWith (kGold, norm * 2.0f)
                                       : kGold.interpolatedWith (juce::Colour (0xffffedb5), (norm - 0.5f) * 2.0f);
                }
                // Dim steel -> bright silver-white.
                return juce::Colour (0xff626b78).interpolatedWith (juce::Colour (0xfff4f8ff), norm);
            };
            if (reference)
            {
                // Soft gold bloom: tall spikes only, rendered small
                // and upscaled so resampling blurs them into a halo.
                const int gw = buckets, gh = juce::jmax (8, inner.getHeight() / bucketPitch);
                juce::Image glow (juce::Image::ARGB, gw, gh, true);
                {
                    juce::Graphics gg (glow);
                    const float gMid = gh * 0.5f;
                    gg.setColour (juce::Colour (0xffffe9a8));
                    for (int b = 0; b < buckets; ++b)
                    {
                        const float norm = bucketNorm (b);
                        if (norm < 0.50f) continue;   // bloom only behind tall spikes
                        const float h = juce::jmin (gMid, heightFor (norm) / (float) bucketPitch * 1.15f);
                        gg.drawVerticalLine (b, gMid - h, gMid + h);
                    }
                }
                g.saveState();
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.setOpacity (0.50f);
                g.drawImage (glow, inner.toFloat());
                g.restoreState();
            }
            // Peak spikes (the only crisp waveform layer).
            for (int b = 0; b < buckets; ++b)
            {
                const float norm = bucketNorm (b);
                if (norm < 0.02f) continue;   // honest silence stays a gap
                const int x = inner.getX() + b * bucketPitch + bucketPitch / 2;
                const float h = juce::jmax (1.0f, heightFor (norm));
                g.setColour (colourFor (norm).withAlpha (reference ? 0.95f : 0.92f));
                g.drawVerticalLine (x, midY - h, midY + h);
            }
            g.setColour (waveColour.withAlpha (0.22f));
            g.drawHorizontalLine ((int) midY, (float) inner.getX(), (float) inner.getRight());
            // Title / artist.
            g.setColour (kCream);
            g.setFont (sans (27.0f, true));
            g.drawText (t.title, z.withY (z.getBottom() - (tall ? 112 : 88)).withHeight (34), juce::Justification::centred, false);
            if (t.artist.isNotEmpty())
            {
                g.setFont (sans (23.0f));
                g.drawText (t.artist, z.withY (z.getBottom() - (tall ? 82 : 62)).withHeight (30), juce::Justification::centred, false);
            }
            // Chips.
            const auto chipsY = z.getBottom() - (tall ? 52 : 44);
            drawChip (g, { z.getCentreX() - 252, chipsY, 110, 36 }, formatDuration (t.durationSeconds()));
            drawChip (g, { z.getCentreX() - 130, chipsY, 168, 36 }, formatSpec (t));
            drawChip (g, { z.getCentreX() + 50,  chipsY, 150, 36 },
                      juce::String (an.integratedLufs, 1) + " LUFS");
        }
        else
        {
            // Empty: dashed border, thin elegant waveform icon, prompts.
            g.setColour (kGold.withAlpha (0.75f));
            const auto dashBox = inner.withHeight (300);
            const float dashes[] = { 7.0f, 6.0f };
            g.drawDashedLine (juce::Line<float> (dashBox.getTopLeft().toFloat(), dashBox.getTopRight().toFloat()), dashes, 2, 1.4f);
            g.drawDashedLine (juce::Line<float> (dashBox.getBottomLeft().toFloat(), dashBox.getBottomRight().toFloat()), dashes, 2, 1.4f);
            g.drawDashedLine (juce::Line<float> (dashBox.getTopLeft().toFloat(), dashBox.getBottomLeft().toFloat()), dashes, 2, 1.4f);
            g.drawDashedLine (juce::Line<float> (dashBox.getTopRight().toFloat(), dashBox.getBottomRight().toFloat()), dashes, 2, 1.4f);
            // Waveform icon: thin, elegant line as in the approved
            // empty still (not the old thick block line).
            juce::Path icon;
            const float cx = (float) dashBox.getCentreX(), cy = (float) dashBox.getY() + 118.0f;
            const float pts[][2] = { {-150,0},{-108,0},{-94,-26},{-80,44},{-64,-96},{-46,104},{-30,-62},{-14,74},{2,-84},{18,58},{34,-40},{50,22},{64,-14},{80,0},{150,0} };
            icon.startNewSubPath (cx + pts[0][0], cy + pts[0][1]);
            for (size_t i = 1; i < sizeof (pts) / sizeof (pts[0]); ++i) icon.lineTo (cx + pts[i][0], cy + pts[i][1]);
            juce::ColourGradient iconGrad (kGoldLight, cx - 150.0f, cy, kGoldDeep, cx + 150.0f, cy, false);
            g.setGradientFill (iconGrad);
            g.strokePath (icon, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setFont (sans (28.0f, true));
            g.setColour (kCream);
            g.drawText (prompt, dashBox.withY (dashBox.getY() + 218).withHeight (36), juce::Justification::centred, false);
            g.setFont (sans (22.0f));
            g.setColour (kDim);
            g.drawText ("or click to choose a file", dashBox.withY (dashBox.getY() + 262).withHeight (30), juce::Justification::centred, false);
            const auto& err = reference ? refError : userError;
            if (err.isNotEmpty())
            {
                g.setColour (juce::Colour (0xffe08a7a));
                g.setFont (sans (21.0f, true));
                g.drawText (err, z.withY (z.getBottom() - 46).withHeight (30), juce::Justification::centred, false);
            }
        }
    };
    drawZone (userZone(), userTrack, userAn, userPeaks, userRms, "YOUR TRACK", "Drop your finished mix here",
              kSilver, false);
    drawZone (refZone(), refTrack, refAn, refPeaks, refRms, "REFERENCE TRACK", "Drop the record you love here",
              kGold, true);

    // Playhead: while the player runs, a line rides the waveform
    // of the source being heard, at the engine's live position.
    // The MASTER is heard over YOUR TRACK's waveform — it is your
    // track, finished (same length, same shape family). The line
    // exists only while playing; stop or end and it is gone. (The
    // waveform band geometry mirrors drawZone's inner rect.)
    if (player.isPlaying() && player.getLengthSamples() > 0)
    {
        const int tag = player.getTag();
        if (tag >= 1 && tag <= 3)
        {
            const auto z = tag == 2 ? refZone() : userZone();
            const bool tall = z.getHeight() > 400;
            const auto inner = z.reduced (26, 0).withY (z.getY() + (tall ? 84 : 62))
                                                .withHeight (tall ? 250 : 152);
            const double frac = juce::jlimit (0.0, 1.0,
                (double) player.getPositionSamples() / (double) player.getLengthSamples());
            const float x = (float) inner.getX() + (float) (frac * (double) inner.getWidth());
            g.setColour (kGoldLight.withAlpha (0.25f));
            g.fillRect (x - 3.0f, (float) inner.getY(), 7.0f, (float) inner.getHeight());
            g.setColour (juce::Colour (0xfffff3c0).withAlpha (0.95f));
            g.fillRect (x - 1.0f, (float) inner.getY(), 2.0f, (float) inner.getHeight());
        }
    }

    // Arrow badge between the zones: polished bronze (dim when no
    // report yet, full gold gradient once the pairing is read).
    {
        const auto centre = juce::Point<float> (1024.0f, (float) userZone().getCentreY());
        juce::Rectangle<float> badge (centre.x - 38.0f, centre.y - 38.0f, 76.0f, 76.0f);
        if (haveReport)
        {
            goldGradient (g, badge);
            g.fillEllipse (badge);
            g.setColour (juce::Colour (0xff2a1d05));
        }
        else
        {
            juce::ColourGradient bronze (juce::Colour (0xffa87f35), badge.getX(), badge.getY(),
                                         juce::Colour (0xff4f3a16), badge.getRight(), badge.getBottom(), false);
            bronze.addColour (0.5, juce::Colour (0xff7d5f24));
            g.setGradientFill (bronze);
            g.fillEllipse (badge);
            g.setColour (kGold.withAlpha (0.55f));
            g.drawEllipse (badge, 1.4f);
            g.setColour (juce::Colour (0xff241a06));
        }
        g.setFont (sans (40.0f, true));
        g.drawText (juce::String::charToString ((juce::juce_wchar) 0x2192), badge.toNearestInt(), juce::Justification::centred, false);
    }

    // Match report panel — the v5 report in EVERY state (the Duke
    // strip below carries Duke; this panel is never replaced by a
    // file list). Bullets at rest, checkmarks once a master exists.
    {
        const auto panel = reportPanel();
        drawInsetPanel (g, panel, panelTex);
        if (haveReport)
        {
            const bool strong = report.grade == nufinish::MatchGrade::strong;
            const bool fair = report.grade == nufinish::MatchGrade::fair;
            const bool compact = panel.getHeight() < 130;
            auto pillRect = juce::Rectangle<int> (panel.getX() + 60, panel.getCentreY() - (compact ? 30 : 33),
                                                  compact ? 300 : 330, compact ? 60 : 66);
            if (strong) drawPill (g, pillRect, report.gradeText, true, false, sans (compact ? 25.0f : 27.0f, true));
            else
            {
                g.setColour (fair ? juce::Colour (0xff6b5518) : juce::Colour (0xff5c2320));
                g.fillRoundedRectangle (pillRect.toFloat(), (float) pillRect.getHeight() * 0.5f);
                g.setColour (kCream);
                g.setFont (sans (fair ? 25.0f : 19.0f, true));
                g.drawText (report.gradeText, pillRect, juce::Justification::centred, false);
            }
            const juce::String mark = result.ok ? juce::String::charToString ((juce::juce_wchar) 0x2713)
                                                 : juce::String::charToString ((juce::juce_wchar) 0x2022);
            g.setColour (kCream);
            g.setFont (sans (compact ? 23.0f : 26.0f, true));
            g.drawText ("What it chased", juce::Rectangle<int> { panel.getX() + 800, panel.getY() + (compact ? 10 : 14), 380, 30 }, juce::Justification::left, false);
            g.drawText ("What it left alone", juce::Rectangle<int> { panel.getX() + 1300, panel.getY() + (compact ? 10 : 14), 420, 30 }, juce::Justification::left, false);
            g.setFont (sans (compact ? 18.0f : 19.0f));
            const int rowStart = compact ? 42 : 47;
            const int rowStep = compact ? 15 : 16;
            const char* chased[] = { "Tonal balance", "Loudness", "Weight", "Width", "Dynamics" };
            const char* leftAlone[] = { "Your mix", "Your performances", "Your arrangement" };
            for (int i = 0; i < 5; ++i)
                g.drawText (mark + "  " + chased[i], juce::Rectangle<int> { panel.getX() + 812, panel.getY() + rowStart + i * rowStep, 380, 22 }, juce::Justification::left, false);
            for (int i = 0; i < 3; ++i)
                g.drawText (mark + "  " + leftAlone[i], juce::Rectangle<int> { panel.getX() + 1312, panel.getY() + rowStart + i * rowStep, 420, 22 }, juce::Justification::left, false);
            if (result.ok)
            {
                // The middle band of the panel (empty in the stills):
                // where the automatic masters live, in plain words —
                // and, after a SAVE press, its outcome instead,
                // success or failure, never silence.
                const auto band = juce::Rectangle<int> { panel.getX() + 380, panel.getY(), 400, panel.getHeight() };
                if (saveMessage.isNotEmpty())
                {
                    g.setColour (saveMessageIsError ? juce::Colour (0xffe08a7a) : kCream);
                    g.setFont (sans (18.0f, true));
                    g.drawFittedText (saveMessage, band.reduced (6, 0), juce::Justification::centred, 3, 1.0f);
                }
                else
                {
                    g.setColour (kCream.withAlpha (0.85f));
                    g.setFont (sans (17.0f));
                    g.drawText ("Your masters are saved in the",
                                band.withY (panel.getCentreY() - 26).withHeight (24), juce::Justification::centred, false);
                    g.drawText ("NuFinish Masters folder beside your track.",
                                band.withY (panel.getCentreY() + 2).withHeight (24), juce::Justification::centred, false);
                }
            }
        }
        else
        {
            g.setColour (kCream);
            g.setFont (sans (26.0f));
            const juce::String line = userTrack.isValid() ? "Add a reference track and NuFinish will read the match."
                                      : refTrack.isValid() ? "Add your track and NuFinish will read the match."
                                                           : "Add both tracks and NuFinish will read the match.";
            g.drawText (line, panel, juce::Justification::centred, false);
        }
    }

    // Duke strip — the approved v5 presentation, Sonny's Dec 11 call
    // ("I like it with his face on it"). At rest: portrait medallion +
    // nameplate, the invitation headline, LET DUKE TAKE THE MASTER,
    // and the closing line on its OWN bottom row. Engaged (a master
    // exists): the panel expands — lit portrait, status block, the
    // YOUR TRACK vs THE REFERENCE table, WHAT DUKE DID with every
    // move listed, UNDO DUKE'S MOVES, and the same closing line on
    // its own bottom row beside the nameplate.
    {
        const auto panel = dukePanel();
        drawInsetPanel (g, panel, panelTex);
        const bool engaged = engagedLayout();
        const juce::String closingLine = "BUILT FROM 20+ YEARS OF DISCIPLINE " + juce::String::charToString ((juce::juce_wchar) 0x2022) + " DUKE IS AN AI MASTERING ENGINE";
        auto drawNameplate = [&] (juce::Rectangle<int> r) {
            g.setColour (juce::Colour (0xff11141a));
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour (kGold.withAlpha (0.85f));
            g.drawRoundedRectangle (r.toFloat(), 4.0f, 1.2f);
            g.setColour (kGoldLight);
            g.setFont (sans (12.5f, true));
            drawTrackedText (g, "DUKE THE ENGINEER", r, 1.2f);
        };
        auto drawPortrait = [&] (juce::Rectangle<int> r, bool lit) {
            if (lit)
            {
                // Engaged = lit: a warm halo behind the rim, kept
                // tight to the medallion (soft steps, no banding, no
                // spill over the panel edge).
                g.setColour (kGold.withAlpha (0.05f));
                g.fillEllipse (r.toFloat().expanded (18.0f));
                g.setColour (kGold.withAlpha (0.07f));
                g.fillEllipse (r.toFloat().expanded (11.0f));
                g.setColour (kGold.withAlpha (0.10f));
                g.fillEllipse (r.toFloat().expanded (5.0f));
            }
            else
            {
                g.setColour (kGold.withAlpha (0.10f));
                g.fillEllipse (r.toFloat().expanded (6.0f));
            }
            if (dukePortrait.isValid())
            {
                // Full opacity, explicitly: the medallion is a
                // photographic element and must render at its own
                // values (an earlier pass inherited a faded state
                // and Duke rendered as a dark silhouette at rest).
                g.setOpacity (1.0f);
                g.drawImage (dukePortrait, r.getX(), r.getY(), r.getWidth(), r.getHeight(),
                             0, 0, dukePortrait.getWidth(), dukePortrait.getHeight());
            }
            g.setColour (lit ? kGoldLight : kGold.withAlpha (0.8f));
            g.drawEllipse (r.toFloat(), lit ? 2.2f : 1.6f);
        };

        if (! engaged)
        {
            // Medallion at the v5 full-face scale: ~1.14x the strip
            // height in duke-off v5, protruding ~30px above the
            // strip's top edge toward the report panel, nameplate
            // riding its lower rim.
            const auto portrait = juce::Rectangle<int> (panel.getX() + 46, panel.getY() - 30, 132, 132);
            drawPortrait (portrait, dukeSelected);
            drawNameplate ({ portrait.getCentreX() - 72, panel.getY() + 92, 144, 18 });
            g.setColour (kCream);
            g.setFont (sans (33.0f, true));
            g.drawText ("WANT A HAND? DUKE CAN TAKE", juce::Rectangle<int> { panel.getX() + 300, panel.getY() + 12, 700, 40 }, juce::Justification::left, false);
            g.drawText ("THE MASTER FROM HERE.", juce::Rectangle<int> { panel.getX() + 300, panel.getY() + 50, 700, 40 }, juce::Justification::left, false);
            // The invitation button: two-line polished gold, as drawn
            // in the v5 detail sheet.
            {
                const auto btn = dukeButton();
                if (dukeSelected)
                {
                    drawPill (g, btn, "DUKE IS ON IT", false, false, sans (22.0f, true));
                }
                else
                {
                    g.saveState();
                    juce::Path clip;
                    clip.addRoundedRectangle (btn.toFloat(), 28.0f);
                    g.reduceClipRegion (clip);
                    goldGradient (g, btn.toFloat());
                    g.fillRect (btn.toFloat());
                    g.setColour (juce::Colour (0xfffff3c0).withAlpha (0.30f));
                    g.fillRect (btn.toFloat().withHeight (btn.getHeight() * 0.45f));
                    g.restoreState();
                    g.setColour (kGold.withAlpha (0.20f));
                    g.fillRoundedRectangle (btn.toFloat().expanded (6.0f), 34.0f);
                    g.setColour (juce::Colour (0xff2a1d05));
                    g.setFont (sans (23.0f, true));
                    g.drawText ("LET DUKE TAKE", btn.withHeight (28).translated (0, 3), juce::Justification::centred, false);
                    g.drawText ("THE MASTER", btn.withHeight (28).translated (0, 27), juce::Justification::centred, false);
                }
            }
            g.setColour (kCream);
            g.setFont (sans (18.0f));
            g.drawText ("Or keep the controls yourself " + juce::String::charToString ((juce::juce_wchar) 0x2014) + " same tools, your hand.",
                        juce::Rectangle<int> { panel.getX() + 1090, panel.getY() + 76, 560, 22 }, juce::Justification::centred, false);
            // Closing line: its own bottom row, full width of the
            // strip to the right of the nameplate, full gold weight.
            g.setColour (kGoldLight);
            g.setFont (sans (15.5f, true));
            drawTrackedText (g, closingLine, juce::Rectangle<int> { panel.getX() + 190, panel.getBottom() - 24, panel.getWidth() - 210, 20 }, 1.6f);
        }
        else
        {
            const auto portrait = juce::Rectangle<int> (panel.getX() + 30, panel.getY() + 14, 172, 172);
            drawPortrait (portrait, ! result.dukeUndone);
            // Bottom row: nameplate left, closing line beside it.
            const auto bottomRow = juce::Rectangle<int> (panel.getX(), panel.getBottom() - 30, panel.getWidth(), 26);
            g.setColour (kGoldDeep.withAlpha (0.55f));
            g.drawHorizontalLine (bottomRow.getY(), (float) panel.getX() + 20.0f, (float) panel.getRight() - 20.0f);
            drawNameplate ({ panel.getX() + 28, bottomRow.getY() + 4, 176, 20 });
            g.setColour (kGoldLight);
            g.setFont (sans (16.5f, true));
            drawTrackedText (g, closingLine, juce::Rectangle<int> { panel.getX() + 224, bottomRow.getY() + 2, panel.getWidth() - 244, 22 }, 1.8f);

            // Status block.
            const int sx = panel.getX() + 228;
            g.setColour (kCream);
            g.setFont (sans (23.0f, true));
            g.drawText (result.dukeUndone ? "DUKE - UNDONE" : "DUKE IS ON THE MASTER",
                        juce::Rectangle<int> { sx, panel.getY() + 24, 320, 30 }, juce::Justification::left, false);
            g.setFont (sans (18.0f));
            if (result.dukeUndone)
            {
                g.drawText ("Back to the straight match master.",
                            juce::Rectangle<int> { sx, panel.getY() + 62, 320, 24 }, juce::Justification::left, false);
            }
            else
            {
                g.drawText ("Every move he made is listed.",
                            juce::Rectangle<int> { sx, panel.getY() + 62, 320, 24 }, juce::Justification::left, false);
                g.drawText ("Nothing is hidden.",
                            juce::Rectangle<int> { sx, panel.getY() + 88, 320, 24 }, juce::Justification::left, false);
            }
            if (result.loudnessNote.isNotEmpty())
            {
                // Loudness honesty (Duke D3): a missed target is
                // stated plainly. (The engine's note carries its
                // dash as raw bytes that render as a stray glyph on
                // the face; the sentence is re-set here for display,
                // wording unchanged.)
                g.setColour (juce::Colour (0xffe0a87a));
                g.setFont (sans (15.0f, true));
                if (result.loudnessNote.contains ("Held back by the peak ceiling"))
                {
                    // Drawn as three explicit lines: a single
                    // drawText call clips this sentence mid-word at
                    // the column edge instead of wrapping it (the
                    // send-back Nia caught), so the lines are laid
                    // out by hand inside the status column.
                    const auto dash = juce::String::charToString ((juce::juce_wchar) 0x2014);
                    g.drawText ("Held back by the peak ceiling " + dash, juce::Rectangle<int> { sx, panel.getY() + 122, 330, 20 }, juce::Justification::left, false);
                    g.drawText ("NuFinish would not crush your track", juce::Rectangle<int> { sx, panel.getY() + 143, 330, 20 }, juce::Justification::left, false);
                    g.drawText ("to force the number.", juce::Rectangle<int> { sx, panel.getY() + 164, 330, 20 }, juce::Justification::left, false);
                }
                else
                {
                    g.drawFittedText (result.loudnessNote, sx, panel.getY() + 122, 330, 62, juce::Justification::left, 3, 1.0f);
                }
            }

            // Centre table: YOUR TRACK vs THE REFERENCE (live data).
            const int cx = panel.getX() + 580;
            g.setColour (kGoldLight);
            g.setFont (sans (21.0f, true));
            g.drawText ("YOUR TRACK vs THE REFERENCE", juce::Rectangle<int> { cx, panel.getY() + 12, 470, 26 }, juce::Justification::centred, false);
            auto brightness = [] (const nufinish::TrackAnalysis& a) {
                return (a.bandDb[7] + a.bandDb[8] + a.bandDb[9]) / 3.0;
            };
            const double toneDiff = brightness (refAn) - brightness (userAn);
            const double weightDiff = refAn.weightShare - userAn.weightShare;
            const double widthDiff = refAn.widthDb - userAn.widthDb;
            const double dynDiff = refAn.loudnessRange - userAn.loudnessRange;
            struct Row { juce::String label, yours, ref; };
            const Row rows[] = {
                { "Loudness", "yours " + juce::String (userAn.integratedLufs, 1), "reference " + juce::String (refAn.integratedLufs, 1) + " LUFS" },
                { "Tone", toneDiff > 1.0 ? "yours darker" : toneDiff < -1.0 ? "yours brighter" : "yours close",
                          toneDiff > 1.0 ? "reference brighter" : toneDiff < -1.0 ? "reference darker" : "reference close" },
                { "Weight", weightDiff > 0.02 ? "yours light" : weightDiff < -0.02 ? "yours full" : "yours close",
                            weightDiff > 0.02 ? "reference full" : weightDiff < -0.02 ? "reference light" : "reference close" },
                { "Width", widthDiff > 1.5 ? "yours narrow" : widthDiff < -1.5 ? "yours wide" : "yours close",
                           widthDiff > 1.5 ? "reference wide" : widthDiff < -1.5 ? "reference narrow" : "reference close" },
                { "Dynamics", dynDiff < -1.5 ? "yours jumpy" : dynDiff > 1.5 ? "yours steady" : "yours close",
                              dynDiff < -1.5 ? "reference steady" : dynDiff > 1.5 ? "reference jumpy" : "reference close" },
            };
            g.setFont (sans (19.0f));
            for (int i = 0; i < 5; ++i)
            {
                const int y = panel.getY() + 48 + i * 27;
                g.setColour (kCream);
                g.setFont (sans (19.0f, true));
                g.drawText (rows[i].label, juce::Rectangle<int> { cx, y, 110, 24 }, juce::Justification::left, false);
                g.setFont (sans (19.0f));
                g.drawText (rows[i].yours, juce::Rectangle<int> { cx + 118, y, 165, 24 }, juce::Justification::left, false);
                g.setColour (kGold);
                g.drawText (juce::String::charToString ((juce::juce_wchar) 0x2192), juce::Rectangle<int> { cx + 283, y, 30, 24 }, juce::Justification::centred, false);
                g.setColour (kCream);
                g.drawText (rows[i].ref, juce::Rectangle<int> { cx + 318, y, 175, 24 }, juce::Justification::left, false);
            }

            // Right column: WHAT DUKE DID — every applied move, with
            // its measured amount, then UNDO DUKE'S MOVES.
            const int rx = panel.getX() + 1090;
            g.setColour (kGoldLight);
            g.setFont (sans (21.0f, true));
            g.drawText ("WHAT DUKE DID", juce::Rectangle<int> { rx, panel.getY() + 12, 620, 26 }, juce::Justification::centred, false);
            g.setColour (kCream);
            g.setFont (sans (19.0f));
            const juce::String check = juce::String::charToString ((juce::juce_wchar) 0x2713) + "  ";
            if (result.dukeUndone)
            {
                g.drawText ("Duke undone - back to the straight match master.",
                            juce::Rectangle<int> { rx + 20, panel.getY() + 48, 580, 24 }, juce::Justification::left, false);
            }
            else if (result.duke.applied())
            {
                const int maxMoves = juce::jmin (4, (int) result.duke.moves.size());
                for (int i = 0; i < maxMoves; ++i)
                {
                    // The engine's lines lead with "Duke ..." (they
                    // are announced that way in the progress/result
                    // copy); in this column the heading already names
                    // him, so the rows read as plain past-tense moves,
                    // as in the v5 face.
                    auto line = result.duke.moves[(size_t) i].line;
                    if (line.startsWith ("Duke ")) line = line.substring (5);
                    if (line.isNotEmpty()) line = line.substring (0, 1).toUpperCase() + line.substring (1);
                    g.drawText (check + line,
                                juce::Rectangle<int> { rx + 20, panel.getY() + 48 + i * 24, 590, 24 }, juce::Justification::left, false);
                }
                drawPill (g, dukeUndoButton(), "UNDO DUKE'S MOVES", false, false, sans (18.0f, true));
                g.setFont (sans (17.0f));
                g.drawText ("Your original is untouched.",
                            juce::Rectangle<int> { rx, panel.getY() + 188, 620, 22 }, juce::Justification::centred, false);
            }
            else
            {
                g.drawText (check + "Duke listened - nothing needed touching.",
                            juce::Rectangle<int> { rx + 20, panel.getY() + 48, 580, 24 }, juce::Justification::left, false);
                g.drawText (check + "Left your mix and vocals alone.",
                            juce::Rectangle<int> { rx + 20, panel.getY() + 72, 580, 24 }, juce::Justification::left, false);
            }
        }
    }

    // Control row.
    const bool controlsLive = haveReport || result.ok;
    g.setColour (controlsLive ? kCream : kDim);
    g.setFont (sans (25.0f, true));
    g.drawText ("MATCH STRENGTH", juce::Rectangle<int> { 175, 905, 530, 30 }, juce::Justification::centred, false);
    g.drawText ("TARGET", juce::Rectangle<int> { 830, 905, 390, 30 }, juce::Justification::centred, false);
    g.setColour ((userTrack.isValid() || refTrack.isValid() || result.ok) ? kCream : kDim);
    g.drawText ("A/B LISTEN", juce::Rectangle<int> { 1250, 905, 623, 30 }, juce::Justification::centred, false);
    const char* strengths[] = { "GENTLE", "BALANCED", "STRONG" };
    for (int i = 0; i < 3; ++i)
    {
        const bool selected = (i == 0 && strength == nufinish::Strength::gentle)
                           || (i == 1 && strength == nufinish::Strength::balanced)
                           || (i == 2 && strength == nufinish::Strength::strong);
        if (controlsLive)
            drawPill (g, strengthPill (i), strengths[i], selected, false, sans (22.0f, true));
        else if (selected)
            // Standing default while the controls are dark: BALANCED
            // stays faintly outlined (approved empty still).
            drawPillStyled (g, strengthPill (i), strengths[i], PillStyle::faintOutline, sans (22.0f, true));
        else
            drawPill (g, strengthPill (i), strengths[i], false, true, sans (22.0f, true));
    }
    drawPill (g, { 845, 940, 180, 48 }, "STREAMING", controlsLive, ! controlsLive, sans (22.0f, true));
    drawPill (g, { 1045, 940, 180, 48 }, "CD", controlsLive, ! controlsLive, sans (22.0f, true));
    // The one player: PLAY/STOP plus the REFERENCE | ORIGINAL |
    // MASTER source switch. A source lights only when it exists
    // (MASTER waits for a master); the chosen source shows
    // selected, and flipping the switch mid-play keeps the music
    // going from the same position on the new source.
    {
        const bool playerLive = userTrack.isValid() || refTrack.isValid() || result.ok;
        const int tag = player.getTag();
        drawPlayButton (g, playerPlayButton(), "PLAY", playerSourceAvailable (playerSource),
                        player.isPlaying() && tag >= 1 && tag <= 3);
        const auto sw = juce::Rectangle<int> (1374, 940, 499, 48);
        g.setColour (juce::Colour (0xff11141a));
        g.fillRoundedRectangle (sw.toFloat(), 24.0f);
        g.setColour (playerLive ? kGoldDeep : kDim.withAlpha (0.5f));
        g.drawRoundedRectangle (sw.toFloat(), 24.0f, 1.4f);
        const char* sourceNames[] = { "REFERENCE", "ORIGINAL", "MASTER" };
        for (int s = 0; s < 3; ++s)
        {
            const auto seg = playerSegment (s);
            const bool avail = playerSourceAvailable (s);
            if (s == playerSource && avail)
            {
                drawPill (g, seg, sourceNames[s], true, false, sans (19.0f, true));
            }
            else
            {
                g.setColour (avail ? kCream : kDim.withAlpha (0.55f));
                g.setFont (sans (19.0f, true));
                g.drawText (sourceNames[s], seg, juce::Justification::centred, false);
            }
        }
    }

    // MASTER IT (or progress).
    {
        const auto btn = masterButton();
        if (masterPending)
        {
            g.setColour (juce::Colour (0xff11141a));
            g.fillRoundedRectangle (btn.toFloat(), 29.0f);
            g.setColour (kGoldDeep);
            g.drawRoundedRectangle (btn.toFloat(), 29.0f, 1.6f);
            auto fill = btn.toFloat().withWidth ((float) (btn.getWidth() * masterProgress.load()));
            g.saveState();
            juce::Path pillClip;
            pillClip.addRoundedRectangle (btn.toFloat(), 29.0f);
            g.reduceClipRegion (pillClip);
            goldGradient (g, fill);
            g.fillRect (fill);
            g.restoreState();
            juce::String stageText;
            { const juce::ScopedLock sl (stageLock); stageText = masterStageText; }
            // Stage line stays legible on both halves: dark text over
            // the gold fill, cream over the unfilled part.
            g.setFont (sans (25.0f, true));
            g.saveState();
            g.reduceClipRegion (fill.toNearestInt());
            g.setColour (juce::Colour (0xff2a1d05));
            g.drawText (stageText, btn, juce::Justification::centred, false);
            g.restoreState();
            g.saveState();
            g.reduceClipRegion (btn.toFloat().withLeft (fill.getRight()).toNearestInt());
            g.setColour (kCream);
            g.drawText (stageText, btn, juce::Justification::centred, false);
            g.restoreState();
        }
        else
        {
            drawPill (g, btn, "MASTER IT", hasBothTracks() && ! masterPending, ! hasBothTracks(), sans (28.0f, true));
        }
    }

    // Save-as, flanking MASTER IT: the masters are already written
    // beside the track automatically (the report panel says where);
    // these write either master wherever the user chooses instead.
    // Shown once a master exists.
    if (result.ok)
    {
        drawPill (g, saveStreamingButton(), "SAVE STREAMING MASTER", true, false, sans (22.0f, true));
        drawPill (g, saveCdButton(), "SAVE CD MASTER", true, false, sans (22.0f, true));
    }

    // Honest line inside the plate; the footer line sits BELOW the
    // plate (plate bottom = 1088), clear of the corner screws.
    g.setColour (kCream.withAlpha (0.85f));
    g.setFont (juce::Font (juce::FontOptions().withName (juce::Font::getDefaultSerifFontName())
                                              .withHeight (22.0f).withStyle ("Italic")));
    g.drawText ("Your files stay on your computer " + juce::String::charToString ((juce::juce_wchar) 0x2014) + " NuFinish works offline.", juce::Rectangle<int> { 0, 1058, 2048, 26 }, juce::Justification::centred, false);
    g.setColour (kCream.withAlpha (0.78f));
    g.setFont (sans (19.0f, true));
    g.drawText ("LOCAL MASTERING " + juce::String::charToString ((juce::juce_wchar) 0x2022) + " NO UPLOAD", juce::Rectangle<int> { 64, 1098, 700, 26 }, juce::Justification::left, false);
    g.drawText ("NuFinish v1.0.0 " + juce::String::charToString ((juce::juce_wchar) 0x2022) + " by Nu Legacy", juce::Rectangle<int> { 2048 - 764, 1098, 700, 26 }, juce::Justification::right, false);
}
