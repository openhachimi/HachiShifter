# Melodyne 5 operational-design audit (HachiShifter dev)

Read-only audit of the *operating model* (which lane you click, what a drag commits, what a
tool means) against Melodyne 5. No `.cpp`/`.h` was modified. Parent agent owns engine edits.

Scope of evidence: our code cited as `path:line`; Melodyne cited to the official Help Center
chapters (fetched 2026-11-23) + the local RE notes. Where a Melodyne shortcut could not be
verified from a fetched chapter it is marked **unverified** — not asserted.

Test evidence (build `9520CBD6…`, `G:\hjs-tc\build\hachishifter-026-dev\…\HachiShifter Next.exe`,
`HACHI_TEST_SETTINGS_DIR=G:\test\melodyne-audit-242\settings`):

| command | exit | result |
|---|---|---|
| `--smoke-reference-tuning-layers G:\test\melodyne-audit-242\ref-layers` | **0** | 54/54 PASS, 0 FAIL (`verification.txt`, 54 lines) |
| `--smoke-melodyne-workflow G:\test\melodyne-audit-242\melodyne-workflow` | **0** | 26 PASS, 0 FAIL |
| `--smoke-native-context-views G:\test\melodyne-audit-242\native-context-views` | **0** | `native_context_views=1\|checks=52` |

These three passing suites *encode the current (disputed) contract*. They are regression
gates, not evidence that the model is right.

---

## 1. Melodyne 5's actual operational model

1. **Detection produces blobs, not an empty lane.** "Melodyne's characteristic blobs represent
   the notes found in your recording, which you can select, drag and edit"; vertical position
   is pitch under Melodic/Polyphonic, all notes sit on one line under Percussive.
   — [Quick Start §Checking the algorithm](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_QuickStart_studio?env=standAlone)
2. **Detection is corrected before editing**, in **Note Assignment Mode**, not by re-importing
   into a second copy. Same source as (1).
3. **Main Tool = `[F1]`, context-sensitive by position inside the blob**, with no unique
   functions of its own: it borrows the pitch / timing / separation tools' functions.
   — [Main Tool](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolMain?env=standAlone)
4. **Pitch vs time is decided by the first drag axis**, centre of blob; `[Alt]` suspends the
   grid (cents instead of semitones); you must release before changing axis. Same source.
5. **Blob front/back edges = note start/end**; when the neighbour is **soft-separated** it is
   stretched/compressed by the same amount to avoid gaps. Same source.
6. **Main Tool double-click on the blob centre = quantize to the nearest Pitch-Grid pitch and
   zero the fine offset**; `[Alt]+double-click` keeps the offset while still moving to the
   chord/scale tone. Same source. (This is *the* "correct intonation" gesture.)
7. **Above the blob = Note Separation Tool**: double-click inserts a separation; the two halves
   get **independently recomputed tonal centres** and may jump in pitch. Same source.
8. **Pitch Tool = `[F2]`; `[F2]` again = pitch modulation, again = pitch drift.** "The Pitch
   Tool is the topmost of the three pitch editing tools… responsible for the pitch center…
   independently of any modulation or drifting." Snapping follows the Pitch Grid
   (No Snap / Chromatic / Key / Chord).
   — [Pitch Tool](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolPitch_2?env=standAlone)
9. **Pitch transitions are a note-pair property, edited by dragging the rear of a note
   vertically**, and exist **only across a soft separation**. Same source + (10).
10. **Note Separation Tool = `[F6]`**, sub-tool **Separation Type Tool = `[F6]` twice**.
    Soft separation = linked timing **and** the precondition for pitch/formant/amplitude
    transitions; hard separation = fully independent notes. Soft can always become hard; hard
    can only become soft if it was soft originally (Percussive exception). Context menu adds
    *Separate Note*, *Separate Notes as Trills*, *Merge notes* (single note only).
    — [Note separation tools](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolSeparations_2?env=standAlone)
11. **Three macros only**: Correct Pitch (amount + "rein in pitch drift"), Quantize Time,
    Note Leveling. They act on the selection, else on the whole file.
    — Quick Start §The macros.
12. **Reference is a per-track *role*, not a second document.** Track headers carry an
    **Edit** button (colored blobs) and a **Reference** button (gray blobs):
    "The resulting gray blobs can neither be selected nor edited. They are there… solely for
    purposes of orientation." `[Cmd]`+click on further Edit buttons **adds** tracks so several
    are editable at once.
    — [Multitrack editing](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_Multitrack_ARA?env=standAlone)
