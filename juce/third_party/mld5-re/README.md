# Melodyne 5 tuning reconstruction — independent investigation

Scope: tuning DSP only; no HachiShifter integration or edits, no Ghidra execution, no licensing/activation changes. **User constraint: no more mouse interaction with Melodyne; reuse the historical test procedures and corresponding files. GUI-export automation is disabled and its owned test process was closed.** Original algorithm parity is a research target, **not yet globally achieved**.

## Artifact

- Windows-installed core: `/mnt/c/Program Files/Common Files/Celemony/Bundles/MelodyneCore-5.4.0.036.dll`
- Local identical analysis copy: `artifacts/MelodyneCore-5.4.0.036.dll`
- SHA-256 verified 2026-10-29: `b0e0a58b8351a89e4d18eb85f995fd0cb8f13ba74c64361dc4815203fc470159`
- Size: 89,387,008 bytes; historical version label 5.4.0.036, x86-64.
- Persistent IDA database: [saved analysis](artifacts/MelodyneCore-5.4.0.036.dll.i64). Worker instance IDs are ephemeral; query the current IDA session instead of reusing an old ID. All new native analysis uses IDA, not Ghidra.

## Historical evidence audit

Read `../1.md`, `../ai.md`, `../reverse/melodyne5/README.md`, and `../HachiShifter/reverse/notes/{melodyne_pitch_engines.md,algo_test_log.md}`. Existing exported pseudocode is historical Ghidra output, not fresh IDA evidence.

Critical corrections:

1. A same-bin magnitude mask is not, by itself, pitch translation. The recovered ordinary melodic path shifts pitch through period-synchronous source-frame selection and the rolling output clock. Local frame readout ratio rho normally stays1; post-IFFT resampling is not the normal pitch mechanism.
2. Later logs correct normalization to plain source magnitude in the denominator, not a kernel-weighted accumulation.
3. The extraction/crossfade kernel was guessed as Hann/Hermite. It must be recovered from code/table initialization, not substituted.
4. Rendered track70 uses generator111 and a **nonnull** shaper163. Null outer-generator fields do not establish its branch. The [active preparation ledger](notes/active-preparation.md) now derives a narrowly neutral audible packet from actual arrays and original numeric/control instructions, rather than silently replacing the shaper by null.
5. Existing composite scores (+5=80.17, -5=80.01, +12=83.86, -12=75.12) use bespoke EQ/controls and do not demonstrate spectral equivalence. Early input/output-change scores are not original-versus-reconstruction comparisons. Even identity bypass does not verify neutral resynthesis.
6. Historical records asserted overlapping active elements, but the fresh ownership audit disproves that interpretation: root track18 has no elements; child track70 owns only element162. Element327 is detached and belongs to shaper163's reference list, not the active track. Keep fixed 0.050–0.300 s and full 0–0.576 s diagnostics separate without silently cropping.

## First code questions

| Address | Historical candidate | Required fresh check |
|---|---|---|
| `0x18298fda0` | kernel lookup helper | exact table, indexing, endpoint and initializer formula |
| `0x1819f2220` | normalized component mapping | dimensions, scaling and call arguments |
| `0x1819f8f70` | component-buffer construction | source bins / interpolation / phase ownership |
| `0x1819f9970` | spectral-frame processor | FFT packing, windows, mask, interpolation and OLA |
| `0x1819fb2e0` | melodic stretch driver | source/target clocks and phase continuity |
| `0x181a04830` | spectral reconstruction | complete signature, branch semantics and normalization |

Addresses are linked VAs at expected base `0x180000000`, not runtime addresses. Historical analyst-assigned names are not native symbols.

## Validation contract

No unsupported percentage score or auditory claim will count as parity. Preserve original WAV and edit/project identities. Report same sample rate/channel/length, raw waveform and multi-resolution complex/magnitude STFT errors, with explicit dB floor/window/hop. Any optional single global sample-lag correction must be bounded and reported separately from raw results. Never optimize EQ, gain, phase or per-frame alignment against the reference. Test neutral resynthesis (without bypass), ±5/±12 semitones, formants, attacks, voiced/unvoiced transitions, joins, and held-out samples once the corresponding implementation exists. A missing oracle or branch stays unverified.

Implementation begins with recovered primitives and differential tests before a full renderer; a standalone validator is not a recovered tuning algorithm.

## Current verified reconstruction

The library implements a bounded **ordinary period-based mono** path from supplied analysed component PCM and period data. It does not yet replace Melodyne's analysis/decomposition or every tuning mode.

