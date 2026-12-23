# UI / message-thread performance & operational-logic audit (260)

Scope: `juce/src`, UI and message-thread paths only. **READ-ONLY static reading** — no
source file was modified, nothing was built, no benchmark was run.

> **Evidence class: static reading.** Every finding below comes from reading code and
> counting occurrences. Where a number is quoted from an earlier in-repo measurement it is
> labelled *(repo-measured, not re-measured here)*. No timing in this report was measured by
> this audit. Nothing here is a test result.

Deliberate non-findings (already decided, per the brief): `shortNoteBodySlowLimit`,
`NativeBodyPitchCalibration` centre, "skip rebuild by revision", `HACHI_*` diagnostics,
`tests/` cost, and the known pitch-preview p95 area. None are reported below.

---

## Ranked findings

| # | Area | file:line | What is copied / repeated, and how often it runs | Why it costs | Estimated impact (basis) | Risk of changing | Confidence |
|---|---|---|---|---|---|---|---|
| 1 | Whole-project deep copies per edit notification | `MainComponent.cpp:4953`; `MainComponent.cpp:1862`; `AudioEngine.cpp:2718`+`:2727`; `PianoRollComponent.cpp:6418`; `TimelineComponent.cpp:245`; `TrackListComponent.cpp:114` | **6 independent full `ProjectData` copies per single edit notification**, from 4 listeners that each re-derive their own copy. Runs on every keystroke/drag-commit/toggle/undo | `ProjectModel::snapshot()` (`ProjectModel.cpp:1618-1622`) returns `project` **by value** under a lock: every track, clip, note, dense `pitchControlPoints`, `nativeSegments`, `cvvcEnvelopes`. The codebase itself calls one such copy the thing to avoid (`ProjectModel.cpp:1644-1645`) | Highest. Copy count is counted, not measured: 1 (Main) + 1 (engine mailbox) + 1 (control refresh, redundant) + 1 (roll) + 1 (timeline) + 1 (track list) = 6, ×N per edit gesture. Cost scales linearly with project size on the UI thread | Medium. Merging copies means giving panels a borrowed/immutable view; large blast radius but no semantic change | High |
| 2 | Per-tick full snapshot + full note scan for a status string | `MainComponent.cpp:5137-5138` → `AudioEngine.cpp:5046`, loop `:5052-5100` and `:5111-5113`; plus `MainComponent.cpp:5133-5134` | `AudioEngine::renderCapabilityWarnings(project.snapshot(), …)` runs inside `timerCallback` at **30 Hz** (`startTimerHz(30)`, `MainComponent.cpp:1394`) whenever idle/editing. Two more per-tick `loadedClips` scans under a read lock | Full deep copy + full track/clip/**note** scan on every tick to build a label string that is almost always identical; `nativeOto` tracks are scanned twice (`5063-5100`, then `5111-5113`). `activeRenderBackends()` (`AudioEngine.cpp:5033-5044`) also sorts a `StringArray` per tick | High. 30 × (1 deep copy + 1 full note scan + 2 locked scans) per second while the app is idle. A revision guard already exists two lines away (`refreshSelectionSummary`, `:5013-5015`) | Low. Behaviour is a pure derivation from `(revision, engine)`; caching or moving it to the existing revision guard is contained | High |
| 3 | Declared-but-unimplemented snapshot reuse | `MainComponent.h:564` vs `MainComponent.cpp:1843`, copy at `:1862` | `refreshProjectControls(const ProjectData* reuseSnapshot = nullptr)` — the header **names** the parameter for reuse and the only caller passes one (`MainComponent.cpp:5005`), but the definition declares it unnamed and always calls `project.snapshot()`. Once per control refresh | The optimisation exists in the API and was never wired: the caller's copy at `:4953` cannot be reused, so a second full copy is paid on purpose-looking code | High (it *is* the redundant copy inside finding 1). Counted: 1 guaranteed redundant copy per notification | Very low. Use the argument when non-null, else snapshot — 2-line change, no behaviour change | High |
| 4 | Whole-project rebuild + full snapshot inside `paint()` during native note drags | `PianoRollComponent.cpp:9080`, `:9147` (inside `paint()` `:9046`) | While `dragMode` is `moveNativeNote`/`resizeNativeLeft`/`resizeNativeRight`, **every repaint** does `snapshot = model.snapshot()` then `rebuildForcedNativeSeams` + `expandProjectClipParts(snapshot, true)` over the whole project | Each drag frame pays a full deep copy, a structural expansion of all clips into view parts, and `planNativeNoteMove` over all tracks/clips twice (`:9118-9143`). Frame cost therefore grows with project size, not with the selection | High during drags (this is the interactive path users feel). Counted per frame, not measured | Medium-high. The preview genuinely needs a mutated copy, but it need not be the *whole* project nor re-expanded per frame | High |
| 5 | Pointer-keyed hash cache invalidated by the drag snapshot → near-quadratic per-frame hashing | `PianoRollComponent.cpp:6759` (keyed by `&clip`), `:6779-6791`; callers `:7723`, `:7753`, `:7844` | `nativeClipHashes` is keyed by `const ClipData*`. Finding 4 replaces `snapshot` each frame, so **every** pointer misses. Each miss scans **all** tracks/clips (`:6789-6790`) and recomputes `AudioEngine::nativeClipWaveformHash` | O(visible clips × all clips) full pitch-context serialisations per drag frame, to answer "peaks for this clip". A stable key (clip id / hash) would make it a lookup | High during drags with rendered native waveforms. Counted from the pointer-keyed map + per-frame snapshot swap | Low-medium. Keying by stable identity is local; must verify preview-copy semantics the comment at `:6787-6789` protects | High |
| 6 | Single-note predicates implemented as whole-project scans, called per hit | `PianoRollComponent.cpp:6770-6777`; worst call site `:11234-11237` (also `:11372`, `:10819`, `:11213`) | `nativeNoteTimingEnabled(id)` scans all tracks → clips → notes for **one** id. At `:11234-11237` it is evaluated for **every** `noteHits` entry on every `mouseMove`, and it is placed **before** the cheap `bounds.contains()` test, so it cannot short-circuit | O(hits × notes) per mouse-move event. Bounds test is ~free and should gate the scan; the predicate itself should be a per-revision id set | High for hit-testing on large projects; mouse-move is a high-frequency event. Counted from the loop structure | Very low. Swap the operands for immediate partial relief; a revision-keyed id set removes the rest | High |
| 7 | No note index: three separate whole-project lookups for one id | `PianoRollComponent.cpp:1218` (`findNote`), `:1233` (`referenceNote`), `:1252` (`clipIdForNote`); paired scans at `:2939`, `:2988` | Each "give me note X" walks every track/clip/note. `:2939` runs `findNote(id)` **and** `nativeNoteTimingEnabled(id)` = 2 full scans for one answer. Per hit-test / per menu build | Duplicated O(N) work multiplied by hit-test loops; no index is rebuilt or maintained anywhere | Medium-high. Cost grows with note count in interactive paths. Counted | Low-medium. One revision-keyed id→(track,clip,note) index shared by all three | High |
| 8 | Two parallel authorities for publishing audio | `backend/McpServer.cpp:2102-2112` vs `MainComponent.cpp:2947-2969`; `AudioEngine.cpp:2706` (`syncProject`) vs `:2718` (`syncProjectAsync`) | MCP calls `audio->syncProject(project.snapshot(), …)` — the **synchronous** path — after an unconditional `audio->stop()`, and keeps its **own** `audioPrepared`/`preparedFingerprint`/`preparedDiffSingerOptions` state based on `contentFingerprint()`. The GUI uses the coalesced async mailbox with a **different** invalidation key. `waitForRender` busy-polls with `juce::Thread::sleep(10)` | Two owners of "is rendered audio current". The MCP-side skip key is exactly the content-fingerprint class the handoff says was removed from the GUI for swallowing pitch/expression; the sync path also blocks the calling thread and can `stop()` transport under a pending async preparation | Medium. Divergence is a correctness/staleness risk more than a throughput one; reachable only when MCP is enabled | Medium-high. Removing MCP's private dedupe in favour of the engine's request key touches tool semantics | Medium-high |
| 9 | Listener re-registration on every control refresh | `MainComponent.cpp:2035-2036` (in `refreshSelectedNoteParameter`), vs constructor `:874` and destructor `:1400` | Every control refresh re-runs `label->addListener(this)` over `smoothSlider`'s child labels. Added once in the constructor; `removeListener` only in the destructor | `juce::Label` does not deduplicate listeners, so the list grows by one per refresh for the life of the session, and each label text change then invokes `MainComponent::labelTextChanged` N times. Growth is unbounded; `labelTextChanged` itself is well-guarded, which limits the damage to scan/compare cost | Low-medium today, but a monotonic leak that makes the guarded callback progressively more expensive. Counted from the three sites | Very low. Delete `:2035-2036`; the constructor already registers | High |
| 10 | Quadratic note×waveform scan on each waveform-snapshot change | `MainComponentDiffSinger.cpp:337-341` | For each DiffSinger note, scans **all** `utauWaveforms` looking for a matching `noteId`. Guarded by pointer equality at `:333`, so it runs whenever a render completes, not every tick | O(notes × waves) with an `AudioEngine::utauNoteAudioHash(note)` recomputed inside the comparison. Should be one `noteId → wave` map built once | Medium. Fires per render completion, which during edit/preview cycles is frequent | Very low. Build a `std::map<juce::String,const UtauNoteWaveform*>` first | High |
| 11 | Whole-project rebuild delegated to the view on new waveform identity | `PianoRollComponent.cpp:6805`, `:6817` (from `MainComponent.cpp:5079`, per tick) | When the `utauWaveforms` shared_ptr changes, `setUtauNoteWaveforms` does `snapshot = model.snapshot()` + `rebuildForcedNativeSeams` + `expandProjectClipParts` + per-note cache rescan (`:6811-6812`) | A render completion for one track forces a whole-project copy and structural rebuild of the roll's view | Medium. Guarded by pointer equality (`:6802`), so the cost is per completion rather than per tick | Medium. Needs a narrower invalidation than "waveforms identity changed" | Medium |
| 12 | Synchronous file I/O + per-track work in notification/tick paths | `MainComponent.cpp:4961` → `:7191-7204`; `MainComponent.cpp:5092` → `TrackListComponent.cpp:195-204` | `checkExternalManifestChanges` stats `otto.ini` for **every** registered material root (2 syscalls each) on **every edit notification**; `refreshMeters` rebuilds a per-track caption vector (calling `outputEngineNameProvider` per track) on **every tick** | Blocking stat calls on the message thread in the notification path (repo context: 7 material roots ⇒ 14 stats per edit); per-tick per-track string building for a meters strip | Low-medium. Stat and small-string cost is real but bounded; matters on slow/network material roots | Low. Manifest polling already has a timestamp cache; the tick caption build is cheap to memoise on track identity | Medium |

---

## Top 5 — traced call chains

### 1. Six independent full-project copies per edit notification

A single model write calls `sendChangeMessage()` once. `ProjectModel` has **four** change
listeners registered independently (`MainComponent.cpp:1380`, `PianoRollComponent.cpp:385`,
`TimelineComponent.cpp:103`, `TrackListComponent.cpp:44`), and each one re-derives its own
copy:

```
project.<any edit>()
  → sendChangeMessage()
      ├─ MainComponent::changeListenerCallback            (MainComponent.cpp:4945)
      │    ├─ project.snapshot()                          (MainComponent.cpp:4953)   copy 1
      │    ├─ syncAudio(data)                             (MainComponent.cpp:4982)
      │    │    └─ audio.syncProjectAsync(data, …)        (MainComponent.cpp:2969)
      │    │         └─ syncProjectAsync(ProjectData project, …)   (AudioEngine.cpp:2718)
      │    │              → parameter is BY VALUE; moved into PreparationRequest (AudioEngine.cpp:2727)   copy 2
      │    └─ refreshProjectControls(&data)               (MainComponent.cpp:5005)
      │         └─ definition ignores the argument (unnamed) and does
      │            project.snapshot()                     (MainComponent.cpp:1862)   copy 3  ← finding 3
      ├─ PianoRollComponent::changeListenerCallback        (PianoRollComponent.cpp:7861)
      │    └─ rebuildLayout() → snapshot = model.snapshot() (PianoRollComponent.cpp:6418)  copy 4
      │         (+ a SECOND copy at :6437 when pendingSplitRestate is non-empty)
      ├─ TimelineComponent::changeListenerCallback         (TimelineComponent.cpp:188)
      │    └─ rebuild() → snapshot = model.snapshot()      (TimelineComponent.cpp:245)  copy 5
      └─ TrackListComponent::changeListenerCallback        (TrackListComponent.cpp:112)
           └─ snapshot = model.snapshot()                  (TrackListComponent.cpp:114) copy 6
```

The track-list copy is the clearest waste: the panel paints row names and meters but still
deep-copies every note of every clip. The timeline's `owners()` helper (`:237-243`) even
reads the *previous* snapshot before replacing it, so both copies are alive simultaneously.

Add `refreshProjectControls`' own extra copy when the audition track changed
(`MainComponent.cpp:1856-1859`: `syncAudio(project.snapshot())`), and the roll's second copy
on split restatement, and one notification can reach 7 whole-project copies.

### 2. 30 Hz full snapshot + full note scan for a status label

```
MainComponent::timerCallback()                       (MainComponent.cpp:5027, started :1394 at 30 Hz)
  → (not importing, no render in progress)
    → AudioEngine::renderCapabilityWarnings(project.snapshot(), audio.currentUtauOutputEngine())
                                                     (MainComponent.cpp:5137-5138)
        └─ for (track : project.tracks)              (AudioEngine.cpp:5052)
             for (clip : track.clips)
               for (note : clip.notes)               (AudioEngine.cpp:5063-5100)
                 … utauFlags / flagCurve / consonantVelocity / preutterance / overlap / stp / region checks
           if (nativeOto)                              (AudioEngine.cpp:5105)
             for (clip…) for (n…) inspect(n.utauFlags) (AudioEngine.cpp:5111-5113)  ← second full note pass
  → audio.activeRenderBackends()   (MainComponent.cpp:5133) → read lock + full loadedClips scan + sort (AudioEngine.cpp:5033-5044)
  → audio.activeRenderWarnings()   (MainComponent.cpp:5134) → read lock + full loadedClips scan
```

The result only feeds `statusLabel.setText(...)`. The same function already demonstrates the
right pattern 24 lines earlier: `refreshSelectionSummary` bails out on
`revision == selectionSummaryRevision` (`MainComponent.cpp:5013-5015`).

### 3. `refreshProjectControls`' reuse parameter is dead

`MainComponent.h:564`:

```cpp
void refreshProjectControls(const ProjectData* reuseSnapshot = nullptr);
```

`MainComponent.cpp:1843`:

```cpp
void MainComponent::refreshProjectControls(const ProjectData*)   // parameter unnamed
{
    …
    if (auditionTrackAtLastSync != selectedTrackId) syncAudio(project.snapshot()); // :1858
    const auto data = project.snapshot();                                          // :1862
```

`grep reuseSnapshot` over every `.cpp` returns **no matches** — the name exists only in the
header. The one caller that believes it is avoiding a copy is `changeListenerCallback`
(`MainComponent.cpp:5005`, `refreshProjectControls(&data)`) with `data` already copied at
`:4953`. So the copy-saving API is present, documented by its parameter name, and never
implemented.

### 4. `paint()` copies and re-expands the whole project on every drag frame

```
PianoRollComponent::paint(g)                                   (PianoRollComponent.cpp:9046)
  → if (dragMode == moveNativeNote || resizeNativeLeft || resizeNativeRight)   (:9075-9076)
      restore.original = snapshot                              (:9078)
      swap; budgetDeltaCache.clear()
      snapshot = model.snapshot()                               (:9080)  ← full copy, EVERY FRAME
      planNativeNoteMove over all tracks × clips (pass 1)        (:9118-9127)
      constrainedNativeNoteDelta over all tracks                 (:9131)
      planNativeNoteMove over all tracks × clips (pass 2)        (:9133-9142)
      rebuildForcedNativeSeams(snapshot)                         (:9147)
      expandProjectClipParts(snapshot, true)                     (:9147)  ← structural expansion of every clip
      nativePitchVisibilityCache.clear(); nativePitchAuthoredCache.clear()  (:9150)
```

Two `planNativeNoteMove` passes exist because the first pass only *narrows* `delta`; the
second commits. Both walk every track whose clips touch the selection. Note that the
snapshot is restored afterwards (`RestoreSnapshot`, `:9069-9074`), so the copy exists purely
to host a preview — but it is taken from, and expanded over, the entire project.

### 5. `nativeNoteTimingEnabled` — whole-project scan per hit, ordered wrong

```
PianoRollComponent::nativeNoteTimingEnabled(id)          (PianoRollComponent.cpp:6770-6777)
  for (track : snapshot.tracks)
    if (!trackShowsAllNativeRegions(track)) continue
    for (clip : track.clips)
      for (note : clip.notes)
        if (note.id == id) return true;                  // one id, whole project

PianoRollComponent::mouseMove(...)                        (PianoRollComponent.cpp:11205…)
  for (const auto& hit : noteHits)                        (:11234)
      if (nativeNoteTimingEnabled(hit.id)                 // ← full scan FIRST
          && hit.bounds.contains(event.position)          // ← cheap test SECOND
          && event.position.x <= hit.bounds.getX() + 6.f)
```

The scan runs even for hits nowhere near the pointer. `:11372` gets the order right
(`bounds.contains` first), which is direct evidence inside the same file that the ordering
at `:11234` is an oversight rather than a requirement. `findNote` (`:1218`),
`referenceNote` (`:1233`) and `clipIdForNote` (`:1252`) are three more independent
whole-project scans for the same one-note question, and `:2939` pays two of them per hit.

---

## What I checked and found clean (so absence of a finding is auditable)

- **`PianoRollComponent::timerCallback`** (`:13183-13207`) — marquee auto-scroll only, stops
  itself when not dragging and when the viewport cannot move. No snapshot, no model access.
  Clean.
- **`setPlayheadSeconds`** (`PianoRollComponent.cpp:983-1006`, `TimelineComponent.cpp:174`) —
  already band-limited: it repaints only the playhead strip plus two 24×40 edge marks, and
  early-returns on an unchanged value. The 30 Hz playhead is *not* a full-window repaint.
  Clean.
- **`SampleSettings::voicebankFilesRevision` path** (`MainComponent::refreshAfterVoicebankChange`,
  `:2577-2585`) — revision-guarded, returns immediately when unchanged, and queues a
  `sendChangeMessage` instead of working inline. Clean.
- **Source-file hashing for native source analysis** — `juce::SHA256(task->file)` at
  `MainComponent.cpp:7616` and `:7680` is inside the `executor(...)` lambda (owned annotation
  worker), not the message thread, with a cancel/document-identity check before and after.
  Correctly offloaded — no finding.
- **`PianoRollComponent::changeListenerCallback`'s synchronous `rebuildLayout`** — deliberately
  commented as a correctness-over-speed decision (`:7866-7872`): deferring it left the drawn
  pitch line one turn stale and broke "preview equals commit". I did **not** report this as a
  defect; the finding is about what `rebuildLayout` re-derives (finding 1), not about it being
  synchronous.
- **`refreshSelectionSummary`** (`:5010-5025`) — correctly guarded by
  `(selection ids, revision)` before scanning; only the scan itself is O(notes × selection)
  and it runs at most once per revision change. Acceptable; not ranked.
- **`setNativeClipWaveforms` / `setUtauNoteWaveforms` pointer-equality guards**
  (`:6762-6769`, `:6802`) — both early-return on identical shared_ptr, so the per-tick call
  from `timerCallback` is cheap in the steady state (the expensive part only fires on change;
  that part is finding 11).
- **`AudioEngine::refreshNativeWaveforms`** (`:2422-2426`) — generation-counter guarded,
  returns immediately when the generation has not moved. The heavy contribution-peak pass is
  gated behind that check; I did not rank it because it is not per-tick in the steady state.
- **`pollLiveMcp`** (`MainComponentMcp.cpp:401-433`) — iterates an almost always empty job
  list; the `renderEditFingerprint(project.snapshot())` at `:408` is short-circuited by the
  preceding `project.revisionNumber()!=j->revision` test, so it only runs for a live MCP job
  whose revision already moved. Not a per-tick cost.
- **`updateNoteDanceKeys` / `advanceNoteDance`** (`MainComponent.cpp:4119-4130`,
  `NoteDanceAnimation.h:29-30`) — key-state polls plus a timestamp subtraction. Clean.
- **Modulation/drift slider commit guards** — `applySelectedNoteParameter`
  (`:2253-2289`) and `labelTextChanged` (`:2233-2251`) both check revision, gesture capture
  and mixed-selection state before writing; `smoothGestureRevision` is validated on drag end
  (`:906-917`). No unguarded write found.
- **Undo/redo epoch handling on the edit paths I read** — `PianoRollComponent` drag commits
  guard with `model.revisionNumber()==<captured>` before writing (`:13230`, `:13238`,
  `:13275`, `:13284`), and `PianoRollCvvcEnvelope`/`PianoRollPointGroup`/`PianoRollDiffSingerOffset`
  all carry per-gesture revisions. I found no missing-epoch write, so I have **no** rev/undo
  finding to report beyond the two-authority issue in finding 8.

---

## What I did NOT examine

- **No measurements.** I did not build, run, or profile anything, and I did not run any
  `--smoke-*` harness. All timings and severities above are static estimates or counts of
  copies/iterations, except where explicitly marked *(repo-measured)* from prior docs.
- **Outside the UI/message-thread brief**: `AudioEngine`'s render workers and DSP internals,
  `NativeAutoMaterial*.cpp/.inc`, the UTAU/DiffSinger resamplers, `OtoWaveformEditorComponent`
  beyond its hashing call sites, `MaterialPronunciationCatalog`, `NativeAutoMaterialIndex`,
  and the whole `backend/` tree except `McpServer::syncAudio`.
- **`Main.cpp`** (~1.27 MB) was treated as out of scope: its ~180 `snapshot()` uses are
  smoke/CLI harnesses, not the running GUI. If any of those `--smoke-*` entry points are
  promoted to production paths, they need a separate pass.
- **The remaining ~480 `snapshot()` call sites** in the 516-match grep were not individually
  classified. I traced the ones on the notification, timer, paint, mouse and key paths listed
  above; the rest are in tool handlers, import/export setup, dialogs and diagnostics that run
  once per user action. A per-call-site classification of the full 1738-occurrence inventory
  remains open.
- **`PianoRollComponent::paint`'s drawing body** (`:9046-~9800`) was read only around the
  snapshot/expand/hash paths. The pitch-line planning and layering itself is the known
  partially-optimised pitch-preview area and was excluded by the brief.
- **Concurrency correctness** of `ProjectModel::lock` vs the four listeners, and the
  `preparationMutex`/`renderLock` ordering in `AudioEngine`, were not audited.
- **Visual correctness, audio output, and perceived responsiveness** — nothing here is an
  acceptance result.
