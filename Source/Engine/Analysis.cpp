#include "Analysis.h"
#include "AudioFileIO.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <numeric>

namespace nufinish
{
const double kBandEdges[kNumBands + 1] =
    { 20.0, 60.0, 120.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0, 20000.0 };
const char* kBandNames[kNumBands] =
    { "20-60", "60-120", "120-250", "250-500", "500-1k", "1k-2k", "2k-4k", "4k-8k", "8k-16k", "16k-20k" };

namespace
{
double linToDb (double lin) { return lin > 1.0e-12 ? 10.0 * std::log10 (lin) : -120.0; }
double ampToDb (double amp) { return amp > 1.0e-9  ? 20.0 * std::log10 (amp) : -180.0; }

// Mono fold-down (mid when stereo) as doubles.
std::vector<double> monoMid (const juce::AudioBuffer<float>& a)
{
    const int n = a.getNumSamples();
    std::vector<double> m ((size_t) n, 0.0);
    if (a.getNumChannels() == 1)
        for (int i = 0; i < n; ++i) m[(size_t) i] = a.getReadPointer (0)[i];
    else
        for (int i = 0; i < n; ++i)
            m[(size_t) i] = 0.5 * (a.getReadPointer (0)[i] + a.getReadPointer (1)[i]);
    return m;
}

// K-weighting (ITU-R BS.1770) at 48 kHz: pre-filter then RLB high-pass.
void kWeight48k (std::vector<double>& x)
{
    // Pre-filter shelf.
    {
        const double b0 = 1.53512485958697, b1 = -2.69169618940638, b2 = 1.19839281085285;
        const double a1 = -1.69065929318241, a2 = 0.73248077421585;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& s : x)
        {
            const double y = b0 * s + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = s; y2 = y1; y1 = y; s = y;
        }
    }
    // RLB high-pass.
    {
        const double b0 = 1.0, b1 = -2.0, b2 = 1.0;
        const double a1 = -1.99004745483398, a2 = 0.99007225036621;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& s : x)
        {
            const double y = b0 * s + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = s; y2 = y1; y1 = y; s = y;
        }
    }
}

// Mean-square per 400 ms block (75% overlap) of K-weighted channels at
// 48 kHz, with BS.1770 channel weights (L/R = 1.0; mono counts once).
std::vector<double> blockEnergies48k (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    auto buf = AudioFileIO::resampled (audio, sampleRate, 48000.0);
    const int n = buf.getNumSamples();
    const int chans = juce::jmin (2, buf.getNumChannels());
    std::vector<std::vector<double>> ch ((size_t) chans);
    for (int c = 0; c < chans; ++c)
    {
        ch[(size_t) c].resize ((size_t) n);
        for (int i = 0; i < n; ++i) ch[(size_t) c][(size_t) i] = buf.getReadPointer (c)[i];
        kWeight48k (ch[(size_t) c]);
    }
    const int block = 19200, hop = 4800; // 400 ms / 100 ms at 48 kHz
    std::vector<double> energies;
    if (n < block) return energies;
    for (int start = 0; start + block <= n; start += hop)
    {
        double e = 0.0;
        for (int c = 0; c < chans; ++c)
        {
            double s = 0.0;
            for (int i = 0; i < block; ++i) { const double v = ch[(size_t) c][(size_t) (start + i)]; s += v * v; }
            e += s / block;
        }
        energies.push_back (e);
    }
    return energies;
}

double gatedLufs (const std::vector<double>& blockE)
{
    if (blockE.empty()) return -70.0;
    auto toLufs = [] (double e) { return -0.691 + 10.0 * std::log10 (juce::jmax (e, 1.0e-12)); };
    // Absolute gate at -70 LUFS.
    std::vector<double> abs;
    for (double e : blockE) if (toLufs (e) > -70.0) abs.push_back (e);
    if (abs.empty()) return -70.0;
    double mean = std::accumulate (abs.begin(), abs.end(), 0.0) / (double) abs.size();
    const double relThreshold = toLufs (mean) - 10.0;
    double sum = 0.0; int count = 0;
    for (double e : abs) if (toLufs (e) > relThreshold) { sum += e; ++count; }
    if (count == 0) return toLufs (mean);
    return toLufs (sum / count);
}
} // namespace

double integratedLufs (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    if (audio.getNumSamples() == 0) return -70.0;
    return gatedLufs (blockEnergies48k (audio, sampleRate));
}