- [Lagrange/kernel primitives](src/primitives.cpp), [evidence](notes/primitives.md): original cubic arithmetic, repeated-phase cosine table and native index rounding recovered. Native arithmetic tests preserve operation order; Windows libm table last bits remain a separate boundary.
- [Component reconstruction](src/component_reconstruction.cpp): original same-bin mask branch,576 native cases /587232 floats /zero bit mismatches.
- [Frame processor](src/spectral_frame.cpp), [evidence](notes/spectral-frame.md): original FFT conventions and window/readout handoff.1080 original composite cases /967680 floats /zero flag mismatches; maximum absolute arithmetic difference8.34e-7, with explicit near-zero relative-error limits. The portable FFT is not claimed bit-identical.
- [Period clock/startup](src/period_clock.cpp), [startup evidence](notes/period-startup.md): guarded prefill, processed startup, source-hop search and rolling clocks. Original source-selection slice:10800 states /zero mismatches.
- [Processed OLA correction](notes/processed-ola-correction.md): FFT/resample frames request **both** final windows, ADD L+H and skip tail COPY. Original flag-selection slice:720 cases /zero mismatches. This corrected a real prior implementation defect, not a fitted gain curve.
- [Sampled accessor](src/sampled_function.cpp): point evaluator120000 original comparisons /zero bit differences; forward segment endpoint/count/cache447162 original comparisons /zero differences.
- [Pitch cache](src/pitch_cache.cpp), [evidence](notes/pitch-cache.md): native-order float cent conversion and two smoothing passes. Original smoothing1040000 float comparisons /zero differences; original arithmetic fragments3810 comparisons /zero differences, under explicit host-CRT boundaries.
- [Active neutral preparation](notes/active-preparation.md): actual nonnull shaper's bounded audible packet derived from frozen fields, original factor code and derived flags.1638 native factor evaluations,1536 portable comparisons /zero differences. This is not general null-shaper equivalence.
- [Composed renderer](src/period_renderer.cpp), [cached R control](src/cached_control.cpp), [conditional unpitched sibilant](src/unpitched_renderer.cpp): no detector substitution, no fitted EQ/gain/phase, unsupported represented branches reject.

## Actual source and audio comparison

The old48kHz `a.wav` is a **neutral export**, not input PCM. The [corrected original](fixtures/historical-a/original-32000.wav) is32kHz/18432 samples, SHA-256 `e7244a5bd950767bb5be54b0a99683b5361185d09dafd9abb6cecb1d223f03c7`. [Frozen component data](fixtures/runtime-a-core540/manifest.json) was regenerated through the original application; principal+sibilant reconstructs that source to max1.49e-8. This validates supplied data, not an independently recovered separator.

[Full post-OLA metrics](tests/post_ola_metrics.json) compare **all27648 samples** of five historical48kHz PCM16 exports, with STFT256/1024/4096, reference-relative-80dB floor, no alignment, EQ, gain fit or cropping:

| Edit | Full RMSE | Magnitude log-MAE range |
|---|---:|---:|
| neutral |0.00003039|0.036–0.044dB|
|+5|0.00006009|0.036–0.051dB|
|-5|0.00009632|0.042–0.050dB|
|+12|0.00015418|0.036–0.067dB|
|-12|0.00052831|0.096–0.128dB|

The table above preserves the earlier OLA-only stage, not the final result. Recovered R-cache, [source-time feedback](notes/source-time-control.md), [actual final-component predicate](notes/endpoint-predicate.md) and [native gain shutdown](src/output_gain_control.hpp) remove the large glide and tail residuals without fitting. After the independently [verified original PCM16 conversion](notes/pcm16-conversion.md), **neutral is whole-WAV byte-identical; ±5/±12 have99.37–99.84% exact sample codes, with every remaining difference only±1LSB**. Full-file three-resolution log-MAE is **0–0.00573dB**, no alignment/gain/EQ fit or crop. Lead build **15/15 CTest** and independent full comparisons pass. See [current results/limits](RESULTS.md), [complete mismatch/STFT ledger](tests/pcm16_conversion_encoded_report.json), [usable production API](src/output_gain_control.hpp) and [build/call example](BUILDING.md). Q remains explicitly constant; actual full exporter ownership and general analysis/modes are not inferred from one short source family.

Run from this directory:

```sh
python3 tests/period_run.py
python3 tests/primary_render_run.py --fixtures
python3 tests/sibilant_run.py --diagnostic
python3 tests/cached_render_run.py --fixtures
python3 tests/source_time_run.py --fixtures
python3 tests/source_time_run.py --sanitize
python3 tests/output_gain_render_run.py --gain
python3 tests/pcm16_conversion_native_run.py
python3 tests/pcm16_conversion_encode_run.py
python3 tests/native_component_run.py --period
python3 tests/native_component_run.py --geometry
python3 tests/native_component_run.py --spectral-real
```

Native replay requires the integrity-checked local original image and is **test-only**; production C++ DSP does not call it. [Validation definitions](notes/validation.md) retain waveform and complex-STFT errors, format checks and all limitations.

## Still required

1. Keep all549 remaining±1LSB shifted sample differences visible; do not call them bit-exact reconstruction or fit them away. Do not reopen the GUI-export workflow.
2. Extend native control/source-time/gain admission only with corresponding evidence. The frozen fixture's source-time and pending-queue/shutdown path are now closed under their stated contracts, not arbitrary application runtime ownership.
3. Verify additional sources, settings, formants/attacks/joins and held-out cases. Analysis/decomposition, reference-phase, nonordinary modes and unsupported requests are not silently approximated.

The original requirement remains **in progress**, not globally complete.
