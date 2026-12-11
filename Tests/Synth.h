#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include <functional>
#include <random>

//==============================================================================
/** Deterministic synthetic tracks with KNOWN, deliberately different
    tone / loudness / width / dynamics, for the bench and the shots.

    User track: dark (low-frequency heavy, rolled-off top), quiet,
    narrow (highly correlated channels), dynamic (verse/chorus level
    swings left un-compressed).
    Reference:  bright (strong top octave), loud, wide (decorrelated
    side content), tight (compressed dynamics). */
namespace Synth
{
constexpr double SR = 48000.0;

inline float noise (std::mt19937& rng)
{
    std::uniform_real_distribution<float> d (-1.0f, 1.0f);
    return d (rng);
}

inline juce::AudioBuffer<float> makeUserTrack (double seconds = 12.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (1234);
    double lp = 0.0, lp2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR;
        // Slow verse/chorus dynamics: 6 dB swings every 3 s.
        const double dyn = 0.5 + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * t / 3.0);
        const double amp = 0.10 + 0.10 * dyn;                 // quiet overall
        const double src = noise (rng);
        lp  += 0.06 * (src - lp);                             // heavy lowpass = dark
        lp2 += 0.06 * (lp - lp2);
        const double bass = 0.6 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t);
        const double body = (bass + 2.2 * lp2) * amp;
        // Narrow: right channel is almost the same signal.
        const double side = 0.04 * lp * amp;
        buf.setSample (0, i, (float) (body + side));
        buf.setSample (1, i, (float) (body - side));
    }
    return buf;
}

/** A CLEAN track by plain engineering standards: spectrally balanced
    (flat per-Hz density), healthy crest, moderate width, real level.
    Duke must make NO moves on this. */
inline juce::AudioBuffer<float> makeCleanTrack (double seconds = 8.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (4242);
    for (int i = 0; i < n; ++i)
    {
        // White noise has FLAT per-Hz density — spectrally balanced by
        // construction in the density domain Duke judges. (An earlier
        // lowpassed version was, honestly, a muddy track: its density
        // fell steeply with frequency and Duke's mud move correctly
        // fired on it.) Steady level, healthy crest, moderate width.
        const double common = 0.42 * noise (rng);
        const double side = 0.05 * noise (rng);
        buf.setSample (0, i, (float) (common + side));
        buf.setSample (1, i, (float) (common - side));
    }
    return buf;
}

/** SHOT-ONLY fixture: transient-rich, music-like material for the face
    pass (NOT used by the bench). The bench fixtures above are steady
    noise, whose per-column peaks are nearly constant — drawn honestly
    they merge into a solid mass. This track is built like a simple
    record instead: kick / snare / hat hits and gated bass + pluck
    notes with real silence between events and verse/chorus section
    gains, so its true waveform is individual spikes, peaks and
    valleys — the shape the approved stills show. */
