# Source audit 260 — render / audio path (static reading + follow-up fixes)

Scope: `juce/src` of the 0.2.6-dev source tree. The ranked findings below began as a **static reading, not a measurement**.
Follow-up fixes are marked explicitly where they were built and measured; the original impact estimates remain estimates.
No build was run, no profiler, no timing. Every "impact" below is an estimate derived from
control flow and data volume, and is labelled as such. Nothing here is a test result.

Files read in full or substantially: `AudioEngine.cpp` (render callback, preparation, keys,
export), `AudioEngine.h`, `backend/RenderService.h`, `backend/PlaybackRenderQueue.h`,
`MainComponent.cpp::syncAudio`, `ProjectModel.h` (NoteData).

## Ranked findings

| rank | area | file:line | what is repeated / locked / copied, and how often | why it costs or risks an artefact | estimated impact | risk of changing | confidence |
|---|---|---|---|---|---|---|---|
| 1 | Real-time safety | `AudioEngine.cpp:4621-4665` | **FIXED**: two maps are now member scratch buffers; vectors are zeroed/reused and resized only when the device block size changes | Removed per-block allocator pressure from the audio thread. Render parity is byte-identical; live-stall behavior is covered separately by R6 | Formerly high | Low-risk reuse; built and verified in `D3E9B3A7…` | High |
| 2 | Real-time safety / per-sample cost | `AudioEngine.cpp:4510-4525`, `4668-4687`, `4749`, `4809` | `smoothedGain` runs **per output sample**, and inside it `fadeEnvelope(loaded,…)` calls `virtualContribution` (linear scan of *all* `virtualBindings`, 4500-4506), `sourceEdgeAt` (`upper_bound`, 4477), a `std::function<float(double)>` indirection (`contributionNormalization`, 4514) and `clipGainEnvelopeAt` (4686); `smoothedGain` then calls `virtualBindingAt` (another full linear scan, 4484-4488) **plus two `unordered_map::find` with `std::string` keys** (4676-4677) | Per sample the mixer executes O(V) work twice, a type-erased call, and two string hashes. Cost scales with the *whole clip's* binding count, not with what is audible at that instant; under a dense project this is the dominant per-sample cost and can starve the block deadline → dropouts | High (per sample × per clip) | Medium: needs a sorted per-binding interval index + memoised per-block span lookup; must preserve exact same arithmetic for legacy paths | High |
| 3 | Full project copy | `MainComponent.cpp:2969` → `AudioEngine.cpp:2718` (`syncProjectAsync(ProjectData project, …)`); same for `syncProject` at `2706`→`2709` (`PreparationRequest request { project, … }`) | Every edit publishes an audio snapshot **by value**: the caller's `const ProjectData&` is deep-copied into the parameter (all tracks → clips → notes → parts, envelope/contour vectors). The synchronous path then copies it *again* into `PreparationRequest`. On every note move / drag tick / parameter change | A 12-track ~1000-note project with per-note contour/envelope vectors is megabytes per edit; UI-thread stalls and memory churn on a drag, and the retired snapshot is destroyed on the message thread (`2726`, `2730` only moves it) | High on edit latency; grows with project size | Medium: pass `shared_ptr<const ProjectData>` / copy-on-write snapshot; large blast radius across call sites | High |
| 4 | Invalidation granularity | `AudioEngine.cpp:3162-3164`, `3262-3300`, `3274`, `3276-3284` | Reuse unit is the **whole track**, not the clip or the pitch group: `dependencyKey = preparationKey(*author)` is compared before any per-clip work, and on mismatch the entire track is rebuilt. `preparationKey` (3166-3258) is `ProjectModel::canonicalStateFingerprint(scope)` over a full copy of the track plus SHA-256 of every clip's source stat and every note's F0 payload | Editing one note of one clip re-keys and re-prepares **every clip on that track**; for voicebank/DiffSinger tracks `renderKey` also folds *all* clips of the track into every clip's key (1130-1144), so one edit invalidates the entire track's render cache → whole-track re-render where the user changed one note | High: the single largest amplifier of edit cost | Medium-high: the "shared pitch / overlap proof / source session read the complete track" invariant at 3162-3164 is real; a clip-level key needs those dependencies folded per clip, not removed | High |
| 5 | Repeated filesystem I/O per edit | `AudioEngine.cpp:1195-1213` (`renderKey`), `3226-3232` + `3233-3245` (`preparationKey::stamp`), `943-973` (`voicebankRenderStamp`), `1232` (`mergedRenderKey`) | Each **clip** key construction stats the model directory: 1 × `existsAsFile()` + 5 files × (`getLastModificationTime` + `getSize`) ≈ 11 syscalls per clip, plus the same per clip in `preparationKey`. `voicebankRenderStamp` performs a **recursive `findChildFiles(..., true, "*")`** over the whole voicebank directory whenever no stamp is passed — which is exactly what `mergedRenderKey` does (1232) and what `nativeClipWaveformHashPrepared` does when called with a null preparation | Thousands of filesystem calls per edit on a modest project; on a network/slow disk or a large voicebank (`findChildFiles` recursive over hundreds of files, each also stat'ed at 968-969) this is a visible edit stall that has nothing to do with audio work | Medium-high, and highly machine-dependent (worst on network drives / big banks) | Low: cache the model/bank stamp once per rebuild and pass it down; `renderKey` already accepts a stamp pointer | High |
| 6 | Real-time safety (blocking policy) | `AudioEngine.cpp:4544-4555` | The callback takes `renderLock` with **`tryEnterRead()`** and, if it fails, returns immediately after `clearActiveBufferRegion()` — i.e. the block becomes **silence**, not a repeat/last-block. Writers include `setAuditionTrack` (2807), `setUtauRenderNoteSelection` (2815), `setInferenceConfiguration` (2928), publish (4392), `exportWav` (5256, 5328) | Any writer that happens to hold the lock across a block boundary produces an audible gap. Selection changes are the common case (`setUtauRenderNoteSelection` on every selection edit) | Low-medium frequency but directly audible when it fires | Low: the writer side is already short; the choice of "silence" vs "keep last block / bypass" is a policy change | Medium-high (guard logic is clear; actual hit rate unknown without instrumentation) |
| 7 | Cache identity (possible wrong hit) | `AudioEngine.cpp:742-917` vs `ProjectModel.h:360-584` | `writeNoteRenderFields` — the note half of every render key — omits several `NoteData` fields that other code treats as audible: `nativePronunciationEdges` (drives source-edge spans, `AudioEngine.cpp:3339-3341`, `NativeSourceEdgePlan.cpp:33,150`), `vowelSplitsExplicit` and `simplifiedConsonant` / `pronunciationKind` (drive pronunciation zones, `PronunciationTiming.cpp:233-277`), `nativeAuthorPitchBaseline`, `scoreBaseline`, `melodyneConsonantCandidate`/`melodyneAttackSeconds`, `consonantMergeId` | If any of these reach the *rendered buffer* (not just mix-time gain), an edit that only changes them produces the **same key** → the previously rendered audio is served as if current: an audible stale render with no pending state | Medium: the source-edge family is mix-time (`sourceEdges` are recomputed every rebuild and applied in `fadeEnvelope`), so those are likely safe; the pronunciation/segmentation family is the real risk | Medium: needs a per-field audit of what the renderer actually reads; adding bytes to the key invalidates every existing cache entry (authors accept key churn routinely) | Medium |
| 8 | Serialisation vs parallelism | `AudioEngine.cpp:2775` (`preparationMutex`), `3259-4376` (per-track loop), `PlaybackRenderQueue.h:108-119` | Whole-track planning is a **serial `for` loop on one preparation thread**: `sharedPitchLines`, `applyNativeVirtualPitchStages`, `makeRenderRequest`, `nativeClipWaveformHashPrepared` (3568), `preparationKey`, per-clip `renderKey` — for every track, one after another. All preparations are additionally serialised by `preparationMutex` (and `exportWav` contends on it, 5189) | Per-track planning is CPU work that does not touch other tracks' data, so N tracks cost N × per-track planning with no overlap; on a 12-track project this is the second-biggest amplifier after rank 4 | Medium-high | Medium-high: the loop mutates `renderCache`, `loadedClips`, `preparedTracks`, `preparationStats`, `mld5SourceSessionTrace` and the `nativeSourceEdgeError` string. Per-track staging + merge is required — parallelising in place would be a data race | High |
| 9 | Repeated full-buffer passes | `AudioEngine.cpp:3881-3888` (publish), `3137-3143` (`sliceInto`), `3902` / `3147` (`measureNativeRenderedPeaks`), `4254` | Every rendered buffer is walked **3-4 times** with per-sample `getSample()` accessors: audible-range scan in the completion, `measureNativeRenderedPeaks`, and for sliced clips a second audible-range scan + a second peaks pass in `sliceInto` | Pure duplicated O(samples × channels × 3) work on the render workers; with `getSample()` bounds/stride indirection it is not vectorised. Delays render completion (i.e. delays the first audible block of a phrase) | Medium on worker throughput, not on the RT thread | Low: fuse the scans into one pass computing audible range + peaks | High |
| 10 | Per-sample double evaluation | `AudioEngine.cpp:4642-4666` then `4689-4825` | `fadeEnvelope` is evaluated for every sample of every `smoothOverlaps` clip in the overlap-normalisation pass (4663), and **again** for every sample in the mix pass (4673 via `smoothedGain`) | Doubles ranks 2's per-sample cost for exactly the clips that need overlap smoothing | Medium-high (same class as rank 2) | Low: the sums pass already visits every sample; it can cache the envelope per sample and reuse it in the mix | High |
| 11 | Key representation cost | `AudioEngine.cpp:1093-1220`, `1224-1241`, `3833`, `4223`, `4278` | Render keys are multi-KB `std::string`s (full `MemoryOutputStream` contents, sometimes `SHA-256` hex concatenated with `+=`). `mergedRenderKey` builds its key by repeated `key += renderKey(...) + ";"` per clip → quadratic copying for a long phrase, and re-derives every member's full key | Hashing/allocating tens of KB per clip per edit, plus O(n²) copying for merged phrases; the cache map then hashes these strings on every lookup | Low-medium | Low: hold a `std::uint64_t`/SHA-256 digest of the stream instead of the bytes; but debug traces currently print keys | Medium |
| 12 | Stale-state edges / diagnostics drift | `AudioEngine.cpp:3716-3720` vs `3727-3728`, `3577-3624` | `fallbackRendered` is unconditionally `reset()` whenever the clip id is present in `playbackFallbackByClip` (3716-3720), while the comment at 3727-3728 and the mixer's `loaded->fallbackRendered` read (4697) still describe stale audio as a fallback. Separately `preservesNativeSource` is only stamped when the cache entry is *created* (3840) | Behaviour and comments disagree, so a future change that re-enables the fallback re-introduces "old audio for edited notes" without any revision guard; the `preservesNativeSource` stamp being create-only is correct today only because keys are content-derived | Low today, high as a trap | Low | Medium |

## Top 5, with the call chains I traced

**1 — Heap allocation inside the audio callback.** `juce::AudioSourcePlayer` →
`AudioEngine::getNextAudioBlock` (`AudioEngine.cpp:4533`). After the lock guard (4544) and the
pending-audio gate (4618), the function constructs `std::unordered_map<std::string,
std::vector<float>> overlapEnvelopeSums` and `overlapCounts` (4621-4622), then for each
`loadedClips` entry with `smoothOverlaps` does `overlapEnvelopeSums[loaded->trackId]` (a node
allocation **and** a string copy, 4651-4652) and `sums.assign(info.numSamples, 0.0f)`
(4653-4654). Both maps are destroyed at the end of every block. The same block also runs the
master-limiter loop with `getSample`/`setSample`/`tanh` per sample per channel (4836-4855) and
posts `sendChangeMessage()` (4862). None of this is required to be per-block; all of it is
per-block today. On the export path the same function is called directly in a loop with 2048
samples (`exportWav` → `getNextAudioBlock`, 5293-5318), so the allocation repeats per export
block too. Static reading; no allocation counters run.

**2 — Per-sample O(bindings) work in the mixer.** Chain: mix loop 4689 → `smoothedGain`
(4668) → `edgeLocalTime` (4631) → `fadeEnvelope(loaded, local, virtualTime)` (4510) →
`fadeEnvelope(clip, local)` (4440) **and** `virtualContribution` (4491), which walks
`loaded.virtualBindings` linearly (4500-4506) calling `nativeVirtualMemberContribution`; then
`state->contributionNormalization(...)` — a `std::function<float(double)>` (declared
`AudioEngine.h:341`, assigned at 4297) — then `sourceEdgeAt` (`upper_bound`, 4477). Back in
`smoothedGain`, `virtualBindingAt` (4481) walks the same `virtualBindings` vector a second time,
and two `std::string`-keyed `unordered_map::find` calls run at 4676-4677. A third
`fadeEnvelope` evaluation already happened for the same sample in the sums pass (4663). Bindings
are per clip (`AudioEngine.h:383`), built per virtual group at 3400-3420, so a densely bound
track pays for the whole group at every sample of every member clip.

**3 — Whole-project copy per edit.** `MainComponent::syncAudio(const ProjectData&)` →
`audio.syncProjectAsync(data, …)` (`MainComponent.cpp:2969`) → parameter `ProjectData project`
**by value** (`AudioEngine.cpp:2718`) → `pendingPreparation.emplace(PreparationRequest
{ std::move(project), … })` (2727) → `preparationLoop` (2734) swaps it out and calls
`prepareProject` → `rebuildLoadedClips`. The synchronous sibling `syncProject(const
ProjectData&)` copies the caller's reference into a local `PreparationRequest` at 2709 — a
second full copy on the calling thread. `PreparationRequest` holds `ProjectData` by value, so
every revision is a deep copy of tracks/clips/notes/parts/curve vectors plus the (cheap,
shared_ptr) F0 payloads. Superseded copies are deliberately destroyed outside the mailbox lock
(comment 2730, `retired.swap` at 2726), which shows the copy volume is already a known concern.

**4 — Track-granular invalidation.** In `rebuildLoadedClips`, after the per-track loop begins
(3259), `reusableNative` and `dependencyKey = preparationKey(*author)` are computed (3272-3274)
and compared with the previous snapshot's `dependencyKey` (3276); only if the key *and* every
cached `RenderedClip` identity still match (3277-3284) is the track reused. `preparationKey`
(3166) copies the whole `TrackData` into a one-track `ProjectData scope` (3168-3169, a deep
copy), SHA-256s each distinct F0 payload (3177-3188), serialises `ProjectModel::
canonicalStateFingerprint(scope)` (3212) and appends per-clip source stamps (3233-3245). On a
miss the whole track is rebuilt: `sharedPitchLines` (3332), `applyNativeVirtualPitchStages`
(3338), then per clip `renderKey` (3584 / 3809) and a fresh render dispatch (3846-3910). Because
`renderKey` folds *all* clips of the track into *every* clip's key for voicebank tracks
(1130-1144: `for (const auto& neighbourClip : track.clips) … writeNoteRenderFields`), a
one-note edit on such a track re-renders every clip on it, not just the edited one.

**5 — Filesystem stats on the hot edit path.** `renderKey` (1093) re-derives the model/bank
identity per call: `hifiganModelDirectory` resolution with `existsAsFile()` (1195-1197), then
`getLastModificationTime()`/`getSize()` for `pc_nsf_hifigan.onnx`, `config.json` and
`hifisampler.json`, `hnsep/model.onnx`, `hnsep/config.json` (1205-1213), plus `voicebankRenderStamp(track)`
at 1187 when the caller passes no stamp. `voicebankRenderStamp` (943) does
`findChildFiles(otoFiles, findFiles, true, "*")` — recursive, whole bank — then `sort()`
(962) and two stats per kept file (968-969). Callers that pass a stamp: 3585, 3811, 4202 (the
main path, stamped once per bank per rebuild via `updateBankStamps`, 3157/3394-3406). Callers
that do **not** pass a stamp: `mergedRenderKey` (1232, once per member clip of every merged
phrase), `diagnosticUtauRenderKey` (2225), `nativeClipWaveformHashPrepared` (2361/2378-2381).
`preparationKey` independently repeats the per-clip stat triple (`stamp` = `existsAsFile` +
`getLastModificationTime` + `getSize`, 3226-3232, applied per clip at 3235) and stats the same
five model files plus both executables (3246-3256) once per track per rebuild.

## Follow-up status after the audit

Built and verified follow-up fixes:

- **R1** (`AudioEngine.cpp:4621-4665`): overlap scratch maps/vectors moved to members and reused on the audio thread.
- **R2** (`smoothedGain`): overlap vectors resolved once per clip instead of two string-keyed map lookups per output sample.
- **R6** (`CallbackReadLock`): a live lock-writer stall repeats only the immediately preceding block instead of returning a cleared silent block; offline rendering still blocks as before.
- **R7** (`writeNoteRenderFields`): audible pronunciation/source/segmentation fields added to the key, with `--smoke-render-key` locking included/excluded fields.
- **R9** (`measureWeightedNativeRenderedPeaks`): audible range and waveform peaks are now accumulated in one pass for slice/publish paths.

All follow-up builds retained byte-identical tt11/Shenyang renders, passed the 23-suite matrix and both real-window smokes; the deployed R9 build is `D3E9B3A7…`, receipt `G:/test/repair-242/r405-r9/deploy/deploy-receipt.json`.

Still open from this report: R4 whole-track invalidation, R5 filesystem stamps, R8 serial preparation, R10 duplicate fade evaluation, R11 key representation, R12 fallback diagnostics, and the UI-side snapshot findings in `source-audit-260-ui.md`.

## What I checked and found clean

- **`setPlaybackPosition` on the callback.** `AudioEngine.cpp:4543` → `RenderService.h:118` →
  `PlaybackRenderQueue.h:44-46`: a single relaxed atomic store, explicitly lock-free and
  allocation-free. Correct as documented.
- **Block boundary arithmetic.** The half-open sample grid and the `ceil(x - 1e-7)` convention
  are applied consistently on both ends of the block (4626-4630) and in the audition branch
  (4580-4581), and `edgeLocalTime` (4631-4641) deliberately snaps to the same absolute sample
  grid the PCM reads use, with a comment about the ULP case that previously emitted one
  full-volume sample at a seam. This is the seam handling done right.
- **Queue-update bracket.** `beginUpdate` (3103) is paired with `endUpdate` through the
  RAII `QueueUpdateScope` (3105-3117), whose body runs at function exit — i.e. *after* all
  render dispatch and after publish, not before. The `if (!published)` branch (3114-3115) keeps
  every live cache key active so a superseded preparation cannot cancel work the published
  snapshot still uses. This is correct; it is easy to misread as a use-before-populate bug.
- **Publish guard.** `rebuildLoadedClips` re-checks `generation != requestedPreparation` and
  `capturedSettings != settingsGeneration` *inside* the `preparationRequestMutex` +
  `renderLock` write section (4391-4394) before swapping (4395-4408). Settings changes cannot
  publish a stale snapshot, and `prepareProject` retries the loop while the generation is
  current (2778-2780).
- **Muted clips.** Filtered at load (`3523`) and excluded from duration (`4387`); the mixer
  loop does not need its own mute test. `referenceOnly` lanes are excluded at 3268 and in
  `trackIsAudible` (2793-2803).
- **Rest/empty-scope fallback leak.** The `anythingSounds` guard (3770-3777) explicitly closes
  the "typing RR kept playing the old phrase" hole; that reasoning is sound.
- **`renderCache` pruning.** Non-active entries are erased on every accepted rebuild
  (4412-4415), so the cache does not grow without bound across edits; buffers are reclaimed on
  the preparation lane after `renderLock` is released (comment 4410-4411).
- **Exclusive render lanes.** `PlaybackRenderQueue.h:108-119` makes `neural`, `llsm`,
  `diffSinger` and `classicUtau` mutually exclusive *per lane* while CPU work stays parallel —
  consistent with the decision (recorded as known) to keep GPU/ONNX concurrency at 1. Not
  re-reported as a finding.
- **`prepareToPlay` / `releaseResources`** carry no per-block work, and the audition reader path
  (4564-4613) uses a preallocated `auditionScratch` rather than allocating.

## What I did NOT examine

- Any measurement: no build, no profiler, no allocation hooks, no render traces. Every impact
  figure in the table is an estimate from static control flow. Nothing was run.
- The backend renderers themselves: `Mld5Renderer`, `NsfHifiganRenderer`, `UtauRenderer`,
  `OrtExecution`, `HifisamplerFlags` — i.e. the actual WORLD/NSF/MLD5 DSP, model caching,
  incremental decode, F0 analysis and its caches. Ranks 1-12 stop at the request boundary.
- `NativeAutoMaterial*.cpp/.inc`, `NativeVirtual*.h`, `NativeSourceEdgePlan.cpp`,
  `NativeAudioOverlap.h` internals: I read only the call sites from `AudioEngine.cpp`, not the
  planners. Their own caching (catalogue/Index/OTO enumeration, Kana/romaji resolution) is out
  of scope here.
- `PianoRollComponent.cpp` and the whole GUI/repaint path, including the pitch-line planner
  that the handoff notes attribute most edit latency to.
- The pitch-preview p95 area (known, partially optimised) — not re-reported; I found no new
  specific cause in the audio path.
- Project file I/O, codecs, undo, MCP surfaces, test harnesses, and anything outside
  `juce/src`. `ProjectModel.cpp::canonicalStateFingerprint` was noted as a cost from its call
  site only; its body was not audited.
- Whether `eligible()`'s per-lane exclusivity is stricter than the DLL/engine requires: I did
  not read the engines, so I cannot say whether a second concurrent `llsm` job would be safe.