13. **Roles swap by one gesture**: "switch the guitar track to edit mode or **double-click one
    of the gray blobs** and immediately the two tracks will swap roles." Same source.
14. **A reference track is still real audio and is audible**: the **Editing Mix Fader** blends
    edit tracks / reference tracks / all other Melodyne tracks, and double-clicking the Note
    Editor background gives local playback of exactly those. Same source.
15. **Melodyne has no notation/score lane.** There is no "score layer + empty tuning copy"
    object anywhere in the model; "reference" always denotes *another real audio track shown
    gray*. The only "intended" overlay is **Show Intended Notes** — gray frames on the semitone
    grid that "display the positions in pitch and time towards which the notes… will gravitate"
    — i.e. **derived from the same notes**, not a stored duplicate.
    — [Display and other options](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=standAlone) (PDF pp. 50–56)
16. **Pitch Grid has a Reference Pitch axis**: Scale Ruler + **Reference Pitch Ruler** with a
    master tuning (A4), "Default tuning" in Preferences. Quick Start/Preferences (PDF pp. 57–63).
17. **Editing is tool-driven, never freehand curve drawing.** The toolbox is Main, Pitch
    (+2 sub-tools), Formant, Amplitude, Fade, Sibilant Balance, Timing, Time Handles/Attack
    Speed, Note Separation (+Separation Type). There is **no draw/line/point pitch-curve tool**;
    the *pitch curve is a read-out* ("Show Pitch Curve… a thin line tracing the exact pitch"),
    always shown when the Pitch Tool is selected. TOC + Display options; and the local RE notes
    confirm the editor keeps **separate child representations for body, separator, time handle,
    pitch/formant/amplitude transition** — `D:\hjm\hachishifter\hjs\ex\reverse\notes\melodyne_pitch_engines.md:251-271`.
18. **Copying notes is bounded by audio-source identity** (same physical recording), while all
    other editing "transcends sources". — Multitrack editing §Copying.

---

## 2. Our current model (same items, as implemented)

1. Tool set is 12 free-standing modes, not one context-sensitive tool:
   `enum class Tool { note, draw, line, points, amplitude, flagCurve, connect, trim, modulation,
   drift, pitchCentre, formant }` — `juce/src/PianoRollComponent.h:42`.
2. Shortcuts: `[F1]`→`Tool::note`, `[F2]`→`pitchCentre`→`modulation`→`drift` cycle (native
   lanes only), `[F3]`→`formant` (guarded), `[F4]`→`amplitude` —
   `juce/src/PianoRollComponent.cpp:13537-13561`. The F1/F2 sub-tool cycle matches Melodyne.
3. **Stale contradiction in the same function**: the comment claims "F2 is this app's inline
   alias rename here, and there is no Formant tool, so those two stay unbound"
   (`PianoRollComponent.cpp:13532-13536`) while `13551-13560` implements F3→formant, and F2
   rename is a later, separate branch (`13565-13571`).
4. Pitch-tool double-click quantizes to semitones and `[Alt]` keeps the offset —
   `PianoRollComponent.cpp:12401-12427` (`model.quantizeNativeNotesToSemitones(ids)` at 12419).
   Matches Melodyne (6) **but only in the Pitch tool**, not in the Main tool.
5. Main tool click on an **already selected** note opens the material picker instead of
   selecting/quantizing: `12152-12155` sets `materialReclickCandidate`, resolved on mouse-up at
   `13236-13241`. Melodyne's Main-tool click selects; its double-click corrects pitch (6).
6. Freehand pitch authoring is first-class: `Tool::line` / `Tool::draw` / `Tool::points` start a
   track-wide stroke (`beginTrackPitchStroke`, `PianoRollComponent.cpp:12067-12089`), and
   "one pitch line per track" is a stated contract (`AGENTS.md:34`). The UI line *is* the render
   request (`AGENTS.md:10`).
7. Pitch Grid exists with chromatic/scale/chord presets — `juce/src/PitchGrid.h:16-180`,
   `ProjectModel.cpp:5299-5312`, menu `PianoRollComponent.cpp:3004-3028`. **No Reference Pitch /
   master tuning anywhere**: repo-wide grep for `referencePitch|masterTuning|a4Reference` hits
   only the unrelated material-annotation helper `referencePitch` (definition
   `NativeAutoMaterialIndex.cpp:57`, call sites `505`/`908`/`1468`), which is an annotated tone
   MIDI, not a tuning standard.
