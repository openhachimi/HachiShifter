#include "MainComponent.h"
#include "MaterialInbox.h"
#include "MaterialCollection.h"
#include "AssetManagerComponent.h"
#include "DiffSingerRequest.h"
#include "Hamood.h"
#include "HamoodProject.h"
#include "HamoodAudio.h"
#include "backend/McpServer.h"
#include "backend/LiveMcpBridge.h"
#include "backend/DiffSingerRenderer.h"
#include <cmath>
#include <iostream>

namespace hachi
{
namespace
{
using Server = backend::McpServer;
juce::var obj() { return new juce::DynamicObject(); }
void put(juce::var& v, const char* key, juce::var value) { v.getDynamicObject()->setProperty(key, std::move(value)); }
juce::var ok(juce::var v) { return Server::result(juce::JSON::toString(v, true)); }
juce::var fail(const juce::String& text) { return Server::result(text, true); }
juce::String str(const juce::var& v, const char* key) { return v[key].toString(); }
std::vector<juce::String> ids(const juce::var& v)
{
    std::vector<juce::String> result;
    if (auto* a = v.getArray()) for (const auto& n : *a) result.push_back(n.toString());
    return result;
}
bool in(const juce::String& name, const char* list)
{ return juce::StringArray::fromTokens(list, " ", "").contains(name); }
bool readOnly(const juce::String& name)
{
    if(in(name,"native_workflow_status native_material_candidates native_tuning_inspect material_collection_list"))return true;
    return in(name, "hamood_get_context hamood_alignment_preview hamood_analyse_audio hamood_audio_context hamood_preview editor_selection editor_status editor_query editor_job_status project_snapshot render_status transport_status analysis_status analyse_audio read_file list_directory sample_settings_read ds_capabilities ds_query_phonemes");
}
bool sameNoteScope(const std::vector<juce::String>& requested,const std::vector<juce::String>& current)
{
    if(requested==current)return true;
    if(requested.size()!=current.size())return false;
    auto a=requested,b=current;
    std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());return a==b;
}
juce::int64 renderEditFingerprint(const ProjectData& data,bool livePlayback=false)
{
    auto copy=data;
    if(livePlayback)for(auto& t:copy.tracks){t.volume=1.f;t.pan=0.f;t.solo=false;t.muted=false;}
    for(auto& t:copy.tracks)for(auto& c:t.clips)for(auto& n:c.notes)
        std::erase_if(n.utauFlagCurves,[](const auto& curve){return curve.flag.startsWith("DS:AUTO:");});
    ProjectModel model;model.replace(std::move(copy));return model.contentFingerprint();
}
juce::var property(const char* type, const char* description)
{
    auto p = obj(); put(p, "type", type); put(p, "description", description); return p;
}
constexpr auto batchNames="add_track set_track set_clip move_clip resize_clip duplicate_clip transpose_note edit_notes_pitch duplicate_notes resize_note set_note set_pitch_curve add_note remove_note toggle_note_connection remove_clip remove_track set_tempo ds_set_pitch_offset ds_set_parameter ds_set_pronunciation ds_set_timing";
juce::var toolsForWindow(bool backgroundOnly=false)
{
    juce::var tools = juce::Array<juce::var>();
    auto add = [&](const char* name, const char* desc, std::initializer_list<std::pair<const char*,juce::var>> fields) {
        auto t = obj(), schema = obj(), props = obj();
        put(t,"name",name); put(t,"description",juce::String::fromUTF8(desc));
        put(schema,"type","object"); for (const auto& [key,value] : fields) put(props,key,value);
        put(schema,"properties",props); put(schema,"additionalProperties",false); put(t,"inputSchema",schema);
        tools.getArray()->add(t);
    };
    auto notes = property("array","Exact note IDs; editor_select accepts [] to clear selection");
    put(notes,"items",property("string","Stable note ID"));
    add("editor_selection","Read ONLY notes currently selected in the editor / 读取当前选区。Use FIRST for 'these notes', 'this phrase', or 'what did I select'. Returns lyrics, note names, timing and tracks; empty selection returns no notes, NEVER the whole project.",{
        {"include_curves",property("boolean","Include selected notes' pitch/reference/FLAG curves; default false")},
        {"offset",property("integer","Pagination start, default 0")},{"limit",property("integer","Notes per page, 1..256, default 64")}});
    add("editor_status","Read the connected window, current file, revision, selection, playback and DS state",{});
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
    add("native_materialize_reference","Create or reuse tuning targets for explicitly listed score reference notes on a paired native tuning track. One undo; reference never edited. Does not choose a recording.",{
        {"document_id",property("string","Document from editor_status")},{"track_id",property("string","Paired tuning track, NOT reference track")},{"note_ids",notes}});
    auto patches=property("array","1..128 edits, one per selected ordinary native note; absolute values, omitted fields unchanged");
    auto patch=property("object","Native tuning changes"),fields=obj();
    put(fields,"note_id",property("string","Exact ID from editor_selection"));
    for(auto key:{"gain","breath","tension","formant_semitones","modulation","drift","body_residual_scale"})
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
    auto relative=property("object","Relative changes chosen by the assistant from the user's phrase. Omit anything the user wants preserved."),controls=obj();
    for(auto key:{"gain_db","breath","tension","formant_semitones","modulation","drift"})
        put(controls,key,property("number","Signed delta: gain ±12 dB, formant ±3 st, other controls ±0.5. Never use absolute slider values here."));
    put(relative,"properties",controls);put(relative,"additionalProperties",false);
    auto targets=property("array","Explicit subset of current selection, in any order. Omit to use all selected sung notes.");put(targets,"items",property("string","Selected note ID"));
    add("native_expression_preview","Natural language assistant: interpret the request first, then give relative changes and optional end changes interpolated by chronological note onset. No automatic keyword guessing. Preserves lyrics, recordings, timing and manual pitch. Report skipped notes and audition before asking for approval.",{
        {"document_id",property("string","Current document")},{"request",property("string","Original musical request, no file instructions")},
        {"start",relative},{"end",relative},{"targets",targets},{"preserve_pitch",property("boolean","Default true. Only disable for explicit pitch expression edits.")}});
    auto nativeEngine=property("string","Built-in native pitch engine; the change affects the whole track");
    put(nativeEngine,"enum",juce::Array<juce::var>{"mld5","mld3","mld3-smooth","world","psola","speech"});
    add("native_engine_preview","Preview one whole native track engine change without editing. Selection limits only audition. Focus the track; obtain approval before commit.",{
        {"document_id",property("string","Current document ID")},{"track_id",property("string","Focused editable native track ID")},{"pitch_algorithm",nativeEngine}});
    add("native_tuning_commit","Commit the last native parameter, curve or whole-track engine preview as one Undo. Refuses changed document, revision or selection.",{
        {"document_id",property("string","Same document as preview")},{"preview_id",property("string","Token from preview")},
        {"confirmed",property("boolean","Required after explicit approval for engine and expression changes. Expressions also require successful audition.")}});
    add("native_tuning_audition","Render before and proposed WAVs without modifying the project. One native track, up to 30 seconds. Engine previews use selected notes or the whole short track. Poll editor_job_status.",{
        {"document_id",property("string","Current document")},{"preview_id",property("string","Uncommitted token")},
        {"context_seconds",property("number","Extra context on each side, 0..3 seconds, default .3")}});
    add("native_tuning_inspect","Selected native notes only. Sample editable note-local pitch before shared glides and render budgeting, expose source evidence and review flags. Not measured output F0.",{
        {"samples",property("integer","2..65 evenly spaced samples per note, default 9")},
        {"offset",property("integer","Skip selected notes")},{"limit",property("integer","Page size 1..64")}});
    auto curves=property("array","1..64 edits. One pitch stroke and/or one complete gain envelope per selected note.");
    put(curves,"minItems",1);put(curves,"maxItems",64);
    auto curve=property("object","Use note-local seconds; no cross-note spill"),curveFields=obj();
    put(curveFields,"note_id",property("string","Selected editable native note"));
    put(curveFields,"pitch",property("array","2..256 [seconds, absolute MIDI] points. Local stroke with preserved edge values; marks pitch user-authored."));
    put(curveFields,"amplitude_db",property("array","2..256 [seconds, gain dB -60..12] points. Replaces the note gain envelope."));
    for(const auto* key:{"pitch","amplitude_db"}){
        auto points=curveFields[key],pair=property("array","[note-local seconds, value]");
        put(pair,"minItems",2);put(pair,"maxItems",2);put(pair,"items",property("number","Finite coordinate"));
        put(points,"items",pair);put(points,"minItems",2);put(points,"maxItems",256);
    }
    put(curve,"properties",curveFields);put(curve,"required",juce::Array<juce::var>{"note_id"});put(curve,"additionalProperties",false);put(curves,"items",curve);
    add("native_curve_preview","Preview local pitch strokes and amplitude edits through the editor gesture planner. Use native_tuning_commit with the returned token for one Undo.",{
        {"document_id",property("string","Current document")},{"edits",curves}});
    add("native_glide_preview","Plan pitch transitions for one existing enabled virtual group. Select every member including VC first. Does not rewrite timing or source bindings. Audition then commit the token.",{
        {"document_id",property("string","Current document")},{"group_id",property("string","From native_tuning_inspect")},
        {"amplitude",property("number","Glide strength (0,1], default 1")},{"replace_controls",property("boolean","Only true after explicit approval to overwrite existing group controls")}});
    add("editor_query","Read selected notes by default; scope=project with note_ids reads exact IDs across tracks. Ranges use absolute project seconds; curves are opt-in",{
        {"note_ids",notes},
        {"scope",property("string","selection (default) or project")}, {"track_id",property("string","Optional track filter")},
        {"from_seconds",property("number","Range start on project timeline")},{"to_seconds",property("number","Range end on project timeline")},
        {"include_curves",property("boolean","Include dense pitch, references and FLAG curves, default false")},
        {"offset",property("integer","Pagination start, default 0")},{"limit",property("integer","Notes per page, 1..256, default 64")}});
    add("editor_select","Change real GUI selection and focus; [] clears it",{{"note_ids",notes},{"track_id",property("string","Focus this track")}});
    add("native_material_picker","Search without a popup for one selected native tuning note. Poll native_material_candidates. An alternate pronunciation does not edit the lyric or apply a recording.",{
        {"document_id",property("string","Current document")},{"note_id",property("string","Selected native note")},
        {"query",property("string","Optional alternate pronunciation, at most 128 characters")},
        {"browse_all",property("boolean","Show the manager's first 200 browse candidates instead of matching a lyric")}});
    add("native_material_candidates","Read ranked candidates or final picker status. Poll until ready/committed/closed/failed. Only committed denotes an actual change.",{
        {"document_id",property("string","Current document")},{"picker_id",property("string","From native_material_picker")},
        {"offset",property("integer","Start index")},{"limit",property("integer","1..64, default 16")}});
    auto choice=property("string","audition plays raw audio; context renders a temporary WAV in the melody without committing. Poll native_material_candidates for context_state and context_wav. Only choose after user approval; close cancels.");
    put(choice,"enum",juce::Array<juce::var>{"audition","context","choose","close"});
    add("native_material_action","Use a specific picker candidate. Confirm the recording before choose; applying is asynchronous. Query native_material_candidates then re-read the binding.",{
        {"document_id",property("string","Current document")},{"picker_id",property("string","Current picker")},{"action",choice},
        {"candidate_id",property("string","Required for audition, context and choose")}});
    add("editor_review_material","Open the existing replacement picker for exactly one bound native note. Read editor_query first. Opening is not a commit: only a user choice changes the project. Never modifies the bank or global ranking.",{
        {"document_id",property("string","Document from editor_status")},{"note_id",property("string","Exact ordinary tuning note")},
        {"material_audio_id",property("string","Expected audio identity")},{"material_region_id",property("string","Expected region identity")}});
    auto commands=property("array","Ordered edits; pass revision and session only on the outer request");
    auto step=property("object","One project edit"),stepFields=obj(),stepName=property("string","Allowed edit tool");
    juce::Array<juce::var> allowed;for(const auto& key:juce::StringArray::fromTokens(batchNames," ",""))allowed.add(key);
    put(stepName,"enum",allowed);put(stepFields,"name",stepName);put(stepFields,"arguments",property("object","Tool-specific fields without expected_revision or session_id"));
    put(step,"properties",stepFields);put(step,"required",juce::Array<juce::var>{"name","arguments"});put(step,"additionalProperties",false);
    put(commands,"items",step);put(commands,"minItems",1);put(commands,"maxItems",128);
    add("editor_batch","Apply up to 128 project edit commands atomically with one Undo; imports, file and transport commands are excluded",{{"commands",commands}});
    add("editor_job_status","Read a background job's state/result; completed does not imply success, check result.isError",{{"job_id",property("string","ID returned by an asynchronous command")}});
    add("editor_cancel_job","Cancel a pending job; staged edits are discarded, external file writes may already have completed",{{"job_id",property("string","Job ID")}});
    add("ds_generate_pitch","Regenerate DS pitch using GUI logic; selection required unless whole_track=true",{{"whole_track",property("boolean","Explicitly regenerate entire focused track, default false")}});
    add("ds_generate_parameters","Regenerate DS prediction parameters using GUI logic; preserve offsets and unselected notes",{{"whole_track",property("boolean","Explicitly regenerate entire focused track, default false")}});
    add("ds_query_phonemes","Predict phoneme timing in full phrase context, returning only selected notes by default; includes stable note IDs and timing context",{{"whole_track",property("boolean","Return entire focused track instead of selection")}});
    add("ds_capabilities","Inspect the focused DS voicebank and its parameter support asynchronously",{});
    add("ds_set_pitch_offset","Set an independent additive semitone curve; preserves the original prediction reference",{
        {"note_id",property("string","DS note ID")},{"points",property("array","[[note_local_seconds, offset_semitones], ...]; [] resets to zero")}});
    add("ds_set_parameter","Set a DS actual parameter or offset curve; supports only parameters exposed by this voicebank",{
        {"note_id",property("string","DS note ID")},{"flag",property("string","Parameter code, e.g. BREC, ENE, TENC, VOIC")},
        {"layer",property("string","actual or offset")},{"points",property("array","[[note_local_seconds, value], ...]; [] clears curve")}});
    add("ds_set_pronunciation","Set per-note pronunciation override; empty text restores automatic conversion",{
        {"note_id",property("string","DS note ID")},{"text",property("string","Reading override, as in the GUI pronunciation editor")}});
    add("ds_set_timing","Set phoneme onset overrides from an inspected timing context; null restores prediction",{
        {"note_id",property("string","DS note ID")},{"timing",property("object","{context,tokens,starts}; starts in note-local seconds, null entries retain prediction")}});
    add("hamood_analyse_audio","Analyse one accompaniment clip with Beat This! small0 + BTC; background job, cached by source audio/model hash. Read-only project operation. No pitch or tempo edits.",{
        {"clip_id",property("string","Source accompaniment clip ID")},{"force",property("boolean","Recompute instead of using the cache, default false")}});
    add("hamood_alignment_preview","Preview a small beat-phase offset against the existing project tempo grid. Does NOT resolve whole-bar ambiguity or change audio/tempo. Inspect start/middle/end windows before applying move_clip.",{
        {"clip_id",property("string","Analysed accompaniment clip ID")},
        {"from_seconds",property("number","Project range start; default clip start")},{"to_seconds",property("number","Project range end; default clip end")},
        {"grid_divisions_per_quarter",property("integer","1..4; default 2 for an eighth-note grid")}});
    add("hamood_audio_context","Read cached timestamped chords, low-register chroma candidates, beats and downbeats on the CURRENT project timeline. Scores are not calibrated probabilities. Defaults to selected-note time range; explicit range or whole_clip required otherwise.",{
        {"clip_id",property("string","Analysed accompaniment clip ID")},
        {"from_seconds",property("number","Project time range start")},{"to_seconds",property("number","Project time range end")},
        {"whole_clip",property("boolean","Read the complete clip explicitly")},
        {"offset",property("integer","Chord pagination offset, default 0")},{"limit",property("integer","Chords per page, 1..256, default 64")}});
    add("hamood_get_context","Read project-persisted HAMOOD settings, manual key ranges, chord timeline, section labels and confirmation states. Timeline positions use quarter notes.",{});
    add("hamood_set_context","Replace HAMOOD project metadata with one undo step; read hamood_get_context first and preserve unrelated entries. schema=1; settings object; chords, sections, key_predictions arrays. Chords require start_quarter/end_quarter, label, pitch_classes 0..11, score 0..1 and confirmed. Confirmed chords survive audio reanalysis.",{{"context",property("object","Complete HAMOOD context from hamood_get_context, with your edits")}});
    {auto schema=tools.getArray()->getLast()["inputSchema"];put(schema,"required",juce::Array<juce::var>{"context"});}
    for(const auto* name:{"hamood_preview","hamood_generate"})
    {
        auto voiceSteps=property("array","Signed diatonic steps: +/-2 third, +/-3 fourth, +/-4 fifth, +/-5 sixth, +/-7 octave. Default [2]");
        put(voiceSteps,"items",property("integer","Diatonic steps"));
        auto manualSections=property("array","Manual key ranges, inclusive ruler bars; [{start_bar:1,end_bar:8,tonic:0,minor:false},...]. Must cover all target note onsets without overlaps; manual mode only.");
        auto segmentSchema=property("object","One manual key segment"),segmentProps=obj();
        put(segmentProps,"start_bar",property("integer","First ruler bar, 1-based; 0 for pickup"));
        put(segmentProps,"end_bar",property("integer","Last ruler bar, inclusive"));
        put(segmentProps,"confirmed",property("boolean","Whether this manual key range has been reviewed; default true"));
        put(segmentProps,"tonic",property("integer","C=0 ... B=11"));put(segmentProps,"minor",property("boolean","Natural minor, default false"));
        put(segmentSchema,"properties",segmentProps);put(segmentSchema,"required",juce::Array<juce::var>{"start_bar","end_bar","tonic"});put(segmentSchema,"additionalProperties",false);put(manualSections,"items",segmentSchema);
        add(name,juce::String(name)=="hamood_preview"
            ?"HAMOOD: preview key analysis and harmony pitches without changing the project. Defaults to current selection on focused track."
            :"HAMOOD: create independent harmony tracks with one Undo. Preview first; current selection by default, whole_track must be explicit.",{
            {"track_id",property("string","Source melodic/UTAU/DS track; defaults to focused track")},
            {"whole_track",property("boolean","Process entire source track instead of selection, default false")},
            {"key_mode",property("string","auto (single key), sections (detect modulation), manual")},
            {"tonic",property("integer","Manual tonic: C=0, C#=1 ... B=11")},{"minor",property("boolean","Manual natural minor instead of major")},
            {"section_bars",property("integer","Bars per modulation segment, 1..64, default 8")},{"voices",voiceSteps},{"manual_sections",manualSections},
            {"preserve_pitch",property("boolean","Preserve pitch shape and additive DS offsets, default true")},
            {"gain_db",property("number","New track gain relative to source, -36..6 dB, default -6")},
            {"audio_clip_id",property("string","Optional analysed accompaniment clip. Uses cached chords mapped to its current placement, choosing nearby chord tones with phrase voice leading; low-score/uncovered notes retain scale targets.")},
            {"minimum_chord_score",property("number","Uncalibrated BTC score threshold, 0..1, default .35")}});
    }
    const auto legacy = Server::diagnosticTools();
    for (auto t : *legacy.getArray())
    {
        if (str(t,"name")=="project_snapshot")
            put(t,"description","Explicit whole-project dump including dense curves. For current selected notes use editor_selection instead / 整个工程；当前选区请用 editor_selection");
        tools.getArray()->add(t);
    }
    for (auto& t : *tools.getArray())
    {
        const auto name = str(t,"name");
        if(backgroundOnly&&name=="editor_review_material")put(t,"description","FOREGROUND_REQUIRED: manual review opens a window. Use native_material_picker for background search.");
        auto schema = t["inputSchema"], props = schema["properties"];
        if(name=="editor_batch")put(schema,"required",juce::Array<juce::var>{"commands"});
        if(in(name,"editor_job_status editor_cancel_job"))put(schema,"required",juce::Array<juce::var>{"job_id"});
        if(in(name,"ds_generate_pitch ds_generate_parameters ds_query_phonemes ds_capabilities"))
        {
            auto timeout=property("number","Cancellation deadline, 1..3600 seconds, default 300");
            put(timeout,"minimum",1);put(timeout,"maximum",3600);put(props,"timeout_seconds",timeout);
        }
        put(props,"expected_revision",property("integer","Required for live edits: revision read from editor_status/editor_query"));
        put(props,"session_id",property("string","Optional assertion of the connected window session ID"));
        if(!props.hasProperty("document_id"))put(props,"document_id",property("string","Optional guard from editor_status; rejects a switched document"));
        if(name=="native_material_candidates")put(schema,"required",juce::Array<juce::var>{"document_id","picker_id"});
        if (!readOnly(name) && !in(name,"editor_cancel_job transport_stop"))
        {
            auto required = schema["required"];
            if (!required.isArray()) required = juce::Array<juce::var>();
            required.getArray()->add("expected_revision"); put(schema,"required",required);
            if(name=="material_listen")required.getArray()->add("document_id");
            if(name=="material_collection_save")for(const auto* key:{"document_id","kind","confirmed"})required.getArray()->add(key);
            if(name=="material_collection_place")for(const auto* key:{"document_id","collection_id","track_id","at_seconds"})required.getArray()->add(key);
            if(name=="material_collection_audition")for(const auto* key:{"document_id","collection_id"})required.getArray()->add(key);
            if(name=="material_annotation_preview")for(const auto* key:{"document_id","listen_id","regions"})required.getArray()->add(key);
            if(name=="material_annotation_commit")for(const auto* key:{"document_id","draft_id","confirmed"})required.getArray()->add(key);
            if(name=="native_materialize_reference")for(const auto* key:{"document_id","track_id","note_ids"})required.getArray()->add(key);
            if(name=="native_material_picker")for(const auto* key:{"document_id","note_id"})required.getArray()->add(key);
            if(name=="native_material_action")for(const auto* key:{"document_id","picker_id","action"})required.getArray()->add(key);
            if(name=="native_glide_preview")for(const auto* key:{"document_id","group_id"})required.getArray()->add(key);
            if(name=="native_engine_preview")for(const auto* key:{"document_id","track_id","pitch_algorithm"})required.getArray()->add(key);
            if(name=="native_expression_preview")for(const auto* key:{"document_id","request","start"})required.getArray()->add(key);
            if(in(name,"native_tuning_preview native_curve_preview native_tuning_commit native_tuning_audition"))
            {required.getArray()->add("document_id");required.getArray()->add(in(name,"native_tuning_commit native_tuning_audition")?"preview_id":"edits");}
            if(name=="editor_review_material")
                for(const auto* key:{"document_id","note_id","material_audio_id","material_region_id"})required.getArray()->add(key);
        }
        if (in(name,"project_new project_open import_melodyne")) put(props,"discard_unsaved",property("boolean","Explicitly allow replacing an unsaved document"));
        if (name.startsWith("ds_set_"))
        {
            auto required=schema["required"];
            required.getArray()->add("note_id");
            if(name=="ds_set_timing"){auto timing=props["timing"];put(timing,"type",juce::Array<juce::var>{"object","null"});}
            if(name=="ds_set_pronunciation")required.getArray()->add("text");
            else if(name=="ds_set_timing")required.getArray()->add("timing");
            else {required.getArray()->add("points");if(name=="ds_set_parameter"){required.getArray()->add("flag");required.getArray()->add("layer");}}
        }
        if (name == "export_wav")
        {
            put(props,"channels",property("integer","1=mono, 2=stereo, default 2"));
            put(props,"sample_rate",property("integer","8000..192000 Hz; 0 follows device"));
            put(props,"bit_depth",property("integer","16/24 PCM or 32 float, default 24"));
        }
    }
    return tools;
}
juce::String validateValue(const juce::var& value,const juce::var& schema,const juce::String& path)
{
    const auto type=schema["type"];
    auto matches=[&](const juce::String& t){
        if(t=="object")return value.getDynamicObject()!=nullptr;if(t=="array")return value.isArray();
        if(t=="string")return value.isString();if(t=="boolean")return value.isBool();if(t=="null")return value.isVoid();
        if(t=="number"||t=="integer")return (value.isInt()||value.isInt64()||value.isDouble())&&std::isfinite((double)value)&&(t!="integer"||std::floor((double)value)==(double)value);
        return true;
    };
    const bool match=type.isArray()?std::any_of(type.getArray()->begin(),type.getArray()->end(),[&](const auto& t){return matches(t.toString());}):matches(type.toString());
    if(!match)return "Invalid type or non-finite value: "+path;
    if(value.isInt()||value.isInt64()||value.isDouble()){
        if(path=="arguments.timeout_seconds"&&schema.hasProperty("minimum")&&schema.hasProperty("maximum")
            &&(double(value)<double(schema["minimum"])||double(value)>double(schema["maximum"])))
            return "timeout_seconds must be between "+schema["minimum"].toString()+" and "+schema["maximum"].toString();
        if(schema.hasProperty("minimum")&&double(value)<double(schema["minimum"]))return "Below minimum: "+path;
        if(schema.hasProperty("maximum")&&double(value)>double(schema["maximum"]))return "Above maximum: "+path;
    }
    if(value.isArray()){
        if(schema.hasProperty("minItems")&&value.size()<int(schema["minItems"]))return "Too few entries: "+path;
        if(schema.hasProperty("maxItems")&&value.size()>int(schema["maxItems"]))return "Too many entries: "+path;
    }
    if(const auto choices=schema["enum"];choices.isArray()&&!choices.getArray()->contains(value))return "Invalid value: "+path;
    if(value.getDynamicObject()!=nullptr)
    {
        if(const auto required=schema["required"];required.isArray())for(const auto& key:*required.getArray())
            if(!value.hasProperty(key.toString()))return "Missing argument: "+path+"."+key.toString();
        for(const auto& p:value.getDynamicObject()->getProperties())
        {
            const auto child=schema["properties"][p.name];
            if(child.isVoid()){if(!(bool)schema.getProperty("additionalProperties",true))return "Unknown argument: "+path+"."+p.name.toString();continue;}
            const auto error=validateValue(p.value,child,path+"."+p.name.toString());if(error.isNotEmpty())return error;
        }
    }
    if(value.isArray()&&schema["items"].isObject())
        for(int i=0;i<value.size();++i){const auto error=validateValue(value[i],schema["items"],path+"["+juce::String(i)+"]");if(error.isNotEmpty())return error;}
    return {};
}
juce::String validate(const juce::String& name,const juce::var& args)
{
    const auto tools=toolsForWindow();
    for(const auto& tool:*tools.getArray())if(str(tool,"name")==name)return validateValue(args,tool["inputSchema"],"arguments");
    return "Unknown tool: "+name;
}
juce::String targetsValid(const ProjectData& data, const juce::var& args)
{
    std::set<juce::String> tracks,clips,notes;
    for (const auto& t:data.tracks) { tracks.insert(t.id); for(const auto& c:t.clips) { clips.insert(c.id); for(const auto& n:c.notes) notes.insert(n.id); } }
    for (const auto* key:{"track_id","clip_id","note_id"})
    {
        const auto v=str(args,key); if(v.isEmpty())continue;
        const auto& set=juce::String(key)=="track_id"?tracks:juce::String(key)=="clip_id"?clips:notes;
        if (!set.contains(v)) return "Unknown "+juce::String(key)+": "+v;
    }
    for(const auto& id:ids(args["note_ids"])) if(!notes.contains(id)) return "Unknown note_id: "+id;
    return {};
}
}