inline juce::AudioBuffer<float> makeShotTrack (double seconds = 8.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    buf.clear();
    std::mt19937 rng (777);
    const double beat = 0.625;                       // 96 BPM
    const int numBeats = (int) (seconds / beat);
    const double bassNotes[]  = { 55.0, 55.0, 65.41, 49.0, 55.0, 55.0, 73.42, 49.0 };
    const double pluckNotes[] = { 220.0, 0.0, 261.63, 329.63, 0.0, 392.0, 329.63, 261.63 };

    auto addMono = [&] (double startSec, int durSamples, double amp, double pan,
                        const std::function<double (int)>& sampleAt) {
        const int start = (int) (startSec * SR);
        const double gL = amp * (pan > 0.0 ? 1.0 - 0.55 * pan : 1.0);
        const double gR = amp * (pan < 0.0 ? 1.0 + 0.55 * pan : 1.0);
        for (int j = 0; j < durSamples && start + j < n; ++j)
        {
            const double s = sampleAt (j);
            buf.setSample (0, start + j, (float) (buf.getSample (0, start + j) + s * gL));
            buf.setSample (1, start + j, (float) (buf.getSample (1, start + j) + s * gR));
        }
    };

    // Sustained pad bed under the hits: slow-tremolo chord tones.
    // A real record is not hits in a vacuum — the bed gives the
    // waveform its low, wavy body between transients (as in the
    // approved stills) and keeps the fixture's crest factor in the
    // range a real mix has, so the mastering loudness stage can
    // honestly reach its targets on this material.
    {
        const double voices[] = { 110.0, 164.81, 220.0, 277.18 };
        const double rates[]  = { 0.23, 0.31, 0.41, 0.53 };
        const double panL[]   = { 1.0, 0.8, 0.9, 0.7 };
        const double panR[]   = { 0.7, 0.9, 0.8, 1.0 };
        for (int i = 0; i < n; ++i)
        {
            const double t = i / SR;
            const double swell = 0.75 + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * t / (4.0 * beat));
            double l = 0.0, r = 0.0;
            for (int v = 0; v < 4; ++v)
            {
                const double trem = 0.72 + 0.28 * std::sin (2.0 * juce::MathConstants<double>::pi * rates[v] * t + v * 1.7);
                const double s = 0.12 * swell * trem
                               * std::sin (2.0 * juce::MathConstants<double>::pi * voices[v] * t + v * 0.9);
                l += s * panL[v];
                r += s * panR[v];
            }
            buf.setSample (0, i, (float) l);
            buf.setSample (1, i, (float) r);
        }
    }

    for (int b = 0; b < numBeats; ++b)
    {
        const double t0 = b * beat;
        const double section = b < 3 ? 0.55 : b < 6 ? 0.78 : b < 10 ? 1.0 : 0.85;

        // Kick: pitch-swept sine thump, fast decay, then silence.
        addMono (t0, (int) (0.28 * SR), 0.82 * section, 0.0, [] (int j) {
            static thread_local double phase = 0.0;
            if (j == 0) phase = 0.0;
            const double tau = j / SR;
            const double freq = 42.0 + 70.0 * std::exp (-tau / 0.030);
            phase += 2.0 * juce::MathConstants<double>::pi * freq / SR;
            return std::sin (phase) * std::exp (-tau / 0.085);
        });
        // Bass note: gated, decaying, on the beat.
        const double bf = bassNotes[b % 8];
        addMono (t0, (int) (0.55 * SR), 0.40 * section, 0.0, [bf] (int j) {
            const double tau = j / SR;
            const double ph = 2.0 * juce::MathConstants<double>::pi * bf * tau;
            return (std::sin (ph) + 0.25 * std::sin (2.0 * ph)) * std::exp (-tau / 0.24);
        });
        // Snare on the off beats: short bright noise burst + body tick.
        if (b % 2 == 1)
            addMono (t0, (int) (0.18 * SR), 0.50 * section, -0.08, [&rng] (int j) {
                static thread_local double lp = 0.0;
                if (j == 0) lp = 0.0;
                const double tau = j / SR;
                const double x = noise (rng);
                lp += 0.22 * (x - lp);
                const double body = std::sin (2.0 * juce::MathConstants<double>::pi * 190.0 * tau) * 0.35;
                return ((x - lp) * 0.9 + body) * std::exp (-tau / 0.048);
            });
        // Hats on the beat and the off-eighth: very short ticks.
        for (int h = 0; h < 2; ++h)
            addMono (t0 + h * beat * 0.5, (int) (0.06 * SR),
                     (h == 0 ? 0.20 : 0.14) * section, h == 0 ? 0.35 : -0.35, [&rng] (int j) {
                static thread_local double lp = 0.0;
                if (j == 0) lp = 0.0;
                const double tau = j / SR;
                const double x = noise (rng);
                lp += 0.30 * (x - lp);
                return (x - lp) * std::exp (-tau / 0.016);
            });
        // Pluck melody on the off-eighth (some beats rest — real gaps).
        const double pf = pluckNotes[b % 8];
        if (pf > 0.0)
            addMono (t0 + beat * 0.5, (int) (0.30 * SR), 0.30 * section, 0.25, [pf] (int j) {
                const double tau = j / SR;
                const double ph = 2.0 * juce::MathConstants<double>::pi * pf * tau;
                return (std::sin (ph) + 0.18 * std::sin (3.0 * ph)) * std::exp (-tau / 0.11);
            });
    }
    // Bus soft-clip, like a finished mix printed hot through a
    // saturating bus: coincident-hit peaks are tamed toward the
    // crest factor of a real record (TP around -10 dBFS at this
    // loudness), which is the regime the mastering loudness stage
    // is built for — a raw 0 dBFS / -20 LUFS fixture (crest ~20 dB)
    // could not honestly be gained to -14 LUFS under a -1 dBTP
    // ceiling, and its master would read quiet on the face.
    buf.applyGain (0.52f);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            buf.setSample (c, i, (float) (std::tanh (3.0 * buf.getSample (c, i)) / 3.0));
    buf.applyGain (0.8f);
    return buf;
}