8. Note separation is a **model operation plus context menu**, not a tool: `splitNote`
   (`ProjectModel.cpp:6289`), `mergeNotes` (`6578`), dispatched at `PianoRollComponent.cpp:4096`;
   there is **no soft/hard separation type** and no `Separation Type` toggle (grep for
   `separateNote|mergeNote|snapToScale` finds no such tool path).
9. No Fade tool, no Sibilant Balance tool, no Time-Handles/Attack-Speed tool — the tool enum
   (`PianoRollComponent.h:42`) has none; fades/levels are envelope points/FLAG curves.
10. **Two independent reference mechanisms already exist.**
    (a) audio reference: `TrackData::referenceOnly` — "heard only while it is the track being
    worked on… silent whenever anything else is playing" (`ProjectModel.h:682-686`), enforced by
    `AudioEngine::trackIsAudible` (`AudioEngine.cpp:2793-2802`), used by the Melodyne workflow
    pairing (`MelodyneWorkflow.cpp:26`, `MainMelodyneWorkflow.cpp:22`).
    (b) score reference: `TrackData::scoreReferenceOnly` — "drawn as reference ghosts, never
    render audio, never take part in automatic material selection, and are never edited"
    (`ProjectModel.h:687-692`).
11. Import **converts** the imported lane into the read-only score lane and appends an **empty**
    tuning lane: `ProjectModel::createScoreReferenceLayers` (`ProjectModel.cpp:2223-2257`) sets
    `reference->scoreReferenceOnly=true; reference->compose=false` (2237-2238) and pushes a
    `TrackData tuning` with **no clips** (2243-2253). Applied to every new native lane on import
    — `MainComponent.cpp:7997` → `8042-8059`, async path `7952`.
12. Ghosts are painted as muted rounded rectangles with **no pitch curve, no phase colour**
    (`drawScoreReferenceGhosts`, `PianoRollComponent.cpp:8957-8993`) and are pushed **first** into
    the hit list so real notes win (`rebuildNoteHits`, `8100-8118`).
13. Left-clicking a ghost **creates a note in the tuning lane**: `12093-12104` / `12145-12150`
    call `onReferenceNoteClicked` → `MainComponent::createTuningNoteFromReference`
    (`MainComponent.cpp:8094-8103`) → `ProjectModel::materializeScoreReferenceNote`
    (`ProjectModel.cpp:2477-2493`) → `projectScoreReferenceTargets` (`2508-2569`).
14. The materialized note has **no source at all**: `note.materialAudioId.clear();
    materialRegionId.clear(); materialBoundAlias.clear(); nativeSourceStartSeconds=-1;
    nativeSourceEndSeconds=-1` (`ProjectModel.cpp:2565-2566`). Clicking a grey note therefore
    yields a silent note.
