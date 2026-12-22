    add("material_listen","Export a bounded original WAV from the manager selection or one selected note's physical recording. No upload. Listen to the returned WAV before suggesting labels. Times are absolute source seconds.",{
        {"document_id",property("string","Current document")},{"note_id",property("string","Optional exact single selected note; omitted uses material manager")},
        {"from_seconds",property("number","Source time start; default selected note source start or 0")},{"to_seconds",property("number","Exclusive source end; at most 30 seconds")}});
    auto regions=property("array","1..128 ranges, absolute source seconds, overlaps allowed");
    auto region=property("object","One proposed non-destructive annotation"),rf=obj();
    for(const auto* key:{"start","end","p","c_end"})put(rf,key,property("number","Absolute seconds in original source"));
    put(rf,"label",property("string","Optional pronunciation, blank means unnamed"));put(rf,"unpitched",property("boolean","Explicit non-pitched material, not inferred from silence"));
    put(region,"properties",rf);put(region,"required",juce::Array<juce::var>{"start","end"});put(region,"additionalProperties",false);put(regions,"items",region);
    add("material_annotation_preview","Validate proposed regions against the latest listening interval. No file or project changes. Show the user the draft before publication.",{
        {"document_id",property("string","Current document")},{"listen_id",property("string","From material_listen")},{"regions",regions}});
    add("material_annotation_commit","After explicit approval, store a new annotation variant with a verified managed audio copy. Does not overwrite the source or edit project notes.",{
        {"document_id",property("string","Current document")},{"draft_id",property("string","From material_annotation_preview")},{"confirmed",property("boolean","True only after human approval")}});
    add("material_collection_list","Search personal material collections and legacy tuning favourites. Background job; no payload or raw audio returned.",{
        {"query",property("string","Name, tags or lyrics")},{"offset",property("integer","First match")},{"limit",property("integer","1..100, default 32")}});
    auto kind=property("string","performance: current selected notes; raw: listening interval; segmented: ordered ranges in that interval");
    put(kind,"enum",juce::Array<juce::var>{"performance","raw","segmented"});
    add("material_collection_save","Create an editable favourite. Managed copies original recordings, reference keeps paths. Does not add the item to automatic selection.",{
        {"document_id",property("string","Current document")},{"kind",kind},{"name",property("string","Optional name")},{"tags",property("string","Searchable tags")},
        {"managed",property("boolean","Default true")},{"listen_id",property("string","Required for raw or segmented")},{"regions",regions},
        {"confirmed",property("boolean","True after approval to save the collection")}});
    add("material_collection_audition","Render a favourite with its stored settings to a temporary WAV. No live project changes. Poll editor_job_status.",{
        {"document_id",property("string","Current document")},{"collection_id",property("string","Exact collection ID")}});
    add("material_collection_place","Place an editable favourite on a native track, preserving internal relative time. One Undo. Missing or changed media is rejected.",{
        {"document_id",property("string","Current document")},{"collection_id",property("string","From material_collection_list")},
        {"track_id",property("string","Editable native tuning track")},{"at_seconds",property("number","First note position in project seconds")}});
    add("native_workflow_status","Inspect track roles, pairing, material binding and analysis readiness counts. Includes empty tuning lanes; no lyrics or curves.",{});
    add("native_materialize_reference","Create or reuse tuning targets for explicitly listed notes on a different source track. The first call pairs the native target lane with that source. One undo; reference never edited. Does not choose a recording.",{
        {"document_id",property("string","Document from editor_status")},{"track_id",property("string","Editable native destination track, never the source lane")},{"note_ids",notes}});
    // No external paths, executable selection, voicebanks or track conversion.
    auto nativeEngine = property("string","Built-in native pitch algorithm. psola uses pitch-synchronous waveform grains.");
    put(nativeEngine,"enum",juce::Array<juce::var>{"psola","mld5","mld3","mld3-smooth","llsm2","world"});
    add("native_engine_preview","Preview a WHOLE editable native track pitch-engine change. Selected notes limit only the A/B audio range. With no notes selected, specify the focused native track. Commit only with explicit approval.",{
        {"document_id",property("string","Current document ID")},{"track_id",property("string","Exact native tuning track ID from native_workflow_status")},
        {"pitch_algorithm",nativeEngine}});
    auto patches=property("array","1..128 edits, one per selected ordinary native note; absolute values, omitted fields unchanged");
    auto patch=property("object","Native tuning changes"),fields=obj();
    put(fields,"note_id",property("string","Exact ID from editor_selection"));
    for(auto key:{"gain","breath","tension","formant_semitones","modulation","drift"})
    {
        const juce::String k(key);auto f=property("number","Absolute value (gain is linear; modulation/drift: 1 = 100%)");
        put(f,"minimum",k=="tension"?-1:k=="formant_semitones"?-12:0);
        put(f,"maximum",k=="gain"?4:k=="formant_semitones"?12:k=="modulation"||k=="drift"?2:1);
        put(fields,key,f);
    }
    put(patch,"properties",fields);put(patch,"required",juce::Array<juce::var>{"note_id"});put(patch,"additionalProperties",false);
    put(patches,"items",patch);put(patches,"minItems",1);put(patches,"maxItems",128);
    add("native_tuning_preview","Validate edits to selected native notes without mutation. Returns parameter deltas (not audio) and a one-use preview_id. Request approval before committing.",{
        {"document_id",property("string","Current document ID")},{"edits",patches}});
    add("native_tuning_commit","Commit the last native parameter, curve or whole-track engine preview in this window as one Undo. Refuses changed document, revision or selection.",{
        {"document_id",property("string","Same document as preview")},{"preview_id",property("string","Token from preview")}});
    add("native_tuning_audition","Render before and proposed WAVs in a new temporary folder without modifying the live project. One editable native track with recordings, maximum 30 seconds. Poll editor_job_status.",{
        {"document_id",property("string","Current document")},{"preview_id",property("string","Uncommitted token")},
        {"context_seconds",property("number","Extra context on each side, 0..3 seconds, default .3")}});
    add("native_tuning_inspect","Selected native notes only. Sample editable note-local pitch before shared glides and render budgeting, expose source evidence and review flags. Not measured output F0.",{
        {"samples",property("integer","2..65 evenly spaced samples per note, default 9")},
        {"offset",property("integer","Skip selected notes")},{"limit",property("integer","Page size 1..64")}});
    auto curves=property("array","1..64 edits. One pitch stroke and/or one complete gain envelope per selected note.");
    auto curve=property("object","Use note-local seconds; no cross-note spill"),curveFields=obj();
    put(curveFields,"note_id",property("string","Selected editable native note"));
    put(curveFields,"pitch",property("array","2..256 [seconds, absolute MIDI] points. Local stroke with preserved edge values; marks pitch user-authored."));
    put(curveFields,"amplitude_db",property("array","2..256 [seconds, gain dB -60..12] points. Replaces the note gain envelope."));
    auto curvePair = property("array","[note seconds, value]");
    put(curvePair,"minItems",2);put(curvePair,"maxItems",2);put(curvePair,"items",property("number","Finite number"));
    for(const auto* key:{"pitch","amplitude_db"})
    {
        auto series=curveFields[key];put(series,"items",curvePair);put(series,"minItems",2);put(series,"maxItems",256);
    }
    put(curves,"minItems",1);put(curves,"maxItems",64);
    put(curve,"properties",curveFields);put(curve,"required",juce::Array<juce::var>{"note_id"});put(curve,"additionalProperties",false);put(curves,"items",curve);
    add("native_curve_preview","Preview local pitch strokes and amplitude edits through the editor gesture planner. Use native_tuning_commit with the returned token for one Undo.",{
        {"document_id",property("string","Current document")},{"edits",curves}});
    add("native_glide_preview","Plan pitch transitions for one existing enabled virtual group. Select every member including VC first. Uses note-local pitch strokes across adjacent members. Timing and bindings stay intact. Audition then commit the token.",{
        {"document_id",property("string","Current document")},{"group_id",property("string","From native_tuning_inspect")},
        {"amplitude",property("number","Glide strength (0,1], default 1")},{"replace_controls",property("boolean","Only true after explicit approval to overwrite manually edited pitch controls")}});
    add("native_material_picker","Open the native picker for one selected tuning note. Default same sound. An explicit query searches other pronunciations without editing the lyric. Does not apply a recording.",{
        {"document_id",property("string","Current document")},{"note_id",property("string","Selected native note")},
        {"query",property("string","Optional alternate pronunciation, at most 128 characters")},
        {"browse_all",property("boolean","Show the manager's first 200 browse candidates instead of matching a lyric")}});
    add("native_material_candidates","Read ranked candidates or final picker status. Poll until ready/committed/closed/failed. Only committed denotes an actual change.",{
        {"document_id",property("string","Current document")},{"picker_id",property("string","From native_material_picker")},
        {"offset",property("integer","Start index")},{"limit",property("integer","1..64, default 16")}});
    auto choice=property("string","audition toggles raw preview; choose submits for verified binding; close dismisses an idle picker");
    put(choice,"enum",juce::Array<juce::var>{"audition","choose","close"});
    add("native_material_action","Use a specific picker candidate. Confirm the recording before choose; applying is asynchronous. Query native_material_candidates then re-read the binding.",{
        {"document_id",property("string","Current document")},{"picker_id",property("string","Current picker")},{"action",choice},
        {"candidate_id",property("string","Required for audition and choose")}});
    add("editor_review_material","Open the existing replacement picker for exactly one bound native note. Read editor_query first. Opening is not a commit: only a user choice changes the project. Never modifies the bank or global ranking.",{
        {"document_id",property("string","Document from editor_status")},{"note_id",property("string","Exact ordinary tuning note")},
        {"material_audio_id",property("string","Expected audio identity")},{"material_region_id",property("string","Expected region identity")}});