/** SHOT-ONLY clean fixture for the Duke shot (NOT used by the bench):
    the bench clean track is steady white noise — spectrally balanced
    but, drawn honestly, a solid block. This version keeps the same
    honest spectrum (broadband bursts, flat per-Hz density, plus a sub
    thump) while gating it into drum-like hits with real silence
    between them, so its waveform is spikes, not a rectangle — and
    Duke's density judgements still see a balanced track. */
inline juce::AudioBuffer<float> makeShotCleanTrack (double seconds = 8.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    buf.clear();
    std::mt19937 rng (31337);
    const double amps[] = { 0.75, 0.50, 0.65, 0.40, 0.70, 0.55, 0.62, 0.45 };
    const int numBursts = (int) (seconds / 0.4);
    for (int b = 0; b < numBursts; ++b)
    {
        const int start = (int) (b * 0.4 * SR);
        const double amp = amps[b % 8];
        const int dur = (int) (0.26 * SR);
        for (int j = 0; j < dur && start + j < n; ++j)
        {
            const double tau = j / SR;
            const double env = std::exp (-tau / 0.075);
            const double common = amp * noise (rng) * env;
            const double side = 0.12 * amp * noise (rng) * env;
            double sub = 0.0;
            if (b % 2 == 0)
                sub = 0.22 * std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * tau)
                    * std::exp (-tau / 0.12);
            buf.setSample (0, start + j, (float) (common + side + sub));
            buf.setSample (1, start + j, (float) (common - side + sub));
        }
    }
    // Gentle memoryless soft-clip, like a saturated drum bus: tames
    // the fixture's crest toward real-record range (so the loudness
    // stage can reach its targets) while leaving the broadband
    // spectrum flat — waveshaping uncorrelated noise keeps it white.
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            buf.setSample (c, i, (float) (std::tanh (1.6 * buf.getSample (c, i)) / 1.6));
    buf.applyGain (0.85f);
    return buf;
}

/** High-crest TRANSIENT fixture (Duke D1/D2): a quiet sustained bed
    (RMS ~ -30 dBFS) with sparse band-limited pulses peaking near
    0 dBFS, alternating fractional-sample offsets so the true peak
    falls BETWEEN samples — the material a weak true-peak estimator
    under-reads and a gain-only loudness stage cannot lift. Crest
    lands ~25 dB. */
inline juce::AudioBuffer<float> makeTransientTrack (double seconds = 8.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    buf.clear();
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const double bed = 0.056 * std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                         + 0.041 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t + 0.7)
                         + 0.026 * std::sin (2.0 * juce::MathConstants<double>::pi * 331.0 * t + 1.9);
        buf.setSample (0, i, (float) bed);
        buf.setSample (1, i, (float) (bed * 0.94));
    }
    const double fracs[] = { 0.37, 0.71, 0.13, 0.55, 0.83, 0.29, 0.64, 0.47 };
    const int pulses = (int) (seconds / 0.5);
    for (int p = 0; p < pulses; ++p)
    {
        const double centre = (0.35 + p * 0.5) * SR + fracs[p % 8];
        const int c0 = (int) std::floor (centre);
        for (int k = -240; k <= 240; ++k)
        {
            const int idx = c0 + k;
            if (idx < 0 || idx >= n) continue;
            const double d = (idx - centre);
            const double sinc = std::abs (d) < 1.0e-9 ? 1.0
                                : std::sin (juce::MathConstants<double>::pi * d)
                                      / (juce::MathConstants<double>::pi * d);
            const double v = 0.92 * sinc * std::exp (-std::abs (d) / 55.0);
            buf.setSample (0, idx, (float) (buf.getSample (0, idx) + v));
            buf.setSample (1, idx, (float) (buf.getSample (1, idx) + v * 0.97));
        }
    }
    return buf;
}

/** Duke-style pair (Duke's fixture A shape, for the per-axis
    no-regression assertions): user is dark / narrow / dynamic and
    quiet; the reference is bright / wide / loud and still dynamic.
    Tuned so the axes are honestly reachable under the streaming spec
    (whose -14 LUFS / -1 dBTP target pins the master's crest to the
    mid-teens on dark material): user crest ~21, reference crest
    ~16-17, width gap ~25 dB. */
