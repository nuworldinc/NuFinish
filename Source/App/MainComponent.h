#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine/AudioFileIO.h"
#include "../Engine/Analysis.h"
#include "../Engine/MatchEngine.h"
#include "PlaybackEngine.h"
#include <atomic>
#include <future>

//==============================================================================
/** The NuFinish face, drawn to the approved v1 stills (2096x1184,
    designed here at 2048x1152 and scaled to the window by the app's
    ScaledContentComponent, the NuConsole pattern).

    All live elements are code-drawn: real waveforms from the decoded
    files, real measured chips, the honest match grade, strength pills,
    target chips, the loudness-matched A/B switch, and the MASTER IT
    progress/result states from the spec. Metalwork textures come from
    Assets/extract_assets.py (cropped from the approved stills). */
class MainComponent final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override {}
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    // Test/shot seams (used by NuFinishShot; same code paths as the UI).
    bool loadTrackSync (const juce::File& file, bool reference);
    bool runMasterSync();
    void setProgressForShot (const juce::String& stage, double progress01);
    void clearProgressForShot() { masterPending = false; masterProgress = 0.0; }
    bool performUndoDuke();
    void engageDukeForShot() { dukeSelected = true; repaint(); }
    void playAtFractionForShot (double fraction);
    bool hasBothTracks() const { return userTrack.isValid() && refTrack.isValid(); }
    bool hasResult() const { return result.ok; }
    juce::String gradeText() const { return report.gradeText; }

private:
    void timerCallback() override;
    void chooseFile (bool reference);
    void startLoad (const juce::File& file, bool reference);
    void finishLoadIfReady();
    void startMaster();
    void finishMasterIfReady();
    bool writeResultsToDisk();
    void computePeaks (const nufinish::DecodedTrack& t, std::vector<float>& out,
                       std::vector<float>& outRms) const;
    void togglePlayer();
    void startPlayer (int positionSamples);
    void selectPlayerSource (int source);
    bool playerSourceAvailable (int source) const;
    void saveResult (bool cd);

    // Layout (design coordinates, 2048x1152), banded as in the
    // approved v5 faces: header / track wells / match report / Duke
    // strip / controls. The middle flexes with state, exactly as the
    // v5 pair does: at rest the wells are tall and the Duke strip is
    // the invitation; once a master exists the wells compress and
    // the Duke panel expands to hold the comparison + his move list.
    bool engagedLayout() const { return result.ok; }
    juce::Rectangle<int> userZone()  const { return { 150, 178, 805, engagedLayout() ? 334 : 460 }; }
    juce::Rectangle<int> refZone()   const { return { 1093, 178, 805, engagedLayout() ? 334 : 460 }; }
    juce::Rectangle<int> reportPanel() const { return engagedLayout() ? juce::Rectangle<int> { 150, 522, 1748, 126 }
                                                                       : juce::Rectangle<int> { 150, 638, 1748, 134 }; }
    juce::Rectangle<int> dukePanel() const { return engagedLayout() ? juce::Rectangle<int> { 150, 658, 1748, 240 }
                                                                     : juce::Rectangle<int> { 150, 782, 1748, 116 }; }
    juce::Rectangle<int> masterButton() const { return { 774, 995, 500, 57 }; }
    juce::Rectangle<int> strengthPill (int i) const { return { 175 + i * 185, 940, 165, 48 }; }
    // The one player (where the A/B LISTEN pills used to sit, grown
    // left into the empty stretch of the control row): a PLAY/STOP
    // button plus the REFERENCE | ORIGINAL | MASTER source switch.
    // Sources: 0 = REFERENCE, 1 = ORIGINAL, 2 = MASTER.
    juce::Rectangle<int> playerPlayButton() const { return { 1250, 940, 110, 48 }; }
    juce::Rectangle<int> playerSegment (int source) const { return { 1374 + source * 166, 940, source == 2 ? 167 : 166, 48 }; }
    // Save-as buttons, flanking MASTER IT on its row (result state).
    juce::Rectangle<int> saveStreamingButton() const { return { 150, 999, 564, 48 }; }
    juce::Rectangle<int> saveCdButton() const { return { 1334, 999, 564, 48 }; }
    juce::Rectangle<int> dukeButton() const { const auto p = dukePanel(); return { p.getX() + 1090, p.getY() + 14, 560, 56 }; }
    juce::Rectangle<int> dukeUndoButton() const { const auto p = dukePanel(); return { p.getX() + 1245, p.getY() + 148, 330, 36 }; }

    nufinish::AudioFileIO io;
    nufinish::DecodedTrack userTrack, refTrack;
    nufinish::TrackAnalysis userAn, refAn;
    nufinish::PairingReport report;
    bool haveReport = false;
    std::vector<float> userPeaks, refPeaks, userRms, refRms;
    juce::String userError, refError;

    nufinish::Strength strength = nufinish::Strength::balanced;
    int playerSource = 1;        // the player's chosen source: 0 REFERENCE, 1 ORIGINAL, 2 MASTER
    bool fastRepaint = false;    // 30 Hz timer while the player runs (smooth playhead)
    bool dukeSelected = false;   // LET DUKE TAKE THE MASTER was pressed

    nufinish::MasterResult result;
    juce::File streamingOutFile, cdOutFile;
    juce::String saveMessage;   // outcome of the last SAVE press, shown on the face
    bool saveMessageIsError = false;

    // Background work.
    struct LoadJob { bool reference; nufinish::DecodedTrack track; nufinish::TrackAnalysis an; juce::String error; };
    std::future<LoadJob> loadFuture;
    bool loadPending = false, loadPendingRef = false;
    std::future<nufinish::MasterResult> masterFuture;
    bool masterPending = false;
    std::atomic<double> masterProgress { 0.0 };
    juce::String masterStageText;
    juce::CriticalSection stageLock;

    // Playback.
    juce::AudioDeviceManager deviceManager;
    juce::AudioSourcePlayer sourcePlayer;
    PlaybackEngine player;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::Image faceBg, panelTex, screwImg, dukePortrait;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