15. The score lane cannot be edited, captured, targeted, or rendered: `2347` ("A score reference
    carries no tuning to capture"), `2419` ("A score reference is read only"),
    `AudioEngine.cpp:5149` / `3268` / `2676`, `MainAutoMaterialSelection.cpp:174`,
    `PianoRollComponent.cpp:12351` / `12393` / `12457`.
16. Right-clicking a ghost is the *only* productive path: it opens the note menu with an
    auto-material scope of that one note (`12096-12100`), which projects into the tuning lane
    (`MainAutoMaterialSelection.cpp:294`, `320`, `403`; `NativeAutoMaterialApply.inc:325`).
17. **Both mechanisms share one field**: `TrackData::referenceTrackId`
    (`ProjectModel.h:693-696`) is written by `setTrackReference` for an *audio* reference
    (`ProjectModel.cpp:2216`) **and** by score layering (`2249`, `2331`), and read by
    `scoreReferenceFor` (`2469-2471`) and `projectScoreReferenceTargets` (`2517-2521`).
18. The only thing that makes import usable is behind an **off-by-default** preference:
    `import.autoMaterialPrompt` defaults to `false` (`MainComponent.cpp:8067`,
    `MainAutoMaterialSelection.cpp:334`), so the user lands on an empty lane with no prompt.
19. Tuning favourites (`captureTuningFragment` `ProjectModel.cpp:2337`, `applyTuningFragment`
    `2407`, menu ids `PianoRollComponent.h:906-907`) copy **whole tuned source owners** across
    positions — no Melodyne equivalent, and it deliberately crosses audio-source identity.
20. Wrench = note-assignment-style editing **inside** the piano roll
    (`PianoRollComponent.h:125-133`, `PianoRollRegistrationView.inc:22-54`,
    `MainRegistrationView.inc:7-42`), requiring a registered `MaterialAnnotationSession`; it can
    not be entered for the score lane.

---

## 3. Mismatch table

| # | Melodyne 5 | Ours | User-visible consequence | Sev |
|---|---|---|---|---|
| 1 | Detection gives editable, sounding notes immediately (§1.1) | Import converts the lane to read-only and appends an **empty** tuning lane (`ProjectModel.cpp:2237-2253`, `MainComponent.cpp:7997`) | After import the user sees a grey outline plus an empty lane: nothing to select, nothing to hear. Import looks broken. | **blocker** |
| 2 | A reference blob is a real note of a real track; one gesture swaps roles (§1.13) | Left-click on a ghost **manufactures** a note with no source (`PianoRollComponent.cpp:12145-12150`; `ProjectModel.cpp:2565-2566`) | Clicking grey notes yields silent notes; N clicks needed for N notes; the user believes material was chosen when it was not. | **blocker** |
| 3 | Reference role is a track property; pairing is a relationship (§1.12) | `referenceTrackId` carries **both** the audio-reference pairing (`2216`) and the score pairing (`2249`, `2517-2521`) | Pairing an audio reference (`MainMelodyneWorkflow.cpp:43`) overwrites the score pairing: ghosts vanish (`scoreReferenceFor` returns null, `2471`) and auto-material silently falls back to "tuning scope" (`2519`). | **blocker** |
| 4 | Reference tracks are audible and mixable (§1.14) | Score lane is hard-silent (`AudioEngine.cpp:5149`); audio `referenceOnly` lane is audible *only while being worked on* (`2793-2802`) | No way to hear the score/backing "behind" the tuning work; no Editing-Mix-Fader equivalent → cannot tune against context. | major |
| 5 | Editing is always available; the empty state does not exist | Usable path hidden behind `import.autoMaterialPrompt=false` (`MainComponent.cpp:8067`, `MainAutoMaterialSelection.cpp:334`) | Default install: dead end. User must discover right-click or click each ghost. | major |
| 6 | Main Tool click = select; centre double-click = correct intonation (§1.3, §1.6) | Main tool click on a selected note opens the material picker (`12152-12155`, `13236-13241`) | The most-used tool's most-used gesture means something else; users trained on Melodyne get a picker instead of a pitch fix. | major |
| 7 | Soft/hard separations are a first-class, visible, switchable property (§1.10) | Only `splitNote`/`mergeNotes` via menu (`ProjectModel.cpp:6289`, `6578`); no separation type, no `[F6]` tool | "Entry/exit" is expressed as CVVC boundaries + C/P instead; no way to express "these two notes are independent" at the score level, so neighbour stretching rules can't be controlled. | major |
| 8 | Note separation / Fade / Sibilant / Time-Hands are tools with their own hit zones (§1.10, §1.17) | Tools are only body-level modes; separation is a menu command; fades are envelope points | Gesture vocabulary absent; e.g. no drag-the-joint affordance, no fade-in/out handle on the note. | major |
| 9 | Pitch curve is a **read-out**; you edit via centre/modulation/drift (§1.17) | Freehand curve tools (`Tool::line/draw/points`, `12067-12089`) are the primary pitch editing surface and the UI line is the render request (`AGENTS.md:10`) | A Melodyne user's mental model ("I move the note") does not apply; conversely our line edits have no Melodyne counterpart, so "match Melodyne" cannot be satisfied by renaming. | major (deliberate deviation — see §6) |
| 10 | Reference Pitch Ruler + master tuning A4 (§1.16) | Partial: project/track `referencePitchHz`, frequency-dialog conversion and MLD5 propagation | Non-440 value persists and reaches MLD5 and LLSM2 pitch conversion; general ruler and remaining legacy backends still use 440 Hz; six MLD5 recovered-rate fixtures prove a 442 Hz request changes period conversion/output. | minor |
| 11 | Show Intended Notes / Show Pitch Curve / Highlight Track Affiliation are derived overlays from the same notes (§1.15) | Ghosts are a **second stored note list** painted as boxes, no intended-pitch frames, no affiliation dimming | Duplicate data + no "where should this note go" affordance; two sources of truth for the same musical fact. | major |
| 12 | Several tracks can be editable at once (`[Cmd]`+click, §1.12) | One `focusedTrack` string filters the hit list (`PianoRollComponent.cpp:8123`) | Cannot tune two parts in one view, cannot align a duet against another vocal. | minor |
| 13 | Detection errors are fixed in Note Assignment Mode on the same material (§1.2) | Wrench requires a *registered* material session (`PianoRollRegistrationView.inc:22`, `MainComponent.h:703`); score lane can't enter it, and is uneditable (`2347`) | A wrong imported lyric/pitch cannot be repaired in place; the only route is to materialize and edit a copy. | major |
| 14 | Copy/edit bound by audio-source identity (§1.18) | Tuning favourites copy whole owners to arbitrary positions (`ProjectModel.cpp:2407-2460`) | Works, but is a HachiShifter extension; do not present it as Melodyne parity. | minor |
| 15 | — | Stale comment says F2 = alias rename and "no Formant tool" (`13532-13536`) vs. actual F3 formant (`13551-13560`) | Maintainers may "fix" a correct mapping back to the wrong one. | minor |

---

## 4. Reference + tuning track: the correct design

**Verdict: keep the immutable imported score, but it must not be a track, and it must not
duplicate notes. The "two editable lanes" reading of the current design is wrong; the
"one editable lane + one derived benchmark" reading is right.**

Melodyne never stores the same musical event twice: the reference is either *another real audio
track* shown gray (§1.12) or *a derived overlay from the same notes* (§1.15). Our design stores
the imported performance twice — once as a note list in a silent lane, once (after
materialization) as source-less notes in a tuning lane — and then requires a per-note manual
promotion between them. That is the thing the user is objecting to; it is not a UI polish issue.

### 4.1 The three objects, separated

| object | what it is | where it lives | editable? | audible? | hit-testable? |
|---|---|---|---|---|---|
| **A. Working lane** | the one lane per part that owns notes *and* material | `TrackData` (compose=true), created at import with the imported notes already in it | yes, with all tools | yes | yes |
| **B. Score baseline** | per-note provenance: `origMidi`, `origStart`, `origDuration`, `origLabel`, `origPronunciationKind` | fields on `NoteData` (or one `ScoreBaseline` struct per note) | only via explicit "Restore to score" | no | no |
| **C. Reference role** | Melodyne's gray-blob state | `TrackViewRole { edit, reference, hidden }` on an **audio** track | no while `reference` | **yes** (mix fader) | double-click swaps role |

Rules:
- **A is the only editable object.** Import must land the user here with notes present.
- **B is a value, not a lane.** It is consulted by *snap/quantize/compare* commands and drawn as
  "intended" frames — never as a second note list, never as a separate `TrackData`.
- **C is a role.** It is the *existing* `referenceOnly` audio-reference concept, promoted from
  "silent unless worked on" to Melodyne's "gray, audible, one gesture to swap". The score lane is
  **not** a reference track by this definition and must be deleted as a concept.
- **Edits consult B, never by reading another lane.** Any command that needs the score calls
  `NoteData::scoreBaseline` on the note it is editing. There is no "read the other track" path,
  so the score can never become a second source of truth.

### 4.2 Concrete changes

**`ProjectModel.h` / `ProjectModel.cpp`**
- Add `struct ScoreBaseline { float midi; double startSeconds, durationSeconds; juce::String
  label; PronunciationKind kind; bool valid; }` and `NoteData::scoreBaseline`
  (serialise next to `ProjectModel.cpp:12127`; read back at `12656-12660`).
- ADD `ProjectModel::captureScoreBaseline(const juce::String& trackId)` — called once by the
  importer; idempotent; **no undo entry, no revision change** (provenance, not music).
- ADD `ProjectModel::restoreNotesToScoreBaseline(const std::vector<juce::String>& noteIds,
  juce::String& error)` — the `Edit > Restore Original` analogue; one undo.
- ADD `ProjectModel::setTrackViewRole(const juce::String& trackId, TrackViewRole, juce::String&
  error)` as the **single** role authority; make `referenceOnly` a legacy reader only
  (`ProjectModel.h:682-686`).
- **DELETE / retire**: `createScoreReferenceLayers` (`2223`), `appendScoreReferenceCopy`
  (`2259`), `materializeScoreReferenceNote` (`2477`), `scoreReferenceFor` (`2463`),
  `scoreReferenceTargetId` (`2495`), `projectScoreReferenceTargets` (`2508`), and the
  `scoreReferenceOnly` field (`687-692`). Its one genuinely useful guarantee — "single undo,
  repeated click is a no-op" (`ProjectModel.cpp:2489-2490`) — is preserved by making the
  corresponding operation idempotent in A.
- **Stop overloading `referenceTrackId`**: keep it for the *audio* pairing only (`2216`,
  `MelodyneWorkflow.cpp:42-66`). With B on the note, no score-side consumer needs it.
- Migration in `fromValueTree`: if a loaded project has `scoreReferenceOnly` lanes, read the
  ghost lane's notes into `scoreBaseline` of the paired tuning notes and drop the lane
  (one-time, at load; `12656-12660`).

**`MainComponent.cpp`**
- `createScoreReferenceLayersForImport` (`8078-8092`) → `finishScoreImportLayout(trackId)`:
  capture baselines, **leave the imported lane editable**, select it.
- `layerNewNativeScoreTracks` (`8042-8059`) → keep the loop, but it captures baselines + focuses
  the imported lane; delete the `createScoreReferenceLayers` call at `8049`.
- Async import: same substitution at `7952`.
- `createTuningNoteFromReference` (`8094-8103`) → delete; replace with
  `swapTrackRoles(const juce::String& trackId)` (Melodyne §1.13), wired from a double-click on a
  gray audio blob, not from a score ghost.
- `focusImportedTuning` (`8061-8076`) → `focusImportedLane`, and make the auto-material prompt
  **default-on** (`8067`, `MainAutoMaterialSelection.cpp:334`) since the working lane now always
  has notes and a selection to act on.

**`PianoRollComponent.cpp` / `.h`**
- `rebuildNoteHits` (`8094-8169`): delete the `scoreReferenceOnly` block (`8100-8118`). Intended
  frames must **never** enter `noteHits` (they are overlays, like `drawNoteHints`, `8995`).
- `drawScoreReferenceGhosts` (`8957-8993`) → `drawIntendedNoteFrames`, reading
  `note->scoreBaseline` from the **same** `noteHits`/snapshot pass, honouring a
  `Show Intended Notes` preference (Melodyne §1.15); add `Show Pitch Curve`-style always-on
  behaviour when `tool == Tool::pitchCentre`, as Melodyne does.
- `mouseDown`: delete both ghost branches (`12093-12104`, `12145-12150`) including the
  `onReferenceNoteClicked` callback (`PianoRollComponent.h:866`). Reference-role blobs get one
  behaviour: `double-click → swapTrackRoles`.
- Reuse the existing focus filter (`8123`) but widen it to a `std::set` of edit-mode tracks to
  reach Melodyne's `[Cmd]`+click add (§1.12) — no second hit pipeline.
- Tool vocabulary: add `Tool::noteSeparation` + soft/hard toggle mapping onto `splitNote` /
  `mergeNotes` (`ProjectModel.cpp:6289`/`6578`) and a new
  `ProjectModel::setNoteSeparationType`; bind `[F6]` twice for the type toggle (§1.10). Map the
  tool to *one* authority each — no parallel writer.
- Add a Main-tool quantize path: when `tool == Tool::note` and the second click is a
  double-click on a note centre, call `quantizeNativeNotesToSemitones` before the material-reclick
  path at `12152-12155` (Melodyne §1.6), keeping the `13236-13241` reclick contract for a
  *single* click.

**Do not** create a `ScoreReferenceTrack` class, a second note store, or a new overlay cache —
that would reproduce the defect with a new name.

---

## 5. Prioritised action list

**Status as of 2026-11-28** (see [handoff §8](handoff-242-current.md)): #1, #2, #3, #5, #7, #8 and #12 are
**done in the current limited contract**; #4, #6, #9, #10 and #11 remain open or partial (they add tool vocabulary or change an
established gesture, so they belong in their own round); #4 and #10 remain open. The design that
shipped is §4 with one deliberate difference: the legacy grey picture lane is *kept as a read-only
reader* for already-delivered projects instead of being deleted with a load-time migration, because
that migration would lose the picture of score notes that were never materialised.