inline juce::AudioBuffer<float> makeDukeStyleUser (double seconds = 10.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (20240);
    double lp = 0.0, lp2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const double dyn = 0.55 + 0.45 * std::sin (2.0 * juce::MathConstants<double>::pi * t / 2.6);
        const double amp = 0.125 * dyn;
        const double src = noise (rng);
        lp  += 0.05 * (src - lp);
        lp2 += 0.05 * (lp - lp2);
        const double bass = 0.55 * std::sin (2.0 * juce::MathConstants<double>::pi * 52.0 * t);
        const double body = (bass + 2.4 * lp2) * amp;
        const double side = 0.13 * lp * amp;    // narrow: width ~ -25 dB
        buf.setSample (0, i, (float) (body + side));
        buf.setSample (1, i, (float) (body - side));
    }
    // Sparse dark hits on top of the bed — these carry the crest.
    const int beats = (int) (seconds / 0.5);
    for (int b = 0; b < beats; ++b)
    {
        const int start = (int) (b * 0.5 * SR);
        const double a = (b % 2 == 0) ? 0.78 : 0.48;
        for (int j = 0; j < (int) (0.16 * SR) && start + j < n; ++j)
        {
            const double tau = j / SR;
            const double v = a * std::sin (2.0 * juce::MathConstants<double>::pi * 58.0 * tau)
                             * std::exp (-tau / 0.05);
            buf.setSample (0, start + j, (float) (buf.getSample (0, start + j) + v));
            buf.setSample (1, start + j, (float) (buf.getSample (1, start + j) + v * 0.98));
        }
    }
    return buf;
}

inline juce::AudioBuffer<float> makeDukeStyleRef (double seconds = 10.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (97531);
    double lp = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const double src = noise (rng);
        lp += 0.28 * (src - lp);
        const double hp = src - lp;
        const double bass = 0.34 * std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * t);
        const double mid  = 0.30 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t);
        const double common = bass + mid + 0.52 * lp;
        const double sideSig = 0.50 * hp;                     // wide top
        double l = 0.62 * (common + sideSig);
        double r = 0.62 * (common - sideSig * 0.92);
        l = std::tanh (l * 1.12);                             // gentle squash only
        r = std::tanh (r * 1.12);
        // Slow swell so the crest sits ~16-17 dB: a loud but still
        // dynamic reference — the pairing the streaming spec (crest
        // pinned by the -14 LUFS / -1 dBTP target) can honestly chase.
        const double swell = 0.72 + 0.28 * std::sin (2.0 * juce::MathConstants<double>::pi * t / 3.7);
        buf.setSample (0, i, (float) (l * 0.72 * swell));
        buf.setSample (1, i, (float) (r * 0.72 * swell));
    }
    return buf;
}

/** PINK-noise track (Paul Kellet's economy pink filter, ~-3 dB/oct
    per-Hz density slope) at a healthy level with moderate width.
    This is the "clean-ish shaped noise" shape Duke's re-bench used:
    its low-mid density sits ~+6 dB over the mids on a raw per-Hz
    comparison — the natural spectral slope of real programme — but
    it has NO local low-mid bulge, so a sane mud check must leave it
    alone (Fix pass #4, R1). */
inline juce::AudioBuffer<float> makePinkTrack (double seconds = 8.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (90210);
    double b0 = 0.0, b1 = 0.0, b2 = 0.0;
    double c0 = 0.0, c1 = 0.0, c2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double w = noise (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        const double pink = (b0 + b1 + b2 + w * 0.1848) * 0.16;
        const double w2 = noise (rng);
        c0 = 0.99765 * c0 + w2 * 0.0990460;
        c1 = 0.96300 * c1 + w2 * 0.2965164;
        c2 = 0.57000 * c2 + w2 * 1.0526913;
        const double side = (c0 + c1 + c2 + w2 * 0.1848) * 0.16 * 0.18;
        buf.setSample (0, i, (float) (pink + side));
        buf.setSample (1, i, (float) (pink - side));
    }
    return buf;
}

/** SPARSE-BURST fixture (Fix pass #4, R3 — Duke's D2 extreme):
    30 ms bursts every 0.8 s over near-silence. Bursts are Hann-
    windowed two-partial hits peaking near -0.6 dBFS; the duty cycle
    (~3.75%) puts the crest in the high 20s — the material the drive
    loop used to land BELOW its own input loudness on. */