namespace
{
// True peak by 8x polyphase windowed-sinc interpolation — the same
// construction external oversampled meters use (scipy resample_poly /
// ffmpeg-style FIR oversampling): a 161-tap Kaiser-windowed (beta 5.0)
// sinc kernel spanning 21 input samples, one kernel per sub-sample
// phase (8 phases), each phase DC-normalised so tones measure exact.
//
// The old 4x Lagrange interpolator UNDER-READ wideband/transient
// material by up to ~1.9 dB (Duke's bench, Dec 11 2026): Lagrange's
// short polynomial kernel cannot reconstruct peaks that fall between
// samples on near-Nyquist content, so masters the engine believed were
// at the ceiling measured OVER it externally. This kernel tracks the
// scipy reference within ~0.02 dB on noise / impulse / tone tests and
// errs, if at all, on the conservative (high) side near Nyquist.
//
// Only intervals whose neighbouring samples exceed 0.65x the sample
// peak are evaluated: the kernel's L1 norm is ~1.3, so no quieter
// interval can interpolate above the sample peak.
struct TruePeakKernels
{
    static constexpr int phases = 8;
    static constexpr int halfSpan = 10;              // taps run -10..+10
    static constexpr int taps = 2 * halfSpan + 1;
    double w[phases][taps] = {};

    static double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 24; ++k)
        {
            term *= (x * x) / (4.0 * k * k);
            sum += term;
        }
        return sum;
    }

    TruePeakKernels()
    {
        constexpr double beta = 5.0;
        constexpr int totalTaps = (2 * halfSpan) * phases + 1;   // 161
        const double i0beta = besselI0 (beta);
        for (int f = 0; f < phases; ++f)
        {
            double sum = 0.0;
            for (int m = -halfSpan; m <= halfSpan; ++m)
            {
                const double pos = m - (double) f / phases;      // distance to the interp point
                const double sinc = std::abs (pos) < 1.0e-9 ? 1.0
                                    : std::sin (juce::MathConstants<double>::pi * pos)
                                          / (juce::MathConstants<double>::pi * pos);
                // Kaiser window over the full 161-tap kernel: this
                // tap sits at output-offset (m * phases - f) from the
                // kernel centre.
                const double r = (double) (m * phases - f) / (double) (totalTaps / 2);
                const double win = besselI0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / i0beta;
                w[f][m + halfSpan] = sinc * win;
                sum += w[f][m + halfSpan];
            }
            if (std::abs (sum) > 1.0e-12)
                for (int m = 0; m < taps; ++m) w[f][m] /= sum;   // per-phase DC = 1
        }
    }
};
} // namespace

double truePeakDbtp (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    juce::ignoreUnused (sampleRate);
    const int n = audio.getNumSamples();
    if (n == 0) return -180.0;
    static const TruePeakKernels kernels;

    double samplePeak = 0.0;
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        const auto* d = audio.getReadPointer (c);
        for (int i = 0; i < n; ++i) samplePeak = juce::jmax (samplePeak, (double) std::abs (d[i]));
    }
    if (samplePeak <= 0.0) return -180.0;

    const double threshold = 0.65 * samplePeak;
    double peak = samplePeak;
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        const auto* d = audio.getReadPointer (c);
        auto at = [&] (int i) { return (double) d[juce::jlimit (0, n - 1, i)]; };
        for (int i = 0; i + 1 < n; ++i)
        {
            if (juce::jmax (std::abs (d[i]), std::abs (d[i + 1])) <= threshold) continue;
            for (int f = 1; f < TruePeakKernels::phases; ++f)
            {
                double v = 0.0;
                for (int m = -TruePeakKernels::halfSpan; m <= TruePeakKernels::halfSpan; ++m)
                    v += kernels.w[f][m + TruePeakKernels::halfSpan] * at (i + m);
                peak = juce::jmax (peak, std::abs (v));
            }
        }
    }
    return ampToDb (peak);
}