1. **Import creates reference+tuning lanes.** **DONE.** GUI UST/USTX/MIDI import creates an immutable `scoreReferenceOnly` lane plus a paired empty editable tuning lane; focus and automatic material selection target the tuning lane. Verified by `--smoke-main-auto-material-ui` and the layered import evidence.
2. **Kill the score-lane ghost hit surface.** **DONE.** The ghost block in `rebuildNoteHits`, both
   `mouseDown` ghost branches, `onReferenceNoteClicked` and `createTuningNoteFromReference` are
   gone; `--smoke-reference-tuning-layers` now asserts a reference note is *not* a hit target.
3. **Un-overload `referenceTrackId`.** **DONE for the live path** — with no score lane created, only
   audio pairing writes it. The legacy helpers (`createScoreReferenceLayers`,
   `appendScoreReferenceCopy`, `projectScoreReferenceTargets`, `scoreReferenceFor`,
   `materializeScoreReferenceNote`) still exist for the read-only reader and for the diagnostics;
   they are no longer reachable from the UI.
4. **Make reference audible + role-based.** **NOT DONE** (open). Needs an Editing-Mix-Fader
   equivalent; `AudioEngine::trackIsAudible` is unchanged.
5. **Default the material prompt on.** **DONE.** `focusImportedLane` defaults
   `import.autoMaterialPrompt` to true; preview/cancel still never writes live notes.