inline juce::AudioBuffer<float> makeSparseBurstTrack (double seconds = 12.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (24601);
    for (int i = 0; i < n; ++i)
    {
        const double bed = 0.012 * std::sin (2.0 * juce::MathConstants<double>::pi * 120.0 * i / SR);
        buf.setSample (0, i, (float) bed);
        buf.setSample (1, i, (float) (bed * 0.98));
    }
    const int burstLen = (int) (0.030 * SR);
    const int period   = (int) (0.8 * SR);
    for (int start = (int) (0.4 * SR); start + burstLen < n; start += period)
    {
        double lp = 0.0;
        for (int j = 0; j < burstLen; ++j)
        {
            const double tau = j / SR;
            lp += 0.55 * (noise (rng) - lp);   // slightly band-limited burst
            const double v = 1.35 * lp * std::exp (-tau / 0.011);
            buf.setSample (0, start + j, (float) (buf.getSample (0, start + j) + v));
            buf.setSample (1, start + j, (float) (buf.getSample (1, start + j) + v * 0.98));
        }
    }
    return buf;
}

/** QUIET / DARK pair (Fix pass #4, R2 + R4 — Duke's fixture A
    shape): the user is quiet, dark and SLOW-SWELLING (a ~9 s gain
    swell, the slow-swell material the D7 offset lives on); the
    reference is brighter and tighter but only moderately so — its
    crest sits a couple of dB BELOW the user's, so the master's crest
    has a short, honest distance to travel and any overshoot or
    EQ-driven peak growth shows up as a gap regression. */
inline juce::AudioBuffer<float> makeQuietDarkUser (double seconds = 12.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (5150);
    double lp = 0.0, lp2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const double swell = 0.62 + 0.38 * std::sin (2.0 * juce::MathConstants<double>::pi * t / 9.0 - 1.1);
        const double amp = 0.16 * swell;                       // quiet, slow-swell
        const double src = noise (rng);
        lp  += 0.045 * (src - lp);                             // dark
        lp2 += 0.045 * (lp - lp2);
        const double bass = 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * t);
        const double body = (bass + 2.3 * lp2) * amp;
        const double side = 0.10 * lp * amp;
        buf.setSample (0, i, (float) (body + side));
        buf.setSample (1, i, (float) (body - side));
    }
    return buf;
}

inline juce::AudioBuffer<float> makeQuietDarkRef (double seconds = 12.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (7331);
    double lp = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const double src = noise (rng);
        lp += 0.30 * (src - lp);
        const double hp = src - lp;
        const double bass = 0.30 * std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * t);
        const double mid  = 0.26 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t);
        const double common = bass + mid + 0.46 * lp;
        const double sideSig = 0.34 * hp;                      // brighter, somewhat wider
        double l = 0.60 * (common + sideSig);
        double r = 0.60 * (common - sideSig * 0.92);
        l = std::tanh (l * 1.35);                              // tighter than the user
        r = std::tanh (r * 1.35);
        buf.setSample (0, i, (float) (l * 0.66));
        buf.setSample (1, i, (float) (r * 0.66));
    }
    return buf;
}

/** SIBILANT fixture (Fix pass #4, R5): the clean track plus a strong
    10.5 kHz tone — sibilant energy placed where Duke put it, ABOVE
    the old 8.5 kHz bell centre, so an absolute re-measure can prove
    whether the retuned move actually reaches it. */
inline juce::AudioBuffer<float> makeSibilantTrack (double seconds = 8.0)
{
    auto buf = makeCleanTrack (seconds);
    const int n = buf.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        const double v = 0.30 * std::sin (2.0 * juce::MathConstants<double>::pi * 10500.0 * i / SR);
        buf.setSample (0, i, (float) (buf.getSample (0, i) + v));
        buf.setSample (1, i, (float) (buf.getSample (1, i) + v * 0.9));
    }
    return buf;
}

inline juce::AudioBuffer<float> makeReferenceTrack (double seconds = 12.0)
{
    const int n = (int) (seconds * SR);
    juce::AudioBuffer<float> buf (2, n);
    std::mt19937 rng (987);
    double lp = 0.0, prev = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const double src = noise (rng);
        lp += 0.25 * (src - lp);
        const double hp = src - lp;                           // bright top
        const double prevHp = prev; prev = hp;
        juce::ignoreUnused (prevHp);
        const double bass = 0.35 * std::sin (2.0 * juce::MathConstants<double>::pi * 50.0 * t);
        const double mid = 0.30 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t);
        const double common = bass + mid + 0.5 * lp;
        const double sideSig = 0.55 * hp;                     // wide, decorrelated top
        double l = 0.55 * (common + sideSig);
        double r = 0.55 * (common - sideSig * 0.9);
        // Tight dynamics: soft-clip squash toward a loud, steady level.
        l = std::tanh (l * 1.6);
        r = std::tanh (r * 1.6);
        buf.setSample (0, i, (float) (l * 0.75));
        buf.setSample (1, i, (float) (r * 0.75));
    }
    return buf;
}
} // namespace Synth
