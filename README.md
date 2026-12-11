# NuFinish v1.0.0

A **local** standalone reference-match mastering app by Nu Legacy. Not a
plugin, not a cloud service — nothing is uploaded, ever. The user drops
in their finished track and a reference track; NuFinish masters their
track *toward* the reference — tonal balance, loudness, weight, width
and dynamics — while leaving the mix, the performances and the
arrangement alone.

> "Master toward the sound of the record you brought — your song stays your song."

## How it works

1. **Two drop zones** — YOUR TRACK (left, silver waveform) and REFERENCE
   TRACK (right, gold waveform). Click to choose or drag-and-drop. Each
   zone shows the real file title, duration, format (sample rate / bit
   depth) and its measured integrated LUFS.
2. **Match report** — an honest pairing grade (STRONG MATCH, stepping
   down through FAIR MATCH to POOR MATCH - RISKY; a poor pairing says so
   plainly), what the master will chase (Tonal balance / Loudness /
   Weight / Width / Dynamics) and what it leaves alone (Your mix / Your
   performances / Your arrangement).
3. **MATCH STRENGTH** — GENTLE / BALANCED (default) / STRONG scale the
   computed correction monotonically (0.4 / 0.7 / 1.0).
4. **MASTER IT** — one pass writes **both** targets (below), with
   plain-language progress stages on the button. The result panel lists
   both files with name, duration and measured LUFS, each with play and
   save affordances; the pairing grade stays visible.
5. **A/B LISTEN** — ORIGINAL / MASTER comparison, loudness-matched so
   the user judges tone, not volume.

## Targets (one pass, both files)

