#pragma once
#include <juce_audio_formats/juce_audio_formats.h>

//==============================================================================
/** Offline audio file decoding + writing for NuFinish.

    Everything decodes locally through JUCE's built-in formats
    (registerBasicFormats): WAV, AIFF, FLAC, OGG Vorbis, and MP3 via
    JUCE's own bundled software MP3 reader (JUCE_USE_MP3AUDIOFORMAT=1).
    No network code exists anywhere in this app (JUCE_WEB_BROWSER=0,
    JUCE_USE_CURL=0).

    M4A/AAC: JUCE ships no cross-platform AAC decoder. On macOS/iOS the
    CoreAudio format and on Windows the Windows Media format can read
    some AAC files, but neither is available on every platform and
    neither is enabled here — so an M4A file is reported honestly as
    "format not readable" rather than faked. See README.md. */
namespace nufinish
{
struct DecodedTrack
{
    juce::File file;
    juce::String title;        // metadata title, else file name
    juce::String artist;       // metadata artist (may be empty)
    juce::String formatName;   // e.g. "WAV", "MP3"
    double sampleRate = 0.0;
    int bitsPerSample = 0;     // 0 when the format does not report it
    int numChannels = 0;
    juce::int64 numSamples = 0;
    juce::AudioBuffer<float> audio;   // as decoded (channel count preserved)

    double durationSeconds() const
    {
        return sampleRate > 0.0 ? (double) numSamples / sampleRate : 0.0;
    }
    bool isValid() const { return numSamples > 0 && sampleRate > 0.0; }
};

class AudioFileIO
{
public:
    AudioFileIO();

    /** Extensions the app offers in its file chooser. */
    static juce::String filePatterns();

    /** Decode a whole file. On failure returns an invalid track and
        sets error to a plain-language reason (shown on the face). */
    DecodedTrack decode (const juce::File& file, juce::String& error) const;

    /** Write a WAV file. bitsPerSample 24 or 16. Returns false on error. */
    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio,
                   double sampleRate, int bitsPerSample) const;

    /** Resample (per channel, windowed-sinc with anti-alias cutoff)
        to a new sample rate. */
    static juce::AudioBuffer<float> resampled (const juce::AudioBuffer<float>& src,
                                               double srcRate, double dstRate);

    /** Stable content hash of a file's bytes (bench: prove the original is untouched). */
    static juce::String fileChecksum (const juce::File& file);

private:
    mutable juce::AudioFormatManager formats; // createReaderFor is non-const in JUCE 8
};
} // namespace nufinish
