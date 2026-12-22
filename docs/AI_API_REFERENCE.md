# 实际接口声明清单（自动生成）

核对日期：2026-12-22。配套解读：[功能主入口与架构审计](AI_INTERFACE_ARCHITECTURE.md)。

下列 28 个编辑器边界类按实际声明列出公开方法。引擎的进程和帧接口见配套架构审计。不把 private 函数、UI 回调、纯计算辅助函数或每个第三方函数算作产品接口。重载各列一行；诊断接口单独标记。源码行号为生成时位置。

生成命令：`python tools/generate-interface-reference.py`。词法提取不是 C++ 编译器，不能用条目数证明所有业务路径正确；新增边界类时需更新脚本 HEADERS。

## ProjectModel（229 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `ProjectModel()` | 生命周期 | [ProjectModel.h:1049](../juce/src/ProjectModel.h#L1049) |
| `std::shared_ptr<const ProjectData> readSnapshot() const` | 业务／适配 | [ProjectModel.h:1053](../juce/src/ProjectModel.h#L1053) |
| `ProjectData snapshot() const` | 业务／适配 | [ProjectModel.h:1054](../juce/src/ProjectModel.h#L1054) |
| `std::vector<TrackListEntry> trackListEntries() const` | 业务／适配 | [ProjectModel.h:1060](../juce/src/ProjectModel.h#L1060) |
| `std::uint64_t revisionNumber() const` | 业务／适配 | [ProjectModel.h:1061](../juce/src/ProjectModel.h#L1061) |
| `void markSaved()` | 业务／适配 | [ProjectModel.h:1064](../juce/src/ProjectModel.h#L1064) |
| `void markUnsaved()` | 业务／适配 | [ProjectModel.h:1065](../juce/src/ProjectModel.h#L1065) |
| `bool hasUnsavedChanges() const` | 业务／适配 | [ProjectModel.h:1066](../juce/src/ProjectModel.h#L1066) |
| `std::uint64_t persistenceVersion() const` | 业务／适配 | [ProjectModel.h:1067](../juce/src/ProjectModel.h#L1067) |
| `std::shared_ptr<const ProjectData> persistenceSnapshot(std::uint64_t& version) const` | 业务／适配 | [ProjectModel.h:1068](../juce/src/ProjectModel.h#L1068) |
| `void replace(ProjectData replacement)` | 业务／适配 | [ProjectModel.h:1069](../juce/src/ProjectModel.h#L1069) |
| `void resetDocument(ProjectData replacement = {})` | 业务／适配 | [ProjectModel.h:1071](../juce/src/ProjectModel.h#L1071) |
| `static juce::MemoryBlock encodeFavourite(const ProjectData&)` | 业务／适配 | [ProjectModel.h:1073](../juce/src/ProjectModel.h#L1073) |
| `static bool decodeFavourite(const juce::MemoryBlock&, ProjectData&, juce::String& error)` | 业务／适配 | [ProjectModel.h:1074](../juce/src/ProjectModel.h#L1074) |
| `static bool captureTuningFragment(const ProjectData&, const juce::String& trackId, const std::vector<juce::String>& noteIds, ProjectData& fragment, juce::String& error)` | 业务／适配 | [ProjectModel.h:1075](../juce/src/ProjectModel.h#L1075) |
| `juce::String applyTuningFragment(const ProjectData&, const juce::String& trackId, double atSeconds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1077](../juce/src/ProjectModel.h#L1077) |
| `void clear()` | 业务／适配 | [ProjectModel.h:1079](../juce/src/ProjectModel.h#L1079) |
| `void setAssetManagerVisible(bool visible)` | 业务／适配 | [ProjectModel.h:1081](../juce/src/ProjectModel.h#L1081) |
| `void setLastActiveTrack(const juce::String& id)` | 业务／适配 | [ProjectModel.h:1083](../juce/src/ProjectModel.h#L1083) |
| `void setTrackEditorView(const juce::String& id, TrackEditorView view, const juce::String& documentSession)` | 业务／适配 | [ProjectModel.h:1084](../juce/src/ProjectModel.h#L1084) |
| `void setMaterialBrowserState(const juce::String& state)` | 业务／适配 | [ProjectModel.h:1085](../juce/src/ProjectModel.h#L1085) |
| `bool setHamoodState(const juce::String& state, juce::String& error)` | 业务／适配 | [ProjectModel.h:1086](../juce/src/ProjectModel.h#L1086) |
| `bool undo()` | 业务／适配 | [ProjectModel.h:1087](../juce/src/ProjectModel.h#L1087) |
| `bool redo()` | 业务／适配 | [ProjectModel.h:1088](../juce/src/ProjectModel.h#L1088) |
| `bool canUndo() const` | 业务／适配 | [ProjectModel.h:1089](../juce/src/ProjectModel.h#L1089) |
| `bool canRedo() const` | 业务／适配 | [ProjectModel.h:1090](../juce/src/ProjectModel.h#L1090) |
| `juce::String addAudioFile(const juce::File& file, double durationSeconds, double startSeconds = 0.0, const juce::String& targetTrackId = {}, const VoicebankOtoEntry* oto = nullptr, UtauMode otoMode = UtauMode::classic)` | 业务／适配 | [ProjectModel.h:1092](../juce/src/ProjectModel.h#L1092) |
| `juce::String addMaterialPronunciations( const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const std::vector<juce::String>& selectedRegionIds, double absoluteStart, const juce::String& targetTrackId, juce::String& error, const juce::String& chosenAlias = {})` | 业务／适配 | [ProjectModel.h:1104](../juce/src/ProjectModel.h#L1104) |
| `juce::String addTypedTrack(TrackType type = TrackType::hachi, const juce::String& name = {})` | 业务／适配 | [ProjectModel.h:1109](../juce/src/ProjectModel.h#L1109) |
| `juce::String addTrack(const juce::String& name, bool compose = true, bool referenceOnly = false, bool accompaniment = false, TrackType type = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1111](../juce/src/ProjectModel.h#L1111) |
| `juce::String duplicateTrack(const juce::String& trackId, std::map<juce::String, juce::String>* copiedIds = nullptr)` | 业务／适配 | [ProjectModel.h:1116](../juce/src/ProjectModel.h#L1116) |
| `void setTrackReferenceOnly(const juce::String& trackId, bool referenceOnly)` | 业务／适配 | [ProjectModel.h:1118](../juce/src/ProjectModel.h#L1118) |
| `void setTrackName(const juce::String& trackId, const juce::String& name)` | 业务／适配 | [ProjectModel.h:1119](../juce/src/ProjectModel.h#L1119) |
| `bool setClipNotesIfEmpty(const juce::String& clipId, std::vector<NoteData> notes)` | 业务／适配 | [ProjectModel.h:1120](../juce/src/ProjectModel.h#L1120) |
| `std::size_t markNativeUnpitchedRegions(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1121](../juce/src/ProjectModel.h#L1121) |
| `bool setNativeTrimSourceAnalysis(const juce::File& file, const std::vector<NoteData>& sourceNotes, const juce::String& expectedSourceFingerprint = {}, NativeSourcePitchReference sourcePitch = {})` | 业务／适配 | [ProjectModel.h:1122](../juce/src/ProjectModel.h#L1122) |
| `bool setClipAudioAnalysis(const juce::String& clipId, std::vector<NoteData> notes, const ClipData& importedClip = ClipData{}, NativeSourcePitchReference sourcePitch = {})` | 业务／适配 | [ProjectModel.h:1125](../juce/src/ProjectModel.h#L1125) |
| `bool addMidiFile(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1127](../juce/src/ProjectModel.h#L1127) |
| `static std::vector<MidiTrackChoice> midiTrackChoices(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1137](../juce/src/ProjectModel.h#L1137) |
| `juce::String addMidiTrack(const juce::File& file, int trackIndex, juce::String& error, const juce::String& targetTrackId = {}, double startSeconds = 0.0)` | 业务／适配 | [ProjectModel.h:1146](../juce/src/ProjectModel.h#L1146) |
| `static bool writeMidiFile(const ProjectData& data, const juce::File& file, juce::String& error, const juce::String& trackId = {}, bool includeMuted = false)` | 业务／适配 | [ProjectModel.h:1155](../juce/src/ProjectModel.h#L1155) |
| `bool addUstFile(const juce::File& file, juce::String& error, juce::StringArray& warnings, UstImportMode mode = UstImportMode::addTrack, juce::String* importedTrackId = nullptr, int encoding = 0, TrackType destinationType = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1173](../juce/src/ProjectModel.h#L1173) |
| `bool exportUst(const juce::File& file, const juce::String& trackId, juce::String& error, juce::StringArray& warnings, int encoding = 0) const` | 业务／适配 | [ProjectModel.h:1178](../juce/src/ProjectModel.h#L1178) |
| `void setTempo(double bpm, int numerator, int denominator = 4)` | 业务／适配 | [ProjectModel.h:1180](../juce/src/ProjectModel.h#L1180) |
| `void setTempoChange(double quarterPosition, double bpm, bool synchronizeNotes = true)` | 业务／适配 | [ProjectModel.h:1183](../juce/src/ProjectModel.h#L1183) |
| `juce::int64 contentFingerprint() const` | 业务／适配 | [ProjectModel.h:1187](../juce/src/ProjectModel.h#L1187) |
| `static juce::String registrationMusicSourceFingerprint(const ProjectData&)` | 业务／适配 | [ProjectModel.h:1189](../juce/src/ProjectModel.h#L1189) |
| `bool adoptRegisteredMaterialBindings(std::uint64_t expectedRevision, const juce::String& expectedFingerprint, const std::vector<ProjectMaterialRegistrationOwnerBinding>& owners, const std::vector<ProjectMaterialRegistrationNoteBinding>& notes, juce::String& error)` | 业务／适配 | [ProjectModel.h:1190](../juce/src/ProjectModel.h#L1190) |
| `void setGridDivision(const juce::String& division)` | 业务／适配 | [ProjectModel.h:1195](../juce/src/ProjectModel.h#L1195) |
| `void setNoteEditDivision(int division)` | 业务／适配 | [ProjectModel.h:1196](../juce/src/ProjectModel.h#L1196) |
| `void setBaseScale(const juce::String& scale)` | 业务／适配 | [ProjectModel.h:1197](../juce/src/ProjectModel.h#L1197) |
| `double currentReferencePitchHz() const` | 业务／适配 | [ProjectModel.h:1198](../juce/src/ProjectModel.h#L1198) |
| `bool setReferencePitchHz(double hz)` | 业务／适配 | [ProjectModel.h:1199](../juce/src/ProjectModel.h#L1199) |
| `void setTrackCompose(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1200](../juce/src/ProjectModel.h#L1200) |
| `void setTrackMuted(const juce::String& trackId, bool muted)` | 业务／适配 | [ProjectModel.h:1201](../juce/src/ProjectModel.h#L1201) |
| `void setTrackSolo(const juce::String& trackId, bool solo)` | 业务／适配 | [ProjectModel.h:1202](../juce/src/ProjectModel.h#L1202) |
| `void setTrackVolume(const juce::String& trackId, float volume)` | 业务／适配 | [ProjectModel.h:1203](../juce/src/ProjectModel.h#L1203) |
| `void setClipGainEnvelope(const juce::String& clipId, std::vector<GainEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1204](../juce/src/ProjectModel.h#L1204) |
| `void setTrackPan(const juce::String& trackId, float pan)` | 业务／适配 | [ProjectModel.h:1205](../juce/src/ProjectModel.h#L1205) |
| `void setTrackSmoothOverlaps(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1206](../juce/src/ProjectModel.h#L1206) |
| `void setTrackNormalizeVolume(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1207](../juce/src/ProjectModel.h#L1207) |
| `void setTrackNsfSmoothPitchTransitions(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1208](../juce/src/ProjectModel.h#L1208) |
| `bool setNativeVirtualConnection(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error)` | 业务／适配 | [ProjectModel.h:1209](../juce/src/ProjectModel.h#L1209) |
| `bool removeNativeVirtualConnection(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1210](../juce/src/ProjectModel.h#L1210) |
| `void setTrackNsfNoiseProtection(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1211](../juce/src/ProjectModel.h#L1211) |
| `void setTrackVoicebankDirectory(const juce::String& trackId, const juce::File& directory)` | 业务／适配 | [ProjectModel.h:1212](../juce/src/ProjectModel.h#L1212) |
| `void setTrackUtauConsonantVelocity(const juce::String& trackId, int velocity)` | 业务／适配 | [ProjectModel.h:1214](../juce/src/ProjectModel.h#L1214) |
| `void setTrackUtauGlobalFlags(const juce::String& trackId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1215](../juce/src/ProjectModel.h#L1215) |
| `void setUtauMode(UtauMode mode)` | 业务／适配 | [ProjectModel.h:1216](../juce/src/ProjectModel.h#L1216) |
| `void setTrackUtauMode(const juce::String& trackId, UtauMode mode)` | 业务／适配 | [ProjectModel.h:1217](../juce/src/ProjectModel.h#L1217) |
| `void setTrackChineseCvvc(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1218](../juce/src/ProjectModel.h#L1218) |
| `void setTrackPianoPreview(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1219](../juce/src/ProjectModel.h#L1219) |
| `void setTrackCvvcCurveCrossfade(const juce::String& trackId, bool curved)` | 业务／适配 | [ProjectModel.h:1220](../juce/src/ProjectModel.h#L1220) |
| `void setTrackOutputEngine(const juce::String& trackId, UtauOutputEngine engine, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 业务／适配 | [ProjectModel.h:1221](../juce/src/ProjectModel.h#L1221) |
| `void setNotesVibrato(const std::vector<juce::String>& noteIds, const NoteData& parameters, bool enabled, std::optional<bool> realLine = std::nullopt)` | 业务／适配 | [ProjectModel.h:1223](../juce/src/ProjectModel.h#L1223) |
| `void setNotesVibratoRealLine(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1226](../juce/src/ProjectModel.h#L1226) |
| `bool bakeNoteVibratoIntoPitch(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1230](../juce/src/ProjectModel.h#L1230) |
| `void setNotesUtauSplice(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1231](../juce/src/ProjectModel.h#L1231) |
| `bool setPointCurves(std::vector<PointCurveEdit> edits, std::uint64_t expectedRevision, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1258](../juce/src/ProjectModel.h#L1258) |
| `bool previewPointCurves(const std::vector<PointCurveEdit>& edits, std::uint64_t expectedRevision, PointCurvePlanPreview&, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1260](../juce/src/ProjectModel.h#L1260) |
| `bool resetCvvcBoundaries(const std::vector<juce::String>& noteIds, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1263](../juce/src/ProjectModel.h#L1263) |
| `bool setCvvcBoundary(const juce::String& noteId, int rightPart, double position, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1264](../juce/src/ProjectModel.h#L1264) |
| `bool setCvvcEnvelopes(std::vector<CvvcEnvelopeEdit>, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1265](../juce/src/ProjectModel.h#L1265) |
| `bool setCvvcEnvelope(const juce::String& noteId, int part, const juce::String& flag, backend::CvvcEnvelopeCurve points, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1266](../juce/src/ProjectModel.h#L1266) |
| `void setNotesUtauFlagCurveEnabled(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1268](../juce/src/ProjectModel.h#L1268) |
| `bool resetNotesUtauFlagCurves(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1275](../juce/src/ProjectModel.h#L1275) |
| `bool resetNotesUtauFlagCurve(const std::vector<juce::String>& noteIds, const juce::String& flag)` | 业务／适配 | [ProjectModel.h:1277](../juce/src/ProjectModel.h#L1277) |
| `bool setNoteUtauFlagCurves(const juce::String& flag, const std::map<juce::String, std::vector<FlagCurvePoint>>& edits, std::optional<std::uint64_t> expectedRevision = std::nullopt, bool enabledOnly = true)` | 业务／适配 | [ProjectModel.h:1281](../juce/src/ProjectModel.h#L1281) |
| `bool setNoteUtauFlagCurve(const juce::String& noteId, const juce::String& flag, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1284](../juce/src/ProjectModel.h#L1284) |
| `void setNotesRegionFlags(const std::vector<juce::String>& noteIds, bool split, const juce::String& first, const juce::String& second, const juce::String& third, const juce::String& fourth)` | 业务／适配 | [ProjectModel.h:1286](../juce/src/ProjectModel.h#L1286) |
| `void setNotesUtauJieSplitCleared(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1290](../juce/src/ProjectModel.h#L1290) |
| `void setNotesUtauJieSplit(const std::vector<juce::String>& noteIds, double first, double second, double third)` | 业务／适配 | [ProjectModel.h:1291](../juce/src/ProjectModel.h#L1291) |
| `void clearNotesUtauJieSplit(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1293](../juce/src/ProjectModel.h#L1293) |
| `void setTrackEditingType(const juce::String& trackId, TrackType type, std::optional<PitchAlgorithm> algorithm = {}, std::optional<UtauMode> mode = {})` | 业务／适配 | [ProjectModel.h:1294](../juce/src/ProjectModel.h#L1294) |
| `void setTrackPitchAlgorithm(const juce::String& trackId, PitchAlgorithm algorithm, std::optional<UtauMode> mode = {})` | 业务／适配 | [ProjectModel.h:1296](../juce/src/ProjectModel.h#L1296) |
| `void setTrackStretchAlgorithm(const juce::String& trackId, StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1298](../juce/src/ProjectModel.h#L1298) |
| `void setPitchAlgorithm(PitchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1299](../juce/src/ProjectModel.h#L1299) |
| `void setStretchAlgorithm(StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1300](../juce/src/ProjectModel.h#L1300) |
| `void setTrackMld5UseNativeGrid(const juce::String& trackId, bool nativeGrid)` | 业务／适配 | [ProjectModel.h:1301](../juce/src/ProjectModel.h#L1301) |
| `void setTrackRenderOrder(const juce::String& trackId, std::optional<RenderOrder> order, std::optional<bool> mergeContiguous = {})` | 业务／适配 | [ProjectModel.h:1302](../juce/src/ProjectModel.h#L1302) |
| `void setRenderOrder(RenderOrder order)` | 业务／适配 | [ProjectModel.h:1304](../juce/src/ProjectModel.h#L1304) |
| `void moveClip(const juce::String& clipId, double startSeconds)` | 业务／适配 | [ProjectModel.h:1305](../juce/src/ProjectModel.h#L1305) |
| `bool canSplitClip(const juce::String& clipId, double absoluteSeconds) const` | 业务／适配 | [ProjectModel.h:1306](../juce/src/ProjectModel.h#L1306) |
| `juce::String splitClip(const juce::String& clipId, double absoluteSeconds)` | 业务／适配 | [ProjectModel.h:1309](../juce/src/ProjectModel.h#L1309) |
| `juce::String duplicateClip(const juce::String& clipId, double startSeconds = -1.0, const juce::String& targetTrackId = {})` | 业务／适配 | [ProjectModel.h:1310](../juce/src/ProjectModel.h#L1310) |
| `void resizeClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1313](../juce/src/ProjectModel.h#L1313) |
| `bool trimClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1315](../juce/src/ProjectModel.h#L1315) |
| `bool setClipEditableLength(const juce::String& clipId, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1316](../juce/src/ProjectModel.h#L1316) |
| `void setClipGain(const juce::String& clipId, float gain)` | 业务／适配 | [ProjectModel.h:1317](../juce/src/ProjectModel.h#L1317) |
| `void setClipFades(const juce::String& clipId, std::optional<double> fadeInSeconds, std::optional<double> fadeOutSeconds)` | 业务／适配 | [ProjectModel.h:1318](../juce/src/ProjectModel.h#L1318) |
| `bool setNativeCrossfade(const juce::String& trackId, NativeCrossfadeSetting setting, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1320](../juce/src/ProjectModel.h#L1320) |
| `void setClipMuted(const juce::String& clipId, bool muted)` | 业务／适配 | [ProjectModel.h:1322](../juce/src/ProjectModel.h#L1322) |
| `void setClipNoteHints(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1323](../juce/src/ProjectModel.h#L1323) |
| `void setClipNormalDisplay(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1324](../juce/src/ProjectModel.h#L1324) |
| `void removeClip(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1325](../juce/src/ProjectModel.h#L1325) |
| `void removeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1326](../juce/src/ProjectModel.h#L1326) |
| `bool canMergeClips(const std::vector<juce::String>& clipIds) const` | 业务／适配 | [ProjectModel.h:1327](../juce/src/ProjectModel.h#L1327) |
| `juce::String mergeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1328](../juce/src/ProjectModel.h#L1328) |
| `void moveClips(const std::vector<juce::String>& clipIds, double deltaSeconds, int trackDelta = 0)` | 业务／适配 | [ProjectModel.h:1329](../juce/src/ProjectModel.h#L1329) |
| `void removeTrack(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1330](../juce/src/ProjectModel.h#L1330) |
| `bool moveTrackBefore(const juce::String& trackId, const juce::String& beforeTrackId)` | 业务／适配 | [ProjectModel.h:1332](../juce/src/ProjectModel.h#L1332) |
| `void transposeNote(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1333](../juce/src/ProjectModel.h#L1333) |
| `void transposeNotes(const std::vector<juce::String>& noteIds, float semitones)` | 业务／适配 | [ProjectModel.h:1334](../juce/src/ProjectModel.h#L1334) |
| `bool moveUtauNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1338](../juce/src/ProjectModel.h#L1338) |
| `bool moveNativeNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1342](../juce/src/ProjectModel.h#L1342) |
| `bool trimNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1344](../juce/src/ProjectModel.h#L1344) |
| `bool resizeNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1345](../juce/src/ProjectModel.h#L1345) |
| `bool scaleNativeNotes(const std::vector<juce::String>& noteIds, const juce::String& draggedId, double deltaSeconds, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1346](../juce/src/ProjectModel.h#L1346) |
| `bool stretchNativeNoteBoundary(const juce::String& leftId, const juce::String& rightId, double deltaSeconds, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1348](../juce/src/ProjectModel.h#L1348) |
| `bool alignNotePreutteranceToGrid(const juce::String& noteId, double quarterStep, juce::String& error)` | 业务／适配 | [ProjectModel.h:1352](../juce/src/ProjectModel.h#L1352) |
| `void setNotesMidi(const std::vector<juce::String>& noteIds, float midiNote)` | 业务／适配 | [ProjectModel.h:1353](../juce/src/ProjectModel.h#L1353) |
| `void averageNotesMidi(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1354](../juce/src/ProjectModel.h#L1354) |
| `void quantizeNotesMidi(const std::vector<juce::String>& noteIds, float stepSemitones = 1.0f)` | 业务／适配 | [ProjectModel.h:1355](../juce/src/ProjectModel.h#L1355) |
| `std::vector<juce::String> notesOverlapping( const juce::String& clipId, double fromSeconds, double toSeconds) const` | 业务／适配 | [ProjectModel.h:1359](../juce/src/ProjectModel.h#L1359) |
| `std::vector<juce::String> insertNotes( const juce::String& clipId, const std::vector<NoteData>& noteTemplates, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1361](../juce/src/ProjectModel.h#L1361) |
| `std::vector<juce::String> insertNativeAudioClips( const juce::String& trackId, const std::vector<ClipData>& templates, const std::vector<NativeConnection>& connections, double atSeconds)` | 业务／适配 | [ProjectModel.h:1364](../juce/src/ProjectModel.h#L1364) |
| `std::vector<juce::String> duplicateNotes( const std::vector<juce::String>& noteIds, const juce::String& targetClipId, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1367](../juce/src/ProjectModel.h#L1367) |
| `void resizeNote(const juce::String& noteId, double newStart, double newDuration)` | 业务／适配 | [ProjectModel.h:1370](../juce/src/ProjectModel.h#L1370) |
| `juce::String splitNote(const juce::String& noteId, double localSeconds)` | 业务／适配 | [ProjectModel.h:1371](../juce/src/ProjectModel.h#L1371) |
| `std::vector<juce::String> splitNativeNotesAt( const std::vector<juce::String>& noteIds, double absoluteSeconds)` | 业务／适配 | [ProjectModel.h:1373](../juce/src/ProjectModel.h#L1373) |
| `std::vector<juce::String> separateNotesAsTrills(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1375](../juce/src/ProjectModel.h#L1375) |
| `std::vector<juce::String> removeNativeSeparations( const juce::String& leftId, const juce::String& rightId, const std::vector<juce::String>& selected)` | 业务／适配 | [ProjectModel.h:1376](../juce/src/ProjectModel.h#L1376) |
| `bool setNativeSeparationHard(const juce::String& leftId, const juce::String& rightId, bool hard, juce::String& error)` | 业务／适配 | [ProjectModel.h:1378](../juce/src/ProjectModel.h#L1378) |
| `bool moveNativeSeparations(const juce::String& leftId, const juce::String& rightId, double deltaSeconds, const std::vector<juce::String>& selected, juce::String& error)` | 业务／适配 | [ProjectModel.h:1380](../juce/src/ProjectModel.h#L1380) |
| `juce::String mergeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1382](../juce/src/ProjectModel.h#L1382) |
| `bool canJoinNativeNotes(const juce::String&,const juce::String&) const` | 业务／适配 | [ProjectModel.h:1383](../juce/src/ProjectModel.h#L1383) |
| `juce::String joinNativeNotes(const juce::String&,const juce::String&)` | 业务／适配 | [ProjectModel.h:1384](../juce/src/ProjectModel.h#L1384) |
| `void setNotesConnection(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1387](../juce/src/ProjectModel.h#L1387) |
| `bool setNotesPortamento(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error, double durationSeconds = 0.1)` | 业务／适配 | [ProjectModel.h:1390](../juce/src/ProjectModel.h#L1390) |
| `bool setConnectionPitchCurve(const juce::String& connectionId, std::vector<PitchCurveEditPoint> absolutePoints, juce::String& error)` | 业务／适配 | [ProjectModel.h:1396](../juce/src/ProjectModel.h#L1396) |
| `bool setConnectionPitchPoint(const juce::String& connectionId, int pointIndex, PitchCurveEditPoint absolutePoint, juce::String& error)` | 业务／适配 | [ProjectModel.h:1398](../juce/src/ProjectModel.h#L1398) |
| `bool disconnectNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1400](../juce/src/ProjectModel.h#L1400) |
| `bool linkNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1401](../juce/src/ProjectModel.h#L1401) |
| `bool setNativeAudioOverlap(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1402](../juce/src/ProjectModel.h#L1402) |
| `juce::String insertPrefixNote(const juce::String& noteId, double targetOverlapSeconds)` | 业务／适配 | [ProjectModel.h:1407](../juce/src/ProjectModel.h#L1407) |
| `void setNoteModulation(const juce::String& noteId, float modulation)` | 业务／适配 | [ProjectModel.h:1409](../juce/src/ProjectModel.h#L1409) |
| `void setNoteDrift(const juce::String& noteId, float drift)` | 业务／适配 | [ProjectModel.h:1410](../juce/src/ProjectModel.h#L1410) |
| `void setNoteTension(const juce::String& noteId, float tension)` | 业务／适配 | [ProjectModel.h:1411](../juce/src/ProjectModel.h#L1411) |
| `void setNoteBreath(const juce::String& noteId, float breath)` | 业务／适配 | [ProjectModel.h:1412](../juce/src/ProjectModel.h#L1412) |
| `void setNoteFormant(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1413](../juce/src/ProjectModel.h#L1413) |
| `void setNoteGain(const juce::String& noteId, float gain)` | 业务／适配 | [ProjectModel.h:1414](../juce/src/ProjectModel.h#L1414) |
| `bool setNoteGains(const std::map<juce::String, float>& gains, std::optional<std::uint64_t> expectedRevision = {})` | 业务／适配 | [ProjectModel.h:1415](../juce/src/ProjectModel.h#L1415) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode)` | 业务／适配 | [ProjectModel.h:1417](../juce/src/ProjectModel.h#L1417) |
| `bool setNotesNativeEnvelope(const std::vector<juce::String>& noteIds, const backend::NativeEnvelopeSettings& settings)` | 业务／适配 | [ProjectModel.h:1418](../juce/src/ProjectModel.h#L1418) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode, const backend::TailFadeSettings& settings)` | 业务／适配 | [ProjectModel.h:1419](../juce/src/ProjectModel.h#L1419) |
| `void setNotesAmplitudeEnvelopeBase(const std::vector<juce::String>& noteIds, float basePercent)` | 业务／适配 | [ProjectModel.h:1421](../juce/src/ProjectModel.h#L1421) |
| `bool editTimeHandle(const juce::String& noteId, double from, double to, bool release, std::uint64_t expectedRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1423](../juce/src/ProjectModel.h#L1423) |
| `void setNoteAttack(const juce::String& noteId, std::optional<double> consonantSeconds, std::optional<float> attackSpeed)` | 业务／适配 | [ProjectModel.h:1425](../juce/src/ProjectModel.h#L1425) |
| `void setNoteLabel(const juce::String& noteId, const juce::String& label)` | 业务／适配 | [ProjectModel.h:1427](../juce/src/ProjectModel.h#L1427) |
| `int convertTrackLyricsToPinyin(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1431](../juce/src/ProjectModel.h#L1431) |
| `void setNoteLabels(const std::vector<std::pair<juce::String, juce::String>>& labels)` | 业务／适配 | [ProjectModel.h:1435](../juce/src/ProjectModel.h#L1435) |
| `void setNoteUtauFlags(const juce::String& noteId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1439](../juce/src/ProjectModel.h#L1439) |
| `bool setNotesNativeWcsFlags(const std::vector<juce::String>& noteIds, const juce::String& flags, juce::String& error)` | 业务／适配 | [ProjectModel.h:1440](../juce/src/ProjectModel.h#L1440) |
| `bool setNotesNativeWcsControls(const std::vector<juce::String>& ids, std::optional<PitchAlgorithm> kernel, const std::optional<juce::String>& flags, juce::String& error)` | 业务／适配 | [ProjectModel.h:1441](../juce/src/ProjectModel.h#L1441) |
| `void setNotesUtauFlags(const std::vector<juce::String>& noteIds, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1443](../juce/src/ProjectModel.h#L1443) |
| `void setNotesUtauConsonantVelocity(const std::vector<juce::String>& noteIds, int velocity, bool releasePinnedTiming = false)` | 业务／适配 | [ProjectModel.h:1447](../juce/src/ProjectModel.h#L1447) |
| `void setNoteUtauOto(const juce::String& noteId, const backend::UtauOtoOverride& oto)` | 业务／适配 | [ProjectModel.h:1474](../juce/src/ProjectModel.h#L1474) |
| `bool setNoteUtauOtoChecked(const juce::String& noteId, std::uint64_t expectedRevision, const backend::UtauOtoOverride& value, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1477](../juce/src/ProjectModel.h#L1477) |
| `void clearNotesUtauOto(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1482](../juce/src/ProjectModel.h#L1482) |
| `void setNotesUtauStp(const std::vector<juce::String>& noteIds, double seconds)` | 业务／适配 | [ProjectModel.h:1484](../juce/src/ProjectModel.h#L1484) |
| `void setNoteUtauTimingOverrides(const juce::String& noteId, bool enabled, double preutteranceSeconds, double overlapSeconds)` | 业务／适配 | [ProjectModel.h:1485](../juce/src/ProjectModel.h#L1485) |
| `void setNoteRobustPitchCurve(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:1488](../juce/src/ProjectModel.h#L1488) |
| `bool rememberDiffSingerParameters(const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1489](../juce/src/ProjectModel.h#L1489) |
| `bool applyDiffSingerParameters(std::uint64_t expectedRevision, const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1490](../juce/src/ProjectModel.h#L1490) |
| `bool setDiffSingerParameterCurve(const juce::String& id, const juce::String& key, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1492](../juce/src/ProjectModel.h#L1492) |
| `bool setDiffSingerPitchOffset(const juce::String& noteId, std::vector<PitchCurveEditPoint> points)` | 业务／适配 | [ProjectModel.h:1494](../juce/src/ProjectModel.h#L1494) |
| `bool setNotePitchCurve(const juce::String& noteId, std::vector<PitchCurveEditPoint> points, bool storeControlPoints = false, bool authorPitchSupport = false)` | 业务／适配 | [ProjectModel.h:1496](../juce/src/ProjectModel.h#L1496) |
| `bool applyDiffSingerTiming(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, juce::String>>& timings)` | 业务／适配 | [ProjectModel.h:1499](../juce/src/ProjectModel.h#L1499) |
| `bool applyDiffSingerPronunciation(std::uint64_t expectedRevision, const juce::String& trackId, const std::vector<std::pair<juce::String, juce::String>>& readings, const juce::String& dictionary)` | 业务／适配 | [ProjectModel.h:1501](../juce/src/ProjectModel.h#L1501) |
| `bool restoreDiffSingerPitchPoint(std::uint64_t expectedRevision, const juce::String& noteId, const std::vector<PitchCurveEditPoint>& displayedPoints, int index)` | 业务／适配 | [ProjectModel.h:1503](../juce/src/ProjectModel.h#L1503) |
| `bool applyDiffSingerPitch(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, std::vector<PitchCurveEditPoint>>>& curves, bool preserveOutsideNoteHandles = false)` | 业务／适配 | [ProjectModel.h:1505](../juce/src/ProjectModel.h#L1505) |
| `void setDiffSingerOptions(const juce::String& trackId, const juce::String& language, const juce::String& speaker)` | 业务／适配 | [ProjectModel.h:1508](../juce/src/ProjectModel.h#L1508) |
| `bool setNoteAmplitudeEnvelope(const juce::String& noteId, std::vector<AmplitudeEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1510](../juce/src/ProjectModel.h#L1510) |
| `int crossfadeNotes(std::vector<CrossfadeSpan> spans, std::uint64_t expectedRevision, bool curved = false)` | 业务／适配 | [ProjectModel.h:1522](../juce/src/ProjectModel.h#L1522) |
| `bool rememberCvvcPhonemes(const std::vector<std::pair<juce::String,juce::String>>& caches, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1523](../juce/src/ProjectModel.h#L1523) |
| `bool setNotesAmplitudeEnvelopes( std::vector<std::pair<juce::String, std::vector<AmplitudeEnvelopePoint>>> envelopes)` | 业务／适配 | [ProjectModel.h:1525](../juce/src/ProjectModel.h#L1525) |
| `static PlannedNote plannedNoteFor(double startSeconds, double requestedSeconds, double clipSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:1551](../juce/src/ProjectModel.h#L1551) |
| `juce::String addClip(const juce::String& trackId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1559](../juce/src/ProjectModel.h#L1559) |
| `bool canAddEmptyTuningClip(const juce::String& trackId, double startSeconds) const` | 业务／适配 | [ProjectModel.h:1561](../juce/src/ProjectModel.h#L1561) |
| `juce::String addEmptyTuningClip(const juce::String& trackId, double startSeconds, double durationSeconds = 10.0)` | 业务／适配 | [ProjectModel.h:1563](../juce/src/ProjectModel.h#L1563) |
| `static std::vector<std::size_t> regionsToImport( const std::vector<RegionSpan>& regions)` | 业务／适配 | [ProjectModel.h:1580](../juce/src/ProjectModel.h#L1580) |
| `bool initializeNativeNotePitch(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1597](../juce/src/ProjectModel.h#L1597) |
| `void flattenNotePitch(const std::vector<juce::String>& noteIds, bool snapNativeToSemitone = false)` | 业务／适配 | [ProjectModel.h:1598](../juce/src/ProjectModel.h#L1598) |
| `bool restoreNativeSourcePitch(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1599](../juce/src/ProjectModel.h#L1599) |
| `static double firstFreeStartFrom(double startSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:1600](../juce/src/ProjectModel.h#L1600) |
| `juce::String addNote(const juce::String& preferredClipId, double absoluteStart, double duration, float midiNote)` | 业务／适配 | [ProjectModel.h:1603](../juce/src/ProjectModel.h#L1603) |
| `juce::String addNoteToEmptyTrack(const juce::String& trackId, double absoluteStart, double duration, float midiNote, double seedSeconds)` | 业务／适配 | [ProjectModel.h:1605](../juce/src/ProjectModel.h#L1605) |
| `juce::String addNoteFrom(const juce::String& preferredClipId, double absoluteFromSeconds, double maximumDuration, float midiNote)` | 业务／适配 | [ProjectModel.h:1613](../juce/src/ProjectModel.h#L1613) |
| `void removeNote(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1616](../juce/src/ProjectModel.h#L1616) |
| `void removeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1617](../juce/src/ProjectModel.h#L1617) |
| `void removeNotesRippling(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1621](../juce/src/ProjectModel.h#L1621) |
| `void insertGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:1625](../juce/src/ProjectModel.h#L1625) |
| `void closeGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:1628](../juce/src/ProjectModel.h#L1628) |
| `void toggleNoteConnection(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1629](../juce/src/ProjectModel.h#L1629) |
| `MaterialUpdateReport applySourceSettingsWithReport( const juce::File& source, const std::vector<SampleRegionSetting>& rows, bool apply = true)` | 业务／适配 | [ProjectModel.h:1650](../juce/src/ProjectModel.h#L1650) |
| `void applySourceSettings(const juce::File& source, const std::vector<SampleRegionSetting>& rows)` | 业务／适配 | [ProjectModel.h:1653](../juce/src/ProjectModel.h#L1653) |
| `void setNoteMaterialLocalOverride(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:1655](../juce/src/ProjectModel.h#L1655) |
| `bool getNoteMaterialLocalBinding(const juce::String& noteId, NoteMaterialLocalBinding&, SampleRegionSetting& row, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1667](../juce/src/ProjectModel.h#L1667) |
| `bool applyNoteMaterialLocalRow(const NoteMaterialLocalBinding&, const SampleRegionSetting&, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1669](../juce/src/ProjectModel.h#L1669) |
| `bool restoreNoteMaterialLocalRow(const NoteMaterialLocalBinding&, SampleRegionSetting& restored, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1671](../juce/src/ProjectModel.h#L1671) |
| `static bool makeClassicNoteMaterialOto(const SampleRegionSetting&, backend::UtauOtoOverride&, juce::String& error)` | 业务／适配 | [ProjectModel.h:1674](../juce/src/ProjectModel.h#L1674) |
| `MaterialSourceReplacementReport replaceNoteMaterialSource( const juce::String& noteId, const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const juce::String& audioId, const juce::String& regionId, const juce::String& chosenAlias, juce::String& error, bool apply = true)` | 业务／适配 | [ProjectModel.h:1694](../juce/src/ProjectModel.h#L1694) |
| `std::vector<MaterialSourceBindingTicket> pendingMaterialSourceAnalyses() const` | 业务／适配 | [ProjectModel.h:1699](../juce/src/ProjectModel.h#L1699) |
| `bool completeMaterialSourceAnalysis(const MaterialSourceBindingTicket& ticket, const std::vector<NoteData>& fullFileSourceNotes, juce::String& error, NativeSourcePitchReference sourcePitch = {})` | 业务／适配 | [ProjectModel.h:1704](../juce/src/ProjectModel.h#L1704) |
| `bool save(const juce::File& file, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1707](../juce/src/ProjectModel.h#L1707) |
| `juce::String ttsStagingId() const` | 业务／适配 | [ProjectModel.h:1708](../juce/src/ProjectModel.h#L1708) |
| `bool saveWithPendingTts(const juce::File& file, const juce::File& pending, juce::String& error)` | 业务／适配 | [ProjectModel.h:1709](../juce/src/ProjectModel.h#L1709) |
| `bool load(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1710](../juce/src/ProjectModel.h#L1710) |
| `static bool saveRecoverySnapshot(const ProjectData& data, const juce::File& recoveryFile, const juce::File& originalFile, juce::String& error)` | 业务／适配 | [ProjectModel.h:1711](../juce/src/ProjectModel.h#L1711) |

## AudioEngine（82 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit AudioEngine(bool initialiseOutputDevice = true)` | 生命周期 | [AudioEngine.h:71](../juce/src/AudioEngine.h#L71) |
| `~AudioEngine() override` | 生命周期 | [AudioEngine.h:72](../juce/src/AudioEngine.h#L72) |
| `void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override` | 业务／适配 | [AudioEngine.h:74](../juce/src/AudioEngine.h#L74) |
| `void releaseResources() override` | 业务／适配 | [AudioEngine.h:75](../juce/src/AudioEngine.h#L75) |
| `void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override` | 业务／适配 | [AudioEngine.h:76](../juce/src/AudioEngine.h#L76) |
| `void syncProject(const ProjectData& project, bool forExport = false, WavExportComponent component = WavExportComponent::full)` | 业务／适配 | [AudioEngine.h:79](../juce/src/AudioEngine.h#L79) |
| `static juce::String componentExportIssue(const ProjectData& project, const juce::File& engine, const juce::String& trackId = {}, const std::vector<juce::String>& noteIds = {}, juce::Range<double> range = {}, const juce::String& auditionTrack = {}, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:81](../juce/src/AudioEngine.h#L81) |
| `void setPlayUntil(double seconds)` | 业务／适配 | [AudioEngine.h:88](../juce/src/AudioEngine.h#L88) |
| `void setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds)` | 业务／适配 | [AudioEngine.h:89](../juce/src/AudioEngine.h#L89) |
| `void setAuditionTrack(const juce::String& trackId)` | 业务／适配 | [AudioEngine.h:93](../juce/src/AudioEngine.h#L93) |
| `static bool trackIsAudible(bool muted, bool solo, bool anySolo, bool referenceOnly, bool beingWorkedOn)` | 业务／适配 | [AudioEngine.h:96](../juce/src/AudioEngine.h#L96) |
| `int selectEveryUtauNote(const ProjectData& project)` | 业务／适配 | [AudioEngine.h:102](../juce/src/AudioEngine.h#L102) |
| `bool selectAllRenderedUtauNotes(const ProjectData& project)` | 业务／适配 | [AudioEngine.h:103](../juce/src/AudioEngine.h#L103) |
| `void setHifiganModelDirectory(const juce::File& directory)` | 业务／适配 | [AudioEngine.h:104](../juce/src/AudioEngine.h#L104) |
| `static juce::File configuredUtauResampler(const juce::String& path)` | 业务／适配 | [AudioEngine.h:107](../juce/src/AudioEngine.h#L107) |
| `void applyUtauOutputPreferences(const juce::PropertySet& settings)` | 业务／适配 | [AudioEngine.h:108](../juce/src/AudioEngine.h#L108) |
| `bool utauResamplerDisappeared() const` | 业务／适配 | [AudioEngine.h:109](../juce/src/AudioEngine.h#L109) |
| `void setUtauResamplerFile(const juce::File& executable)` | 业务／适配 | [AudioEngine.h:110](../juce/src/AudioEngine.h#L110) |
| `void setUtauOutputDefaults(UtauOutputEngine engine, const juce::File& wavtool)` | 业务／适配 | [AudioEngine.h:111](../juce/src/AudioEngine.h#L111) |
| `UtauOutputEngine currentUtauOutputEngine() const` | 业务／适配 | [AudioEngine.h:112](../juce/src/AudioEngine.h#L112) |
| `juce::File currentUtauWavtoolFile() const` | 业务／适配 | [AudioEngine.h:113](../juce/src/AudioEngine.h#L113) |
| `juce::String outputEngineDisplayName(const TrackData& track) const` | 业务／适配 | [AudioEngine.h:114](../juce/src/AudioEngine.h#L114) |
| `static juce::File bundledUtauResampler( const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:117](../juce/src/AudioEngine.h#L117) |
| `static juce::File resolveUtauResampler( const juce::String& configured, const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:120](../juce/src/AudioEngine.h#L120) |
| `juce::File diagnosticUtauResamplerFile() const` | 诊断 | [AudioEngine.h:124](../juce/src/AudioEngine.h#L124) |
| `juce::File currentUtauResamplerFile() const` | 业务／适配 | [AudioEngine.h:128](../juce/src/AudioEngine.h#L128) |
| `void setInferenceConfiguration(backend::InferenceBackend inference, int deviceIndex)` | 业务／适配 | [AudioEngine.h:132](../juce/src/AudioEngine.h#L132) |
| `std::optional<double> probeDuration(const juce::File& file)` | 业务／适配 | [AudioEngine.h:133](../juce/src/AudioEngine.h#L133) |
| `bool setAuditionFile(const juce::File& file)` | 业务／适配 | [AudioEngine.h:134](../juce/src/AudioEngine.h#L134) |
| `void clearAuditionFile()` | 业务／适配 | [AudioEngine.h:135](../juce/src/AudioEngine.h#L135) |
| `void play()` | 业务／适配 | [AudioEngine.h:137](../juce/src/AudioEngine.h#L137) |
| `void stop()` | 业务／适配 | [AudioEngine.h:138](../juce/src/AudioEngine.h#L138) |
| `void setPosition(double seconds)` | 业务／适配 | [AudioEngine.h:139](../juce/src/AudioEngine.h#L139) |
| `double position() const` | 业务／适配 | [AudioEngine.h:140](../juce/src/AudioEngine.h#L140) |
| `float trackPeak(const juce::String& trackId) const` | 业务／适配 | [AudioEngine.h:141](../juce/src/AudioEngine.h#L141) |
| `std::optional<double> renderProgress() const` | 业务／适配 | [AudioEngine.h:142](../juce/src/AudioEngine.h#L142) |
| `bool playbackNeedsRender(double lookAheadSeconds = 0.75) const` | 业务／适配 | [AudioEngine.h:145](../juce/src/AudioEngine.h#L145) |
| `bool hasPlayableRenderedAudio() const` | 业务／适配 | [AudioEngine.h:146](../juce/src/AudioEngine.h#L146) |
| `bool hasCurrentRenderedAudio() const` | 业务／适配 | [AudioEngine.h:147](../juce/src/AudioEngine.h#L147) |
| `bool rewindToFirstPlayableRenderedAudio(double leadInSeconds = 0.03)` | 业务／适配 | [AudioEngine.h:148](../juce/src/AudioEngine.h#L148) |
| `juce::String activeRenderBackends() const` | 业务／适配 | [AudioEngine.h:149](../juce/src/AudioEngine.h#L149) |
| `juce::String activeRenderWarnings() const` | 业务／适配 | [AudioEngine.h:150](../juce/src/AudioEngine.h#L150) |
| `static juce::StringArray renderCapabilityWarnings( const ProjectData& project, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:156](../juce/src/AudioEngine.h#L156) |
| `static bool clipsJoinAt(const ClipData& clip, const ClipData& neighbour, bool asNext)` | 业务／适配 | [AudioEngine.h:168](../juce/src/AudioEngine.h#L168) |
| `static std::vector<std::vector<const ClipData*>> glideChains( const std::vector<const ClipData*>& orderedClips)` | 业务／适配 | [AudioEngine.h:176](../juce/src/AudioEngine.h#L176) |
| `static backend::Mld5FileRenderRequest mergedRequestFor( const std::vector<const ClipData*>& group, const TrackData& track, const juce::File& hifiganModelDirectory, const backend::OrtExecutionConfig& inference, std::optional<bool> legacyUvCarrier = {}, bool skipSharedPitch = false, const SharedPitchLines* sharedLines = nullptr)` | 业务／适配 | [AudioEngine.h:182](../juce/src/AudioEngine.h#L182) |
| `void setDiagnosticNsfRendering(bool incrementalRender, bool legacyUvCarrier = false, bool skipSharedPitch = false)` | 业务／适配 | [AudioEngine.h:192](../juce/src/AudioEngine.h#L192) |
| `void setDiagnosticNativeSeamTrace(NativeSeamTrace* trace)` | 业务／适配 | [AudioEngine.h:202](../juce/src/AudioEngine.h#L202) |
| `void setDiagnosticUtauTimelinePitch(bool enabled)` | 业务／适配 | [AudioEngine.h:203](../juce/src/AudioEngine.h#L203) |
| `void setDiagnosticUtauOwnPitch(bool enabled)` | 业务／适配 | [AudioEngine.h:204](../juce/src/AudioEngine.h#L204) |
| `void setDiagnosticUtauNominalBridge(bool enabled)` | 业务／适配 | [AudioEngine.h:205](../juce/src/AudioEngine.h#L205) |
| `std::vector<VirtualRenderTrace> diagnosticVirtualTargets() const` | 诊断 | [AudioEngine.h:209](../juce/src/AudioEngine.h#L209) |
| `int diagnosticMergedPhraseCount() const` | 诊断 | [AudioEngine.h:210](../juce/src/AudioEngine.h#L210) |
| `std::uint64_t diagnosticScheduledVirtualRenders() const` | 诊断 | [AudioEngine.h:211](../juce/src/AudioEngine.h#L211) |
| `std::uint64_t diagnosticScheduledNsfUtauRenders() const` | 诊断 | [AudioEngine.h:212](../juce/src/AudioEngine.h#L212) |
| `double diagnosticRenderPriorityPosition() const` | 诊断 | [AudioEngine.h:213](../juce/src/AudioEngine.h#L213) |
| `static std::vector<ProjectedNotePitch> projectTrackNotePitch( const TrackData&, const std::vector<NativeConnection>&)` | 业务／适配 | [AudioEngine.h:231](../juce/src/AudioEngine.h#L231) |
| `static std::vector<float> diagnosticNativeTargetMidi( const ProjectData& project, int trackIndex, int clipIndex)` | 诊断 | [AudioEngine.h:237](../juce/src/AudioEngine.h#L237) |
| `static backend::Mld5FileRenderRequest diagnosticNativeRequest(const ClipData& clip,const TrackData& track)` | 诊断 | [AudioEngine.h:239](../juce/src/AudioEngine.h#L239) |
| `std::shared_ptr<const std::vector<UtauNoteWaveform>> utauNoteWaveforms() const` | 业务／适配 | [AudioEngine.h:245](../juce/src/AudioEngine.h#L245) |
| `void refreshUtauWaveforms()` | 业务／适配 | [AudioEngine.h:251](../juce/src/AudioEngine.h#L251) |
| `void refreshNativeWaveforms()` | 业务／适配 | [AudioEngine.h:252](../juce/src/AudioEngine.h#L252) |
| `std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeClipWaveforms() const` | 业务／适配 | [AudioEngine.h:253](../juce/src/AudioEngine.h#L253) |
| `static std::uint64_t nativeClipWaveformHash(const ClipData&, const TrackData&, const SharedPitchLines* preparedLines = nullptr)` | 业务／适配 | [AudioEngine.h:254](../juce/src/AudioEngine.h#L254) |
| `static std::uint64_t utauNoteRenderHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:261](../juce/src/AudioEngine.h#L261) |
| `static std::uint64_t utauNoteAudioHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:264](../juce/src/AudioEngine.h#L264) |
| `static std::uint64_t utauNotePhonemeHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:265](../juce/src/AudioEngine.h#L265) |
| `static std::uint64_t utauPhonemeMixContextHash(const TrackData& track)` | 业务／适配 | [AudioEngine.h:266](../juce/src/AudioEngine.h#L266) |
| `static std::vector<backend::UtauNoteRenderSpec> diagnosticUtauRequestNotes( const ProjectData& project, const juce::String& clipId, const std::vector<juce::String>& selection = {})` | 诊断 | [AudioEngine.h:270](../juce/src/AudioEngine.h#L270) |
| `static std::vector<backend::UtauNoteRenderSpec> utauRequestNotesForClip( const ProjectData& project, const juce::String& clipId)` | 业务／适配 | [AudioEngine.h:274](../juce/src/AudioEngine.h#L274) |
| `static backend::RequestedVoicebankFamily diagnosticUtauRequestedFamily( const ProjectData& project, const juce::String& clipId)` | 诊断 | [AudioEngine.h:276](../juce/src/AudioEngine.h#L276) |
| `static std::string diagnosticUtauRenderKey( const ProjectData& project, const juce::String& clipId, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 诊断 | [AudioEngine.h:278](../juce/src/AudioEngine.h#L278) |
| `std::unique_ptr<AudioEngine> createExportSession() const` | 业务／适配 | [AudioEngine.h:285](../juce/src/AudioEngine.h#L285) |
| `bool exportWav(const juce::File& file, juce::String& error, const juce::String& trackId = {}, double fromSeconds = 0.0, double toSeconds = 0.0, WavExportOptions options = {})` | 业务／适配 | [AudioEngine.h:286](../juce/src/AudioEngine.h#L286) |
| `double playbackSampleRate() const` | 业务／适配 | [AudioEngine.h:290](../juce/src/AudioEngine.h#L290) |
| `bool isPlaying() const` | 业务／适配 | [AudioEngine.h:291](../juce/src/AudioEngine.h#L291) |
| `juce::AudioDeviceManager& devices()` | 业务／适配 | [AudioEngine.h:292](../juce/src/AudioEngine.h#L292) |
| `bool ensureOutputDevice(juce::String& error)` | 业务／适配 | [AudioEngine.h:293](../juce/src/AudioEngine.h#L293) |
| `OutputState pollPlaybackOutput()` | 业务／适配 | [AudioEngine.h:296](../juce/src/AudioEngine.h#L296) |
| `bool outputReconnecting() const` | 业务／适配 | [AudioEngine.h:297](../juce/src/AudioEngine.h#L297) |
| `void restoreDeviceState(juce::PropertiesFile& properties)` | 业务／适配 | [AudioEngine.h:298](../juce/src/AudioEngine.h#L298) |
| `void saveDeviceState(juce::PropertiesFile& properties) const` | 业务／适配 | [AudioEngine.h:299](../juce/src/AudioEngine.h#L299) |

## SampleSettings（38 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File sidecarFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:97](../juce/src/SampleSettings.h#L97) |
| `static juce::File annotationFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:99](../juce/src/SampleSettings.h#L99) |
| `static void setMaterialRoots(const juce::StringArray& roots)` | 业务／适配 | [SampleSettings.h:100](../juce/src/SampleSettings.h#L100) |
| `static juce::StringArray materialRoots()` | 业务／适配 | [SampleSettings.h:101](../juce/src/SampleSettings.h#L101) |
| `static bool hasNativeAnnotation(const juce::File& audio, juce::String* error = nullptr)` | 业务／适配 | [SampleSettings.h:102](../juce/src/SampleSettings.h#L102) |
| `static bool copyAnnotations(const juce::File& source, const juce::File& destination, juce::String& error)` | 业务／适配 | [SampleSettings.h:104](../juce/src/SampleSettings.h#L104) |
| `static std::vector<NativeSegment> nativeSegmentsFor( const SampleRegionSetting& row)` | 业务／适配 | [SampleSettings.h:109](../juce/src/SampleSettings.h#L109) |
| `static std::vector<SampleRegionSetting> loadOrDerive(const juce::File& audio, const ProjectData& project, juce::String* error = nullptr, bool explicitLegacyMigration = false, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:113](../juce/src/SampleSettings.h#L113) |
| `static bool save(const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:118](../juce/src/SampleSettings.h#L118) |
| `static bool convertMelodyneProject(ProjectData& project, juce::StringArray& warnings, bool publishAnnotations = true)` | 业务／适配 | [SampleSettings.h:125](../juce/src/SampleSettings.h#L125) |
| `static bool importOto(const juce::File& oto, const juce::File& audio, double audioDuration, std::vector<SampleRegionSetting>& rows, juce::String& error)` | 业务／适配 | [SampleSettings.h:127](../juce/src/SampleSettings.h#L127) |
| `static bool exportOto(const juce::File& oto, const juce::File& audio, const std::vector<SampleRegionSetting>& rows, double audioDuration, juce::String& error)` | 业务／适配 | [SampleSettings.h:130](../juce/src/SampleSettings.h#L130) |
| `static bool importVoicebank(const juce::File& root, juce::StringArray& audioFiles, int& sidecarsWritten, int& regionsWritten, juce::StringArray& warnings)` | 业务／适配 | [SampleSettings.h:133](../juce/src/SampleSettings.h#L133) |
| `static backend::UtauOtoOverride noteOtoFromEntry(const VoicebankOtoEntry& entry, bool withRegions)` | 业务／适配 | [SampleSettings.h:141](../juce/src/SampleSettings.h#L141) |
| `static VoicebankOtoEntry entryWithNoteOto(VoicebankOtoEntry entry, const backend::UtauOtoOverride& oto)` | 业务／适配 | [SampleSettings.h:158](../juce/src/SampleSettings.h#L158) |
| `static std::vector<VoicebankOtoEntry> loadVoicebankOto( const juce::File& root, juce::StringArray& warnings, bool jieMode = false, bool mouMode = false, const juce::File& onlyOtoFile = {})` | 业务／适配 | [SampleSettings.h:177](../juce/src/SampleSettings.h#L177) |
| `static std::vector<VoicebankOtoEntry> loadAudioOto(const juce::File& audio, const juce::File& root, UtauMode mode, juce::StringArray& warnings)` | 业务／适配 | [SampleSettings.h:182](../juce/src/SampleSettings.h#L182) |
| `static std::optional<ClipData> nativeAudioFromOto(const VoicebankOtoEntry& entry, UtauMode mode, double sourceDurationSeconds)` | 业务／适配 | [SampleSettings.h:185](../juce/src/SampleSettings.h#L185) |
| `static std::uint64_t voicebankFilesRevision()` | 业务／适配 | [SampleSettings.h:191](../juce/src/SampleSettings.h#L191) |
| `static bool updateVoicebankOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:192](../juce/src/SampleSettings.h#L192) |
| `static bool deleteVoicebankOtoEntries(const std::vector<VoicebankOtoEntry>& entries, juce::String& error)` | 业务／适配 | [SampleSettings.h:197](../juce/src/SampleSettings.h#L197) |
| `static bool setMouRegionCount(const std::vector<VoicebankOtoEntry>& entries, int count, juce::String& error)` | 业务／适配 | [SampleSettings.h:199](../juce/src/SampleSettings.h#L199) |
| `static juce::File jieClassicOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:204](../juce/src/SampleSettings.h#L204) |
| `static bool updateJieVoicebankOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:205](../juce/src/SampleSettings.h#L205) |
| `static bool duplicateVoicebankOtoEntry(const VoicebankOtoEntry& source, const juce::String& newAlias, bool jieMode, juce::String& error)` | 业务／适配 | [SampleSettings.h:210](../juce/src/SampleSettings.h#L210) |
| `static juce::String entryLookupName(const VoicebankOtoEntry& entry)` | 业务／适配 | [SampleSettings.h:218](../juce/src/SampleSettings.h#L218) |
| `static int findEntryForAlias(const std::vector<VoicebankOtoEntry>& entries, const juce::String& alias)` | 业务／适配 | [SampleSettings.h:221](../juce/src/SampleSettings.h#L221) |
| `static juce::File jieOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:223](../juce/src/SampleSettings.h#L223) |
| `static void mergeJieOto(std::vector<VoicebankOtoEntry>& entries)` | 业务／适配 | [SampleSettings.h:225](../juce/src/SampleSettings.h#L225) |
| `static void mergeMouOto(std::vector<VoicebankOtoEntry>& entries)` | 业务／适配 | [SampleSettings.h:228](../juce/src/SampleSettings.h#L228) |
| `static int mouRegionCount(const juce::String& classes)` | 业务／适配 | [SampleSettings.h:231](../juce/src/SampleSettings.h#L231) |
| `static juce::String mouClassesForCount(const juce::String& classes, int count)` | 业务／适配 | [SampleSettings.h:235](../juce/src/SampleSettings.h#L235) |
| `static bool updateMouOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:239](../juce/src/SampleSettings.h#L239) |
| `static bool createMouOto(const juce::File& root, int& written, int& kept, int& merged, juce::String& error)` | 业务／适配 | [SampleSettings.h:247](../juce/src/SampleSettings.h#L247) |
| `static juce::File mouOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:249](../juce/src/SampleSettings.h#L249) |
| `static bool createJieOto(const juce::File& root, int& written, int& kept, juce::String& error)` | 业务／适配 | [SampleSettings.h:252](../juce/src/SampleSettings.h#L252) |
| `static bool createJieOtoFromMou(const juce::File& root, JieFromMouResult& result, juce::String& error)` | 业务／适配 | [SampleSettings.h:257](../juce/src/SampleSettings.h#L257) |
| `static bool updateJieOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:259](../juce/src/SampleSettings.h#L259) |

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

## AnalysisService（9 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static AnalysisConfig configFromProperties(const juce::PropertiesFile* properties)` | 业务／适配 | [backend/AnalysisService.h:51](../juce/src/backend/AnalysisService.h#L51) |
| `static AnalysisConfig configFromEnvironment()` | 业务／适配 | [backend/AnalysisService.h:52](../juce/src/backend/AnalysisService.h#L52) |
| `static AnalysisStatus status(const AnalysisConfig& config)` | 业务／适配 | [backend/AnalysisService.h:53](../juce/src/backend/AnalysisService.h#L53) |
| `static juce::String materialConfigSignature(const AnalysisConfig& config)` | 业务／适配 | [backend/AnalysisService.h:55](../juce/src/backend/AnalysisService.h#L55) |
| `static AnalysisResult analyse(const juce::File& file, const AnalysisConfig& config, juce::String& error, Progress progress = {})` | 业务／适配 | [backend/AnalysisService.h:56](../juce/src/backend/AnalysisService.h#L56) |
| `static std::size_t applySourcePitch(ClipData& clip, const std::vector<NoteData>& sourceNotes, NativeSourcePitchReference sourcePitch = {})` | 业务／适配 | [backend/AnalysisService.h:60](../juce/src/backend/AnalysisService.h#L60) |
| `static bool canRefreshSourcePitch(const ClipData& parent)` | 业务／适配 | [backend/AnalysisService.h:64](../juce/src/backend/AnalysisService.h#L64) |
| `static bool reanalyseProjectSourcePitch(ProjectData& project, const AnalysisConfig& config, juce::String& error, Progress progress = {}, AnalysisStatus* usedStatus = nullptr, bool forceRefresh = false)` | 业务／适配 | [backend/AnalysisService.h:65](../juce/src/backend/AnalysisService.h#L65) |
| `static juce::String backendText(const AnalysisStatus& status)` | 业务／适配 | [backend/AnalysisService.h:71](../juce/src/backend/AnalysisService.h#L71) |

## RenderService（13 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `RenderService()` | 生命周期 | [backend/RenderService.h:121](../juce/src/backend/RenderService.h#L121) |
| `~RenderService()` | 生命周期 | [backend/RenderService.h:122](../juce/src/backend/RenderService.h#L122) |
| `void renderMld5(Mld5RenderRequest request, Completion completion)` | 业务／适配 | [backend/RenderService.h:123](../juce/src/backend/RenderService.h#L123) |
| `void renderMld5File(Mld5FileRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:124](../juce/src/backend/RenderService.h#L124) |
| `void renderUtau(UtauRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:126](../juce/src/backend/RenderService.h#L126) |
| `void renderNsfUtau(UtauRenderRequest request, juce::File modelDirectory, OrtExecutionConfig execution, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:132](../juce/src/backend/RenderService.h#L132) |
| `void cancelAll()` | 业务／适配 | [backend/RenderService.h:135](../juce/src/backend/RenderService.h#L135) |
| `bool hasUnhandledFailure() const noexcept` | 业务／适配 | [backend/RenderService.h:136](../juce/src/backend/RenderService.h#L136) |
| `bool hasActiveJobs()` | 业务／适配 | [backend/RenderService.h:137](../juce/src/backend/RenderService.h#L137) |
| `void setPlaybackPosition(double seconds) noexcept` | 业务／适配 | [backend/RenderService.h:138](../juce/src/backend/RenderService.h#L138) |
| `void beginUpdate()` | 业务／适配 | [backend/RenderService.h:139](../juce/src/backend/RenderService.h#L139) |
| `void endUpdate(const std::unordered_set<std::string>& keys)` | 业务／适配 | [backend/RenderService.h:140](../juce/src/backend/RenderService.h#L140) |
| `double playbackPriorityPosition() const` | 业务／适配 | [backend/RenderService.h:141](../juce/src/backend/RenderService.h#L141) |

## UtauRenderer（29 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static std::optional<UtauSampleTiming> mappedAliasTiming( const juce::File& directory, const juce::String& alias, float midiNote)` | 业务／适配 | [backend/UtauRenderer.h:304](../juce/src/backend/UtauRenderer.h#L304) |
| `static bool supportsComponentExport(const juce::File& engine, const juce::String& effectiveFlags)` | 业务／适配 | [backend/UtauRenderer.h:308](../juce/src/backend/UtauRenderer.h#L308) |
| `static juce::String diagnosticPitchbend( const UtauNoteRenderSpec& note, double bpm, double preutterance, double outputSeconds)` | 诊断 | [backend/UtauRenderer.h:310](../juce/src/backend/UtauRenderer.h#L310) |
| `static std::vector<UtauAmplitudePoint> fitAmplitudeEnvelope( const std::vector<UtauAmplitudePoint>& drawn, double preutteranceSeconds, double soundingEndSeconds)` | 业务／适配 | [backend/UtauRenderer.h:314](../juce/src/backend/UtauRenderer.h#L314) |
| `static void invalidateVoicebankCache()` | 业务／适配 | [backend/UtauRenderer.h:317](../juce/src/backend/UtauRenderer.h#L317) |
| `static void prewarmHfDaemon(const juce::File& resamplerExecutable)` | 业务／适配 | [backend/UtauRenderer.h:323](../juce/src/backend/UtauRenderer.h#L323) |
| `static bool startHfDaemonIfNeeded(const juce::File& resamplerExecutable, int port = 51765)` | 业务／适配 | [backend/UtauRenderer.h:326](../juce/src/backend/UtauRenderer.h#L326) |
| `static void shutdownHfDaemon()` | 业务／适配 | [backend/UtauRenderer.h:331](../juce/src/backend/UtauRenderer.h#L331) |
| `static juce::String hfDaemonInterpreter(const juce::File& engineDirectory)` | 业务／适配 | [backend/UtauRenderer.h:336](../juce/src/backend/UtauRenderer.h#L336) |
| `static bool voicebankIndexReady(const juce::File& voicebankDirectory, bool fourRegion, bool consonantClasses, std::function<void()> whenReady)` | 业务／适配 | [backend/UtauRenderer.h:342](../juce/src/backend/UtauRenderer.h#L342) |
| `static int diagnosticIndexBuilds()` | 诊断 | [backend/UtauRenderer.h:350](../juce/src/backend/UtauRenderer.h#L350) |
| `static int diagnosticMessageThreadWaits()` | 诊断 | [backend/UtauRenderer.h:353](../juce/src/backend/UtauRenderer.h#L353) |
| `static void diagnosticRecheckVoicebankFiles()` | 诊断 | [backend/UtauRenderer.h:354](../juce/src/backend/UtauRenderer.h#L354) |
| `static void recheckVoicebankFiles(const juce::File& root)` | 业务／适配 | [backend/UtauRenderer.h:356](../juce/src/backend/UtauRenderer.h#L356) |
| `static juce::String diagnosticResolve(const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, bool fourRegion, bool consonantClasses, bool byScan)` | 诊断 | [backend/UtauRenderer.h:357](../juce/src/backend/UtauRenderer.h#L357) |
| `static double crossfadeEnd(double soundStart, double overlap, double nextNoteEnd)` | 业务／适配 | [backend/UtauRenderer.h:369](../juce/src/backend/UtauRenderer.h#L369) |
| `static bool crossfadesInto(double soundStart, double noteEnd)` | 业务／适配 | [backend/UtauRenderer.h:378](../juce/src/backend/UtauRenderer.h#L378) |
| `static bool sendsFlagCurves(bool noteFlagCurve)` | 业务／适配 | [backend/UtauRenderer.h:389](../juce/src/backend/UtauRenderer.h#L389) |
| `static bool readsOnlyFirstTwoRegions(bool fourRegion, bool consonantClasses, double durationSeconds)` | 业务／适配 | [backend/UtauRenderer.h:390](../juce/src/backend/UtauRenderer.h#L390) |
| `static std::array<double, 4> firstTwoRegions( const std::array<double, 4>& regionSeconds)` | 业务／适配 | [backend/UtauRenderer.h:393](../juce/src/backend/UtauRenderer.h#L393) |
| `static std::optional<UtauSampleTiming> sampleTiming( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity = 100, bool fourRegion = false, bool consonantClasses = false)` | 业务／适配 | [backend/UtauRenderer.h:395](../juce/src/backend/UtauRenderer.h#L395) |
| `static std::optional<UtauSampleTiming> sampleTiming( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity, bool fourRegion, bool consonantClasses, const UtauOtoOverride* noteOto)` | 业务／适配 | [backend/UtauRenderer.h:402](../juce/src/backend/UtauRenderer.h#L402) |
| `static ResolvedSample resolveVoiceSample( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity = 100, bool fourRegion = false, bool consonantClasses = false, double stpSeconds = 0.0, bool preutteranceOverrideEnabled = false, double preutteranceSeconds = 0.0, bool overlapOverrideEnabled = false, double overlapSeconds = 0.0, const UtauOtoOverride* noteOto = nullptr, bool aliasIsResolved = false)` | 业务／适配 | [backend/UtauRenderer.h:434](../juce/src/backend/UtauRenderer.h#L434) |
| `static UtauRenderResult render(const UtauRenderRequest& request)` | 业务／适配 | [backend/UtauRenderer.h:441](../juce/src/backend/UtauRenderer.h#L441) |
| `static juce::AudioBuffer<float> pianoPreview(const UtauNoteRenderSpec& note, double sampleRate = 44100.0)` | 业务／适配 | [backend/UtauRenderer.h:442](../juce/src/backend/UtauRenderer.h#L442) |
| `static float amplitudeGain(const std::vector<UtauAmplitudePoint>& envelope, double localSeconds)` | 业务／适配 | [backend/UtauRenderer.h:443](../juce/src/backend/UtauRenderer.h#L443) |
| `static std::optional<UtauTailFadeSpan> tailFadeSpan( const UtauSampleTiming& timing,double soundStart,double soundEnd, double nominalDuration,int velocity,bool fourRegion,bool mou, const std::array<double,3>* manual=nullptr)` | 业务／适配 | [backend/UtauRenderer.h:445](../juce/src/backend/UtauRenderer.h#L445) |
| `static std::optional<UtauTailFadeSpan> headEnvelopeSpan( const UtauSampleTiming& timing,double soundStart,double soundEnd, double nominalDuration,int velocity,bool fourRegion,bool mou, const std::array<double,3>* manual=nullptr)` | 业务／适配 | [backend/UtauRenderer.h:449](../juce/src/backend/UtauRenderer.h#L449) |
| `static UtauRegionSplit regionSplit( const std::array<double, 4>& sourceSeconds, double outputSeconds, int consonantVelocity, double leadInSeconds, const std::array<double, 3>* manualFractions, const juce::String* classes = nullptr)` | 业务／适配 | [backend/UtauRenderer.h:460](../juce/src/backend/UtauRenderer.h#L460) |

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
| `static int runProxy(const juce::String& session = {}, bool listOnly = false, bool background = false)` | 业务／适配 | [backend/LiveMcpBridge.h:16](../juce/src/backend/LiveMcpBridge.h#L16) |
| `static juce::File sessionsDirectory()` | 业务／适配 | [backend/LiveMcpBridge.h:17](../juce/src/backend/LiveMcpBridge.h#L17) |

## ProjectRecovery（14 个声明）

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
| `void finish()` | 业务／适配 | [ProjectRecovery.h:75](../juce/src/ProjectRecovery.h#L75) |
| `void discard()` | 业务／适配 | [ProjectRecovery.h:76](../juce/src/ProjectRecovery.h#L76) |
| `static std::unique_ptr<Lease> tryClaim(const juce::File& file)` | 业务／适配 | [ProjectRecovery.h:84](../juce/src/ProjectRecovery.h#L84) |
| `bool mayUseTtsStaging(const juce::String& id) const` | 业务／适配 | [ProjectRecovery.h:89](../juce/src/ProjectRecovery.h#L89) |
| `void adopt(const juce::File& source, std::unique_ptr<Lease> sourceLease)` | 业务／适配 | [ProjectRecovery.h:103](../juce/src/ProjectRecovery.h#L103) |
| `std::vector<Entry> entries() const` | 业务／适配 | [ProjectRecovery.h:107](../juce/src/ProjectRecovery.h#L107) |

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

## MaterialPronunciationCatalog（3 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static Result index(const std::vector<Root>& roots, Cancel cancel = {})` | 业务／适配 | [MaterialPronunciationCatalog.h:37](../juce/src/MaterialPronunciationCatalog.h#L37) |
| `static Result index(const std::vector<Root>& roots, Cancel cancel, bool includeOtoFilenameAliases)` | 业务／适配 | [MaterialPronunciationCatalog.h:38](../juce/src/MaterialPronunciationCatalog.h#L38) |
| `static bool resolve(const Entry& selected, Entry& current, juce::String& error, std::vector<SampleRegionSetting>* fullRows = nullptr)` | 业务／适配 | [MaterialPronunciationCatalog.h:46](../juce/src/MaterialPronunciationCatalog.h#L46) |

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

## MelodyneImporter（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::var inspectJoinGraph(const juce::File& file,juce::String& error)` | 业务／适配 | [backend/MelodyneImporter.h:64](../juce/src/backend/MelodyneImporter.h#L64) |
| `static juce::var inspectTracks(const juce::File& file, juce::String& error)` | 业务／适配 | [backend/MelodyneImporter.h:65](../juce/src/backend/MelodyneImporter.h#L65) |
| `static std::optional<MelodyneImportResult> importProject(const juce::File& file, juce::String& error, Progress progress = {}, MelodyneImportOptions options = {})` | 业务／适配 | [backend/MelodyneImporter.h:68](../juce/src/backend/MelodyneImporter.h#L68) |
| `static std::vector<MelodyneConsonantMapping> consonantCandidates(const std::vector<NoteData>& notes)` | 业务／适配 | [backend/MelodyneImporter.h:75](../juce/src/backend/MelodyneImporter.h#L75) |

## UstImporter（5 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static UstProject parse(const juce::String& text, juce::StringArray& warnings)` | 业务／适配 | [backend/UstImporter.h:122](../juce/src/backend/UstImporter.h#L122) |
| `static juce::String decode(const juce::MemoryBlock& bytes, juce::String& encodingUsed)` | 业务／适配 | [backend/UstImporter.h:132](../juce/src/backend/UstImporter.h#L132) |
| `static juce::String decode(const juce::MemoryBlock& bytes, juce::String& encodingUsed, int localCodePage)` | 业务／适配 | [backend/UstImporter.h:136](../juce/src/backend/UstImporter.h#L136) |
| `static std::optional<UstProject> read(const juce::File& file, juce::String& error, juce::StringArray& warnings, int encoding = 0)` | 业务／适配 | [backend/UstImporter.h:140](../juce/src/backend/UstImporter.h#L140) |
| `static constexpr double quarterNotes(int ticks)` | 业务／适配 | [backend/UstImporter.h:146](../juce/src/backend/UstImporter.h#L146) |

## UstxImporter（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static std::optional<UstProject> parse( std::string_view utf8, juce::String& error, juce::StringArray& warnings)` | 业务／适配 | [backend/UstxImporter.h:20](../juce/src/backend/UstxImporter.h#L20) |
| `static std::optional<UstProject> read( const juce::File& file, juce::String& error, juce::StringArray& warnings)` | 业务／适配 | [backend/UstxImporter.h:22](../juce/src/backend/UstxImporter.h#L22) |

## Llsm2Renderer（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::AudioBuffer<float> render( const juce::AudioBuffer<float>& source, int targetSamples, double sampleRate, double framePeriodMs, const std::vector<float>& sourceMidi, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, const std::vector<float>& tension, const std::vector<TimeMapPoint>& timeMap, juce::AudioBuffer<float>* noiseOutput = nullptr, juce::String* error = nullptr)` | 业务／适配 | [backend/Llsm2Renderer.h:15](../juce/src/backend/Llsm2Renderer.h#L15) |

## Mld3Renderer（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `juce::AudioBuffer<float> render(const Mld3RenderRequest& request) const` | 业务／适配 | [backend/Mld3Renderer.h:36](../juce/src/backend/Mld3Renderer.h#L36) |

## Mld5Renderer（3 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static constexpr const char* implementationIdFor(bool nativeGrid) noexcept` | 业务／适配 | [backend/Mld5Renderer.h:60](../juce/src/backend/Mld5Renderer.h#L60) |
| `static ControlSnapshot diagnosticControlAt(const Mld5RenderRequest&,double seconds)` | 诊断 | [backend/Mld5Renderer.h:63](../juce/src/backend/Mld5Renderer.h#L63) |
| `juce::AudioBuffer<float> render(const Mld5RenderRequest& request, juce::String* error=nullptr) const` | 业务／适配 | [backend/Mld5Renderer.h:64](../juce/src/backend/Mld5Renderer.h#L64) |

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
| `project_new` | [backend/McpServer.cpp:441](../juce/src/backend/McpServer.cpp#L441) | Create an empty HachiShifter project / 新建工程 |
| `project_open` | [backend/McpServer.cpp:442](../juce/src/backend/McpServer.cpp#L442) | Open HJPX, legacy HSPX, MPD, MIDI, or audio from path / 打开工程或素材 |
| `project_save` | [backend/McpServer.cpp:449](../juce/src/backend/McpServer.cpp#L449) | Save current project as HJPX / 保存工程 |
| `project_snapshot` | [backend/McpServer.cpp:453](../juce/src/backend/McpServer.cpp#L453) | Read every current track, clip, note, pitch and marker / 读取全部工程内容 |
| `import_audio` | [backend/McpServer.cpp:454](../juce/src/backend/McpServer.cpp#L454) | Import an audio file at start_seconds / 导入音频 |
| `analyse_audio` | [backend/McpServer.cpp:463](../juce/src/backend/McpServer.cpp#L463) | Run configured GAME+FCPE analysis with native fallback and return actual backend / 执行 GAME+FCPE 分析并报告实际后端 |
| `analysis_status` | [backend/McpServer.cpp:469](../juce/src/backend/McpServer.cpp#L469) | Inspect GAME large/small, FCPE and inference availability / 查看 GAME、FCPE 与推理状态 |
| `import_midi` | [backend/McpServer.cpp:471](../juce/src/backend/McpServer.cpp#L471) | Import MIDI notes and tempo / 导入 MIDI |
| `export_midi` | [backend/McpServer.cpp:475](../juce/src/backend/McpServer.cpp#L475) | Write all tracks or one track as MIDI, retaining conductor tempo/meter and lyrics / 导出 MIDI |
| `export_ust` | [backend/McpServer.cpp:483](../juce/src/backend/McpServer.cpp#L483) | Export one monophonic track as UST, retaining imported opaque data / 导出单轨 UST |
| `import_ust` | [backend/McpServer.cpp:488](../juce/src/backend/McpServer.cpp#L488) | Import a UTAU project as a plain UTAU track / 导入 UST |
| `import_melodyne` | [backend/McpServer.cpp:493](../juce/src/backend/McpServer.cpp#L493) | Import Melodyne MPD edits; recursive_media, preserve_edits and source_pitch control import / 导入 Melodyne 工程并控制素材搜索、工程编辑与原始 F0 |
| `set_tempo` | [backend/McpServer.cpp:507](../juce/src/backend/McpServer.cpp#L507) | Set BPM and time signature / 设置速度与拍号 |
| `add_track` | [backend/McpServer.cpp:515](../juce/src/backend/McpServer.cpp#L515) | Create a melodic, audio or accompaniment track / 新建旋律、普通或伴奏轨道 |
| `set_track` | [backend/McpServer.cpp:523](../juce/src/backend/McpServer.cpp#L523) | Set compose, mute, solo, gain, pan and render algorithms / 设置轨道及算法 |
| `set_clip` | [backend/McpServer.cpp:567](../juce/src/backend/McpServer.cpp#L567) | Set clip gain, fades and mute state / 设置采样增益、淡入淡出和静音 |
| `move_clip` | [backend/McpServer.cpp:578](../juce/src/backend/McpServer.cpp#L578) | Move a clip on the timeline / 移动采样 |
| `resize_clip` | [backend/McpServer.cpp:584](../juce/src/backend/McpServer.cpp#L584) | Stretch a whole clip while preserving its source media / 整体拉伸采样并保留原始素材 |
| `duplicate_clip` | [backend/McpServer.cpp:592](../juce/src/backend/McpServer.cpp#L592) | Deep-copy a clip and its notes to a timeline position / 深度复制采样及其音符到指定位置 |
| `transpose_note` | [backend/McpServer.cpp:600](../juce/src/backend/McpServer.cpp#L600) | Move a note and its whole contour / 整体移动音高线 |
| `edit_notes_pitch` | [backend/McpServer.cpp:606](../juce/src/backend/McpServer.cpp#L606) | Batch transpose, set, average or quantize note pitches / 批量移调、设置、平均或量化音符 |
| `duplicate_notes` | [backend/McpServer.cpp:622](../juce/src/backend/McpServer.cpp#L622) | Deep-copy selected notes into a target clip / 深度复制所选音符到目标采样 |
| `resize_note` | [backend/McpServer.cpp:632](../juce/src/backend/McpServer.cpp#L632) | Change note time bounds / 修改音符时间 |
| `set_note` | [backend/McpServer.cpp:640](../juce/src/backend/McpServer.cpp#L640) | Set pitch, Robust Pitch Curve, tension, breath, formant, gain, Attack and consonant parameters / 设置稳健音高线及全部音符参数 |
| `set_pitch_curve` | [backend/McpServer.cpp:715](../juce/src/backend/McpServer.cpp#L715) | Draw an absolute target-pitch curve without replacing source F0 / 绘制目标音高线并保留原始 F0 |
| `add_note` | [backend/McpServer.cpp:722](../juce/src/backend/McpServer.cpp#L722) | Create a note in a clip / 在采样中创建音符 |
| `remove_note` | [backend/McpServer.cpp:732](../juce/src/backend/McpServer.cpp#L732) | Delete a note / 删除音符 |
| `toggle_note_connection` | [backend/McpServer.cpp:736](../juce/src/backend/McpServer.cpp#L736) | Connect or separate adjacent notes / 连接或分离相邻音符 |
| `set_notes_portamento` | [backend/McpServer.cpp:741](../juce/src/backend/McpServer.cpp#L741) | Set real pitch-only glide bridges; never join source audio or change envelopes / 设置真实滑音连接，不拼接素材 |
| `remove_clip` | [backend/McpServer.cpp:747](../juce/src/backend/McpServer.cpp#L747) | Delete a clip / 删除采样 |
| `remove_track` | [backend/McpServer.cpp:751](../juce/src/backend/McpServer.cpp#L751) | Delete a track / 删除轨道 |
| `undo` | [backend/McpServer.cpp:755](../juce/src/backend/McpServer.cpp#L755) | Undo the last project edit / 撤销工程编辑 |
| `redo` | [backend/McpServer.cpp:756](../juce/src/backend/McpServer.cpp#L756) | Redo the last project edit / 重做工程编辑 |
| `utau_render_selection` | [backend/McpServer.cpp:757](../juce/src/backend/McpServer.cpp#L757) | Choose exact UTAU/DS render scope; [] clears it, omitted IDs use GUI selection (headless: empty) / 仅渲染所选音符 |
| `set_utau_resampler` | [backend/McpServer.cpp:766](../juce/src/backend/McpServer.cpp#L766) | Point UTAU rendering at a resampler executable / 指定 UTAU 重采样器 |
| `render_prepare` | [backend/McpServer.cpp:771](../juce/src/backend/McpServer.cpp#L771) | Pre-render the current project with its selected algorithms / 按当前所选算法预渲染工程 |
| `render_status` | [backend/McpServer.cpp:777](../juce/src/backend/McpServer.cpp#L777) | Read pre-render progress and active backends / 读取预渲染进度与实际后端 |
| `export_wav` | [backend/McpServer.cpp:778](../juce/src/backend/McpServer.cpp#L778) | Render every note and export to WAV; track_id exports one track alone, from_seconds/to_seconds one stretch / 渲染全曲并导出 WAV，track_id 可单独导出一个轨道 |
| `transport_play` | [backend/McpServer.cpp:793](../juce/src/backend/McpServer.cpp#L793) | Render if needed and start playback; play_until_seconds stops where a selection ends / 必要时预渲染并开始播放 |
| `transport_stop` | [backend/McpServer.cpp:801](../juce/src/backend/McpServer.cpp#L801) | Stop transport playback / 停止播放 |
| `transport_seek` | [backend/McpServer.cpp:802](../juce/src/backend/McpServer.cpp#L802) | Seek transport to position_seconds / 跳转播放位置 |
| `transport_status` | [backend/McpServer.cpp:806](../juce/src/backend/McpServer.cpp#L806) | Read playback position and render state / 读取播放位置与渲染状态 |
| `sample_settings_read` | [backend/McpServer.cpp:807](../juce/src/backend/McpServer.cpp#L807) | Read or derive audio otto.ini regions / 读取或生成音频 otto.ini 分段 |
| `sample_settings_save` | [backend/McpServer.cpp:812](../juce/src/backend/McpServer.cpp#L812) | Save audio regions to otto.ini / 保存音频分段到 otto.ini |
| `oto_import` | [backend/McpServer.cpp:819](../juce/src/backend/McpServer.cpp#L819) | Import one audio file's regions from UTAU oto.ini / 从 UTAU oto.ini 导入单个音频分段 |
| `oto_export` | [backend/McpServer.cpp:828](../juce/src/backend/McpServer.cpp#L828) | Export one audio file's regions to UTAU oto.ini / 将单个音频分段导出为 UTAU oto.ini |
| `jie_oto_create` | [backend/McpServer.cpp:834](../juce/src/backend/McpServer.cpp#L834) | Seed a voicebank's four-region oto4.ini from its oto.ini / 按 oto.ini 生成界•OTO |
| `voicebank_import` | [backend/McpServer.cpp:838](../juce/src/backend/McpServer.cpp#L838) | Inspect a UTAU or native material folder without writing annotations / 只读检查 UTAU 或原生素材目录，不写入标注 |
| `read_file` | [backend/McpServer.cpp:842](../juce/src/backend/McpServer.cpp#L842) | Read a byte range as base64 / 读取任意文件内容 |
| `list_directory` | [backend/McpServer.cpp:850](../juce/src/backend/McpServer.cpp#L850) | List a directory with type and size / 列出目录内容 |
| `editor_selection` | [MainComponentMcp.cpp:61](../juce/src/MainComponentMcp.cpp#L61) | Read ONLY notes currently selected in the editor / 读取当前选区。Use FIRST for 'these notes', 'this phrase', or 'what did I select'. Returns lyrics, note names, timing and tracks; empty selection returns no notes, NEVER the whole project. |
| `editor_status` | [MainComponentMcp.cpp:64](../juce/src/MainComponentMcp.cpp#L64) | Read the connected window, current file, revision, selection, playback and DS state |
| `editor_query` | [MainComponentMcp.cpp:66](../juce/src/MainComponentMcp.cpp#L66) | Read selected notes by default. To compare exact notes across tracks use scope=project and note_ids. Ranges use absolute project seconds. |
| `editor_select` | [MainComponentMcp.cpp:72](../juce/src/MainComponentMcp.cpp#L72) | Change the real GUI selection on one visible track; [] clears it. Use editor_query for cross-track reads. |
| `editor_batch` | [MainComponentMcp.cpp:73](../juce/src/MainComponentMcp.cpp#L73) | Apply up to 128 project edit commands atomically with one Undo; imports, file and transport commands are excluded |
| `editor_job_status` | [MainComponentMcp.cpp:75](../juce/src/MainComponentMcp.cpp#L75) | Read a background job's state/result; completed does not imply success, check result.isError |
| `editor_cancel_job` | [MainComponentMcp.cpp:76](../juce/src/MainComponentMcp.cpp#L76) | Cancel a pending job; staged edits are discarded, external file writes may already have completed |
| `ds_generate_pitch` | [MainComponentMcp.cpp:77](../juce/src/MainComponentMcp.cpp#L77) | Regenerate DS pitch using GUI logic; selection required unless whole_track=true |
| `ds_generate_parameters` | [MainComponentMcp.cpp:78](../juce/src/MainComponentMcp.cpp#L78) | Regenerate DS prediction parameters using GUI logic; preserve offsets and unselected notes |
| `ds_query_phonemes` | [MainComponentMcp.cpp:79](../juce/src/MainComponentMcp.cpp#L79) | Predict phoneme timing in full phrase context, returning only selected notes by default; includes stable note IDs and timing context |
| `ds_capabilities` | [MainComponentMcp.cpp:80](../juce/src/MainComponentMcp.cpp#L80) | Inspect the focused DS voicebank and its parameter support asynchronously |
| `ds_set_pitch_offset` | [MainComponentMcp.cpp:81](../juce/src/MainComponentMcp.cpp#L81) | Set an independent additive semitone curve; preserves the original prediction reference |
| `ds_set_parameter` | [MainComponentMcp.cpp:83](../juce/src/MainComponentMcp.cpp#L83) | Set a DS actual parameter or offset curve; supports only parameters exposed by this voicebank |
| `ds_set_pronunciation` | [MainComponentMcp.cpp:86](../juce/src/MainComponentMcp.cpp#L86) | Set per-note pronunciation override; empty text restores automatic conversion |
| `ds_set_timing` | [MainComponentMcp.cpp:88](../juce/src/MainComponentMcp.cpp#L88) | Set phoneme onset overrides from an inspected timing context; null restores prediction |
| `hamood_analyse_audio` | [MainComponentMcp.cpp:90](../juce/src/MainComponentMcp.cpp#L90) | Analyse one accompaniment clip with Beat This! small0 + BTC; background job, cached by source audio/model hash. Read-only project operation. No pitch or tempo edits. |
| `hamood_alignment_preview` | [MainComponentMcp.cpp:92](../juce/src/MainComponentMcp.cpp#L92) | Preview a small beat-phase offset against the existing project tempo grid. Does NOT resolve whole-bar ambiguity or change audio/tempo. Inspect start/middle/end windows before applying move_clip. |
| `hamood_audio_context` | [MainComponentMcp.cpp:96](../juce/src/MainComponentMcp.cpp#L96) | Read cached timestamped chords, low-register chroma candidates, beats and downbeats on the CURRENT project timeline. Scores are not calibrated probabilities. Defaults to selected-note time range; explicit range or whole_clip required otherwise. |
| `hamood_get_context` | [MainComponentMcp.cpp:101](../juce/src/MainComponentMcp.cpp#L101) | Read project-persisted HAMOOD settings, manual key ranges, chord timeline, section labels and confirmation states. Timeline positions use quarter notes. |
| `hamood_set_context` | [MainComponentMcp.cpp:102](../juce/src/MainComponentMcp.cpp#L102) | Replace HAMOOD project metadata with one undo step; read hamood_get_context first and preserve unrelated entries. schema=1; settings object; chords, sections, key_predictions arrays. Chords require start_quarter/end_quarter, label, pitch_classes 0..11, score 0..1 and confirmed. Confirmed chords survive audio reanalysis. |
| `hamood_preview` | [MainComponentMcp.cpp:104](../juce/src/MainComponentMcp.cpp#L104) | 只读预览和声方案 |
| `hamood_generate` | [MainComponentMcp.cpp:104](../juce/src/MainComponentMcp.cpp#L104) | 生成独立和声轨道，一次撤销 |

## 命令行入口

按实际命令表整理，参数数量不计命令本身。运行编辑器的 `--list-commands` 可查询二进制提供的入口。登记信息不代表测试已经运行。测试输入示例见[命令索引](AI_SOURCE_INDEX.md)。

| 命令 | 参数数量 | 注册位置 |
| --- | --- | --- |
| `--audit-hamood-keys` | 至少 2 | [cli/ApplicationCommands.cpp:577](../juce/src/cli/ApplicationCommands.cpp#L577) |
| `--audit-project-material-registration` | 至少 2 | [cli/ApplicationCommands.cpp:576](../juce/src/cli/ApplicationCommands.cpp#L576) |
| `--export-otto-folder` | 至少 1 | [cli/ApplicationCommands.cpp:574](../juce/src/cli/ApplicationCommands.cpp#L574) |
| `--inspect-analysis` | 至少 0 | [cli/ApplicationCommands.cpp:599](../juce/src/cli/ApplicationCommands.cpp#L599) |
| `--inspect-audio` | 至少 1 | [cli/ApplicationCommands.cpp:602](../juce/src/cli/ApplicationCommands.cpp#L602) |
| `--inspect-fcpe` | 至少 2 | [cli/ApplicationCommands.cpp:600](../juce/src/cli/ApplicationCommands.cpp#L600) |
| `--inspect-melodyne-tracks` | 至少 1 | [cli/ApplicationCommands.cpp:585](../juce/src/cli/ApplicationCommands.cpp#L585) |
| `--inspect-midi` | 至少 1 | [cli/ApplicationCommands.cpp:601](../juce/src/cli/ApplicationCommands.cpp#L601) |
| `--inspect-mpd` | 至少 1 | [cli/ApplicationCommands.cpp:604](../juce/src/cli/ApplicationCommands.cpp#L604) |
| `--inspect-mpd-joins` | 至少 2 | [cli/ApplicationCommands.cpp:603](../juce/src/cli/ApplicationCommands.cpp#L603) |
| `--inspect-piano-project` | 至少 2 | [cli/ApplicationCommands.cpp:575](../juce/src/cli/ApplicationCommands.cpp#L575) |
| `--inspect-project` | 至少 1 | [cli/ApplicationCommands.cpp:597](../juce/src/cli/ApplicationCommands.cpp#L597) |
| `--inspect-settings` | 至少 0 | [cli/ApplicationCommands.cpp:598](../juce/src/cli/ApplicationCommands.cpp#L598) |
| `--mcp` | 至少 0 | [cli/ApplicationCommands.cpp:583](../juce/src/cli/ApplicationCommands.cpp#L583) |
| `--mcp-list-sessions` | 至少 0 | [cli/ApplicationCommands.cpp:582](../juce/src/cli/ApplicationCommands.cpp#L582) |
| `--mcp-live` | 至少 0 | [cli/ApplicationCommands.cpp:580](../juce/src/cli/ApplicationCommands.cpp#L580) |
| `--mcp-live-background` | 至少 0 | [cli/ApplicationCommands.cpp:581](../juce/src/cli/ApplicationCommands.cpp#L581) |
| `--migrate-otto-folder` | 至少 1 | [cli/ApplicationCommands.cpp:573](../juce/src/cli/ApplicationCommands.cpp#L573) |
| `--preview-note-dance` | 至少 1 | [cli/ApplicationCommands.cpp:578](../juce/src/cli/ApplicationCommands.cpp#L578) |
| `--probe-melodyne-vst3-instance` | 至少 0 | [cli/ApplicationCommands.cpp:586](../juce/src/cli/ApplicationCommands.cpp#L586) |
| `--render-native-seam` | 至少 0 | [cli/ApplicationCommands.cpp:587](../juce/src/cli/ApplicationCommands.cpp#L587) |
| `--render-project` | 至少 2 | [cli/ApplicationCommands.cpp:588](../juce/src/cli/ApplicationCommands.cpp#L588) |
| `--render-project-mld3` | 至少 2 | [cli/ApplicationCommands.cpp:590](../juce/src/cli/ApplicationCommands.cpp#L590) |
| `--render-project-mld3-smooth` | 至少 2 | [cli/ApplicationCommands.cpp:591](../juce/src/cli/ApplicationCommands.cpp#L591) |
| `--render-project-mld3-splice` | 至少 2 | [cli/ApplicationCommands.cpp:593](../juce/src/cli/ApplicationCommands.cpp#L593) |
| `--render-project-mld5` | 至少 2 | [cli/ApplicationCommands.cpp:592](../juce/src/cli/ApplicationCommands.cpp#L592) |
| `--render-project-mld5-splice` | 至少 2 | [cli/ApplicationCommands.cpp:594](../juce/src/cli/ApplicationCommands.cpp#L594) |
| `--render-project-psola` | 至少 2 | [cli/ApplicationCommands.cpp:595](../juce/src/cli/ApplicationCommands.cpp#L595) |
| `--render-project-psola-splice` | 至少 2 | [cli/ApplicationCommands.cpp:596](../juce/src/cli/ApplicationCommands.cpp#L596) |
| `--render-project-world` | 至少 2 | [cli/ApplicationCommands.cpp:589](../juce/src/cli/ApplicationCommands.cpp#L589) |
| `--render-psola` | 恰好 3 | [tests/NativeCommands.cpp:319](../juce/src/tests/NativeCommands.cpp#L319) |
| `--repair-mou-oto` | 至少 1 | [cli/ApplicationCommands.cpp:584](../juce/src/cli/ApplicationCommands.cpp#L584) |
| `--smoke-accompaniment` | 至少 1 | [tests/EditorCommands.cpp:401](../juce/src/tests/EditorCommands.cpp#L401) |
| `--smoke-accompaniment-tempo` | 至少 1 | [tests/EditorCommands.cpp:400](../juce/src/tests/EditorCommands.cpp#L400) |
| `--smoke-active-resampler` | 至少 0 | [tests/TimelineCommands.cpp:2533](../juce/src/tests/TimelineCommands.cpp#L2533) |
| `--smoke-adjacent-pronunciation` | 至少 1 | [tests/NativeCommands.cpp:302](../juce/src/tests/NativeCommands.cpp#L302) |
| `--smoke-advanced-envelope` | 至少 1 | [tests/EditorCommands.cpp:417](../juce/src/tests/EditorCommands.cpp#L417) |
| `--smoke-advanced-envelope-panel` | 至少 1 | [tests/EditorCommands.cpp:418](../juce/src/tests/EditorCommands.cpp#L418) |
| `--smoke-ai-sidebar` | 至少 0 | [cli/ApplicationCommands.cpp:579](../juce/src/cli/ApplicationCommands.cpp#L579) |
| `--smoke-amplitude-waveform` | 至少 0 | [tests/AudioCommands.cpp:3078](../juce/src/tests/AudioCommands.cpp#L3078) |
| `--smoke-anchor-frequency` | 至少 0 | [tests/AudioCommands.cpp:3084](../juce/src/tests/AudioCommands.cpp#L3084) |
| `--smoke-asset-audio` | 至少 2 | [tests/LibraryCommands.cpp:290](../juce/src/tests/LibraryCommands.cpp#L290) |
| `--smoke-asset-context` | 至少 1 | [tests/LibraryCommands.cpp:251](../juce/src/tests/LibraryCommands.cpp#L251) |
| `--smoke-asset-manager` | 至少 0 | [tests/AudioCommands.cpp:3097](../juce/src/tests/AudioCommands.cpp#L3097) |
| `--smoke-asset-register-dir` | 至少 1 | [tests/AudioCommands.cpp:3096](../juce/src/tests/AudioCommands.cpp#L3096) |
| `--smoke-asset-search` | 至少 1 | [tests/LibraryCommands.cpp:292](../juce/src/tests/LibraryCommands.cpp#L292) |
| `--smoke-audition-position` | 至少 1 | [tests/AudioCommands.cpp:3076](../juce/src/tests/AudioCommands.cpp#L3076) |
| `--smoke-auto-crossfade` | 至少 1 | [tests/EditorCommands.cpp:413](../juce/src/tests/EditorCommands.cpp#L413) |
| `--smoke-batch-lyrics` | 至少 0 | [tests/NoteCommands.cpp:2199](../juce/src/tests/NoteCommands.cpp#L2199) |
| `--smoke-bundled-resampler` | 至少 0 | [tests/TimelineCommands.cpp:2534](../juce/src/tests/TimelineCommands.cpp#L2534) |
| `--smoke-chinese-cvvc` | 至少 1 | [tests/SynthesisCommands.cpp:298](../juce/src/tests/SynthesisCommands.cpp#L298) |
| `--smoke-classic-flag-ui` | 至少 0 | [tests/EditorCommands.cpp:404](../juce/src/tests/EditorCommands.cpp#L404) |
| `--smoke-classic-note-scope` | 至少 1 | [tests/EditorCommands.cpp:386](../juce/src/tests/EditorCommands.cpp#L386) |
| `--smoke-clip-across-tracks` | 至少 0 | [tests/TimelineCommands.cpp:2524](../juce/src/tests/TimelineCommands.cpp#L2524) |
| `--smoke-clip-editor-scope` | 至少 1 | [tests/EditorCommands.cpp:425](../juce/src/tests/EditorCommands.cpp#L425) |
| `--smoke-clip-gain-knob` | 至少 1 | [tests/EditorCommands.cpp:429](../juce/src/tests/EditorCommands.cpp#L429) |
| `--smoke-clip-length` | 至少 1 | [tests/EditorCommands.cpp:389](../juce/src/tests/EditorCommands.cpp#L389) |
| `--smoke-clip-merge` | 至少 1 | [tests/EditorCommands.cpp:430](../juce/src/tests/EditorCommands.cpp#L430) |
| `--smoke-clip-split` | 至少 1 | [tests/EditorCommands.cpp:433](../juce/src/tests/EditorCommands.cpp#L433) |
| `--smoke-clip-trim` | 至少 1 | [tests/EditorCommands.cpp:432](../juce/src/tests/EditorCommands.cpp#L432) |
| `--smoke-community-dataset` | 至少 1 | [tests/LibraryCommands.cpp:256](../juce/src/tests/LibraryCommands.cpp#L256) |
| `--smoke-community-dataset-menu` | 至少 1 | [tests/LibraryCommands.cpp:245](../juce/src/tests/LibraryCommands.cpp#L245) |
| `--smoke-community-import-gui` | 至少 2 | [tests/LibraryCommands.cpp:257](../juce/src/tests/LibraryCommands.cpp#L257) |
| `--smoke-compressed-source` | 恰好 2 | [tests/AudioCommands.cpp:3075](../juce/src/tests/AudioCommands.cpp#L3075) |
| `--smoke-connection-pitch-ui` | 至少 1 | [tests/NativeCommands.cpp:296](../juce/src/tests/NativeCommands.cpp#L296) |
| `--smoke-consonant-edge` | 至少 1 | [tests/VoicebankCommands.cpp:2391](../juce/src/tests/VoicebankCommands.cpp#L2391) |
| `--smoke-consonant-hold` | 至少 0 | [tests/OtoCommands.cpp:2046](../juce/src/tests/OtoCommands.cpp#L2046) |
| `--smoke-consonant-reset` | 至少 1 | [tests/VoicebankCommands.cpp:2392](../juce/src/tests/VoicebankCommands.cpp#L2392) |
| `--smoke-continuous-flag` | 至少 1 | [tests/EditorCommands.cpp:403](../juce/src/tests/EditorCommands.cpp#L403) |
| `--smoke-cross-region-editing` | 至少 1 | [tests/EditorCommands.cpp:407](../juce/src/tests/EditorCommands.cpp#L407) |
| `--smoke-cvvc-layout-cache` | 至少 2 | [tests/SynthesisCommands.cpp:313](../juce/src/tests/SynthesisCommands.cpp#L313) |
| `--smoke-cvvc-linear-project` | 至少 3 | [tests/SynthesisCommands.cpp:318](../juce/src/tests/SynthesisCommands.cpp#L318) |
| `--smoke-cvvc-pitch-project` | 至少 3 | [tests/SynthesisCommands.cpp:317](../juce/src/tests/SynthesisCommands.cpp#L317) |
| `--smoke-decibel-input` | 至少 1 | [tests/EditorCommands.cpp:412](../juce/src/tests/EditorCommands.cpp#L412) |
| `--smoke-delete-clip` | 至少 0 | [tests/TimelineCommands.cpp:2527](../juce/src/tests/TimelineCommands.cpp#L2527) |
| `--smoke-deleted-notes-silent` | 至少 0 | [tests/TimelineCommands.cpp:2526](../juce/src/tests/TimelineCommands.cpp#L2526) |
| `--smoke-dialog-enter` | 至少 0 | [tests/NoteCommands.cpp:2185](../juce/src/tests/NoteCommands.cpp#L2185) |
| `--smoke-diffsinger` | 至少 2 | [tests/SynthesisCommands.cpp:297](../juce/src/tests/SynthesisCommands.cpp#L297) |
| `--smoke-diffsinger-cache` | 至少 3 | [tests/SynthesisCommands.cpp:289](../juce/src/tests/SynthesisCommands.cpp#L289) |
| `--smoke-diffsinger-consonants` | 至少 2 | [tests/SynthesisCommands.cpp:292](../juce/src/tests/SynthesisCommands.cpp#L292) |
| `--smoke-diffsinger-expressions` | 至少 0 | [tests/SynthesisCommands.cpp:291](../juce/src/tests/SynthesisCommands.cpp#L291) |
| `--smoke-diffsinger-history-playback` | 至少 2 | [tests/SynthesisCommands.cpp:293](../juce/src/tests/SynthesisCommands.cpp#L293) |
| `--smoke-diffsinger-inference` | 至少 2 | [tests/SynthesisCommands.cpp:287](../juce/src/tests/SynthesisCommands.cpp#L287) |
| `--smoke-diffsinger-parameter-retake` | 至少 2 | [tests/SynthesisCommands.cpp:288](../juce/src/tests/SynthesisCommands.cpp#L288) |
| `--smoke-diffsinger-parameters` | 至少 1 | [tests/SynthesisCommands.cpp:290](../juce/src/tests/SynthesisCommands.cpp#L290) |
| `--smoke-diffsinger-pitch-handles` | 至少 1 | [tests/SynthesisCommands.cpp:284](../juce/src/tests/SynthesisCommands.cpp#L284) |
| `--smoke-diffsinger-pitch-offset` | 至少 1 | [tests/SynthesisCommands.cpp:282](../juce/src/tests/SynthesisCommands.cpp#L282) |
| `--smoke-diffsinger-pitch-persistence` | 至少 2 | [tests/SynthesisCommands.cpp:283](../juce/src/tests/SynthesisCommands.cpp#L283) |
| `--smoke-diffsinger-pitch-reference` | 至少 1 | [tests/SynthesisCommands.cpp:286](../juce/src/tests/SynthesisCommands.cpp#L286) |
| `--smoke-diffsinger-pitch-restore` | 至少 1 | [tests/SynthesisCommands.cpp:285](../juce/src/tests/SynthesisCommands.cpp#L285) |
| `--smoke-diffsinger-timing` | 至少 2 | [tests/SynthesisCommands.cpp:294](../juce/src/tests/SynthesisCommands.cpp#L294) |
| `--smoke-diffsinger-timing-selection` | 至少 2 | [tests/SynthesisCommands.cpp:296](../juce/src/tests/SynthesisCommands.cpp#L296) |
| `--smoke-diffsinger-ui` | 至少 2 | [tests/SynthesisCommands.cpp:295](../juce/src/tests/SynthesisCommands.cpp#L295) |
| `--smoke-dragged-transition` | 至少 0 | [tests/InterchangeCommands.cpp:2747](../juce/src/tests/InterchangeCommands.cpp#L2747) |
| `--smoke-draw-drag` | 至少 0 | [tests/NoteCommands.cpp:2197](../juce/src/tests/NoteCommands.cpp#L2197) |
| `--smoke-draw-overlap` | 至少 0 | [tests/NoteCommands.cpp:2198](../juce/src/tests/NoteCommands.cpp#L2198) |
| `--smoke-draw-unit` | 至少 0 | [tests/NoteCommands.cpp:2195](../juce/src/tests/NoteCommands.cpp#L2195) |
| `--smoke-dropdown-arrow` | 至少 0 | [tests/TimelineCommands.cpp:2528](../juce/src/tests/TimelineCommands.cpp#L2528) |
| `--smoke-duplicate-track` | 至少 1 | [tests/EditorCommands.cpp:410](../juce/src/tests/EditorCommands.cpp#L410) |
| `--smoke-edit-follow` | 至少 1 | [tests/TimelineCommands.cpp:2542](../juce/src/tests/TimelineCommands.cpp#L2542) |
| `--smoke-empty-lyric-piano` | 至少 1 | [tests/EditorCommands.cpp:387](../juce/src/tests/EditorCommands.cpp#L387) |
| `--smoke-empty-tuning-clip` | 至少 1 | [tests/EditorCommands.cpp:426](../juce/src/tests/EditorCommands.cpp#L426) |
| `--smoke-engine-view-capabilities` | 至少 1 | [tests/EditorCommands.cpp:390](../juce/src/tests/EditorCommands.cpp#L390) |
| `--smoke-envelope-base` | 至少 0 | [tests/EnvelopeCommands.cpp:2428](../juce/src/tests/EnvelopeCommands.cpp#L2428) |
| `--smoke-envelope-lanes` | 至少 0 | [tests/EnvelopeCommands.cpp:2427](../juce/src/tests/EnvelopeCommands.cpp#L2427) |
| `--smoke-envelope-point-selection` | 至少 1 | [tests/EditorCommands.cpp:416](../juce/src/tests/EditorCommands.cpp#L416) |
| `--smoke-envelope-presets` | 至少 1 | [tests/EditorCommands.cpp:443](../juce/src/tests/EditorCommands.cpp#L443) |
| `--smoke-envelope-shapes` | 至少 0 | [tests/EnvelopeCommands.cpp:2431](../juce/src/tests/EnvelopeCommands.cpp#L2431) |
| `--smoke-export` | 至少 2 | [tests/AudioCommands.cpp:3100](../juce/src/tests/AudioCommands.cpp#L3100) |
| `--smoke-export-targets` | 至少 0 | [tests/AudioCommands.cpp:3074](../juce/src/tests/AudioCommands.cpp#L3074) |
| `--smoke-file-only-translation-ui` | 至少 1 | [tests/LibraryCommands.cpp:254](../juce/src/tests/LibraryCommands.cpp#L254) |
| `--smoke-flag-curve-mode` | 至少 0 | [tests/EnvelopeCommands.cpp:2424](../juce/src/tests/EnvelopeCommands.cpp#L2424) |
| `--smoke-flag-lane` | 至少 2 | [tests/EnvelopeCommands.cpp:2421](../juce/src/tests/EnvelopeCommands.cpp#L2421) |
| `--smoke-flag-overlap` | 至少 2 | [tests/EnvelopeCommands.cpp:2426](../juce/src/tests/EnvelopeCommands.cpp#L2426) |
| `--smoke-flag-point-value` | 至少 1 | [tests/EnvelopeCommands.cpp:2425](../juce/src/tests/EnvelopeCommands.cpp#L2425) |
| `--smoke-flags-field` | 至少 2 | [tests/EnvelopeCommands.cpp:2430](../juce/src/tests/EnvelopeCommands.cpp#L2430) |
| `--smoke-flatten-pitch-line` | 至少 0 | [tests/PitchCommands.cpp:1941](../juce/src/tests/PitchCommands.cpp#L1941) |
| `--smoke-follow-rule` | 至少 0 | [tests/PitchCommands.cpp:1948](../juce/src/tests/PitchCommands.cpp#L1948) |
| `--smoke-forced-portamento` | 至少 1 | [tests/NativeCommands.cpp:298](../juce/src/tests/NativeCommands.cpp#L298) |
| `--smoke-forced-portamento-audio` | 至少 2 | [tests/NativeCommands.cpp:297](../juce/src/tests/NativeCommands.cpp#L297) |
| `--smoke-forward-bend` | 至少 0 | [tests/InterchangeCommands.cpp:2748](../juce/src/tests/InterchangeCommands.cpp#L2748) |
| `--smoke-full-source-fcpe` | 至少 3 | [tests/NativeCommands.cpp:315](../juce/src/tests/NativeCommands.cpp#L315) |
| `--smoke-game-defaults` | 至少 1 | [tests/EditorCommands.cpp:445](../juce/src/tests/EditorCommands.cpp#L445) |
| `--smoke-gap-menu` | 至少 1 | [tests/TimelineCommands.cpp:2537](../juce/src/tests/TimelineCommands.cpp#L2537) |
| `--smoke-glide-seam` | 至少 0 | [tests/AudioCommands.cpp:3088](../juce/src/tests/AudioCommands.cpp#L3088) |
| `--smoke-graph-pitch-edit-batch` | 至少 1 | [tests/EditorCommands.cpp:394](../juce/src/tests/EditorCommands.cpp#L394) |
| `--smoke-hamood` | 至少 1 | [tests/LibraryCommands.cpp:277](../juce/src/tests/LibraryCommands.cpp#L277) |
| `--smoke-hamood-persistence` | 至少 1 | [tests/EditorCommands.cpp:408](../juce/src/tests/EditorCommands.cpp#L408) |
| `--smoke-hamood-utau` | 至少 3 | [tests/LibraryCommands.cpp:276](../juce/src/tests/LibraryCommands.cpp#L276) |
| `--smoke-hanzi-pinyin` | 至少 0 | [tests/NoteCommands.cpp:2200](../juce/src/tests/NoteCommands.cpp#L2200) |
| `--smoke-hf-daemon-owner` | 至少 2 | [tests/SynthesisCommands.cpp:321](../juce/src/tests/SynthesisCommands.cpp#L321) |
| `--smoke-hf-prewarm` | 至少 1 | [tests/AudioCommands.cpp:3083](../juce/src/tests/AudioCommands.cpp#L3083) |
| `--smoke-hifisampler` | 至少 2 | [tests/SynthesisCommands.cpp:300](../juce/src/tests/SynthesisCommands.cpp#L300) |
| `--smoke-hifisampler-envelope` | 至少 1 | [tests/SynthesisCommands.cpp:319](../juce/src/tests/SynthesisCommands.cpp#L319) |
| `--smoke-hifishifter-mel` | 至少 2 | [tests/SynthesisCommands.cpp:301](../juce/src/tests/SynthesisCommands.cpp#L301) |
| `--smoke-hn-cache` | 至少 3 | [tests/EditorCommands.cpp:406](../juce/src/tests/EditorCommands.cpp#L406) |
| `--smoke-host-pitch-projection` | 至少 1 | [tests/EditorCommands.cpp:393](../juce/src/tests/EditorCommands.cpp#L393) |
| `--smoke-independent-zoom` | 至少 0 | [tests/EditorCommands.cpp:434](../juce/src/tests/EditorCommands.cpp#L434) |
| `--smoke-insert-gap` | 至少 1 | [tests/TimelineCommands.cpp:2538](../juce/src/tests/TimelineCommands.cpp#L2538) |
| `--smoke-integrated` | 至少 0 | [tests/EditorCommands.cpp:442](../juce/src/tests/EditorCommands.cpp#L442) |
| `--smoke-integrated-ui` | 至少 1 | [tests/EditorCommands.cpp:441](../juce/src/tests/EditorCommands.cpp#L441) |
| `--smoke-japanese-dialog` | 至少 3 | [tests/LibraryCommands.cpp:283](../juce/src/tests/LibraryCommands.cpp#L283) |
| `--smoke-japanese-modes` | 至少 1 | [tests/LibraryCommands.cpp:285](../juce/src/tests/LibraryCommands.cpp#L285) |
| `--smoke-japanese-packaged` | 至少 2 | [tests/LibraryCommands.cpp:280](../juce/src/tests/LibraryCommands.cpp#L280) |
| `--smoke-japanese-safety` | 至少 3 | [tests/LibraryCommands.cpp:284](../juce/src/tests/LibraryCommands.cpp#L284) |
| `--smoke-keyboard-labels` | 至少 1 | [tests/NoteCommands.cpp:2186](../juce/src/tests/NoteCommands.cpp#L2186) |
| `--smoke-lane-labels` | 至少 0 | [tests/EnvelopeCommands.cpp:2422](../juce/src/tests/EnvelopeCommands.cpp#L2422) |
| `--smoke-lane-marquee` | 至少 1 | [tests/EnvelopeCommands.cpp:2420](../juce/src/tests/EnvelopeCommands.cpp#L2420) |
| `--smoke-legacy-native-source-usage` | 至少 1 | [tests/NativeCommands.cpp:348](../juce/src/tests/NativeCommands.cpp#L348) |
| `--smoke-llsm2-length` | 至少 0 | [tests/AudioCommands.cpp:3087](../juce/src/tests/AudioCommands.cpp#L3087) |
| `--smoke-load-timing` | 至少 1 | [tests/InterchangeCommands.cpp:2741](../juce/src/tests/InterchangeCommands.cpp#L2741) |
| `--smoke-local-material-scope` | 至少 1 | [tests/LibraryCommands.cpp:263](../juce/src/tests/LibraryCommands.cpp#L263) |
| `--smoke-lyric-envelope` | 至少 3 | [tests/NoteCommands.cpp:2187](../juce/src/tests/NoteCommands.cpp#L2187) |
| `--smoke-lyric-gate` | 至少 0 | [tests/NoteCommands.cpp:2191](../juce/src/tests/NoteCommands.cpp#L2191) |
| `--smoke-lyric-tab` | 至少 0 | [tests/NoteCommands.cpp:2192](../juce/src/tests/NoteCommands.cpp#L2192) |
| `--smoke-lyric-timing` | 至少 4 | [tests/NoteCommands.cpp:2188](../juce/src/tests/NoteCommands.cpp#L2188) |
| `--smoke-main-community` | 至少 1 | [tests/LibraryCommands.cpp:281](../juce/src/tests/LibraryCommands.cpp#L281) |
| `--smoke-main-japanese` | 至少 3 | [tests/LibraryCommands.cpp:282](../juce/src/tests/LibraryCommands.cpp#L282) |
| `--smoke-main-material-variants` | 至少 1 | [tests/LibraryCommands.cpp:259](../juce/src/tests/LibraryCommands.cpp#L259) |
| `--smoke-main-project-registration-ui` | 至少 1 | [tests/LibraryCommands.cpp:244](../juce/src/tests/LibraryCommands.cpp#L244) |
| `--smoke-main-source-replacement-ui` | 至少 2 | [tests/LibraryCommands.cpp:267](../juce/src/tests/LibraryCommands.cpp#L267) |
| `--smoke-manual-material-join` | 至少 1 | [tests/LibraryCommands.cpp:287](../juce/src/tests/LibraryCommands.cpp#L287) |
| `--smoke-material-annotation` | 至少 1 | [tests/LibraryCommands.cpp:273](../juce/src/tests/LibraryCommands.cpp#L273) |
| `--smoke-material-asset-tree` | 至少 1 | [tests/LibraryCommands.cpp:272](../juce/src/tests/LibraryCommands.cpp#L272) |
| `--smoke-material-binding` | 至少 1 | [tests/LibraryCommands.cpp:274](../juce/src/tests/LibraryCommands.cpp#L274) |
| `--smoke-material-collection` | 至少 1 | [tests/SynthesisCommands.cpp:279](../juce/src/tests/SynthesisCommands.cpp#L279) |
| `--smoke-material-format-auto` | 至少 1 | [tests/LibraryCommands.cpp:269](../juce/src/tests/LibraryCommands.cpp#L269) |
| `--smoke-material-insertion` | 至少 1 | [tests/LibraryCommands.cpp:271](../juce/src/tests/LibraryCommands.cpp#L271) |
| `--smoke-material-japanese-language` | 至少 3 | [tests/LibraryCommands.cpp:279](../juce/src/tests/LibraryCommands.cpp#L279) |
| `--smoke-material-library-flow` | 至少 2 | [tests/LibraryCommands.cpp:247](../juce/src/tests/LibraryCommands.cpp#L247) |
| `--smoke-material-pronunciation-catalog` | 至少 1 | [tests/LibraryCommands.cpp:264](../juce/src/tests/LibraryCommands.cpp#L264) |
| `--smoke-material-root-registration` | 至少 1 | [tests/LibraryCommands.cpp:248](../juce/src/tests/LibraryCommands.cpp#L248) |
| `--smoke-material-source-cache` | 至少 1 | [tests/LibraryCommands.cpp:246](../juce/src/tests/LibraryCommands.cpp#L246) |
| `--smoke-material-source-replacement` | 至少 1 | [tests/LibraryCommands.cpp:265](../juce/src/tests/LibraryCommands.cpp#L265) |
| `--smoke-material-topology` | 至少 1 | [tests/LibraryCommands.cpp:268](../juce/src/tests/LibraryCommands.cpp#L268) |
| `--smoke-material-topology-audio` | 至少 1 | [tests/LibraryCommands.cpp:266](../juce/src/tests/LibraryCommands.cpp#L266) |
| `--smoke-material-variants` | 至少 1 | [tests/LibraryCommands.cpp:255](../juce/src/tests/LibraryCommands.cpp#L255) |
| `--smoke-mcp-roots` | 至少 0 | [tests/InterchangeCommands.cpp:2745](../juce/src/tests/InterchangeCommands.cpp#L2745) |
| `--smoke-mcp-schema` | 至少 0 | [tests/InterchangeCommands.cpp:2746](../juce/src/tests/InterchangeCommands.cpp#L2746) |
| `--smoke-melodyne-provider` | 至少 0 | [tests/TimelineCommands.cpp:2530](../juce/src/tests/TimelineCommands.cpp#L2530) |
| `--smoke-melodyne-timing` | 至少 2 | [tests/EditorCommands.cpp:440](../juce/src/tests/EditorCommands.cpp#L440) |
| `--smoke-midi-export` | 至少 0 | [tests/InterchangeCommands.cpp:2750](../juce/src/tests/InterchangeCommands.cpp#L2750) |
| `--smoke-midi-export-scope` | 至少 1 | [tests/EditorCommands.cpp:397](../juce/src/tests/EditorCommands.cpp#L397) |
| `--smoke-midi-track-import` | 至少 0 | [tests/InterchangeCommands.cpp:2749](../juce/src/tests/InterchangeCommands.cpp#L2749) |
| `--smoke-missing-alias-piano` | 至少 0 | [tests/VoicebankCommands.cpp:2385](../juce/src/tests/VoicebankCommands.cpp#L2385) |
| `--smoke-mld3-melodic` | 至少 1 | [tests/NativeCommands.cpp:316](../juce/src/tests/NativeCommands.cpp#L316) |
| `--smoke-mld5` | 至少 3 | [tests/AudioCommands.cpp:3101](../juce/src/tests/AudioCommands.cpp#L3101) |
| `--smoke-mld5-continuous-audio` | 至少 1 | [tests/NativeCommands.cpp:321](../juce/src/tests/NativeCommands.cpp#L321) |
| `--smoke-mld5-continuous-plan` | 至少 1 | [tests/NativeCommands.cpp:325](../juce/src/tests/NativeCommands.cpp#L325) |
| `--smoke-mld5-false-uv-audio` | 至少 1 | [tests/NativeCommands.cpp:320](../juce/src/tests/NativeCommands.cpp#L320) |
| `--smoke-mld5-picker` | 至少 1 | [tests/NativeCommands.cpp:323](../juce/src/tests/NativeCommands.cpp#L323) |
| `--smoke-mld5-recovered` | 至少 1 | [tests/NativeCommands.cpp:322](../juce/src/tests/NativeCommands.cpp#L322) |
| `--smoke-mld5-render-order-ui` | 至少 1 | [tests/NativeCommands.cpp:324](../juce/src/tests/NativeCommands.cpp#L324) |
| `--smoke-model-self-check` | 至少 0 | [tests/VoicebankCommands.cpp:2382](../juce/src/tests/VoicebankCommands.cpp#L2382) |
| `--smoke-modeless-oto` | 至少 1 | [tests/SynthesisCommands.cpp:310](../juce/src/tests/SynthesisCommands.cpp#L310) |
| `--smoke-mou-boundary-drag` | 至少 2 | [tests/OtoCommands.cpp:2049](../juce/src/tests/OtoCommands.cpp#L2049) |
| `--smoke-mou-consonant-ticks` | 至少 2 | [tests/OtoCommands.cpp:2048](../juce/src/tests/OtoCommands.cpp#L2048) |
| `--smoke-mou-note-regions` | 至少 3 | [tests/OtoCommands.cpp:2053](../juce/src/tests/OtoCommands.cpp#L2053) |
| `--smoke-mou-oto-file` | 至少 1 | [tests/OtoCommands.cpp:2051](../juce/src/tests/OtoCommands.cpp#L2051) |
| `--smoke-mou-panel-counts` | 至少 1 | [tests/OtoCommands.cpp:2047](../juce/src/tests/OtoCommands.cpp#L2047) |
| `--smoke-mou-to-jie` | 至少 1 | [tests/SynthesisCommands.cpp:308](../juce/src/tests/SynthesisCommands.cpp#L308) |
| `--smoke-named-vowel` | 至少 1 | [tests/NativeCommands.cpp:299](../juce/src/tests/NativeCommands.cpp#L299) |
| `--smoke-native-audio-disconnect` | 至少 1 | [tests/NativeCommands.cpp:350](../juce/src/tests/NativeCommands.cpp#L350) |
| `--smoke-native-audio-link` | 至少 1 | [tests/NativeCommands.cpp:342](../juce/src/tests/NativeCommands.cpp#L342) |
| `--smoke-native-audio-overlap` | 至少 1 | [tests/NativeCommands.cpp:333](../juce/src/tests/NativeCommands.cpp#L333) |
| `--smoke-native-audio-overlap-focus` | 至少 1 | [tests/NativeCommands.cpp:332](../juce/src/tests/NativeCommands.cpp#L332) |
| `--smoke-native-audio-trim` | 至少 1 | [tests/NativeCommands.cpp:349](../juce/src/tests/NativeCommands.cpp#L349) |
| `--smoke-native-auto-material` | 至少 1 | [tests/LibraryCommands.cpp:286](../juce/src/tests/LibraryCommands.cpp#L286) |
| `--smoke-native-auto-material-ui` | 至少 1 | [tests/LibraryCommands.cpp:288](../juce/src/tests/LibraryCommands.cpp#L288) |
| `--smoke-native-boundary-stretch` | 至少 1 | [tests/NativeCommands.cpp:357](../juce/src/tests/NativeCommands.cpp#L357) |
| `--smoke-native-connection-graph` | 至少 1 | [tests/NativeCommands.cpp:307](../juce/src/tests/NativeCommands.cpp#L307) |
| `--smoke-native-consonant-display` | 至少 1 | [tests/NativeCommands.cpp:339](../juce/src/tests/NativeCommands.cpp#L339) |
| `--smoke-native-crossfade-handle` | 至少 1 | [tests/NativeCommands.cpp:327](../juce/src/tests/NativeCommands.cpp#L327) |
| `--smoke-native-envelope` | 至少 1 | [tests/NativeCommands.cpp:314](../juce/src/tests/NativeCommands.cpp#L314) |
| `--smoke-native-envelope-base` | 至少 0 | [tests/AudioCommands.cpp:3089](../juce/src/tests/AudioCommands.cpp#L3089) |
| `--smoke-native-gap-stretch` | 至少 1 | [tests/NativeCommands.cpp:358](../juce/src/tests/NativeCommands.cpp#L358) |
| `--smoke-native-hjm` | 至少 0 | [tests/InterchangeCommands.cpp:2742](../juce/src/tests/InterchangeCommands.cpp#L2742) |
| `--smoke-native-import-display` | 至少 2 | [tests/NativeCommands.cpp:356](../juce/src/tests/NativeCommands.cpp#L356) |
| `--smoke-native-import-performance` | 至少 2 | [tests/NativeCommands.cpp:352](../juce/src/tests/NativeCommands.cpp#L352) |
| `--smoke-native-incremental` | 至少 2 | [tests/NativeCommands.cpp:311](../juce/src/tests/NativeCommands.cpp#L311) |
| `--smoke-native-initial-pitch` | 至少 1 | [tests/NativeCommands.cpp:359](../juce/src/tests/NativeCommands.cpp#L359) |
| `--smoke-native-linked-envelope` | 至少 1 | [tests/NativeCommands.cpp:328](../juce/src/tests/NativeCommands.cpp#L328) |
| `--smoke-native-linked-pitch` | 至少 1 | [tests/NativeCommands.cpp:334](../juce/src/tests/NativeCommands.cpp#L334) |
| `--smoke-native-loudness` | 至少 1 | [tests/NativeCommands.cpp:360](../juce/src/tests/NativeCommands.cpp#L360) |
| `--smoke-native-noise` | 至少 3 | [tests/NativeCommands.cpp:313](../juce/src/tests/NativeCommands.cpp#L313) |
| `--smoke-native-noise-option` | 至少 2 | [tests/NativeCommands.cpp:310](../juce/src/tests/NativeCommands.cpp#L310) |
| `--smoke-native-note-copy-paste` | 至少 1 | [tests/NativeCommands.cpp:351](../juce/src/tests/NativeCommands.cpp#L351) |
| `--smoke-native-note-join` | 至少 1 | [tests/NativeCommands.cpp:345](../juce/src/tests/NativeCommands.cpp#L345) |
| `--smoke-native-note-move` | 至少 1 | [tests/NativeCommands.cpp:330](../juce/src/tests/NativeCommands.cpp#L330) |
| `--smoke-native-note-separation` | 至少 1 | [tests/NativeCommands.cpp:343](../juce/src/tests/NativeCommands.cpp#L343) |
| `--smoke-native-nsf-compatibility` | 至少 1 | [tests/NativeCommands.cpp:304](../juce/src/tests/NativeCommands.cpp#L304) |
| `--smoke-native-pitch-points` | 至少 0 | [tests/PitchCommands.cpp:1943](../juce/src/tests/PitchCommands.cpp#L1943) |
| `--smoke-native-pitch-seam` | 至少 0 | [tests/PitchCommands.cpp:1942](../juce/src/tests/PitchCommands.cpp#L1942) |
| `--smoke-native-pitch-visibility` | 至少 1 | [tests/NativeCommands.cpp:340](../juce/src/tests/NativeCommands.cpp#L340) |
| `--smoke-native-point-first` | 至少 1 | [tests/NativeCommands.cpp:337](../juce/src/tests/NativeCommands.cpp#L337) |
| `--smoke-native-reference-pitch` | 至少 1 | [tests/NativeCommands.cpp:341](../juce/src/tests/NativeCommands.cpp#L341) |
| `--smoke-native-rendered-waveform` | 至少 1 | [tests/NativeCommands.cpp:329](../juce/src/tests/NativeCommands.cpp#L329) |
| `--smoke-native-seam-ui` | 至少 2 | [tests/NativeCommands.cpp:355](../juce/src/tests/NativeCommands.cpp#L355) |
| `--smoke-native-separation-ui` | 至少 1 | [tests/NativeCommands.cpp:344](../juce/src/tests/NativeCommands.cpp#L344) |
| `--smoke-native-shutdown` | 至少 2 | [tests/NativeCommands.cpp:312](../juce/src/tests/NativeCommands.cpp#L312) |
| `--smoke-native-source-pitch` | 至少 2 | [tests/NativeCommands.cpp:353](../juce/src/tests/NativeCommands.cpp#L353) |
| `--smoke-native-source-pitch-restore` | 至少 1 | [tests/NativeCommands.cpp:331](../juce/src/tests/NativeCommands.cpp#L331) |
| `--smoke-native-sparse-pitch` | 至少 1 | [tests/NativeCommands.cpp:336](../juce/src/tests/NativeCommands.cpp#L336) |
| `--smoke-native-time-handles` | 恰好 1 | [tests/NativeCommands.cpp:317](../juce/src/tests/NativeCommands.cpp#L317) |
| `--smoke-native-timing` | 至少 0 | [tests/TimelineCommands.cpp:2531](../juce/src/tests/TimelineCommands.cpp#L2531) |
| `--smoke-native-trim-edges` | 至少 1 | [tests/NativeCommands.cpp:347](../juce/src/tests/NativeCommands.cpp#L347) |
| `--smoke-native-trim-expand` | 至少 1 | [tests/NativeCommands.cpp:346](../juce/src/tests/NativeCommands.cpp#L346) |
| `--smoke-native-unpitched-regions` | 至少 1 | [tests/NativeCommands.cpp:338](../juce/src/tests/NativeCommands.cpp#L338) |
| `--smoke-native-vibrato` | 至少 1 | [tests/NativeCommands.cpp:308](../juce/src/tests/NativeCommands.cpp#L308) |
| `--smoke-native-vibrato-render` | 至少 2 | [tests/NativeCommands.cpp:309](../juce/src/tests/NativeCommands.cpp#L309) |
| `--smoke-native-virtual-groups` | 至少 3 | [tests/NativeCommands.cpp:361](../juce/src/tests/NativeCommands.cpp#L361) |
| `--smoke-native-waveform-preview` | 至少 1 | [tests/NativeCommands.cpp:354](../juce/src/tests/NativeCommands.cpp#L354) |
| `--smoke-native-workflow-e2e` | 至少 2 | [tests/NativeCommands.cpp:305](../juce/src/tests/NativeCommands.cpp#L305) |
| `--smoke-new-track-draw` | 至少 0 | [tests/NoteCommands.cpp:2196](../juce/src/tests/NoteCommands.cpp#L2196) |
| `--smoke-normal-display` | 至少 1 | [tests/EditorCommands.cpp:423](../juce/src/tests/EditorCommands.cpp#L423) |
| `--smoke-note-across-tracks` | 至少 0 | [tests/TimelineCommands.cpp:2523](../juce/src/tests/TimelineCommands.cpp#L2523) |
| `--smoke-note-drag-threshold` | 至少 1 | [tests/TimelineCommands.cpp:2543](../juce/src/tests/TimelineCommands.cpp#L2543) |
| `--smoke-note-hints` | 至少 1 | [tests/EditorCommands.cpp:424](../juce/src/tests/EditorCommands.cpp#L424) |
| `--smoke-note-material-local-override` | 至少 1 | [tests/LibraryCommands.cpp:262](../juce/src/tests/LibraryCommands.cpp#L262) |
| `--smoke-note-menu-split` | 至少 0 | [tests/NoteCommands.cpp:2190](../juce/src/tests/NoteCommands.cpp#L2190) |
| `--smoke-note-oto` | 至少 0 | [tests/OtoCommands.cpp:2054](../juce/src/tests/OtoCommands.cpp#L2054) |
| `--smoke-note-stp` | 至少 0 | [tests/VoicebankCommands.cpp:2390](../juce/src/tests/VoicebankCommands.cpp#L2390) |
| `--smoke-note-waveform` | 至少 2 | [tests/AudioCommands.cpp:3081](../juce/src/tests/AudioCommands.cpp#L3081) |
| `--smoke-nsf-native-expression` | 至少 1 | [tests/NativeCommands.cpp:306](../juce/src/tests/NativeCommands.cpp#L306) |
| `--smoke-nsf-picker` | 至少 0 | [tests/SynthesisCommands.cpp:306](../juce/src/tests/SynthesisCommands.cpp#L306) |
| `--smoke-nsf-pitch-transitions` | 至少 2 | [tests/SynthesisCommands.cpp:303](../juce/src/tests/SynthesisCommands.cpp#L303) |
| `--smoke-nsf-project-note` | 至少 4 | [tests/SynthesisCommands.cpp:320](../juce/src/tests/SynthesisCommands.cpp#L320) |
| `--smoke-nsf-regions` | 至少 2 | [tests/SynthesisCommands.cpp:302](../juce/src/tests/SynthesisCommands.cpp#L302) |
| `--smoke-nsf-utau-f0` | 至少 0 | [tests/AudioCommands.cpp:3092](../juce/src/tests/AudioCommands.cpp#L3092) |
| `--smoke-nsf-utau-mix` | 至少 0 | [tests/AudioCommands.cpp:3093](../juce/src/tests/AudioCommands.cpp#L3093) |
| `--smoke-nsf-utau-phrase` | 至少 0 | [tests/AudioCommands.cpp:3090](../juce/src/tests/AudioCommands.cpp#L3090) |
| `--smoke-nsf-utau-plan` | 至少 0 | [tests/AudioCommands.cpp:3094](../juce/src/tests/AudioCommands.cpp#L3094) |
| `--smoke-nsf-utau-synth` | 至少 0 | [tests/AudioCommands.cpp:3091](../juce/src/tests/AudioCommands.cpp#L3091) |
| `--smoke-oto-audio` | 至少 1 | [tests/SynthesisCommands.cpp:322](../juce/src/tests/SynthesisCommands.cpp#L322) |
| `--smoke-oto-continuity` | 至少 1 | [tests/SynthesisCommands.cpp:312](../juce/src/tests/SynthesisCommands.cpp#L312) |
| `--smoke-oto-editor` | 至少 2 | [tests/OtoCommands.cpp:2044](../juce/src/tests/OtoCommands.cpp#L2044) |
| `--smoke-oto-hjm-discipline` | 至少 1 | [tests/OtoCommands.cpp:2055](../juce/src/tests/OtoCommands.cpp#L2055) |
| `--smoke-oto-overlap` | 至少 1 | [tests/SynthesisCommands.cpp:309](../juce/src/tests/SynthesisCommands.cpp#L309) |
| `--smoke-oto-playback` | 至少 0 | [tests/OtoCommands.cpp:2043](../juce/src/tests/OtoCommands.cpp#L2043) |
| `--smoke-oto-provenance` | 至少 1 | [tests/SynthesisCommands.cpp:277](../juce/src/tests/SynthesisCommands.cpp#L277) |
| `--smoke-oto-spectrum` | 至少 1 | [tests/SynthesisCommands.cpp:324](../juce/src/tests/SynthesisCommands.cpp#L324) |
| `--smoke-otto-material` | 至少 0 | [tests/LibraryCommands.cpp:275](../juce/src/tests/LibraryCommands.cpp#L275) |
| `--smoke-output-engine` | 至少 3 | [tests/EditorCommands.cpp:405](../juce/src/tests/EditorCommands.cpp#L405) |
| `--smoke-overlap-selector` | 至少 1 | [tests/EditorCommands.cpp:395](../juce/src/tests/EditorCommands.cpp#L395) |
| `--smoke-pane-split` | 恰好 1 | [tests/EditorCommands.cpp:435](../juce/src/tests/EditorCommands.cpp#L435) |
| `--smoke-paste-at-pointer` | 至少 0 | [tests/NoteCommands.cpp:2189](../juce/src/tests/NoteCommands.cpp#L2189) |
| `--smoke-paste-notes` | 至少 1 | [tests/NoteCommands.cpp:2201](../juce/src/tests/NoteCommands.cpp#L2201) |
| `--smoke-piano-roll` | 至少 1 | [tests/TimelineCommands.cpp:2548](../juce/src/tests/TimelineCommands.cpp#L2548) |
| `--smoke-piano-transport` | 至少 1 | [tests/EditorCommands.cpp:409](../juce/src/tests/EditorCommands.cpp#L409) |
| `--smoke-pitch-line` | 至少 0 | [tests/PitchCommands.cpp:1944](../juce/src/tests/PitchCommands.cpp#L1944) |
| `--smoke-pitch-point-selection` | 至少 1 | [tests/EditorCommands.cpp:414](../juce/src/tests/EditorCommands.cpp#L414) |
| `--smoke-play-until` | 至少 1 | [tests/AudioCommands.cpp:3099](../juce/src/tests/AudioCommands.cpp#L3099) |
| `--smoke-playback-priority` | 至少 2 | [tests/EditorCommands.cpp:419](../juce/src/tests/EditorCommands.cpp#L419) |
| `--smoke-playback-recovery` | 恰好 2 | [tests/AudioCommands.cpp:3098](../juce/src/tests/AudioCommands.cpp#L3098) |
| `--smoke-playhead-band` | 至少 1 | [tests/TimelineCommands.cpp:2545](../juce/src/tests/TimelineCommands.cpp#L2545) |
| `--smoke-point-first-pitch` | 至少 2 | [tests/EditorCommands.cpp:439](../juce/src/tests/EditorCommands.cpp#L439) |
| `--smoke-point-group` | 至少 1 | [tests/EditorCommands.cpp:415](../juce/src/tests/EditorCommands.cpp#L415) |
| `--smoke-prefix-jie` | 至少 0 | [tests/VoicebankCommands.cpp:2387](../juce/src/tests/VoicebankCommands.cpp#L2387) |
| `--smoke-prefix-map` | 至少 2 | [tests/OtoCommands.cpp:2050](../juce/src/tests/OtoCommands.cpp#L2050) |
| `--smoke-prefix-note` | 至少 0 | [tests/VoicebankCommands.cpp:2388](../juce/src/tests/VoicebankCommands.cpp#L2388) |
| `--smoke-prefix-waveform` | 至少 3 | [tests/AudioCommands.cpp:3080](../juce/src/tests/AudioCommands.cpp#L3080) |
| `--smoke-project-material-memory` | 至少 1 | [tests/LibraryCommands.cpp:250](../juce/src/tests/LibraryCommands.cpp#L250) |
| `--smoke-project-material-registration` | 至少 1 | [tests/LibraryCommands.cpp:261](../juce/src/tests/LibraryCommands.cpp#L261) |
| `--smoke-project-material-registration-model` | 至少 1 | [tests/LibraryCommands.cpp:260](../juce/src/tests/LibraryCommands.cpp#L260) |
| `--smoke-project-safety` | 至少 1 | [tests/EditorCommands.cpp:422](../juce/src/tests/EditorCommands.cpp#L422) |
| `--smoke-project-sharing` | 恰好 1 | [tests/EditorCommands.cpp:444](../juce/src/tests/EditorCommands.cpp#L444) |
| `--smoke-project-voicebank-assets` | 至少 1 | [tests/LibraryCommands.cpp:291](../juce/src/tests/LibraryCommands.cpp#L291) |
| `--smoke-pronunciation-timing` | 至少 1 | [tests/NativeCommands.cpp:301](../juce/src/tests/NativeCommands.cpp#L301) |
| `--smoke-psola` | 恰好 1 | [tests/NativeCommands.cpp:318](../juce/src/tests/NativeCommands.cpp#L318) |
| `--smoke-reference-track` | 至少 0 | [tests/TimelineCommands.cpp:2525](../juce/src/tests/TimelineCommands.cpp#L2525) |
| `--smoke-region-guides` | 至少 1 | [tests/EnvelopeCommands.cpp:2423](../juce/src/tests/EnvelopeCommands.cpp#L2423) |
| `--smoke-region-split` | 至少 2 | [tests/EnvelopeCommands.cpp:2429](../juce/src/tests/EnvelopeCommands.cpp#L2429) |
| `--smoke-registered-project-audio` | 至少 3 | [tests/EditorCommands.cpp:392](../juce/src/tests/EditorCommands.cpp#L392) |
| `--smoke-registration-facts` | 至少 1 | [tests/LibraryCommands.cpp:258](../juce/src/tests/LibraryCommands.cpp#L258) |
| `--smoke-render-capability` | 至少 0 | [tests/AudioCommands.cpp:3095](../juce/src/tests/AudioCommands.cpp#L3095) |
| `--smoke-render-order` | 至少 0 | [tests/AudioCommands.cpp:3086](../juce/src/tests/AudioCommands.cpp#L3086) |
| `--smoke-rest-lyric` | 至少 2 | [tests/VoicebankCommands.cpp:2384](../juce/src/tests/VoicebankCommands.cpp#L2384) |
| `--smoke-rest-playback` | 至少 3 | [tests/VoicebankCommands.cpp:2383](../juce/src/tests/VoicebankCommands.cpp#L2383) |
| `--smoke-ripple-delete` | 至少 1 | [tests/TimelineCommands.cpp:2539](../juce/src/tests/TimelineCommands.cpp#L2539) |
| `--smoke-roll-cull` | 至少 1 | [tests/TimelineCommands.cpp:2546](../juce/src/tests/TimelineCommands.cpp#L2546) |
| `--smoke-roll-drag` | 至少 1 | [tests/TimelineCommands.cpp:2544](../juce/src/tests/TimelineCommands.cpp#L2544) |
| `--smoke-roll-timing` | 至少 1 | [tests/TimelineCommands.cpp:2547](../juce/src/tests/TimelineCommands.cpp#L2547) |
| `--smoke-scroll-sync` | 至少 1 | [tests/TimelineCommands.cpp:2541](../juce/src/tests/TimelineCommands.cpp#L2541) |
| `--smoke-scroll-zoom` | 至少 1 | [tests/EditorCommands.cpp:436](../juce/src/tests/EditorCommands.cpp#L436) |
| `--smoke-shared-pitch-line` | 至少 0 | [tests/PitchCommands.cpp:1946](../juce/src/tests/PitchCommands.cpp#L1946) |
| `--smoke-single-entry-ui` | 至少 1 | [tests/EditorCommands.cpp:399](../juce/src/tests/EditorCommands.cpp#L399) |
| `--smoke-single-syllable` | 至少 0 | [tests/NoteCommands.cpp:2194](../juce/src/tests/NoteCommands.cpp#L2194) |
| `--smoke-source-breathiness` | 至少 1 | [tests/NativeCommands.cpp:335](../juce/src/tests/NativeCommands.cpp#L335) |
| `--smoke-source-edit-view` | 至少 1 | [tests/OtoCommands.cpp:2045](../juce/src/tests/OtoCommands.cpp#L2045) |
| `--smoke-splice-envelope` | 至少 1 | [tests/EnvelopeCommands.cpp:2419](../juce/src/tests/EnvelopeCommands.cpp#L2419) |
| `--smoke-stretch-items` | 至少 0 | [tests/AudioCommands.cpp:3085](../juce/src/tests/AudioCommands.cpp#L3085) |
| `--smoke-syllable-cuts` | 至少 0 | [tests/NoteCommands.cpp:2193](../juce/src/tests/NoteCommands.cpp#L2193) |
| `--smoke-tempo-change` | 至少 0 | [tests/EditorCommands.cpp:437](../juce/src/tests/EditorCommands.cpp#L437) |
| `--smoke-timeline-notes` | 至少 1 | [tests/EditorCommands.cpp:428](../juce/src/tests/EditorCommands.cpp#L428) |
| `--smoke-timeline-pit` | 至少 0 | [tests/EditorCommands.cpp:438](../juce/src/tests/EditorCommands.cpp#L438) |
| `--smoke-timeline-selection` | 至少 1 | [tests/EditorCommands.cpp:431](../juce/src/tests/EditorCommands.cpp#L431) |
| `--smoke-track-area-menu` | 至少 0 | [tests/TimelineCommands.cpp:2536](../juce/src/tests/TimelineCommands.cpp#L2536) |
| `--smoke-track-editing-interfaces-ui` | 至少 1 | [tests/EditorCommands.cpp:391](../juce/src/tests/EditorCommands.cpp#L391) |
| `--smoke-track-editor-view` | 至少 1 | [tests/EditorCommands.cpp:421](../juce/src/tests/EditorCommands.cpp#L421) |
| `--smoke-track-gain-envelope` | 至少 1 | [tests/EditorCommands.cpp:427](../juce/src/tests/EditorCommands.cpp#L427) |
| `--smoke-track-pitch-scope` | 至少 1 | [tests/EditorCommands.cpp:396](../juce/src/tests/EditorCommands.cpp#L396) |
| `--smoke-track-reorder` | 至少 1 | [tests/EditorCommands.cpp:411](../juce/src/tests/EditorCommands.cpp#L411) |
| `--smoke-track-source-pitch` | 至少 1 | [tests/PitchCommands.cpp:1939](../juce/src/tests/PitchCommands.cpp#L1939) |
| `--smoke-track-toggle-tips` | 至少 0 | [tests/TimelineCommands.cpp:2535](../juce/src/tests/TimelineCommands.cpp#L2535) |
| `--smoke-track-types` | 至少 1 | [tests/EditorCommands.cpp:388](../juce/src/tests/EditorCommands.cpp#L388) |
| `--smoke-translation-file` | 至少 1 | [tests/LibraryCommands.cpp:252](../juce/src/tests/LibraryCommands.cpp#L252) |
| `--smoke-translation-no-file` | 至少 1 | [tests/LibraryCommands.cpp:253](../juce/src/tests/LibraryCommands.cpp#L253) |
| `--smoke-tts-material-import` | 至少 2 | [tests/LibraryCommands.cpp:289](../juce/src/tests/LibraryCommands.cpp#L289) |
| `--smoke-tts-plugin` | 至少 1 | [tests/LibraryCommands.cpp:278](../juce/src/tests/LibraryCommands.cpp#L278) |
| `--smoke-unified-draw-action` | 至少 1 | [tests/EditorCommands.cpp:398](../juce/src/tests/EditorCommands.cpp#L398) |
| `--smoke-unified-material-editor` | 至少 1 | [tests/LibraryCommands.cpp:270](../juce/src/tests/LibraryCommands.cpp#L270) |
| `--smoke-unsaved-project` | 至少 1 | [tests/EditorCommands.cpp:420](../juce/src/tests/EditorCommands.cpp#L420) |
| `--smoke-ust` | 至少 1 | [tests/InterchangeCommands.cpp:2753](../juce/src/tests/InterchangeCommands.cpp#L2753) |
| `--smoke-ust-encoding` | 至少 1 | [tests/InterchangeCommands.cpp:2752](../juce/src/tests/InterchangeCommands.cpp#L2752) |
| `--smoke-ust-fidelity` | 至少 1 | [tests/SynthesisCommands.cpp:315](../juce/src/tests/SynthesisCommands.cpp#L315) |
| `--smoke-ust-import` | 至少 0 | [tests/InterchangeCommands.cpp:2751](../juce/src/tests/InterchangeCommands.cpp#L2751) |
| `--smoke-ust-pitch` | 至少 0 | [tests/InterchangeCommands.cpp:2743](../juce/src/tests/InterchangeCommands.cpp#L2743) |
| `--smoke-ust-vibrato` | 至少 0 | [tests/InterchangeCommands.cpp:2744](../juce/src/tests/InterchangeCommands.cpp#L2744) |
| `--smoke-ustx-importer` | 至少 1 | [tests/SynthesisCommands.cpp:281](../juce/src/tests/SynthesisCommands.cpp#L281) |
| `--smoke-utau` | 至少 0 | [tests/VoicebankCommands.cpp:2394](../juce/src/tests/VoicebankCommands.cpp#L2394) |
| `--smoke-utau-mode` | 至少 1 | [tests/OtoCommands.cpp:2052](../juce/src/tests/OtoCommands.cpp#L2052) |
| `--smoke-utau-overlap` | 至少 0 | [tests/VoicebankCommands.cpp:2389](../juce/src/tests/VoicebankCommands.cpp#L2389) |
| `--smoke-utau-overlap-pitch` | 至少 2 | [tests/SynthesisCommands.cpp:316](../juce/src/tests/SynthesisCommands.cpp#L316) |
| `--smoke-utau-resampler-settings` | 恰好 1 | [tests/SynthesisCommands.cpp:323](../juce/src/tests/SynthesisCommands.cpp#L323) |
| `--smoke-utau-selection` | 至少 1 | [tests/AudioCommands.cpp:3102](../juce/src/tests/AudioCommands.cpp#L3102) |
| `--smoke-utau-selection-playback` | 至少 1 | [tests/SynthesisCommands.cpp:311](../juce/src/tests/SynthesisCommands.cpp#L311) |
| `--smoke-utau-selection-scope` | 至少 1 | [tests/SynthesisCommands.cpp:280](../juce/src/tests/SynthesisCommands.cpp#L280) |
| `--smoke-utau-voicebank` | 至少 1 | [tests/VoicebankCommands.cpp:2393](../juce/src/tests/VoicebankCommands.cpp#L2393) |
| `--smoke-utau-waveform` | 至少 2 | [tests/AudioCommands.cpp:3082](../juce/src/tests/AudioCommands.cpp#L3082) |
| `--smoke-variant-asset-ui` | 至少 1 | [tests/LibraryCommands.cpp:249](../juce/src/tests/LibraryCommands.cpp#L249) |
| `--smoke-vertical-drag` | 至少 1 | [tests/TimelineCommands.cpp:2540](../juce/src/tests/TimelineCommands.cpp#L2540) |
| `--smoke-vibrato-bake` | 至少 1 | [tests/PitchCommands.cpp:1940](../juce/src/tests/PitchCommands.cpp#L1940) |
| `--smoke-vibrato-end` | 至少 0 | [tests/PitchCommands.cpp:1945](../juce/src/tests/PitchCommands.cpp#L1945) |
| `--smoke-vibrato-presets` | 至少 0 | [tests/PitchCommands.cpp:1947](../juce/src/tests/PitchCommands.cpp#L1947) |
| `--smoke-view-menu` | 至少 0 | [tests/TimelineCommands.cpp:2529](../juce/src/tests/TimelineCommands.cpp#L2529) |
| `--smoke-voicebank-family` | 至少 1 | [tests/SynthesisCommands.cpp:278](../juce/src/tests/SynthesisCommands.cpp#L278) |
| `--smoke-voicebank-import` | 至少 2 | [tests/SynthesisCommands.cpp:304](../juce/src/tests/SynthesisCommands.cpp#L304) |
| `--smoke-voicebank-index` | 至少 0 | [tests/VoicebankCommands.cpp:2386](../juce/src/tests/VoicebankCommands.cpp#L2386) |
| `--smoke-voicebank-multiselect` | 至少 1 | [tests/SynthesisCommands.cpp:307](../juce/src/tests/SynthesisCommands.cpp#L307) |
| `--smoke-voicebank-selection` | 至少 2 | [tests/SynthesisCommands.cpp:305](../juce/src/tests/SynthesisCommands.cpp#L305) |
| `--smoke-vowel-stretch-alignment` | 至少 1 | [tests/NativeCommands.cpp:303](../juce/src/tests/NativeCommands.cpp#L303) |
| `--smoke-vowel-timing-audio` | 至少 2 | [tests/NativeCommands.cpp:300](../juce/src/tests/NativeCommands.cpp#L300) |
| `--smoke-wav-export-options` | 至少 1 | [tests/EditorCommands.cpp:402](../juce/src/tests/EditorCommands.cpp#L402) |
| `--smoke-waveform-alignment` | 至少 2 | [tests/AudioCommands.cpp:3079](../juce/src/tests/AudioCommands.cpp#L3079) |
| `--smoke-waveform-toggle` | 至少 0 | [tests/AudioCommands.cpp:3077](../juce/src/tests/AudioCommands.cpp#L3077) |
| `--smoke-wcs-case` | 至少 1 | [tests/SynthesisCommands.cpp:314](../juce/src/tests/SynthesisCommands.cpp#L314) |
| `--smoke-wcs-native` | 至少 2 | [tests/NativeCommands.cpp:326](../juce/src/tests/NativeCommands.cpp#L326) |
| `--smoke-wcs-nonloop` | 至少 2 | [tests/SynthesisCommands.cpp:299](../juce/src/tests/SynthesisCommands.cpp#L299) |
| `--smoke-wheel` | 至少 0 | [tests/TimelineCommands.cpp:2532](../juce/src/tests/TimelineCommands.cpp#L2532) |

## 范围与静态体量

扫描自有 `juce/src` 非测试 `.h/.cpp/.inc`：283 个文件，115,502 行（包括注释和空行）。不含 juce/third_party、tests 和名称带 Smoke 的包含单元。

| 文件 | 行数 |
| --- | --- |
| [juce/src/ProjectModel.cpp](../juce/src/ProjectModel.cpp) | 13,205 |
| [juce/src/PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) | 12,777 |
| [juce/src/MainComponent.cpp](../juce/src/MainComponent.cpp) | 7,750 |
| [juce/src/AudioEngine.cpp](../juce/src/AudioEngine.cpp) | 5,510 |
| [juce/src/backend/UtauRenderer.cpp](../juce/src/backend/UtauRenderer.cpp) | 3,049 |
| [juce/src/OtoWaveformEditorComponent.cpp](../juce/src/OtoWaveformEditorComponent.cpp) | 2,960 |
| [juce/src/PinyinTable.inc](../juce/src/PinyinTable.inc) | 2,709 |
| [juce/src/SampleSettings.cpp](../juce/src/SampleSettings.cpp) | 2,333 |
| [juce/src/backend/NsfHifiganRenderer.cpp](../juce/src/backend/NsfHifiganRenderer.cpp) | 2,288 |
| [juce/src/AssetManagerComponent.cpp](../juce/src/AssetManagerComponent.cpp) | 2,243 |
| [juce/src/backend/McpServer.cpp](../juce/src/backend/McpServer.cpp) | 2,096 |
| [juce/src/ProjectModel.h](../juce/src/ProjectModel.h) | 1,855 |
| [juce/src/PianoRollComponent.h](../juce/src/PianoRollComponent.h) | 1,739 |
| [juce/src/backend/MelodyneImporter.cpp](../juce/src/backend/MelodyneImporter.cpp) | 1,324 |
| [juce/src/TimelineComponent.cpp](../juce/src/TimelineComponent.cpp) | 1,289 |

完整扫描指纹及接口条目：[interface-audit-inventory.json](interface-audit-inventory.json)。行数用于导航和识别职责集中，不是性能或质量评分。