struct MainComponent::McpState
{
    struct Job
    {
        juce::String id=juce::Uuid().toString(), kind, state="running";
        juce::var result;
        std::uint64_t revision=0;
        std::uint64_t documentSerial=0,preparation=0;
        juce::int64 renderFingerprint=0;
        std::vector<juce::String> selection;
        juce::String track;
        double began=juce::Time::getMillisecondCounterHiRes(), timeout=300;
        juce::var args;
        std::shared_ptr<std::atomic<bool>> cancel=std::make_shared<std::atomic<bool>>(false);
    };
    std::unique_ptr<Server> server;
    std::unique_ptr<backend::LiveMcpBridge> bridge;
    std::vector<std::shared_ptr<Job>> jobs;
    std::shared_ptr<Job> dsJob;
    inbox::Excerpt listening;
    inbox::Draft annotation;
    struct TuningPreview
    {
        juce::String token,document;
        std::uint64_t serial=0,revision=0;
        std::vector<juce::String> selection;
        std::vector<ProjectModel::NativeTuningPatch> edits;
        std::vector<ProjectModel::PointCurveEdit> curves;
        juce::String glideGroup,curveTrack;
        juce::String engineTrack;
        std::optional<PitchAlgorithm> engine;
        double amplitude=1.;bool replaceControls=false;
        bool expression=false,auditioned=false;
    } tuning;
    juce::StringArray roots;
    bool alive=true;
    juce::String document=juce::Uuid().toString();
    std::shared_ptr<Job> add(const juce::String& kind, std::uint64_t revision, juce::var args={})
    {
        auto j=std::make_shared<Job>(); j->kind=kind;j->revision=revision;j->args=args;
        j->timeout=(double)args.getProperty("timeout_seconds",300.0);
        jobs.push_back(j);
        while(jobs.size()>64){auto it=std::find_if(jobs.begin(),jobs.end(),[](const auto& old){return old->state!="running";});if(it==jobs.end())break;jobs.erase(it);}
        return j;
    }
};

bool MainComponent::diagnosticDsJobs()
{
    stopTimer();if(!mcp)mcp=std::make_shared<McpState>();project.resetDocument(ProjectData{});
    bool passed=true;const auto check=[&](const char* label,bool value){passed&=value;std::cout<<label<<'='<<value<<std::endl;};
    const auto make=[&](const char* name){
        const auto j=mcp->add(name,project.revisionNumber(),obj());j->documentSerial=project.documentIdentity();
        j->selection=pianoRoll.selectedNoteIds();j->track=selectedTrackId;return j;
    };
    const auto failed=[](const auto& j,const char* reason){return j->state=="failed"&&j->cancel->load()&&juce::JSON::toString(j->result).contains(reason);};
    auto expired=make("ds_generate_parameters");mcp->dsJob=expired;expired->began-=301000.;checkLiveDsJobs();
    check("deadline_requests_cancellation",failed(expired,"TIMEOUT"));
    finishMcpDiffSinger(false,"Cancelled");check("late_callback_keeps_timeout",failed(expired,"TIMEOUT")&&!mcp->dsJob);
    auto local=make("ds_query_phonemes");local->selection={"old"};checkLiveDsJobs();check("selection_change_discards_phonemes",failed(local,"SELECTION_CHANGED"));
    auto full=make("ds_generate_pitch");put(full->args,"whole_track",true);full->selection={"old"};checkLiveDsJobs();
    check("whole_track_ignores_local_selection",full->state=="running"&&!full->cancel->load());
    full->track="elsewhere";checkLiveDsJobs();check("whole_track_still_checks_focus",failed(full,"SELECTION_CHANGED"));
    auto cap=make("ds_capabilities");cap->revision++;checkLiveDsJobs();check("revision_change_invalidates_capabilities",failed(cap,"STALE_REVISION"));
    auto cancelled=make("ds_generate_pitch");cancelled->cancel->store(true);mcp->dsJob=cancelled;finishMcpDiffSinger(true);
    check("cancelled_not_reported_success",cancelled->state=="cancelled"&&bool(cancelled->result["isError"]));
    auto old=make("ds_generate_parameters");mcp->dsJob=old;diffSingerCancel=old->cancel;
    auto inspect=diffSingerCapabilityCancel;diffSingerCapabilityPending.insert("old-bank");diffSingerParameterLanePendingBank="old-bank";
    const auto prior=mcp->document;project.resetDocument(ProjectData{});liveMcpDocumentChanged();
    check("new_document_stops_old_prediction",failed(old,"DOCUMENT_CHANGED")&&prior!=mcp->document);
    check("capability_generation_replaced",inspect->load()&&!diffSingerCapabilityCancel->load()&&diffSingerCapabilityPending.empty()&&diffSingerParameterLanePendingBank.isEmpty());
    finishMcpDiffSinger(false,"Cancelled");check("document_failure_survives_callback",failed(old,"DOCUMENT_CHANGED"));
    for(const double timeout:{0.,3601.}){
        auto req=obj(),params=obj(),args=obj();put(req,"id",1);put(req,"method","tools/call");put(params,"name","ds_query_phonemes");
        put(args,"timeout_seconds",timeout);put(params,"arguments",args);put(req,"params",params);bool respond=false;
        const auto reply=handleLiveMcp(req,respond);check("invalid_timeout_rejected",respond&&bool(reply["result"]["isError"])&&juce::JSON::toString(reply).contains("between 1 and 3600"));
    }
    return passed;
}

