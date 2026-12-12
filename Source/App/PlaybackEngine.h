#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

//==============================================================================
/** Minimal in-app audition player: plays one buffer (original, reference
    or a mastered result) through the default output device, with a
    fixed playback gain (used for loudness-matched A/B). No files are
    streamed from disk during playback and nothing leaves the machine. */
class PlaybackEngine final : public juce::AudioSource
{
public:
    PlaybackEngine() = default;

    /** Load a buffer to play (copied). gainDb applies on playback —
        the A/B loudness-match compensation. */
    void setBuffer (const juce::AudioBuffer<float>& src, double gainDb);
    void play();
    void stop();
    bool isPlaying() const { return playing.load(); }
    /** Playhead position/length in samples — the face draws the
        playhead line from these, and a source switch restarts the
        new source at the position the old one had reached. */
    int getPositionSamples() const { return position.load(); }
    int getLengthSamples() const { return buffer.getNumSamples(); }
    void setPositionSamples (int newPosition)
    {
        position = juce::jlimit (0, buffer.getNumSamples(), newPosition);
    }
    /** Identity of the current buffer, so the UI can show which
        source the stop button belongs to. */
    void setTag (int t) { tag = t; }
    int getTag() const { return tag; }

    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override {}
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override;

private:
    juce::AudioBuffer<float> buffer;
    double gain = 1.0;
    double deviceRate = 44100.0;
    std::atomic<int> position { 0 };
    std::atomic<bool> playing { false };
    int tag = 0;
    juce::CriticalSection lock;
};