BandBalance bandBalance (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    BandBalance out;
    if (audio.getNumSamples() == 0 || sampleRate <= 0.0) return out;
    const int n = audio.getNumSamples();
    const auto mid = monoMid (audio);

    // Tonal balance: averaged FFT magnitude spectrum of the mid signal.
    {
        constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
        juce::dsp::FFT fft (fftOrder);
        juce::dsp::WindowingFunction<float> window (fftSize, juce::dsp::WindowingFunction<float>::hann);
        std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);
        std::array<double, kNumBands> bandPower {};
        bandPower.fill (0.0);
        int blocks = 0;
        for (int start = 0; start + fftSize <= n; start += fftSize / 2)
        {
            std::fill (fftData.begin(), fftData.end(), 0.0f);
            for (int i = 0; i < fftSize; ++i) fftData[(size_t) i] = (float) mid[(size_t) (start + i)];
            window.multiplyWithWindowingTable (fftData.data(), fftSize);
            fft.performFrequencyOnlyForwardTransform (fftData.data());
            for (int b = 0; b < kNumBands; ++b)
            {
                const int lo = juce::jmax (1, (int) std::ceil (kBandEdges[b]     * fftSize / sampleRate));
                const int hi = juce::jmin (fftSize / 2 - 1, (int) std::floor (kBandEdges[b + 1] * fftSize / sampleRate));
                double p = 0.0;
                for (int k = lo; k <= hi; ++k) p += (double) fftData[(size_t) k] * fftData[(size_t) k];
                bandPower[(size_t) b] += p;
            }
            ++blocks;
        }
        if (blocks == 0) // very short file: zero-pad a single block
        {
            std::fill (fftData.begin(), fftData.end(), 0.0f);
            for (int i = 0; i < juce::jmin (fftSize, n); ++i) fftData[(size_t) i] = (float) mid[(size_t) i];
            window.multiplyWithWindowingTable (fftData.data(), fftSize);
            fft.performFrequencyOnlyForwardTransform (fftData.data());
            for (int b = 0; b < kNumBands; ++b)
            {
                const int lo = juce::jmax (1, (int) std::ceil (kBandEdges[b]     * fftSize / sampleRate));
                const int hi = juce::jmin (fftSize / 2 - 1, (int) std::floor (kBandEdges[b + 1] * fftSize / sampleRate));
                double p = 0.0;
                for (int k = lo; k <= hi; ++k) p += (double) fftData[(size_t) k] * fftData[(size_t) k];
                bandPower[(size_t) b] += p;
            }
            blocks = 1;
        }
        double total = 0.0;
        for (double p : bandPower) total += p;
        total = juce::jmax (total, 1.0e-12);
        for (int b = 0; b < kNumBands; ++b)
            out.bandDb[(size_t) b] = linToDb ((bandPower[(size_t) b] / blocks) / total);
        out.weightShare = (bandPower[0] + bandPower[1]) / total; // share of band energy
    }
    return out;
}

double absoluteBandDb (const juce::AudioBuffer<float>& audio, double sampleRate,
                       double loHz, double hiHz)
{
    if (audio.getNumSamples() == 0 || sampleRate <= 0.0) return -180.0;
    const int n = audio.getNumSamples();
    const auto mid = monoMid (audio);
    constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    juce::dsp::FFT fft (fftOrder);
    juce::dsp::WindowingFunction<float> window (fftSize, juce::dsp::WindowingFunction<float>::hann);
    std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);
    const int lo = juce::jmax (1, (int) std::ceil (loHz * fftSize / sampleRate));
    const int hi = juce::jmin (fftSize / 2 - 1, (int) std::floor (hiHz * fftSize / sampleRate));
    if (hi < lo) return -180.0;
    double power = 0.0;
    int blocks = 0;
    auto measureBlock = [&] (int start, int count) {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        for (int i = 0; i < count; ++i) fftData[(size_t) i] = (float) mid[(size_t) (start + i)];
        window.multiplyWithWindowingTable (fftData.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());
        double p = 0.0;
        for (int k = lo; k <= hi; ++k) p += (double) fftData[(size_t) k] * fftData[(size_t) k];
        power += p;
        ++blocks;
    };
    for (int start = 0; start + fftSize <= n; start += fftSize / 2)
        measureBlock (start, fftSize);
    if (blocks == 0) measureBlock (0, juce::jmin (fftSize, n));
    return linToDb (power / juce::jmax (1, blocks));
}