bool MainComponent::diagnosticMcpTransport(const juce::File& folder)
{
    stopTimer();audio.stop();if(!mcp)mcp=std::make_shared<McpState>();
    project.resetDocument(ProjectData{});audio.syncProject(ProjectData{});
    bool passed=true;const auto check=[&](const char* label,bool value){passed&=value;std::cout<<label<<'='<<value<<std::endl;};
    const auto job=[&](const char* kind){
        auto j=mcp->add(kind,project.revisionNumber());j->documentSerial=project.documentIdentity();
        j->preparation=audio.completedPreparationGeneration();j->selection=pianoRoll.selectedNoteIds();j->track=selectedTrackId;
        j->renderFingerprint=renderEditFingerprint(project.snapshot(),j->kind=="transport_play");return j;
    };
    const auto call=[&](const char* name,juce::var args){
        auto request=obj(),params=obj();put(request,"id",1);put(request,"method","tools/call");put(params,"name",name);
        put(params,"arguments",args);put(request,"params",params);bool respond=false;
        const auto reply=handleLiveMcp(request,respond);return respond&&!bool(reply["result"]["isError"]);
    };
    {
        auto request=obj();put(request,"method","tools/list");put(request,"id",1);bool respond=false;
        auto tools=handleLiveMcp(request,respond)["result"]["tools"];
        if(!respond||!tools.isArray()||folder.createDirectory().failed())return false;
        std::set<juce::String> names;bool valid=true;
        for(const auto& tool:*tools.getArray()){
            const auto name=str(tool,"name");auto schema=tool["inputSchema"],req=schema["required"];
            valid&=name.isNotEmpty()&&names.insert(name).second&&schema["properties"].isObject();
            std::set<juce::String> keys;
            if(req.isArray())for(const auto& k:*req.getArray())valid&=keys.insert(k.toString()).second&&schema["properties"].hasProperty(k.toString());
            if(!readOnly(name)&&!in(name,"transport_stop editor_cancel_job"))valid&=keys.contains("expected_revision");
        }
        for(const auto& name:juce::StringArray::fromTokens(batchNames," ",""))valid&=names.contains(name);
        check("live_catalog_unique_and_complete",valid);
        check("live_catalog_written",folder.getChildFile("tools.json").replaceWithText(juce::JSON::toString(tools,false)));
        put(request,"background",true);
        const auto quiet=handleLiveMcp(request,respond)["result"]["tools"];
        const auto described=[](const juce::var& list){for(const auto& row:*list.getArray())if(str(row,"name")=="editor_review_material")return str(row,"description").contains("FOREGROUND_REQUIRED");return false;};
        check("background_catalog_marks_manual_review",quiet.isArray()&&quiet.size()==tools.size()&&described(quiet)&&!described(tools));
        auto review=obj(),params=obj();put(review,"document_id",mcp->document);put(review,"expected_revision",juce::int64(project.revisionNumber()));
        put(review,"note_id","not-selected");put(review,"material_audio_id","audio");put(review,"material_region_id","region");
        put(params,"name","editor_review_material");put(params,"arguments",review);put(request,"method","tools/call");put(request,"params",params);
        const auto priorFocus=juce::Component::getCurrentlyFocusedComponent();const auto refused=handleLiveMcp(request,respond);
        check("background_refuses_popup_before_lookup",bool(refused["result"]["isError"])&&juce::JSON::toString(refused).contains("FOREGROUND_REQUIRED")&&!materialInputSession&&priorFocus==juce::Component::getCurrentlyFocusedComponent());
        put(request,"background",false);const auto interactive=handleLiveMcp(request,respond);
        check("interactive_review_still_checks_target",bool(interactive["result"]["isError"])&&juce::JSON::toString(interactive).contains("Unknown note_id"));
        put(request,"background",true);put(params,"name","editor_status");put(params,"arguments",obj());
        check("background_status_available",!bool(handleLiveMcp(request,respond)["result"]["isError"]));
        check("job_id_mandatory",!call("editor_job_status",obj())&&!call("editor_cancel_job",obj()));
        auto edit=obj();put(edit,"note_id","fixture");put(edit,"gain",4.01);auto batch=obj();put(batch,"document_id","fixture");
        put(batch,"expected_revision",juce::int64(project.revisionNumber()));put(batch,"edits",juce::Array<juce::var>{edit});
        check("nested_range_enforced",validate("native_tuning_preview",batch).contains("gain"));
        put(edit,"gain",4.);check("range_boundary_accepted",validate("native_tuning_preview",batch).isEmpty());
        auto empty=obj();put(empty,"expected_revision",juce::int64(project.revisionNumber()));put(empty,"commands",juce::Array<juce::var>{});
        check("empty_batch_rejected",validate("editor_batch",empty).contains("commands"));
        auto outer=obj();put(outer,"expected_revision",juce::int64(project.revisionNumber()));auto cmd=obj();put(cmd,"name","set_tempo");
        auto fields=obj();put(fields,"bpm",143.);put(cmd,"arguments",fields);put(outer,"commands",juce::Array<juce::var>{cmd});
        const auto prior=project.savePoint();put(fields,"expected_revision",-1);
        check("nested_revision_rejected",!call("editor_batch",outer)&&project.savePoint()==prior);
        fields.getDynamicObject()->removeProperty("expected_revision");
        check("batch_dispatch_and_undo",call("editor_batch",outer)&&project.savePoint()!=prior&&project.undo()&&project.savePoint()==prior);
        auto query=obj();put(query,"document_id","old");check("document_guard_rejects_stale_read",!call("editor_query",query));
        put(query,"document_id",mcp->document);put(query,"scope","project");
        ProjectData fixture;for(const auto* id:{"a","b"}){
            TrackData t;t.id=id;ClipData c;c.id="clip-"+t.id;c.durationSeconds=1.;NoteData n;n.id="note-"+t.id;n.durationSeconds=.5;
            c.notes.push_back(n);t.clips.push_back(c);fixture.tracks.push_back(t);
        }
        project.resetDocument(fixture);put(query,"note_ids",juce::Array<juce::var>{"note-b"});
        const auto exact=liveMcpNotes(query,false);check("query_id_before_pagination",call("editor_query",query)&&int(exact["total"])==1&&str(exact["notes"][0],"id")=="note-b");
        put(query,"note_ids",juce::Array<juce::var>{});check("empty_ids_never_expand",int(liveMcpNotes(query,false)["total"])==0);
        fixture.tracks[0].trackType=TrackType::utau;fixture.tracks[0].pitchAlgorithm=PitchAlgorithm::utau;
        fixture.tracks[1].trackType=TrackType::diffSinger;fixture.tracks[1].pitchAlgorithm=PitchAlgorithm::utau;
        auto score=fixture.tracks[0];score.id="ref";score.scoreReferenceOnly=true;score.clips.front().notes.front().id="reference";fixture.tracks.push_back(score);
        std::vector<juce::String> selection;juce::String reason;
        const auto resolve=[&](const juce::var& a,const std::vector<juce::String>& current={}){
            return Server::resolveUtauRenderSelection(fixture,a,current,selection,reason);
        };
        auto scope=obj();check("headless_no_scope_clears",resolve(scope)&&selection.empty());
        check("live_omitted_uses_selection",resolve(scope,{"note-b"})&&selection==std::vector<juce::String>{"note-b"});
        put(scope,"note_ids",juce::Array<juce::var>{});check("explicit_empty_clears",resolve(scope,{"note-b"})&&selection.empty());
        put(scope,"note_ids",juce::Array<juce::var>{"note-a","note-a"});check("exact_ids_deduplicate",resolve(scope)&&selection==std::vector<juce::String>{"note-a"});
        put(scope,"whole_project",true);check("conflicting_scope_preserves_selection",!resolve(scope)&&selection==std::vector<juce::String>{"note-a"});
        scope=obj();put(scope,"whole_project",true);check("whole_only_voicebank",resolve(scope)&&selection==std::vector<juce::String>{"note-a","note-b"});
        scope=obj();put(scope,"note_id","reference");check("score_scope_refused",!resolve(scope));
        put(scope,"note_id","missing");check("unknown_id_refused",!resolve(scope));
        scope=obj();put(scope,"note_ids",juce::Array<juce::var>{"note-a",3});check("non_string_id_refused",!resolve(scope));
        ProjectModel isolated;isolated.resetDocument(fixture);Server headless(isolated,&audio);
        {
            const auto baseline=isolated.savePoint();
            const auto invoke=[&](const char* tool,const char* json){return !bool(headless.executeTool(tool,juce::JSON::parse(json))["isError"]);};
            check("invalid_curve_cannot_change_gain",!invoke("set_note",R"({"note_id":"note-a","gain":0.2,"flag_curve":{"flag":"g"}})")&&isolated.savePoint()==baseline);
            check("malformed_envelope_not_silently_cleared",!invoke("set_note",R"({"note_id":"note-a","amplitude_envelope":[[0,0],[0.1,"bad"]]})")&&isolated.savePoint()==baseline);
            check("unknown_curve_shape_refused",!invoke("set_note",R"({"note_id":"note-a","flag_curve_g":[[0,1,"bad"]]})"));
            check("id_list_no_partial_transpose",!invoke("edit_notes_pitch",R"({"note_ids":["note-a","missing"],"cents":100})")&&isolated.savePoint()==baseline);
            check("pitch_must_be_note_local",!invoke("set_pitch_curve",R"({"note_id":"note-a","points":[{"time_seconds":1.2,"midi":64}]})")&&isolated.savePoint()==baseline);
            check("pitch_missing_value_refused",!invoke("set_pitch_curve",R"({"note_id":"note-a","points":[{"time_seconds":0.1}]})"));
            check("note_local_fractional_pitch",invoke("set_pitch_curve",R"({"note_id":"note-a","points":[{"time_seconds":0,"midi":61.5},{"time_seconds":0.5,"midi":63}]})")&&isolated.undo()&&isolated.savePoint()==baseline);
            auto payload=juce::JSON::parse(R"({"note_ids":["note-a","note-b"],"expected_revision":1})");
            check("string_ids_accepted_live",validate("edit_notes_pitch",payload).isEmpty()&&validate("set_notes_portamento",payload).isEmpty());
            auto shape=juce::JSON::parse(R"({"note_id":"note-a","expected_revision":1,"flag_curve":{"points":[[-0.1,2,"smooth"]]},"region_flags":["a","","b",""],"amplitude_envelope":[[0,-2]]})");
            check("nested_flag_preutterance_accepted",validate("set_note",shape).isEmpty());
            put(shape,"amplitude_envelope",juce::Array<juce::var>{juce::var(juce::Array<juce::var>{0,1,2})});
            check("malformed_pair_rejected_live",validate("set_note",shape).contains("amplitude_envelope"));
        }
        scope=obj();put(scope,"note_id","note-b");const auto answer=headless.executeTool("utau_render_selection",scope);
        check("headless_ds_dispatch",!bool(answer["isError"])&&juce::JSON::toString(answer).contains("note_ids=1"));
        check("headless_reset_dispatch",juce::JSON::toString(headless.executeTool("utau_render_selection",obj())).contains("note_ids=0"));
        fixture.tracks[0].trackType=TrackType::hachi;fixture.tracks[0].compose=true;fixture.tracks[0].pitchAlgorithm=PitchAlgorithm::mld3;
        {
            ProjectData song;song.tracks={fixture.tracks[0]};song.tracks.front().pitchAlgorithm=PitchAlgorithm::mld5;
            project.resetDocument(song);pianoRoll.refreshFromModel();selectedTrackId="a";pianoRoll.setFocusedTrack("a");pianoRoll.setSelectedNoteIds({"note-a"});
            auto proposal=juce::JSON::parse(R"({"edits":[{"note_id":"note-a","amplitude_db":[[0,-6],[0.5,-2]]}]})");
            put(proposal,"expected_revision",juce::int64(project.revisionNumber()));put(proposal,"document_id",mcp->document);
            const auto mark=project.savePoint();check("curve_preview_no_mutation",call("native_curve_preview",proposal)&&!mcp->tuning.curves.empty()&&project.savePoint()==mark);
            auto apply=obj();put(apply,"preview_id",mcp->tuning.token);put(apply,"expected_revision",juce::int64(project.revisionNumber()));put(apply,"document_id",mcp->document);
            selectedTrackId="other";check("curve_focus_change_refused",!call("native_tuning_commit",apply)&&project.savePoint()==mark);
            selectedTrackId="a";check("curve_one_commit_and_undo",call("native_tuning_commit",apply)&&mcp->tuning.token.isEmpty()&&project.undo()&&project.savePoint()==mark);
            auto invalid=juce::JSON::parse(R"({"edits":[{"note_id":"note-a","pitch":[[0,61],[0.1]]}]})");
            put(invalid,"expected_revision",juce::int64(project.revisionNumber()));put(invalid,"document_id",mcp->document);
            check("incomplete_curve_pair_refused",validate("native_curve_preview",invalid).contains("pitch"));
        }
        fixture.tracks[0].clips.clear();project.resetDocument(fixture);selectedTrackId="a";pianoRoll.clearNoteSelection();
        const auto base=project.savePoint();auto engineArgs=obj();put(engineArgs,"document_id",mcp->document);
        put(engineArgs,"track_id","a");put(engineArgs,"expected_revision",juce::int64(project.revisionNumber()));
        for (const auto* key : {"psola","speech"}) {
            put(engineArgs,"pitch_algorithm",key);
            check("new_native_engine_preview_only",call("native_engine_preview",engineArgs)
                && mcp->tuning.engine==parsePitchAlgorithm(key) && project.savePoint()==base);
        }
        for(const auto* blocked:{"llsm2","utau","unknown","mld3"}){
            put(engineArgs,"pitch_algorithm",blocked);check("invalid_or_unchanged_engine_rejected",!call("native_engine_preview",engineArgs));
        }
        put(engineArgs,"pitch_algorithm","mld5");put(engineArgs,"track_id","b");selectedTrackId="b";
        check("engine_rejects_ds",!call("native_engine_preview",engineArgs));
        put(engineArgs,"track_id","a");selectedTrackId="a";
        check("engine_preview_no_mutation",call("native_engine_preview",engineArgs)&&mcp->tuning.engine==PitchAlgorithm::mld5&&project.savePoint()==base);
        auto accept=obj();put(accept,"document_id",mcp->document);put(accept,"preview_id",mcp->tuning.token);put(accept,"expected_revision",juce::int64(project.revisionNumber()));
        check("engine_requires_approval",!call("native_tuning_commit",accept)&&project.savePoint()==base);
        put(accept,"confirmed",true);selectedTrackId="b";check("engine_rejects_focus_change",!call("native_tuning_commit",accept)&&project.savePoint()==base);
        selectedTrackId="a";check("engine_commit_and_undo",call("native_tuning_commit",accept)&&project.snapshot().tracks.front().pitchAlgorithm==PitchAlgorithm::mld5
            &&project.snapshot().tracks.front().mld5RenderPolicyInitialized&&mcp->tuning.token.isEmpty()&&project.undo()&&project.savePoint()==base);
        selectedTrackId.clear();
        project.resetDocument(ProjectData{});
    }
    auto ready=job("render:render_prepare");pollLiveMcp();check("matching_generation_completes",ready->state=="completed");
    auto superseded=job("transport_play");audio.syncProject(ProjectData{});pollLiveMcp();
    check("newer_preparation_blocks_play",superseded->state=="failed"&&juce::JSON::toString(superseded->result).contains("PREPARATION_CHANGED"));
    auto replaced=job("transport_play");project.resetDocument(ProjectData{});pollLiveMcp();
    check("same_content_new_document_blocked",replaced->state=="failed"&&juce::JSON::toString(replaced->result).contains("DOCUMENT_CHANGED"));
    auto scope=job("transport_play");scope->selection={"stale"};pollLiveMcp();check("stale_selection_blocked",scope->state=="failed"&&juce::JSON::toString(scope->result).contains("SELECTION_CHANGED"));
    auto pending=job("transport_play");auto args=obj();put(args,"job_id",pending->id);
    check("cancel_precedes_poll",call("editor_cancel_job",args)&&pending->cancel->load()&&pending->state=="cancelled"&&!audio.isPlaying());
    auto prediction=job("ds_generate_pitch");mcp->dsJob=prediction;put(args,"job_id",prediction->id);
    check("ds_cancel_is_immediately_terminal",call("editor_cancel_job",args)&&prediction->state=="cancelled"&&prediction->cancel->load());
    finishMcpDiffSinger(true);
    check("late_prediction_cannot_overwrite_cancel",prediction->state=="cancelled"&&bool(prediction->result["isError"])&&!mcp->dsJob);
    check("selection_order_is_not_a_scope_change",sameNoteScope({"a","b"},{"b","a"})&&!sameNoteScope({"a","b"},{"a","c"}));
    auto stopped=job("transport_play");playWhenRenderReady=true;pendingEditingMixTrack="mock";
    check("stop_disarms_all_pending_playback",call("transport_stop",obj())&&stopped->state=="cancelled"&&!playWhenRenderReady&&pendingEditingMixTrack.isEmpty());
    auto gui=job("transport_play");stopButton.onClick();check("gui_stop_cancels_live_request",gui->state=="cancelled"&&!audio.isPlaying());
    auto render=job("render:render_prepare");auto stale=job("transport_play");cancelPendingMcpPlayback();
    check("stop_does_not_cancel_prepare",render->state=="running"&&!render->cancel->load()&&stale->state=="cancelled");
    pollLiveMcp();check("cancelled_play_does_not_restart",!audio.isPlaying()&&render->state=="completed");
    auto blocked=job("transport_play");pendingEditingMixTrack="mock";pollLiveMcp();pendingEditingMixTrack.clear();
    check("local_mix_supersedes_play",blocked->state=="failed"&&juce::JSON::toString(blocked->result).contains("TRANSPORT_CHANGED"));
    return passed;
}

bool MainComponent::diagnosticDsScope()
{
    stopTimer();pianoRoll.setReadsVoicebankInBackground(false);
    if(!mcp)mcp=std::make_shared<McpState>();
    ProjectData data;TrackData track;track.id="ds";track.trackType=TrackType::diffSinger;
    track.pitchAlgorithm=PitchAlgorithm::utau;track.compose=true;track.utauMode=UtauMode::mou;
    ClipData c;c.id="live";c.durationSeconds=2;NoteData n;n.id="main";n.label="a";n.durationSeconds=.5;
    n.utauFlagCurves={{"DS:REF:ENE",{{0,-30}}},{"DS:ENE",{{0,2}}}};c.notes={n};
    n.id="uv";n.nativeUnpitched=true;n.startSeconds=.5;c.notes.push_back(n);
    n.id="other";n.nativeUnpitched=false;n.startSeconds=1;c.notes.push_back(n);track.clips={c};
    c.id="muted";c.muted=true;n.id="hidden";c.notes={n};track.clips.push_back(c);data.tracks={track};
    track.id="second";track.clips.resize(1);track.clips[0].id="elsewhere";n.id="foreign";track.clips[0].notes={n};data.tracks.push_back(track);
    project.resetDocument(data);selectedTrackId="ds";selectedClipId="live";pianoRoll.setFocusedTrack("ds");pianoRoll.setFocusedClip("live");pianoRoll.diagnosticRefresh();
    const auto disconnect=juce::ScopedValueSetter<decltype(pianoRoll.onNoteSelected)>(pianoRoll.onNoteSelected,{});
    bool passed=true;const auto check=[&](const char* key,bool result){passed&=result;std::cout<<key<<'='<<result<<std::endl;};
    const auto rejected=[&](const char* tool,juce::var args){
        auto request=obj(),params=obj();put(request,"id",1);put(request,"method","tools/call");put(params,"name",tool);
        if(!args.hasProperty("expected_revision"))put(args,"expected_revision",juce::int64(project.revisionNumber()));
        put(params,"arguments",args);put(request,"params",params);bool respond=false;
        const auto reply=handleLiveMcp(request,respond);return respond&&bool(reply["result"]["isError"])&&!diffSingerBusy&&!mcp->dsJob;
    };
    const auto revision=project.revisionNumber();pianoRoll.setSelectedNoteIds({});
    check("empty_selection_rejects_pitch",rejected("ds_generate_pitch",obj()));
    check("empty_selection_rejects_parameters",rejected("ds_generate_parameters",obj()));
    check("whole_track_requires_explicit_intent",validateDsScope(true).isEmpty()&&validateDsScope(false).isNotEmpty());
    for(auto id:{"uv","hidden","foreign","deleted"}){
        pianoRoll.setSelectedNoteIds({"main",id});check(id,rejected("ds_generate_parameters",obj())&&rejected("ds_generate_pitch",obj()));
    }
    pianoRoll.setSelectedNoteIds({"main"});check("local_valid",validateDsScope(false).isEmpty());
    check("explicit_stale_note_rejected",validateDsScope(false,"deleted").isNotEmpty());
    auto wrong=obj();put(wrong,"track_id","second");put(wrong,"note_ids",juce::Array<juce::var>{"main"});
    check("wrong_owner_does_not_refocus",rejected("editor_select",wrong)&&selectedTrackId=="ds");
    auto mixed=obj();put(mixed,"note_ids",juce::Array<juce::var>{"main","foreign"});
    check("mixed_tracks_rejected",rejected("editor_select",mixed)&&pianoRoll.selectedNoteIds()==std::vector<juce::String>{"main"});
    auto stale=obj();put(stale,"expected_revision",juce::int64(revision+1));put(stale,"whole_track",true);
    check("stale_whole_track_rejected",rejected("ds_generate_pitch",stale));
    juce::StringArray ids;const auto context=diffSingerRequest(data,data.tracks.front(),ids,true);
    check("request_only_eligible_context",ids==juce::StringArray{"main","other"}&&context.notes.size()==2);
    check("guards_do_not_change_score",project.revisionNumber()==revision&&!project.canUndo());
    pianoRoll.setSelectedNoteIds({});selectFlagEditMode(13);
    check("empty_local_clear_is_noop",project.revisionNumber()==revision&&!project.canUndo());
    pianoRoll.setSelectedNoteIds({"main","hidden"});selectFlagEditMode(13);
    check("partial_selection_cannot_clear",project.revisionNumber()==revision);
    pianoRoll.setSelectedNoteIds({"main"});selectFlagEditMode(13);
    const auto local=project.snapshot();const auto& notes=local.tracks.front().clips.front().notes;
    check("local_clear_keeps_other_note_and_offset",flagCurvePointsFor(notes.front(),"DS:REF:ENE").empty()
        &&!flagCurvePointsFor(notes.front(),"DS:ENE").empty()&&!flagCurvePointsFor(notes.back(),"DS:REF:ENE").empty());
    check("local_clear_one_undo",project.undo()&&!project.canUndo());
    pianoRoll.setSelectedNoteIds({});selectFlagEditMode(15);
    const auto all=project.snapshot();const auto& lane=all.tracks.front();
    check("explicit_clear_respects_request_scope",flagCurvePointsFor(lane.clips[0].notes[0],"DS:REF:ENE").empty()
        &&flagCurvePointsFor(lane.clips[0].notes[2],"DS:REF:ENE").empty()&&!flagCurvePointsFor(lane.clips[0].notes[1],"DS:REF:ENE").empty()
        &&!flagCurvePointsFor(lane.clips[1].notes[0],"DS:REF:ENE").empty()&&!flagCurvePointsFor(all.tracks[1].clips[0].notes[0],"DS:REF:ENE").empty());
    return passed;
}