| Target | Spec |
|---|---|
| STREAMING | WAV 24-bit at the source sample rate, **−14.0 LUFS** integrated, **−1.0 dBTP** ceiling |
| CD | WAV **44.1 kHz / 16-bit**, **−0.3 dBTP** ceiling, loudness = the reference-matched loudness (the user's loudness moved toward the reference by the strength amount, clamped to −23…−8 LUFS) |

**Target vs landed, honestly.** The loudness stage drives gain into a
true-peak limiter, so high-crest (very dynamic) material can still
reach its target. But the peak ceiling is never traded away: if a
target could only be hit by crushing the track against the ceiling,
NuFinish protects the ceiling instead — and says so. The result panel
shows each file's landed LUFS **next to its target** (`(target −14.0)`),
and on a miss it prints one plain line: *"Held back by the peak
ceiling — NuFinish would not crush your track to force the number."*
Ceilings are staged 0.3 dB conservatively (internal ceiling −1.3 /
−0.6 dBTP) so the written files measure at or under the spec ceilings
on an external oversampled meter.

**Sparse / very-high-crest material** (isolated short bursts over
silence, crest factor in the high 20s and beyond) is the known hard
case for any ceiling-respecting loudness stage: a smooth limiter
envelope can only scale a whole burst down, so plain drive gain
chases its own tail. NuFinish's drive loop detects that stall — a
round that keeps less than a third of the gain it pushed in — and
breaks it with a soft-clip pass at the internal ceiling that shaves
the bursts' own crest, then drives again. Sparse masters now land
at or above their own input loudness and typically reach the
streaming target; where a target (most often the CD target on
extreme material) still cannot be reached under the ceiling, the
miss note above fires — it is a disclosed limit, not a silent one.

**Crest guard.** Every render is verified after loudness staging:
if the rendered crest factor ends farther from the reference's than
the user's original was (beyond a 0.5 dB tolerance), the render is
corrected — squash-and-regain cycles when it came out too dynamic,
a backed-off drive when it came out too tight — and the best render
wins. Quiet, dark material whose crest used to drift away from the
reference as match strength rose is the case this closes.

**LUFS meter tolerance.** The integrated-loudness meter is a
textbook BS.1770 implementation (published 48 kHz K-weighting
constants, standard absolute + relative gating). Cross-checked
against independent conforming meters it agrees to ~0.03 LU on
steady material; against ffmpeg's ebur128/loudnorm a residual of up
to **0.15 LU** remains on slow-swell, low-frequency-heavy material
(three independent BS.1770 implementations were compared; the
spread is meter-implementation variance on slowly-varying content,
always in the safe direction — files land slightly *under* target,
never over a ceiling). No fudge constant is applied: the offset is
material-dependent, not a fixed bias.

Masters are written to a `NuFinish Masters` folder beside the user's
track, and can be re-saved anywhere from the result panel.

## Analysis (all local, all measured)

- Tonal balance: averaged FFT magnitude spectrum in 10 bands.
- Loudness: BS.1770 integrated LUFS (K-weighted, gated; measured on a
  48 kHz analysis copy so the published coefficients apply exactly),
  plus an LRA-style spread from short-term loudness percentiles.
- Weight: low-band (20–120 Hz) energy share.
- Width: side/mid RMS ratio and interchannel correlation.
- Dynamics: crest factor (true peak − RMS); true peak is 8× oversampled
  by polyphase windowed-sinc (Kaiser) interpolation — the construction
  external oversampled meters use. (The original 4× Lagrange estimator
  under-read transient material by up to ~1.9 dB; Duke's bench caught
  written masters over both ceilings because of it.) Resampling (LUFS
  analysis copies, the CD render) uses the same windowed-sinc family
  with an anti-alias cutoff, so loudness measures the same at any
  source sample rate.

## Offline decode coverage

Everything decodes on the user's own machine through JUCE's built-in
formats (`JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, no network code):

| Format | Status |
|---|---|
| WAV | Built in |
| AIFF | Built in |
| FLAC | Built in |
| MP3 | Built in — JUCE's own bundled software MP3 reader (`JUCE_USE_MP3AUDIOFORMAT=1`); verified in the bench against generated fixtures and a real MP3 |
| OGG Vorbis | Built in (bonus) |
| M4A / AAC | **Not readable.** JUCE ships no cross-platform AAC decoder; the platform routes (CoreAudio on macOS, Windows Media on Windows) are not available everywhere and are not enabled. The app says "Format not readable" honestly for these files instead of faking support. |

## Duke the Engineer (the engine slot, now occupied)

Per Sonny's decision (Dec 11, 2026 — "Put Duke inside of the new
finisher. I do want his ear and him sitting inside of new finisher"),
`Source/Engine/EngineSlot.h/.cpp` now holds a **real** engine: Duke, a
conservative, measurement-driven corrective pass that runs inside the
mastering flow **after** the reference match and **before** the final
loudness / true-peak staging (so Streaming −14 LUFS / −1 dBTP and the
CD target are staged on the Duke-shaped audio and still measure on
target). Duke judges the candidate against plain engineering standards
— **not** the reference; the match chases the reference, Duke applies
his ear.

The slot contract is kept exactly:

- **Announced + visible** — the progress stage line names the pass
  ("Duke is listening…" / "Duke is shaping…"); the result panel lists
  every move in plain language with its measured amount.
- **Undoable** — the result keeps the pre-Duke renders; **UNDO DUKE**
  restores them bit-exactly, and exports written after an undo are the
  pre-Duke versions. A/B ORIGINAL remains the ultimate override.
- **Bit-clean dry copy** — the user's original file is never modified
  (checksum-verified in the bench).
- **Offline only** — no network anything.

Duke judges per-Hz band **density** (band share ÷ bandwidth), not raw
band shares. Moves fire only when a measured threshold is honestly
exceeded; if nothing exceeds one, Duke makes **no** moves and the
result says so plainly ("Duke listened — nothing needed touching.").
On silence / near-silence (RMS below −60 dBFS) he never fires at all.
Top-end moves are verified after the fact on an **absolute** band
level (shares renormalise and can hide a real cut): if a bell
delivered less than half its announced cut in the band it was aimed
at, Duke tops it up once at the same centre, inside the cap, and the
announced amount is corrected to match.

| Check | Threshold (fires past) | Move | Cap |
|---|---|---|---|
| Harshness | presence density (4–8 kHz) > mids + 3.0 dB | bell cut, 5 kHz, Q 1.0 | −3.0 dB |
| Sibilance | 8–16 kHz density > 2–4 kHz + 3.5 dB | bell cut, 10 kHz, Q 1.0 | −2.5 dB |
| Low-mid mud | 120–500 Hz **bulge** > 1.8 dB over the track's own spectral-slope line (see below) | bell cut, 280 Hz, Q 1.0, scaled 0.75 × (bulge − 0.8) | −3.0 dB |
| Thin / light | low density (20–120 Hz) > 5.0 dB below the track's own average | low shelf lift, 90 Hz | +2.5 dB |
| Over-wide | side/mid ratio > +1.0 dB | side trimmed toward −3 dB | −4.0 dB |
| Collapsed | side/mid < −25 dB and correlation > 0.995 | **left alone, and Duke says why** (widening would mean inventing content) | — |
| Over-crushed | crest < 6.0 dB | gentle expansion relief | +2.0 dB |

**Why mud is judged on a bulge, not a level** (recalibrated in fix
pass #4): the original test — 120–500 Hz density vs the mids —
fired at the full −3.0 dB cap on almost every real-shaped track,
because programme energy naturally falls ~3 dB per octave with
frequency: the low-mids legitimately sit several dB over the mids
per Hz. That is a mix's *slope*, not mud. Duke now draws the slope
line in log-frequency between the neighbouring bands (60–120 Hz and
500–1k) and measures how far the 120–500 Hz densities sit **above
that line**. Spectrally smooth material (pink noise, dark mixes,
bright mixes — any overall tilt) reads a bulge of ~0.5 dB or less
and is left alone; a genuine low-mid pile-up reads its excess and
is cut in proportion to it.

Duke never invents content, never re-arranges, never touches the
performance.

## Build

- Linux/macOS: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --target NuFinish NuFinishTest NuFinishShot`
- Windows: `.\build-windows.ps1` (Visual Studio 2022), or the GitHub
  workflow in `.github/workflows/build-windows.yml`.
- JUCE is expected beside the project in `../JUCE`, else the shared
  dev-tree checkout; override with `-DJUCE_DIR=...`.

## Tests

- `NuFinishTest <fixtureDir> [realMp3] [quick]` — Duke's bench:
  synthetic user/reference pair with known differences; monotonic
  match distance across the three strengths; both exports
  re-measured on target — CD loudness-vs-target and both ceilings
  asserted at **every** strength, not just BALANCED; A/B
  loudness-match within ±0.3 LU; decode coverage; original file
  checksum unchanged. A high-crest (~25 dB) transient fixture
  asserts loudness reach via limiter drive and that the written
  files measure at/under both ceilings on an independent in-harness
  sinc true-peak meter; a Duke-style pair (dark/narrow/dynamic user,
  bright/wide/tight reference) asserts per-axis no-regression —
  tonal bands, width (monotonic with strength), crest, weight —
  and that report wording never prints a negative "closer".
  Fixtures for the decode checks are generated with ffmpeg
  (`fixture.wav/.aif/.flac/.mp3/.ogg/.m4a`). Engine checks: (a) a
  known harshness defect is announced and re-measures toward sane
  by roughly the announced amount — on share density *and* on an
  absolute band level; (b) a clean fixture gets no moves; (c) UNDO
  DUKE restores the pre-Duke master bit-identically; (d) the
  original checksum is unchanged; (e) with Duke active,
  Streaming/CD exports still re-measure on target; (f) Duke never
  fires on silence / near-silence. Fix-pass-#4 sections (also
  runnable alone via the `quick` argument): **R1** — spectrally
  smooth pink noise draws *no* mud cut on the bulge yardstick,
  while a deliberate +6 dB low-mid bell draws a proportionate one;
  **R5** — a 10.5 kHz sibilant fixture's *absolute* 9–11 kHz level
  falls by roughly the announced cut; **R3** — a sparse-burst
  fixture (30 ms bursts / 0.8 s, crest ~29 dB) masters to at/above
  its own input loudness on both targets, ceilings respected;
  **R2** — a quiet/dark slow-swell pair asserts the crest gap never
  regresses past +0.5 dB at any strength with streaming loudness
  still on target; **R4** — engine LUFS agrees with an independent
  in-harness BS.1770 meter (spec-design coefficients, native rate)
  within the documented 0.15 LU tolerance on the swell material.
- `NuFinishShot <outDir> <fixtureDir>` — renders the real app UI to
  `empty.png`, `loaded-match.png`, `progress.png` (mid-pass, Duke's
  stage line), `result.png` and `duke-result.png` (Duke's move list +
  UNDO DUKE on a defect fixture) for the face pass.
