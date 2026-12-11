#include "AudioFileIO.h"
#include <juce_core/juce_core.h>

namespace nufinish
{
AudioFileIO::AudioFileIO()
{
    // WAV / AIFF / FLAC / OGG built in; MP3 via JUCE's bundled software
    // reader (JUCE_USE_MP3AUDIOFORMAT=1 in the build definitions).
    formats.registerBasicFormats();
}

juce::String AudioFileIO::filePatterns()
{
    return "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.aac";
}

DecodedTrack AudioFileIO::decode (const juce::File& file, juce::String& error) const
{
    DecodedTrack out;
    out.file = file;
    if (! file.existsAsFile())
    {
        error = "That file could not be found.";
        return out;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
    {
        // Honest per-format wording: M4A/AAC has no built-in decoder in
        // JUCE on this platform; anything else unreadable is corrupt or
        // an unsupported variant.
        const auto ext = file.getFileExtension().toLowerCase();
        if (ext == ".m4a" || ext == ".aac" || ext == ".mp4")
            error = "Format not readable: NuFinish cannot decode M4A/AAC files on this computer.";
        else
            error = "Format not readable: NuFinish could not decode that file.";
        return out;
    }

    out.formatName   = reader->getFormatName();
    out.sampleRate   = reader->sampleRate;
    out.bitsPerSample = (int) reader->bitsPerSample;
    out.numChannels  = (int) reader->numChannels;
    out.numSamples   = reader->lengthInSamples;

    auto title  = reader->metadataValues.getValue ("title", {});
    auto artist = reader->metadataValues.getValue ("author", {});
    if (artist.isEmpty()) artist = reader->metadataValues.getValue ("artist", {});
    out.title  = title.isNotEmpty() ? title : file.getFileNameWithoutExtension();
    out.artist = artist;

    if (out.numSamples <= 0 || out.numChannels <= 0)
    {
        error = "That file appears to be empty.";
        out.numSamples = 0;
        return out;
    }

    out.audio.setSize (out.numChannels, (int) out.numSamples);
    if (! reader->read (&out.audio, 0, (int) out.numSamples, 0, true, out.numChannels > 1))
    {
        error = "That file could not be read all the way through.";
        out.numSamples = 0;
        out.audio.clear();
        return out;
    }
    return out;
}

bool AudioFileIO::writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio,
                            double sampleRate, int bitsPerSample) const
{
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    if (stream == nullptr) return false;
    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), sampleRate, (unsigned int) audio.getNumChannels(),
                             bitsPerSample, {}, 0));
    if (writer == nullptr) return false;
    stream.release(); // writer owns it now
    return writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

namespace
{
double besselI0 (double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 24; ++k)
    {
        term *= (x * x) / (4.0 * k * k);
        sum += term;
    }
    return sum;
}
} // namespace

juce::AudioBuffer<float> AudioFileIO::resampled (const juce::AudioBuffer<float>& src,
                                                 double srcRate, double dstRate)
{
    if (std::abs (srcRate - dstRate) < 0.5 || src.getNumSamples() == 0)
        return juce::AudioBuffer<float> (src);

    // Polyphase-style windowed-sinc resampling (Kaiser beta 5.0, 16
    // sinc cycles each side, anti-alias cutoff applied when
    // downsampling, per-output-sample DC normalisation). The old
    // LagrangeInterpolator path drooped the top octave and shifted
    // measured loudness by ~0.1 LU on non-48 kHz material — it fed
    // both the LUFS analysis copies and the CD render (Duke D7, and
    // part of D1's written-file overshoot). This kernel is the same
    // family the true-peak estimator and external meters use.
    const double ratio = srcRate / dstRate; // input samples per output sample
    const int inLen = src.getNumSamples();
    const int outLen = (int) std::floor (inLen / ratio);
    juce::AudioBuffer<float> out (src.getNumChannels(), juce::jmax (1, outLen));
    const double fc = juce::jmin (1.0, 1.0 / ratio);       // anti-alias cutoff (relative)
    const double span = 16.0 / fc;                          // kernel half-width, input samples
    constexpr double beta = 5.0;
    const double i0beta = besselI0 (beta);
    std::vector<double> kernel;
    for (int ch = 0; ch < src.getNumChannels(); ++ch)
    {
        const auto* in = src.getReadPointer (ch);
        auto* o = out.getWritePointer (ch);
        for (int j = 0; j < outLen; ++j)
        {
            const double t = j * ratio;
            const int k0 = juce::jmax (0, (int) std::ceil (t - span));
            const int k1 = juce::jmin (inLen - 1, (int) std::floor (t + span));
            double sum = 0.0, wsum = 0.0;
            for (int k = k0; k <= k1; ++k)
            {
                const double d = (k - t) * fc;              // distance in sinc cycles
                const double sinc = std::abs (d) < 1.0e-9 ? 1.0
                                    : std::sin (juce::MathConstants<double>::pi * d)
                                          / (juce::MathConstants<double>::pi * d);
                const double r = (k - t) / span;
                const double win = besselI0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / i0beta;
                const double w = fc * sinc * win;
                sum += w * in[k];
                wsum += w;
            }
            o[j] = (float) (std::abs (wsum) > 1.0e-12 ? sum / wsum : 0.0);
        }
    }
    return out;
}

juce::String AudioFileIO::fileChecksum (const juce::File& file)
{
    // FNV-1a 64-bit over the file bytes + size. Only used to prove a
    // file is byte-identical before/after (bench), so collision
    // resistance beyond that is not required.
    juce::FileInputStream in (file);
    if (! in.openedOk()) return {};
    juce::uint64 hash = 1469598103934665603ULL;
    std::vector<char> block (65536);
    while (! in.isExhausted())
    {
        const int read = in.read (block.data(), (int) block.size());
        if (read <= 0) break;
        for (int i = 0; i < read; ++i)
        {
            hash ^= (juce::uint8) block[(size_t) i];
            hash *= 1099511628211ULL;
        }
    }
    return juce::String::toHexString ((juce::int64) hash) + ":" + juce::String (file.getSize());
}
} // namespace nufinish