void MainComponent::startLiveMcp()
{
    if(mcp)return;
    mcp=std::make_shared<McpState>();
    mcp->server=std::make_unique<Server>(project,&audio);
    mcp->bridge=std::make_unique<backend::LiveMcpBridge>(
        [this](const auto& request,bool& respond){return handleLiveMcp(request,respond);},
        [this]{return liveMcpStatus();});
}
void MainComponent::stopLiveMcp()
{
    if(!mcp)return;
    mcp->alive=false;
    for(auto& j:mcp->jobs) j->cancel->store(true);
    mcp->bridge.reset();mcp.reset();
}
juce::var MainComponent::liveMcpStatus() const
{
    const auto data=project.snapshot();
    auto v=obj();put(v,"mode","live");put(v,"project_name",data.name);
    put(v,"project_path",currentProjectFile.getFullPathName());
    put(v,"revision",(juce::int64)project.revisionNumber());put(v,"unsaved",hasUnsavedProject());
    put(v,"session_id",mcp&&mcp->bridge?mcp->bridge->sessionId():juce::String());
    put(v,"document_id",mcp?mcp->document:juce::String());
    put(v,"selected_track_id",selectedTrackId);put(v,"selected_clip_id",selectedClipId);
    juce::Array<juce::var> clips, lanes;
    for(const auto& id:timeline.selectedClipIds()) clips.add(id);
    for(const auto& id:timeline.selectedTrackIds()) lanes.add(id);
    put(v,"selected_clip_ids",clips);put(v,"selected_track_ids",lanes);
    juce::Array<juce::var> selected;for(const auto& id:pianoRoll.selectedNoteIds()) selected.add(id);put(v,"selected_note_ids",selected);
    int selectedNotes=0,selectedRegions=0;const auto chosen=pianoRoll.selectedNoteIds();
    for(const auto& track:data.tracks)for(const auto& clip:track.clips){int count=0;for(const auto& note:clip.notes)if(std::find(chosen.begin(),chosen.end(),note.id)!=chosen.end())++count;selectedNotes+=count;if(count)++selectedRegions;}
    put(v,"selected_note_count",selectedNotes);put(v,"selected_region_count",selectedRegions);
    put(v,"playing",audio.isPlaying());put(v,"position_seconds",audio.position());
    put(v,"preparation_generation",juce::int64(audio.requestedPreparationGeneration()));
    const auto renderProgress=audio.renderProgress();put(v,"rendering",renderProgress.has_value());
    put(v,"render_progress",renderProgress.value_or(1.0));put(v,"backend",audio.activeRenderBackends());
    put(v,"render_warning",audio.activeRenderWarnings());put(v,"ds_busy",diffSingerBusy);
    put(v,"ds_inference",backend::DiffSingerRenderer::inferenceOptions());
    put(v,"can_undo",project.canUndo());put(v,"can_redo",project.canRedo());return v;
}
juce::var MainComponent::liveMcpNotes(const juce::var& args, bool selectionOnly) const
{
    const auto scope = selectionOnly ? juce::String("selection") : args.getProperty("scope","selection").toString();
    const auto requested=ids(args["note_ids"]);const std::set<juce::String> exact(requested.begin(),requested.end());
    const auto data = project.snapshot();
    const auto selected = pianoRoll.selectedNoteIds();
    struct Row { const TrackData* track; const ClipData* clip; const NoteData* note; double start; };
    std::vector<Row> rows;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
            {
                if (scope=="selection" && std::find(selected.begin(),selected.end(),note.id)==selected.end()) continue;
                if(args.hasProperty("note_ids")&&!exact.contains(note.id))continue;
                if (args.hasProperty("track_id") && str(args,"track_id")!=track.id) continue;
                const auto start = clip.startSeconds + note.startSeconds;
                if (args.hasProperty("from_seconds") && start+note.durationSeconds<=(double)args["from_seconds"]) continue;
                if (args.hasProperty("to_seconds") && start>=(double)args["to_seconds"]) continue;
                rows.push_back({&track,&clip,&note,start});
            }
    // Equal-time notes retain track/clip/note order, independent of selection click order.
    std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.start<b.start;});
    auto result=liveMcpStatus();
    const auto total=static_cast<int>(rows.size());
    const int offset=std::clamp((int)args["offset"],0,total);
    const int limit=juce::jlimit(1,256,(int)args.getProperty("limit",64));
    const bool curves=(bool)args.getProperty("include_curves",false);
    juce::Array<juce::var> out, tracks;
    juce::StringArray seenTracks;
    double end=rows.empty()?0.0:rows.front().start;
    for (const auto& row : rows)
    {
        end=std::max(end,row.start+row.note->durationSeconds);
        if (!seenTracks.contains(row.track->id))
        {
            seenTracks.add(row.track->id);auto t=obj();
            put(t,"id",row.track->id);put(t,"name",row.track->name);tracks.add(t);
        }
    }
    juce::String summary;
    for (int i=offset;i<std::min(total,offset+limit);++i)
    {
        const auto& row=rows[(size_t)i];const auto& note=*row.note;
        // Only serialize rows on this page. Unselected curves never enter the response.
        auto n=selectionOnly&&!curves?obj():Server::noteJson(note,curves);
        put(n,"id",note.id);put(n,"label",note.label);put(n,"lyric",note.label);
        if(note.materialAudioId.isNotEmpty()&&note.materialRegionId.isNotEmpty())
        {
            put(n,"material_audio_id",note.materialAudioId);put(n,"material_region_id",note.materialRegionId);
            put(n,"material_alias",note.materialBoundAlias);
        }
        put(n,"midi",note.midiNote);
        put(n,"native_tuning_note",trackShowsAllNativeRegions(*row.track)
            &&row.track->pitchAlgorithm!=PitchAlgorithm::utau&&note.pronunciationKind==PronunciationKind::normal&&!note.nativeUnpitched);
        put(n,"reference_only",row.track->referenceOnly||row.track->scoreReferenceOnly);
        put(n,"score_reference_only",row.track->scoreReferenceOnly);put(n,"reference_track_id",row.track->referenceTrackId);
        put(n,"transition",note.pronunciationKind==PronunciationKind::transition);put(n,"manual_pitch",note.pitchUserAuthored);
        put(n,"source_pitch_measured",note.sourcePitchMeasured);
        if(note.sourcePitchMeasured&&note.sourceMidiCenter>=0)put(n,"score_minus_source_semitones",note.midiNote-note.sourceMidiCenter);
        put(n,"gain",note.gain);put(n,"tension",note.tension);put(n,"breath",note.breath);
        put(n,"formant_semitones",note.formantSemitones);put(n,"modulation",note.modulation);
        put(n,"drift",note.drift);put(n,"body_residual_scale",note.bodyResidualScale);
        const auto pitch=juce::MidiMessage::getMidiNoteName(note.midiNote,true,true,4);
        put(n,"pitch_name",pitch);
        put(n,"start_seconds",note.startSeconds);put(n,"duration_seconds",note.durationSeconds);
        put(n,"track_id",row.track->id);put(n,"track_name",row.track->name);
        put(n,"clip_id",row.clip->id);put(n,"project_start_seconds",row.start);
        put(n,"project_end_seconds",row.start+note.durationSeconds);
        put(n,"diffsinger",trackIsDiffSinger(*row.track));
        put(n,"tail_fade",note.utauTailFadeMode==1?"linear":note.utauTailFadeMode==2?"smooth":"off");
        put(n,"tail_fade_start_percent",note.utauTailFade.startFraction*100.0);
        put(n,"tail_fade_end_percent",note.utauTailFade.endFraction*100.0);
        put(n,"tail_fade_start_gain_percent",note.utauTailFade.startGain*100.0);
        put(n,"tail_fade_end_gain_percent",note.utauTailFade.endGain*100.0);
        put(n,"tail_fade_curve_power",note.utauTailFade.curvePower*1.0);
        put(n,"tail_fade_custom_curve",note.utauTailFade.customCurve);
        put(n,"head_envelope",note.utauTailFade.head.mode==0?"off":note.utauTailFade.head.mode==1?"linear":"curve");
        put(n,"head_envelope_custom_curve",note.utauTailFade.head.customCurve);
        put(n,"head_envelope_start_percent",note.utauTailFade.head.startFraction*100.0);
        put(n,"head_envelope_end_percent",note.utauTailFade.head.endFraction*100.0);
        put(n,"head_envelope_start_gain_percent",note.utauTailFade.head.startGain*100.0);
        put(n,"head_envelope_end_gain_percent",note.utauTailFade.head.endGain*100.0);
        put(n,"head_envelope_curve_power",note.utauTailFade.head.curvePower*1.0);
        put(n,"head_envelope_control1_time_percent",note.utauTailFade.head.control1Time*100.0);
        put(n,"head_envelope_control1_progress_percent",note.utauTailFade.head.control1Progress*100.0);
        put(n,"head_envelope_control2_time_percent",note.utauTailFade.head.control2Time*100.0);
        put(n,"head_envelope_control2_progress_percent",note.utauTailFade.head.control2Progress*100.0);
        put(n,"tail_fade_control1_time_percent",note.utauTailFade.control1Time*100.0);
        put(n,"tail_fade_control1_progress_percent",note.utauTailFade.control1Progress*100.0);
        put(n,"tail_fade_control2_time_percent",note.utauTailFade.control2Time*100.0);
        put(n,"tail_fade_control2_progress_percent",note.utauTailFade.control2Progress*100.0);
        put(n,"diffsinger_pronunciation",note.diffSingerPronunciation);
        out.add(n);
        if(summary.isNotEmpty())summary+="\n";
        summary+=juce::String(i+1)+". "+note.label+" | "+pitch+" (MIDI "+juce::String(note.midiNote)+") | "
            +juce::String(row.start,3)+" - "+juce::String(row.start+note.durationSeconds,3)+" s | "+row.track->name;
    }
    put(result,"scope",scope);put(result,"notes",out);put(result,"total",total);
    put(result,"selection_empty",selected.empty());put(result,"returned_count",out.size());
    put(result,"offset",offset);put(result,"next_offset",offset+out.size()<total?juce::var(offset+out.size()):juce::var());
    put(result,"tracks",tracks);put(result,"include_curves",curves);
    put(result,"time_basis","project_start/end_seconds are absolute; start_seconds and curve times are clip-local and note-local respectively. Pitch names use C4 = MIDI 60.");
    juce::var range;
    if(!rows.empty()) { range=obj();put(range,"start_seconds",rows.front().start);put(range,"end_seconds",end); }
    put(result,"range",range);
    put(result,"summary",summary.isEmpty()?juce::String("No notes on this page / 当前页没有音符"):summary);
    put(result,"message",scope=="selection"&&selected.empty()
        ?juce::String::fromUTF8("当前没有选中音符。请先在钢琴卷帘中点选或框选；不会自动读取整个工程。")
        :juce::String::fromUTF8("仅读取当前范围，未改变选区或工程。"));
    return result;
}

void MainComponent::checkLiveDsJobs()
{
    if(!mcp)return;
    for(const auto& j:mcp->jobs){
        if(j->state!="running"||!in(j->kind,"ds_generate_pitch ds_generate_parameters ds_query_phonemes ds_capabilities"))continue;
        juce::String issue;
        if(j->cancel->load())issue="Cancelled";
        else if(j->documentSerial!=project.documentIdentity())issue="DOCUMENT_CHANGED: discarded DS request";
        else if(j->revision!=project.revisionNumber())issue="STALE_REVISION: discarded DS request";
        else if(j->track!=selectedTrackId||(j->kind!="ds_capabilities"&&!bool(j->args.getProperty("whole_track",false))
                &&!sameNoteScope(j->selection,pianoRoll.selectedNoteIds())))issue="SELECTION_CHANGED: discarded DS request";
        else if((juce::Time::getMillisecondCounterHiRes()-j->began)*.001>=j->timeout)issue="TIMEOUT: DS request expired";
        if(issue.isEmpty())continue;
        j->cancel->store(true);j->state=issue=="Cancelled"?"cancelled":"failed";j->result=fail(issue);
    }
}

void MainComponent::finishMcpDiffSinger(bool success,const juce::String& message)
{
    if(!mcp||!mcp->dsJob)return;
    auto j=std::exchange(mcp->dsJob,{});
    if(j->state!="running")return; // preserve the original timeout or stale-scope failure
    if(j->cancel->load()){j->state="cancelled";j->result=fail("Cancelled");return;}
    j->state=success?"completed":"failed";j->result=success?ok(liveMcpStatus()):fail(message);
}
bool MainComponent::reportMcpDiffSingerError(const juce::String& message)
{
    if(!mcp||!mcp->dsJob)return false;
    finishMcpDiffSinger(false,message);return true;
}

void MainComponent::cancelPendingMcpPlayback()
{
    if(!mcp)return;
    for(auto& j:mcp->jobs)if(j->kind=="transport_play"&&j->state=="running"){
        j->cancel->store(true);j->state="cancelled";j->result=fail("Playback cancelled");
    }
}

void MainComponent::liveMcpDocumentChanged()
{
    cancelPendingMcpPlayback();
    checkLiveDsJobs();
    diffSingerCancel->store(true);
    diffSingerCapabilityCancel->store(true);
    diffSingerCapabilityCancel=std::make_shared<std::atomic<bool>>(false);
    diffSingerCapabilityPending.clear();diffSingerCapabilities.clear();diffSingerParameterLanePendingBank.clear();
    // The old graph remains visible until dev's asynchronous publication.
    // Do not import its predictions into a newly opened score with reused IDs.
    audio.expectWaveformDocument(project.documentIdentity());rememberedParameterWaveforms.reset();
    pianoRoll.setUtauNoteWaveforms({});
    resetAiConversation();
    // Single-note tools belong to this document; bank tools edit external files.
    noteOtoWindows.clear();
    if(mcp)mcp->document=juce::Uuid().toString();
}
void MainComponent::showDiffSingerError(const juce::String& message)
{
    if(!reportMcpDiffSingerError(message))showError(message);
}

bool MainComponent::mcpExportInProgress() const
{
    return mcp&&std::any_of(mcp->jobs.begin(),mcp->jobs.end(),[](const auto& j){return j->state=="running"&&j->kind=="render:export_wav";});
}
void MainComponent::pollLiveMcp()
{
    if(!mcp)return;
    checkLiveDsJobs();
    for(auto& j:mcp->jobs)
    {
        if(j->state!="running"||!(j->kind.startsWith("render:")||j->kind=="transport_play"))continue;
        if(j->kind=="render:export_wav"&&exportMcpCompletion)
        {
            if(!exportWriting&&j->result.isVoid())
            {
                if(j->documentSerial!=project.documentIdentity())j->result=fail("DOCUMENT_CHANGED: export discarded");
                else if(project.revisionNumber()!=j->revision&&renderEditFingerprint(project.snapshot())!=j->renderFingerprint)
                    j->result=fail("STALE_REVISION: document changed before rendering completed");
                else if(!sameNoteScope(j->selection,pianoRoll.selectedNoteIds())||j->track!=selectedTrackId)
                    j->result=fail("SELECTION_CHANGED: playback/render scope changed; request again");
                else if((juce::Time::getMillisecondCounterHiRes()-j->began)*.001>j->timeout)j->result=fail("Render timed out");
            }
            if(j->cancel->load()||!j->result.isVoid())exportCancelRequested=true;
            continue; // startExport owns preparation, writing, and the final result
        }
        if(j->cancel->load()){j->state="cancelled";continue;}
        if(j->documentSerial!=project.documentIdentity()){
            j->state="failed";j->result=fail("DOCUMENT_CHANGED: playback/render discarded");continue;
        }
        if(!j->preparation||audio.requestedPreparationGeneration()!=j->preparation){
            j->state="failed";j->result=fail("PREPARATION_CHANGED: newer audio requested");continue;
        }
        if(audio.cancelledPreparationGeneration()==j->preparation){
            j->state="cancelled";j->result=fail("Audio preparation cancelled");continue;
        }
        if(project.revisionNumber()!=j->revision){
            // A live fader edit does not change the prepared PCM. Never grant
            // this exception to a file export or to a mixed music/mixer edit.
            const bool mixerOnly=j->kind=="transport_play"&&project.onlyTrackMixSince(j->documentSerial,j->revision);
            if(!mixerOnly&&renderEditFingerprint(project.snapshot(),j->kind=="transport_play")!=j->renderFingerprint){
                j->state="failed";j->result=fail("STALE_REVISION: document changed before rendering completed");continue;
            }
            if(mixerOnly){audio.updateTrackMix(project.trackListSnapshot(),j->documentSerial);j->revision=project.revisionNumber();}
        }
        if((juce::Time::getMillisecondCounterHiRes()-j->began)*.001>j->timeout){j->state="failed";j->result=fail("Render timed out");continue;}
        if(!sameNoteScope(j->selection,pianoRoll.selectedNoteIds())||j->track!=selectedTrackId){j->state="failed";j->result=fail("SELECTION_CHANGED: playback/render scope changed; request again");continue;}
        if(audio.completedPreparationGeneration()!=j->preparation||audio.renderProgress())continue;
        if(audio.activeRenderWarnings().isNotEmpty()){j->state="failed";j->result=fail(audio.activeRenderWarnings());continue;}
        if(j->kind=="transport_play")
        {
            if(audio.isPlaying()||playWhenRenderReady||pendingEditingMixTrack.isNotEmpty()||sourceEditActive||spliceView){
                j->state="failed";j->result=fail("TRANSPORT_CHANGED: playback request superseded");continue;
            }
            juce::String deviceError;
            if(!audio.ensureOutputDevice(deviceError)){j->state="failed";j->result=fail(deviceError);continue;}
            armSelectionPlayback(j->args.hasProperty("position_seconds")?std::optional<double>{(double)j->args["position_seconds"]}:std::nullopt);
            if(j->args.hasProperty("play_until_seconds"))audio.setPlayUntil((double)j->args["play_until_seconds"]);
            startPreparedPlayback();j->result=ok(liveMcpStatus());
        }
        else j->result=ok(liveMcpStatus());
        j->state=(bool)j->result["isError"]?"failed":"completed";
    }
}

