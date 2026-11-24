# 实际接口声明清单（自动生成）

核对日期：2026-11-06。配套解读：[功能主入口与架构审计](AI_INTERFACE_ARCHITECTURE.md)。

下列 28 个编辑器边界类按实际声明列出公开方法。引擎的进程和帧接口见配套架构审计。不把 private 函数、UI 回调、纯计算辅助函数或每个第三方函数算作产品接口。重载各列一行；诊断接口单独标记。源码行号为生成时位置。

生成命令：`python tools/generate-interface-reference.py`。词法提取不是 C++ 编译器，不能用条目数证明所有业务路径正确；新增边界类时需更新脚本 HEADERS。

## ProjectModel（205 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `ProjectModel()` | 生命周期 | [ProjectModel.h:989](../juce/src/ProjectModel.h#L989) |
| `ProjectData snapshot() const` | 业务／适配 | [ProjectModel.h:991](../juce/src/ProjectModel.h#L991) |
| `std::uint64_t revisionNumber() const` | 业务／适配 | [ProjectModel.h:992](../juce/src/ProjectModel.h#L992) |
| `void replace(ProjectData replacement)` | 业务／适配 | [ProjectModel.h:993](../juce/src/ProjectModel.h#L993) |
| `void resetDocument(ProjectData replacement = {})` | 业务／适配 | [ProjectModel.h:995](../juce/src/ProjectModel.h#L995) |
| `void clear()` | 业务／适配 | [ProjectModel.h:996](../juce/src/ProjectModel.h#L996) |
| `void setAssetManagerVisible(bool visible)` | 业务／适配 | [ProjectModel.h:998](../juce/src/ProjectModel.h#L998) |
| `void setLastActiveTrack(const juce::String& id)` | 业务／适配 | [ProjectModel.h:1000](../juce/src/ProjectModel.h#L1000) |
| `void setTrackEditorView(const juce::String& id, TrackEditorView view, const juce::String& documentSession)` | 业务／适配 | [ProjectModel.h:1001](../juce/src/ProjectModel.h#L1001) |
| `void setMaterialBrowserState(const juce::String& state)` | 业务／适配 | [ProjectModel.h:1002](../juce/src/ProjectModel.h#L1002) |
| `bool setHamoodState(const juce::String& state, juce::String& error)` | 业务／适配 | [ProjectModel.h:1003](../juce/src/ProjectModel.h#L1003) |
| `bool undo()` | 业务／适配 | [ProjectModel.h:1004](../juce/src/ProjectModel.h#L1004) |
| `bool redo()` | 业务／适配 | [ProjectModel.h:1005](../juce/src/ProjectModel.h#L1005) |
| `bool canUndo() const` | 业务／适配 | [ProjectModel.h:1006](../juce/src/ProjectModel.h#L1006) |
| `bool canRedo() const` | 业务／适配 | [ProjectModel.h:1007](../juce/src/ProjectModel.h#L1007) |
| `juce::String addAudioFile(const juce::File& file, double durationSeconds, double startSeconds = 0.0, const juce::String& targetTrackId = {}, const VoicebankOtoEntry* oto = nullptr, UtauMode otoMode = UtauMode::classic)` | 业务／适配 | [ProjectModel.h:1009](../juce/src/ProjectModel.h#L1009) |
| `juce::String addMaterialPronunciations( const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const std::vector<juce::String>& selectedRegionIds, double absoluteStart, const juce::String& targetTrackId, juce::String& error, const juce::String& chosenAlias = {})` | 业务／适配 | [ProjectModel.h:1021](../juce/src/ProjectModel.h#L1021) |
| `juce::String addTypedTrack(TrackType type = TrackType::hachi, const juce::String& name = {})` | 业务／适配 | [ProjectModel.h:1026](../juce/src/ProjectModel.h#L1026) |
| `juce::String addTrack(const juce::String& name, bool compose = true, bool referenceOnly = false, bool accompaniment = false, TrackType type = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1028](../juce/src/ProjectModel.h#L1028) |
| `void setTrackReferenceOnly(const juce::String& trackId, bool referenceOnly)` | 业务／适配 | [ProjectModel.h:1031](../juce/src/ProjectModel.h#L1031) |
| `void setTrackName(const juce::String& trackId, const juce::String& name)` | 业务／适配 | [ProjectModel.h:1032](../juce/src/ProjectModel.h#L1032) |
| `bool setClipNotesIfEmpty(const juce::String& clipId, std::vector<NoteData> notes)` | 业务／适配 | [ProjectModel.h:1033](../juce/src/ProjectModel.h#L1033) |
| `std::size_t markNativeUnpitchedRegions(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1034](../juce/src/ProjectModel.h#L1034) |
| `bool setNativeTrimSourceAnalysis(const juce::File& file, const std::vector<NoteData>& sourceNotes, const juce::String& expectedSourceFingerprint = {})` | 业务／适配 | [ProjectModel.h:1035](../juce/src/ProjectModel.h#L1035) |
| `bool setClipAudioAnalysis(const juce::String& clipId, std::vector<NoteData> notes, const ClipData& importedClip = ClipData{})` | 业务／适配 | [ProjectModel.h:1037](../juce/src/ProjectModel.h#L1037) |
| `bool addMidiFile(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1039](../juce/src/ProjectModel.h#L1039) |
| `static std::vector<MidiTrackChoice> midiTrackChoices(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1049](../juce/src/ProjectModel.h#L1049) |
| `juce::String addMidiTrack(const juce::File& file, int trackIndex, juce::String& error, const juce::String& targetTrackId = {}, double startSeconds = 0.0)` | 业务／适配 | [ProjectModel.h:1058](../juce/src/ProjectModel.h#L1058) |
| `static bool writeMidiFile(const ProjectData& data, const juce::File& file, juce::String& error, const juce::String& trackId = {}, bool includeMuted = false)` | 业务／适配 | [ProjectModel.h:1067](../juce/src/ProjectModel.h#L1067) |
| `bool addUstFile(const juce::File& file, juce::String& error, juce::StringArray& warnings, UstImportMode mode = UstImportMode::addTrack, juce::String* importedTrackId = nullptr, int encoding = 0, TrackType destinationType = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1085](../juce/src/ProjectModel.h#L1085) |
| `bool exportUst(const juce::File& file, const juce::String& trackId, juce::String& error, juce::StringArray& warnings, int encoding = 0) const` | 业务／适配 | [ProjectModel.h:1090](../juce/src/ProjectModel.h#L1090) |
| `void setTempo(double bpm, int numerator, int denominator = 4)` | 业务／适配 | [ProjectModel.h:1092](../juce/src/ProjectModel.h#L1092) |
| `void setTempoChange(double quarterPosition, double bpm, bool synchronizeNotes = true)` | 业务／适配 | [ProjectModel.h:1095](../juce/src/ProjectModel.h#L1095) |
| `juce::int64 contentFingerprint() const` | 业务／适配 | [ProjectModel.h:1099](../juce/src/ProjectModel.h#L1099) |
| `static juce::String registrationMusicSourceFingerprint(const ProjectData&)` | 业务／适配 | [ProjectModel.h:1101](../juce/src/ProjectModel.h#L1101) |
| `bool adoptRegisteredMaterialBindings(std::uint64_t expectedRevision, const juce::String& expectedFingerprint, const std::vector<ProjectMaterialRegistrationOwnerBinding>& owners, const std::vector<ProjectMaterialRegistrationNoteBinding>& notes, juce::String& error)` | 业务／适配 | [ProjectModel.h:1102](../juce/src/ProjectModel.h#L1102) |
| `void setGridDivision(const juce::String& division)` | 业务／适配 | [ProjectModel.h:1107](../juce/src/ProjectModel.h#L1107) |
| `void setNoteEditDivision(int division)` | 业务／适配 | [ProjectModel.h:1108](../juce/src/ProjectModel.h#L1108) |
| `void setBaseScale(const juce::String& scale)` | 业务／适配 | [ProjectModel.h:1109](../juce/src/ProjectModel.h#L1109) |
| `void setTrackCompose(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1110](../juce/src/ProjectModel.h#L1110) |
| `void setTrackMuted(const juce::String& trackId, bool muted)` | 业务／适配 | [ProjectModel.h:1111](../juce/src/ProjectModel.h#L1111) |
| `void setTrackSolo(const juce::String& trackId, bool solo)` | 业务／适配 | [ProjectModel.h:1112](../juce/src/ProjectModel.h#L1112) |
| `void setTrackVolume(const juce::String& trackId, float volume)` | 业务／适配 | [ProjectModel.h:1113](../juce/src/ProjectModel.h#L1113) |
| `void setClipGainEnvelope(const juce::String& clipId, std::vector<GainEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1114](../juce/src/ProjectModel.h#L1114) |
| `void setTrackPan(const juce::String& trackId, float pan)` | 业务／适配 | [ProjectModel.h:1115](../juce/src/ProjectModel.h#L1115) |
| `void setTrackSmoothOverlaps(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1116](../juce/src/ProjectModel.h#L1116) |
| `void setTrackNormalizeVolume(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1117](../juce/src/ProjectModel.h#L1117) |
| `void setTrackNsfSmoothPitchTransitions(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1118](../juce/src/ProjectModel.h#L1118) |
| `bool setNativeVirtualConnection(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error)` | 业务／适配 | [ProjectModel.h:1119](../juce/src/ProjectModel.h#L1119) |
| `bool removeNativeVirtualConnection(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1120](../juce/src/ProjectModel.h#L1120) |
| `void setTrackNsfNoiseProtection(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1121](../juce/src/ProjectModel.h#L1121) |
| `void setTrackVoicebankDirectory(const juce::String& trackId, const juce::File& directory)` | 业务／适配 | [ProjectModel.h:1122](../juce/src/ProjectModel.h#L1122) |
| `void setTrackUtauConsonantVelocity(const juce::String& trackId, int velocity)` | 业务／适配 | [ProjectModel.h:1124](../juce/src/ProjectModel.h#L1124) |
| `void setTrackUtauGlobalFlags(const juce::String& trackId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1125](../juce/src/ProjectModel.h#L1125) |
| `void setUtauMode(UtauMode mode)` | 业务／适配 | [ProjectModel.h:1126](../juce/src/ProjectModel.h#L1126) |
| `void setTrackUtauMode(const juce::String& trackId, UtauMode mode)` | 业务／适配 | [ProjectModel.h:1127](../juce/src/ProjectModel.h#L1127) |
| `void setTrackChineseCvvc(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1128](../juce/src/ProjectModel.h#L1128) |
| `void setTrackPianoPreview(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1129](../juce/src/ProjectModel.h#L1129) |
| `void setTrackCvvcCurveCrossfade(const juce::String& trackId, bool curved)` | 业务／适配 | [ProjectModel.h:1130](../juce/src/ProjectModel.h#L1130) |
| `void setTrackOutputEngine(const juce::String& trackId, UtauOutputEngine engine, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 业务／适配 | [ProjectModel.h:1131](../juce/src/ProjectModel.h#L1131) |
| `void setNotesVibrato(const std::vector<juce::String>& noteIds, const NoteData& parameters, bool enabled, std::optional<bool> realLine = std::nullopt)` | 业务／适配 | [ProjectModel.h:1133](../juce/src/ProjectModel.h#L1133) |
| `void setNotesVibratoRealLine(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1136](../juce/src/ProjectModel.h#L1136) |
| `bool bakeNoteVibratoIntoPitch(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1140](../juce/src/ProjectModel.h#L1140) |
| `void setNotesUtauSplice(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1141](../juce/src/ProjectModel.h#L1141) |
| `bool setPointCurves(std::vector<PointCurveEdit> edits, std::uint64_t expectedRevision, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1168](../juce/src/ProjectModel.h#L1168) |
| `bool previewPointCurves(const std::vector<PointCurveEdit>& edits, std::uint64_t expectedRevision, PointCurvePlanPreview&, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1170](../juce/src/ProjectModel.h#L1170) |
| `bool resetCvvcBoundaries(const std::vector<juce::String>& noteIds, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1173](../juce/src/ProjectModel.h#L1173) |
| `bool setCvvcBoundary(const juce::String& noteId, int rightPart, double position, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1174](../juce/src/ProjectModel.h#L1174) |
| `bool setCvvcEnvelopes(std::vector<CvvcEnvelopeEdit>, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1175](../juce/src/ProjectModel.h#L1175) |
| `bool setCvvcEnvelope(const juce::String& noteId, int part, const juce::String& flag, backend::CvvcEnvelopeCurve points, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1176](../juce/src/ProjectModel.h#L1176) |
| `void setNotesUtauFlagCurveEnabled(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1178](../juce/src/ProjectModel.h#L1178) |
| `bool resetNotesUtauFlagCurves(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1185](../juce/src/ProjectModel.h#L1185) |
| `bool resetNotesUtauFlagCurve(const std::vector<juce::String>& noteIds, const juce::String& flag)` | 业务／适配 | [ProjectModel.h:1187](../juce/src/ProjectModel.h#L1187) |
| `bool setNoteUtauFlagCurves(const juce::String& flag, const std::map<juce::String, std::vector<FlagCurvePoint>>& edits, std::optional<std::uint64_t> expectedRevision = std::nullopt, bool enabledOnly = true)` | 业务／适配 | [ProjectModel.h:1191](../juce/src/ProjectModel.h#L1191) |
| `bool setNoteUtauFlagCurve(const juce::String& noteId, const juce::String& flag, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1194](../juce/src/ProjectModel.h#L1194) |
| `void setNotesRegionFlags(const std::vector<juce::String>& noteIds, bool split, const juce::String& first, const juce::String& second, const juce::String& third, const juce::String& fourth)` | 业务／适配 | [ProjectModel.h:1196](../juce/src/ProjectModel.h#L1196) |
| `void setNotesUtauJieSplitCleared(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1200](../juce/src/ProjectModel.h#L1200) |
| `void setNotesUtauJieSplit(const std::vector<juce::String>& noteIds, double first, double second, double third)` | 业务／适配 | [ProjectModel.h:1201](../juce/src/ProjectModel.h#L1201) |
| `void clearNotesUtauJieSplit(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1203](../juce/src/ProjectModel.h#L1203) |
| `void setTrackEditingType(const juce::String& trackId, TrackType type, std::optional<PitchAlgorithm> algorithm = {}, std::optional<UtauMode> mode = {})` | 业务／适配 | [ProjectModel.h:1204](../juce/src/ProjectModel.h#L1204) |
| `void setTrackPitchAlgorithm(const juce::String& trackId, PitchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1206](../juce/src/ProjectModel.h#L1206) |
| `void setTrackStretchAlgorithm(const juce::String& trackId, StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1207](../juce/src/ProjectModel.h#L1207) |
| `void setPitchAlgorithm(PitchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1208](../juce/src/ProjectModel.h#L1208) |
| `void setStretchAlgorithm(StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1209](../juce/src/ProjectModel.h#L1209) |
| `void setTrackRenderOrder(const juce::String& trackId, RenderOrder order, std::optional<bool> mergeContiguous = {})` | 业务／适配 | [ProjectModel.h:1210](../juce/src/ProjectModel.h#L1210) |
| `void setRenderOrder(RenderOrder order)` | 业务／适配 | [ProjectModel.h:1212](../juce/src/ProjectModel.h#L1212) |
| `void moveClip(const juce::String& clipId, double startSeconds)` | 业务／适配 | [ProjectModel.h:1213](../juce/src/ProjectModel.h#L1213) |
| `bool canSplitClip(const juce::String& clipId, double absoluteSeconds) const` | 业务／适配 | [ProjectModel.h:1214](../juce/src/ProjectModel.h#L1214) |
| `juce::String splitClip(const juce::String& clipId, double absoluteSeconds)` | 业务／适配 | [ProjectModel.h:1217](../juce/src/ProjectModel.h#L1217) |
| `juce::String duplicateClip(const juce::String& clipId, double startSeconds = -1.0, const juce::String& targetTrackId = {})` | 业务／适配 | [ProjectModel.h:1218](../juce/src/ProjectModel.h#L1218) |
| `void resizeClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1221](../juce/src/ProjectModel.h#L1221) |
| `bool trimClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1223](../juce/src/ProjectModel.h#L1223) |
| `bool setClipEditableLength(const juce::String& clipId, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1224](../juce/src/ProjectModel.h#L1224) |
| `void setClipGain(const juce::String& clipId, float gain)` | 业务／适配 | [ProjectModel.h:1225](../juce/src/ProjectModel.h#L1225) |
| `void setClipFades(const juce::String& clipId, double fadeInSeconds, double fadeOutSeconds)` | 业务／适配 | [ProjectModel.h:1226](../juce/src/ProjectModel.h#L1226) |
| `bool setNativeCrossfade(const juce::String& trackId, NativeCrossfadeSetting setting, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1228](../juce/src/ProjectModel.h#L1228) |
| `void setClipMuted(const juce::String& clipId, bool muted)` | 业务／适配 | [ProjectModel.h:1230](../juce/src/ProjectModel.h#L1230) |
| `void setClipNoteHints(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1231](../juce/src/ProjectModel.h#L1231) |
| `void setClipNormalDisplay(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1232](../juce/src/ProjectModel.h#L1232) |
| `void removeClip(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1233](../juce/src/ProjectModel.h#L1233) |
| `void removeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1234](../juce/src/ProjectModel.h#L1234) |
| `bool canMergeClips(const std::vector<juce::String>& clipIds) const` | 业务／适配 | [ProjectModel.h:1235](../juce/src/ProjectModel.h#L1235) |
| `juce::String mergeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1236](../juce/src/ProjectModel.h#L1236) |
| `void moveClips(const std::vector<juce::String>& clipIds, double deltaSeconds, int trackDelta = 0)` | 业务／适配 | [ProjectModel.h:1237](../juce/src/ProjectModel.h#L1237) |
| `void removeTrack(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1238](../juce/src/ProjectModel.h#L1238) |
| `bool moveTrackBefore(const juce::String& trackId, const juce::String& beforeTrackId)` | 业务／适配 | [ProjectModel.h:1240](../juce/src/ProjectModel.h#L1240) |
| `void transposeNote(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1241](../juce/src/ProjectModel.h#L1241) |
| `void transposeNotes(const std::vector<juce::String>& noteIds, float semitones)` | 业务／适配 | [ProjectModel.h:1242](../juce/src/ProjectModel.h#L1242) |
| `bool moveUtauNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1246](../juce/src/ProjectModel.h#L1246) |
| `bool moveNativeNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1250](../juce/src/ProjectModel.h#L1250) |
| `bool trimNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1252](../juce/src/ProjectModel.h#L1252) |
| `bool resizeNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1253](../juce/src/ProjectModel.h#L1253) |
| `bool stretchNativeNoteBoundary(const juce::String& leftId, const juce::String& rightId, double deltaSeconds, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1254](../juce/src/ProjectModel.h#L1254) |
| `bool alignNotePreutteranceToGrid(const juce::String& noteId, double quarterStep, juce::String& error)` | 业务／适配 | [ProjectModel.h:1258](../juce/src/ProjectModel.h#L1258) |
| `void setNotesMidi(const std::vector<juce::String>& noteIds, float midiNote)` | 业务／适配 | [ProjectModel.h:1259](../juce/src/ProjectModel.h#L1259) |
| `void averageNotesMidi(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1260](../juce/src/ProjectModel.h#L1260) |
| `void quantizeNotesMidi(const std::vector<juce::String>& noteIds, float stepSemitones = 1.0f)` | 业务／适配 | [ProjectModel.h:1261](../juce/src/ProjectModel.h#L1261) |
| `std::vector<juce::String> notesOverlapping( const juce::String& clipId, double fromSeconds, double toSeconds) const` | 业务／适配 | [ProjectModel.h:1265](../juce/src/ProjectModel.h#L1265) |
| `std::vector<juce::String> insertNotes( const juce::String& clipId, const std::vector<NoteData>& noteTemplates, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1267](../juce/src/ProjectModel.h#L1267) |
| `std::vector<juce::String> insertNativeAudioClips( const juce::String& trackId, const std::vector<ClipData>& templates, const std::vector<NativeConnection>& connections, double atSeconds)` | 业务／适配 | [ProjectModel.h:1270](../juce/src/ProjectModel.h#L1270) |
| `std::vector<juce::String> duplicateNotes( const std::vector<juce::String>& noteIds, const juce::String& targetClipId, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1273](../juce/src/ProjectModel.h#L1273) |
| `void resizeNote(const juce::String& noteId, double newStart, double newDuration)` | 业务／适配 | [ProjectModel.h:1276](../juce/src/ProjectModel.h#L1276) |
| `juce::String splitNote(const juce::String& noteId, double localSeconds)` | 业务／适配 | [ProjectModel.h:1277](../juce/src/ProjectModel.h#L1277) |
| `juce::String mergeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1279](../juce/src/ProjectModel.h#L1279) |
| `bool canJoinNativeNotes(const juce::String&,const juce::String&) const` | 业务／适配 | [ProjectModel.h:1280](../juce/src/ProjectModel.h#L1280) |
| `juce::String joinNativeNotes(const juce::String&,const juce::String&)` | 业务／适配 | [ProjectModel.h:1281](../juce/src/ProjectModel.h#L1281) |
| `void setNotesConnection(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1284](../juce/src/ProjectModel.h#L1284) |
| `bool setNotesPortamento(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error, double durationSeconds = 0.1)` | 业务／适配 | [ProjectModel.h:1287](../juce/src/ProjectModel.h#L1287) |
| `bool setConnectionPitchCurve(const juce::String& connectionId, std::vector<PitchCurveEditPoint> absolutePoints, juce::String& error)` | 业务／适配 | [ProjectModel.h:1293](../juce/src/ProjectModel.h#L1293) |
| `bool setConnectionPitchPoint(const juce::String& connectionId, int pointIndex, PitchCurveEditPoint absolutePoint, juce::String& error)` | 业务／适配 | [ProjectModel.h:1295](../juce/src/ProjectModel.h#L1295) |
| `bool disconnectNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1297](../juce/src/ProjectModel.h#L1297) |
| `bool linkNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1298](../juce/src/ProjectModel.h#L1298) |
| `bool setNativeAudioOverlap(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1299](../juce/src/ProjectModel.h#L1299) |
| `juce::String insertPrefixNote(const juce::String& noteId, double targetOverlapSeconds)` | 业务／适配 | [ProjectModel.h:1304](../juce/src/ProjectModel.h#L1304) |
| `void setNoteModulation(const juce::String& noteId, float modulation)` | 业务／适配 | [ProjectModel.h:1306](../juce/src/ProjectModel.h#L1306) |
| `void setNoteDrift(const juce::String& noteId, float drift)` | 业务／适配 | [ProjectModel.h:1307](../juce/src/ProjectModel.h#L1307) |
| `void setNoteTension(const juce::String& noteId, float tension)` | 业务／适配 | [ProjectModel.h:1308](../juce/src/ProjectModel.h#L1308) |
| `void setNoteBreath(const juce::String& noteId, float breath)` | 业务／适配 | [ProjectModel.h:1309](../juce/src/ProjectModel.h#L1309) |
| `void setNoteFormant(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1310](../juce/src/ProjectModel.h#L1310) |
| `void setNoteGain(const juce::String& noteId, float gain)` | 业务／适配 | [ProjectModel.h:1311](../juce/src/ProjectModel.h#L1311) |
| `bool setNoteGains(const std::map<juce::String, float>& gains, std::optional<std::uint64_t> expectedRevision = {})` | 业务／适配 | [ProjectModel.h:1312](../juce/src/ProjectModel.h#L1312) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode)` | 业务／适配 | [ProjectModel.h:1314](../juce/src/ProjectModel.h#L1314) |
| `bool setNotesNativeEnvelope(const std::vector<juce::String>& noteIds, const backend::NativeEnvelopeSettings& settings)` | 业务／适配 | [ProjectModel.h:1315](../juce/src/ProjectModel.h#L1315) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode, const backend::TailFadeSettings& settings)` | 业务／适配 | [ProjectModel.h:1316](../juce/src/ProjectModel.h#L1316) |
| `void setNotesAmplitudeEnvelopeBase(const std::vector<juce::String>& noteIds, float basePercent)` | 业务／适配 | [ProjectModel.h:1318](../juce/src/ProjectModel.h#L1318) |
| `void setNoteAttack(const juce::String& noteId, double consonantSeconds, float attackSpeed)` | 业务／适配 | [ProjectModel.h:1320](../juce/src/ProjectModel.h#L1320) |
| `void setNoteAttackSpeed(const juce::String& noteId, float attackSpeed)` | 业务／适配 | [ProjectModel.h:1321](../juce/src/ProjectModel.h#L1321) |
| `void setNoteLabel(const juce::String& noteId, const juce::String& label)` | 业务／适配 | [ProjectModel.h:1322](../juce/src/ProjectModel.h#L1322) |
| `int convertTrackLyricsToPinyin(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1326](../juce/src/ProjectModel.h#L1326) |
| `void setNoteLabels(const std::vector<std::pair<juce::String, juce::String>>& labels)` | 业务／适配 | [ProjectModel.h:1330](../juce/src/ProjectModel.h#L1330) |
| `void setNoteUtauFlags(const juce::String& noteId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1334](../juce/src/ProjectModel.h#L1334) |
| `bool setNotesNativeWcsFlags(const std::vector<juce::String>& noteIds, const juce::String& flags, juce::String& error)` | 业务／适配 | [ProjectModel.h:1335](../juce/src/ProjectModel.h#L1335) |
| `bool setNotesNativeWcsControls(const std::vector<juce::String>& ids, std::optional<PitchAlgorithm> kernel, const std::optional<juce::String>& flags, juce::String& error)` | 业务／适配 | [ProjectModel.h:1336](../juce/src/ProjectModel.h#L1336) |
| `void setNotesUtauFlags(const std::vector<juce::String>& noteIds, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1338](../juce/src/ProjectModel.h#L1338) |
| `void setNotesUtauConsonantVelocity(const std::vector<juce::String>& noteIds, int velocity)` | 业务／适配 | [ProjectModel.h:1340](../juce/src/ProjectModel.h#L1340) |
| `void setNoteUtauOto(const juce::String& noteId, const backend::UtauOtoOverride& oto)` | 业务／适配 | [ProjectModel.h:1367](../juce/src/ProjectModel.h#L1367) |
| `bool setNoteUtauOtoChecked(const juce::String& noteId, std::uint64_t expectedRevision, const backend::UtauOtoOverride& value, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1370](../juce/src/ProjectModel.h#L1370) |
| `void clearNotesUtauOto(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1375](../juce/src/ProjectModel.h#L1375) |
| `void setNotesUtauStp(const std::vector<juce::String>& noteIds, double seconds)` | 业务／适配 | [ProjectModel.h:1377](../juce/src/ProjectModel.h#L1377) |
| `void setNoteUtauTimingOverrides(const juce::String& noteId, bool enabled, double preutteranceSeconds, double overlapSeconds)` | 业务／适配 | [ProjectModel.h:1378](../juce/src/ProjectModel.h#L1378) |
| `void setNoteRobustPitchCurve(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:1381](../juce/src/ProjectModel.h#L1381) |
| `bool rememberDiffSingerParameters(const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1382](../juce/src/ProjectModel.h#L1382) |
| `bool applyDiffSingerParameters(std::uint64_t expectedRevision, const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1383](../juce/src/ProjectModel.h#L1383) |
| `bool setDiffSingerParameterCurve(const juce::String& id, const juce::String& key, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1385](../juce/src/ProjectModel.h#L1385) |
| `bool setDiffSingerPitchOffset(const juce::String& noteId, std::vector<PitchCurveEditPoint> points)` | 业务／适配 | [ProjectModel.h:1387](../juce/src/ProjectModel.h#L1387) |
| `bool setNotePitchCurve(const juce::String& noteId, std::vector<PitchCurveEditPoint> points, bool storeControlPoints = false, bool authorPitchSupport = false)` | 业务／适配 | [ProjectModel.h:1389](../juce/src/ProjectModel.h#L1389) |
| `bool applyDiffSingerTiming(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, juce::String>>& timings)` | 业务／适配 | [ProjectModel.h:1392](../juce/src/ProjectModel.h#L1392) |
| `bool applyDiffSingerPronunciation(std::uint64_t expectedRevision, const juce::String& trackId, const std::vector<std::pair<juce::String, juce::String>>& readings, const juce::String& dictionary)` | 业务／适配 | [ProjectModel.h:1394](../juce/src/ProjectModel.h#L1394) |
| `bool restoreDiffSingerPitchPoint(std::uint64_t expectedRevision, const juce::String& noteId, const std::vector<PitchCurveEditPoint>& displayedPoints, int index)` | 业务／适配 | [ProjectModel.h:1396](../juce/src/ProjectModel.h#L1396) |
| `bool applyDiffSingerPitch(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, std::vector<PitchCurveEditPoint>>>& curves, bool preserveOutsideNoteHandles = false)` | 业务／适配 | [ProjectModel.h:1398](../juce/src/ProjectModel.h#L1398) |
| `void setDiffSingerOptions(const juce::String& trackId, const juce::String& language, const juce::String& speaker)` | 业务／适配 | [ProjectModel.h:1401](../juce/src/ProjectModel.h#L1401) |
| `bool setNoteAmplitudeEnvelope(const juce::String& noteId, std::vector<AmplitudeEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1403](../juce/src/ProjectModel.h#L1403) |
| `int crossfadeNotes(std::vector<CrossfadeSpan> spans, std::uint64_t expectedRevision, bool curved = false)` | 业务／适配 | [ProjectModel.h:1415](../juce/src/ProjectModel.h#L1415) |
| `bool rememberCvvcPhonemes(const std::vector<std::pair<juce::String,juce::String>>& caches, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1416](../juce/src/ProjectModel.h#L1416) |
| `bool setNotesAmplitudeEnvelopes( std::vector<std::pair<juce::String, std::vector<AmplitudeEnvelopePoint>>> envelopes)` | 业务／适配 | [ProjectModel.h:1418](../juce/src/ProjectModel.h#L1418) |
| `static PlannedNote plannedNoteFor(double startSeconds, double requestedSeconds, double clipSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:1444](../juce/src/ProjectModel.h#L1444) |
| `juce::String addClip(const juce::String& trackId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1452](../juce/src/ProjectModel.h#L1452) |
| `bool canAddEmptyTuningClip(const juce::String& trackId, double startSeconds) const` | 业务／适配 | [ProjectModel.h:1454](../juce/src/ProjectModel.h#L1454) |
| `juce::String addEmptyTuningClip(const juce::String& trackId, double startSeconds, double durationSeconds = 10.0)` | 业务／适配 | [ProjectModel.h:1456](../juce/src/ProjectModel.h#L1456) |
| `static std::vector<std::size_t> regionsToImport( const std::vector<RegionSpan>& regions)` | 业务／适配 | [ProjectModel.h:1473](../juce/src/ProjectModel.h#L1473) |
| `bool initializeNativeNotePitch(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1490](../juce/src/ProjectModel.h#L1490) |
| `void flattenNotePitch(const std::vector<juce::String>& noteIds, bool snapNativeToSemitone = false)` | 业务／适配 | [ProjectModel.h:1491](../juce/src/ProjectModel.h#L1491) |
| `bool restoreNativeSourcePitch(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1492](../juce/src/ProjectModel.h#L1492) |
| `static double firstFreeStartFrom(double startSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:1493](../juce/src/ProjectModel.h#L1493) |
| `juce::String addNote(const juce::String& preferredClipId, double absoluteStart, double duration, float midiNote)` | 业务／适配 | [ProjectModel.h:1496](../juce/src/ProjectModel.h#L1496) |
| `juce::String addNoteFrom(const juce::String& preferredClipId, double absoluteFromSeconds, double maximumDuration, float midiNote)` | 业务／适配 | [ProjectModel.h:1504](../juce/src/ProjectModel.h#L1504) |
| `void removeNote(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1507](../juce/src/ProjectModel.h#L1507) |
| `void removeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1508](../juce/src/ProjectModel.h#L1508) |
| `void removeNotesRippling(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1512](../juce/src/ProjectModel.h#L1512) |
| `void insertGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:1516](../juce/src/ProjectModel.h#L1516) |
| `void closeGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:1519](../juce/src/ProjectModel.h#L1519) |
| `void toggleNoteConnection(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1520](../juce/src/ProjectModel.h#L1520) |
| `MaterialUpdateReport applySourceSettingsWithReport( const juce::File& source, const std::vector<SampleRegionSetting>& rows, bool apply = true)` | 业务／适配 | [ProjectModel.h:1541](../juce/src/ProjectModel.h#L1541) |
| `void applySourceSettings(const juce::File& source, const std::vector<SampleRegionSetting>& rows)` | 业务／适配 | [ProjectModel.h:1544](../juce/src/ProjectModel.h#L1544) |
| `void setNoteMaterialLocalOverride(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:1546](../juce/src/ProjectModel.h#L1546) |
| `bool getNoteMaterialLocalBinding(const juce::String& noteId, NoteMaterialLocalBinding&, SampleRegionSetting& row, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1558](../juce/src/ProjectModel.h#L1558) |
| `bool applyNoteMaterialLocalRow(const NoteMaterialLocalBinding&, const SampleRegionSetting&, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1560](../juce/src/ProjectModel.h#L1560) |
| `bool restoreNoteMaterialLocalRow(const NoteMaterialLocalBinding&, SampleRegionSetting& restored, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1562](../juce/src/ProjectModel.h#L1562) |
| `static bool makeClassicNoteMaterialOto(const SampleRegionSetting&, backend::UtauOtoOverride&, juce::String& error)` | 业务／适配 | [ProjectModel.h:1565](../juce/src/ProjectModel.h#L1565) |
| `MaterialSourceReplacementReport replaceNoteMaterialSource( const juce::String& noteId, const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const juce::String& audioId, const juce::String& regionId, const juce::String& chosenAlias, juce::String& error, bool apply = true)` | 业务／适配 | [ProjectModel.h:1585](../juce/src/ProjectModel.h#L1585) |
| `std::vector<MaterialSourceBindingTicket> pendingMaterialSourceAnalyses() const` | 业务／适配 | [ProjectModel.h:1590](../juce/src/ProjectModel.h#L1590) |
| `bool completeMaterialSourceAnalysis(const MaterialSourceBindingTicket& ticket, const std::vector<NoteData>& fullFileSourceNotes, juce::String& error)` | 业务／适配 | [ProjectModel.h:1595](../juce/src/ProjectModel.h#L1595) |
| `bool save(const juce::File& file, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1598](../juce/src/ProjectModel.h#L1598) |
| `bool load(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1599](../juce/src/ProjectModel.h#L1599) |
| `static bool saveRecoverySnapshot(ProjectData data, const juce::File& recoveryFile, const juce::File& originalFile, juce::String& error)` | 业务／适配 | [ProjectModel.h:1600](../juce/src/ProjectModel.h#L1600) |

## AudioEngine（75 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit AudioEngine(bool initialiseOutputDevice = true)` | 生命周期 | [AudioEngine.h:61](../juce/src/AudioEngine.h#L61) |
| `~AudioEngine() override` | 生命周期 | [AudioEngine.h:62](../juce/src/AudioEngine.h#L62) |
| `void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override` | 业务／适配 | [AudioEngine.h:64](../juce/src/AudioEngine.h#L64) |
| `void releaseResources() override` | 业务／适配 | [AudioEngine.h:65](../juce/src/AudioEngine.h#L65) |
| `void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override` | 业务／适配 | [AudioEngine.h:66](../juce/src/AudioEngine.h#L66) |
| `void syncProject(const ProjectData& project, bool forExport = false, WavExportComponent component = WavExportComponent::full)` | 业务／适配 | [AudioEngine.h:69](../juce/src/AudioEngine.h#L69) |
| `static juce::String componentExportIssue(const ProjectData& project, const juce::File& engine, const juce::String& trackId = {}, const std::vector<juce::String>& noteIds = {}, juce::Range<double> range = {}, const juce::String& auditionTrack = {}, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:71](../juce/src/AudioEngine.h#L71) |
| `void setPlayUntil(double seconds)` | 业务／适配 | [AudioEngine.h:78](../juce/src/AudioEngine.h#L78) |
| `void setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds)` | 业务／适配 | [AudioEngine.h:79](../juce/src/AudioEngine.h#L79) |
| `void setAuditionTrack(const juce::String& trackId)` | 业务／适配 | [AudioEngine.h:83](../juce/src/AudioEngine.h#L83) |
| `static bool trackIsAudible(bool muted, bool solo, bool anySolo, bool referenceOnly, bool beingWorkedOn)` | 业务／适配 | [AudioEngine.h:86](../juce/src/AudioEngine.h#L86) |
| `int selectEveryUtauNote(const ProjectData& project)` | 业务／适配 | [AudioEngine.h:92](../juce/src/AudioEngine.h#L92) |
| `bool selectAllRenderedUtauNotes(const ProjectData& project)` | 业务／适配 | [AudioEngine.h:93](../juce/src/AudioEngine.h#L93) |
| `void setHifiganModelDirectory(const juce::File& directory)` | 业务／适配 | [AudioEngine.h:94](../juce/src/AudioEngine.h#L94) |
| `void setUtauResamplerFile(const juce::File& executable)` | 业务／适配 | [AudioEngine.h:99](../juce/src/AudioEngine.h#L99) |
| `void setUtauOutputDefaults(UtauOutputEngine engine, const juce::File& wavtool)` | 业务／适配 | [AudioEngine.h:100](../juce/src/AudioEngine.h#L100) |
| `UtauOutputEngine currentUtauOutputEngine() const` | 业务／适配 | [AudioEngine.h:101](../juce/src/AudioEngine.h#L101) |
| `juce::File currentUtauWavtoolFile() const` | 业务／适配 | [AudioEngine.h:102](../juce/src/AudioEngine.h#L102) |
| `juce::String outputEngineDisplayName(const TrackData& track) const` | 业务／适配 | [AudioEngine.h:103](../juce/src/AudioEngine.h#L103) |
| `static juce::File bundledUtauResampler( const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:108](../juce/src/AudioEngine.h#L108) |
| `static juce::File resolveUtauResampler( const juce::String& configured, const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:111](../juce/src/AudioEngine.h#L111) |
| `juce::File diagnosticUtauResamplerFile() const` | 诊断 | [AudioEngine.h:118](../juce/src/AudioEngine.h#L118) |
| `juce::File currentUtauResamplerFile() const` | 业务／适配 | [AudioEngine.h:122](../juce/src/AudioEngine.h#L122) |
| `void setInferenceConfiguration(backend::InferenceBackend inference, int deviceIndex)` | 业务／适配 | [AudioEngine.h:126](../juce/src/AudioEngine.h#L126) |
| `std::optional<double> probeDuration(const juce::File& file)` | 业务／适配 | [AudioEngine.h:127](../juce/src/AudioEngine.h#L127) |
| `bool setAuditionFile(const juce::File& file)` | 业务／适配 | [AudioEngine.h:128](../juce/src/AudioEngine.h#L128) |
| `void clearAuditionFile()` | 业务／适配 | [AudioEngine.h:129](../juce/src/AudioEngine.h#L129) |
| `void play()` | 业务／适配 | [AudioEngine.h:131](../juce/src/AudioEngine.h#L131) |
| `void stop()` | 业务／适配 | [AudioEngine.h:132](../juce/src/AudioEngine.h#L132) |
| `void setPosition(double seconds)` | 业务／适配 | [AudioEngine.h:133](../juce/src/AudioEngine.h#L133) |
| `double position() const` | 业务／适配 | [AudioEngine.h:134](../juce/src/AudioEngine.h#L134) |
| `float trackPeak(const juce::String& trackId) const` | 业务／适配 | [AudioEngine.h:135](../juce/src/AudioEngine.h#L135) |
| `std::optional<double> renderProgress() const` | 业务／适配 | [AudioEngine.h:136](../juce/src/AudioEngine.h#L136) |
| `bool playbackNeedsRender(double lookAheadSeconds = 0.75) const` | 业务／适配 | [AudioEngine.h:139](../juce/src/AudioEngine.h#L139) |
| `bool hasPlayableRenderedAudio() const` | 业务／适配 | [AudioEngine.h:140](../juce/src/AudioEngine.h#L140) |
| `bool hasCurrentRenderedAudio() const` | 业务／适配 | [AudioEngine.h:141](../juce/src/AudioEngine.h#L141) |
| `bool rewindToFirstPlayableRenderedAudio(double leadInSeconds = 0.03)` | 业务／适配 | [AudioEngine.h:142](../juce/src/AudioEngine.h#L142) |
| `juce::String activeRenderBackends() const` | 业务／适配 | [AudioEngine.h:143](../juce/src/AudioEngine.h#L143) |
| `juce::String activeRenderWarnings() const` | 业务／适配 | [AudioEngine.h:144](../juce/src/AudioEngine.h#L144) |
| `static juce::StringArray renderCapabilityWarnings( const ProjectData& project, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:150](../juce/src/AudioEngine.h#L150) |
| `static bool clipsJoinAt(const ClipData& clip, const ClipData& neighbour, bool asNext)` | 业务／适配 | [AudioEngine.h:162](../juce/src/AudioEngine.h#L162) |
| `static std::vector<std::vector<const ClipData*>> glideChains( const std::vector<const ClipData*>& orderedClips)` | 业务／适配 | [AudioEngine.h:170](../juce/src/AudioEngine.h#L170) |
| `static backend::Mld5FileRenderRequest mergedRequestFor( const std::vector<const ClipData*>& group, const TrackData& track, const juce::File& hifiganModelDirectory, const backend::OrtExecutionConfig& inference, std::optional<bool> legacyUvCarrier = {}, bool skipSharedPitch = false, const SharedPitchLines* sharedLines = nullptr)` | 业务／适配 | [AudioEngine.h:176](../juce/src/AudioEngine.h#L176) |
| `void setDiagnosticNsfRendering(bool incrementalRender, bool legacyUvCarrier = false, bool skipSharedPitch = false)` | 业务／适配 | [AudioEngine.h:186](../juce/src/AudioEngine.h#L186) |
| `void setDiagnosticUtauTimelinePitch(bool enabled)` | 业务／适配 | [AudioEngine.h:196](../juce/src/AudioEngine.h#L196) |
| `void setDiagnosticUtauOwnPitch(bool enabled)` | 业务／适配 | [AudioEngine.h:197](../juce/src/AudioEngine.h#L197) |
| `void setDiagnosticUtauNominalBridge(bool enabled)` | 业务／适配 | [AudioEngine.h:198](../juce/src/AudioEngine.h#L198) |
| `std::vector<VirtualRenderTrace> diagnosticVirtualTargets() const` | 诊断 | [AudioEngine.h:202](../juce/src/AudioEngine.h#L202) |
| `int diagnosticMergedPhraseCount() const` | 诊断 | [AudioEngine.h:203](../juce/src/AudioEngine.h#L203) |
| `std::uint64_t diagnosticScheduledVirtualRenders() const` | 诊断 | [AudioEngine.h:204](../juce/src/AudioEngine.h#L204) |
| `std::uint64_t diagnosticScheduledNsfUtauRenders() const` | 诊断 | [AudioEngine.h:205](../juce/src/AudioEngine.h#L205) |
| `double diagnosticRenderPriorityPosition() const` | 诊断 | [AudioEngine.h:206](../juce/src/AudioEngine.h#L206) |
| `static std::vector<ProjectedNotePitch> projectTrackNotePitch( const TrackData&, const std::vector<NativeConnection>&)` | 业务／适配 | [AudioEngine.h:222](../juce/src/AudioEngine.h#L222) |
| `static std::vector<float> diagnosticNativeTargetMidi( const ProjectData& project, int trackIndex, int clipIndex)` | 诊断 | [AudioEngine.h:228](../juce/src/AudioEngine.h#L228) |
| `static backend::Mld5FileRenderRequest diagnosticNativeRequest(const ClipData& clip,const TrackData& track)` | 诊断 | [AudioEngine.h:230](../juce/src/AudioEngine.h#L230) |
| `std::shared_ptr<const std::vector<UtauNoteWaveform>> utauNoteWaveforms() const` | 业务／适配 | [AudioEngine.h:236](../juce/src/AudioEngine.h#L236) |
| `void refreshUtauWaveforms()` | 业务／适配 | [AudioEngine.h:242](../juce/src/AudioEngine.h#L242) |
| `void refreshNativeWaveforms()` | 业务／适配 | [AudioEngine.h:243](../juce/src/AudioEngine.h#L243) |
| `std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeClipWaveforms() const` | 业务／适配 | [AudioEngine.h:244](../juce/src/AudioEngine.h#L244) |
| `static std::uint64_t nativeClipWaveformHash(const ClipData&, const TrackData&)` | 业务／适配 | [AudioEngine.h:245](../juce/src/AudioEngine.h#L245) |
| `static std::uint64_t utauNoteRenderHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:251](../juce/src/AudioEngine.h#L251) |
| `static std::uint64_t utauNoteAudioHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:254](../juce/src/AudioEngine.h#L254) |
| `static std::uint64_t utauNotePhonemeHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:255](../juce/src/AudioEngine.h#L255) |
| `static std::uint64_t utauPhonemeMixContextHash(const TrackData& track)` | 业务／适配 | [AudioEngine.h:256](../juce/src/AudioEngine.h#L256) |
| `static std::vector<backend::UtauNoteRenderSpec> diagnosticUtauRequestNotes( const ProjectData& project, const juce::String& clipId, const std::vector<juce::String>& selection = {})` | 诊断 | [AudioEngine.h:260](../juce/src/AudioEngine.h#L260) |
| `static std::vector<backend::UtauNoteRenderSpec> utauRequestNotesForClip( const ProjectData& project, const juce::String& clipId)` | 业务／适配 | [AudioEngine.h:264](../juce/src/AudioEngine.h#L264) |
| `static backend::RequestedVoicebankFamily diagnosticUtauRequestedFamily( const ProjectData& project, const juce::String& clipId)` | 诊断 | [AudioEngine.h:266](../juce/src/AudioEngine.h#L266) |
| `static std::string diagnosticUtauRenderKey( const ProjectData& project, const juce::String& clipId, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 诊断 | [AudioEngine.h:268](../juce/src/AudioEngine.h#L268) |
| `bool exportWav(const juce::File& file, juce::String& error, const juce::String& trackId = {}, double fromSeconds = 0.0, double toSeconds = 0.0, WavExportOptions options = {})` | 业务／适配 | [AudioEngine.h:273](../juce/src/AudioEngine.h#L273) |
| `double playbackSampleRate() const` | 业务／适配 | [AudioEngine.h:277](../juce/src/AudioEngine.h#L277) |
| `bool isPlaying() const` | 业务／适配 | [AudioEngine.h:278](../juce/src/AudioEngine.h#L278) |
| `juce::AudioDeviceManager& devices()` | 业务／适配 | [AudioEngine.h:279](../juce/src/AudioEngine.h#L279) |
| `bool ensureOutputDevice(juce::String& error)` | 业务／适配 | [AudioEngine.h:280](../juce/src/AudioEngine.h#L280) |
| `void restoreDeviceState(juce::PropertiesFile& properties)` | 业务／适配 | [AudioEngine.h:281](../juce/src/AudioEngine.h#L281) |
| `void saveDeviceState(juce::PropertiesFile& properties) const` | 业务／适配 | [AudioEngine.h:282](../juce/src/AudioEngine.h#L282) |

## SampleSettings（36 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File sidecarFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:93](../juce/src/SampleSettings.h#L93) |
| `static juce::File annotationFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:95](../juce/src/SampleSettings.h#L95) |
| `static void setMaterialRoots(const juce::StringArray& roots)` | 业务／适配 | [SampleSettings.h:96](../juce/src/SampleSettings.h#L96) |
| `static juce::StringArray materialRoots()` | 业务／适配 | [SampleSettings.h:97](../juce/src/SampleSettings.h#L97) |
| `static bool hasNativeAnnotation(const juce::File& audio, juce::String* error = nullptr)` | 业务／适配 | [SampleSettings.h:98](../juce/src/SampleSettings.h#L98) |
| `static bool copyAnnotations(const juce::File& source, const juce::File& destination, juce::String& error)` | 业务／适配 | [SampleSettings.h:100](../juce/src/SampleSettings.h#L100) |
| `static std::vector<NativeSegment> nativeSegmentsFor( const SampleRegionSetting& row)` | 业务／适配 | [SampleSettings.h:105](../juce/src/SampleSettings.h#L105) |
| `static std::vector<SampleRegionSetting> loadOrDerive(const juce::File& audio, const ProjectData& project, juce::String* error = nullptr, bool explicitLegacyMigration = false, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:109](../juce/src/SampleSettings.h#L109) |
| `static bool save(const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:114](../juce/src/SampleSettings.h#L114) |
| `static bool convertMelodyneProject(ProjectData& project, juce::StringArray& warnings, bool publishAnnotations = true)` | 业务／适配 | [SampleSettings.h:121](../juce/src/SampleSettings.h#L121) |
| `static bool importOto(const juce::File& oto, const juce::File& audio, double audioDuration, std::vector<SampleRegionSetting>& rows, juce::String& error)` | 业务／适配 | [SampleSettings.h:123](../juce/src/SampleSettings.h#L123) |
| `static bool exportOto(const juce::File& oto, const juce::File& audio, const std::vector<SampleRegionSetting>& rows, double audioDuration, juce::String& error)` | 业务／适配 | [SampleSettings.h:126](../juce/src/SampleSettings.h#L126) |
| `static bool importVoicebank(const juce::File& root, juce::StringArray& audioFiles, int& sidecarsWritten, int& regionsWritten, juce::StringArray& warnings)` | 业务／适配 | [SampleSettings.h:129](../juce/src/SampleSettings.h#L129) |
| `static backend::UtauOtoOverride noteOtoFromEntry(const VoicebankOtoEntry& entry, bool withRegions)` | 业务／适配 | [SampleSettings.h:137](../juce/src/SampleSettings.h#L137) |
| `static VoicebankOtoEntry entryWithNoteOto(VoicebankOtoEntry entry, const backend::UtauOtoOverride& oto)` | 业务／适配 | [SampleSettings.h:154](../juce/src/SampleSettings.h#L154) |
| `static std::vector<VoicebankOtoEntry> loadVoicebankOto( const juce::File& root, juce::StringArray& warnings, bool jieMode = false, bool mouMode = false, const juce::File& onlyOtoFile = {})` | 业务／适配 | [SampleSettings.h:173](../juce/src/SampleSettings.h#L173) |
| `static std::vector<VoicebankOtoEntry> loadAudioOto(const juce::File& audio, const juce::File& root, UtauMode mode, juce::StringArray& warnings)` | 业务／适配 | [SampleSettings.h:178](../juce/src/SampleSettings.h#L178) |
| `static std::optional<ClipData> nativeAudioFromOto(const VoicebankOtoEntry& entry, UtauMode mode, double sourceDurationSeconds)` | 业务／适配 | [SampleSettings.h:181](../juce/src/SampleSettings.h#L181) |
| `static std::uint64_t voicebankFilesRevision()` | 业务／适配 | [SampleSettings.h:187](../juce/src/SampleSettings.h#L187) |
| `static bool updateVoicebankOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:188](../juce/src/SampleSettings.h#L188) |
| `static juce::File jieClassicOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:194](../juce/src/SampleSettings.h#L194) |
| `static bool updateJieVoicebankOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:195](../juce/src/SampleSettings.h#L195) |
| `static bool duplicateVoicebankOtoEntry(const VoicebankOtoEntry& source, const juce::String& newAlias, bool jieMode, juce::String& error)` | 业务／适配 | [SampleSettings.h:200](../juce/src/SampleSettings.h#L200) |
| `static juce::String entryLookupName(const VoicebankOtoEntry& entry)` | 业务／适配 | [SampleSettings.h:208](../juce/src/SampleSettings.h#L208) |
| `static int findEntryForAlias(const std::vector<VoicebankOtoEntry>& entries, const juce::String& alias)` | 业务／适配 | [SampleSettings.h:211](../juce/src/SampleSettings.h#L211) |
| `static juce::File jieOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:213](../juce/src/SampleSettings.h#L213) |
| `static void mergeJieOto(std::vector<VoicebankOtoEntry>& entries)` | 业务／适配 | [SampleSettings.h:215](../juce/src/SampleSettings.h#L215) |
| `static void mergeMouOto(std::vector<VoicebankOtoEntry>& entries)` | 业务／适配 | [SampleSettings.h:218](../juce/src/SampleSettings.h#L218) |
| `static int mouRegionCount(const juce::String& classes)` | 业务／适配 | [SampleSettings.h:221](../juce/src/SampleSettings.h#L221) |
| `static juce::String mouClassesForCount(const juce::String& classes, int count)` | 业务／适配 | [SampleSettings.h:225](../juce/src/SampleSettings.h#L225) |
| `static bool updateMouOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:229](../juce/src/SampleSettings.h#L229) |
| `static bool createMouOto(const juce::File& root, int& written, int& kept, int& merged, juce::String& error)` | 业务／适配 | [SampleSettings.h:241](../juce/src/SampleSettings.h#L241) |
| `static juce::File mouOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:243](../juce/src/SampleSettings.h#L243) |
| `static bool createJieOto(const juce::File& root, int& written, int& kept, juce::String& error)` | 业务／适配 | [SampleSettings.h:246](../juce/src/SampleSettings.h#L246) |
| `static bool createJieOtoFromMou(const juce::File& root, JieFromMouResult& result, juce::String& error)` | 业务／适配 | [SampleSettings.h:251](../juce/src/SampleSettings.h#L251) |
| `static bool updateJieOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:253](../juce/src/SampleSettings.h#L253) |

## AccompanimentTempoTask（8 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit AccompanimentTempoTask(ClipData region, juce::File runtime = {})` | 生命周期 | [AccompanimentTempo.h:12](../juce/src/AccompanimentTempo.h#L12) |
| `~AccompanimentTempoTask() override` | 生命周期 | [AccompanimentTempo.h:13](../juce/src/AccompanimentTempo.h#L13) |
| `void cancel()` | 业务／适配 | [AccompanimentTempo.h:14](../juce/src/AccompanimentTempo.h#L14) |
| `bool finished() const` | 业务／适配 | [AccompanimentTempo.h:15](../juce/src/AccompanimentTempo.h#L15) |
| `int stage() const` | 业务／适配 | [AccompanimentTempo.h:16](../juce/src/AccompanimentTempo.h#L16) |
| `juce::var result() const` | 业务／适配 | [AccompanimentTempo.h:17](../juce/src/AccompanimentTempo.h#L17) |
| `static bool canAnalyse(const ClipData&)` | 业务／适配 | [AccompanimentTempo.h:18](../juce/src/AccompanimentTempo.h#L18) |
| `static juce::File runtimeConfig()` | 业务／适配 | [AccompanimentTempo.h:19](../juce/src/AccompanimentTempo.h#L19) |

## AnalysisService（7 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static AnalysisConfig configFromProperties(const juce::PropertiesFile* properties)` | 业务／适配 | [backend/AnalysisService.h:49](../juce/src/backend/AnalysisService.h#L49) |
| `static AnalysisConfig configFromEnvironment()` | 业务／适配 | [backend/AnalysisService.h:50](../juce/src/backend/AnalysisService.h#L50) |
| `static AnalysisStatus status(const AnalysisConfig& config)` | 业务／适配 | [backend/AnalysisService.h:51](../juce/src/backend/AnalysisService.h#L51) |
| `static AnalysisResult analyse(const juce::File& file, const AnalysisConfig& config, juce::String& error, Progress progress = {})` | 业务／适配 | [backend/AnalysisService.h:52](../juce/src/backend/AnalysisService.h#L52) |
| `static std::size_t applySourcePitch(ClipData& clip, const std::vector<NoteData>& sourceNotes)` | 业务／适配 | [backend/AnalysisService.h:56](../juce/src/backend/AnalysisService.h#L56) |
| `static bool reanalyseProjectSourcePitch(ProjectData& project, const AnalysisConfig& config, juce::String& error, Progress progress = {}, AnalysisStatus* usedStatus = nullptr)` | 业务／适配 | [backend/AnalysisService.h:58](../juce/src/backend/AnalysisService.h#L58) |
| `static juce::String backendText(const AnalysisStatus& status)` | 业务／适配 | [backend/AnalysisService.h:63](../juce/src/backend/AnalysisService.h#L63) |

## RenderService（12 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `RenderService()` | 生命周期 | [backend/RenderService.h:111](../juce/src/backend/RenderService.h#L111) |
| `~RenderService()` | 生命周期 | [backend/RenderService.h:112](../juce/src/backend/RenderService.h#L112) |
| `void renderMld5(Mld5RenderRequest request, Completion completion)` | 业务／适配 | [backend/RenderService.h:113](../juce/src/backend/RenderService.h#L113) |
| `void renderMld5File(Mld5FileRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:114](../juce/src/backend/RenderService.h#L114) |
| `void renderUtau(UtauRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:116](../juce/src/backend/RenderService.h#L116) |
| `void renderNsfUtau(UtauRenderRequest request, juce::File modelDirectory, OrtExecutionConfig execution, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:122](../juce/src/backend/RenderService.h#L122) |
| `void cancelAll()` | 业务／适配 | [backend/RenderService.h:125](../juce/src/backend/RenderService.h#L125) |
| `bool hasActiveJobs()` | 业务／适配 | [backend/RenderService.h:126](../juce/src/backend/RenderService.h#L126) |
| `void setPlaybackPosition(double seconds) noexcept` | 业务／适配 | [backend/RenderService.h:127](../juce/src/backend/RenderService.h#L127) |
| `void beginUpdate()` | 业务／适配 | [backend/RenderService.h:128](../juce/src/backend/RenderService.h#L128) |
| `void endUpdate(const std::unordered_set<std::string>& keys)` | 业务／适配 | [backend/RenderService.h:129](../juce/src/backend/RenderService.h#L129) |
| `double playbackPriorityPosition() const` | 业务／适配 | [backend/RenderService.h:130](../juce/src/backend/RenderService.h#L130) |

## UtauRenderer（29 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static std::optional<UtauSampleTiming> mappedAliasTiming( const juce::File& directory, const juce::String& alias, float midiNote)` | 业务／适配 | [backend/UtauRenderer.h:253](../juce/src/backend/UtauRenderer.h#L253) |
| `static bool supportsComponentExport(const juce::File& engine, const juce::String& effectiveFlags)` | 业务／适配 | [backend/UtauRenderer.h:257](../juce/src/backend/UtauRenderer.h#L257) |
| `static juce::String diagnosticPitchbend( const UtauNoteRenderSpec& note, double bpm, double preutterance, double outputSeconds)` | 诊断 | [backend/UtauRenderer.h:259](../juce/src/backend/UtauRenderer.h#L259) |
| `static std::vector<UtauAmplitudePoint> fitAmplitudeEnvelope( const std::vector<UtauAmplitudePoint>& drawn, double preutteranceSeconds, double soundingEndSeconds)` | 业务／适配 | [backend/UtauRenderer.h:263](../juce/src/backend/UtauRenderer.h#L263) |
| `static void invalidateVoicebankCache()` | 业务／适配 | [backend/UtauRenderer.h:266](../juce/src/backend/UtauRenderer.h#L266) |
| `static void prewarmHfDaemon(const juce::File& resamplerExecutable)` | 业务／适配 | [backend/UtauRenderer.h:272](../juce/src/backend/UtauRenderer.h#L272) |
| `static bool startHfDaemonIfNeeded(const juce::File& resamplerExecutable, int port = 51765)` | 业务／适配 | [backend/UtauRenderer.h:275](../juce/src/backend/UtauRenderer.h#L275) |
| `static void shutdownHfDaemon()` | 业务／适配 | [backend/UtauRenderer.h:280](../juce/src/backend/UtauRenderer.h#L280) |
| `static juce::String hfDaemonInterpreter(const juce::File& engineDirectory)` | 业务／适配 | [backend/UtauRenderer.h:285](../juce/src/backend/UtauRenderer.h#L285) |
| `static bool voicebankIndexReady(const juce::File& voicebankDirectory, bool fourRegion, bool consonantClasses, std::function<void()> whenReady)` | 业务／适配 | [backend/UtauRenderer.h:291](../juce/src/backend/UtauRenderer.h#L291) |
| `static int diagnosticIndexBuilds()` | 诊断 | [backend/UtauRenderer.h:299](../juce/src/backend/UtauRenderer.h#L299) |
| `static int diagnosticMessageThreadWaits()` | 诊断 | [backend/UtauRenderer.h:302](../juce/src/backend/UtauRenderer.h#L302) |
| `static void diagnosticRecheckVoicebankFiles()` | 诊断 | [backend/UtauRenderer.h:303](../juce/src/backend/UtauRenderer.h#L303) |
| `static void recheckVoicebankFiles(const juce::File& root)` | 业务／适配 | [backend/UtauRenderer.h:305](../juce/src/backend/UtauRenderer.h#L305) |
| `static juce::String diagnosticResolve(const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, bool fourRegion, bool consonantClasses, bool byScan)` | 诊断 | [backend/UtauRenderer.h:306](../juce/src/backend/UtauRenderer.h#L306) |
| `static double crossfadeEnd(double soundStart, double overlap, double nextNoteEnd)` | 业务／适配 | [backend/UtauRenderer.h:318](../juce/src/backend/UtauRenderer.h#L318) |
| `static bool crossfadesInto(double soundStart, double noteEnd)` | 业务／适配 | [backend/UtauRenderer.h:327](../juce/src/backend/UtauRenderer.h#L327) |
| `static bool sendsFlagCurves(bool noteFlagCurve)` | 业务／适配 | [backend/UtauRenderer.h:338](../juce/src/backend/UtauRenderer.h#L338) |
| `static bool readsOnlyFirstTwoRegions(bool fourRegion, bool consonantClasses, double durationSeconds)` | 业务／适配 | [backend/UtauRenderer.h:339](../juce/src/backend/UtauRenderer.h#L339) |
| `static std::array<double, 4> firstTwoRegions( const std::array<double, 4>& regionSeconds)` | 业务／适配 | [backend/UtauRenderer.h:342](../juce/src/backend/UtauRenderer.h#L342) |
| `static std::optional<UtauSampleTiming> sampleTiming( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity = 100, bool fourRegion = false, bool consonantClasses = false)` | 业务／适配 | [backend/UtauRenderer.h:344](../juce/src/backend/UtauRenderer.h#L344) |
| `static std::optional<UtauSampleTiming> sampleTiming( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity, bool fourRegion, bool consonantClasses, const UtauOtoOverride* noteOto)` | 业务／适配 | [backend/UtauRenderer.h:351](../juce/src/backend/UtauRenderer.h#L351) |
| `static ResolvedSample resolveVoiceSample( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity = 100, bool fourRegion = false, bool consonantClasses = false, double stpSeconds = 0.0, bool preutteranceOverrideEnabled = false, double preutteranceSeconds = 0.0, bool overlapOverrideEnabled = false, double overlapSeconds = 0.0, const UtauOtoOverride* noteOto = nullptr, bool aliasIsResolved = false)` | 业务／适配 | [backend/UtauRenderer.h:383](../juce/src/backend/UtauRenderer.h#L383) |
| `static UtauRenderResult render(const UtauRenderRequest& request)` | 业务／适配 | [backend/UtauRenderer.h:390](../juce/src/backend/UtauRenderer.h#L390) |
| `static juce::AudioBuffer<float> pianoPreview(const UtauNoteRenderSpec& note, double sampleRate = 44100.0)` | 业务／适配 | [backend/UtauRenderer.h:391](../juce/src/backend/UtauRenderer.h#L391) |
| `static float amplitudeGain(const std::vector<UtauAmplitudePoint>& envelope, double localSeconds)` | 业务／适配 | [backend/UtauRenderer.h:392](../juce/src/backend/UtauRenderer.h#L392) |
| `static std::optional<UtauTailFadeSpan> tailFadeSpan( const UtauSampleTiming& timing,double soundStart,double soundEnd, double nominalDuration,int velocity,bool fourRegion,bool mou, const std::array<double,3>* manual=nullptr)` | 业务／适配 | [backend/UtauRenderer.h:394](../juce/src/backend/UtauRenderer.h#L394) |
| `static std::optional<UtauTailFadeSpan> headEnvelopeSpan( const UtauSampleTiming& timing,double soundStart,double soundEnd, double nominalDuration,int velocity,bool fourRegion,bool mou, const std::array<double,3>* manual=nullptr)` | 业务／适配 | [backend/UtauRenderer.h:398](../juce/src/backend/UtauRenderer.h#L398) |
| `static UtauRegionSplit regionSplit( const std::array<double, 4>& sourceSeconds, double outputSeconds, int consonantVelocity, double leadInSeconds, const std::array<double, 3>* manualFractions, const juce::String* classes = nullptr)` | 业务／适配 | [backend/UtauRenderer.h:409](../juce/src/backend/UtauRenderer.h#L409) |

## NsfHifiganRenderer（3 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static void shutdown()` | 业务／适配 | [backend/NsfHifiganRenderer.h:86](../juce/src/backend/NsfHifiganRenderer.h#L86) |
| `static bool modelAvailable(const juce::File& configuredModelDirectory)` | 业务／适配 | [backend/NsfHifiganRenderer.h:87](../juce/src/backend/NsfHifiganRenderer.h#L87) |
| `static NsfHifiganRenderResult render( const juce::AudioBuffer<float>& source, double sampleRate, int targetSamples, double framePeriodMs, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, const std::vector<NsfHifiganTimeMapPoint>& timeMap, const juce::File& configuredModelDirectory, const OrtExecutionConfig& execution, NsfHifiganStretchOrder stretchOrder, bool normalizeVolume = false, const NsfHifiganEdgeGuard& edgeGuard = NsfHifiganEdgeGuard{}, const std::function<bool()>& cancelled = {}, bool protectNativeNoise = false, bool smoothPitchTransitions = true, bool incrementalNativeRender = false, const std::vector<float>& sourceMidi = {}, const NsfHifiganSourceAssembly* sourceAssembly = nullptr)` | 业务／适配 | [backend/NsfHifiganRenderer.h:88](../juce/src/backend/NsfHifiganRenderer.h#L88) |

## DiffSingerRenderer（12 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static void openProjectCache(const juce::File& project = {})` | 业务／适配 | [backend/DiffSingerRenderer.h:10](../juce/src/backend/DiffSingerRenderer.h#L10) |
| `static bool saveProjectCache(const juce::File& project)` | 业务／适配 | [backend/DiffSingerRenderer.h:11](../juce/src/backend/DiffSingerRenderer.h#L11) |
| `static juce::String cacheSession()` | 业务／适配 | [backend/DiffSingerRenderer.h:12](../juce/src/backend/DiffSingerRenderer.h#L12) |
| `static void configure(const DiffSingerOptions&)` | 业务／适配 | [backend/DiffSingerRenderer.h:13](../juce/src/backend/DiffSingerRenderer.h#L13) |
| `static juce::var inferenceOptions(bool exporting = false)` | 业务／适配 | [backend/DiffSingerRenderer.h:14](../juce/src/backend/DiffSingerRenderer.h#L14) |
| `static juce::String inferenceStatus()` | 业务／适配 | [backend/DiffSingerRenderer.h:15](../juce/src/backend/DiffSingerRenderer.h#L15) |
| `static juce::var inferenceReport()` | 业务／适配 | [backend/DiffSingerRenderer.h:16](../juce/src/backend/DiffSingerRenderer.h#L16) |
| `static void shutdown()` | 业务／适配 | [backend/DiffSingerRenderer.h:17](../juce/src/backend/DiffSingerRenderer.h#L17) |
| `static bool isVoicebank(const juce::File& directory)` | 业务／适配 | [backend/DiffSingerRenderer.h:18](../juce/src/backend/DiffSingerRenderer.h#L18) |
| `static juce::var invoke(juce::var request, const std::function<bool()>& cancelled = {}, juce::AudioBuffer<float>* audio = nullptr, double* rate = nullptr)` | 业务／适配 | [backend/DiffSingerRenderer.h:19](../juce/src/backend/DiffSingerRenderer.h#L19) |
| `static juce::var requestJson(const UtauRenderRequest&, const juce::String& operation)` | 业务／适配 | [backend/DiffSingerRenderer.h:21](../juce/src/backend/DiffSingerRenderer.h#L21) |
| `static UtauRenderResult render(const UtauRenderRequest&)` | 业务／适配 | [backend/DiffSingerRenderer.h:22](../juce/src/backend/DiffSingerRenderer.h#L22) |

## McpServer（13 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit McpServer(const juce::StringArray& extraRoots = {})` | 生命周期 | [backend/McpServer.h:18](../juce/src/backend/McpServer.h#L18) |
| `McpServer(ProjectModel& model, AudioEngine* engine, const juce::StringArray& extraRoots = {})` | 生命周期 | [backend/McpServer.h:20](../juce/src/backend/McpServer.h#L20) |
| `juce::var processRequest(const juce::var& request, bool& shouldRespond)` | 业务／适配 | [backend/McpServer.h:22](../juce/src/backend/McpServer.h#L22) |
| `juce::var executeTool(const juce::String& name, const juce::var& args)` | 业务／适配 | [backend/McpServer.h:23](../juce/src/backend/McpServer.h#L23) |
| `juce::var snapshotJson() const` | 业务／适配 | [backend/McpServer.h:24](../juce/src/backend/McpServer.h#L24) |
| `static juce::var noteJson(const NoteData& note, bool includeCurves = true, bool nativeWcs = false)` | 业务／适配 | [backend/McpServer.h:25](../juce/src/backend/McpServer.h#L25) |
| `void allowFile(const juce::File& file)` | 业务／适配 | [backend/McpServer.h:26](../juce/src/backend/McpServer.h#L26) |
| `static juce::var result(const juce::String& text, bool failed = false)` | 业务／适配 | [backend/McpServer.h:27](../juce/src/backend/McpServer.h#L27) |
| `int run()` | 业务／适配 | [backend/McpServer.h:28](../juce/src/backend/McpServer.h#L28) |
| `static bool pathWithinRoots(const std::vector<juce::File>& roots, const juce::File& target)` | 业务／适配 | [backend/McpServer.h:32](../juce/src/backend/McpServer.h#L32) |
| `static std::vector<juce::File> projectRoots(const ProjectData& data)` | 业务／适配 | [backend/McpServer.h:36](../juce/src/backend/McpServer.h#L36) |
| `static juce::var diagnosticTools()` | 诊断 | [backend/McpServer.h:38](../juce/src/backend/McpServer.h#L38) |
| `static bool resolveUtauRenderSelection(const ProjectData&, const juce::var& arguments, const std::vector<juce::String>& currentSelection, std::vector<juce::String>& result, juce::String& error)` | 业务／适配 | [backend/McpServer.h:40](../juce/src/backend/McpServer.h#L40) |

## LiveMcpBridge（5 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `LiveMcpBridge(Handler handler, std::function<juce::var()> describe)` | 生命周期 | [backend/LiveMcpBridge.h:13](../juce/src/backend/LiveMcpBridge.h#L13) |
| `~LiveMcpBridge() override` | 生命周期 | [backend/LiveMcpBridge.h:14](../juce/src/backend/LiveMcpBridge.h#L14) |
| `const juce::String& sessionId() const` | 业务／适配 | [backend/LiveMcpBridge.h:15](../juce/src/backend/LiveMcpBridge.h#L15) |
| `static int runProxy(const juce::String& session = {}, bool listOnly = false)` | 业务／适配 | [backend/LiveMcpBridge.h:16](../juce/src/backend/LiveMcpBridge.h#L16) |
| `static juce::File sessionsDirectory()` | 业务／适配 | [backend/LiveMcpBridge.h:17](../juce/src/backend/LiveMcpBridge.h#L17) |

## ProjectRecovery（13 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit ProjectRecovery(juce::File directory) : root(std::move(directory)), file(root.getChildFile(juce::Uuid().toString()+".hjpx")), lease(std::make_unique<Lease>(file))` | 生命周期 | [ProjectRecovery.h:23](../juce/src/ProjectRecovery.h#L23) |
| `~ProjectRecovery()` | 生命周期 | [ProjectRecovery.h:26](../juce/src/ProjectRecovery.h#L26) |
| `juce::File directory() const` | 业务／适配 | [ProjectRecovery.h:27](../juce/src/ProjectRecovery.h#L27) |
| `juce::File currentFile() const` | 业务／适配 | [ProjectRecovery.h:28](../juce/src/ProjectRecovery.h#L28) |
| `bool busy() const` | 业务／适配 | [ProjectRecovery.h:29](../juce/src/ProjectRecovery.h#L29) |
| `std::optional<juce::String> poll()` | 业务／适配 | [ProjectRecovery.h:30](../juce/src/ProjectRecovery.h#L30) |
| `bool capture(const ProjectModel& model, const juce::File& original)` | 业务／适配 | [ProjectRecovery.h:37](../juce/src/ProjectRecovery.h#L37) |
| `std::optional<juce::String> tick(const ProjectModel& model, const juce::File& original, bool dirty, double nowMilliseconds)` | 业务／适配 | [ProjectRecovery.h:58](../juce/src/ProjectRecovery.h#L58) |
| `void finish()` | 业务／适配 | [ProjectRecovery.h:69](../juce/src/ProjectRecovery.h#L69) |
| `void discard()` | 业务／适配 | [ProjectRecovery.h:70](../juce/src/ProjectRecovery.h#L70) |
| `static std::unique_ptr<Lease> tryClaim(const juce::File& file)` | 业务／适配 | [ProjectRecovery.h:78](../juce/src/ProjectRecovery.h#L78) |
| `void adopt(const juce::File& source, std::unique_ptr<Lease> sourceLease)` | 业务／适配 | [ProjectRecovery.h:83](../juce/src/ProjectRecovery.h#L83) |
| `std::vector<Entry> entries() const` | 业务／适配 | [ProjectRecovery.h:87](../juce/src/ProjectRecovery.h#L87) |

## CommunityDatasetIO（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool read(const juce::File& root, Dataset&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:96](../juce/src/CommunityDatasetIO.h#L96) |
| `static bool readTwoPartDictionary(const juce::File&, Dictionary&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:99](../juce/src/CommunityDatasetIO.h#L99) |
| `static bool planImport(const Dataset&, const Dictionary&, const std::vector<Selection>&, const Options&, Plan&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:100](../juce/src/CommunityDatasetIO.h#L100) |
| `static bool publish(Plan&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:105](../juce/src/CommunityDatasetIO.h#L105) |

## MaterialAnnotationSession（40 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static std::unique_ptr<MaterialAnnotationSession> open(const juce::File& audio, const juce::File& manifest, juce::String& error, const juce::String& selectedAudioId = {})` | 业务／适配 | [MaterialAnnotationSession.h:13](../juce/src/MaterialAnnotationSession.h#L13) |
| `bool enableNoteScope(NoteScopeBinding, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:35](../juce/src/MaterialAnnotationSession.h#L35) |
| `bool refreshNoteScopeBinding(juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:36](../juce/src/MaterialAnnotationSession.h#L36) |
| `bool setEditScope(EditScope, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:37](../juce/src/MaterialAnnotationSession.h#L37) |
| `bool discardAndSetEditScope(EditScope, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:39](../juce/src/MaterialAnnotationSession.h#L39) |
| `bool restoreLocal(juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:40](../juce/src/MaterialAnnotationSession.h#L40) |
| `EditScope editScope() const` | 业务／适配 | [MaterialAnnotationSession.h:41](../juce/src/MaterialAnnotationSession.h#L41) |
| `bool hasNoteScope() const` | 业务／适配 | [MaterialAnnotationSession.h:42](../juce/src/MaterialAnnotationSession.h#L42) |
| `bool isClassicNoteScope() const` | 业务／适配 | [MaterialAnnotationSession.h:43](../juce/src/MaterialAnnotationSession.h#L43) |
| `bool canRestoreLocal() const` | 业务／适配 | [MaterialAnnotationSession.h:45](../juce/src/MaterialAnnotationSession.h#L45) |
| `const NoteScopeBinding& noteScopeBinding() const` | 业务／适配 | [MaterialAnnotationSession.h:46](../juce/src/MaterialAnnotationSession.h#L46) |
| `bool dirty() const` | 业务／适配 | [MaterialAnnotationSession.h:47](../juce/src/MaterialAnnotationSession.h#L47) |
| `const std::vector<SampleRegionSetting>& rows() const` | 业务／适配 | [MaterialAnnotationSession.h:48](../juce/src/MaterialAnnotationSession.h#L48) |
| `double durationSeconds() const` | 业务／适配 | [MaterialAnnotationSession.h:49](../juce/src/MaterialAnnotationSession.h#L49) |
| `const juce::String& normalizationSummary() const` | 业务／适配 | [MaterialAnnotationSession.h:50](../juce/src/MaterialAnnotationSession.h#L50) |
| `bool createPronunciation(double sourceStart, double sourceEnd, const juce::String& alias, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:51](../juce/src/MaterialAnnotationSession.h#L51) |
| `bool previewAdjacentRange(const juce::String& anchorId, bool before, double freeEdge, double& sourceStart, double& sourceEnd, juce::String& error) const` | 业务／适配 | [MaterialAnnotationSession.h:54](../juce/src/MaterialAnnotationSession.h#L54) |
| `bool createAdjacentPronunciation(const juce::String& anchorId, bool before, double freeEdge, const juce::String& alias, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:56](../juce/src/MaterialAnnotationSession.h#L56) |
| `bool removeAlias(const juce::String& regionId, const juce::String& alias, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:58](../juce/src/MaterialAnnotationSession.h#L58) |
| `bool split(const std::vector<double>& sourceTimes, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:59](../juce/src/MaterialAnnotationSession.h#L59) |
| `bool splitVowel(const juce::String& regionId, const juce::String& segmentId, double sourceCut, const juce::String& leftName, const juce::String& rightName, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:62](../juce/src/MaterialAnnotationSession.h#L62) |
| `bool editVowel(const juce::String& regionId, const juce::String& segmentId, const juce::String& name, double stretchWeight, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:64](../juce/src/MaterialAnnotationSession.h#L64) |
| `bool mergeVowels(const juce::String& regionId, const juce::String& leftSegmentId, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:66](../juce/src/MaterialAnnotationSession.h#L66) |
| `static bool planSplitVowel(SampleRegionSetting&, const juce::String& segmentId, double sourceCut, const juce::String& leftName, const juce::String& rightName, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:67](../juce/src/MaterialAnnotationSession.h#L67) |
| `static bool planEditVowel(SampleRegionSetting&, const juce::String& segmentId, const juce::String& name, double stretchWeight, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:69](../juce/src/MaterialAnnotationSession.h#L69) |
| `static bool planMergeVowels(SampleRegionSetting&, const juce::String& leftSegmentId, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:71](../juce/src/MaterialAnnotationSession.h#L71) |
| `bool moveBoundary(const juce::String& leftRegionId, double sourceSeconds, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:72](../juce/src/MaterialAnnotationSession.h#L72) |
| `bool rename(const juce::StringArray& orderedAliases, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:73](../juce/src/MaterialAnnotationSession.h#L73) |
| `bool setRow(const juce::String& regionId, const SampleRegionSetting&, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:74](../juce/src/MaterialAnnotationSession.h#L74) |
| `bool merge(const std::vector<juce::String>& regionIds, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:75](../juce/src/MaterialAnnotationSession.h#L75) |
| `bool erase(const std::vector<juce::String>& regionIds, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:76](../juce/src/MaterialAnnotationSession.h#L76) |
| `bool undo()` | 业务／适配 | [MaterialAnnotationSession.h:77](../juce/src/MaterialAnnotationSession.h#L77) |
| `bool redo()` | 业务／适配 | [MaterialAnnotationSession.h:77](../juce/src/MaterialAnnotationSession.h#L77) |
| `bool canUndo() const` | 业务／适配 | [MaterialAnnotationSession.h:78](../juce/src/MaterialAnnotationSession.h#L78) |
| `bool canRedo() const` | 业务／适配 | [MaterialAnnotationSession.h:79](../juce/src/MaterialAnnotationSession.h#L79) |
| `bool save(juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:80](../juce/src/MaterialAnnotationSession.h#L80) |
| `const juce::File& sourceAudio() const` | 业务／适配 | [MaterialAnnotationSession.h:81](../juce/src/MaterialAnnotationSession.h#L81) |
| `const juce::File& manifestFile() const` | 业务／适配 | [MaterialAnnotationSession.h:82](../juce/src/MaterialAnnotationSession.h#L82) |
| `const juce::String& revisionToken() const` | 业务／适配 | [MaterialAnnotationSession.h:83](../juce/src/MaterialAnnotationSession.h#L83) |
| `std::function<bool(const std::vector<SampleRegionSetting>&, juce::String&)> validatePublication` | 业务／适配 | [MaterialAnnotationSession.h:85](../juce/src/MaterialAnnotationSession.h#L85) |

## MaterialPronunciationCatalog（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static Result index(const std::vector<Root>& roots, Cancel cancel = {})` | 业务／适配 | [MaterialPronunciationCatalog.h:35](../juce/src/MaterialPronunciationCatalog.h#L35) |
| `static bool resolve(const Entry& selected, Entry& current, juce::String& error, std::vector<SampleRegionSetting>* fullRows = nullptr)` | 业务／适配 | [MaterialPronunciationCatalog.h:43](../juce/src/MaterialPronunciationCatalog.h#L43) |

## ProjectMaterialRegistration（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool resolveOwnerScope(const ProjectData&, const OwnerScope&, std::vector<Locator>& selected, juce::String& error)` | 业务／适配 | [ProjectMaterialRegistration.h:25](../juce/src/ProjectMaterialRegistration.h#L25) |
| `static Plan prepare(const ProjectData&, std::uint64_t expectedRevision, const juce::File& destinationParent, const juce::String& newFolderName, const std::vector<VariantFacts>&, const Fingerprint&, Cancel = {}, const OwnerScope& selectedOwners = std::nullopt)` | 业务／适配 | [ProjectMaterialRegistration.h:75](../juce/src/ProjectMaterialRegistration.h#L75) |
| `static bool makeCandidate(const ProjectData&, const Plan&, const Fingerprint&, ProjectData& candidate, juce::String& error)` | 业务／适配 | [ProjectMaterialRegistration.h:81](../juce/src/ProjectMaterialRegistration.h#L81) |
| `static std::unique_ptr<Lease> stage(const Plan&, juce::String& error, Cancel = {})` | 业务／适配 | [ProjectMaterialRegistration.h:118](../juce/src/ProjectMaterialRegistration.h#L118) |

## OttoMaterialIO（11 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File findManifest(const juce::File& audio)` | 业务／适配 | [OttoMaterialIO.h:25](../juce/src/OttoMaterialIO.h#L25) |
| `static bool loadAudio(const juce::File& manifest, const juce::File& audio, std::vector<SampleRegionSetting>& rows, juce::String& error, juce::String* loadedFingerprint = nullptr, const juce::String& audioId = {})` | 业务／适配 | [OttoMaterialIO.h:29](../juce/src/OttoMaterialIO.h#L29) |
| `static bool saveAudio(const juce::File& manifest, const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& expectedFingerprint = {}, const juce::String& audioId = {})` | 业务／适配 | [OttoMaterialIO.h:33](../juce/src/OttoMaterialIO.h#L33) |
| `static bool containsAudio(const juce::File& manifest, const juce::File& audio, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:38](../juce/src/OttoMaterialIO.h#L38) |
| `static bool listAudioVariants(const juce::File& manifest, const juce::File& audio, std::vector<Audio>& variants, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:41](../juce/src/OttoMaterialIO.h#L41) |
| `static bool replaceAudio(Document& document, const juce::File& manifest, const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& audioId = {})` | 业务／适配 | [OttoMaterialIO.h:47](../juce/src/OttoMaterialIO.h#L47) |
| `static bool decode(const juce::String& text, Document& document, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:54](../juce/src/OttoMaterialIO.h#L54) |
| `static bool encode(const Document& document, juce::String& text, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:55](../juce/src/OttoMaterialIO.h#L55) |
| `static bool validate(const Document& document, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:56](../juce/src/OttoMaterialIO.h#L56) |
| `static bool loadDocument(const juce::File& manifest, Document& document, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:57](../juce/src/OttoMaterialIO.h#L57) |
| `static bool saveDocument(const juce::File& manifest, Document& document, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:58](../juce/src/OttoMaterialIO.h#L58) |

## JapaneseAutoAnnotation（5 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool planMode(InferenceMode,ModePlan&,juce::String& error)` | 业务／适配 | [JapaneseAutoAnnotation.h:13](../juce/src/JapaneseAutoAnnotation.h#L13) |
| `static juce::File defaultModelRoot()` | 业务／适配 | [JapaneseAutoAnnotation.h:38](../juce/src/JapaneseAutoAnnotation.h#L38) |
| `static bool phonemesToSyllables(const juce::StringArray& recognized, const juce::File& dictionary, PhoneSequence&, juce::String& error)` | 业务／适配 | [JapaneseAutoAnnotation.h:39](../juce/src/JapaneseAutoAnnotation.h#L39) |
| `static bool infer(const juce::File& audio,const juce::File& modelRoot, const backend::OrtExecutionConfig&,InferenceMode,const juce::StringArray& manualTokens, Result&,juce::String& error,const backend::AnnotationCancel& cancel = {}, const std::function<void(const juce::String&)>& progress = {}, const std::function<void(const Result&)>& recognitionReady = {}, const std::function<void(const Result&)>& stageDiagnostics = {})` | 业务／适配 | [JapaneseAutoAnnotation.h:44](../juce/src/JapaneseAutoAnnotation.h#L44) |
| `static bool preview(const juce::File& audio, const juce::File& modelRoot, const backend::OrtExecutionConfig&, Result&, juce::String& error, const backend::AnnotationCancel& cancel = {}, const std::function<void(const juce::String&)>& progress = {}, const juce::StringArray& correctedTokens = {})` | 业务／适配 | [JapaneseAutoAnnotation.h:52](../juce/src/JapaneseAutoAnnotation.h#L52) |

## MelodyneImporter（3 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::var inspectTracks(const juce::File& file, juce::String& error)` | 业务／适配 | [backend/MelodyneImporter.h:64](../juce/src/backend/MelodyneImporter.h#L64) |
| `static std::optional<MelodyneImportResult> importProject(const juce::File& file, juce::String& error, Progress progress = {}, MelodyneImportOptions options = {})` | 业务／适配 | [backend/MelodyneImporter.h:67](../juce/src/backend/MelodyneImporter.h#L67) |
| `static std::vector<MelodyneConsonantMapping> consonantCandidates(const std::vector<NoteData>& notes)` | 业务／适配 | [backend/MelodyneImporter.h:74](../juce/src/backend/MelodyneImporter.h#L74) |

## UstImporter（5 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static UstProject parse(const juce::String& text, juce::StringArray& warnings)` | 业务／适配 | [backend/UstImporter.h:124](../juce/src/backend/UstImporter.h#L124) |
| `static juce::String decode(const juce::MemoryBlock& bytes, juce::String& encodingUsed)` | 业务／适配 | [backend/UstImporter.h:134](../juce/src/backend/UstImporter.h#L134) |
| `static juce::String decode(const juce::MemoryBlock& bytes, juce::String& encodingUsed, int localCodePage)` | 业务／适配 | [backend/UstImporter.h:138](../juce/src/backend/UstImporter.h#L138) |
| `static std::optional<UstProject> read(const juce::File& file, juce::String& error, juce::StringArray& warnings, int encoding = 0)` | 业务／适配 | [backend/UstImporter.h:142](../juce/src/backend/UstImporter.h#L142) |
| `static constexpr double quarterNotes(int ticks)` | 业务／适配 | [backend/UstImporter.h:148](../juce/src/backend/UstImporter.h#L148) |

## UstxImporter（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static std::optional<UstProject> parse( std::string_view utf8, juce::String& error, juce::StringArray& warnings)` | 业务／适配 | [backend/UstxImporter.h:20](../juce/src/backend/UstxImporter.h#L20) |
| `static std::optional<UstProject> read( const juce::File& file, juce::String& error, juce::StringArray& warnings)` | 业务／适配 | [backend/UstxImporter.h:22](../juce/src/backend/UstxImporter.h#L22) |

## Llsm2Renderer（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::AudioBuffer<float> render( const juce::AudioBuffer<float>& source, int targetSamples, double sampleRate, double framePeriodMs, const std::vector<float>& sourceMidi, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, const std::vector<float>& tension, const std::vector<TimeMapPoint>& timeMap, juce::AudioBuffer<float>* noiseOutput = nullptr)` | 业务／适配 | [backend/Llsm2Renderer.h:15](../juce/src/backend/Llsm2Renderer.h#L15) |

## Mld3Renderer（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `juce::AudioBuffer<float> render(const Mld3RenderRequest& request) const` | 业务／适配 | [backend/Mld3Renderer.h:37](../juce/src/backend/Mld3Renderer.h#L37) |

## Mld5Renderer（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static ControlSnapshot diagnosticControlAt(const Mld5RenderRequest&,double seconds)` | 诊断 | [backend/Mld5Renderer.h:52](../juce/src/backend/Mld5Renderer.h#L52) |
| `juce::AudioBuffer<float> render(const Mld5RenderRequest& request, juce::String* error=nullptr) const` | 业务／适配 | [backend/Mld5Renderer.h:53](../juce/src/backend/Mld5Renderer.h#L53) |

## WorldRenderer（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::AudioBuffer<float> renderAssembly( const std::vector<NsfHifiganSourcePart>& assembly, int targetSamples, double sampleRate, double framePeriodMs, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, juce::AudioBuffer<float>* noiseOutput = nullptr)` | 业务／适配 | [backend/WorldRenderer.h:21](../juce/src/backend/WorldRenderer.h#L21) |
| `static juce::AudioBuffer<float> render( const juce::AudioBuffer<float>& source, int targetSamples, double sampleRate, double framePeriodMs, const std::vector<float>& sourceMidi, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, const std::vector<WorldTimeMapPoint>& timeMap, juce::AudioBuffer<float>* noiseOutput = nullptr)` | 业务／适配 | [backend/WorldRenderer.h:28](../juce/src/backend/WorldRenderer.h#L28) |

## WcsNativeRenderer（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File executable()` | 业务／适配 | [backend/WcsNativeRenderer.h:9](../juce/src/backend/WcsNativeRenderer.h#L9) |
| `static juce::AudioBuffer<float> render(const juce::AudioBuffer<float>& source, double sampleRate, int targetSamples, const Mld5FileRenderRequest& request, const std::function<bool()>& cancelled, juce::String& error)` | 业务／适配 | [backend/WcsNativeRenderer.h:10](../juce/src/backend/WcsNativeRenderer.h#L10) |

## JapanesePhonemeAsr（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool transcribe(const AnnotationAudio&, const juce::File& modelDirectory, const OrtExecutionConfig&, JapaneseAsrResult&, juce::String& error, const AnnotationCancel& cancel = {})` | 业务／适配 | [backend/JapanesePhonemeAsr.h:17](../juce/src/backend/JapanesePhonemeAsr.h#L17) |

## TifaJapaneseAligner（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool align(const AnnotationAudio&, const juce::StringArray& phones, const std::vector<std::int64_t>& groups, const juce::File& modelDirectory, const OrtExecutionConfig&, TifaAlignmentResult&, juce::String& error, const AnnotationCancel& cancel = {})` | 业务／适配 | [backend/TifaJapaneseAligner.h:25](../juce/src/backend/TifaJapaneseAligner.h#L25) |

## MCP 命令目录

Headless 命令来自 `McpServer::diagnosticTools`；Live 复用它并叠加窗口命令，并非两套完整独立业务实现。Live 写操作另有 expected_revision、会话和草稿提交约束。字段类型／必填项以链接处 schema 为准；不是所有 GUI 功能都有 MCP 命令。

| 命令 | 注册位置 | 源码描述 |
| --- | --- | --- |
| `project_new` | [backend/McpServer.cpp:462](../juce/src/backend/McpServer.cpp#L462) | Create an empty HachiShifter project / 新建工程 |
| `project_open` | [backend/McpServer.cpp:463](../juce/src/backend/McpServer.cpp#L463) | Open HJPX, legacy HSPX, MPD, MIDI, or audio from path / 打开工程或素材 |
| `project_save` | [backend/McpServer.cpp:470](../juce/src/backend/McpServer.cpp#L470) | Save current project as HJPX / 保存工程 |
| `project_snapshot` | [backend/McpServer.cpp:474](../juce/src/backend/McpServer.cpp#L474) | Read every current track, clip, note, pitch and marker / 读取全部工程内容 |
| `import_audio` | [backend/McpServer.cpp:475](../juce/src/backend/McpServer.cpp#L475) | Import an audio file at start_seconds / 导入音频 |
| `analyse_audio` | [backend/McpServer.cpp:484](../juce/src/backend/McpServer.cpp#L484) | Run configured GAME+FCPE analysis with native fallback and return actual backend / 执行 GAME+FCPE 分析并报告实际后端 |
| `analysis_status` | [backend/McpServer.cpp:490](../juce/src/backend/McpServer.cpp#L490) | Inspect GAME large/small, FCPE and inference availability / 查看 GAME、FCPE 与推理状态 |
| `import_midi` | [backend/McpServer.cpp:492](../juce/src/backend/McpServer.cpp#L492) | Import MIDI notes and tempo / 导入 MIDI |
| `export_midi` | [backend/McpServer.cpp:496](../juce/src/backend/McpServer.cpp#L496) | Write all tracks or one track as MIDI, retaining conductor tempo/meter and lyrics / 导出 MIDI |
| `export_ust` | [backend/McpServer.cpp:504](../juce/src/backend/McpServer.cpp#L504) | Export one monophonic track as UST, retaining imported opaque data / 导出单轨 UST |
| `import_ust` | [backend/McpServer.cpp:509](../juce/src/backend/McpServer.cpp#L509) | Import a UTAU project as a plain UTAU track / 导入 UST |
| `import_melodyne` | [backend/McpServer.cpp:514](../juce/src/backend/McpServer.cpp#L514) | Import Melodyne MPD edits; recursive_media, preserve_edits and source_pitch control import / 导入 Melodyne 工程并控制素材搜索、工程编辑与原始 F0 |
| `set_tempo` | [backend/McpServer.cpp:528](../juce/src/backend/McpServer.cpp#L528) | Set BPM and time signature / 设置速度与拍号 |
| `add_track` | [backend/McpServer.cpp:536](../juce/src/backend/McpServer.cpp#L536) | Create a melodic, audio or accompaniment track / 新建旋律、普通或伴奏轨道 |
| `set_track` | [backend/McpServer.cpp:544](../juce/src/backend/McpServer.cpp#L544) | Set compose, mute, solo, gain, pan and render algorithms / 设置轨道及算法 |
| `set_clip` | [backend/McpServer.cpp:588](../juce/src/backend/McpServer.cpp#L588) | Set clip gain, fades and mute state / 设置采样增益、淡入淡出和静音 |
| `move_clip` | [backend/McpServer.cpp:599](../juce/src/backend/McpServer.cpp#L599) | Move a clip on the timeline / 移动采样 |
| `resize_clip` | [backend/McpServer.cpp:605](../juce/src/backend/McpServer.cpp#L605) | Stretch a whole clip while preserving its source media / 整体拉伸采样并保留原始素材 |
| `duplicate_clip` | [backend/McpServer.cpp:613](../juce/src/backend/McpServer.cpp#L613) | Deep-copy a clip and its notes to a timeline position / 深度复制采样及其音符到指定位置 |
| `transpose_note` | [backend/McpServer.cpp:621](../juce/src/backend/McpServer.cpp#L621) | Move a note and its whole contour / 整体移动音高线 |
| `edit_notes_pitch` | [backend/McpServer.cpp:627](../juce/src/backend/McpServer.cpp#L627) | Batch transpose, set, average or quantize note pitches / 批量移调、设置、平均或量化音符 |
| `duplicate_notes` | [backend/McpServer.cpp:643](../juce/src/backend/McpServer.cpp#L643) | Deep-copy selected notes into a target clip / 深度复制所选音符到目标采样 |
| `resize_note` | [backend/McpServer.cpp:653](../juce/src/backend/McpServer.cpp#L653) | Change note time bounds / 修改音符时间 |
| `set_note` | [backend/McpServer.cpp:661](../juce/src/backend/McpServer.cpp#L661) | Set pitch, Robust Pitch Curve, tension, breath, formant, gain, Attack and consonant parameters / 设置稳健音高线及全部音符参数 |
| `set_pitch_curve` | [backend/McpServer.cpp:736](../juce/src/backend/McpServer.cpp#L736) | Draw an absolute target-pitch curve without replacing source F0 / 绘制目标音高线并保留原始 F0 |
| `add_note` | [backend/McpServer.cpp:743](../juce/src/backend/McpServer.cpp#L743) | Create a note in a clip / 在采样中创建音符 |
| `remove_note` | [backend/McpServer.cpp:753](../juce/src/backend/McpServer.cpp#L753) | Delete a note / 删除音符 |
| `toggle_note_connection` | [backend/McpServer.cpp:757](../juce/src/backend/McpServer.cpp#L757) | Connect or separate adjacent notes / 连接或分离相邻音符 |
| `set_notes_portamento` | [backend/McpServer.cpp:762](../juce/src/backend/McpServer.cpp#L762) | Set real pitch-only glide bridges; never join source audio or change envelopes / 设置真实滑音连接，不拼接素材 |
| `remove_clip` | [backend/McpServer.cpp:768](../juce/src/backend/McpServer.cpp#L768) | Delete a clip / 删除采样 |
| `remove_track` | [backend/McpServer.cpp:772](../juce/src/backend/McpServer.cpp#L772) | Delete a track / 删除轨道 |
| `undo` | [backend/McpServer.cpp:776](../juce/src/backend/McpServer.cpp#L776) | Undo the last project edit / 撤销工程编辑 |
| `redo` | [backend/McpServer.cpp:777](../juce/src/backend/McpServer.cpp#L777) | Redo the last project edit / 重做工程编辑 |
| `utau_render_selection` | [backend/McpServer.cpp:778](../juce/src/backend/McpServer.cpp#L778) | Choose exact UTAU/DS render scope; [] clears it, omitted IDs use GUI selection (headless: empty) / 仅渲染所选音符 |
| `set_utau_resampler` | [backend/McpServer.cpp:787](../juce/src/backend/McpServer.cpp#L787) | Point UTAU rendering at a resampler executable / 指定 UTAU 重采样器 |
| `render_prepare` | [backend/McpServer.cpp:792](../juce/src/backend/McpServer.cpp#L792) | Pre-render the current project with its selected algorithms / 按当前所选算法预渲染工程 |
| `render_status` | [backend/McpServer.cpp:798](../juce/src/backend/McpServer.cpp#L798) | Read pre-render progress and active backends / 读取预渲染进度与实际后端 |
| `export_wav` | [backend/McpServer.cpp:799](../juce/src/backend/McpServer.cpp#L799) | Render every note and export to WAV; track_id exports one track alone, from_seconds/to_seconds one stretch / 渲染全曲并导出 WAV，track_id 可单独导出一个轨道 |
| `transport_play` | [backend/McpServer.cpp:814](../juce/src/backend/McpServer.cpp#L814) | Render if needed and start playback; play_until_seconds stops where a selection ends / 必要时预渲染并开始播放 |
| `transport_stop` | [backend/McpServer.cpp:822](../juce/src/backend/McpServer.cpp#L822) | Stop transport playback / 停止播放 |
| `transport_seek` | [backend/McpServer.cpp:823](../juce/src/backend/McpServer.cpp#L823) | Seek transport to position_seconds / 跳转播放位置 |
| `transport_status` | [backend/McpServer.cpp:827](../juce/src/backend/McpServer.cpp#L827) | Read playback position and render state / 读取播放位置与渲染状态 |
| `sample_settings_read` | [backend/McpServer.cpp:828](../juce/src/backend/McpServer.cpp#L828) | Read or derive audio otto.ini regions / 读取或生成音频 otto.ini 分段 |
| `sample_settings_save` | [backend/McpServer.cpp:833](../juce/src/backend/McpServer.cpp#L833) | Save audio regions to otto.ini / 保存音频分段到 otto.ini |
| `oto_import` | [backend/McpServer.cpp:840](../juce/src/backend/McpServer.cpp#L840) | Import one audio file's regions from UTAU oto.ini / 从 UTAU oto.ini 导入单个音频分段 |
| `oto_export` | [backend/McpServer.cpp:849](../juce/src/backend/McpServer.cpp#L849) | Export one audio file's regions to UTAU oto.ini / 将单个音频分段导出为 UTAU oto.ini |
| `jie_oto_create` | [backend/McpServer.cpp:855](../juce/src/backend/McpServer.cpp#L855) | Seed a voicebank's four-region oto4.ini from its oto.ini / 按 oto.ini 生成界•OTO |
| `voicebank_import` | [backend/McpServer.cpp:859](../juce/src/backend/McpServer.cpp#L859) | Inspect a UTAU or native material folder without writing annotations / 只读检查 UTAU 或原生素材目录，不写入标注 |
| `read_file` | [backend/McpServer.cpp:863](../juce/src/backend/McpServer.cpp#L863) | Read a byte range as base64 / 读取任意文件内容 |
| `list_directory` | [backend/McpServer.cpp:871](../juce/src/backend/McpServer.cpp#L871) | List a directory with type and size / 列出目录内容 |
| `editor_selection` | [MainComponentMcp.cpp:57](../juce/src/MainComponentMcp.cpp#L57) | Read ONLY notes currently selected in the editor / 读取当前选区。Use FIRST for 'these notes', 'this phrase', or 'what did I select'. Returns lyrics, note names, timing and tracks; empty selection returns no notes, NEVER the whole project. |
| `editor_status` | [MainComponentMcp.cpp:60](../juce/src/MainComponentMcp.cpp#L60) | Read the connected window, current file, revision, selection, playback and DS state |
| `editor_query` | [MainComponentMcp.cpp:61](../juce/src/MainComponentMcp.cpp#L61) | Read selected notes by default; range uses absolute project seconds; curves are opt-in |
| `editor_select` | [MainComponentMcp.cpp:66](../juce/src/MainComponentMcp.cpp#L66) | Change real GUI selection and focus; [] clears it |
| `editor_batch` | [MainComponentMcp.cpp:67](../juce/src/MainComponentMcp.cpp#L67) | Apply up to 128 project edit commands atomically with one Undo; imports, file and transport commands are excluded |
| `editor_job_status` | [MainComponentMcp.cpp:69](../juce/src/MainComponentMcp.cpp#L69) | Read a background job's state/result; completed does not imply success, check result.isError |
| `editor_cancel_job` | [MainComponentMcp.cpp:70](../juce/src/MainComponentMcp.cpp#L70) | Cancel a pending job; staged edits are discarded, external file writes may already have completed |
| `ds_generate_pitch` | [MainComponentMcp.cpp:71](../juce/src/MainComponentMcp.cpp#L71) | Regenerate DS pitch using GUI logic; selection required unless whole_track=true |
| `ds_generate_parameters` | [MainComponentMcp.cpp:72](../juce/src/MainComponentMcp.cpp#L72) | Regenerate DS prediction parameters using GUI logic; preserve offsets and unselected notes |
| `ds_query_phonemes` | [MainComponentMcp.cpp:73](../juce/src/MainComponentMcp.cpp#L73) | Predict phoneme timing in full phrase context, returning only selected notes by default; includes stable note IDs and timing context |
| `ds_capabilities` | [MainComponentMcp.cpp:74](../juce/src/MainComponentMcp.cpp#L74) | Inspect the focused DS voicebank and its parameter support asynchronously |
| `ds_set_pitch_offset` | [MainComponentMcp.cpp:75](../juce/src/MainComponentMcp.cpp#L75) | Set an independent additive semitone curve; preserves the original prediction reference |
| `ds_set_parameter` | [MainComponentMcp.cpp:77](../juce/src/MainComponentMcp.cpp#L77) | Set a DS actual parameter or offset curve; supports only parameters exposed by this voicebank |
| `ds_set_pronunciation` | [MainComponentMcp.cpp:80](../juce/src/MainComponentMcp.cpp#L80) | Set per-note pronunciation override; empty text restores automatic conversion |
| `ds_set_timing` | [MainComponentMcp.cpp:82](../juce/src/MainComponentMcp.cpp#L82) | Set phoneme onset overrides from an inspected timing context; null restores prediction |
| `hamood_analyse_audio` | [MainComponentMcp.cpp:84](../juce/src/MainComponentMcp.cpp#L84) | Analyse one accompaniment clip with Beat This! small0 + BTC; background job, cached by source audio/model hash. Read-only project operation. No pitch or tempo edits. |
| `hamood_alignment_preview` | [MainComponentMcp.cpp:86](../juce/src/MainComponentMcp.cpp#L86) | Preview a small beat-phase offset against the existing project tempo grid. Does NOT resolve whole-bar ambiguity or change audio/tempo. Inspect start/middle/end windows before applying move_clip. |
| `hamood_audio_context` | [MainComponentMcp.cpp:90](../juce/src/MainComponentMcp.cpp#L90) | Read cached timestamped chords, low-register chroma candidates, beats and downbeats on the CURRENT project timeline. Scores are not calibrated probabilities. Defaults to selected-note time range; explicit range or whole_clip required otherwise. |
| `hamood_get_context` | [MainComponentMcp.cpp:95](../juce/src/MainComponentMcp.cpp#L95) | Read project-persisted HAMOOD settings, manual key ranges, chord timeline, section labels and confirmation states. Timeline positions use quarter notes. |
| `hamood_set_context` | [MainComponentMcp.cpp:96](../juce/src/MainComponentMcp.cpp#L96) | Replace HAMOOD project metadata with one undo step; read hamood_get_context first and preserve unrelated entries. schema=1; settings object; chords, sections, key_predictions arrays. Chords require start_quarter/end_quarter, label, pitch_classes 0..11, score 0..1 and confirmed. Confirmed chords survive audio reanalysis. |
| `hamood_preview` | [MainComponentMcp.cpp:98](../juce/src/MainComponentMcp.cpp#L98) | 只读预览和声方案 |
| `hamood_generate` | [MainComponentMcp.cpp:98](../juce/src/MainComponentMcp.cpp#L98) | 生成独立和声轨道，一次撤销 |

## 启动参数字面量

仅来自 Main.cpp 的 `--…` 字符串去重；包括诊断、启动选项和帮助文字，不代表全是用户功能，也不等同于测试已执行。参数说明见原有 [命令索引](AI_SOURCE_INDEX.md)。

| 参数 | 首次出现位置 |
| --- | --- |
| `--migrate-otto-folder` | [Main.cpp:223](../juce/src/Main.cpp#L223) |
| `--export-otto-folder` | [Main.cpp:224](../juce/src/Main.cpp#L224) |
| `--include-bare` | [Main.cpp:234](../juce/src/Main.cpp#L234) |
| `--replace` | [Main.cpp:238](../juce/src/Main.cpp#L238) |
| `--smoke-main-project-registration-ui` | [Main.cpp:248](../juce/src/Main.cpp#L248) |
| `--smoke-classic-note-scope` | [Main.cpp:254](../juce/src/Main.cpp#L254) |
| `--smoke-oto-provenance` | [Main.cpp:259](../juce/src/Main.cpp#L259) |
| `--smoke-community-dataset-menu` | [Main.cpp:264](../juce/src/Main.cpp#L264) |
| `--smoke-material-root-registration` | [Main.cpp:269](../juce/src/Main.cpp#L269) |
| `--smoke-variant-asset-ui` | [Main.cpp:274](../juce/src/Main.cpp#L274) |
| `--smoke-voicebank-family` | [Main.cpp:279](../juce/src/Main.cpp#L279) |
| `--smoke-empty-lyric-piano` | [Main.cpp:284](../juce/src/Main.cpp#L284) |
| `--smoke-project-material-memory` | [Main.cpp:289](../juce/src/Main.cpp#L289) |
| `--smoke-asset-context` | [Main.cpp:295](../juce/src/Main.cpp#L295) |
| `--inspect-piano-project` | [Main.cpp:300](../juce/src/Main.cpp#L300) |
| `--smoke-translation-file` | [Main.cpp:305](../juce/src/Main.cpp#L305) |
| `--smoke-translation-no-file` | [Main.cpp:305](../juce/src/Main.cpp#L305) |
| `--smoke-file-only-translation-ui` | [Main.cpp:312](../juce/src/Main.cpp#L312) |
| `--smoke-track-types` | [Main.cpp:319](../juce/src/Main.cpp#L319) |
| `--smoke-clip-length` | [Main.cpp:324](../juce/src/Main.cpp#L324) |
| `--smoke-engine-view-capabilities` | [Main.cpp:331](../juce/src/Main.cpp#L331) |
| `--smoke-utau-selection-scope` | [Main.cpp:338](../juce/src/Main.cpp#L338) |
| `--smoke-track-editing-interfaces-ui` | [Main.cpp:345](../juce/src/Main.cpp#L345) |
| `--smoke-material-variants` | [Main.cpp:352](../juce/src/Main.cpp#L352) |
| `--smoke-community-dataset` | [Main.cpp:357](../juce/src/Main.cpp#L357) |
| `--smoke-ustx-importer` | [Main.cpp:363](../juce/src/Main.cpp#L363) |
| `--smoke-community-import-gui` | [Main.cpp:368](../juce/src/Main.cpp#L368) |
| `--smoke-registered-project-audio` | [Main.cpp:374](../juce/src/Main.cpp#L374) |
| `--smoke-registration-facts` | [Main.cpp:380](../juce/src/Main.cpp#L380) |
| `--smoke-main-material-variants` | [Main.cpp:385](../juce/src/Main.cpp#L385) |
| `--audit-project-material-registration` | [Main.cpp:391](../juce/src/Main.cpp#L391) |
| `--smoke-project-material-registration-model` | [Main.cpp:400](../juce/src/Main.cpp#L400) |
| `--smoke-project-material-registration` | [Main.cpp:405](../juce/src/Main.cpp#L405) |
| `--smoke-note-material-local-override` | [Main.cpp:410](../juce/src/Main.cpp#L410) |
| `--smoke-local-material-scope` | [Main.cpp:415](../juce/src/Main.cpp#L415) |
| `--smoke-connection-pitch-ui` | [Main.cpp:420](../juce/src/Main.cpp#L420) |
| `--smoke-host-pitch-projection` | [Main.cpp:425](../juce/src/Main.cpp#L425) |
| `--smoke-material-pronunciation-catalog` | [Main.cpp:430](../juce/src/Main.cpp#L430) |
| `--smoke-graph-pitch-edit-batch` | [Main.cpp:435](../juce/src/Main.cpp#L435) |
| `--smoke-overlap-selector` | [Main.cpp:440](../juce/src/Main.cpp#L440) |
| `--smoke-forced-portamento-audio` | [Main.cpp:445](../juce/src/Main.cpp#L445) |
| `--smoke-track-pitch-scope` | [Main.cpp:451](../juce/src/Main.cpp#L451) |
| `--smoke-forced-portamento` | [Main.cpp:456](../juce/src/Main.cpp#L456) |
| `--smoke-named-vowel` | [Main.cpp:461](../juce/src/Main.cpp#L461) |
| `--smoke-vowel-timing-audio` | [Main.cpp:466](../juce/src/Main.cpp#L466) |
| `--smoke-pronunciation-timing` | [Main.cpp:472](../juce/src/Main.cpp#L472) |
| `--smoke-adjacent-pronunciation` | [Main.cpp:477](../juce/src/Main.cpp#L477) |
| `--smoke-vowel-stretch-alignment` | [Main.cpp:482](../juce/src/Main.cpp#L482) |
| `--smoke-material-source-replacement` | [Main.cpp:487](../juce/src/Main.cpp#L487) |
| `--smoke-native-nsf-compatibility` | [Main.cpp:492](../juce/src/Main.cpp#L492) |
| `--smoke-native-workflow-e2e` | [Main.cpp:498](../juce/src/Main.cpp#L498) |
| `--smoke-material-topology-audio` | [Main.cpp:507](../juce/src/Main.cpp#L507) |
| `--smoke-midi-export-scope` | [Main.cpp:513](../juce/src/Main.cpp#L513) |
| `--smoke-unified-draw-action` | [Main.cpp:519](../juce/src/Main.cpp#L519) |
| `--smoke-main-source-replacement-ui` | [Main.cpp:525](../juce/src/Main.cpp#L525) |
| `--smoke-single-entry-ui` | [Main.cpp:533](../juce/src/Main.cpp#L533) |
| `--smoke-nsf-native-expression` | [Main.cpp:541](../juce/src/Main.cpp#L541) |
| `--smoke-material-topology` | [Main.cpp:549](../juce/src/Main.cpp#L549) |
| `--smoke-native-connection-graph` | [Main.cpp:555](../juce/src/Main.cpp#L555) |
| `--smoke-material-format-auto` | [Main.cpp:561](../juce/src/Main.cpp#L561) |
| `--smoke-unified-material-editor` | [Main.cpp:567](../juce/src/Main.cpp#L567) |
| `--smoke-material-insertion` | [Main.cpp:573](../juce/src/Main.cpp#L573) |
| `--smoke-material-asset-tree` | [Main.cpp:579](../juce/src/Main.cpp#L579) |
| `--smoke-material-annotation` | [Main.cpp:585](../juce/src/Main.cpp#L585) |
| `--smoke-material-binding` | [Main.cpp:591](../juce/src/Main.cpp#L591) |
| `--smoke-otto-material` | [Main.cpp:597](../juce/src/Main.cpp#L597) |
| `--audit-hamood-keys` | [Main.cpp:606](../juce/src/Main.cpp#L606) |
| `--smoke-hamood-utau` | [Main.cpp:625](../juce/src/Main.cpp#L625) |
| `--smoke-hamood` | [Main.cpp:631](../juce/src/Main.cpp#L631) |
| `--smoke-diffsinger-pitch-offset` | [Main.cpp:638](../juce/src/Main.cpp#L638) |
| `--smoke-accompaniment-tempo` | [Main.cpp:645](../juce/src/Main.cpp#L645) |
| `--smoke-accompaniment` | [Main.cpp:661](../juce/src/Main.cpp#L661) |
| `--smoke-wav-export-options` | [Main.cpp:668](../juce/src/Main.cpp#L668) |
| `--smoke-diffsinger-pitch-persistence` | [Main.cpp:678](../juce/src/Main.cpp#L678) |
| `--reopen` | [Main.cpp:682](../juce/src/Main.cpp#L682) |
| `--smoke-diffsinger-pitch-handles` | [Main.cpp:686](../juce/src/Main.cpp#L686) |
| `--smoke-diffsinger-pitch-restore` | [Main.cpp:692](../juce/src/Main.cpp#L692) |
| `--smoke-diffsinger-pitch-reference` | [Main.cpp:699](../juce/src/Main.cpp#L699) |
| `--smoke-continuous-flag` | [Main.cpp:705](../juce/src/Main.cpp#L705) |
| `--smoke-classic-flag-ui` | [Main.cpp:712](../juce/src/Main.cpp#L712) |
| `--smoke-diffsinger-inference` | [Main.cpp:721](../juce/src/Main.cpp#L721) |
| `--smoke-diffsinger-parameter-retake` | [Main.cpp:727](../juce/src/Main.cpp#L727) |
| `--smoke-diffsinger-cache` | [Main.cpp:734](../juce/src/Main.cpp#L734) |
| `--smoke-diffsinger-parameters` | [Main.cpp:739](../juce/src/Main.cpp#L739) |
| `--smoke-diffsinger-expressions` | [Main.cpp:744](../juce/src/Main.cpp#L744) |
| `--smoke-diffsinger-consonants` | [Main.cpp:751](../juce/src/Main.cpp#L751) |
| `--smoke-diffsinger-history-playback` | [Main.cpp:757](../juce/src/Main.cpp#L757) |
| `--smoke-diffsinger-timing` | [Main.cpp:764](../juce/src/Main.cpp#L764) |
| `--smoke-diffsinger-ui` | [Main.cpp:771](../juce/src/Main.cpp#L771) |
| `--smoke-diffsinger-timing-selection` | [Main.cpp:772](../juce/src/Main.cpp#L772) |
| `--smoke-diffsinger` | [Main.cpp:781](../juce/src/Main.cpp#L781) |
| `--smoke-chinese-cvvc` | [Main.cpp:788](../juce/src/Main.cpp#L788) |
| `--smoke-output-engine` | [Main.cpp:796](../juce/src/Main.cpp#L796) |
| `--smoke-native-vibrato` | [Main.cpp:805](../juce/src/Main.cpp#L805) |
| `--smoke-native-vibrato-render` | [Main.cpp:816](../juce/src/Main.cpp#L816) |
| `--smoke-native-noise-option` | [Main.cpp:822](../juce/src/Main.cpp#L822) |
| `--smoke-native-incremental` | [Main.cpp:830](../juce/src/Main.cpp#L830) |
| `--smoke-native-shutdown` | [Main.cpp:838](../juce/src/Main.cpp#L838) |
| `--smoke-native-noise` | [Main.cpp:846](../juce/src/Main.cpp#L846) |
| `--smoke-wcs-nonloop` | [Main.cpp:853](../juce/src/Main.cpp#L853) |
| `--smoke-hn-cache` | [Main.cpp:860](../juce/src/Main.cpp#L860) |
| `--force` | [Main.cpp:863](../juce/src/Main.cpp#L863) |
| `--smoke-hifisampler` | [Main.cpp:867](../juce/src/Main.cpp#L867) |
| `--smoke-hifishifter-mel` | [Main.cpp:867](../juce/src/Main.cpp#L867) |
| `--smoke-nsf-regions` | [Main.cpp:876](../juce/src/Main.cpp#L876) |
| `--smoke-nsf-pitch-transitions` | [Main.cpp:884](../juce/src/Main.cpp#L884) |
| `--smoke-voicebank-import` | [Main.cpp:890](../juce/src/Main.cpp#L890) |
| `--smoke-voicebank-selection` | [Main.cpp:896](../juce/src/Main.cpp#L896) |
| `--smoke-nsf-picker` | [Main.cpp:905](../juce/src/Main.cpp#L905) |
| `--smoke-cross-region-editing` | [Main.cpp:914](../juce/src/Main.cpp#L914) |
| `--smoke-hamood-persistence` | [Main.cpp:914](../juce/src/Main.cpp#L914) |
| `--smoke-mou-to-jie` | [Main.cpp:921](../juce/src/Main.cpp#L921) |
| `--smoke-oto-overlap` | [Main.cpp:927](../juce/src/Main.cpp#L927) |
| `--smoke-modeless-oto` | [Main.cpp:933](../juce/src/Main.cpp#L933) |
| `--smoke-piano-transport` | [Main.cpp:938](../juce/src/Main.cpp#L938) |
| `--smoke-track-reorder` | [Main.cpp:945](../juce/src/Main.cpp#L945) |
| `--smoke-decibel-input` | [Main.cpp:951](../juce/src/Main.cpp#L951) |
| `--smoke-oto-continuity` | [Main.cpp:957](../juce/src/Main.cpp#L957) |
| `--smoke-native-envelope` | [Main.cpp:962](../juce/src/Main.cpp#L962) |
| `--smoke-cvvc-layout-cache` | [Main.cpp:967](../juce/src/Main.cpp#L967) |
| `--smoke-tts-plugin` | [Main.cpp:972](../juce/src/Main.cpp#L972) |
| `--smoke-wcs-case` | [Main.cpp:976](../juce/src/Main.cpp#L976) |
| `--smoke-mld5-false-uv-audio` | [Main.cpp:980](../juce/src/Main.cpp#L980) |
| `--smoke-mld5-continuous-audio` | [Main.cpp:982](../juce/src/Main.cpp#L982) |
| `--smoke-mld5-recovered` | [Main.cpp:984](../juce/src/Main.cpp#L984) |
| `--smoke-mld5-picker` | [Main.cpp:986](../juce/src/Main.cpp#L986) |
| `--smoke-mld5-render-order-ui` | [Main.cpp:988](../juce/src/Main.cpp#L988) |
| `--smoke-mld5-continuous-plan` | [Main.cpp:990](../juce/src/Main.cpp#L990) |
| `--smoke-wcs-native` | [Main.cpp:992](../juce/src/Main.cpp#L992) |
| `--smoke-native-crossfade-handle` | [Main.cpp:997](../juce/src/Main.cpp#L997) |
| `--smoke-auto-crossfade` | [Main.cpp:1002](../juce/src/Main.cpp#L1002) |
| `--smoke-pitch-point-selection` | [Main.cpp:1007](../juce/src/Main.cpp#L1007) |
| `--smoke-point-group` | [Main.cpp:1012](../juce/src/Main.cpp#L1012) |
| `--smoke-envelope-point-selection` | [Main.cpp:1017](../juce/src/Main.cpp#L1017) |
| `--smoke-native-linked-envelope` | [Main.cpp:1022](../juce/src/Main.cpp#L1022) |
| `--smoke-advanced-envelope` | [Main.cpp:1027](../juce/src/Main.cpp#L1027) |
| `--smoke-advanced-envelope-panel` | [Main.cpp:1027](../juce/src/Main.cpp#L1027) |
| `--smoke-playback-priority` | [Main.cpp:1032](../juce/src/Main.cpp#L1032) |
| `--smoke-ust-fidelity` | [Main.cpp:1033](../juce/src/Main.cpp#L1033) |
| `--smoke-material-japanese-language` | [Main.cpp:1034](../juce/src/Main.cpp#L1034) |
| `--smoke-japanese-packaged` | [Main.cpp:1039](../juce/src/Main.cpp#L1039) |
| `--smoke-main-community` | [Main.cpp:1054](../juce/src/Main.cpp#L1054) |
| `--smoke-main-japanese` | [Main.cpp:1060](../juce/src/Main.cpp#L1060) |
| `--smoke-japanese-dialog` | [Main.cpp:1066](../juce/src/Main.cpp#L1066) |
| `--smoke-japanese-safety` | [Main.cpp:1071](../juce/src/Main.cpp#L1071) |
| `--smoke-japanese-modes` | [Main.cpp:1076](../juce/src/Main.cpp#L1076) |
| `--smoke-unsaved-project` | [Main.cpp:1081](../juce/src/Main.cpp#L1081) |
| `--smoke-track-editor-view` | [Main.cpp:1091](../juce/src/Main.cpp#L1091) |
| `--smoke-project-safety` | [Main.cpp:1097](../juce/src/Main.cpp#L1097) |
| `--smoke-normal-display` | [Main.cpp:1105](../juce/src/Main.cpp#L1105) |
| `--smoke-note-hints` | [Main.cpp:1113](../juce/src/Main.cpp#L1113) |
| `--smoke-clip-editor-scope` | [Main.cpp:1121](../juce/src/Main.cpp#L1121) |
| `--smoke-empty-tuning-clip` | [Main.cpp:1129](../juce/src/Main.cpp#L1129) |
| `--smoke-track-gain-envelope` | [Main.cpp:1137](../juce/src/Main.cpp#L1137) |
| `--smoke-native-rendered-waveform` | [Main.cpp:1145](../juce/src/Main.cpp#L1145) |
| `--smoke-native-note-move` | [Main.cpp:1152](../juce/src/Main.cpp#L1152) |
| `--smoke-native-source-pitch-restore` | [Main.cpp:1158](../juce/src/Main.cpp#L1158) |
| `--smoke-native-audio-overlap-focus` | [Main.cpp:1164](../juce/src/Main.cpp#L1164) |
| `--smoke-native-audio-overlap` | [Main.cpp:1170](../juce/src/Main.cpp#L1170) |
| `--smoke-native-linked-pitch` | [Main.cpp:1176](../juce/src/Main.cpp#L1176) |
| `--smoke-source-breathiness` | [Main.cpp:1183](../juce/src/Main.cpp#L1183) |
| `--smoke-native-sparse-pitch` | [Main.cpp:1190](../juce/src/Main.cpp#L1190) |
| `--smoke-native-point-first` | [Main.cpp:1195](../juce/src/Main.cpp#L1195) |
| `--smoke-native-unpitched-regions` | [Main.cpp:1201](../juce/src/Main.cpp#L1201) |
| `--smoke-native-consonant-display` | [Main.cpp:1209](../juce/src/Main.cpp#L1209) |
| `--smoke-native-pitch-visibility` | [Main.cpp:1216](../juce/src/Main.cpp#L1216) |
| `--smoke-native-audio-link` | [Main.cpp:1222](../juce/src/Main.cpp#L1222) |
| `--smoke-native-note-join` | [Main.cpp:1228](../juce/src/Main.cpp#L1228) |
| `--smoke-native-trim-expand` | [Main.cpp:1233](../juce/src/Main.cpp#L1233) |
| `--smoke-native-trim-edges` | [Main.cpp:1238](../juce/src/Main.cpp#L1238) |
| `--smoke-legacy-native-source-usage` | [Main.cpp:1243](../juce/src/Main.cpp#L1243) |
| `--smoke-native-audio-trim` | [Main.cpp:1249](../juce/src/Main.cpp#L1249) |
| `--smoke-native-audio-disconnect` | [Main.cpp:1255](../juce/src/Main.cpp#L1255) |
| `--smoke-native-note-copy-paste` | [Main.cpp:1261](../juce/src/Main.cpp#L1261) |
| `--smoke-native-import-performance` | [Main.cpp:1268](../juce/src/Main.cpp#L1268) |
| `--smoke-native-source-pitch` | [Main.cpp:1275](../juce/src/Main.cpp#L1275) |
| `--smoke-native-waveform-preview` | [Main.cpp:1283](../juce/src/Main.cpp#L1283) |
| `--smoke-timeline-notes` | [Main.cpp:1291](../juce/src/Main.cpp#L1291) |
| `--smoke-clip-gain-knob` | [Main.cpp:1299](../juce/src/Main.cpp#L1299) |
| `--smoke-clip-merge` | [Main.cpp:1307](../juce/src/Main.cpp#L1307) |
| `--smoke-native-boundary-stretch` | [Main.cpp:1315](../juce/src/Main.cpp#L1315) |
| `--smoke-native-gap-stretch` | [Main.cpp:1320](../juce/src/Main.cpp#L1320) |
| `--smoke-native-initial-pitch` | [Main.cpp:1326](../juce/src/Main.cpp#L1326) |
| `--smoke-native-loudness` | [Main.cpp:1331](../juce/src/Main.cpp#L1331) |
| `--smoke-timeline-selection` | [Main.cpp:1337](../juce/src/Main.cpp#L1337) |
| `--smoke-clip-trim` | [Main.cpp:1345](../juce/src/Main.cpp#L1345) |
| `--smoke-clip-split` | [Main.cpp:1354](../juce/src/Main.cpp#L1354) |
| `--smoke-independent-zoom` | [Main.cpp:1363](../juce/src/Main.cpp#L1363) |
| `--smoke-scroll-zoom` | [Main.cpp:1372](../juce/src/Main.cpp#L1372) |
| `--preview-note-dance` | [Main.cpp:1381](../juce/src/Main.cpp#L1381) |
| `--smoke-tempo-change` | [Main.cpp:1389](../juce/src/Main.cpp#L1389) |
| `--smoke-timeline-pit` | [Main.cpp:1398](../juce/src/Main.cpp#L1398) |
| `--mcp-live` | [Main.cpp:1404](../juce/src/Main.cpp#L1404) |
| `--mcp-list-sessions` | [Main.cpp:1404](../juce/src/Main.cpp#L1404) |
| `--session` | [Main.cpp:1407](../juce/src/Main.cpp#L1407) |
| `--smoke-point-first-pitch` | [Main.cpp:1412](../juce/src/Main.cpp#L1412) |
| `--smoke-utau-overlap-pitch` | [Main.cpp:1417](../juce/src/Main.cpp#L1417) |
| `--smoke-cvvc-pitch-project` | [Main.cpp:1423](../juce/src/Main.cpp#L1423) |
| `--smoke-cvvc-linear-project` | [Main.cpp:1429](../juce/src/Main.cpp#L1429) |
| `--smoke-hifisampler-envelope` | [Main.cpp:1435](../juce/src/Main.cpp#L1435) |
| `--smoke-nsf-project-note` | [Main.cpp:1441](../juce/src/Main.cpp#L1441) |
| `--mcp` | [Main.cpp:1447](../juce/src/Main.cpp#L1447) |
| `--roots` | [Main.cpp:1449](../juce/src/Main.cpp#L1449) |
| `--smoke-oto-playback` | [Main.cpp:1461](../juce/src/Main.cpp#L1461) |
| `--smoke-oto-editor` | [Main.cpp:1661](../juce/src/Main.cpp#L1661) |
| `--click` | [Main.cpp:1772](../juce/src/Main.cpp#L1772) |
| `--smoke-splice-envelope` | [Main.cpp:1784](../juce/src/Main.cpp#L1784) |
| `--smoke-dialog-enter` | [Main.cpp:1894](../juce/src/Main.cpp#L1894) |
| `--smoke-source-edit-view` | [Main.cpp:1952](../juce/src/Main.cpp#L1952) |
| `--smoke-consonant-hold` | [Main.cpp:2014](../juce/src/Main.cpp#L2014) |
| `--smoke-mou-panel-counts` | [Main.cpp:2234](../juce/src/Main.cpp#L2234) |
| `--smoke-mou-consonant-ticks` | [Main.cpp:2325](../juce/src/Main.cpp#L2325) |
| `--smoke-mou-boundary-drag` | [Main.cpp:2478](../juce/src/Main.cpp#L2478) |
| `--smoke-prefix-map` | [Main.cpp:2567](../juce/src/Main.cpp#L2567) |
| `--repair-mou-oto` | [Main.cpp:2608](../juce/src/Main.cpp#L2608) |
| `--smoke-mou-oto-file` | [Main.cpp:2629](../juce/src/Main.cpp#L2629) |
| `--smoke-utau-mode` | [Main.cpp:2828](../juce/src/Main.cpp#L2828) |
| `--smoke-lane-marquee` | [Main.cpp:2968](../juce/src/Main.cpp#L2968) |
| `--smoke-flag-lane` | [Main.cpp:3069](../juce/src/Main.cpp#L3069) |
| `--smoke-keyboard-labels` | [Main.cpp:3930](../juce/src/Main.cpp#L3930) |
| `--smoke-lane-labels` | [Main.cpp:3984](../juce/src/Main.cpp#L3984) |
| `--smoke-export-targets` | [Main.cpp:4012](../juce/src/Main.cpp#L4012) |
| `--smoke-audition-position` | [Main.cpp:4118](../juce/src/Main.cpp#L4118) |
| `--smoke-lyric-envelope` | [Main.cpp:4160](../juce/src/Main.cpp#L4160) |
| `--smoke-lyric-timing` | [Main.cpp:4232](../juce/src/Main.cpp#L4232) |
| `--smoke-vibrato-bake` | [Main.cpp:4331](../juce/src/Main.cpp#L4331) |
| `--smoke-mou-note-regions` | [Main.cpp:4444](../juce/src/Main.cpp#L4444) |
| `--smoke-region-guides` | [Main.cpp:4730](../juce/src/Main.cpp#L4730) |
| `--smoke-rest-playback` | [Main.cpp:4804](../juce/src/Main.cpp#L4804) |
| `--smoke-rest-lyric` | [Main.cpp:4900](../juce/src/Main.cpp#L4900) |
| `--smoke-missing-alias-piano` | [Main.cpp:5063](../juce/src/Main.cpp#L5063) |
| `--smoke-flag-curve-mode` | [Main.cpp:5190](../juce/src/Main.cpp#L5190) |
| `--smoke-flag-point-value` | [Main.cpp:5375](../juce/src/Main.cpp#L5375) |
| `--smoke-flag-overlap` | [Main.cpp:5465](../juce/src/Main.cpp#L5465) |
| `--smoke-load-timing` | [Main.cpp:5580](../juce/src/Main.cpp#L5580) |
| `--smoke-flatten-pitch-line` | [Main.cpp:5693](../juce/src/Main.cpp#L5693) |
| `--smoke-note-across-tracks` | [Main.cpp:5853](../juce/src/Main.cpp#L5853) |
| `--smoke-clip-across-tracks` | [Main.cpp:6009](../juce/src/Main.cpp#L6009) |
| `--smoke-reference-track` | [Main.cpp:6158](../juce/src/Main.cpp#L6158) |
| `--smoke-native-pitch-seam` | [Main.cpp:6306](../juce/src/Main.cpp#L6306) |
| `--smoke-native-pitch-points` | [Main.cpp:6378](../juce/src/Main.cpp#L6378) |
| `--smoke-paste-at-pointer` | [Main.cpp:6602](../juce/src/Main.cpp#L6602) |
| `--smoke-note-menu-split` | [Main.cpp:6745](../juce/src/Main.cpp#L6745) |
| `--smoke-lyric-gate` | [Main.cpp:6927](../juce/src/Main.cpp#L6927) |
| `--smoke-lyric-tab` | [Main.cpp:7024](../juce/src/Main.cpp#L7024) |
| `--smoke-syllable-cuts` | [Main.cpp:7224](../juce/src/Main.cpp#L7224) |
| `--smoke-single-syllable` | [Main.cpp:7406](../juce/src/Main.cpp#L7406) |
| `--smoke-deleted-notes-silent` | [Main.cpp:7513](../juce/src/Main.cpp#L7513) |
| `--smoke-delete-clip` | [Main.cpp:7660](../juce/src/Main.cpp#L7660) |
| `--smoke-draw-unit` | [Main.cpp:7757](../juce/src/Main.cpp#L7757) |
| `--smoke-new-track-draw` | [Main.cpp:7851](../juce/src/Main.cpp#L7851) |
| `--smoke-draw-drag` | [Main.cpp:7960](../juce/src/Main.cpp#L7960) |
| `--smoke-draw-overlap` | [Main.cpp:8132](../juce/src/Main.cpp#L8132) |
| `--smoke-dropdown-arrow` | [Main.cpp:8318](../juce/src/Main.cpp#L8318) |
| `--smoke-pitch-line` | [Main.cpp:8409](../juce/src/Main.cpp#L8409) |
| `--smoke-view-menu` | [Main.cpp:8700](../juce/src/Main.cpp#L8700) |
| `--inspect-melodyne-tracks` | [Main.cpp:8813](../juce/src/Main.cpp#L8813) |
| `--smoke-melodyne-provider` | [Main.cpp:8824](../juce/src/Main.cpp#L8824) |
| `--probe-melodyne-vst3-instance` | [Main.cpp:8849](../juce/src/Main.cpp#L8849) |
| `--smoke-melodyne-timing` | [Main.cpp:8861](../juce/src/Main.cpp#L8861) |
| `--smoke-native-timing` | [Main.cpp:8868](../juce/src/Main.cpp#L8868) |
| `--smoke-integrated-ui` | [Main.cpp:8925](../juce/src/Main.cpp#L8925) |
| `--smoke-integrated` | [Main.cpp:8934](../juce/src/Main.cpp#L8934) |
| `--smoke-native-hjm` | [Main.cpp:8940](../juce/src/Main.cpp#L8940) |
| `--smoke-batch-lyrics` | [Main.cpp:9007](../juce/src/Main.cpp#L9007) |
| `--smoke-envelope-lanes` | [Main.cpp:9099](../juce/src/Main.cpp#L9099) |
| `--smoke-wheel` | [Main.cpp:9158](../juce/src/Main.cpp#L9158) |
| `--smoke-waveform-toggle` | [Main.cpp:9199](../juce/src/Main.cpp#L9199) |
| `--smoke-envelope-base` | [Main.cpp:9309](../juce/src/Main.cpp#L9309) |
| `--smoke-amplitude-waveform` | [Main.cpp:9630](../juce/src/Main.cpp#L9630) |
| `--smoke-vibrato-end` | [Main.cpp:10088](../juce/src/Main.cpp#L10088) |
| `--smoke-hanzi-pinyin` | [Main.cpp:10348](../juce/src/Main.cpp#L10348) |
| `--smoke-shared-pitch-line` | [Main.cpp:10487](../juce/src/Main.cpp#L10487) |
| `--smoke-waveform-alignment` | [Main.cpp:11145](../juce/src/Main.cpp#L11145) |
| `--smoke-note-waveform` | [Main.cpp:11344](../juce/src/Main.cpp#L11344) |
| `--smoke-utau-waveform` | [Main.cpp:11650](../juce/src/Main.cpp#L11650) |
| `--smoke-voicebank-index` | [Main.cpp:11824](../juce/src/Main.cpp#L11824) |
| `--smoke-ust-pitch` | [Main.cpp:12290](../juce/src/Main.cpp#L12290) |
| `--low` | [Main.cpp:12595](../juce/src/Main.cpp#L12595) |
| `--smoke-hf-daemon-owner` | [Main.cpp:12714](../juce/src/Main.cpp#L12714) |
| `--quit` | [Main.cpp:12722](../juce/src/Main.cpp#L12722) |
| `--smoke-hf-prewarm` | [Main.cpp:12727](../juce/src/Main.cpp#L12727) |
| `--smoke-ust-vibrato` | [Main.cpp:12860](../juce/src/Main.cpp#L12860) |
| `--smoke-mcp-roots` | [Main.cpp:13105](../juce/src/Main.cpp#L13105) |
| `--smoke-mcp-schema` | [Main.cpp:13212](../juce/src/Main.cpp#L13212) |
| `--smoke-dragged-transition` | [Main.cpp:13377](../juce/src/Main.cpp#L13377) |
| `--smoke-forward-bend` | [Main.cpp:13600](../juce/src/Main.cpp#L13600) |
| `--smoke-midi-track-import` | [Main.cpp:13772](../juce/src/Main.cpp#L13772) |
| `--smoke-midi-export` | [Main.cpp:14187](../juce/src/Main.cpp#L14187) |
| `--sounding` | [Main.cpp:14312](../juce/src/Main.cpp#L14312) |
| `--still` | [Main.cpp:14444](../juce/src/Main.cpp#L14444) |
| `--smoke-ust-import` | [Main.cpp:14480](../juce/src/Main.cpp#L14480) |
| `--smoke-ust-encoding` | [Main.cpp:14621](../juce/src/Main.cpp#L14621) |
| `--smoke-ust` | [Main.cpp:14773](../juce/src/Main.cpp#L14773) |
| `--smoke-active-resampler` | [Main.cpp:14978](../juce/src/Main.cpp#L14978) |
| `--smoke-bundled-resampler` | [Main.cpp:15023](../juce/src/Main.cpp#L15023) |
| `--smoke-anchor-frequency` | [Main.cpp:15081](../juce/src/Main.cpp#L15081) |
| `--smoke-note-oto` | [Main.cpp:15267](../juce/src/Main.cpp#L15267) |
| `--smoke-prefix-jie` | [Main.cpp:15697](../juce/src/Main.cpp#L15697) |
| `--smoke-prefix-note` | [Main.cpp:15851](../juce/src/Main.cpp#L15851) |
| `--smoke-utau-overlap` | [Main.cpp:16208](../juce/src/Main.cpp#L16208) |
| `--smoke-note-stp` | [Main.cpp:16523](../juce/src/Main.cpp#L16523) |
| `--smoke-track-toggle-tips` | [Main.cpp:16762](../juce/src/Main.cpp#L16762) |
| `--smoke-track-area-menu` | [Main.cpp:17009](../juce/src/Main.cpp#L17009) |
| `--smoke-stretch-items` | [Main.cpp:17110](../juce/src/Main.cpp#L17110) |
| `--smoke-render-order` | [Main.cpp:17162](../juce/src/Main.cpp#L17162) |
| `--smoke-llsm2-length` | [Main.cpp:17294](../juce/src/Main.cpp#L17294) |
| `--smoke-glide-seam` | [Main.cpp:17346](../juce/src/Main.cpp#L17346) |
| `--smoke-native-envelope-base` | [Main.cpp:17410](../juce/src/Main.cpp#L17410) |
| `--smoke-nsf-utau-phrase` | [Main.cpp:17494](../juce/src/Main.cpp#L17494) |
| `--smoke-nsf-utau-synth` | [Main.cpp:17526](../juce/src/Main.cpp#L17526) |
| `--smoke-nsf-utau-f0` | [Main.cpp:17574](../juce/src/Main.cpp#L17574) |
| `--smoke-nsf-utau-mix` | [Main.cpp:17619](../juce/src/Main.cpp#L17619) |
| `--smoke-nsf-utau-plan` | [Main.cpp:17684](../juce/src/Main.cpp#L17684) |
| `--smoke-render-capability` | [Main.cpp:17741](../juce/src/Main.cpp#L17741) |
| `--smoke-oto-hjm-discipline` | [Main.cpp:17792](../juce/src/Main.cpp#L17792) |
| `--smoke-asset-register-dir` | [Main.cpp:17862](../juce/src/Main.cpp#L17862) |
| `--smoke-oto-audio` | [Main.cpp:17906](../juce/src/Main.cpp#L17906) |
| `--smoke-tts-material-import` | [Main.cpp:17919](../juce/src/Main.cpp#L17919) |
| `--smoke-asset-audio` | [Main.cpp:17927](../juce/src/Main.cpp#L17927) |
| `--smoke-project-voicebank-assets` | [Main.cpp:17941](../juce/src/Main.cpp#L17941) |
| `--smoke-asset-search` | [Main.cpp:17947](../juce/src/Main.cpp#L17947) |
| `--smoke-asset-manager` | [Main.cpp:17956](../juce/src/Main.cpp#L17956) |
| `--smoke-gap-menu` | [Main.cpp:18081](../juce/src/Main.cpp#L18081) |
| `--smoke-insert-gap` | [Main.cpp:18200](../juce/src/Main.cpp#L18200) |
| `--smoke-ripple-delete` | [Main.cpp:18316](../juce/src/Main.cpp#L18316) |
| `--smoke-paste-notes` | [Main.cpp:18405](../juce/src/Main.cpp#L18405) |
| `--smoke-consonant-edge` | [Main.cpp:18581](../juce/src/Main.cpp#L18581) |
| `--smoke-consonant-reset` | [Main.cpp:18737](../juce/src/Main.cpp#L18737) |
| `--smoke-region-split` | [Main.cpp:18844](../juce/src/Main.cpp#L18844) |
| `--smoke-vibrato-presets` | [Main.cpp:18936](../juce/src/Main.cpp#L18936) |
| `--smoke-follow-rule` | [Main.cpp:19006](../juce/src/Main.cpp#L19006) |
| `--smoke-play-until` | [Main.cpp:19078](../juce/src/Main.cpp#L19078) |
| `--smoke-flags-field` | [Main.cpp:19137](../juce/src/Main.cpp#L19137) |
| `--smoke-vertical-drag` | [Main.cpp:19202](../juce/src/Main.cpp#L19202) |
| `--smoke-scroll-sync` | [Main.cpp:19295](../juce/src/Main.cpp#L19295) |
| `--smoke-edit-follow` | [Main.cpp:19376](../juce/src/Main.cpp#L19376) |
| `--smoke-note-drag-threshold` | [Main.cpp:19476](../juce/src/Main.cpp#L19476) |
| `--smoke-roll-drag` | [Main.cpp:19551](../juce/src/Main.cpp#L19551) |
| `--smoke-playhead-band` | [Main.cpp:19682](../juce/src/Main.cpp#L19682) |
| `--smoke-roll-cull` | [Main.cpp:19735](../juce/src/Main.cpp#L19735) |
| `--smoke-roll-timing` | [Main.cpp:19808](../juce/src/Main.cpp#L19808) |
| `--smoke-envelope-shapes` | [Main.cpp:19854](../juce/src/Main.cpp#L19854) |
| `--smoke-envelope-presets` | [Main.cpp:20171](../juce/src/Main.cpp#L20171) |
| `--smoke-piano-roll` | [Main.cpp:20187](../juce/src/Main.cpp#L20187) |
| `--smoke-native-virtual-groups` | [Main.cpp:20235](../juce/src/Main.cpp#L20235) |
| `--render-project` | [Main.cpp:20240](../juce/src/Main.cpp#L20240) |
| `--inspect-project` | [Main.cpp:20369](../juce/src/Main.cpp#L20369) |
| `--inspect-settings` | [Main.cpp:20405](../juce/src/Main.cpp#L20405) |
| `--smoke-oto-spectrum` | [Main.cpp:20432](../juce/src/Main.cpp#L20432) |
| `--smoke-game-defaults` | [Main.cpp:20439](../juce/src/Main.cpp#L20439) |
| `--inspect-analysis` | [Main.cpp:20445](../juce/src/Main.cpp#L20445) |
| `--inspect-fcpe` | [Main.cpp:20467](../juce/src/Main.cpp#L20467) |
| `--smoke-export` | [Main.cpp:20493](../juce/src/Main.cpp#L20493) |
| `--smoke-mld5` | [Main.cpp:20523](../juce/src/Main.cpp#L20523) |
| `--smoke-utau-selection` | [Main.cpp:20616](../juce/src/Main.cpp#L20616) |
| `--smoke-utau-voicebank` | [Main.cpp:20730](../juce/src/Main.cpp#L20730) |
| `--smoke-utau` | [Main.cpp:20813](../juce/src/Main.cpp#L20813) |
| `--inspect-midi` | [Main.cpp:20899](../juce/src/Main.cpp#L20899) |
| `--inspect-audio` | [Main.cpp:20922](../juce/src/Main.cpp#L20922) |
| `--inspect-mpd` | [Main.cpp:20957](../juce/src/Main.cpp#L20957) |

## 范围与静态体量

扫描自有 `juce/src` 非测试 `.h/.cpp/.inc`：218 个文件，117,547 行（包括注释和空行）。不含 juce/third_party、tests 和名称带 Smoke 的包含单元。

| 文件 | 行数 |
| --- | --- |
| [juce/src/Main.cpp](../juce/src/Main.cpp) | 21,125 |
| [juce/src/ProjectModel.cpp](../juce/src/ProjectModel.cpp) | 12,018 |
| [juce/src/PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) | 11,968 |
| [juce/src/MainComponent.cpp](../juce/src/MainComponent.cpp) | 6,998 |
| [juce/src/AudioEngine.cpp](../juce/src/AudioEngine.cpp) | 4,563 |
| [juce/src/OtoWaveformEditorComponent.cpp](../juce/src/OtoWaveformEditorComponent.cpp) | 2,943 |
| [juce/src/backend/UtauRenderer.cpp](../juce/src/backend/UtauRenderer.cpp) | 2,929 |
| [juce/src/PinyinTable.inc](../juce/src/PinyinTable.inc) | 2,709 |
| [juce/src/backend/NsfHifiganRenderer.cpp](../juce/src/backend/NsfHifiganRenderer.cpp) | 2,230 |
| [juce/src/backend/McpServer.cpp](../juce/src/backend/McpServer.cpp) | 2,156 |
| [juce/src/SampleSettings.cpp](../juce/src/SampleSettings.cpp) | 2,037 |
| [juce/src/AssetManagerComponent.cpp](../juce/src/AssetManagerComponent.cpp) | 1,948 |
| [juce/src/ProjectModel.h](../juce/src/ProjectModel.h) | 1,660 |
| [juce/src/PianoRollComponent.h](../juce/src/PianoRollComponent.h) | 1,633 |
| [juce/src/TimelineComponent.cpp](../juce/src/TimelineComponent.cpp) | 1,230 |

完整扫描指纹及接口条目：[interface-audit-inventory.json](interface-audit-inventory.json)。行数用于导航和识别职责集中，不是性能或质量评分。