6. **Main-tool double-click.** For native notes, the body dispatches the Pitch Tool's grid correction and the eligible upper band dispatches note separation. Preutterance alignment is available in the native note context menu.
7. **Note-separation tool + soft/hard type.** **F6 and the F6-twice Separation Type sub-tool are DONE in limited form.** Adjacent boundaries support soft↔hard with provenance, persistence and one undo; material/VC/reference guards remain. Dragging boundaries, trill split, multi-selection and full transition inspector are not implemented.
8. **Intended-note overlay from baselines** with a `Show Intended Notes` preference. **DONE** as
   `PianoRollComponent::drawIntendedNoteFrames` / `setShowIntendedNotes`, paint only, never in
   `noteHits`. The View-menu entry is now wired and validated in the [menu smoke](<G:/test/repair-242/r437-intended-view/view/engine-view-capabilities.txt#L5-L21>).
9. **Reference Pitch / master tuning.** **NOT DONE** (open). `PitchGrid` only defines pitch-class/lane membership; project/track `referencePitchHz` is now persisted and propagated into MLD5 and LLSM2 pitch conversion, while the general ruler and remaining legacy backends still use 440 Hz; six MLD5 recovered-rate fixtures prove a 442 Hz request changes period conversion/output. Do not relabel the grid root as master tuning. Separately, the existing chord/scale double-click now searches all legal MIDI lanes rather than falling back to an out-of-grid semitone when the chord's gap exceeds the old local search window. Tested sparse chord, MIDI endpoints, save/reopen and single undo in [native note click regression](<G:/test/repair-242/pitch-sparse-grid045/clicks/native-note-click-90326dcd353c4c3daed618430a149637/verification.txt#L62-L77>). Alt+double-click now uses the same writer to move to the scale/chord lane while retaining the old semitone offset; it remains a no-op on the chromatic grid. See [gesture and undo results](<G:/test/repair-242/pitch-alt-chord046/clicks/native-note-click-a752415e386e44cf98e019df2fd31f06/verification.txt#L78-L81>). Vertical Pitch Tool drag now also uses the active grid: the grabbed note snaps and the selection moves by its common delta; Alt bypasses snapping, horizontal-only motion does not quantize, and candidate lanes must fit the selection's MIDI bounds. Verified [gesture and single-undo results](<G:/test/repair-242/pitch-drag-grid047/clicks/native-note-click-b4ad317131984b8aabcdb03a5a9ac05b/verification.txt#L82-L90>). A No Snap grid mode is now exposed in the pitch-grid menu. It disables grid targets for double-click and vertical drag while preserving the same selection writer, cold codec and one-step undo; horizontal-only drag still does not commit. Verified [No Snap workflow](<G:/test/repair-242/pitch-no-snap048/clicks/native-note-click-7d99a306c7804faa8a947730ee931db6/verification.txt#L91-L97>). A project-level Reference Pitch field is now persistent with bounded 300–600 Hz validation, one undo and cold-read roundtrip; pitch-curve frequency dialogs use the project value for display/edit conversion, while legacy static anchor helpers and the renderer remain A4=440 until the ruler/renderer-wide conversion is wired. Verified [model interaction](<G:/test/repair-242/reference-pitch-display051/clicks2/native-note-click-0a1b8418ac7c4ae5a6a906e40d03c01f/verification.txt#L75-L78>).
10. **Repair detection in place.** **NOT DONE** (open).
11. **Multi-edit lanes.** **NOT DONE** (open).
12. **Delete the stale F2/formant comment.** **DONE.**


---

## 6. What NOT to change (deliberate contracts)

1. **Pitch-tool double-click → semitone quantize, `[Alt]` keeps offset**
   (`PianoRollComponent.cpp:12401-12427`, comment at `12413-12415` "Melodyne: [Alt]+double-click
   keeps the fine offset"). This is *correct* Melodyne behaviour (§1.6) — do not "unify" it away
   while adding the Main-tool path (action 6).
2. **F1/F2(+F3/F4) mapping and the F2 three-step cycle** (`13537-13561`). F1=Main, F2=Pitch,
   `[F2]` again = modulation/drift match §1.3/§1.8 exactly. Do not remap F2 to the inline alias
   editor because a stale comment says so; the alias path at `13565-13571` is a *later* branch
   and must stay reachable on non-native lanes.
3. **Wrench opens note-assignment editing inside the piano roll and shares one material editor**
   (`PianoRollComponent.h:125-133`, `MainRegistrationView.inc:7-42`,
   `UnifiedMaterialEditorSmoke.h:314` "Quick-wrench and precise routes instantiate exactly the
   same factory class"). This is the Melodyne Note Assignment analogue (§1.2). 242 deployed it
   deliberately (`AGENTS.md:10`).
4. **Auto-material must never write into a read-only reference** — the invariant at
   `MainAutoMaterialSelection.cpp:174` and `NativeAutoMaterialApply.inc:325` ("one writer, one
   transaction"). Any redesign must keep *exactly one* commit path; do not add a second
   `setNote*` writer for score targets.
5. **Pairing stays a relationship: no audio copy, no extra undo.** `ProjectModel.h:693-695`
   ("it is a relationship only and never copies audio… or affects either track's sound"),
   proven by `--smoke-melodyne-workflow` `pairing_is_one_undo` / `pairing_is_noop` (26 PASS).
6. **The score picture must stay a *minimal* lane, never a clone.** Explicit rationale at
   `ProjectModel.cpp:2274-2279`: cloning doubled the file 242 MB → 483 MB and pushed real Main
   open past its 60 s budget. Whichever way §4 lands, do not clone clips/source facts.
7. **CVVC boundaries + C/P entry-exit semantics are a synthesis contract, not Melodyne
   imitation** (`docs/AI_INTERFACE_ARCHITECTURE.md` 215/216; `NoteData::cvvcBoundaries`,
   `ProjectModel::setCvvcBoundary`; `docs/AI_CODE_GUIDE.md:129`). Adding a Melodyne-style
   separation type must not re-interpret CVVC joint drags.
8. **Tuning favourites stay** (`ProjectModel.cpp:2337/2407`, `PianoRollComponent.h:906-907`,
   242 deployed them). They are a HachiShifter extension with no Melodyne counterpart; keep them
   and label them as such, do not delete them to "match Melodyne".
9. **`import.autoMaterialPrompt` must not be re-wired into a *silent* import.** The 216 contract
   is "queue the selector, do not submit" (`AGENTS.md:17`); action 5 flips the default, not the
   semantics (preview/cancel still must not write live notes —
   `docs/reference-tuning-layers-216.md:8`).
10. **The three suites that currently pass must keep passing**, or their assertions must be
    *rewritten with a stated reason* in the same change: `--smoke-reference-tuning-layers`
    (54/54), `--smoke-melodyne-workflow` (26/26), `--smoke-native-context-views` (52 checks), all
    exit 0 on build `9520CBD6…`. Suite 1 encodes the design this report recommends replacing; it
    is the one expected to change.

---

### Notes / limits of this audit

- Melodyne Formant, Amplitude, Fade/Sibilant, Time-Handles and Pitch-Grid chapters could not be
  fetched (Help Center is a JS app; only topic IDs discovered by search were readable). Their
  *existence and scope* is taken from the manual table of contents (PDF pp. 5–7) and Quick Start;
  **`[F3]`/`[F4]` as Melodyne defaults remain unverified** — do not cite them as official.
- No listening/A-B evaluation was performed; every "consequence" above is a code-and-manual
  inference, not an audio measurement.