juce::var MainComponent::handleLiveMcp(const juce::var& request,bool& respond)
{
    respond=request.hasProperty("id");
    const auto method=str(request,"method");
    auto reply=obj();put(reply,"jsonrpc","2.0");put(reply,"id",request["id"]);
    const bool backgroundOnly=bool(request.getProperty("background",false));
    if(method=="tools/list") {auto v=obj();put(v,"tools",toolsForWindow(backgroundOnly));put(reply,"result",v);return reply;}
    if(method!="tools/call")
    {
        if(method=="resources/read" && str(request["params"],"uri")=="hachishifter://editor/selection")
        {
            auto content=obj(), result=obj();
            put(content,"uri","hachishifter://editor/selection");put(content,"mimeType","application/json");
            put(content,"text",juce::JSON::toString(liveMcpNotes(obj(),true),true));
            put(result,"contents",juce::Array<juce::var>{content});put(reply,"result",result);return reply;
        }
        auto response=mcp->server->processRequest(request,respond);
        if(method=="resources/list")
        {
            auto resource=obj();put(resource,"uri","hachishifter://editor/selection");
            put(resource,"name",juce::String::fromUTF8("当前选中音符 / Current selected notes"));
            put(resource,"description","Live GUI selection only; first 64 notes. Use editor_selection with next_offset for remaining pages. Empty selection never expands to the project.");
            put(resource,"mimeType","application/json");
            response["result"]["resources"].getArray()->insert(0,resource);
        }
        if(method=="initialize")response["result"].getDynamicObject()->setProperty("instructions",
            "Connected to a live HachiShifter window. Read editor_status before editing and pass expected_revision. "
            "Use editor_selection FIRST to read what the user currently selected, with lyrics, note names and absolute times. "
            "No selection means no notes; never fall back to the whole project. Read every page using next_offset. "
            "Only use project_snapshot or editor_query scope=project when the user asks for the whole project. "
            "editor_query also defaults to the real GUI selection. Long commands return job_id; poll editor_job_status until completed/failed/cancelled, and check result.isError. "
            "For audio annotation request material_listen, inspect the returned WAV with audio input, review short ranges with context, then material_annotation_preview. Never infer words from energy alone or publish without approval. "
            "Read native_workflow_status for paired tracks. Never edit a score reference; use native_materialize_reference. "
            "For natural-language singing requests, inspect selected notes with native_tuning_inspect. Interpret scope, exclusions and protected controls; ask if ambiguous. Use native_expression_preview with small relative changes, e.g. softer tone: tension -0.10, breath +0.04; omit gain if loudness must stay. Use targets to exclude untouched words. Use native_curve_preview for local pitch strokes or within-note fades. Audition via native_tuning_audition, present both WAVs and skipped notes. Never treat proposal text as approval. "
            "Only commit an approved preview_id using native_tuning_commit. Use native_material_picker for a single note, then native_material_candidates and native_material_action. "
            "Use editor_batch for one atomic Undo. project_new/open require discard_unsaved=true if dirty. "
            "DS actual, offset and prediction-reference curves are distinct; preserve original references.");
        return response;
    }
    const auto params=request["params"],args=params.getProperty("arguments",obj());
    const auto name=str(params,"name");
    auto perform=[&]() -> juce::var {
        const auto trace=[&](const char* stage){if(juce::SystemStats::getEnvironmentVariable("HACHI_MCP_TRACE",{})=="1")std::cerr<<"mcp stage "<<name<<" "<<stage<<std::endl;};
        trace("validate");
        if(const auto e=validate(name,args);e.isNotEmpty())return fail(e);
        if(in(name,"ds_generate_pitch ds_generate_parameters ds_query_phonemes ds_capabilities")){
            const double timeout=args.getProperty("timeout_seconds",300.);
            if(!std::isfinite(timeout)||timeout<1.||timeout>3600.)return fail("timeout_seconds must be between 1 and 3600");
        }
        trace("validated");
        if(args.hasProperty("session_id")&&(!mcp->bridge||str(args,"session_id")!=mcp->bridge->sessionId()))return fail("SESSION_CHANGED: reconnect to the intended window");
        if(args.hasProperty("document_id")&&str(args,"document_id")!=mcp->document)return fail("STALE_DOCUMENT: query the current project again");
        if(args.hasProperty("expected_revision")&&(juce::int64)args["expected_revision"]!=(juce::int64)project.revisionNumber())return fail("STALE_REVISION: query the editor again; nothing changed");
        if(backgroundOnly&&name=="editor_review_material")return fail("FOREGROUND_REQUIRED: use native_material_picker for background search");
        const auto* modal=juce::Component::getCurrentlyModalComponent();
        if(!readOnly(name)&&!in(name,"editor_cancel_job transport_stop")&&modal!=nullptr)
            return fail("EDITOR_MODAL: finish or close the active dialog first");
        if(materialInputSession&&!readOnly(name)&&!in(name,"native_material_action editor_cancel_job transport_stop"))
            return fail("EDITOR_BUSY: close the material picker before editing");
        if(args.hasProperty("track_id")||args.hasProperty("clip_id")||args.hasProperty("note_id")||args.hasProperty("note_ids"))
            if(const auto e=targetsValid(project.snapshot(),args);e.isNotEmpty())return fail(e);
        if(name=="editor_status"||name=="transport_status"||name=="render_status")return ok(liveMcpStatus());
        if(name=="native_workflow_status")
        {
            const auto snapshot=project.snapshot();auto state=liveMcpStatus();juce::Array<juce::var> lanes;
            for(const auto& t:snapshot.tracks)
            {
                auto lane=obj();put(lane,"track_id",t.id);put(lane,"name",t.name);put(lane,"reference_track_id",t.referenceTrackId);
                put(lane,"role",t.scoreReferenceOnly?"score_reference":t.accompaniment?"accompaniment":t.referenceOnly?"audio_reference":trackShowsAllNativeRegions(t)?"native_tuning":"other");
                put(lane,"compose",t.compose);put(lane,"muted",t.muted);put(lane,"solo",t.solo);
                juce::Array<juce::var> paired;for(const auto& other:snapshot.tracks)if(other.referenceTrackId==t.id&&trackShowsAllNativeRegions(other))paired.add(other.id);
                put(lane,"paired_tuning_tracks",paired);
                int total=0,bound=0,transitions=0,pending=0,unresolved=0;
                for(const auto& c:t.clips)
                {
                    const auto countOwner=[&](const auto& owner){pending+=owner.materialSourceAnalysisPending||owner.nativeSourcePitchPending;};
                    if(c.parts.empty())countOwner(c);else for(const auto& part:c.parts)countOwner(part);
                    for(const auto& n:c.notes){++total;bound+=n.materialAudioId.isNotEmpty()&&n.materialRegionId.isNotEmpty();
                        transitions+=n.pronunciationKind==PronunciationKind::transition;unresolved+=n.materialReferenceUnresolved;}
                }
                put(lane,"notes",total);put(lane,"bound_notes",bound);put(lane,"transition_notes",transitions);
                put(lane,"pending_owners",pending);put(lane,"unresolved_notes",unresolved);lanes.add(lane);
            }
            put(state,"tracks",lanes);return ok(state);
        }
        if(name=="native_materialize_reference")
        {
            if(str(args,"document_id")!=mcp->document)return fail("STALE_DOCUMENT");
            if(closingUI||sourceEditActive||exportBlocksProjectEdits()||importInProgress||materialInputSession
                ||projectRegistrationBusy()||communityDatasetImportBlocksProjectEdits()||diffSingerBusy)return fail("EDITOR_BUSY");
            auto requested=ids(args["note_ids"]);std::set<juce::String> wanted(requested.begin(),requested.end());
            if(requested.empty()||requested.size()>128||wanted.size()!=requested.size())return fail("Expected 1..128 unique reference notes");
            const auto serial=project.documentIdentity();auto data=project.snapshot();auto track=str(args,"track_id");
            const auto* ref=project.scoreReferenceFor(data,track);if(!ref||!ref->scoreReferenceOnly)return fail("Missing paired score reference");
            for(const auto& clip:ref->clips)for(const auto& n:clip.notes)wanted.erase(n.id);
            if(!wanted.empty())return fail("Every target must belong to the paired score reference");
            std::set<juce::String> existing;
            for(const auto& t:data.tracks)if(t.id==track)
            {
                if(t.referenceOnly||!trackShowsAllNativeRegions(t))return fail("Not a tuning track");
                for(const auto& c:t.clips)for(const auto& n:c.notes)existing.insert(n.id);
            }
            juce::String error;if(!ProjectModel::projectScoreReferenceTargets(data,track,requested,error))return fail(error);
            int created=0;juce::Array<juce::var> mapped;for(const auto& id:requested){created+=!existing.contains(id);mapped.add(id);}
            if(created&&!project.replaceIfCurrent(std::move(data),serial,juce::int64(args["expected_revision"])))return fail("STALE_REVISION");
            auto v=obj();put(v,"note_ids",mapped);put(v,"track_id",track);put(v,"created",created);put(v,"revision",juce::int64(project.revisionNumber()));return ok(v);
        }
        if(name=="editor_query" || name=="editor_selection")
        {
            const auto scope=args.getProperty("scope","selection").toString();
            if(scope!="selection"&&scope!="project")return fail("scope must be selection or project");
            if(args.hasProperty("from_seconds")&&args.hasProperty("to_seconds")&&(double)args["from_seconds"]>=(double)args["to_seconds"])
                return fail("from_seconds must be less than to_seconds");
            return ok(liveMcpNotes(args,name=="editor_selection"));
        }
        if(name=="hamood_alignment_preview")
        {
            const auto data=project.snapshot();const auto* clip=hamoodaudio::audioClip(data,str(args,"clip_id"));
            if(!clip)return fail("Choose an existing accompaniment clip");
            const double from=(double)args.getProperty("from_seconds",clip->startSeconds),to=(double)args.getProperty("to_seconds",clip->startSeconds+clip->durationSeconds);
            const int division=(int)args.getProperty("grid_divisions_per_quarter",2);
            if(to<=from||division<1||division>4)return fail("Invalid alignment range or grid division");
            const auto result=hamoodaudio::alignment(data,*clip,hamoodaudio::cached(hamoodaudio::cacheFolder(currentProjectFile),*clip),from,to,division);
            return (bool)result["ok"]?ok(result):fail(result["error"].toString());
        }
        if(name=="hamood_audio_context")
        {
            const auto data=project.snapshot();const auto* clip=hamoodaudio::audioClip(data,str(args,"clip_id"));
            if(!clip)return fail("Choose an existing accompaniment clip");
            double from=clip->startSeconds,to=from+clip->durationSeconds;
            if(!(bool)args.getProperty("whole_clip",false) && !(args.hasProperty("from_seconds")&&args.hasProperty("to_seconds")))
            {
                const auto selection=pianoRoll.selectedNoteIds();bool found=false;
                from=1.e100;to=-1.e100;
                for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
                    if(std::find(selection.begin(),selection.end(),n.id)!=selection.end())
                    {found=true;from=std::min(from,c.startSeconds+n.startSeconds);to=std::max(to,c.startSeconds+n.startSeconds+n.durationSeconds);}
                if(!found)return fail("Select notes, provide from_seconds/to_seconds, or explicitly use whole_clip=true");
            }
            if(args.hasProperty("from_seconds"))from=(double)args["from_seconds"];
            if(args.hasProperty("to_seconds"))to=(double)args["to_seconds"];
            const int offset=(int)args.getProperty("offset",0),limit=(int)args.getProperty("limit",64);
            if(to<=from||offset<0||limit<1||limit>256)return fail("Invalid context range or pagination");
            const auto result=hamoodaudio::context(data,*clip,hamoodaudio::cached(hamoodaudio::cacheFolder(currentProjectFile),*clip),from,to,offset,limit);
            return (bool)result["ok"]?ok(result):fail(result["error"].toString());
        }
        if(name=="hamood_get_context")return ok(hamoodstate::read(project.snapshot()));
        if(name=="hamood_set_context")
        {
            juce::String error;if(!project.setHamoodState(hamoodstate::encode(args["context"]),error))return fail(error);
            return ok(liveMcpStatus());
        }
        if(name=="hamood_preview"||name=="hamood_generate")
        {
            hamood::Options options;juce::String error;
            if(!hamood::parseOptions(hamoodstate::defaults(project.snapshot(),args),selectedTrackId,pianoRoll.selectedNoteIds(),options,error))return fail(error);
            auto data=project.snapshot();
            if(str(args,"audio_clip_id").isNotEmpty())
            {
                if(!hamoodaudio::attach(data,str(args,"audio_clip_id"),hamoodaudio::cacheFolder(currentProjectFile),options,error))return fail(error);
                auto evidence=hamoodstate::read(data);hamoodstate::importChords(data,evidence,options.chords,str(args,"audio_clip_id"));
                options.chords.clear();hamoodstate::attach(data,evidence,options);
            }
            if(str(args,"audio_clip_id").isEmpty())hamoodstate::attach(data,hamoodstate::read(data),options);
            const auto plan=hamood::analyse(data,options);
            if(plan.error.isNotEmpty())return fail(plan.error);
            auto result=plan.json();
            if(name=="hamood_generate")
            {
                if(diffSingerBusy)return fail("Wait for the running DS task before generating harmonies");
                const auto tracks=hamood::generate(data,options,plan);
                if(tracks.empty())return fail("No harmony tracks generated");
                data.hamoodState=hamoodstate::remember(data,options,plan);
                if(str(args,"audio_clip_id").isNotEmpty()){auto state=hamoodstate::read(data);hamoodstate::importChords(data,state,options.chords,str(args,"audio_clip_id"));data.hamoodState=hamoodstate::encode(state);}
                project.replace(std::move(data));juce::Array<juce::var> added;
                for(const auto& id:tracks)added.add(id);put(result,"created_track_ids",added);
            }
            put(result,"revision",(juce::int64)project.revisionNumber());return ok(result);
        }
        if(name=="native_tuning_inspect")
        {
            auto result=liveMcpNotes(args,true);const auto data=project.snapshot();
            const int count=std::clamp(int(args.getProperty("samples",9)),2,65);
            if(int(args.getProperty("limit",64))>64)return fail("Maximum page size: 64");
            for(auto& row:*result["notes"].getArray())
            {
                if(!bool(row["native_tuning_note"]))continue;
                for(const auto& t:data.tracks)if(t.id==str(row,"track_id"))for(const auto& c:t.clips)if(c.id==str(row,"clip_id"))
                    for(const auto& n:c.notes)if(n.id==str(row,"id"))
                    {
                        juce::Array<juce::var> flags,samples,groups;const auto points=ownPitchPoints(n);
                        if(n.pitchUserAuthored)flags.add("manual_pitch");
                        if(n.materialReferenceUnresolved)flags.add("unresolved_binding");
                        if(n.materialLocalOverride)flags.add("local_annotation");
                        if(!n.sourcePitchMeasured)flags.add("no_measured_pitch");
                        else if(n.sourceMidiCenter>=0&&std::abs(n.midiNote-n.sourceMidiCenter)>6.f)flags.add("large_score_source_interval");
                        if(n.materialAudioId.isEmpty()&&c.sourceFile==juce::File{})flags.add("needs_material");
                        int voiced=0;for(const auto& p:n.contour)voiced+=p.voiced;
                        if(n.sourcePitchMeasured&&!n.contour.empty()&&!voiced)flags.add("no_voiced_knots");
                        for(const auto& g:data.nativeVirtualGroups)if(g.enabled&&std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),n.id)!=g.orderedNoteIds.end())groups.add(g.id);
                        for(int i=0;i<count&&!points.empty();++i){const double local=n.durationSeconds*i/(count-1);samples.add(juce::Array<juce::var>{local,evaluatePitchCurve(points,local)});}
                        put(row,"review",flags);put(row,"own_pitch_midi",samples);put(row,"virtual_groups",groups);
                        put(row,"voiced_knots",voiced);put(row,"contour_knots",int(n.contour.size()));
                    }
            }
            juce::Array<juce::var> groups;
            const auto selection=pianoRoll.selectedNoteIds();const std::set<juce::String> selected(selection.begin(),selection.end());
            for(const auto& g:data.nativeVirtualGroups)if(g.enabled&&std::any_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return selected.contains(id);}))
            {
                auto entry=obj();put(entry,"group_id",g.id);put(entry,"members",int(g.orderedNoteIds.size()));
                juce::Array<juce::var> selectedIds;
                for(const auto& id:g.orderedNoteIds)if(selected.contains(id))selectedIds.add(id);
                put(entry,"selected_member_ids",selectedIds);
                put(entry,"fully_selected",std::all_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return selected.contains(id);}));
                put(entry,"stored_controls",!g.pitchCurve.empty()||!g.hopPitchCurves.empty());put(entry,"duration_seconds",g.pitchDurationSeconds);groups.add(entry);
            }
            put(result,"groups",groups);put(result,"pitch_basis","Note-local definition before shared pitch and render limiter, not audio F0");return ok(result);
        }
        if(in(name,"native_engine_preview native_expression_preview native_tuning_preview native_curve_preview native_glide_preview native_tuning_commit native_tuning_audition"))
        {
            if(pianoRoll.registrationViewActive())return fail("Finish registration before editing the project");
            if(str(args,"document_id")!=mcp->document)return fail("STALE_DOCUMENT: query the current project again");
            if(closingUI||sourceEditActive||exportBlocksProjectEdits()||importInProgress||materialInputSession
                ||projectRegistrationBusy()||communityDatasetImportBlocksProjectEdits()||diffSingerBusy)return fail("EDITOR_BUSY");
            auto selection=pianoRoll.selectedNoteIds();std::sort(selection.begin(),selection.end());
            auto& pending=mcp->tuning;juce::String error;
            const bool applying=name=="native_tuning_commit"||name=="native_tuning_audition";
            if(selection.empty()&&name!="native_engine_preview"&&!(applying&&pending.engine))return fail("EMPTY_SELECTION: select native notes first");
            auto response=obj();put(response,"document_id",mcp->document);
            if(name=="native_engine_preview"){
                pending={};const auto id=str(args,"track_id"),key=str(args,"pitch_algorithm");
                const auto engine=parsePitchAlgorithm(key);const auto data=project.readSnapshot();
                if(!engine||pitchAlgorithmName(*engine)!=key||id.isEmpty()||id!=selectedTrackId||spliceView)return fail("Choose the focused native tuning track");
                const auto matches=[&](const auto& t){return t.id==id;};
                if(std::count_if(data->tracks.begin(),data->tracks.end(),matches)!=1)return fail("Ambiguous track");
                const auto& track=*std::find_if(data->tracks.begin(),data->tracks.end(),matches);
                if(!trackShowsAllNativeRegions(track))return fail("Choose an editable native track");
                if(track.pitchAlgorithm==*engine)return fail("Unchanged engine");
                std::set<juce::String> remaining(selection.begin(),selection.end());
                for(const auto& c:track.clips)for(const auto& n:c.notes)remaining.erase(n.id);
                if(!remaining.empty())return fail("Selection includes notes outside the target track");
                pending.engine=engine;pending.engineTrack=id;pending.serial=project.documentIdentity();pending.document=mcp->document;
                pending.selection=selection;pending.revision=project.revisionNumber();pending.token=juce::Uuid().toString();
                auto row=obj();put(row,"scope","whole_track");put(row,"track_id",id);put(row,"track_name",track.name);
                put(row,"before",pitchAlgorithmName(track.pitchAlgorithm));put(row,"after",key);
                put(response,"changes",juce::Array<juce::var>{row});put(response,"preview_id",pending.token);
                put(response,"revision",juce::int64(pending.revision));put(response,"committed",false);return ok(response);
            }
            if(name=="native_glide_preview")
            {
                pending={};McpState::TuningPreview proposal;proposal.serial=project.documentIdentity();proposal.document=mcp->document;
                proposal.selection=selection;proposal.revision=project.revisionNumber();proposal.glideGroup=str(args,"group_id");
                proposal.replaceControls=bool(args["replace_controls"]);proposal.amplitude=double(args.getProperty("amplitude",1.));
                if(selection.size()>128||proposal.glideGroup.isEmpty())return fail("Select one group of up to 128 members");
                auto data=project.snapshot();const auto it=std::find_if(data.nativeVirtualGroups.begin(),data.nativeVirtualGroups.end(),[&](const auto& g){return g.id==proposal.glideGroup&&g.enabled;});
                if(it==data.nativeVirtualGroups.end())return fail("Unknown enabled group");
                auto members=it->orderedNoteIds;std::sort(members.begin(),members.end());if(members!=selection)return fail("Select exactly the whole group including VC");
                if(std::none_of(data.tracks.begin(),data.tracks.end(),[&](const auto& t){return t.id==it->trackId&&trackShowsAllNativeRegions(t);}))return fail("Not an editable native group");
                ProjectModel scratch;scratch.resetDocument(std::move(data));juce::String diagnostic;
                if(!scratch.generateNativeVirtualPitch(proposal.glideGroup,error,proposal.replaceControls,&diagnostic,proposal.amplitude))
                    return fail(error.isNotEmpty()?error:diagnostic.isNotEmpty()?diagnostic:juce::String("No effective glide change"));
                for(const auto& g:scratch.snapshot().nativeVirtualGroups)if(g.id==proposal.glideGroup)
                {put(response,"hop_curves",int(g.hopPitchCurves.size()));put(response,"group_controls",int(g.pitchCurve.size()));}
                proposal.token=juce::Uuid().toString();pending=std::move(proposal);put(response,"preview_id",pending.token);
                put(response,"revision",juce::int64(pending.revision));put(response,"diagnostic",diagnostic);put(response,"committed",false);return ok(response);
            }
            if(name=="native_tuning_commit"||name=="native_tuning_audition")
            {
                if(pending.token.isEmpty()||pending.token!=str(args,"preview_id")||pending.document!=mcp->document
                    ||selection!=pending.selection)return fail("STALE_PREVIEW: preview again for the current selection");
                if(project.documentIdentity()!=pending.serial)return fail("STALE_DOCUMENT");
                if(project.revisionNumber()!=pending.revision)return fail("STALE_PREVIEW: project changed");
                if(!pending.curves.empty()&&(selectedTrackId!=pending.curveTrack||spliceView))return fail("STALE_PREVIEW: curve track changed");
                if(pending.engine&&(spliceView||selectedTrackId!=pending.engineTrack))return fail("STALE_PREVIEW: focused track changed");
                if(name=="native_tuning_audition")
                {
                    const double pad=args.getProperty("context_seconds",.3);
                    if(!std::isfinite(pad)||pad<0||pad>3)return fail("context_seconds outside 0..3");
                    for(const auto& j:mcp->jobs)if(j->state=="running")return fail("EDITOR_BUSY: wait for the current job");
                    auto data=project.snapshot();juce::String lane;double first=1.e100,last=0.;
                    std::set<juce::String> ids;
                    if(pending.glideGroup.isNotEmpty()||pending.engine)ids.insert(selection.begin(),selection.end());
                    for(const auto& e:pending.edits)ids.insert(e.id);
                    for(const auto& e:pending.curves)ids.insert(e.noteId);
                    for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(pending.engine?(t.id==pending.engineTrack&&(selection.empty()||ids.contains(n.id))):ids.contains(n.id))
                    {
                        if((lane.isNotEmpty()&&lane!=t.id)||t.muted||c.muted||!trackShowsAllNativeRegions(t)
                            ||(!pending.engine&&t.pitchAlgorithm!=PitchAlgorithm::mld5&&t.pitchAlgorithm!=PitchAlgorithm::mld3&&t.pitchAlgorithm!=PitchAlgorithm::mld3Smooth&&t.pitchAlgorithm!=PitchAlgorithm::psola))
                            return fail(juce::String::fromUTF8("Audition requires one unmuted native FBFQ·羽 , FBFQ·角 or PSOLA track"));
                        lane=t.id;first=std::min(first,c.startSeconds+n.startSeconds);last=std::max(last,c.startSeconds+n.startSeconds+n.durationSeconds);
                    }
                    first=std::max(0.,first-pad);last+=pad;
                    if(lane.isEmpty()||last<=first||last-first>30.)return fail("Choose one phrase up to 30 seconds including context");
                    std::erase_if(data.tracks,[&](const auto& t){return t.id!=lane;});
                    data.tracks.front().referenceTrackId.clear();
                    std::erase_if(data.nativeVirtualGroups,[&](const auto& g){return g.trackId!=lane;});
                    std::set<juce::String> kept;for(const auto& c:data.tracks.front().clips)for(const auto& n:c.notes)kept.insert(n.id);
                    std::erase_if(data.nativeConnections,[&](const auto& c){return !kept.contains(c.leftNoteId)||!kept.contains(c.rightNoteId);});
                    const auto state=mcp;auto job=state->add(name,pending.revision,args);
                    const juce::Component::SafePointer<MainComponent> safe(this);
                    auto run=[data=std::move(data),plan=pending,job,first,last,lane]()mutable->juce::var{
                        const auto dir=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("HachiTuning-"+job->id);
                        if(dir.exists()||!dir.createDirectory().wasOk())return fail("Cannot create audition folder");
                        ProjectModel draft;draft.resetDocument(std::move(data));juce::String issue;
                        auto result=obj();put(result,"preview_id",plan.token);put(result,"from_seconds",first);put(result,"to_seconds",last);put(result,"track_id",lane);
                        const auto deadline=juce::Time::getMillisecondCounterHiRes()+180000.;
                        for(const auto* key:{"before","proposed"})
                        {
                            if(job->cancel->load())return fail("Cancelled");
                            if(juce::String(key)=="proposed")
                            {
                                if(plan.engine)draft.setTrackPitchAlgorithm(plan.engineTrack,*plan.engine);
                                const auto valid=plan.engine?draft.readSnapshot()->tracks.front().pitchAlgorithm==*plan.engine
                                    :plan.glideGroup.isNotEmpty()?draft.generateNativeVirtualPitch(plan.glideGroup,issue,plan.replaceControls,nullptr,plan.amplitude)
                                    :plan.curves.empty()?draft.applyNativeTuning(plan.edits,draft.documentIdentity(),draft.revisionNumber(),false,issue)
                                    :draft.setPointCurves(plan.curves,draft.revisionNumber(),&issue);
                                if(!valid)return fail("Cannot stage audition: "+issue);
                            }
                            AudioEngine engine(false);engine.prepareToPlay(512,48000);engine.syncProject(draft.snapshot(),true);
                            while(engine.renderProgress())
                            {
                                if(job->cancel->load()||juce::Time::getMillisecondCounterHiRes()>deadline)return fail("Audition cancelled or timed out");
                                juce::Thread::sleep(20);
                            }
                            if(engine.activeRenderWarnings().isNotEmpty())return fail(engine.activeRenderWarnings());
                            const auto file=dir.getChildFile(juce::String(key)+".wav");WavExportOptions opts;opts.sampleRate=48000;opts.bitDepth=24;opts.channels=2;
                            if(!engine.exportWav(file,issue,lane,first,last,opts))return fail(issue);
                            // The exporter clamps at the real end and may include
                            // pre-P audio before zero. Return actual file bounds.
                            juce::WavAudioFormat format;
                            std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(),true));
                            if(!reader||reader->sampleRate<=0||reader->lengthInSamples<=0)return fail("Audition WAV is unreadable");
                            const auto duration=reader->lengthInSamples/reader->sampleRate;
                            if(juce::String(key)=="before")
                            {
                                put(result,"duration_seconds",duration);
                                const auto actualStart=first==0.?std::min(0.,engine.nativeScorePrerollStart()):first;
                                put(result,"from_seconds",actualStart);put(result,"to_seconds",actualStart+duration);
                            }
                            else if(std::abs(double(result["duration_seconds"])-duration)>1./reader->sampleRate)return fail("Audition timeline changed");
                            put(result,key,file.getFullPathName());
                        }
                        put(result,"committed",false);return ok(result);
                    };
                    juce::Thread::launch([run=std::move(run),safe,state,job,plan=pending]()mutable{
                        juce::var result;try{result=run();}catch(const std::exception& ex){result=fail(ex.what());}catch(...){result=fail("Audition failed");}
                        juce::MessageManager::callAsync([safe,state,job,result,plan]{
                            if(!safe||!state->alive)return;
                            if(job->cancel->load()){job->state="cancelled";return;}
                            auto current=safe->pianoRoll.selectedNoteIds();std::sort(current.begin(),current.end());
                            const bool stale=state->document!=plan.document||state->tuning.token!=plan.token||safe->project.revisionNumber()!=plan.revision||current!=plan.selection
                                ||safe->project.documentIdentity()!=plan.serial||(plan.engine&&safe->selectedTrackId!=plan.engineTrack)
                                ||(!plan.curves.empty()&&safe->selectedTrackId!=plan.curveTrack);
                            job->result=stale?fail("STALE_PREVIEW: discard audition"):result;
                            job->state=bool(job->result["isError"])?"failed":"completed";
                            if(!stale&&job->state=="completed")state->tuning.auditioned=true;
                        });
                    });
                    put(response,"job_id",job->id);put(response,"state","running");put(response,"poll_tool","editor_job_status");return ok(response);
                }
                if(pending.expression&&(!pending.auditioned||!bool(args["confirmed"])))return fail("Audition this expression and obtain explicit approval first");
                if(pending.engine){
                    if(!bool(args["confirmed"]))return fail("Confirm this whole-track engine change explicitly first");
                    project.setTrackPitchAlgorithm(pending.engineTrack,*pending.engine);
                    if(project.revisionNumber()==pending.revision)return fail("Engine change not applied");
                    put(response,"scope","whole_track");put(response,"track_id",pending.engineTrack);put(response,"pitch_algorithm",pitchAlgorithmName(*pending.engine));
                }
                else if(pending.glideGroup.isNotEmpty())
                {
                    if(!project.generateNativeVirtualPitch(pending.glideGroup,error,pending.replaceControls,nullptr,pending.amplitude))return fail(error.isNotEmpty()?error:juce::String("No glide change"));
                    put(response,"group_id",pending.glideGroup);
                }
                else if(!pending.curves.empty())
                {
                    if(!project.setPointCurves(pending.curves,pending.revision,&error))return fail(error.isEmpty()?juce::String("No effective curve change"):error);
                    std::set<juce::String> changed;for(const auto& c:pending.curves)changed.insert(c.noteId);
                    put(response,"edited_notes",int(changed.size()));
                }
                else {if(!project.applyNativeTuning(pending.edits,pending.serial,pending.revision,false,error))return fail(error);
                    put(response,"edited_notes",int(pending.edits.size()));}
                put(response,"committed",true);
                put(response,"revision",juce::int64(project.revisionNumber()));pending={};return ok(response);
            }
            pending={};auto edits=args["edits"];
            const auto data=project.snapshot();
            if(name=="native_expression_preview")
            {
                const auto request=str(args,"request").trim();if(request.isEmpty()||request.length()>1000)return fail("Provide the musical request (1..1000 characters)");
                const auto from=args["start"],to=args["end"];const bool preserve=bool(args.getProperty("preserve_pitch",true));
                const auto wanted=args.hasProperty("targets")?ids(args["targets"]):selection;
                std::set<juce::String> remaining(wanted.begin(),wanted.end());
                if(wanted.empty()||wanted.size()>128||remaining.size()!=wanted.size())return fail("Choose 1..128 distinct selected notes");
                for(const auto& id:wanted)if(!std::binary_search(selection.begin(),selection.end(),id))return fail("OUTSIDE_SELECTION: "+id);
                struct Target{double time;const NoteData* note;};std::vector<Target> ordered;juce::String lane;
                juce::Array<juce::var> skipped,changes;
                const auto skip=[&](const NoteData& n,const char* reason){auto v=obj();put(v,"note_id",n.id);put(v,"reason",reason);skipped.add(v);};
                for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(remaining.erase(n.id))
                {
                    if(!trackShowsAllNativeRegions(t)||t.muted||c.muted||(!lane.isEmpty()&&lane!=t.id))return fail("Select one editable unmuted native track");
                    lane=t.id;
                    if(n.nativeUnpitched||n.pronunciationKind!=PronunciationKind::normal){skip(n,"non-sung or transition");continue;}
                    ordered.push_back({c.startSeconds+n.startSeconds,&n});
                }
                if(!remaining.empty()||ordered.empty())return fail("Select ordinary editable singing notes");
                std::stable_sort(ordered.begin(),ordered.end(),[](auto a,auto b){return a.time<b.time;});
                const double span=ordered.back().time-ordered.front().time;
                if(to.isObject()&&span<1.e-6)return fail("A phrase ramp needs distinct note starts; use a curve for a single note");
                for(const auto& target:ordered)
                {
                    const auto& n=*target.note;const auto u=span>0?(target.time-ordered.front().time)/span:0.;
                    auto e=obj();put(e,"note_id",n.id);bool changed=false;
                    for(auto key:{"gain_db","breath","tension","formant_semitones","modulation","drift"})
                    {
                        if(!from.hasProperty(key)&&!to.hasProperty(key))continue;
                        const juce::String k(key);const bool pitch=k=="modulation"||k=="drift";
                        if(pitch&&preserve)return fail("Pitch protected: remove modulation/drift or explicitly allow them");
                        const double a=from.getProperty(key,0.),b=to.getProperty(key,a),limit=k=="gain_db"?12.:k=="formant_semitones"?3.:.5;
                        if(std::max(std::abs(a),std::abs(b))>limit)return fail("Delta too large: "+k);
                        if(pitch&&n.pitchUserAuthored){skip(n,"manual pitch preserved");continue;}
                        const double delta=a+u*(b-a);const float old=k=="gain_db"?n.gain:k=="breath"?n.breath:k=="tension"?n.tension:k=="formant_semitones"?n.formantSemitones:k=="modulation"?n.modulation:n.drift;
                        const float value=k=="gain_db"?float(old*std::pow(10.,delta/20.)):float(old+delta);
                        if(value!=old){put(e,k=="gain_db"?"gain":key,value);changed=true;}
                    }
                    if(changed)changes.add(e);else skip(n,"unchanged");
                }
                edits=changes;put(response,"request",request);put(response,"skipped",skipped);put(response,"preserve_pitch",preserve);
            }
            if(!edits.isArray()||edits.size()<1||edits.size()>128)return fail("Expected 1..128 edits");
            McpState::TuningPreview next;next.serial=project.documentIdentity();next.document=mcp->document;
            next.expression=name=="native_expression_preview";
            next.revision=juce::int64(args["expected_revision"]);next.selection=selection;
            using Patch=ProjectModel::NativeTuningPatch;
            juce::Array<juce::var> deltas;
            if(name=="native_curve_preview")
            {
                if(edits.size()>64)return fail("At most 64 note edits");
                next.curveTrack=selectedTrackId;
                if(next.curveTrack.isEmpty()||spliceView)return fail("Focus a native tuning track");
                std::map<juce::String,const NoteData*> targets;
                for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes){
                    if(!std::binary_search(selection.begin(),selection.end(),n.id))continue;
                    if(t.id!=next.curveTrack||!trackShowsAllNativeRegions(t)||!t.compose
                        ||!targets.emplace(n.id,&n).second)return fail("Expected a unique selection on one editable native track");
                }
                if(targets.size()!=selection.size())return fail("Selection changed; select the notes again");
                std::set<juce::String> seen;int totalPoints=0;
                for(const auto& e:*edits.getArray())
                {
                    const auto id=str(e,"note_id");
                    if(!std::binary_search(selection.begin(),selection.end(),id)||!seen.insert(id).second)return fail("Missing or duplicate selected note");
                    const auto* note=targets.at(id);
                    if(!note||note->nativeUnpitched||note->pronunciationKind!=PronunciationKind::normal)return fail("Expected an ordinary pitched native note");
                    if(!e.hasProperty("pitch")&&!e.hasProperty("amplitude_db"))return fail("Empty curve edit");
                    for(const auto* key:{"pitch","amplitude_db"})if(e.hasProperty(key))
                    {
                        const auto lane=e[key];const bool pitch=juce::String(key)=="pitch";
                        totalPoints+=lane.size();if(lane.size()<2||lane.size()>256||totalPoints>4096)return fail("Invalid curve point count");
                        ProjectModel::PointCurveEdit edit;edit.noteId=id;edit.kind=pitch?ProjectModel::PointCurveEdit::pitch:ProjectModel::PointCurveEdit::amplitude;
                        std::vector<PitchCurveEditPoint> stroke;double previous=-1.;
                        for(const auto& pair:*lane.getArray())
                        {
                            const auto num=[](const auto& v){return (v.isDouble()||v.isInt()||v.isInt64())&&std::isfinite(double(v));};
                            if(!pair.isArray()||pair.size()!=2||!num(pair[0])||!num(pair[1]))return fail("Expected finite [seconds,value]");
                            const double time=pair[0],value=pair[1];
                            if(time<=previous+1.e-5||time<0||time>note->durationSeconds+1.e-9||value<(pitch?0.:-60.)||value>(pitch?127.:12.))return fail("Curve time, order or value out of range");
                            previous=time;
                            if(pitch)stroke.push_back({std::min(time,note->durationSeconds),float(value)});
                            else edit.amplitudePoints.push_back({time,float(value)});
                        }
                        if(pitch){edit.userAuthored=true;if(!composeNativePitchStroke(*note,stroke,edit.pitchPoints,edit.storePitchControlPoints,error))return fail(error);}
                        next.curves.push_back(std::move(edit));
                    }
                }
                ProjectModel::PointCurvePlanPreview plan;
                if(!project.previewPointCurves(next.curves,next.revision,plan,error)||!plan.changed)return fail(error.isEmpty()?juce::String("No effective change"):error);
                for(const auto& t:plan.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(seen.contains(n.id))
                {
                    auto row=obj();put(row,"note_id",n.id);put(row,"manual_pitch",n.pitchUserAuthored);
                    const auto points=ownPitchPoints(n);juce::Array<juce::var> sampled,levels;
                    for(int i=0;i<=8&&!points.empty();++i){const auto time=n.durationSeconds*i/8.;sampled.add(juce::Array<juce::var>{time,evaluatePitchCurve(points,time)});}
                    for(const auto& p:n.amplitudeEnvelope)if(levels.size()<256)levels.add(juce::Array<juce::var>{p.timeSeconds,p.gainDb});
                    put(row,"own_pitch_after",sampled);put(row,"amplitude_after_db",levels);deltas.add(row);
                }
            }
            else
            for(const auto& e:*edits.getArray())
            {
                Patch p;p.id=str(e,"note_id");
                if(!std::binary_search(selection.begin(),selection.end(),p.id))return fail("OUTSIDE_SELECTION: "+p.id);
                const NoteData* note=nullptr;
                for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==p.id)note=&n;
                if(!note)return fail("Missing native tuning note: "+p.id);
                auto delta=obj(),before=obj(),after=obj();put(delta,"note_id",p.id);
                const auto field=[&](const char* key,float original,std::optional<float>& dest){
                    if(!e.hasProperty(key))return;
                    dest=float(double(e[key]));put(before,key,original);put(after,key,*dest);
                };
                field("gain",note->gain,p.gain);field("breath",note->breath,p.breath);field("tension",note->tension,p.tension);
                field("formant_semitones",note->formantSemitones,p.formant);field("drift",note->drift,p.drift);
                field("modulation",note->modulation,p.modulation);field("body_residual_scale",note->bodyResidualScale,p.residual);
                put(delta,"before",before);put(delta,"after",after);deltas.add(delta);next.edits.push_back(std::move(p));
            }
            if(next.curves.empty()&&!project.applyNativeTuning(next.edits,next.serial,next.revision,true,error))return fail(error);
            next.token=juce::Uuid().toString();pending=std::move(next);
            put(response,"preview_id",pending.token);put(response,"revision",juce::int64(pending.revision));
            put(response,"changes",deltas);put(response,"committed",false);return ok(response);
        }
        if(in(name,"native_material_candidates native_material_action"))
        {
            if(str(args,"document_id")!=mcp->document)return fail("STALE_DOCUMENT");
            if(name=="native_material_action"&&(closingUI||sourceEditActive||exportBlocksProjectEdits()||importInProgress
                ||projectRegistrationBusy()||communityDatasetImportBlocksProjectEdits()||diffSingerBusy))return fail("EDITOR_BUSY");
            juce::String error;const auto value=liveMaterialChoice(name=="native_material_candidates"?"list":str(args,"action"),args,error);
            return error.isEmpty()?ok(value):fail(error);
        }
        if(name=="editor_review_material"||name=="native_material_picker")
        {
            if(str(args,"document_id")!=mcp->document)return fail("STALE_DOCUMENT: query the current project again");
            if(closingUI||sourceEditActive||exportBlocksProjectEdits()||importInProgress||materialInputSession||diffSingerBusy||pianoRoll.registrationViewActive()
                ||projectRegistrationBusy()||communityDatasetImportBlocksProjectEdits())return fail("EDITOR_BUSY: finish the current edit first");
            const auto id=str(args,"note_id");
            if(id.isEmpty())return fail("An exact note_id is required");
            if(name=="native_material_picker"&&pianoRoll.selectedNoteIds()!=std::vector<juce::String>{id})return fail("Select exactly this one tuning note first");
            const auto data=project.snapshot();int matches=0;
            for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
            {
                ++matches;
                if(!trackShowsAllNativeRegions(t)||t.pitchAlgorithm==PitchAlgorithm::utau
                    ||n.pronunciationKind==PronunciationKind::transition)return fail("Select an ordinary native tuning note");
                if(name=="editor_review_material"&&(n.materialAudioId.isEmpty()||n.materialRegionId.isEmpty()||n.materialAudioId!=str(args,"material_audio_id")
                    ||n.materialRegionId!=str(args,"material_region_id")))return fail("STALE_BINDING: query the current note again");
            }
            if(matches!=1||project.revisionNumber()!=std::uint64_t(juce::int64(args["expected_revision"])))return fail("Ambiguous note or stale revision");
            const auto query=str(args,"query").trim();const bool browse=bool(args["browse_all"]);
            if(query.length()>128||(browse&&query.isNotEmpty())||(args.hasProperty("query")&&query.isEmpty()))return fail("Choose either a nonempty query or browse_all");
            showMaterialPronunciationInput(MaterialInputAction::replace,id,query,{id},0,query.isNotEmpty(),{},browse,name=="native_material_picker");
            if(!materialInputSession)return fail("Unable to start material review");
            if(name=="native_material_picker"){juce::String error;const auto value=liveMaterialChoice("open",args,error);return error.isEmpty()?ok(value):fail(error);}
            auto v=obj();put(v,"note_id",id);put(v,"state","review_requested");put(v,"committed",false);return ok(v);
        }
        if(name=="editor_select")
        {
            if(!args.hasProperty("note_ids")&&!args.hasProperty("track_id"))return fail("Provide note_ids or track_id");
            const auto selected=ids(args["note_ids"]);
            auto owner=str(args,"track_id");
            if(args.hasProperty("track_id")&&owner.isEmpty())return fail("Empty track_id");
            std::set<juce::String> wanted(selected.begin(),selected.end());
            if(wanted.size()!=selected.size())return fail("Duplicate note_id in selection");
            if(!wanted.empty()){
                const auto view=project.readSnapshot();std::set<juce::String> matched;
                for(const auto& t:view->tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(wanted.contains(n.id)){
                    if(owner.isEmpty())owner=t.id;
                    if(owner!=t.id||n.id.isEmpty()||!matched.insert(n.id).second)return fail("Selection must belong to one unambiguous track");
                }
                if(matched!=wanted)return fail("Selection is no longer available");
            }
            if(args.hasProperty("track_id")) {selectedTrackId=str(args,"track_id");trackList.setSelectedTrack(selectedTrackId);pianoRoll.setFocusedTrack(selectedTrackId);}
            trace("select_focus");
            if(!selected.empty())focusNote(selected.front());
            trace("select_notes");
            pianoRoll.setSelectedNoteIds(selected);
            trace("select_done");
            return ok(liveMcpStatus());
        }
        // A stop/cancel must win even if the pending graph just became ready.
        if(name=="transport_stop"){stopEditorTransport(false);return ok(liveMcpStatus());}
        if(name!="editor_cancel_job")pollLiveMcp();
        if(name=="editor_job_status"||name=="editor_cancel_job")
        {
            for(const auto& j:mcp->jobs)if(j->id==str(args,"job_id"))
            {
                if(name=="editor_cancel_job"&&j->state=="running")
                {
                    j->cancel->store(true);
                    if(j->kind=="render:export_wav"&&exportMcpCompletion)exportCancelRequested=true;
                    else if(in(j->kind,"ds_generate_pitch ds_generate_parameters ds_query_phonemes ds_capabilities")){
                        // Publish cancellation in this response, not only on a
                        // later timer tick. The worker still owns its cleanup.
                        j->state="cancelled";j->result=fail("Cancelled by client; DS result discarded");
                    }
                    else if(j->kind.startsWith("render:")||j->kind=="transport_play"){
                        j->state="cancelled";j->result=fail("Cancelled by client");
                        // The preview graph is shared with the GUI. Never cancel
                        // a newer preparation or another client's export worker.
                    }
                }
                auto v=obj();put(v,"job_id",j->id);put(v,"state",j->state);put(v,"kind",j->kind);put(v,"result",j->result);put(v,"revision",(juce::int64)project.revisionNumber());return ok(v);
            }
            return fail("Unknown or expired job_id");
        }
        auto accepted=[&](const std::shared_ptr<McpState::Job>& j){auto v=obj();put(v,"job_id",j->id);put(v,"state",j->state);put(v,"poll_tool","editor_job_status");return ok(v);};
        if(in(name,"material_collection_save material_collection_list material_collection_place material_collection_audition"))
        {
            const bool saving=name=="material_collection_save",placing=name=="material_collection_place";
            if(name!="material_collection_list"&&str(args,"document_id")!=mcp->document)return fail("STALE_DOCUMENT");
            if(!preferences||closingUI||sourceEditActive||importInProgress||exportBlocksProjectEdits()||materialInputSession)return fail("EDITOR_BUSY");
            const auto library=tuningFragmentLibraryFile();const auto kind=str(args,"kind");
            if(saving&&!bool(args["confirmed"]))return fail("Approval required");
            if(placing&&double(args["at_seconds"])<0)return fail("Invalid placement time");
            ProjectData fragment;const auto heard=mcp->listening;
            if(saving&&kind=="performance")
            {
                const auto notes=pianoRoll.selectedNoteIds();if(notes.empty())return fail("Select a phrase first");
                juce::StringArray files,audios;juce::String error;
                if(!project.captureTuningFragment(selectedTrackId,notes,fragment,files,audios,error))return fail(error);
            }
            if(saving&&kind!="performance"&&(heard.id.isEmpty()||heard.document!=mcp->document||heard.id!=str(args,"listen_id")))return fail("STALE_LISTEN");
            if(saving&&kind=="segmented"&&!args.hasProperty("regions"))return fail("Provide an ordered segmentation");
            if(std::count_if(mcp->jobs.begin(),mcp->jobs.end(),[](const auto& j){return j->state=="running";})>=4)return fail("Too many pending jobs");
            auto job=mcp->add(name,project.revisionNumber(),args);const auto state=mcp;const auto doc=mcp->document;
            const juce::Component::SafePointer<MainComponent> safe(this);
            ownedAnnotationExecutor()([safe,state,doc,library,job,args,kind,heard,saving,placing,fragment=std::move(fragment)]()mutable{
                auto result=obj();juce::String error;
                try{
                    if(job->cancel->load())error="Cancelled";
                    else if(saving)
                    {
                        if(kind!="performance")
                        {
                            auto spans=args["regions"];
                            if(kind=="raw"){auto row=obj();put(row,"start",heard.begin);put(row,"end",heard.end);put(row,"label","-");spans=juce::Array<juce::var>{row};}
                            if(!collection::fromRecording(heard,spans,fragment,error)&&error.isEmpty())error="Invalid recording selection";
                        }
                        TuningFragment added;
                        if(error.isEmpty()&&collection::store(library,std::move(fragment),str(args,"name"),kind,bool(args.getProperty("managed",true)),str(args,"tags"),added,error))
                        {put(result,"collection_id",added.id);put(result,"name",added.name);put(result,"storage",added.storage);put(result,"notes",added.noteCount);}
                        else if(error.isEmpty())error="Collection save failed";
                    }
                    else if(job->kind=="material_collection_audition")
                    {
                        juce::File wav;if(collection::audition(library,str(args,"collection_id"),wav,error,[job]{return job->cancel->load();}))
                        {put(result,"wav",wav.getFullPathName());put(result,"committed",false);}
                        else if(error.isEmpty())error="Preview failed";
                    }
                    else if(placing){if(!collection::restore(library,str(args,"collection_id"),fragment,error)&&error.isEmpty())error="Cannot restore collection";}
                    else
                    {
                        std::vector<TuningFragment> rows;TuningFragmentStore(library).load(rows,error);
                        juce::Array<juce::var> matches;int total=0;const auto offset=std::max(0,int(args["offset"])),limit=std::clamp(int(args.getProperty("limit",32)),1,100);
                        for(const auto& r:rows)if(str(args,"query").isEmpty()||(r.name+" "+r.summary+" "+r.tags).containsIgnoreCase(str(args,"query")))
                        {
                            if(total++<offset||matches.size()>=limit)continue;
                            auto item=obj();put(item,"collection_id",r.id);put(item,"kind",r.kind);put(item,"storage",r.storage);
                            put(item,"name",r.name);put(item,"tags",r.tags);put(item,"summary",r.summary);put(item,"notes",r.noteCount);put(item,"duration",r.capturedSeconds);matches.add(item);
                        }
                        put(result,"items",matches);put(result,"total",total);
                    }
                }catch(const std::exception& ex){error=ex.what();}catch(...){error="Collection operation failed";}
                juce::MessageManager::callAsync([safe,state,doc,job,args,placing,saving,fragment=std::move(fragment),result,error]()mutable{
                    if(!safe||!state->alive)return;
                    if(job->cancel->load()&&!saving){job->state="cancelled";return;}
                    if(saving&&error.isEmpty()&&safe->assetManager)safe->refreshMaterialCollections();
                    if(placing&&error.isEmpty())
                    {
                        if(state->document!=doc||safe->project.revisionNumber()!=job->revision)error="STALE_REVISION";
                        else{const auto clip=safe->project.applyTuningFragment(fragment,str(args,"track_id"),double(args["at_seconds"]),error);
                            if(clip.isEmpty()&&error.isEmpty())error="Placement failed";
                            put(result,"clip_id",clip);put(result,"revision",juce::int64(safe->project.revisionNumber()));}
                    }
                    job->result=error.isEmpty()?ok(result):fail(error);job->state=error.isEmpty()?"completed":"failed";
                });
            });return accepted(job);
        }
        if(in(name,"material_listen material_annotation_preview material_annotation_commit"))
        {
            if(str(args,"document_id")!=mcp->document)return fail("STALE_DOCUMENT");
            if(!preferences||closingUI||projectRegistrationBusy()||communityDatasetImportBlocksProjectEdits())return fail("EDITOR_BUSY");
            for(const auto& j:mcp->jobs)if(j->state=="running"&&j->kind.startsWith("material_"))return fail("Material operation pending");
            if(name=="material_annotation_preview")
            {
                if(mcp->listening.id.isEmpty()||mcp->listening.id!=str(args,"listen_id")||mcp->listening.document!=mcp->document)return fail("STALE_LISTEN");
                mcp->annotation={};juce::String error;inbox::Draft draft;
                if(!inbox::plan(mcp->listening,args["regions"],draft,error))return fail(error);
                auto reply=obj();put(reply,"draft_id",draft.token);put(reply,"source_sha256",draft.evidence.source.sha);
                put(reply,"committed",false);put(reply,"regions",args["regions"]);mcp->annotation=std::move(draft);return ok(reply);
            }
            const bool publishing=name=="material_annotation_commit";
            juce::File input;double begin=0.,end=0.;
            if(publishing)
            {
                if(!bool(args["confirmed"]))return fail("Approval required");
                if(mcp->annotation.token.isEmpty()||str(args,"draft_id")!=mcp->annotation.token||mcp->annotation.evidence.document!=mcp->document)return fail("STALE_DRAFT");
            }
            else
            {
                if(args.hasProperty("note_id"))
                {
                    const auto id=str(args,"note_id");if(pianoRoll.selectedNoteIds()!=std::vector<juce::String>{id})return fail("Select exactly one note");
                    const auto data=project.snapshot();int matches=0;
                    for(const auto& t:data.tracks)if(trackShowsAllNativeRegions(t))for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
                    {
                        const ClipData* owner=c.parts.empty()?&c:nullptr;
                        for(const auto& p:c.parts)if(p.id==n.clipPartId){if(owner)return fail("Ambiguous source");owner=&p;}
                        if(!owner)return fail("Missing recording");++matches;input=owner->sourceFile;
                        begin=owner->sourceOffsetSeconds;end=begin+owner->sourceDurationSeconds;
                        if(n.nativeSourceEndSeconds>n.nativeSourceStartSeconds&&n.nativeSourceStartSeconds>=0.)
                        {begin=n.nativeSourceStartSeconds;end=n.nativeSourceEndSeconds;}
                    }
                    if(matches!=1)return fail("Missing or ambiguous note");
                }
                else if(assetManager)input=assetManager->selectedMaterialAudio();
                if(input==juce::File{})return fail("Choose a recording in the material manager or supply one selected note");
                begin=double(args.getProperty("from_seconds",begin));end=double(args.getProperty("to_seconds",end>begin?std::min(begin+30.,end):begin+30.));
                mcp->listening={};mcp->annotation={};
            }
            auto job=mcp->add(name,project.revisionNumber(),args);const auto state=mcp;const auto doc=mcp->document;
            const auto folder=preferences->getFile().getSiblingFile("MaterialInbox");const auto pending=mcp->annotation;
            const juce::Component::SafePointer<MainComponent> safe(this);
            ownedAnnotationExecutor()([safe,state,job,doc,input,begin,end,folder,publishing,pending]{
                juce::String error;inbox::Excerpt heard;heard.document=doc;inbox::Source managed;
                bool done=false;
                try{if(!job->cancel->load())done=publishing?inbox::publish(folder,pending,managed,error):inbox::excerpt(input,begin,end,heard,error);}
                catch(const std::exception& ex){error=ex.what();}catch(...){error="Material I/O failed";}
                juce::MessageManager::callAsync([safe,state,job,doc,folder,publishing,pending,heard=std::move(heard),managed,done,error]()mutable{
                    if(!safe||!state->alive)return;
                    if(!done||(!publishing&&(state->document!=doc||safe->project.revisionNumber()!=job->revision||job->cancel->load())))
                    {job->state=job->cancel->load()?"cancelled":"failed";job->result=fail(error.isNotEmpty()?error:juce::String("Stale or cancelled listening request"));return;}
                    auto v=obj();put(v,"committed",publishing);
                    if(publishing)
                    {
                        if(state->annotation.token==pending.token)state->annotation={};
                        put(v,"audio_id",pending.variant.id);put(v,"managed_file",managed.file.getFullPathName());put(v,"regions",int(pending.variant.rows.size()));
                        juce::String warning;safe->setAssetManagerVisible(true);
                        const bool registered=safe->assetManager&&safe->assetManager->registerMaterialRoot(folder,warning);
                        put(v,"registered",registered);put(v,"warning",warning);
                    }
                    else
                    {
                        put(v,"listen_id",heard.id);put(v,"wav",heard.wav.getFullPathName());put(v,"source_sha256",heard.source.sha);
                        put(v,"from_seconds",heard.begin);put(v,"to_seconds",heard.end);put(v,"duration_seconds",heard.source.duration);
                        put(v,"time_basis","absolute source seconds = WAV time + from_seconds");juce::Array<juce::var> spans;
                        for(const auto& [a,b]:heard.activity)spans.add(juce::Array<juce::var>{a,b});put(v,"activity_hints_only",spans);
                        state->listening=std::move(heard);
                    }
                    job->result=ok(v);job->state="completed";
                });
            });return accepted(job);
        }
        if(name=="ds_generate_pitch"||name=="ds_generate_parameters")
        {
            if(diffSingerBusy)return fail("Another DS task is running");
            const bool whole=(bool)args.getProperty("whole_track",false);
            if(const auto issue=validateDsScope(whole);issue.isNotEmpty())return fail(issue);
            auto j=mcp->add(name,project.revisionNumber(),args);mcp->dsJob=j;
            j->documentSerial=project.documentIdentity();j->track=selectedTrackId;j->selection=pianoRoll.selectedNoteIds();
            if(name=="ds_generate_pitch")generateDiffSingerPitch(whole);else generateDiffSingerParameters(whole);
            if(diffSingerBusy)j->cancel=diffSingerCancel;else if(mcp->dsJob)finishMcpDiffSinger(false,"No eligible notes or unsupported voicebank");
            return accepted(j);
        }
        if(name=="transport_seek") {audio.setPosition((double)args["position_seconds"]);return ok(liveMcpStatus());}
        if(name=="utau_render_selection")
        {
            const auto data=project.readSnapshot();std::vector<juce::String> chosen;juce::String reason;
            if(!Server::resolveUtauRenderSelection(*data,args,pianoRoll.selectedNoteIds(),chosen,reason))return fail(reason);
            audio.setUtauRenderNoteSelection(chosen);activeUtauSelectionCount=int(chosen.size());
            syncAudio(*data);return ok(liveMcpStatus());
        }
        if(name=="render_prepare"||name=="transport_play"||name=="export_wav")
        {
            if(audio.playingProject()&&name!="export_wav")return fail("Stop playback before preparing a different version");
            if(exportBlocksProjectEdits())return fail("A GUI export is running");
            for(const auto& j:mcp->jobs)if(j->state=="running"&&(j->kind.startsWith("render:")||j->kind=="transport_play"))return fail("Another MCP render/play/export job is running");
            if(name=="export_wav")
            {
                WavExportOptions opts;opts.channels=(int)args.getProperty("channels",2);opts.sampleRate=(int)args.getProperty("sample_rate",0);opts.bitDepth=(int)args.getProperty("bit_depth",24);
                if(!opts.isValid())return fail("Invalid WAV channels, sample_rate or bit_depth");
                const juce::File file(str(args,"path"));const auto track=str(args,"track_id");
                const double from=args.getProperty("from_seconds",0.0),to=args.getProperty("to_seconds",0.0);
                const auto j=mcp->add("render:export_wav",project.revisionNumber(),args);
                j->documentSerial=project.documentIdentity();
                j->selection=pianoRoll.selectedNoteIds();j->track=selectedTrackId;
                j->renderFingerprint=renderEditFingerprint(project.snapshot());
                exportMcpCompletion=[state=mcp,j,file](bool success,const juce::String& error,bool cancelled){
                    if(!state->alive)return;
                    if(cancelled){j->state=j->result.isVoid()?"cancelled":"failed";return;}
                    if(!success){j->state="failed";j->result=fail(error);return;}
                    auto v=obj();put(v,"path",file.getFullPathName());put(v,"size",file.getSize());
                    j->result=ok(v);j->state="completed";state->server->allowFile(file);
                };
                startExport({{track,{},file}},{},{from,std::max(from,to)},opts);
                if(!exportWaitingForRender){exportMcpCompletion={};j->state="failed";return fail("Unable to start export");}
                return accepted(j);
            }
            if(name=="transport_play"&&(playWhenRenderReady||pendingEditingMixTrack.isNotEmpty()||sourceEditActive||spliceView||audio.isPlaying()))
                return fail("TRANSPORT_BUSY: stop the active preview first");
            const auto document=project.documentIdentity(),revision=project.revisionNumber();
            auto captured=project.snapshot();
            if(document!=project.documentIdentity()||revision!=project.revisionNumber()||juce::int64(revision)!=juce::int64(args["expected_revision"]))
                return fail("STALE_REVISION: request playback again");
            auto j=mcp->add(name=="transport_play"?name:"render:"+name,revision,args);
            j->documentSerial=document;
            j->renderFingerprint=renderEditFingerprint(captured,name=="transport_play");j->selection=pianoRoll.selectedNoteIds();j->track=selectedTrackId;
            if(name=="transport_play"&&j->selection.empty())audio.selectAllRenderedUtauNotes(&captured);
            j->preparation=syncAudio(std::move(captured));
            return accepted(j);
        }
        if(name=="undo"||name=="redo")return mcp->server->executeTool(name,args);
        if(name=="project_snapshot")return mcp->server->executeTool(name,args);
        if(name=="project_save")
        {
            // The same transaction as the editor, including staging, history
            // and clipboard relocation. Do not mark a bare snapshot saved.
            juce::String error;const juce::File file(str(args,"path"));bool cached=false;
            if(!saveProjectWithMaterials(file,cached,error))return fail(error);
            mcp->server->allowFile(file);
            auto v=liveMcpStatus();put(v,"cache_saved",cached);return ok(v);
        }
        if(name=="set_utau_resampler")return mcp->server->executeTool(name,args);
        if(name=="set_track"&&args.getDynamicObject()&&(args.hasProperty("volume")||args.hasProperty("pan")
            ||args.hasProperty("muted")||args.hasProperty("solo"))){
            bool mixOnly=true;
            for(const auto& field:args.getDynamicObject()->getProperties())
                if(!in(field.name.toString(),"track_id expected_revision session_id document_id volume pan muted solo"))mixOnly=false;
            if(mixOnly){
                const auto id=str(args,"track_id");const auto expected=std::uint64_t(juce::int64(args["expected_revision"]));
                const auto tracks=project.trackListSnapshot();
                for(const auto& lane:tracks.tracks)if(lane.id==id&&lane.scoreReferenceOnly)return fail("READ_ONLY_REFERENCE: edit the paired tuning lane");
                const auto flag=[&](const char* key)->std::optional<bool>{if(args.hasProperty(key))return bool(args[key]);return {};};
                const auto level=[&](const char* key)->std::optional<float>{if(args.hasProperty(key))return float(double(args[key]));return {};};
                if(!project.applyTrackMix(id,expected,flag("muted"),flag("solo"),level("volume"),level("pan")))return fail("Invalid mix or stale track revision");
                project.dispatchPendingMessages();
                auto result=Server::result("Track updated");put(result,"revision",juce::int64(project.revisionNumber()));
                put(result,"changed",project.revisionNumber()!=expected);return result;
            }
        }
        const bool replacing=in(name,"project_new project_open import_melodyne");
        if(replacing&&hasUnsavedProject()&&!(bool)args.getProperty("discard_unsaved",false))
            return fail("UNSAVED_DOCUMENT: save first, or explicitly pass discard_unsaved=true");
        // Read/file/import operations may be slow. They run on a captured draft,
        // then compare revision before a single, undoable commit on the UI thread.
        const bool background=in(name,"hamood_analyse_audio project_open import_audio analyse_audio analysis_status import_midi import_ust import_melodyne export_midi export_ust sample_settings_read sample_settings_save oto_import oto_export jie_oto_create voicebank_import read_file list_directory ds_capabilities ds_query_phonemes");
        if(name=="ds_query_phonemes")if(const auto issue=validateDsScope(bool(args.getProperty("whole_track",false)));issue.isNotEmpty())return fail(issue);
        const auto serial=project.documentIdentity(),revision=project.revisionNumber();
        auto draft=std::make_shared<ProjectModel>();
        auto roots=mcp->roots;
        {
            const auto snapshot=project.readSnapshot();draft->replace(*snapshot);
            for(const auto& r:Server::projectRoots(*snapshot))roots.addIfNotAlreadyThere(r.getFullPathName());
        }
        if(project.documentIdentity()!=serial||project.revisionNumber()!=revision)return fail("STALE_REVISION: score changed during capture");
        if(currentProjectFile!=juce::File())roots.addIfNotAlreadyThere(currentProjectFile.getParentDirectory().getFullPathName());
        const auto before=draft->contentFingerprint();
        const auto focusedTrack=selectedTrackId;
        const auto hamoodCache=hamoodaudio::cacheFolder(currentProjectFile);
        const auto capabilities=diffSingerCapabilities;
        const auto selection=pianoRoll.selectedNoteIds();
        const auto cacheSession=backend::DiffSingerRenderer::cacheSession();
        const auto commandCancel=std::make_shared<std::atomic<bool>>(false);
        auto execute=[draft,roots,name,args,focusedTrack,capabilities,selection,cacheSession,commandCancel,hamoodCache]() -> juce::var {
            Server server(*draft,nullptr,roots);
            if(name=="hamood_analyse_audio")
            {
                const auto data=draft->snapshot();const auto* clip=hamoodaudio::audioClip(data,str(args,"clip_id"));
                if(!clip)return fail("Choose an existing accompaniment clip");
                const auto result=hamoodaudio::analyse(data,clip->id,hamoodCache,(bool)args.getProperty("force",false),commandCancel);
                return (bool)result["ok"]?ok(hamoodaudio::summary(result,*clip)):fail(result["error"].toString());
            }
            if(name=="ds_query_phonemes")
            {
                const auto data=draft->snapshot();const bool whole=(bool)args.getProperty("whole_track",false);
                if(!whole&&selection.empty())return fail("Select DS notes first or use whole_track=true");
                for(const auto& t:data.tracks)if(t.id==focusedTrack&&trackIsDiffSinger(t))
                {
                    juce::StringArray noteIds;auto r=diffSingerRequest(data,t,noteIds);r.diffSingerCacheSession=cacheSession;
                    auto result=backend::DiffSingerRenderer::invoke(backend::DiffSingerRenderer::requestJson(r,"timing"),[commandCancel]{return commandCancel->load();});
                    if(!(bool)result["ok"])return fail(result["error"].toString());
                    juce::Array<juce::var> rows;
                    if(const auto ph=result["phonemes"];ph.isArray())for(auto row:*ph.getArray())
                    {
                        const auto token=row["id"].toString();const auto index=token.getIntValue();
                        if(index<0||index>=noteIds.size()||token!=juce::String(index))return fail("Invalid DS phoneme note index");
                        const auto id=noteIds[index];if(!whole&&std::find(selection.begin(),selection.end(),id)==selection.end())continue;
                        put(row,"note_id",id);rows.add(row);
                    }
                    put(result,"phonemes",rows);return ok(result);
                }
                return fail("Focused track is not DiffSinger");
            }
            if(name=="ds_capabilities")
            {
                for(const auto& t:draft->snapshot().tracks)if(t.id==focusedTrack&&trackIsDiffSinger(t))
                {
                    backend::UtauRenderRequest r;r.voicebankDirectory=t.voicebankDirectory;r.diffSingerLanguage=t.diffSingerLanguage;r.diffSingerCacheSession=cacheSession;
                    const auto result=backend::DiffSingerRenderer::invoke(backend::DiffSingerRenderer::requestJson(r,"inspect"),[commandCancel]{return commandCancel->load();});
                    return (bool)result["ok"]?ok(result):fail(result["error"].toString());
                }
                return fail("Focused track is not DiffSinger");
            }
            auto one=[&](const juce::String& command,const juce::var& a) -> juce::var {
                if(const auto e=targetsValid(draft->snapshot(),a);e.isNotEmpty())return fail(e);
                if(in(command,"set_track set_clip move_clip resize_clip duplicate_clip transpose_note edit_notes_pitch duplicate_notes resize_note set_note set_pitch_curve add_note remove_note toggle_note_connection remove_clip remove_track set_notes_portamento"))
                {
                    auto targets=ids(a["note_ids"]);targets.push_back(str(a,"note_id"));
                    for(const auto& lane:draft->snapshot().tracks)if(lane.scoreReferenceOnly)
                    {
                        if(lane.id==str(a,"track_id"))return fail("READ_ONLY_REFERENCE: edit the paired tuning lane");
                        for(const auto& c:lane.clips)
                        {
                            if(c.id==str(a,"clip_id"))return fail("READ_ONLY_REFERENCE: edit the paired tuning lane");
                            for(const auto& n:c.notes)if(std::find(targets.begin(),targets.end(),n.id)!=targets.end())
                                return fail("READ_ONLY_REFERENCE: use native_materialize_reference first");
                        }
                    }
                }
                if(command.startsWith("ds_set_"))
                {
                    const auto data=draft->snapshot();const TrackData* owner=nullptr;for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==str(a,"note_id"))owner=&t;
                    if(!owner||!trackIsDiffSinger(*owner))return fail("Target is not a DS note");
                    if(command=="ds_set_parameter")
                    {
                        if(str(a,"layer")=="actual"&&!in(str(a,"flag"),"ENE BREC TENC VOIC"))return fail("No actual-prediction layer for this flag");
                        const auto key="DS:"+str(a,"flag");
                        const auto found=capabilities.find(owner->voicebankDirectory.getFullPathName());
                        bool supported=false;
                        if(found!=capabilities.end()&&found->second.isArray())for(const auto& entry:*found->second.getArray())
                            if(entry["key"].toString()==key&&(bool)entry["supported"])supported=true;
                        if(!supported)return fail("Parameter unsupported or capabilities not loaded; focus its DS track and query ds_capabilities first");
                    }
                    bool changed=false;
                    if(command=="ds_set_pronunciation")changed=draft->applyDiffSingerPronunciation(draft->revisionNumber(),owner->id,{{str(a,"note_id"),str(a,"text")}},owner->diffSingerDictionary);
                    else if(command=="ds_set_timing")
                    {
                        changed=draft->applyDiffSingerTiming(draft->revisionNumber(),{{str(a,"note_id"),a["timing"].isVoid()?juce::String():juce::JSON::toString(a["timing"],true)}});
                        if(!changed)return fail("Invalid phoneme timing context");
                    }
                    else
                    {
                        if(!a["points"].isArray())return fail("points must be an array");
                        std::vector<PitchCurveEditPoint> pitch;std::vector<FlagCurvePoint> flags;double last=-1e100;
                        for(const auto& p:*a["points"].getArray())
                        {
                            if(!p.isArray()||p.size()!=2||!(p[0].isInt()||p[0].isInt64()||p[0].isDouble())||!(p[1].isInt()||p[1].isInt64()||p[1].isDouble())||!std::isfinite((double)p[0])||!std::isfinite((double)p[1])||(double)p[0]<last)return fail("Points must contain finite [seconds,value] pairs in time order");
                            last=(double)p[0];pitch.push_back({(double)p[0],(float)p[1]});flags.push_back({(double)p[0],(float)p[1]});
                        }
                        if(command=="ds_set_pitch_offset")changed=draft->setDiffSingerPitchOffset(str(a,"note_id"),std::move(pitch));
                        else if(str(a,"layer")=="actual")changed=draft->setDiffSingerParameterCurve(str(a,"note_id"),"DS:ABS:"+str(a,"flag"),std::move(flags));
                        else if(str(a,"layer")=="offset")changed=draft->setNoteUtauFlagCurve(str(a,"note_id"),"DS:"+str(a,"flag"),std::move(flags));
                        else return fail("layer must be actual or offset");
                    }
                    return changed?Server::result("ok"):Server::result("already_satisfied");
                }
                return server.executeTool(command,a);
            };
            if(name=="editor_batch")
            {
                const auto commands=args["commands"];
                if(!commands.isArray()||commands.size()<1||commands.size()>128)return fail("commands requires 1..128 entries");
                for(const auto& c:*commands.getArray())
                {
                    const auto command=str(c,"name");auto a=c["arguments"].clone();
                    if(!in(command,batchNames))return fail("Command not allowed in atomic batch: "+command);
                    if(a.hasProperty("expected_revision")||a.hasProperty("session_id")||a.hasProperty("document_id"))return fail("Pass document, revision and session only on the batch itself");
                    put(a,"expected_revision",(juce::int64)draft->revisionNumber());
                    if(const auto e=validate(command,a);e.isNotEmpty())return fail(e);
                    const auto r=one(command,a);if((bool)r["isError"])return r;
                }
                return Server::result("Batch applied as one Undo");
            }
            return one(name,args);
        };
        auto apply=[this,draft,before,revision,name,args,replacing](juce::var result) -> juce::var {
            if((bool)result["isError"])return result;
            if(name=="hamood_analyse_audio" && project.revisionNumber()!=revision)return fail("STALE_REVISION: audio cached, but project changed; query hamood_audio_context again");
            const bool changed=draft->contentFingerprint()!=before;
            if((changed||replacing)&&project.revisionNumber()!=revision)return fail("STALE_REVISION: document changed during processing; draft discarded");
            if(replacing)project.resetDocument(draft->snapshot());
            else if(changed)project.replace(draft->snapshot());
            if(replacing)
            {
                discardProjectRecovery();
                audio.stop();audio.setPosition(0);audio.setUtauRenderNoteSelection({});pianoRoll.clearNoteSelection();selectedTrackId.clear();selectedClipId.clear();selectedNoteId.clear();
                pianoRoll.setFocusedTrack({});pianoRoll.setFocusedClip({});
                const juce::File file(str(args,"path"));
                currentProjectFile=name=="project_open"&&file.hasFileExtension("hjpx;hspx")?file:juce::File();
                backend::DiffSingerRenderer::openProjectCache(currentProjectFile);liveMcpDocumentChanged();
                if(currentProjectFile!=juce::File()||name=="project_new")markCurrentSaved();
                else {savedPoint={};savedProjectRevision=0;}
                if(currentProjectFile!=juce::File())addRecentProject(currentProjectFile);
            }
            for(const auto* key:{"path","audio_path","oto_path","voicebank_path","voicebank_directory"})if(str(args,key).isNotEmpty())
            {const juce::File f(str(args,key));mcp->server->allowFile(f);mcp->roots.addIfNotAlreadyThere((f.isDirectory()?f:f.getParentDirectory()).getFullPathName());}
            put(result,"revision",(juce::int64)project.revisionNumber());put(result,"changed",changed);return result;
        };
        if(!background)return apply(execute());
        if(std::count_if(mcp->jobs.begin(),mcp->jobs.end(),[](const auto& j){return j->state=="running";})>=4)return fail("Too many pending jobs; wait or cancel first");
        auto j=mcp->add(name,revision,args);j->cancel=commandCancel;const auto state=mcp;const auto document=mcp->document;
        j->documentSerial=serial;j->track=focusedTrack;j->selection=selection;
        const juce::Component::SafePointer<MainComponent> safe(this);
        juce::Thread::launch([safe,state,j,document,execute,apply] {
            juce::var result;
            try {result=execute();} catch(const std::exception& e){result=fail(e.what());}catch(...){result=fail("Background command failed");}
            juce::MessageManager::callAsync([safe,state,j,document,result,apply] {
                if(safe==nullptr||!state->alive)return;
                if(j->kind=="ds_query_phonemes"||j->kind=="ds_capabilities")safe->checkLiveDsJobs();
                if(j->state!="running")return;
                if(j->cancel->load()){j->state="cancelled";j->result=fail("Cancelled; draft not applied");return;}
                if(state->document!=document||j->documentSerial!=safe->project.documentIdentity()){
                    j->state="failed";j->result=fail("DOCUMENT_CHANGED: draft discarded");return;
                }
                j->result=apply(result);j->state=(bool)j->result["isError"]?"failed":"completed";
            });
        });return accepted(j);
    };
    put(reply,"result",perform());return reply;
}
}
