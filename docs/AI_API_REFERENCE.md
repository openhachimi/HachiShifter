# 实际接口声明清单（自动生成）

核对日期：2026-11-18。配套解读：[功能主入口与架构审计](AI_INTERFACE_ARCHITECTURE.md)。

这是源文件导航，不是承诺稳定的公共 SDK。仅枚举下列 11 个边界类的公开方法，不把 private 函数、UI 回调、纯计算辅助函数或每个第三方函数算作产品接口。重载各列一行；诊断接口单独标记。源码行号为生成时位置。

生成命令：`python tools/generate-interface-reference.py`。词法提取不是 C++ 编译器，不能用条目数证明所有业务路径正确；新增边界类时需更新脚本 HEADERS。

## ProjectModel（220 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `ProjectModel()` | 生命周期 | [ProjectModel.h:1076](../juce/src/ProjectModel.h#L1076) |
| `ProjectData snapshot() const` | 业务／适配 | [ProjectModel.h:1078](../juce/src/ProjectModel.h#L1078) |
| `std::uint64_t revisionNumber() const` | 业务／适配 | [ProjectModel.h:1079](../juce/src/ProjectModel.h#L1079) |
| `std::uint64_t documentIdentity() const` | 业务／适配 | [ProjectModel.h:1081](../juce/src/ProjectModel.h#L1081) |
| `void replace(ProjectData replacement)` | 业务／适配 | [ProjectModel.h:1082](../juce/src/ProjectModel.h#L1082) |
| `void resetDocument(ProjectData replacement = {})` | 业务／适配 | [ProjectModel.h:1084](../juce/src/ProjectModel.h#L1084) |
| `void clear()` | 业务／适配 | [ProjectModel.h:1085](../juce/src/ProjectModel.h#L1085) |
| `void setAssetManagerVisible(bool visible)` | 业务／适配 | [ProjectModel.h:1087](../juce/src/ProjectModel.h#L1087) |
| `bool setHamoodState(const juce::String& state, juce::String& error)` | 业务／适配 | [ProjectModel.h:1088](../juce/src/ProjectModel.h#L1088) |
| `bool undo()` | 业务／适配 | [ProjectModel.h:1089](../juce/src/ProjectModel.h#L1089) |
| `bool redo()` | 业务／适配 | [ProjectModel.h:1090](../juce/src/ProjectModel.h#L1090) |
| `bool canUndo() const` | 业务／适配 | [ProjectModel.h:1091](../juce/src/ProjectModel.h#L1091) |
| `bool canRedo() const` | 业务／适配 | [ProjectModel.h:1092](../juce/src/ProjectModel.h#L1092) |
| `juce::String addAudioFile(const juce::File& file, double durationSeconds, double startSeconds = 0.0, const juce::String& targetTrackId = {}, const VoicebankOtoEntry* oto = nullptr, UtauMode otoMode = UtauMode::classic, bool readSourceAnnotations = true)` | 业务／适配 | [ProjectModel.h:1094](../juce/src/ProjectModel.h#L1094) |
| `juce::String addMaterialPronunciations( const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const std::vector<juce::String>& selectedRegionIds, double absoluteStart, const juce::String& targetTrackId, juce::String& error, const juce::String& chosenAlias = {})` | 业务／适配 | [ProjectModel.h:1107](../juce/src/ProjectModel.h#L1107) |
| `juce::String addTypedTrack(TrackType type = TrackType::hachi, const juce::String& name = {})` | 业务／适配 | [ProjectModel.h:1112](../juce/src/ProjectModel.h#L1112) |
| `juce::String addTrack(const juce::String& name, bool compose = true, bool referenceOnly = false, bool accompaniment = false, TrackType type = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1114](../juce/src/ProjectModel.h#L1114) |
| `void setTrackReferenceOnly(const juce::String& trackId, bool referenceOnly)` | 业务／适配 | [ProjectModel.h:1117](../juce/src/ProjectModel.h#L1117) |
| `bool setTrackReference(const juce::String& tunedTrackId,const juce::String& referenceTrackId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1121](../juce/src/ProjectModel.h#L1121) |
| `juce::String createScoreReferenceLayers(const juce::String& referenceTrackId, const juce::String& tuningName, juce::String& error)` | 业务／适配 | [ProjectModel.h:1126](../juce/src/ProjectModel.h#L1126) |
| `const TrackData* scoreReferenceFor(const ProjectData&, const juce::String& tuningTrackId) const` | 业务／适配 | [ProjectModel.h:1129](../juce/src/ProjectModel.h#L1129) |
| `static bool projectScoreReferenceTargets(ProjectData& data, juce::String& trackId, std::vector<juce::String>& noteIds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1134](../juce/src/ProjectModel.h#L1134) |
| `juce::String materializeScoreReferenceNote(const juce::String& referenceNoteId, juce::String& tuningTrackId, juce::String& error)` | 业务／适配 | [ProjectModel.h:1136](../juce/src/ProjectModel.h#L1136) |
| `void setTrackName(const juce::String& trackId, const juce::String& name)` | 业务／适配 | [ProjectModel.h:1138](../juce/src/ProjectModel.h#L1138) |
| `bool setClipNotesIfEmpty(const juce::String& clipId, std::vector<NoteData> notes)` | 业务／适配 | [ProjectModel.h:1139](../juce/src/ProjectModel.h#L1139) |
| `std::size_t markNativeUnpitchedRegions(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1140](../juce/src/ProjectModel.h#L1140) |
| `bool setNativeTrimSourceAnalysis(const juce::File& file, const std::vector<NoteData>& sourceNotes, const juce::String& expectedSourceFingerprint = {}, std::uint64_t expectedDocument = 0)` | 业务／适配 | [ProjectModel.h:1141](../juce/src/ProjectModel.h#L1141) |
| `bool setClipAudioAnalysis(const juce::String& clipId, std::vector<NoteData> notes, const ClipData& importedClip = ClipData{}, std::uint64_t expectedDocument = 0)` | 业务／适配 | [ProjectModel.h:1144](../juce/src/ProjectModel.h#L1144) |
| `bool addMidiFile(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1146](../juce/src/ProjectModel.h#L1146) |
| `static std::vector<MidiTrackChoice> midiTrackChoices(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1156](../juce/src/ProjectModel.h#L1156) |
| `juce::String addMidiTrack(const juce::File& file, int trackIndex, juce::String& error)` | 业务／适配 | [ProjectModel.h:1163](../juce/src/ProjectModel.h#L1163) |
| `static bool writeMidiFile(const ProjectData& data, const juce::File& file, juce::String& error, const juce::String& trackId = {}, bool includeMuted = false)` | 业务／适配 | [ProjectModel.h:1171](../juce/src/ProjectModel.h#L1171) |
| `bool addUstFile(const juce::File& file, juce::String& error, juce::StringArray& warnings, UstImportMode mode = UstImportMode::addTrack, juce::String* importedTrackId = nullptr, int encoding = 0, TrackType destinationType = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1189](../juce/src/ProjectModel.h#L1189) |
| `bool exportUst(const juce::File& file, const juce::String& trackId, juce::String& error, juce::StringArray& warnings, int encoding = 0) const` | 业务／适配 | [ProjectModel.h:1194](../juce/src/ProjectModel.h#L1194) |
| `void setTempo(double bpm, int numerator, int denominator = 4)` | 业务／适配 | [ProjectModel.h:1196](../juce/src/ProjectModel.h#L1196) |
| `void setTempoChange(double quarterPosition, double bpm, bool synchronizeNotes = true)` | 业务／适配 | [ProjectModel.h:1199](../juce/src/ProjectModel.h#L1199) |
| `juce::int64 contentFingerprint() const` | 业务／适配 | [ProjectModel.h:1203](../juce/src/ProjectModel.h#L1203) |
| `static juce::String canonicalStateFingerprint(const ProjectData&)` | 业务／适配 | [ProjectModel.h:1206](../juce/src/ProjectModel.h#L1206) |
| `static juce::String registrationMusicSourceFingerprint(const ProjectData&)` | 业务／适配 | [ProjectModel.h:1208](../juce/src/ProjectModel.h#L1208) |
| `bool adoptRegisteredMaterialBindings(std::uint64_t expectedRevision, const juce::String& expectedFingerprint, const std::vector<ProjectMaterialRegistrationOwnerBinding>& owners, const std::vector<ProjectMaterialRegistrationNoteBinding>& notes, juce::String& error)` | 业务／适配 | [ProjectModel.h:1209](../juce/src/ProjectModel.h#L1209) |
| `void setGridDivision(const juce::String& division)` | 业务／适配 | [ProjectModel.h:1214](../juce/src/ProjectModel.h#L1214) |
| `void setNoteEditDivision(int division)` | 业务／适配 | [ProjectModel.h:1215](../juce/src/ProjectModel.h#L1215) |
| `void setBaseScale(const juce::String& scale)` | 业务／适配 | [ProjectModel.h:1216](../juce/src/ProjectModel.h#L1216) |
| `void setTrackCompose(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1217](../juce/src/ProjectModel.h#L1217) |
| `void setTrackMuted(const juce::String& trackId, bool muted)` | 业务／适配 | [ProjectModel.h:1218](../juce/src/ProjectModel.h#L1218) |
| `void setTrackSolo(const juce::String& trackId, bool solo)` | 业务／适配 | [ProjectModel.h:1219](../juce/src/ProjectModel.h#L1219) |
| `void setTrackVolume(const juce::String& trackId, float volume)` | 业务／适配 | [ProjectModel.h:1220](../juce/src/ProjectModel.h#L1220) |
| `void setClipGainEnvelope(const juce::String& clipId, std::vector<GainEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1221](../juce/src/ProjectModel.h#L1221) |
| `void setTrackPan(const juce::String& trackId, float pan)` | 业务／适配 | [ProjectModel.h:1222](../juce/src/ProjectModel.h#L1222) |
| `void setTrackSmoothOverlaps(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1223](../juce/src/ProjectModel.h#L1223) |
| `void setTrackNormalizeVolume(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1224](../juce/src/ProjectModel.h#L1224) |
| `void setTrackNsfSmoothPitchTransitions(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1225](../juce/src/ProjectModel.h#L1225) |
| `void setTrackNsfNoiseProtection(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1226](../juce/src/ProjectModel.h#L1226) |
| `void setTrackNsfHnsepEnabled(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1227](../juce/src/ProjectModel.h#L1227) |
| `void setTrackVoicebankDirectory(const juce::String& trackId, const juce::File& directory)` | 业务／适配 | [ProjectModel.h:1228](../juce/src/ProjectModel.h#L1228) |
| `void setTrackUtauConsonantVelocity(const juce::String& trackId, int velocity)` | 业务／适配 | [ProjectModel.h:1230](../juce/src/ProjectModel.h#L1230) |
| `void setTrackUtauGlobalFlags(const juce::String& trackId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1231](../juce/src/ProjectModel.h#L1231) |
| `void setUtauMode(UtauMode mode)` | 业务／适配 | [ProjectModel.h:1232](../juce/src/ProjectModel.h#L1232) |
| `void setTrackUtauMode(const juce::String& trackId, UtauMode mode)` | 业务／适配 | [ProjectModel.h:1233](../juce/src/ProjectModel.h#L1233) |
| `void setTrackChineseCvvc(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1234](../juce/src/ProjectModel.h#L1234) |
| `void setTrackCvvcCurveCrossfade(const juce::String& trackId, bool curved)` | 业务／适配 | [ProjectModel.h:1235](../juce/src/ProjectModel.h#L1235) |
| `void setTrackOutputEngine(const juce::String& trackId, UtauOutputEngine engine, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 业务／适配 | [ProjectModel.h:1236](../juce/src/ProjectModel.h#L1236) |
| `void setNotesVibrato(const std::vector<juce::String>& noteIds, const NoteData& parameters, bool enabled, std::optional<bool> realLine = std::nullopt)` | 业务／适配 | [ProjectModel.h:1238](../juce/src/ProjectModel.h#L1238) |
| `void setNotesVibratoRealLine(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1241](../juce/src/ProjectModel.h#L1241) |
| `bool bakeNoteVibratoIntoPitch(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1245](../juce/src/ProjectModel.h#L1245) |
| `void setNotesUtauSplice(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1246](../juce/src/ProjectModel.h#L1246) |
| `bool setPointCurves(std::vector<PointCurveEdit> edits, std::uint64_t expectedRevision, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1274](../juce/src/ProjectModel.h#L1274) |
| `bool previewPointCurves(const std::vector<PointCurveEdit>& edits, std::uint64_t expectedRevision, PointCurvePlanPreview&, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1276](../juce/src/ProjectModel.h#L1276) |
| `bool resetCvvcBoundaries(const std::vector<juce::String>& noteIds, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1279](../juce/src/ProjectModel.h#L1279) |
| `bool setCvvcBoundary(const juce::String& noteId, int rightPart, double position, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1280](../juce/src/ProjectModel.h#L1280) |
| `bool setCvvcEnvelopes(std::vector<CvvcEnvelopeEdit>, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1281](../juce/src/ProjectModel.h#L1281) |
| `bool setCvvcEnvelope(const juce::String& noteId, int part, const juce::String& flag, backend::CvvcEnvelopeCurve points, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1282](../juce/src/ProjectModel.h#L1282) |
| `void setNotesUtauFlagCurveEnabled(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1284](../juce/src/ProjectModel.h#L1284) |
| `bool resetNotesUtauFlagCurves(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1291](../juce/src/ProjectModel.h#L1291) |
| `bool resetNotesUtauFlagCurve(const std::vector<juce::String>& noteIds, const juce::String& flag)` | 业务／适配 | [ProjectModel.h:1293](../juce/src/ProjectModel.h#L1293) |
| `bool setNoteUtauFlagCurves(const juce::String& flag, const std::map<juce::String, std::vector<FlagCurvePoint>>& edits, std::optional<std::uint64_t> expectedRevision = std::nullopt, bool enabledOnly = true)` | 业务／适配 | [ProjectModel.h:1297](../juce/src/ProjectModel.h#L1297) |
| `bool setNoteUtauFlagCurve(const juce::String& noteId, const juce::String& flag, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1300](../juce/src/ProjectModel.h#L1300) |
| `void setNotesRegionFlags(const std::vector<juce::String>& noteIds, bool split, const juce::String& first, const juce::String& second, const juce::String& third, const juce::String& fourth)` | 业务／适配 | [ProjectModel.h:1302](../juce/src/ProjectModel.h#L1302) |
| `void setNotesUtauJieSplitCleared(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1306](../juce/src/ProjectModel.h#L1306) |
| `void setNotesUtauJieSplit(const std::vector<juce::String>& noteIds, double first, double second, double third)` | 业务／适配 | [ProjectModel.h:1307](../juce/src/ProjectModel.h#L1307) |
| `void clearNotesUtauJieSplit(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1309](../juce/src/ProjectModel.h#L1309) |
| `void setTrackPitchAlgorithm(const juce::String& trackId, PitchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1310](../juce/src/ProjectModel.h#L1310) |
| `void setTrackStretchAlgorithm(const juce::String& trackId, StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1311](../juce/src/ProjectModel.h#L1311) |
| `void setPitchAlgorithm(PitchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1312](../juce/src/ProjectModel.h#L1312) |
| `void setStretchAlgorithm(StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1313](../juce/src/ProjectModel.h#L1313) |
| `void setTrackRenderOrder(const juce::String& trackId, RenderOrder order, std::optional<bool> mergeContiguous = {})` | 业务／适配 | [ProjectModel.h:1314](../juce/src/ProjectModel.h#L1314) |
| `void setRenderOrder(RenderOrder order)` | 业务／适配 | [ProjectModel.h:1316](../juce/src/ProjectModel.h#L1316) |
| `void moveClip(const juce::String& clipId, double startSeconds)` | 业务／适配 | [ProjectModel.h:1317](../juce/src/ProjectModel.h#L1317) |
| `bool canSplitClip(const juce::String& clipId, double absoluteSeconds) const` | 业务／适配 | [ProjectModel.h:1318](../juce/src/ProjectModel.h#L1318) |
| `juce::String splitClip(const juce::String& clipId, double absoluteSeconds)` | 业务／适配 | [ProjectModel.h:1321](../juce/src/ProjectModel.h#L1321) |
| `juce::String duplicateClip(const juce::String& clipId, double startSeconds = -1.0, const juce::String& targetTrackId = {})` | 业务／适配 | [ProjectModel.h:1322](../juce/src/ProjectModel.h#L1322) |
| `void resizeClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1325](../juce/src/ProjectModel.h#L1325) |
| `bool trimClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1327](../juce/src/ProjectModel.h#L1327) |
| `void setClipGain(const juce::String& clipId, float gain)` | 业务／适配 | [ProjectModel.h:1328](../juce/src/ProjectModel.h#L1328) |
| `void setClipFades(const juce::String& clipId, double fadeInSeconds, double fadeOutSeconds)` | 业务／适配 | [ProjectModel.h:1329](../juce/src/ProjectModel.h#L1329) |
| `void setClipMuted(const juce::String& clipId, bool muted)` | 业务／适配 | [ProjectModel.h:1331](../juce/src/ProjectModel.h#L1331) |
| `void setClipNoteHints(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1332](../juce/src/ProjectModel.h#L1332) |
| `void setClipNormalDisplay(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1333](../juce/src/ProjectModel.h#L1333) |
| `void removeClip(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1334](../juce/src/ProjectModel.h#L1334) |
| `void removeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1335](../juce/src/ProjectModel.h#L1335) |
| `bool canMergeClips(const std::vector<juce::String>& clipIds) const` | 业务／适配 | [ProjectModel.h:1336](../juce/src/ProjectModel.h#L1336) |
| `juce::String mergeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1337](../juce/src/ProjectModel.h#L1337) |
| `void moveClips(const std::vector<juce::String>& clipIds, double deltaSeconds, int trackDelta = 0)` | 业务／适配 | [ProjectModel.h:1338](../juce/src/ProjectModel.h#L1338) |
| `void removeTrack(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1339](../juce/src/ProjectModel.h#L1339) |
| `void transposeNote(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1340](../juce/src/ProjectModel.h#L1340) |
| `void transposeNotes(const std::vector<juce::String>& noteIds, float semitones)` | 业务／适配 | [ProjectModel.h:1341](../juce/src/ProjectModel.h#L1341) |
| `bool moveUtauNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1345](../juce/src/ProjectModel.h#L1345) |
| `bool moveNativeNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1349](../juce/src/ProjectModel.h#L1349) |
| `bool setNativeNoteTransition(const juce::String& noteId,std::optional<double> middleSourceSeconds,juce::String& error)` | 业务／适配 | [ProjectModel.h:1353](../juce/src/ProjectModel.h#L1353) |
| `bool trimNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1354](../juce/src/ProjectModel.h#L1354) |
| `bool resizeNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1355](../juce/src/ProjectModel.h#L1355) |
| `bool alignNotePreutteranceToGrid(const juce::String& noteId, double quarterStep, juce::String& error)` | 业务／适配 | [ProjectModel.h:1358](../juce/src/ProjectModel.h#L1358) |
| `void setNotesMidi(const std::vector<juce::String>& noteIds, float midiNote)` | 业务／适配 | [ProjectModel.h:1359](../juce/src/ProjectModel.h#L1359) |
| `void averageNotesMidi(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1360](../juce/src/ProjectModel.h#L1360) |
| `void quantizeNotesMidi(const std::vector<juce::String>& noteIds, float stepSemitones = 1.0f)` | 业务／适配 | [ProjectModel.h:1361](../juce/src/ProjectModel.h#L1361) |
| `std::vector<juce::String> notesOverlapping( const juce::String& clipId, double fromSeconds, double toSeconds) const` | 业务／适配 | [ProjectModel.h:1365](../juce/src/ProjectModel.h#L1365) |
| `std::vector<juce::String> insertNotes( const juce::String& clipId, const std::vector<NoteData>& noteTemplates, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1367](../juce/src/ProjectModel.h#L1367) |
| `std::vector<juce::String> insertNativeAudioClips( const juce::String& trackId, const std::vector<ClipData>& templates, const std::vector<NativeConnection>& connections, double atSeconds)` | 业务／适配 | [ProjectModel.h:1370](../juce/src/ProjectModel.h#L1370) |
| `std::vector<juce::String> duplicateNotes( const std::vector<juce::String>& noteIds, const juce::String& targetClipId, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1373](../juce/src/ProjectModel.h#L1373) |
| `void resizeNote(const juce::String& noteId, double newStart, double newDuration)` | 业务／适配 | [ProjectModel.h:1376](../juce/src/ProjectModel.h#L1376) |
| `juce::String splitNote(const juce::String& noteId, double localSeconds)` | 业务／适配 | [ProjectModel.h:1377](../juce/src/ProjectModel.h#L1377) |
| `juce::String mergeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1379](../juce/src/ProjectModel.h#L1379) |
| `bool canJoinNativeNotes(const juce::String&,const juce::String&) const` | 业务／适配 | [ProjectModel.h:1380](../juce/src/ProjectModel.h#L1380) |
| `juce::String joinNativeNotes(const juce::String&,const juce::String&)` | 业务／适配 | [ProjectModel.h:1381](../juce/src/ProjectModel.h#L1381) |
| `void setNotesConnection(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1384](../juce/src/ProjectModel.h#L1384) |
| `bool setNotesPortamento(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error, double durationSeconds = 0.1)` | 业务／适配 | [ProjectModel.h:1387](../juce/src/ProjectModel.h#L1387) |
| `bool forceNativeConnection(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error, double durationSeconds = 0.1)` | 业务／适配 | [ProjectModel.h:1392](../juce/src/ProjectModel.h#L1392) |
| `bool setConnectionPitchCurve(const juce::String& connectionId, std::vector<PitchCurveEditPoint> absolutePoints, juce::String& error)` | 业务／适配 | [ProjectModel.h:1398](../juce/src/ProjectModel.h#L1398) |
| `bool setConnectionPitchPoint(const juce::String& connectionId, int pointIndex, PitchCurveEditPoint absolutePoint, juce::String& error)` | 业务／适配 | [ProjectModel.h:1400](../juce/src/ProjectModel.h#L1400) |
| `juce::String createNativeVirtualConnection(const std::vector<juce::String>& orderedNoteIds, bool automaticPitch,juce::String& error,double durationSeconds=.1,bool automaticallyCreated=false, const NativeSplitTransitionEvidence* splitTransition=nullptr,bool sharedPitch=false)` | 业务／适配 | [ProjectModel.h:1404](../juce/src/ProjectModel.h#L1404) |
| `bool setNativeVirtualConnectionForNotes(const std::vector<juce::String>& noteIds,bool enabled, bool automaticPitch,juce::String& error,double durationSeconds=.1,bool automaticallyCreated=false, const NativeSplitTransitionEvidence* splitTransition=nullptr,bool sharedPitch=false)` | 业务／适配 | [ProjectModel.h:1409](../juce/src/ProjectModel.h#L1409) |
| `bool setNativeVirtualConnectionEnabled(const juce::String& groupId,bool enabled,juce::String& error)` | 业务／适配 | [ProjectModel.h:1412](../juce/src/ProjectModel.h#L1412) |
| `bool setNativeVirtualMovementCoupled(const juce::String& groupId,bool coupled,juce::String& error)` | 业务／适配 | [ProjectModel.h:1413](../juce/src/ProjectModel.h#L1413) |
| `bool removeNativeVirtualConnection(const juce::String& groupId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1414](../juce/src/ProjectModel.h#L1414) |
| `bool setNativeVirtualPitchCurve(const juce::String& groupId, const std::vector<PitchCurveEditPoint>& absolutePoints,juce::String& error)` | 业务／适配 | [ProjectModel.h:1415](../juce/src/ProjectModel.h#L1415) |
| `bool generateNativeVirtualPitch(const juce::String& groupId,juce::String& error, bool replaceExplicitControls=false,juce::String* diagnostic=nullptr, double automaticGlideAmplitude=1.0)` | 业务／适配 | [ProjectModel.h:1420](../juce/src/ProjectModel.h#L1420) |
| `bool resetNativeVirtualPitchCurve(const juce::String& groupId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1423](../juce/src/ProjectModel.h#L1423) |
| `bool setNativeVirtualHandoverWindow(const juce::String& groupId,const juce::String& leftNoteId, const juce::String& rightNoteId,double absoluteFrom,double absoluteTo,juce::String& error)` | 业务／适配 | [ProjectModel.h:1424](../juce/src/ProjectModel.h#L1424) |
| `bool resetNativeVirtualHandoverWindow(const juce::String& groupId,const juce::String& leftNoteId, const juce::String& rightNoteId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1426](../juce/src/ProjectModel.h#L1426) |
| `juce::String mergeMelodyneConsonant(const NativeConsonantMergeEvidence&,juce::String& error)` | 业务／适配 | [ProjectModel.h:1428](../juce/src/ProjectModel.h#L1428) |
| `bool restoreMelodyneConsonant(const juce::String& mergedNoteId,bool discardMergedEdits,juce::String& error)` | 业务／适配 | [ProjectModel.h:1429](../juce/src/ProjectModel.h#L1429) |
| `bool disconnectNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1430](../juce/src/ProjectModel.h#L1430) |
| `bool linkNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1431](../juce/src/ProjectModel.h#L1431) |
| `bool setNativeAudioOverlap(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1432](../juce/src/ProjectModel.h#L1432) |
| `juce::String insertPrefixNote(const juce::String& noteId, double targetOverlapSeconds)` | 业务／适配 | [ProjectModel.h:1437](../juce/src/ProjectModel.h#L1437) |
| `void setNoteModulation(const juce::String& noteId, float modulation)` | 业务／适配 | [ProjectModel.h:1439](../juce/src/ProjectModel.h#L1439) |
| `bool canSetNotesModulation(const std::vector<juce::String>& noteIds, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1440](../juce/src/ProjectModel.h#L1440) |
| `bool setNotesModulation(const std::vector<juce::String>& noteIds, float modulation, std::uint64_t expectedRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1441](../juce/src/ProjectModel.h#L1441) |
| `void setNoteDrift(const juce::String& noteId, float drift)` | 业务／适配 | [ProjectModel.h:1443](../juce/src/ProjectModel.h#L1443) |
| `bool canSetNotesDrift(const std::vector<juce::String>& noteIds, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1446](../juce/src/ProjectModel.h#L1446) |
| `bool setNotesDrift(const std::vector<juce::String>& noteIds, float drift, std::uint64_t expectedRevision, juce::String& error, bool requireEditableSource = true)` | 业务／适配 | [ProjectModel.h:1447](../juce/src/ProjectModel.h#L1447) |
| `void setNoteTension(const juce::String& noteId, float tension)` | 业务／适配 | [ProjectModel.h:1449](../juce/src/ProjectModel.h#L1449) |
| `void setNoteBreath(const juce::String& noteId, float breath)` | 业务／适配 | [ProjectModel.h:1450](../juce/src/ProjectModel.h#L1450) |
| `void setNoteFormant(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1451](../juce/src/ProjectModel.h#L1451) |
| `void setNoteGain(const juce::String& noteId, float gain)` | 业务／适配 | [ProjectModel.h:1452](../juce/src/ProjectModel.h#L1452) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode)` | 业务／适配 | [ProjectModel.h:1453](../juce/src/ProjectModel.h#L1453) |
| `bool setNotesNativeEnvelope(const std::vector<juce::String>& noteIds, const backend::NativeEnvelopeSettings& settings)` | 业务／适配 | [ProjectModel.h:1454](../juce/src/ProjectModel.h#L1454) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode, const backend::TailFadeSettings& settings)` | 业务／适配 | [ProjectModel.h:1455](../juce/src/ProjectModel.h#L1455) |
| `void setNotesAmplitudeEnvelopeBase(const std::vector<juce::String>& noteIds, float basePercent)` | 业务／适配 | [ProjectModel.h:1457](../juce/src/ProjectModel.h#L1457) |
| `void setNoteAttack(const juce::String& noteId, double consonantSeconds, float attackSpeed)` | 业务／适配 | [ProjectModel.h:1459](../juce/src/ProjectModel.h#L1459) |
| `void setNoteAttackSpeed(const juce::String& noteId, float attackSpeed)` | 业务／适配 | [ProjectModel.h:1460](../juce/src/ProjectModel.h#L1460) |
| `void setNoteLabel(const juce::String& noteId, const juce::String& label)` | 业务／适配 | [ProjectModel.h:1461](../juce/src/ProjectModel.h#L1461) |
| `int convertTrackLyricsToPinyin(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1465](../juce/src/ProjectModel.h#L1465) |
| `void setNoteLabels(const std::vector<std::pair<juce::String, juce::String>>& labels)` | 业务／适配 | [ProjectModel.h:1469](../juce/src/ProjectModel.h#L1469) |
| `void setNoteUtauFlags(const juce::String& noteId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1473](../juce/src/ProjectModel.h#L1473) |
| `void setNotesUtauFlags(const std::vector<juce::String>& noteIds, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1474](../juce/src/ProjectModel.h#L1474) |
| `bool setNotesUtauConsonantVelocity(const std::vector<juce::String>& noteIds, int velocity, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1477](../juce/src/ProjectModel.h#L1477) |
| `void setNoteUtauOto(const juce::String& noteId, const backend::UtauOtoOverride& oto)` | 业务／适配 | [ProjectModel.h:1504](../juce/src/ProjectModel.h#L1504) |
| `bool setNoteUtauOtoChecked(const juce::String& noteId, std::uint64_t expectedRevision, const backend::UtauOtoOverride& value, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1507](../juce/src/ProjectModel.h#L1507) |
| `void clearNotesUtauOto(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1512](../juce/src/ProjectModel.h#L1512) |
| `void setNotesUtauStp(const std::vector<juce::String>& noteIds, double seconds)` | 业务／适配 | [ProjectModel.h:1514](../juce/src/ProjectModel.h#L1514) |
| `void setNoteUtauTimingOverrides(const juce::String& noteId, bool enabled, double preutteranceSeconds, double overlapSeconds)` | 业务／适配 | [ProjectModel.h:1515](../juce/src/ProjectModel.h#L1515) |
| `void setNoteRobustPitchCurve(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:1518](../juce/src/ProjectModel.h#L1518) |
| `bool rememberDiffSingerParameters(const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1519](../juce/src/ProjectModel.h#L1519) |
| `bool applyDiffSingerParameters(std::uint64_t expectedRevision, const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1520](../juce/src/ProjectModel.h#L1520) |
| `bool setDiffSingerParameterCurve(const juce::String& id, const juce::String& key, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1522](../juce/src/ProjectModel.h#L1522) |
| `bool setDiffSingerPitchOffset(const juce::String& noteId, std::vector<PitchCurveEditPoint> points)` | 业务／适配 | [ProjectModel.h:1524](../juce/src/ProjectModel.h#L1524) |
| `bool setNotePitchCurve(const juce::String& noteId, std::vector<PitchCurveEditPoint> points, bool storeControlPoints = false, bool authorPitchSupport = false)` | 业务／适配 | [ProjectModel.h:1526](../juce/src/ProjectModel.h#L1526) |
| `bool applyDiffSingerTiming(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, juce::String>>& timings)` | 业务／适配 | [ProjectModel.h:1529](../juce/src/ProjectModel.h#L1529) |
| `bool applyDiffSingerPronunciation(std::uint64_t expectedRevision, const juce::String& trackId, const std::vector<std::pair<juce::String, juce::String>>& readings, const juce::String& dictionary)` | 业务／适配 | [ProjectModel.h:1531](../juce/src/ProjectModel.h#L1531) |
| `bool restoreDiffSingerPitchPoint(std::uint64_t expectedRevision, const juce::String& noteId, const std::vector<PitchCurveEditPoint>& displayedPoints, int index)` | 业务／适配 | [ProjectModel.h:1533](../juce/src/ProjectModel.h#L1533) |
| `bool applyDiffSingerPitch(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, std::vector<PitchCurveEditPoint>>>& curves, bool preserveOutsideNoteHandles = false)` | 业务／适配 | [ProjectModel.h:1535](../juce/src/ProjectModel.h#L1535) |
| `void setDiffSingerOptions(const juce::String& trackId, const juce::String& language, const juce::String& speaker)` | 业务／适配 | [ProjectModel.h:1538](../juce/src/ProjectModel.h#L1538) |
| `bool setNoteAmplitudeEnvelope(const juce::String& noteId, std::vector<AmplitudeEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1540](../juce/src/ProjectModel.h#L1540) |
| `int crossfadeNotes(std::vector<CrossfadeSpan> spans, std::uint64_t expectedRevision, bool curved = false)` | 业务／适配 | [ProjectModel.h:1552](../juce/src/ProjectModel.h#L1552) |
| `bool rememberCvvcPhonemes(const std::vector<std::pair<juce::String,juce::String>>& caches, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1553](../juce/src/ProjectModel.h#L1553) |
| `bool setNotesAmplitudeEnvelopes( std::vector<std::pair<juce::String, std::vector<AmplitudeEnvelopePoint>>> envelopes)` | 业务／适配 | [ProjectModel.h:1555](../juce/src/ProjectModel.h#L1555) |
| `static PlannedNote plannedNoteFor(double startSeconds, double requestedSeconds, double clipSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:1581](../juce/src/ProjectModel.h#L1581) |
| `juce::String addClip(const juce::String& trackId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1589](../juce/src/ProjectModel.h#L1589) |
| `bool canAddEmptyTuningClip(const juce::String& trackId, double startSeconds) const` | 业务／适配 | [ProjectModel.h:1591](../juce/src/ProjectModel.h#L1591) |
| `juce::String addEmptyTuningClip(const juce::String& trackId, double startSeconds, double durationSeconds = 10.0)` | 业务／适配 | [ProjectModel.h:1593](../juce/src/ProjectModel.h#L1593) |
| `static std::vector<std::size_t> regionsToImport( const std::vector<RegionSpan>& regions)` | 业务／适配 | [ProjectModel.h:1610](../juce/src/ProjectModel.h#L1610) |
| `void flattenNotePitch(const std::vector<juce::String>& noteIds, bool snapNativeToSemitone = false)` | 业务／适配 | [ProjectModel.h:1626](../juce/src/ProjectModel.h#L1626) |
| `bool restoreNativeSourcePitch(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1627](../juce/src/ProjectModel.h#L1627) |
| `static double firstFreeStartFrom(double startSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:1628](../juce/src/ProjectModel.h#L1628) |
| `juce::String addNote(const juce::String& preferredClipId, double absoluteStart, double duration, float midiNote)` | 业务／适配 | [ProjectModel.h:1631](../juce/src/ProjectModel.h#L1631) |
| `juce::String addNoteFrom(const juce::String& preferredClipId, double absoluteFromSeconds, double maximumDuration, float midiNote)` | 业务／适配 | [ProjectModel.h:1639](../juce/src/ProjectModel.h#L1639) |
| `void removeNote(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1642](../juce/src/ProjectModel.h#L1642) |
| `void removeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1643](../juce/src/ProjectModel.h#L1643) |
| `void removeNotesRippling(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1647](../juce/src/ProjectModel.h#L1647) |
| `void insertGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:1651](../juce/src/ProjectModel.h#L1651) |
| `void closeGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:1654](../juce/src/ProjectModel.h#L1654) |
| `void toggleNoteConnection(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1655](../juce/src/ProjectModel.h#L1655) |
| `MaterialUpdateReport applySourceSettingsWithReport( const juce::File& source, const std::vector<SampleRegionSetting>& rows, bool apply = true, const juce::String& audioVariantScope = {})` | 业务／适配 | [ProjectModel.h:1676](../juce/src/ProjectModel.h#L1676) |
| `void applySourceSettings(const juce::File& source, const std::vector<SampleRegionSetting>& rows)` | 业务／适配 | [ProjectModel.h:1679](../juce/src/ProjectModel.h#L1679) |
| `void setNoteMaterialLocalOverride(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:1681](../juce/src/ProjectModel.h#L1681) |
| `bool getNoteMaterialLocalBinding(const juce::String& noteId, NoteMaterialLocalBinding&, SampleRegionSetting& row, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1693](../juce/src/ProjectModel.h#L1693) |
| `bool applyNoteMaterialLocalRow(const NoteMaterialLocalBinding&, const SampleRegionSetting&, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1695](../juce/src/ProjectModel.h#L1695) |
| `bool restoreNoteMaterialLocalRow(const NoteMaterialLocalBinding&, SampleRegionSetting& restored, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1697](../juce/src/ProjectModel.h#L1697) |
| `static bool makeClassicNoteMaterialOto(const SampleRegionSetting&, backend::UtauOtoOverride&, juce::String& error)` | 业务／适配 | [ProjectModel.h:1700](../juce/src/ProjectModel.h#L1700) |
| `MaterialSourceReplacementReport applyAutomaticMaterialSources( const std::vector<MaterialSourceChoice>& choices, const std::vector<MaterialBridgeChoice>& bridges, std::uint64_t expectedRevision, juce::String& error, bool apply = true, const std::vector<juce::String>& missingNoteIds = {}, bool replaceSelectedConnections = false, const juce::String& referenceTargetTrackId = {}, bool coverEveryScoredNote = false, bool preserveExistingSources = false)` | 业务／适配 | [ProjectModel.h:1769](../juce/src/ProjectModel.h#L1769) |
| `MaterialSourceReplacementReport replaceNotesMaterialSources( const std::vector<MaterialSourceChoice>& choices, std::uint64_t expectedRevision, juce::String& error, bool apply = true)` | 业务／适配 | [ProjectModel.h:1783](../juce/src/ProjectModel.h#L1783) |
| `MaterialSourceReplacementReport replaceNoteMaterialSource( const juce::String& noteId, const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const juce::String& audioId, const juce::String& regionId, const juce::String& chosenAlias, juce::String& error, bool apply = true, bool preserveLabel = false, bool followNewSourcePitch = false)` | 业务／适配 | [ProjectModel.h:1793](../juce/src/ProjectModel.h#L1793) |
| `std::vector<MaterialSourceBindingTicket> pendingMaterialSourceAnalyses() const` | 业务／适配 | [ProjectModel.h:1799](../juce/src/ProjectModel.h#L1799) |
| `bool completeMaterialSourceAnalysis(const MaterialSourceBindingTicket& ticket, const std::vector<NoteData>& fullFileSourceNotes, juce::String& error, std::uint64_t expectedDocument = 0)` | 业务／适配 | [ProjectModel.h:1804](../juce/src/ProjectModel.h#L1804) |
| `bool save(const juce::File& file, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1808](../juce/src/ProjectModel.h#L1808) |
| `bool load(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1809](../juce/src/ProjectModel.h#L1809) |
| `juce::MemoryBlock serializeState(const juce::File& origin = {}, bool includeDerived = true) const` | 业务／适配 | [ProjectModel.h:1812](../juce/src/ProjectModel.h#L1812) |
| `bool loadSerializedState(const juce::MemoryBlock&, const juce::File& origin, juce::String& error)` | 业务／适配 | [ProjectModel.h:1813](../juce/src/ProjectModel.h#L1813) |
| `static bool saveRecoverySnapshot(ProjectData data, const juce::File& recoveryFile, const juce::File& originalFile, juce::String& error)` | 业务／适配 | [ProjectModel.h:1814](../juce/src/ProjectModel.h#L1814) |

## AudioEngine（84 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit AudioEngine(bool initialiseOutputDevice = true)` | 生命周期 | [AudioEngine.h:63](../juce/src/AudioEngine.h#L63) |
| `~AudioEngine() override` | 生命周期 | [AudioEngine.h:64](../juce/src/AudioEngine.h#L64) |
| `void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override` | 业务／适配 | [AudioEngine.h:66](../juce/src/AudioEngine.h#L66) |
| `void releaseResources() override` | 业务／适配 | [AudioEngine.h:67](../juce/src/AudioEngine.h#L67) |
| `void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override` | 业务／适配 | [AudioEngine.h:68](../juce/src/AudioEngine.h#L68) |
| `void syncProject(const ProjectData& project, bool diffSingerExport = false, WavExportComponent component = WavExportComponent::full)` | 业务／适配 | [AudioEngine.h:72](../juce/src/AudioEngine.h#L72) |
| `void syncProjectAsync(ProjectData project, bool diffSingerExport = false, WavExportComponent component = WavExportComponent::full)` | 业务／适配 | [AudioEngine.h:74](../juce/src/AudioEngine.h#L74) |
| `bool preparationPending() const` | 业务／适配 | [AudioEngine.h:76](../juce/src/AudioEngine.h#L76) |
| `std::uint64_t completedPreparationGeneration() const` | 业务／适配 | [AudioEngine.h:78](../juce/src/AudioEngine.h#L78) |
| `unsigned diagnosticReusedPreparationTracks() const` | 诊断 | [AudioEngine.h:80](../juce/src/AudioEngine.h#L80) |
| `unsigned diagnosticBuiltPreparationTracks() const` | 诊断 | [AudioEngine.h:81](../juce/src/AudioEngine.h#L81) |
| `static juce::String componentExportIssue(const ProjectData& project, const juce::File& engine, const juce::String& trackId = {}, const std::vector<juce::String>& noteIds = {}, juce::Range<double> range = {}, const juce::String& auditionTrack = {}, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:82](../juce/src/AudioEngine.h#L82) |
| `void setPlayUntil(double seconds)` | 业务／适配 | [AudioEngine.h:89](../juce/src/AudioEngine.h#L89) |
| `void setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds)` | 业务／适配 | [AudioEngine.h:90](../juce/src/AudioEngine.h#L90) |
| `void setAuditionTrack(const juce::String& trackId)` | 业务／适配 | [AudioEngine.h:94](../juce/src/AudioEngine.h#L94) |
| `static bool trackIsAudible(bool muted, bool solo, bool anySolo, bool referenceOnly, bool beingWorkedOn)` | 业务／适配 | [AudioEngine.h:97](../juce/src/AudioEngine.h#L97) |
| `int selectEveryUtauNote(const ProjectData& project)` | 业务／适配 | [AudioEngine.h:103](../juce/src/AudioEngine.h#L103) |
| `bool selectAllRenderedUtauNotes()` | 业务／适配 | [AudioEngine.h:104](../juce/src/AudioEngine.h#L104) |
| `void setHifiganModelDirectory(const juce::File& directory)` | 业务／适配 | [AudioEngine.h:105](../juce/src/AudioEngine.h#L105) |
| `void setUtauResamplerFile(const juce::File& executable)` | 业务／适配 | [AudioEngine.h:110](../juce/src/AudioEngine.h#L110) |
| `void setUtauOutputDefaults(UtauOutputEngine engine, const juce::File& wavtool)` | 业务／适配 | [AudioEngine.h:111](../juce/src/AudioEngine.h#L111) |
| `UtauOutputEngine currentUtauOutputEngine() const` | 业务／适配 | [AudioEngine.h:112](../juce/src/AudioEngine.h#L112) |
| `juce::File currentUtauWavtoolFile() const` | 业务／适配 | [AudioEngine.h:113](../juce/src/AudioEngine.h#L113) |
| `juce::String outputEngineDisplayName(const TrackData& track) const` | 业务／适配 | [AudioEngine.h:114](../juce/src/AudioEngine.h#L114) |
| `static juce::File bundledUtauResampler( const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:119](../juce/src/AudioEngine.h#L119) |
| `static juce::File resolveUtauResampler( const juce::String& configured, const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:122](../juce/src/AudioEngine.h#L122) |
| `juce::File diagnosticUtauResamplerFile() const` | 诊断 | [AudioEngine.h:129](../juce/src/AudioEngine.h#L129) |
| `juce::File currentUtauResamplerFile() const` | 业务／适配 | [AudioEngine.h:133](../juce/src/AudioEngine.h#L133) |
| `void setInferenceConfiguration(backend::InferenceBackend inference, int deviceIndex)` | 业务／适配 | [AudioEngine.h:137](../juce/src/AudioEngine.h#L137) |
| `std::optional<double> probeDuration(const juce::File& file)` | 业务／适配 | [AudioEngine.h:138](../juce/src/AudioEngine.h#L138) |
| `bool setAuditionFile(const juce::File& file)` | 业务／适配 | [AudioEngine.h:139](../juce/src/AudioEngine.h#L139) |
| `void clearAuditionFile()` | 业务／适配 | [AudioEngine.h:140](../juce/src/AudioEngine.h#L140) |
| `void play()` | 业务／适配 | [AudioEngine.h:142](../juce/src/AudioEngine.h#L142) |
| `void stop()` | 业务／适配 | [AudioEngine.h:143](../juce/src/AudioEngine.h#L143) |
| `void setPosition(double seconds)` | 业务／适配 | [AudioEngine.h:144](../juce/src/AudioEngine.h#L144) |
| `double position() const` | 业务／适配 | [AudioEngine.h:145](../juce/src/AudioEngine.h#L145) |
| `double nativeScorePrerollStart() const` | 业务／适配 | [AudioEngine.h:148](../juce/src/AudioEngine.h#L148) |
| `float trackPeak(const juce::String& trackId) const` | 业务／适配 | [AudioEngine.h:149](../juce/src/AudioEngine.h#L149) |
| `std::optional<double> renderProgress() const` | 业务／适配 | [AudioEngine.h:150](../juce/src/AudioEngine.h#L150) |
| `bool playbackNeedsRender(double lookAheadSeconds = 0.75) const` | 业务／适配 | [AudioEngine.h:153](../juce/src/AudioEngine.h#L153) |
| `bool hasPlayableRenderedAudio() const` | 业务／适配 | [AudioEngine.h:154](../juce/src/AudioEngine.h#L154) |
| `bool hasCurrentRenderedAudio() const` | 业务／适配 | [AudioEngine.h:155](../juce/src/AudioEngine.h#L155) |
| `bool rewindToFirstPlayableRenderedAudio(double leadInSeconds = 0.03)` | 业务／适配 | [AudioEngine.h:156](../juce/src/AudioEngine.h#L156) |
| `juce::String activeRenderBackends() const` | 业务／适配 | [AudioEngine.h:157](../juce/src/AudioEngine.h#L157) |
| `juce::String activeRenderWarnings() const` | 业务／适配 | [AudioEngine.h:158](../juce/src/AudioEngine.h#L158) |
| `static juce::StringArray renderCapabilityWarnings( const ProjectData& project, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:164](../juce/src/AudioEngine.h#L164) |
| `static bool clipsJoinAt(const ClipData& clip, const ClipData& neighbour, bool asNext)` | 业务／适配 | [AudioEngine.h:176](../juce/src/AudioEngine.h#L176) |
| `static std::vector<std::vector<const ClipData*>> glideChains( const std::vector<const ClipData*>& orderedClips)` | 业务／适配 | [AudioEngine.h:184](../juce/src/AudioEngine.h#L184) |
| `static backend::Mld5FileRenderRequest mergedRequestFor( const std::vector<const ClipData*>& group, const TrackData& track, const juce::File& hifiganModelDirectory, const backend::OrtExecutionConfig& inference, std::optional<bool> legacyUvCarrier = {}, bool skipSharedPitch = false, const SharedPitchLines* sharedLines = nullptr)` | 业务／适配 | [AudioEngine.h:190](../juce/src/AudioEngine.h#L190) |
| `void setDiagnosticNsfRendering(bool incrementalRender, bool legacyUvCarrier = false, bool skipSharedPitch = false)` | 业务／适配 | [AudioEngine.h:200](../juce/src/AudioEngine.h#L200) |
| `void setDiagnosticUtauTimelinePitch(bool enabled)` | 业务／适配 | [AudioEngine.h:210](../juce/src/AudioEngine.h#L210) |
| `void setDiagnosticUtauOwnPitch(bool enabled)` | 业务／适配 | [AudioEngine.h:211](../juce/src/AudioEngine.h#L211) |
| `void setDiagnosticUtauNominalBridge(bool enabled)` | 业务／适配 | [AudioEngine.h:212](../juce/src/AudioEngine.h#L212) |
| `int diagnosticMergedPhraseCount() const` | 诊断 | [AudioEngine.h:215](../juce/src/AudioEngine.h#L215) |
| `juce::var diagnosticMld5SourceSessions() const` | 诊断 | [AudioEngine.h:216](../juce/src/AudioEngine.h#L216) |
| `std::optional<std::uint64_t> diagnosticLoadedNativeWaveformHash(const juce::String& clipId) const` | 诊断 | [AudioEngine.h:217](../juce/src/AudioEngine.h#L217) |
| `std::uint64_t diagnosticScheduledNsfUtauRenders() const` | 诊断 | [AudioEngine.h:218](../juce/src/AudioEngine.h#L218) |
| `double diagnosticRenderPriorityPosition() const` | 诊断 | [AudioEngine.h:219](../juce/src/AudioEngine.h#L219) |
| `static std::vector<ProjectedNotePitch> projectTrackNotePitch( const TrackData&, const std::vector<NativeConnection>&)` | 业务／适配 | [AudioEngine.h:235](../juce/src/AudioEngine.h#L235) |
| `static std::vector<float> diagnosticNativeTargetMidi( const ProjectData& project, int trackIndex, int clipIndex)` | 诊断 | [AudioEngine.h:241](../juce/src/AudioEngine.h#L241) |
| `static std::vector<std::pair<double,float>> diagnosticPreparedNativeTargetMidi( const ProjectData& project, const juce::String& noteId)` | 诊断 | [AudioEngine.h:248](../juce/src/AudioEngine.h#L248) |
| `static backend::Mld5FileRenderRequest diagnosticNativeRequest(const ClipData& clip,const TrackData& track)` | 诊断 | [AudioEngine.h:250](../juce/src/AudioEngine.h#L250) |
| `std::shared_ptr<const std::vector<UtauNoteWaveform>> utauNoteWaveforms() const` | 业务／适配 | [AudioEngine.h:256](../juce/src/AudioEngine.h#L256) |
| `void refreshUtauWaveforms()` | 业务／适配 | [AudioEngine.h:262](../juce/src/AudioEngine.h#L262) |
| `void refreshNativeWaveforms()` | 业务／适配 | [AudioEngine.h:263](../juce/src/AudioEngine.h#L263) |
| `std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeClipWaveforms() const` | 业务／适配 | [AudioEngine.h:264](../juce/src/AudioEngine.h#L264) |
| `static std::uint64_t nativeClipWaveformHash(const ClipData&, const TrackData&, const std::vector<NativeVirtualGroup>* virtualGroups = nullptr)` | 业务／适配 | [AudioEngine.h:268](../juce/src/AudioEngine.h#L268) |
| `static juce::var diagnosticNativePreparation(const TrackData&, const std::vector<NativeVirtualGroup>&)` | 诊断 | [AudioEngine.h:272](../juce/src/AudioEngine.h#L272) |
| `static std::uint64_t utauNoteRenderHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:279](../juce/src/AudioEngine.h#L279) |
| `static std::uint64_t utauNoteAudioHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:282](../juce/src/AudioEngine.h#L282) |
| `static std::uint64_t utauNotePhonemeHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:283](../juce/src/AudioEngine.h#L283) |
| `static std::uint64_t utauPhonemeMixContextHash(const TrackData& track)` | 业务／适配 | [AudioEngine.h:284](../juce/src/AudioEngine.h#L284) |
| `static std::vector<backend::UtauNoteRenderSpec> diagnosticUtauRequestNotes( const ProjectData& project, const juce::String& clipId, const std::vector<juce::String>& selection = {})` | 诊断 | [AudioEngine.h:288](../juce/src/AudioEngine.h#L288) |
| `static std::vector<backend::UtauNoteRenderSpec> utauRequestNotesForClip( const ProjectData& project, const juce::String& clipId)` | 业务／适配 | [AudioEngine.h:292](../juce/src/AudioEngine.h#L292) |
| `static backend::RequestedVoicebankFamily diagnosticUtauRequestedFamily( const ProjectData& project, const juce::String& clipId)` | 诊断 | [AudioEngine.h:294](../juce/src/AudioEngine.h#L294) |
| `static std::string diagnosticUtauRenderKey( const ProjectData& project, const juce::String& clipId, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 诊断 | [AudioEngine.h:296](../juce/src/AudioEngine.h#L296) |
| `bool exportWav(const juce::File& file, juce::String& error, const juce::String& trackId = {}, double fromSeconds = 0.0, double toSeconds = 0.0, WavExportOptions options = {})` | 业务／适配 | [AudioEngine.h:301](../juce/src/AudioEngine.h#L301) |
| `std::optional<float> diagnosticNativeSourceEdgeGain(const juce::String& clipId,double localSeconds) const` | 诊断 | [AudioEngine.h:305](../juce/src/AudioEngine.h#L305) |
| `double playbackSampleRate() const` | 业务／适配 | [AudioEngine.h:306](../juce/src/AudioEngine.h#L306) |
| `bool isPlaying() const` | 业务／适配 | [AudioEngine.h:307](../juce/src/AudioEngine.h#L307) |
| `juce::AudioDeviceManager& devices()` | 业务／适配 | [AudioEngine.h:308](../juce/src/AudioEngine.h#L308) |
| `bool ensureOutputDevice(juce::String& error)` | 业务／适配 | [AudioEngine.h:309](../juce/src/AudioEngine.h#L309) |
| `void restoreDeviceState(juce::PropertiesFile& properties)` | 业务／适配 | [AudioEngine.h:310](../juce/src/AudioEngine.h#L310) |
| `void saveDeviceState(juce::PropertiesFile& properties) const` | 业务／适配 | [AudioEngine.h:311](../juce/src/AudioEngine.h#L311) |

## SampleSettings（36 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File sidecarFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:95](../juce/src/SampleSettings.h#L95) |
| `static juce::File annotationFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:97](../juce/src/SampleSettings.h#L97) |
| `static void setMaterialRoots(const juce::StringArray& roots)` | 业务／适配 | [SampleSettings.h:98](../juce/src/SampleSettings.h#L98) |
| `static juce::StringArray materialRoots()` | 业务／适配 | [SampleSettings.h:99](../juce/src/SampleSettings.h#L99) |
| `static bool hasNativeAnnotation(const juce::File& audio, juce::String* error = nullptr)` | 业务／适配 | [SampleSettings.h:100](../juce/src/SampleSettings.h#L100) |
| `static bool copyAnnotations(const juce::File& source, const juce::File& destination, juce::String& error)` | 业务／适配 | [SampleSettings.h:102](../juce/src/SampleSettings.h#L102) |
| `static std::vector<NativeSegment> nativeSegmentsFor( const SampleRegionSetting& row)` | 业务／适配 | [SampleSettings.h:107](../juce/src/SampleSettings.h#L107) |
| `static std::vector<SampleRegionSetting> loadOrDerive(const juce::File& audio, const ProjectData& project, juce::String* error = nullptr, bool explicitLegacyMigration = false, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:111](../juce/src/SampleSettings.h#L111) |
| `static bool save(const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:116](../juce/src/SampleSettings.h#L116) |
| `static bool convertMelodyneProject(ProjectData& project, juce::StringArray& warnings, bool autoRegisterTransitions = true,bool publishAnnotations = true)` | 业务／适配 | [SampleSettings.h:121](../juce/src/SampleSettings.h#L121) |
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
| `static AnalysisConfig configFromProperties(const juce::PropertiesFile* properties)` | 业务／适配 | [backend/AnalysisService.h:52](../juce/src/backend/AnalysisService.h#L52) |
| `static AnalysisConfig configFromEnvironment()` | 业务／适配 | [backend/AnalysisService.h:53](../juce/src/backend/AnalysisService.h#L53) |
| `static AnalysisStatus status(const AnalysisConfig& config)` | 业务／适配 | [backend/AnalysisService.h:54](../juce/src/backend/AnalysisService.h#L54) |
| `static AnalysisResult analyse(const juce::File& file, const AnalysisConfig& config, juce::String& error, Progress progress = {})` | 业务／适配 | [backend/AnalysisService.h:55](../juce/src/backend/AnalysisService.h#L55) |
| `static std::size_t applySourcePitch(ClipData& clip, const std::vector<NoteData>& sourceNotes)` | 业务／适配 | [backend/AnalysisService.h:59](../juce/src/backend/AnalysisService.h#L59) |
| `static bool reanalyseProjectSourcePitch(ProjectData& project, const AnalysisConfig& config, juce::String& error, Progress progress = {}, AnalysisStatus* usedStatus = nullptr)` | 业务／适配 | [backend/AnalysisService.h:61](../juce/src/backend/AnalysisService.h#L61) |
| `static juce::String backendText(const AnalysisStatus& status)` | 业务／适配 | [backend/AnalysisService.h:66](../juce/src/backend/AnalysisService.h#L66) |

## RenderService（12 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `RenderService()` | 生命周期 | [backend/RenderService.h:102](../juce/src/backend/RenderService.h#L102) |
| `~RenderService()` | 生命周期 | [backend/RenderService.h:103](../juce/src/backend/RenderService.h#L103) |
| `void renderMld5(Mld5RenderRequest request, Completion completion)` | 业务／适配 | [backend/RenderService.h:104](../juce/src/backend/RenderService.h#L104) |
| `void renderMld5File(Mld5FileRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:105](../juce/src/backend/RenderService.h#L105) |
| `void renderUtau(UtauRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:107](../juce/src/backend/RenderService.h#L107) |
| `void renderNsfUtau(UtauRenderRequest request, juce::File modelDirectory, OrtExecutionConfig execution, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:113](../juce/src/backend/RenderService.h#L113) |
| `void cancelAll()` | 业务／适配 | [backend/RenderService.h:116](../juce/src/backend/RenderService.h#L116) |
| `bool hasActiveJobs()` | 业务／适配 | [backend/RenderService.h:117](../juce/src/backend/RenderService.h#L117) |
| `void setPlaybackPosition(double seconds) noexcept` | 业务／适配 | [backend/RenderService.h:118](../juce/src/backend/RenderService.h#L118) |
| `void beginUpdate()` | 业务／适配 | [backend/RenderService.h:119](../juce/src/backend/RenderService.h#L119) |
| `void endUpdate(const std::unordered_set<std::string>& keys)` | 业务／适配 | [backend/RenderService.h:120](../juce/src/backend/RenderService.h#L120) |
| `double playbackPriorityPosition() const` | 业务／适配 | [backend/RenderService.h:121](../juce/src/backend/RenderService.h#L121) |

## UtauRenderer（27 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static std::optional<UtauSampleTiming> mappedAliasTiming( const juce::File& directory, const juce::String& alias, float midiNote)` | 业务／适配 | [backend/UtauRenderer.h:250](../juce/src/backend/UtauRenderer.h#L250) |
| `static bool supportsComponentExport(const juce::File& engine, const juce::String& effectiveFlags)` | 业务／适配 | [backend/UtauRenderer.h:254](../juce/src/backend/UtauRenderer.h#L254) |
| `static juce::String diagnosticPitchbend( const UtauNoteRenderSpec& note, double bpm, double preutterance, double outputSeconds)` | 诊断 | [backend/UtauRenderer.h:256](../juce/src/backend/UtauRenderer.h#L256) |
| `static std::vector<UtauAmplitudePoint> fitAmplitudeEnvelope( const std::vector<UtauAmplitudePoint>& drawn, double preutteranceSeconds, double soundingEndSeconds)` | 业务／适配 | [backend/UtauRenderer.h:260](../juce/src/backend/UtauRenderer.h#L260) |
| `static void invalidateVoicebankCache()` | 业务／适配 | [backend/UtauRenderer.h:263](../juce/src/backend/UtauRenderer.h#L263) |
| `static void prewarmHfDaemon(const juce::File& resamplerExecutable)` | 业务／适配 | [backend/UtauRenderer.h:269](../juce/src/backend/UtauRenderer.h#L269) |
| `static bool startHfDaemonIfNeeded(const juce::File& resamplerExecutable, int port = 51765)` | 业务／适配 | [backend/UtauRenderer.h:272](../juce/src/backend/UtauRenderer.h#L272) |
| `static void shutdownHfDaemon()` | 业务／适配 | [backend/UtauRenderer.h:277](../juce/src/backend/UtauRenderer.h#L277) |
| `static juce::String hfDaemonInterpreter(const juce::File& engineDirectory)` | 业务／适配 | [backend/UtauRenderer.h:282](../juce/src/backend/UtauRenderer.h#L282) |
| `static bool voicebankIndexReady(const juce::File& voicebankDirectory, bool fourRegion, bool consonantClasses, std::function<void()> whenReady)` | 业务／适配 | [backend/UtauRenderer.h:288](../juce/src/backend/UtauRenderer.h#L288) |
| `static int diagnosticIndexBuilds()` | 诊断 | [backend/UtauRenderer.h:296](../juce/src/backend/UtauRenderer.h#L296) |
| `static int diagnosticMessageThreadWaits()` | 诊断 | [backend/UtauRenderer.h:299](../juce/src/backend/UtauRenderer.h#L299) |
| `static void diagnosticRecheckVoicebankFiles()` | 诊断 | [backend/UtauRenderer.h:300](../juce/src/backend/UtauRenderer.h#L300) |
| `static void recheckVoicebankFiles(const juce::File& root)` | 业务／适配 | [backend/UtauRenderer.h:302](../juce/src/backend/UtauRenderer.h#L302) |
| `static juce::String diagnosticResolve(const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, bool fourRegion, bool consonantClasses, bool byScan)` | 诊断 | [backend/UtauRenderer.h:303](../juce/src/backend/UtauRenderer.h#L303) |
| `static double crossfadeEnd(double soundStart, double overlap, double nextNoteEnd)` | 业务／适配 | [backend/UtauRenderer.h:315](../juce/src/backend/UtauRenderer.h#L315) |
| `static bool crossfadesInto(double soundStart, double noteEnd)` | 业务／适配 | [backend/UtauRenderer.h:324](../juce/src/backend/UtauRenderer.h#L324) |
| `static bool sendsFlagCurves(bool noteFlagCurve)` | 业务／适配 | [backend/UtauRenderer.h:335](../juce/src/backend/UtauRenderer.h#L335) |
| `static bool readsOnlyFirstTwoRegions(bool fourRegion, bool consonantClasses, double durationSeconds)` | 业务／适配 | [backend/UtauRenderer.h:336](../juce/src/backend/UtauRenderer.h#L336) |
| `static std::array<double, 4> firstTwoRegions( const std::array<double, 4>& regionSeconds)` | 业务／适配 | [backend/UtauRenderer.h:339](../juce/src/backend/UtauRenderer.h#L339) |
| `static std::optional<UtauSampleTiming> sampleTiming( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity = 100, bool fourRegion = false, bool consonantClasses = false)` | 业务／适配 | [backend/UtauRenderer.h:341](../juce/src/backend/UtauRenderer.h#L341) |
| `static std::optional<UtauSampleTiming> sampleTiming( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity, bool fourRegion, bool consonantClasses, const UtauOtoOverride* noteOto)` | 业务／适配 | [backend/UtauRenderer.h:348](../juce/src/backend/UtauRenderer.h#L348) |
| `static ResolvedSample resolveVoiceSample( const juce::File& voicebankDirectory, const juce::String& alias, float midiNote, int consonantVelocity = 100, bool fourRegion = false, bool consonantClasses = false, double stpSeconds = 0.0, bool preutteranceOverrideEnabled = false, double preutteranceSeconds = 0.0, bool overlapOverrideEnabled = false, double overlapSeconds = 0.0, const UtauOtoOverride* noteOto = nullptr, bool aliasIsResolved = false)` | 业务／适配 | [backend/UtauRenderer.h:380](../juce/src/backend/UtauRenderer.h#L380) |
| `static UtauRenderResult render(const UtauRenderRequest& request)` | 业务／适配 | [backend/UtauRenderer.h:387](../juce/src/backend/UtauRenderer.h#L387) |
| `static std::optional<UtauTailFadeSpan> tailFadeSpan( const UtauSampleTiming& timing,double soundStart,double soundEnd, double nominalDuration,int velocity,bool fourRegion,bool mou, const std::array<double,3>* manual=nullptr)` | 业务／适配 | [backend/UtauRenderer.h:389](../juce/src/backend/UtauRenderer.h#L389) |
| `static std::optional<UtauTailFadeSpan> headEnvelopeSpan( const UtauSampleTiming& timing,double soundStart,double soundEnd, double nominalDuration,int velocity,bool fourRegion,bool mou, const std::array<double,3>* manual=nullptr)` | 业务／适配 | [backend/UtauRenderer.h:393](../juce/src/backend/UtauRenderer.h#L393) |
| `static UtauRegionSplit regionSplit( const std::array<double, 4>& sourceSeconds, double outputSeconds, int consonantVelocity, double leadInSeconds, const std::array<double, 3>* manualFractions, const juce::String* classes = nullptr)` | 业务／适配 | [backend/UtauRenderer.h:404](../juce/src/backend/UtauRenderer.h#L404) |

## NsfHifiganRenderer（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static void shutdown()` | 业务／适配 | [backend/NsfHifiganRenderer.h:102](../juce/src/backend/NsfHifiganRenderer.h#L102) |
| `static bool modelAvailable(const juce::File& configuredModelDirectory)` | 业务／适配 | [backend/NsfHifiganRenderer.h:103](../juce/src/backend/NsfHifiganRenderer.h#L103) |
| `static double sourceAnalysisContextSeconds(const juce::File& configuredModelDirectory)` | 业务／适配 | [backend/NsfHifiganRenderer.h:106](../juce/src/backend/NsfHifiganRenderer.h#L106) |
| `static NsfHifiganRenderResult render( const juce::AudioBuffer<float>& source, double sampleRate, int targetSamples, double framePeriodMs, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, const std::vector<NsfHifiganTimeMapPoint>& timeMap, const juce::File& configuredModelDirectory, const OrtExecutionConfig& execution, NsfHifiganStretchOrder stretchOrder, bool normalizeVolume = false, const NsfHifiganEdgeGuard& edgeGuard = NsfHifiganEdgeGuard{}, const std::function<bool()>& cancelled = {}, bool protectNativeNoise = false, bool smoothPitchTransitions = true, bool incrementalNativeRender = false, const std::vector<float>& sourceMidi = {}, const NsfHifiganSourceAssembly* sourceAssembly = nullptr, bool enableHnsep = false)` | 业务／适配 | [backend/NsfHifiganRenderer.h:107](../juce/src/backend/NsfHifiganRenderer.h#L107) |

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

## McpServer（12 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit McpServer(const juce::StringArray& extraRoots = {})` | 生命周期 | [backend/McpServer.h:18](../juce/src/backend/McpServer.h#L18) |
| `McpServer(ProjectModel& model, AudioEngine* engine, const juce::StringArray& extraRoots = {})` | 生命周期 | [backend/McpServer.h:20](../juce/src/backend/McpServer.h#L20) |
| `juce::var processRequest(const juce::var& request, bool& shouldRespond)` | 业务／适配 | [backend/McpServer.h:22](../juce/src/backend/McpServer.h#L22) |
| `juce::var executeTool(const juce::String& name, const juce::var& args)` | 业务／适配 | [backend/McpServer.h:23](../juce/src/backend/McpServer.h#L23) |
| `juce::var snapshotJson() const` | 业务／适配 | [backend/McpServer.h:24](../juce/src/backend/McpServer.h#L24) |
| `static juce::var noteJson(const NoteData& note, bool includeCurves = true)` | 业务／适配 | [backend/McpServer.h:25](../juce/src/backend/McpServer.h#L25) |
| `void allowFile(const juce::File& file)` | 业务／适配 | [backend/McpServer.h:26](../juce/src/backend/McpServer.h#L26) |
| `static juce::var result(const juce::String& text, bool failed = false)` | 业务／适配 | [backend/McpServer.h:27](../juce/src/backend/McpServer.h#L27) |
| `int run()` | 业务／适配 | [backend/McpServer.h:28](../juce/src/backend/McpServer.h#L28) |
| `static bool pathWithinRoots(const std::vector<juce::File>& roots, const juce::File& target)` | 业务／适配 | [backend/McpServer.h:32](../juce/src/backend/McpServer.h#L32) |
| `static std::vector<juce::File> projectRoots(const ProjectData& data)` | 业务／适配 | [backend/McpServer.h:36](../juce/src/backend/McpServer.h#L36) |
| `static juce::var diagnosticTools()` | 诊断 | [backend/McpServer.h:38](../juce/src/backend/McpServer.h#L38) |

## LiveMcpBridge（5 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `LiveMcpBridge(Handler handler, std::function<juce::var()> describe)` | 生命周期 | [backend/LiveMcpBridge.h:13](../juce/src/backend/LiveMcpBridge.h#L13) |
| `~LiveMcpBridge() override` | 生命周期 | [backend/LiveMcpBridge.h:14](../juce/src/backend/LiveMcpBridge.h#L14) |
| `const juce::String& sessionId() const` | 业务／适配 | [backend/LiveMcpBridge.h:15](../juce/src/backend/LiveMcpBridge.h#L15) |
| `static int runProxy(const juce::String& session = {}, bool listOnly = false)` | 业务／适配 | [backend/LiveMcpBridge.h:16](../juce/src/backend/LiveMcpBridge.h#L16) |
| `static juce::File sessionsDirectory()` | 业务／适配 | [backend/LiveMcpBridge.h:17](../juce/src/backend/LiveMcpBridge.h#L17) |

## MCP 命令目录

Headless 命令来自 `McpServer::diagnosticTools`；Live 复用它并叠加窗口命令，并非两套完整独立业务实现。Live 写操作另有 expected_revision、会话和草稿提交约束。字段类型／必填项以链接处 schema 为准；不是所有 GUI 功能都有 MCP 命令。

| 命令 | 注册位置 | 源码描述 |
| --- | --- | --- |
| `project_new` | [backend/McpServer.cpp:462](../juce/src/backend/McpServer.cpp#L462) | Create an empty HachiShifter project / 新建工程 |
| `project_open` | [backend/McpServer.cpp:463](../juce/src/backend/McpServer.cpp#L463) | Open HJPX, legacy HSPX, MPD, MIDI, or audio from path / 打开工程或素材 |
| `project_save` | [backend/McpServer.cpp:474](../juce/src/backend/McpServer.cpp#L474) | Save current project as HJPX / 保存工程 |
| `project_snapshot` | [backend/McpServer.cpp:478](../juce/src/backend/McpServer.cpp#L478) | Read every current track, clip, note, pitch and marker / 读取全部工程内容 |
| `import_audio` | [backend/McpServer.cpp:479](../juce/src/backend/McpServer.cpp#L479) | Import an audio file at start_seconds / 导入音频 |
| `analyse_audio` | [backend/McpServer.cpp:488](../juce/src/backend/McpServer.cpp#L488) | Run configured GAME+FCPE analysis with native fallback and return actual backend / 执行 GAME+FCPE 分析并报告实际后端 |
| `analysis_status` | [backend/McpServer.cpp:494](../juce/src/backend/McpServer.cpp#L494) | Inspect GAME large/small, FCPE and inference availability / 查看 GAME、FCPE 与推理状态 |
| `import_midi` | [backend/McpServer.cpp:496](../juce/src/backend/McpServer.cpp#L496) | Import MIDI notes and tempo / 导入 MIDI |
| `export_midi` | [backend/McpServer.cpp:500](../juce/src/backend/McpServer.cpp#L500) | Write all tracks or one track as MIDI, retaining conductor tempo/meter and lyrics / 导出 MIDI |
| `export_ust` | [backend/McpServer.cpp:508](../juce/src/backend/McpServer.cpp#L508) | Export one monophonic track as UST, retaining imported opaque data / 导出单轨 UST |
| `import_ust` | [backend/McpServer.cpp:513](../juce/src/backend/McpServer.cpp#L513) | Import a UTAU project as a plain UTAU track / 导入 UST |
| `import_melodyne` | [backend/McpServer.cpp:518](../juce/src/backend/McpServer.cpp#L518) | Import Melodyne MPD edits; recursive_media, preserve_edits and source_pitch control import / 导入 Melodyne 工程并控制素材搜索、工程编辑与原始 F0 |
| `restore_merged_consonant` | [backend/McpServer.cpp:536](../juce/src/backend/McpServer.cpp#L536) | Restore archived original consonant/vowel fragments through the common Model authority |
| `set_tempo` | [backend/McpServer.cpp:540](../juce/src/backend/McpServer.cpp#L540) | Set BPM and time signature / 设置速度与拍号 |
| `add_track` | [backend/McpServer.cpp:548](../juce/src/backend/McpServer.cpp#L548) | Create a melodic, audio or accompaniment track / 新建旋律、普通或伴奏轨道 |
| `set_track` | [backend/McpServer.cpp:556](../juce/src/backend/McpServer.cpp#L556) | Set compose, mute, solo, gain, pan and render algorithms / 设置轨道及算法 |
| `set_clip` | [backend/McpServer.cpp:600](../juce/src/backend/McpServer.cpp#L600) | Set clip gain, fades and mute state / 设置采样增益、淡入淡出和静音 |
| `move_clip` | [backend/McpServer.cpp:611](../juce/src/backend/McpServer.cpp#L611) | Move a clip on the timeline / 移动采样 |
| `resize_clip` | [backend/McpServer.cpp:617](../juce/src/backend/McpServer.cpp#L617) | Stretch a whole clip while preserving its source media / 整体拉伸采样并保留原始素材 |
| `duplicate_clip` | [backend/McpServer.cpp:625](../juce/src/backend/McpServer.cpp#L625) | Deep-copy a clip and its notes to a timeline position / 深度复制采样及其音符到指定位置 |
| `transpose_note` | [backend/McpServer.cpp:633](../juce/src/backend/McpServer.cpp#L633) | Move a note and its whole contour / 整体移动音高线 |
| `edit_notes_pitch` | [backend/McpServer.cpp:639](../juce/src/backend/McpServer.cpp#L639) | Batch transpose, set, average or quantize note pitches / 批量移调、设置、平均或量化音符 |
| `duplicate_notes` | [backend/McpServer.cpp:655](../juce/src/backend/McpServer.cpp#L655) | Deep-copy selected notes into a target clip / 深度复制所选音符到目标采样 |
| `resize_note` | [backend/McpServer.cpp:665](../juce/src/backend/McpServer.cpp#L665) | Change note time bounds / 修改音符时间 |
| `set_note` | [backend/McpServer.cpp:673](../juce/src/backend/McpServer.cpp#L673) | Set pitch, Robust Pitch Curve, tension, breath, formant, gain, Attack and consonant parameters / 设置稳健音高线及全部音符参数 |
| `set_pitch_curve` | [backend/McpServer.cpp:748](../juce/src/backend/McpServer.cpp#L748) | Draw an absolute target-pitch curve without replacing source F0 / 绘制目标音高线并保留原始 F0 |
| `add_note` | [backend/McpServer.cpp:755](../juce/src/backend/McpServer.cpp#L755) | Create a note in a clip / 在采样中创建音符 |
| `remove_note` | [backend/McpServer.cpp:765](../juce/src/backend/McpServer.cpp#L765) | Delete a note / 删除音符 |
| `toggle_note_connection` | [backend/McpServer.cpp:769](../juce/src/backend/McpServer.cpp#L769) | Connect or separate adjacent notes / 连接或分离相邻音符 |
| `set_notes_portamento` | [backend/McpServer.cpp:774](../juce/src/backend/McpServer.cpp#L774) | Set real pitch-only glide bridges; never join source audio or change envelopes / 设置真实滑音连接，不拼接素材 |
| `remove_clip` | [backend/McpServer.cpp:780](../juce/src/backend/McpServer.cpp#L780) | Delete a clip / 删除采样 |
| `remove_track` | [backend/McpServer.cpp:784](../juce/src/backend/McpServer.cpp#L784) | Delete a track / 删除轨道 |
| `undo` | [backend/McpServer.cpp:788](../juce/src/backend/McpServer.cpp#L788) | Undo the last project edit / 撤销工程编辑 |
| `redo` | [backend/McpServer.cpp:789](../juce/src/backend/McpServer.cpp#L789) | Redo the last project edit / 重做工程编辑 |
| `utau_render_selection` | [backend/McpServer.cpp:790](../juce/src/backend/McpServer.cpp#L790) | Choose which UTAU notes render and play; empty selects every note / 选择参与 UTAU 渲染与试听的音符 |
| `set_utau_resampler` | [backend/McpServer.cpp:797](../juce/src/backend/McpServer.cpp#L797) | Point UTAU rendering at a resampler executable / 指定 UTAU 重采样器 |
| `render_prepare` | [backend/McpServer.cpp:802](../juce/src/backend/McpServer.cpp#L802) | Pre-render the current project with its selected algorithms / 按当前所选算法预渲染工程 |
| `render_status` | [backend/McpServer.cpp:808](../juce/src/backend/McpServer.cpp#L808) | Read pre-render progress and active backends / 读取预渲染进度与实际后端 |
| `export_wav` | [backend/McpServer.cpp:809](../juce/src/backend/McpServer.cpp#L809) | Render every note and export to WAV; track_id exports one track alone, from_seconds/to_seconds one stretch / 渲染全曲并导出 WAV，track_id 可单独导出一个轨道 |
| `transport_play` | [backend/McpServer.cpp:824](../juce/src/backend/McpServer.cpp#L824) | Render if needed and start playback; play_until_seconds stops where a selection ends / 必要时预渲染并开始播放 |
| `transport_stop` | [backend/McpServer.cpp:832](../juce/src/backend/McpServer.cpp#L832) | Stop transport playback / 停止播放 |
| `transport_seek` | [backend/McpServer.cpp:833](../juce/src/backend/McpServer.cpp#L833) | Seek transport to position_seconds / 跳转播放位置 |
| `transport_status` | [backend/McpServer.cpp:837](../juce/src/backend/McpServer.cpp#L837) | Read playback position and render state / 读取播放位置与渲染状态 |
| `sample_settings_read` | [backend/McpServer.cpp:838](../juce/src/backend/McpServer.cpp#L838) | Read or derive audio otto.ini regions / 读取或生成音频 otto.ini 分段 |
| `sample_settings_save` | [backend/McpServer.cpp:843](../juce/src/backend/McpServer.cpp#L843) | Save audio regions to otto.ini / 保存音频分段到 otto.ini |
| `oto_import` | [backend/McpServer.cpp:850](../juce/src/backend/McpServer.cpp#L850) | Import one audio file's regions from UTAU oto.ini / 从 UTAU oto.ini 导入单个音频分段 |
| `oto_export` | [backend/McpServer.cpp:859](../juce/src/backend/McpServer.cpp#L859) | Export one audio file's regions to UTAU oto.ini / 将单个音频分段导出为 UTAU oto.ini |
| `jie_oto_create` | [backend/McpServer.cpp:865](../juce/src/backend/McpServer.cpp#L865) | Seed a voicebank's four-region oto4.ini from its oto.ini / 按 oto.ini 生成界•OTO |
| `voicebank_import` | [backend/McpServer.cpp:869](../juce/src/backend/McpServer.cpp#L869) | Inspect a UTAU or native material folder without writing annotations / 只读检查 UTAU 或原生素材目录，不写入标注 |
| `read_file` | [backend/McpServer.cpp:873](../juce/src/backend/McpServer.cpp#L873) | Read a byte range as base64 / 读取任意文件内容 |
| `list_directory` | [backend/McpServer.cpp:881](../juce/src/backend/McpServer.cpp#L881) | List a directory with type and size / 列出目录内容 |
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
| `--version` | [Main.cpp:284](../juce/src/Main.cpp#L284) |
| `--migrate-otto-folder` | [Main.cpp:286](../juce/src/Main.cpp#L286) |
| `--export-otto-folder` | [Main.cpp:287](../juce/src/Main.cpp#L287) |
| `--include-bare` | [Main.cpp:297](../juce/src/Main.cpp#L297) |
| `--replace` | [Main.cpp:301](../juce/src/Main.cpp#L301) |
| `--list-material-roots` | [Main.cpp:311](../juce/src/Main.cpp#L311) |
| `--profile-interaction` | [Main.cpp:317](../juce/src/Main.cpp#L317) |
| `--profile-material-performance` | [Main.cpp:323](../juce/src/Main.cpp#L323) |
| `--smoke-main-native-three-slider` | [Main.cpp:328](../juce/src/Main.cpp#L328) |
| `--smoke-native-manual-material-bridge-real` | [Main.cpp:335](../juce/src/Main.cpp#L335) |
| `--smoke-native-manual-material-bridge` | [Main.cpp:340](../juce/src/Main.cpp#L340) |
| `--smoke-native-async-preparation` | [Main.cpp:345](../juce/src/Main.cpp#L345) |
| `--smoke-main-material-picker-scope` | [Main.cpp:351](../juce/src/Main.cpp#L351) |
| `--smoke-native-modulation-inspector` | [Main.cpp:357](../juce/src/Main.cpp#L357) |
| `--smoke-japanese-pronunciation` | [Main.cpp:357](../juce/src/Main.cpp#L357) |
| `--smoke-main-async-project-open` | [Main.cpp:363](../juce/src/Main.cpp#L363) |
| `--profile-main-native-pitch-editing` | [Main.cpp:369](../juce/src/Main.cpp#L369) |
| `--smoke-main-material-cycle` | [Main.cpp:375](../juce/src/Main.cpp#L375) |
| `--profile-material-operations` | [Main.cpp:381](../juce/src/Main.cpp#L381) |
| `--smoke-main-auto-material-ui` | [Main.cpp:388](../juce/src/Main.cpp#L388) |
| `--smoke-main-project-registration-ui` | [Main.cpp:395](../juce/src/Main.cpp#L395) |
| `--smoke-classic-note-scope` | [Main.cpp:401](../juce/src/Main.cpp#L401) |
| `--smoke-oto-provenance` | [Main.cpp:406](../juce/src/Main.cpp#L406) |
| `--smoke-community-dataset-menu` | [Main.cpp:411](../juce/src/Main.cpp#L411) |
| `--smoke-material-root-registration` | [Main.cpp:416](../juce/src/Main.cpp#L416) |
| `--smoke-variant-asset-ui` | [Main.cpp:421](../juce/src/Main.cpp#L421) |
| `--smoke-voicebank-family` | [Main.cpp:426](../juce/src/Main.cpp#L426) |
| `--smoke-track-types` | [Main.cpp:431](../juce/src/Main.cpp#L431) |
| `--smoke-engine-view-capabilities` | [Main.cpp:436](../juce/src/Main.cpp#L436) |
| `--smoke-track-editing-interfaces-ui` | [Main.cpp:443](../juce/src/Main.cpp#L443) |
| `--smoke-material-variants` | [Main.cpp:450](../juce/src/Main.cpp#L450) |
| `--import-dataset-annotations` | [Main.cpp:455](../juce/src/Main.cpp#L455) |
| `--smoke-community-dataset` | [Main.cpp:461](../juce/src/Main.cpp#L461) |
| `--smoke-ustx-importer` | [Main.cpp:467](../juce/src/Main.cpp#L467) |
| `--smoke-japanese-inference-dialog` | [Main.cpp:472](../juce/src/Main.cpp#L472) |
| `--smoke-japanese-inference-modes` | [Main.cpp:477](../juce/src/Main.cpp#L477) |
| `--smoke-native-source-reopen-scope` | [Main.cpp:482](../juce/src/Main.cpp#L482) |
| `--smoke-native-material-overlap` | [Main.cpp:488](../juce/src/Main.cpp#L488) |
| `--smoke-native-edge-profile-gui` | [Main.cpp:494](../juce/src/Main.cpp#L494) |
| `--smoke-native-pronunciation-edge-edit` | [Main.cpp:499](../juce/src/Main.cpp#L499) |
| `--smoke-native-source-slice-edges` | [Main.cpp:504](../juce/src/Main.cpp#L504) |
| `--smoke-native-source-assembly` | [Main.cpp:509](../juce/src/Main.cpp#L509) |
| `--smoke-world-source-assembly` | [Main.cpp:513](../juce/src/Main.cpp#L513) |
| `--smoke-melodyne-japanese-slice-contract` | [Main.cpp:517](../juce/src/Main.cpp#L517) |
| `--smoke-registration-japanese-choice` | [Main.cpp:519](../juce/src/Main.cpp#L519) |
| `--smoke-melodyne-japanese-slices` | [Main.cpp:521](../juce/src/Main.cpp#L521) |
| `--render-mld5-original-authoring` | [Main.cpp:529](../juce/src/Main.cpp#L529) |
| `--render-mld5-orders` | [Main.cpp:531](../juce/src/Main.cpp#L531) |
| `--smoke-melodyne-pitch-support` | [Main.cpp:533](../juce/src/Main.cpp#L533) |
| `--smoke-mld5-false-uv-audio` | [Main.cpp:535](../juce/src/Main.cpp#L535) |
| `--smoke-mld5-source-pitch-recovery` | [Main.cpp:537](../juce/src/Main.cpp#L537) |
| `--smoke-mld5-native-control` | [Main.cpp:539](../juce/src/Main.cpp#L539) |
| `--smoke-mld5-continuous-audio` | [Main.cpp:541](../juce/src/Main.cpp#L541) |
| `--smoke-mld5-continuous-plan` | [Main.cpp:543](../juce/src/Main.cpp#L543) |
| `--smoke-mld5-render-order-ui` | [Main.cpp:545](../juce/src/Main.cpp#L545) |
| `--smoke-mld5-recovered` | [Main.cpp:547](../juce/src/Main.cpp#L547) |
| `--smoke-focused-defaults` | [Main.cpp:549](../juce/src/Main.cpp#L549) |
| `--smoke-transition-pair-import-options` | [Main.cpp:551](../juce/src/Main.cpp#L551) |
| `--smoke-legacy-native-usage` | [Main.cpp:553](../juce/src/Main.cpp#L553) |
| `--smoke-native-melodyne-yellow` | [Main.cpp:555](../juce/src/Main.cpp#L555) |
| `--smoke-native-virtual-outer-trim` | [Main.cpp:557](../juce/src/Main.cpp#L557) |
| `--smoke-native-permanent-seam` | [Main.cpp:559](../juce/src/Main.cpp#L559) |
| `--smoke-native-virtual-single-line` | [Main.cpp:564](../juce/src/Main.cpp#L564) |
| `--smoke-native-virtual-handover-window` | [Main.cpp:569](../juce/src/Main.cpp#L569) |
| `--smoke-native-virtual-handover-gesture` | [Main.cpp:574](../juce/src/Main.cpp#L574) |
| `--smoke-native-virtual-flat-bezier` | [Main.cpp:579](../juce/src/Main.cpp#L579) |
| `--smoke-native-virtual-coupled-move` | [Main.cpp:584](../juce/src/Main.cpp#L584) |
| `--smoke-native-note-transition-menu` | [Main.cpp:589](../juce/src/Main.cpp#L589) |
| `--render-saved-nsf-three` | [Main.cpp:594](../juce/src/Main.cpp#L594) |
| `--profile-teio-request-fingerprint` | [Main.cpp:599](../juce/src/Main.cpp#L599) |
| `--render-teio-full-virtual` | [Main.cpp:611](../juce/src/Main.cpp#L611) |
| `--smoke-main-real-multi-bridge-window` | [Main.cpp:617](../juce/src/Main.cpp#L617) |
| `--smoke-native-real-multi-split-audio` | [Main.cpp:623](../juce/src/Main.cpp#L623) |
| `--smoke-native-virtual-hop-curve` | [Main.cpp:628](../juce/src/Main.cpp#L628) |
| `--smoke-native-virtual-peer-waveform` | [Main.cpp:633](../juce/src/Main.cpp#L633) |
| `--smoke-native-virtual-curve-tool` | [Main.cpp:638](../juce/src/Main.cpp#L638) |
| `--smoke-native-virtual-nonlinear-curve` | [Main.cpp:643](../juce/src/Main.cpp#L643) |
| `--smoke-native-virtual-same-file-skip` | [Main.cpp:648](../juce/src/Main.cpp#L648) |
| `--smoke-melodyne-optimization-entry` | [Main.cpp:653](../juce/src/Main.cpp#L653) |
| `--smoke-native-virtual-multi-split` | [Main.cpp:658](../juce/src/Main.cpp#L658) |
| `--smoke-native-virtual-chain-extension` | [Main.cpp:663](../juce/src/Main.cpp#L663) |
| `--smoke-native-virtual-unavailable-group` | [Main.cpp:668](../juce/src/Main.cpp#L668) |
| `--smoke-native-virtual-shared-pitch-gesture` | [Main.cpp:673](../juce/src/Main.cpp#L673) |
| `--smoke-native-virtual-chain-shared` | [Main.cpp:678](../juce/src/Main.cpp#L678) |
| `--smoke-native-virtual-waveform-hash` | [Main.cpp:683](../juce/src/Main.cpp#L683) |
| `--smoke-native-virtual-export-parity` | [Main.cpp:688](../juce/src/Main.cpp#L688) |
| `--smoke-native-virtual-glide-audio` | [Main.cpp:693](../juce/src/Main.cpp#L693) |
| `--smoke-native-partial-cut-drag-gesture` | [Main.cpp:698](../juce/src/Main.cpp#L698) |
| `--real-partial-cut-drag` | [Main.cpp:703](../juce/src/Main.cpp#L703) |
| `--smoke-native-partial-cut-move` | [Main.cpp:711](../juce/src/Main.cpp#L711) |
| `--smoke-native-consonant-merge-detection` | [Main.cpp:716](../juce/src/Main.cpp#L716) |
| `--smoke-native-consonant-merge-model` | [Main.cpp:721](../juce/src/Main.cpp#L721) |
| `--smoke-native-consonant-merge-plan` | [Main.cpp:726](../juce/src/Main.cpp#L726) |
| `--smoke-native-virtual-connection-ui` | [Main.cpp:731](../juce/src/Main.cpp#L731) |
| `--smoke-native-logical-transition-registration` | [Main.cpp:736](../juce/src/Main.cpp#L736) |
| `--smoke-native-split-transition-detection` | [Main.cpp:741](../juce/src/Main.cpp#L741) |
| `--smoke-native-split-transition-mixer` | [Main.cpp:746](../juce/src/Main.cpp#L746) |
| `--smoke-native-split-transition-plan` | [Main.cpp:751](../juce/src/Main.cpp#L751) |
| `--smoke-native-virtual-auto` | [Main.cpp:756](../juce/src/Main.cpp#L756) |
| `--smoke-native-virtual-pitch-edit` | [Main.cpp:761](../juce/src/Main.cpp#L761) |
| `--smoke-native-virtual-move` | [Main.cpp:766](../juce/src/Main.cpp#L766) |
| `--smoke-native-virtual-pitch-request` | [Main.cpp:771](../juce/src/Main.cpp#L771) |
| `--smoke-native-virtual-pitch-plan` | [Main.cpp:776](../juce/src/Main.cpp#L776) |
| `--smoke-native-virtual-mixer` | [Main.cpp:781](../juce/src/Main.cpp#L781) |
| `--smoke-native-virtual-entrypoints` | [Main.cpp:786](../juce/src/Main.cpp#L786) |
| `--smoke-native-virtual-model` | [Main.cpp:791](../juce/src/Main.cpp#L791) |
| `--smoke-native-virtual-plan` | [Main.cpp:796](../juce/src/Main.cpp#L796) |
| `--smoke-native-source-edge-mixer` | [Main.cpp:801](../juce/src/Main.cpp#L801) |
| `--smoke-native-score-replacement-ui` | [Main.cpp:806](../juce/src/Main.cpp#L806) |
| `--smoke-native-score-material-replacement` | [Main.cpp:812](../juce/src/Main.cpp#L812) |
| `--smoke-translation-no-file` | [Main.cpp:817](../juce/src/Main.cpp#L817) |
| `--smoke-translation-file` | [Main.cpp:822](../juce/src/Main.cpp#L822) |
| `--export-translations` | [Main.cpp:827](../juce/src/Main.cpp#L827) |
| `--smoke-teio-transition-registration` | [Main.cpp:836](../juce/src/Main.cpp#L836) |
| `--smoke-native-transition-detection` | [Main.cpp:841](../juce/src/Main.cpp#L841) |
| `--smoke-native-source-trend` | [Main.cpp:846](../juce/src/Main.cpp#L846) |
| `--smoke-native-transition-shape` | [Main.cpp:851](../juce/src/Main.cpp#L851) |
| `--smoke-native-midi-material` | [Main.cpp:856](../juce/src/Main.cpp#L856) |
| `--smoke-native-material-appearance` | [Main.cpp:861](../juce/src/Main.cpp#L861) |
| `--smoke-native-note-clicks` | [Main.cpp:866](../juce/src/Main.cpp#L866) |
| `--smoke-native-force-connection-ui` | [Main.cpp:871](../juce/src/Main.cpp#L871) |
| `--smoke-native-force-connection` | [Main.cpp:877](../juce/src/Main.cpp#L877) |
| `--smoke-melodyne-timing` | [Main.cpp:882](../juce/src/Main.cpp#L882) |
| `--smoke-native-source-edge-plan` | [Main.cpp:888](../juce/src/Main.cpp#L888) |
| `--smoke-source-preview-ui` | [Main.cpp:893](../juce/src/Main.cpp#L893) |
| `--smoke-main-japanese-annotation` | [Main.cpp:899](../juce/src/Main.cpp#L899) |
| `--smoke-japanese-annotation-safety` | [Main.cpp:906](../juce/src/Main.cpp#L906) |
| `--smoke-japanese-auto-annotation` | [Main.cpp:911](../juce/src/Main.cpp#L911) |
| `--smoke-main-community-import` | [Main.cpp:918](../juce/src/Main.cpp#L918) |
| `--smoke-community-import-gui` | [Main.cpp:925](../juce/src/Main.cpp#L925) |
| `--smoke-registered-project-audio` | [Main.cpp:931](../juce/src/Main.cpp#L931) |
| `--smoke-registration-facts` | [Main.cpp:937](../juce/src/Main.cpp#L937) |
| `--smoke-main-material-variants` | [Main.cpp:942](../juce/src/Main.cpp#L942) |
| `--audit-project-material-registration` | [Main.cpp:948](../juce/src/Main.cpp#L948) |
| `--smoke-project-material-registration-model` | [Main.cpp:957](../juce/src/Main.cpp#L957) |
| `--smoke-project-material-registration` | [Main.cpp:962](../juce/src/Main.cpp#L962) |
| `--smoke-note-material-local-override` | [Main.cpp:967](../juce/src/Main.cpp#L967) |
| `--smoke-local-material-scope` | [Main.cpp:972](../juce/src/Main.cpp#L972) |
| `--smoke-connection-pitch-ui` | [Main.cpp:977](../juce/src/Main.cpp#L977) |
| `--smoke-host-pitch-projection` | [Main.cpp:982](../juce/src/Main.cpp#L982) |
| `--smoke-material-pronunciation-catalog` | [Main.cpp:987](../juce/src/Main.cpp#L987) |
| `--smoke-graph-pitch-edit-batch` | [Main.cpp:992](../juce/src/Main.cpp#L992) |
| `--smoke-overlap-selector` | [Main.cpp:997](../juce/src/Main.cpp#L997) |
| `--smoke-forced-portamento-audio` | [Main.cpp:1002](../juce/src/Main.cpp#L1002) |
| `--smoke-track-pitch-scope` | [Main.cpp:1008](../juce/src/Main.cpp#L1008) |
| `--smoke-forced-portamento` | [Main.cpp:1013](../juce/src/Main.cpp#L1013) |
| `--smoke-named-vowel` | [Main.cpp:1018](../juce/src/Main.cpp#L1018) |
| `--smoke-vowel-timing-audio` | [Main.cpp:1023](../juce/src/Main.cpp#L1023) |
| `--smoke-pronunciation-timing` | [Main.cpp:1029](../juce/src/Main.cpp#L1029) |
| `--smoke-adjacent-pronunciation` | [Main.cpp:1034](../juce/src/Main.cpp#L1034) |
| `--smoke-vowel-stretch-alignment` | [Main.cpp:1039](../juce/src/Main.cpp#L1039) |
| `--smoke-material-source-replacement` | [Main.cpp:1044](../juce/src/Main.cpp#L1044) |
| `--smoke-native-nsf-compatibility` | [Main.cpp:1049](../juce/src/Main.cpp#L1049) |
| `--smoke-native-workflow-e2e` | [Main.cpp:1055](../juce/src/Main.cpp#L1055) |
| `--smoke-material-topology-audio` | [Main.cpp:1064](../juce/src/Main.cpp#L1064) |
| `--smoke-midi-export-scope` | [Main.cpp:1070](../juce/src/Main.cpp#L1070) |
| `--smoke-unified-draw-action` | [Main.cpp:1076](../juce/src/Main.cpp#L1076) |
| `--smoke-main-source-replacement-ui` | [Main.cpp:1082](../juce/src/Main.cpp#L1082) |
| `--smoke-single-entry-ui` | [Main.cpp:1090](../juce/src/Main.cpp#L1090) |
| `--smoke-nsf-native-expression` | [Main.cpp:1098](../juce/src/Main.cpp#L1098) |
| `--smoke-material-topology` | [Main.cpp:1106](../juce/src/Main.cpp#L1106) |
| `--smoke-native-connection-graph` | [Main.cpp:1112](../juce/src/Main.cpp#L1112) |
| `--smoke-material-format-auto` | [Main.cpp:1118](../juce/src/Main.cpp#L1118) |
| `--smoke-unified-material-editor` | [Main.cpp:1124](../juce/src/Main.cpp#L1124) |
| `--smoke-material-insertion` | [Main.cpp:1130](../juce/src/Main.cpp#L1130) |
| `--smoke-material-asset-tree` | [Main.cpp:1136](../juce/src/Main.cpp#L1136) |
| `--smoke-material-annotation` | [Main.cpp:1142](../juce/src/Main.cpp#L1142) |
| `--smoke-material-binding` | [Main.cpp:1148](../juce/src/Main.cpp#L1148) |
| `--smoke-otto-material` | [Main.cpp:1154](../juce/src/Main.cpp#L1154) |
| `--audit-hamood-keys` | [Main.cpp:1163](../juce/src/Main.cpp#L1163) |
| `--smoke-hamood-utau` | [Main.cpp:1182](../juce/src/Main.cpp#L1182) |
| `--smoke-hamood` | [Main.cpp:1188](../juce/src/Main.cpp#L1188) |
| `--smoke-diffsinger-pitch-offset` | [Main.cpp:1195](../juce/src/Main.cpp#L1195) |
| `--smoke-accompaniment-tempo` | [Main.cpp:1202](../juce/src/Main.cpp#L1202) |
| `--smoke-accompaniment` | [Main.cpp:1218](../juce/src/Main.cpp#L1218) |
| `--smoke-wav-export-options` | [Main.cpp:1225](../juce/src/Main.cpp#L1225) |
| `--smoke-diffsinger-pitch-persistence` | [Main.cpp:1235](../juce/src/Main.cpp#L1235) |
| `--reopen` | [Main.cpp:1239](../juce/src/Main.cpp#L1239) |
| `--smoke-diffsinger-pitch-handles` | [Main.cpp:1243](../juce/src/Main.cpp#L1243) |
| `--smoke-diffsinger-pitch-restore` | [Main.cpp:1249](../juce/src/Main.cpp#L1249) |
| `--smoke-diffsinger-pitch-reference` | [Main.cpp:1256](../juce/src/Main.cpp#L1256) |
| `--smoke-continuous-flag` | [Main.cpp:1262](../juce/src/Main.cpp#L1262) |
| `--smoke-classic-flag-ui` | [Main.cpp:1269](../juce/src/Main.cpp#L1269) |
| `--smoke-diffsinger-inference` | [Main.cpp:1278](../juce/src/Main.cpp#L1278) |
| `--smoke-diffsinger-parameter-retake` | [Main.cpp:1284](../juce/src/Main.cpp#L1284) |
| `--smoke-diffsinger-cache` | [Main.cpp:1291](../juce/src/Main.cpp#L1291) |
| `--smoke-diffsinger-parameters` | [Main.cpp:1296](../juce/src/Main.cpp#L1296) |
| `--smoke-diffsinger-expressions` | [Main.cpp:1301](../juce/src/Main.cpp#L1301) |
| `--smoke-diffsinger-consonants` | [Main.cpp:1308](../juce/src/Main.cpp#L1308) |
| `--smoke-diffsinger-timing` | [Main.cpp:1314](../juce/src/Main.cpp#L1314) |
| `--smoke-diffsinger-ui` | [Main.cpp:1321](../juce/src/Main.cpp#L1321) |
| `--smoke-diffsinger` | [Main.cpp:1330](../juce/src/Main.cpp#L1330) |
| `--smoke-chinese-cvvc` | [Main.cpp:1337](../juce/src/Main.cpp#L1337) |
| `--smoke-output-engine` | [Main.cpp:1345](../juce/src/Main.cpp#L1345) |
| `--smoke-native-vibrato` | [Main.cpp:1354](../juce/src/Main.cpp#L1354) |
| `--smoke-native-vibrato-render` | [Main.cpp:1365](../juce/src/Main.cpp#L1365) |
| `--smoke-native-noise-option` | [Main.cpp:1371](../juce/src/Main.cpp#L1371) |
| `--smoke-native-incremental` | [Main.cpp:1379](../juce/src/Main.cpp#L1379) |
| `--smoke-native-shutdown` | [Main.cpp:1387](../juce/src/Main.cpp#L1387) |
| `--smoke-native-noise` | [Main.cpp:1395](../juce/src/Main.cpp#L1395) |
| `--smoke-wcs-nonloop` | [Main.cpp:1402](../juce/src/Main.cpp#L1402) |
| `--smoke-hn-cache` | [Main.cpp:1409](../juce/src/Main.cpp#L1409) |
| `--force` | [Main.cpp:1412](../juce/src/Main.cpp#L1412) |
| `--smoke-hifisampler` | [Main.cpp:1416](../juce/src/Main.cpp#L1416) |
| `--smoke-hifishifter-mel` | [Main.cpp:1416](../juce/src/Main.cpp#L1416) |
| `--smoke-nsf-regions` | [Main.cpp:1425](../juce/src/Main.cpp#L1425) |
| `--smoke-nsf-pitch-transitions` | [Main.cpp:1433](../juce/src/Main.cpp#L1433) |
| `--smoke-voicebank-import` | [Main.cpp:1439](../juce/src/Main.cpp#L1439) |
| `--smoke-voicebank-selection` | [Main.cpp:1445](../juce/src/Main.cpp#L1445) |
| `--smoke-mld5-picker` | [Main.cpp:1454](../juce/src/Main.cpp#L1454) |
| `--smoke-nsf-picker` | [Main.cpp:1456](../juce/src/Main.cpp#L1456) |
| `--smoke-cross-region-editing` | [Main.cpp:1465](../juce/src/Main.cpp#L1465) |
| `--smoke-hamood-persistence` | [Main.cpp:1465](../juce/src/Main.cpp#L1465) |
| `--smoke-mou-to-jie` | [Main.cpp:1472](../juce/src/Main.cpp#L1472) |
| `--smoke-oto-overlap` | [Main.cpp:1478](../juce/src/Main.cpp#L1478) |
| `--smoke-modeless-oto` | [Main.cpp:1484](../juce/src/Main.cpp#L1484) |
| `--smoke-oto-continuity` | [Main.cpp:1489](../juce/src/Main.cpp#L1489) |
| `--smoke-native-envelope` | [Main.cpp:1494](../juce/src/Main.cpp#L1494) |
| `--smoke-cvvc-layout-cache` | [Main.cpp:1499](../juce/src/Main.cpp#L1499) |
| `--smoke-auto-crossfade` | [Main.cpp:1504](../juce/src/Main.cpp#L1504) |
| `--smoke-pitch-point-selection` | [Main.cpp:1509](../juce/src/Main.cpp#L1509) |
| `--smoke-point-group` | [Main.cpp:1514](../juce/src/Main.cpp#L1514) |
| `--smoke-envelope-point-selection` | [Main.cpp:1519](../juce/src/Main.cpp#L1519) |
| `--smoke-native-linked-envelope` | [Main.cpp:1524](../juce/src/Main.cpp#L1524) |
| `--smoke-advanced-envelope` | [Main.cpp:1529](../juce/src/Main.cpp#L1529) |
| `--smoke-advanced-envelope-panel` | [Main.cpp:1529](../juce/src/Main.cpp#L1529) |
| `--smoke-playback-priority` | [Main.cpp:1534](../juce/src/Main.cpp#L1534) |
| `--smoke-ust-fidelity` | [Main.cpp:1535](../juce/src/Main.cpp#L1535) |
| `--smoke-project-safety` | [Main.cpp:1536](../juce/src/Main.cpp#L1536) |
| `--smoke-normal-display` | [Main.cpp:1544](../juce/src/Main.cpp#L1544) |
| `--smoke-note-hints` | [Main.cpp:1552](../juce/src/Main.cpp#L1552) |
| `--smoke-clip-editor-scope` | [Main.cpp:1560](../juce/src/Main.cpp#L1560) |
| `--smoke-empty-tuning-clip` | [Main.cpp:1568](../juce/src/Main.cpp#L1568) |
| `--smoke-track-gain-envelope` | [Main.cpp:1576](../juce/src/Main.cpp#L1576) |
| `--smoke-native-rendered-waveform` | [Main.cpp:1584](../juce/src/Main.cpp#L1584) |
| `--smoke-native-note-move` | [Main.cpp:1591](../juce/src/Main.cpp#L1591) |
| `--smoke-native-source-pitch-restore` | [Main.cpp:1597](../juce/src/Main.cpp#L1597) |
| `--smoke-native-audio-overlap-focus` | [Main.cpp:1603](../juce/src/Main.cpp#L1603) |
| `--smoke-native-audio-overlap` | [Main.cpp:1609](../juce/src/Main.cpp#L1609) |
| `--smoke-native-linked-pitch` | [Main.cpp:1615](../juce/src/Main.cpp#L1615) |
| `--smoke-source-breathiness` | [Main.cpp:1622](../juce/src/Main.cpp#L1622) |
| `--smoke-native-unpitched-regions` | [Main.cpp:1629](../juce/src/Main.cpp#L1629) |
| `--smoke-native-consonant-display` | [Main.cpp:1637](../juce/src/Main.cpp#L1637) |
| `--smoke-native-pitch-visibility` | [Main.cpp:1644](../juce/src/Main.cpp#L1644) |
| `--smoke-native-audio-link` | [Main.cpp:1650](../juce/src/Main.cpp#L1650) |
| `--smoke-native-note-join` | [Main.cpp:1656](../juce/src/Main.cpp#L1656) |
| `--smoke-native-trim-expand` | [Main.cpp:1661](../juce/src/Main.cpp#L1661) |
| `--smoke-native-audio-trim` | [Main.cpp:1666](../juce/src/Main.cpp#L1666) |
| `--smoke-native-audio-disconnect` | [Main.cpp:1672](../juce/src/Main.cpp#L1672) |
| `--smoke-native-note-copy-paste` | [Main.cpp:1678](../juce/src/Main.cpp#L1678) |
| `--smoke-native-import-performance` | [Main.cpp:1685](../juce/src/Main.cpp#L1685) |
| `--smoke-native-source-pitch` | [Main.cpp:1692](../juce/src/Main.cpp#L1692) |
| `--smoke-native-waveform-preview` | [Main.cpp:1700](../juce/src/Main.cpp#L1700) |
| `--smoke-timeline-notes` | [Main.cpp:1708](../juce/src/Main.cpp#L1708) |
| `--smoke-clip-gain-knob` | [Main.cpp:1716](../juce/src/Main.cpp#L1716) |
| `--smoke-clip-merge` | [Main.cpp:1724](../juce/src/Main.cpp#L1724) |
| `--smoke-timeline-selection` | [Main.cpp:1732](../juce/src/Main.cpp#L1732) |
| `--smoke-clip-trim` | [Main.cpp:1740](../juce/src/Main.cpp#L1740) |
| `--smoke-clip-split` | [Main.cpp:1749](../juce/src/Main.cpp#L1749) |
| `--smoke-independent-zoom` | [Main.cpp:1758](../juce/src/Main.cpp#L1758) |
| `--smoke-scroll-zoom` | [Main.cpp:1767](../juce/src/Main.cpp#L1767) |
| `--preview-note-dance` | [Main.cpp:1776](../juce/src/Main.cpp#L1776) |
| `--smoke-tempo-change` | [Main.cpp:1784](../juce/src/Main.cpp#L1784) |
| `--smoke-timeline-pit` | [Main.cpp:1793](../juce/src/Main.cpp#L1793) |
| `--mcp-live` | [Main.cpp:1799](../juce/src/Main.cpp#L1799) |
| `--mcp-list-sessions` | [Main.cpp:1799](../juce/src/Main.cpp#L1799) |
| `--session` | [Main.cpp:1802](../juce/src/Main.cpp#L1802) |
| `--smoke-hifisampler-envelope` | [Main.cpp:1807](../juce/src/Main.cpp#L1807) |
| `--smoke-nsf-project-note` | [Main.cpp:1813](../juce/src/Main.cpp#L1813) |
| `--mcp` | [Main.cpp:1819](../juce/src/Main.cpp#L1819) |
| `--roots` | [Main.cpp:1821](../juce/src/Main.cpp#L1821) |
| `--smoke-oto-playback` | [Main.cpp:1833](../juce/src/Main.cpp#L1833) |
| `--smoke-oto-editor` | [Main.cpp:2033](../juce/src/Main.cpp#L2033) |
| `--click` | [Main.cpp:2144](../juce/src/Main.cpp#L2144) |
| `--smoke-splice-envelope` | [Main.cpp:2156](../juce/src/Main.cpp#L2156) |
| `--smoke-dialog-enter` | [Main.cpp:2266](../juce/src/Main.cpp#L2266) |
| `--smoke-source-edit-view` | [Main.cpp:2324](../juce/src/Main.cpp#L2324) |
| `--smoke-consonant-hold` | [Main.cpp:2386](../juce/src/Main.cpp#L2386) |
| `--smoke-mou-panel-counts` | [Main.cpp:2606](../juce/src/Main.cpp#L2606) |
| `--smoke-mou-consonant-ticks` | [Main.cpp:2697](../juce/src/Main.cpp#L2697) |
| `--smoke-mou-boundary-drag` | [Main.cpp:2850](../juce/src/Main.cpp#L2850) |
| `--smoke-prefix-map` | [Main.cpp:2939](../juce/src/Main.cpp#L2939) |
| `--repair-mou-oto` | [Main.cpp:2980](../juce/src/Main.cpp#L2980) |
| `--smoke-mou-oto-file` | [Main.cpp:3001](../juce/src/Main.cpp#L3001) |
| `--smoke-utau-mode` | [Main.cpp:3200](../juce/src/Main.cpp#L3200) |
| `--smoke-lane-marquee` | [Main.cpp:3340](../juce/src/Main.cpp#L3340) |
| `--smoke-flag-lane` | [Main.cpp:3441](../juce/src/Main.cpp#L3441) |
| `--smoke-keyboard-labels` | [Main.cpp:4302](../juce/src/Main.cpp#L4302) |
| `--smoke-lane-labels` | [Main.cpp:4356](../juce/src/Main.cpp#L4356) |
| `--smoke-export-targets` | [Main.cpp:4384](../juce/src/Main.cpp#L4384) |
| `--smoke-audition-position` | [Main.cpp:4490](../juce/src/Main.cpp#L4490) |
| `--smoke-lyric-envelope` | [Main.cpp:4532](../juce/src/Main.cpp#L4532) |
| `--smoke-lyric-timing` | [Main.cpp:4604](../juce/src/Main.cpp#L4604) |
| `--smoke-vibrato-bake` | [Main.cpp:4703](../juce/src/Main.cpp#L4703) |
| `--smoke-mou-note-regions` | [Main.cpp:4816](../juce/src/Main.cpp#L4816) |
| `--smoke-region-guides` | [Main.cpp:5102](../juce/src/Main.cpp#L5102) |
| `--smoke-rest-playback` | [Main.cpp:5176](../juce/src/Main.cpp#L5176) |
| `--smoke-rest-lyric` | [Main.cpp:5272](../juce/src/Main.cpp#L5272) |
| `--smoke-missing-alias-piano` | [Main.cpp:5435](../juce/src/Main.cpp#L5435) |
| `--smoke-flag-curve-mode` | [Main.cpp:5562](../juce/src/Main.cpp#L5562) |
| `--smoke-flag-point-value` | [Main.cpp:5747](../juce/src/Main.cpp#L5747) |
| `--smoke-flag-overlap` | [Main.cpp:5837](../juce/src/Main.cpp#L5837) |
| `--smoke-load-timing` | [Main.cpp:5952](../juce/src/Main.cpp#L5952) |
| `--smoke-flatten-pitch-line` | [Main.cpp:6065](../juce/src/Main.cpp#L6065) |
| `--smoke-note-across-tracks` | [Main.cpp:6225](../juce/src/Main.cpp#L6225) |
| `--smoke-clip-across-tracks` | [Main.cpp:6381](../juce/src/Main.cpp#L6381) |
| `--smoke-reference-track` | [Main.cpp:6530](../juce/src/Main.cpp#L6530) |
| `--smoke-native-pitch-seam` | [Main.cpp:6678](../juce/src/Main.cpp#L6678) |
| `--smoke-native-pitch-points` | [Main.cpp:6750](../juce/src/Main.cpp#L6750) |
| `--smoke-paste-at-pointer` | [Main.cpp:6974](../juce/src/Main.cpp#L6974) |
| `--smoke-note-menu-split` | [Main.cpp:7117](../juce/src/Main.cpp#L7117) |
| `--smoke-lyric-gate` | [Main.cpp:7299](../juce/src/Main.cpp#L7299) |
| `--smoke-lyric-tab` | [Main.cpp:7396](../juce/src/Main.cpp#L7396) |
| `--smoke-syllable-cuts` | [Main.cpp:7596](../juce/src/Main.cpp#L7596) |
| `--smoke-single-syllable` | [Main.cpp:7778](../juce/src/Main.cpp#L7778) |
| `--smoke-deleted-notes-silent` | [Main.cpp:7885](../juce/src/Main.cpp#L7885) |
| `--smoke-delete-clip` | [Main.cpp:8032](../juce/src/Main.cpp#L8032) |
| `--smoke-draw-unit` | [Main.cpp:8129](../juce/src/Main.cpp#L8129) |
| `--smoke-new-track-draw` | [Main.cpp:8223](../juce/src/Main.cpp#L8223) |
| `--smoke-draw-drag` | [Main.cpp:8332](../juce/src/Main.cpp#L8332) |
| `--smoke-draw-overlap` | [Main.cpp:8504](../juce/src/Main.cpp#L8504) |
| `--smoke-dropdown-arrow` | [Main.cpp:8690](../juce/src/Main.cpp#L8690) |
| `--smoke-pitch-line` | [Main.cpp:8781](../juce/src/Main.cpp#L8781) |
| `--smoke-view-menu` | [Main.cpp:9072](../juce/src/Main.cpp#L9072) |
| `--inspect-melodyne-tracks` | [Main.cpp:9185](../juce/src/Main.cpp#L9185) |
| `--smoke-melodyne-provider` | [Main.cpp:9196](../juce/src/Main.cpp#L9196) |
| `--probe-melodyne-vst3-instance` | [Main.cpp:9221](../juce/src/Main.cpp#L9221) |
| `--smoke-native-timing` | [Main.cpp:9233](../juce/src/Main.cpp#L9233) |
| `--smoke-file-only-translation-ui` | [Main.cpp:9290](../juce/src/Main.cpp#L9290) |
| `--smoke-gui198-layout` | [Main.cpp:9295](../juce/src/Main.cpp#L9295) |
| `--smoke-integrated-ui` | [Main.cpp:9310](../juce/src/Main.cpp#L9310) |
| `--smoke-integrated` | [Main.cpp:9319](../juce/src/Main.cpp#L9319) |
| `--smoke-native-hjm` | [Main.cpp:9325](../juce/src/Main.cpp#L9325) |
| `--smoke-batch-lyrics` | [Main.cpp:9392](../juce/src/Main.cpp#L9392) |
| `--smoke-envelope-lanes` | [Main.cpp:9484](../juce/src/Main.cpp#L9484) |
| `--smoke-wheel` | [Main.cpp:9543](../juce/src/Main.cpp#L9543) |
| `--smoke-waveform-toggle` | [Main.cpp:9584](../juce/src/Main.cpp#L9584) |
| `--smoke-envelope-base` | [Main.cpp:9694](../juce/src/Main.cpp#L9694) |
| `--smoke-amplitude-waveform` | [Main.cpp:10015](../juce/src/Main.cpp#L10015) |
| `--smoke-vibrato-end` | [Main.cpp:10473](../juce/src/Main.cpp#L10473) |
| `--smoke-hanzi-pinyin` | [Main.cpp:10733](../juce/src/Main.cpp#L10733) |
| `--smoke-shared-pitch-line` | [Main.cpp:10872](../juce/src/Main.cpp#L10872) |
| `--smoke-waveform-alignment` | [Main.cpp:11530](../juce/src/Main.cpp#L11530) |
| `--smoke-note-waveform` | [Main.cpp:11729](../juce/src/Main.cpp#L11729) |
| `--smoke-utau-waveform` | [Main.cpp:12035](../juce/src/Main.cpp#L12035) |
| `--smoke-voicebank-index` | [Main.cpp:12209](../juce/src/Main.cpp#L12209) |
| `--smoke-ust-pitch` | [Main.cpp:12675](../juce/src/Main.cpp#L12675) |
| `--low` | [Main.cpp:12980](../juce/src/Main.cpp#L12980) |
| `--smoke-hf-daemon-owner` | [Main.cpp:13099](../juce/src/Main.cpp#L13099) |
| `--quit` | [Main.cpp:13107](../juce/src/Main.cpp#L13107) |
| `--smoke-hf-prewarm` | [Main.cpp:13112](../juce/src/Main.cpp#L13112) |
| `--smoke-ust-vibrato` | [Main.cpp:13245](../juce/src/Main.cpp#L13245) |
| `--smoke-mcp-roots` | [Main.cpp:13490](../juce/src/Main.cpp#L13490) |
| `--smoke-mcp-schema` | [Main.cpp:13597](../juce/src/Main.cpp#L13597) |
| `--smoke-dragged-transition` | [Main.cpp:13762](../juce/src/Main.cpp#L13762) |
| `--smoke-forward-bend` | [Main.cpp:13985](../juce/src/Main.cpp#L13985) |
| `--smoke-midi-track-import` | [Main.cpp:14157](../juce/src/Main.cpp#L14157) |
| `--smoke-midi-export` | [Main.cpp:14486](../juce/src/Main.cpp#L14486) |
| `--sounding` | [Main.cpp:14611](../juce/src/Main.cpp#L14611) |
| `--still` | [Main.cpp:14743](../juce/src/Main.cpp#L14743) |
| `--smoke-ust-import` | [Main.cpp:14779](../juce/src/Main.cpp#L14779) |
| `--smoke-ust-encoding` | [Main.cpp:14920](../juce/src/Main.cpp#L14920) |
| `--smoke-ust` | [Main.cpp:15072](../juce/src/Main.cpp#L15072) |
| `--smoke-active-resampler` | [Main.cpp:15277](../juce/src/Main.cpp#L15277) |
| `--smoke-bundled-resampler` | [Main.cpp:15322](../juce/src/Main.cpp#L15322) |
| `--smoke-anchor-frequency` | [Main.cpp:15380](../juce/src/Main.cpp#L15380) |
| `--smoke-note-oto` | [Main.cpp:15566](../juce/src/Main.cpp#L15566) |
| `--smoke-prefix-jie` | [Main.cpp:15996](../juce/src/Main.cpp#L15996) |
| `--smoke-prefix-note` | [Main.cpp:16150](../juce/src/Main.cpp#L16150) |
| `--smoke-utau-overlap` | [Main.cpp:16507](../juce/src/Main.cpp#L16507) |
| `--smoke-note-stp` | [Main.cpp:16822](../juce/src/Main.cpp#L16822) |
| `--smoke-track-toggle-tips` | [Main.cpp:17061](../juce/src/Main.cpp#L17061) |
| `--smoke-track-area-menu` | [Main.cpp:17308](../juce/src/Main.cpp#L17308) |
| `--smoke-stretch-items` | [Main.cpp:17409](../juce/src/Main.cpp#L17409) |
| `--smoke-render-order` | [Main.cpp:17461](../juce/src/Main.cpp#L17461) |
| `--smoke-llsm2-length` | [Main.cpp:17593](../juce/src/Main.cpp#L17593) |
| `--smoke-glide-seam` | [Main.cpp:17645](../juce/src/Main.cpp#L17645) |
| `--smoke-native-envelope-base` | [Main.cpp:17709](../juce/src/Main.cpp#L17709) |
| `--smoke-nsf-utau-phrase` | [Main.cpp:17793](../juce/src/Main.cpp#L17793) |
| `--smoke-nsf-utau-synth` | [Main.cpp:17825](../juce/src/Main.cpp#L17825) |
| `--smoke-nsf-utau-f0` | [Main.cpp:17873](../juce/src/Main.cpp#L17873) |
| `--smoke-nsf-utau-mix` | [Main.cpp:17918](../juce/src/Main.cpp#L17918) |
| `--smoke-nsf-utau-plan` | [Main.cpp:17983](../juce/src/Main.cpp#L17983) |
| `--smoke-render-capability` | [Main.cpp:18040](../juce/src/Main.cpp#L18040) |
| `--smoke-oto-hjm-discipline` | [Main.cpp:18091](../juce/src/Main.cpp#L18091) |
| `--smoke-asset-register-dir` | [Main.cpp:18161](../juce/src/Main.cpp#L18161) |
| `--smoke-oto-audio` | [Main.cpp:18205](../juce/src/Main.cpp#L18205) |
| `--smoke-asset-audio` | [Main.cpp:18218](../juce/src/Main.cpp#L18218) |
| `--smoke-project-voicebank-assets` | [Main.cpp:18232](../juce/src/Main.cpp#L18232) |
| `--smoke-asset-search` | [Main.cpp:18238](../juce/src/Main.cpp#L18238) |
| `--smoke-asset-manager` | [Main.cpp:18247](../juce/src/Main.cpp#L18247) |
| `--smoke-gap-menu` | [Main.cpp:18372](../juce/src/Main.cpp#L18372) |
| `--smoke-insert-gap` | [Main.cpp:18491](../juce/src/Main.cpp#L18491) |
| `--smoke-ripple-delete` | [Main.cpp:18607](../juce/src/Main.cpp#L18607) |
| `--smoke-paste-notes` | [Main.cpp:18696](../juce/src/Main.cpp#L18696) |
| `--smoke-consonant-edge` | [Main.cpp:18872](../juce/src/Main.cpp#L18872) |
| `--smoke-consonant-reset` | [Main.cpp:19028](../juce/src/Main.cpp#L19028) |
| `--smoke-region-split` | [Main.cpp:19135](../juce/src/Main.cpp#L19135) |
| `--smoke-vibrato-presets` | [Main.cpp:19227](../juce/src/Main.cpp#L19227) |
| `--smoke-follow-rule` | [Main.cpp:19297](../juce/src/Main.cpp#L19297) |
| `--smoke-play-until` | [Main.cpp:19369](../juce/src/Main.cpp#L19369) |
| `--smoke-flags-field` | [Main.cpp:19428](../juce/src/Main.cpp#L19428) |
| `--smoke-vertical-drag` | [Main.cpp:19493](../juce/src/Main.cpp#L19493) |
| `--smoke-scroll-sync` | [Main.cpp:19586](../juce/src/Main.cpp#L19586) |
| `--smoke-edit-follow` | [Main.cpp:19667](../juce/src/Main.cpp#L19667) |
| `--smoke-note-drag-threshold` | [Main.cpp:19767](../juce/src/Main.cpp#L19767) |
| `--smoke-roll-drag` | [Main.cpp:19842](../juce/src/Main.cpp#L19842) |
| `--smoke-playhead-band` | [Main.cpp:19973](../juce/src/Main.cpp#L19973) |
| `--smoke-roll-cull` | [Main.cpp:20026](../juce/src/Main.cpp#L20026) |
| `--smoke-roll-timing` | [Main.cpp:20099](../juce/src/Main.cpp#L20099) |
| `--smoke-envelope-shapes` | [Main.cpp:20145](../juce/src/Main.cpp#L20145) |
| `--smoke-envelope-presets` | [Main.cpp:20462](../juce/src/Main.cpp#L20462) |
| `--smoke-piano-roll` | [Main.cpp:20478](../juce/src/Main.cpp#L20478) |
| `--render-project` | [Main.cpp:20526](../juce/src/Main.cpp#L20526) |
| `--inspect-project` | [Main.cpp:20655](../juce/src/Main.cpp#L20655) |
| `--inspect-settings` | [Main.cpp:20691](../juce/src/Main.cpp#L20691) |
| `--smoke-oto-spectrum` | [Main.cpp:20718](../juce/src/Main.cpp#L20718) |
| `--smoke-game-defaults` | [Main.cpp:20725](../juce/src/Main.cpp#L20725) |
| `--inspect-analysis` | [Main.cpp:20731](../juce/src/Main.cpp#L20731) |
| `--inspect-fcpe` | [Main.cpp:20753](../juce/src/Main.cpp#L20753) |
| `--smoke-export` | [Main.cpp:20779](../juce/src/Main.cpp#L20779) |
| `--smoke-mld5` | [Main.cpp:20809](../juce/src/Main.cpp#L20809) |
| `--smoke-utau-selection` | [Main.cpp:20902](../juce/src/Main.cpp#L20902) |
| `--smoke-utau-voicebank` | [Main.cpp:21016](../juce/src/Main.cpp#L21016) |
| `--smoke-utau` | [Main.cpp:21099](../juce/src/Main.cpp#L21099) |
| `--inspect-midi` | [Main.cpp:21185](../juce/src/Main.cpp#L21185) |
| `--inspect-audio` | [Main.cpp:21208](../juce/src/Main.cpp#L21208) |
| `--import-mpd` | [Main.cpp:21243](../juce/src/Main.cpp#L21243) |
| `--auto-merge-consonants` | [Main.cpp:21250](../juce/src/Main.cpp#L21250) |
| `--auto-virtual-connections` | [Main.cpp:21251](../juce/src/Main.cpp#L21251) |
| `--auto-virtual-pitch` | [Main.cpp:21252](../juce/src/Main.cpp#L21252) |
| `--no-register-transitions` | [Main.cpp:21253](../juce/src/Main.cpp#L21253) |
| `--recursive-media` | [Main.cpp:21254](../juce/src/Main.cpp#L21254) |
| `--inspect-mpd-split-transitions` | [Main.cpp:21278](../juce/src/Main.cpp#L21278) |
| `--inspect-mpd-joins` | [Main.cpp:21332](../juce/src/Main.cpp#L21332) |
| `--inspect-mpd` | [Main.cpp:21339](../juce/src/Main.cpp#L21339) |

## 范围与静态体量

扫描自有 `juce/src` 非测试 `.h/.cpp/.inc`：276 个文件，143,560 行（包括注释和空行）。不含 juce/third_party、tests 和名称带 Smoke 的包含单元。

| 文件 | 行数 |
| --- | --- |
| [juce/src/Main.cpp](../juce/src/Main.cpp) | 21,529 |
| [juce/src/ProjectModel.cpp](../juce/src/ProjectModel.cpp) | 12,843 |
| [juce/src/PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) | 12,704 |
| [juce/src/MainComponent.cpp](../juce/src/MainComponent.cpp) | 8,179 |
| [juce/src/AudioEngine.cpp](../juce/src/AudioEngine.cpp) | 5,243 |
| [juce/src/OtoWaveformEditorComponent.cpp](../juce/src/OtoWaveformEditorComponent.cpp) | 3,081 |
| [juce/src/backend/UtauRenderer.cpp](../juce/src/backend/UtauRenderer.cpp) | 2,835 |
| [juce/src/PinyinTable.inc](../juce/src/PinyinTable.inc) | 2,709 |
| [juce/src/backend/NsfHifiganRenderer.cpp](../juce/src/backend/NsfHifiganRenderer.cpp) | 2,289 |
| [juce/src/NativeAutoMaterialIndex.cpp](../juce/src/NativeAutoMaterialIndex.cpp) | 2,273 |
| [juce/src/backend/McpServer.cpp](../juce/src/backend/McpServer.cpp) | 2,168 |
| [juce/src/SampleSettings.cpp](../juce/src/SampleSettings.cpp) | 2,076 |
| [juce/src/AssetManagerComponent.cpp](../juce/src/AssetManagerComponent.cpp) | 1,994 |
| [juce/src/ProjectModel.h](../juce/src/ProjectModel.h) | 1,892 |
| [juce/src/PianoRollComponent.h](../juce/src/PianoRollComponent.h) | 1,766 |

完整扫描指纹及接口条目：[interface-audit-inventory.json](interface-audit-inventory.json)。行数用于导航和识别职责集中，不是性能或质量评分。