TrackAnalysis analyseTrack (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    TrackAnalysis t;
    if (audio.getNumSamples() == 0 || sampleRate <= 0.0) return t;
    const int n = audio.getNumSamples();
    const auto mid = monoMid (audio);

    // RMS + silence check.
    double sumSq = 0.0;
    for (double v : mid) sumSq += v * v;
    const double rms = std::sqrt (sumSq / n);
    t.rmsDbfs = ampToDb (rms);
    t.silent = t.rmsDbfs < -70.0;

    // Tonal balance (shared with the engine's overshoot guard).
    const auto bb = bandBalance (audio, sampleRate);
    t.bandDb = bb.bandDb;
    t.weightShare = bb.weightShare;

    // Loudness + LRA from the gated block energies (3 s short-term
    // windows approximated by grouping the 400 ms blocks).
    {
        const auto blocksE = blockEnergies48k (audio, sampleRate);
        t.integratedLufs = gatedLufs (blocksE);
        // Short-term loudness: sum 30 consecutive hop steps (3 s span).
        std::vector<double> st;
        const int span = 30;
        if ((int) blocksE.size() >= span)
        {
            for (size_t i = 0; i + (size_t) span <= blocksE.size(); i += 5)
            {
                double s = 0.0;
                for (int k = 0; k < span; ++k) s += blocksE[i + (size_t) k];
                st.push_back (-0.691 + 10.0 * std::log10 (juce::jmax (s / span, 1.0e-12)));
            }
            std::sort (st.begin(), st.end());
            auto pct = [&st] (double p) {
                const double idx = p * (double) (st.size() - 1);
                return st[(size_t) std::round (idx)];
            };
            t.loudnessRange = juce::jmax (0.0, pct (0.95) - pct (0.10));
        }
    }

    // Width: side/mid RMS ratio + correlation (stereo only).
    if (audio.getNumChannels() >= 2)
    {
        const auto* L = audio.getReadPointer (0);
        const auto* R = audio.getReadPointer (1);
        double mE = 0, sE = 0, lr = 0, lE = 0, rE = 0;
        for (int i = 0; i < n; ++i)
        {
            const double m = 0.5 * (L[i] + R[i]), s = 0.5 * (L[i] - R[i]);
            mE += m * m; sE += s * s; lr += (double) L[i] * R[i]; lE += (double) L[i] * L[i]; rE += (double) R[i] * R[i];
        }
        t.widthDb = linToDb ((sE / n) / juce::jmax (mE / n, 1.0e-12));
        const double denom = std::sqrt (juce::jmax (lE * rE, 1.0e-24));
        t.correlation = juce::jlimit (-1.0, 1.0, lr / denom);
    }
    else
    {
        t.widthDb = -60.0;
        t.correlation = 1.0;
    }

    t.truePeakDbtp = truePeakDbtp (audio, sampleRate);
    t.crestDb = t.truePeakDbtp - t.rmsDbfs;
    t.valid = true;
    return t;
}

double matchDistance (const TrackAnalysis& a, const TrackAnalysis& ref)
{
    double tonal = 0.0;
    for (int b = 0; b < kNumBands; ++b)
        tonal += std::abs (a.bandDb[(size_t) b] - ref.bandDb[(size_t) b]);
    tonal /= kNumBands;
    const double widthGap = std::abs (a.widthDb - ref.widthDb);
    const double crestGap = std::abs (a.crestDb - ref.crestDb);
    const double loudGap  = juce::jmin (std::abs (a.integratedLufs - ref.integratedLufs), 12.0);
    return tonal * 1.0 + widthGap * 0.6 + crestGap * 0.5 + loudGap * 0.3;
}

PairingReport gradePairing (const TrackAnalysis& user, const TrackAnalysis& ref)
{
    PairingReport r;
    r.distance = matchDistance (user, ref);
    if (user.silent || ref.silent)
    {
        r.grade = MatchGrade::poor;
        r.gradeText = "POOR MATCH - RISKY";
        r.plainLine = "One of these tracks is silent or near-silent - there is nothing honest to match to.";
        return r;
    }
    if (r.distance < 5.5)
    {
        r.grade = MatchGrade::strong;
        r.gradeText = "STRONG MATCH";
        r.plainLine = "These two records live in the same world - NuFinish can lean in safely.";
    }
    else if (r.distance < 10.0)
    {
        r.grade = MatchGrade::fair;
        r.gradeText = "FAIR MATCH";
        r.plainLine = "A workable pairing - expect a real move toward the reference, not a copy of it.";
    }
    else
    {
        r.grade = MatchGrade::poor;
        r.gradeText = "POOR MATCH - RISKY";
        r.plainLine = "These records are far apart in tone, weight or width - mastering toward this reference will fight your mix.";
    }
    return r;
}
} // namespace nufinish
