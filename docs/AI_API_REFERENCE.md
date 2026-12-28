# 实际接口声明清单（自动生成）

配套解读：[功能主入口与架构审计](AI_INTERFACE_ARCHITECTURE.md)。

这是源文件导航，不是承诺稳定的公共 SDK。仅枚举下列 32 个边界类的公开方法，不把 private 函数、UI 回调、纯计算辅助函数或每个第三方函数算作产品接口。重载各列一行；诊断接口单独标记。源码行号为生成时位置。

生成命令：`python -B tools/generate-interface-reference.py`，追加 `--verify-index` 只读核验。词法提取不是 C++ 编译器，不能用条目数证明所有业务路径正确；新增边界类时需更新脚本 HEADERS。

## ProjectModel（293 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `ProjectModel()` | 生命周期 | [ProjectModel.h:1284](../juce/src/ProjectModel.h#L1284) |
| `static bool projectTimingGesture(ProjectData&,const TimingGesture&,PreparedTiming&,std::uint64_t document,std::uint64_t revision, std::shared_ptr<TimingWorkspace>* workspace=nullptr)` | 业务／适配 | [ProjectModel.h:1305](../juce/src/ProjectModel.h#L1305) |
| `bool commitPreparedTiming(PreparedTiming&,const TimingGesture&)` | 业务／适配 | [ProjectModel.h:1307](../juce/src/ProjectModel.h#L1307) |
| `ProjectData snapshot() const` | 业务／适配 | [ProjectModel.h:1309](../juce/src/ProjectModel.h#L1309) |
| `SavePoint savePoint() const` | 业务／适配 | [ProjectModel.h:1318](../juce/src/ProjectModel.h#L1318) |
| `void setTrackEditorView(const juce::String&,TrackEditorView,std::uint64_t document)` | 业务／适配 | [ProjectModel.h:1319](../juce/src/ProjectModel.h#L1319) |
| `std::optional<TrackEditorView> trackEditorView(const juce::String&) const` | 业务／适配 | [ProjectModel.h:1320](../juce/src/ProjectModel.h#L1320) |
| `ProjectData persistenceSnapshot(SavePoint&,std::uint64_t& capturedRevision) const` | 业务／适配 | [ProjectModel.h:1321](../juce/src/ProjectModel.h#L1321) |
| `std::shared_ptr<const ProjectData> readSnapshot() const` | 业务／适配 | [ProjectModel.h:1322](../juce/src/ProjectModel.h#L1322) |
| `ProjectData trackListSnapshot() const` | 业务／适配 | [ProjectModel.h:1323](../juce/src/ProjectModel.h#L1323) |
| `bool onlyTrackMixSince(std::uint64_t document,std::uint64_t since) const` | 业务／适配 | [ProjectModel.h:1324](../juce/src/ProjectModel.h#L1324) |
| `std::pair<int,int> selectionCounts(const std::vector<juce::String>& ids) const` | 业务／适配 | [ProjectModel.h:1325](../juce/src/ProjectModel.h#L1325) |
| `std::optional<NativeSelection> nativeSelection(const std::vector<juce::String>& ids, const juce::String& focus,const juce::String& activeTrack,const juce::String& activeClip) const` | 业务／适配 | [ProjectModel.h:1333](../juce/src/ProjectModel.h#L1333) |
| `bool refreshNativeGain(ProjectData& view,std::uint64_t previous) const` | 业务／适配 | [ProjectModel.h:1336](../juce/src/ProjectModel.h#L1336) |
| `static bool saveSnapshot(const ProjectData&,const juce::File&,juce::String& error)` | 业务／适配 | [ProjectModel.h:1337](../juce/src/ProjectModel.h#L1337) |
| `static bool saveWithPendingTts(ProjectData&,const juce::File& file,const juce::File& pending, std::shared_ptr<class TtsMaterialMove>& published,juce::String& error)` | 业务／适配 | [ProjectModel.h:1338](../juce/src/ProjectModel.h#L1338) |
| `bool adoptTtsSave(const class TtsMaterialMove&,SavePoint&,std::uint64_t& capturedRevision)` | 业务／适配 | [ProjectModel.h:1340](../juce/src/ProjectModel.h#L1340) |
| `SelectedNoteFacts selectedNoteFacts(const std::vector<juce::String>& ids, const juce::String& currentNoteId) const` | 业务／适配 | [ProjectModel.h:1353](../juce/src/ProjectModel.h#L1353) |
| `TrackFlagContext trackFlagContext(const juce::String& trackId, UtauOutputEngine fallback) const` | 业务／适配 | [ProjectModel.h:1362](../juce/src/ProjectModel.h#L1362) |
| `std::uint64_t revisionNumber() const` | 业务／适配 | [ProjectModel.h:1364](../juce/src/ProjectModel.h#L1364) |
| `std::uint64_t documentIdentity() const` | 业务／适配 | [ProjectModel.h:1366](../juce/src/ProjectModel.h#L1366) |
| `void replace(ProjectData replacement)` | 业务／适配 | [ProjectModel.h:1367](../juce/src/ProjectModel.h#L1367) |
| `bool replaceIfCurrent(ProjectData replacement, std::uint64_t document, std::uint64_t revision)` | 业务／适配 | [ProjectModel.h:1368](../juce/src/ProjectModel.h#L1368) |
| `void resetDocument(ProjectData replacement = {})` | 业务／适配 | [ProjectModel.h:1370](../juce/src/ProjectModel.h#L1370) |
| `void clear()` | 业务／适配 | [ProjectModel.h:1371](../juce/src/ProjectModel.h#L1371) |
| `void setAssetManagerVisible(bool visible)` | 业务／适配 | [ProjectModel.h:1373](../juce/src/ProjectModel.h#L1373) |
| `bool setMaterialBrowserState(const juce::String& state,const juce::String& session)` | 业务／适配 | [ProjectModel.h:1374](../juce/src/ProjectModel.h#L1374) |
| `bool setHamoodState(const juce::String& state, juce::String& error)` | 业务／适配 | [ProjectModel.h:1375](../juce/src/ProjectModel.h#L1375) |
| `bool undo()` | 业务／适配 | [ProjectModel.h:1376](../juce/src/ProjectModel.h#L1376) |
| `bool redo()` | 业务／适配 | [ProjectModel.h:1377](../juce/src/ProjectModel.h#L1377) |
| `bool canUndo() const` | 业务／适配 | [ProjectModel.h:1378](../juce/src/ProjectModel.h#L1378) |
| `bool canRedo() const` | 业务／适配 | [ProjectModel.h:1379](../juce/src/ProjectModel.h#L1379) |
| `juce::String addAudioFile(const juce::File& file, double durationSeconds, double startSeconds = 0.0, const juce::String& targetTrackId = {}, const VoicebankOtoEntry* oto = nullptr, UtauMode otoMode = UtauMode::classic, bool readSourceAnnotations = true)` | 业务／适配 | [ProjectModel.h:1381](../juce/src/ProjectModel.h#L1381) |
| `juce::String addMaterialPronunciations( const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const std::vector<juce::String>& selectedRegionIds, double absoluteStart, const juce::String& targetTrackId, juce::String& error, const juce::String& chosenAlias = {})` | 业务／适配 | [ProjectModel.h:1394](../juce/src/ProjectModel.h#L1394) |
| `juce::String addTypedTrack(TrackType type = TrackType::hachi, const juce::String& name = {})` | 业务／适配 | [ProjectModel.h:1399](../juce/src/ProjectModel.h#L1399) |
| `juce::String addTrack(const juce::String& name, bool compose = true, bool referenceOnly = false, bool accompaniment = false, TrackType type = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1401](../juce/src/ProjectModel.h#L1401) |
| `void setTrackReferenceOnly(const juce::String& trackId, bool referenceOnly)` | 业务／适配 | [ProjectModel.h:1404](../juce/src/ProjectModel.h#L1404) |
| `bool swapReferenceTrackRoles(const juce::String& editTrackId, const juce::String& referenceTrackId, juce::String& error)` | 业务／适配 | [ProjectModel.h:1405](../juce/src/ProjectModel.h#L1405) |
| `static std::optional<bool> nativeSeparationState(const ProjectData&,const juce::String& leftId,const juce::String& rightId)` | 业务／适配 | [ProjectModel.h:1408](../juce/src/ProjectModel.h#L1408) |
| `bool setNativeSeparationHard(const juce::String& leftId, const juce::String& rightId, bool hard, juce::String& error)` | 业务／适配 | [ProjectModel.h:1409](../juce/src/ProjectModel.h#L1409) |
| `bool moveNativeSeparation(const juce::String& leftId, const juce::String& rightId, double boundarySeconds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1411](../juce/src/ProjectModel.h#L1411) |
| `bool moveNativeSeparations(const juce::String& leftId, const juce::String& rightId, double deltaSeconds, const std::vector<juce::String>& selectedNoteIds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1413](../juce/src/ProjectModel.h#L1413) |
| `std::size_t captureScoreBaseline(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1424](../juce/src/ProjectModel.h#L1424) |
| `bool restoreNotesToScoreBaseline(const std::vector<juce::String>& noteIds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1430](../juce/src/ProjectModel.h#L1430) |
| `bool setTrackReference(const juce::String& tunedTrackId,const juce::String& referenceTrackId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1435](../juce/src/ProjectModel.h#L1435) |
| `bool layerImportedScore(const std::vector<juce::String>& previousIds, std::vector<juce::String>& tuningIds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1441](../juce/src/ProjectModel.h#L1441) |
| `juce::String createScoreReferenceLayers(const juce::String& referenceTrackId, const juce::String& tuningName, juce::String& error)` | 业务／适配 | [ProjectModel.h:1443](../juce/src/ProjectModel.h#L1443) |
| `bool captureTuningFragment(const juce::String& trackId, const std::vector<juce::String>& noteIds, ProjectData& fragment, juce::StringArray& sourceFiles, juce::StringArray& sourceAudios, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1458](../juce/src/ProjectModel.h#L1458) |
| `juce::String applyTuningFragment(const ProjectData& fragment, const juce::String& trackId, double atSeconds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1461](../juce/src/ProjectModel.h#L1461) |
| `juce::String appendScoreReferenceCopy(const TrackData& sourceTrack, const juce::String& tuningTrackId, const juce::String& referenceName, juce::String& error)` | 业务／适配 | [ProjectModel.h:1463](../juce/src/ProjectModel.h#L1463) |
| `static juce::String scoreReferenceTargetId(const TrackData& tuning, const NoteData& referenceNote)` | 业务／适配 | [ProjectModel.h:1465](../juce/src/ProjectModel.h#L1465) |
| `const TrackData* scoreReferenceFor(const ProjectData&, const juce::String& tuningTrackId) const` | 业务／适配 | [ProjectModel.h:1467](../juce/src/ProjectModel.h#L1467) |
| `static bool projectScoreReferenceTargets(ProjectData& data, juce::String& trackId, std::vector<juce::String>& noteIds, juce::String& error)` | 业务／适配 | [ProjectModel.h:1472](../juce/src/ProjectModel.h#L1472) |
| `juce::String materializeScoreReferenceNote(const juce::String& referenceNoteId, juce::String& tuningTrackId, juce::String& error)` | 业务／适配 | [ProjectModel.h:1474](../juce/src/ProjectModel.h#L1474) |
| `void setTrackName(const juce::String& trackId, const juce::String& name)` | 业务／适配 | [ProjectModel.h:1476](../juce/src/ProjectModel.h#L1476) |
| `bool setClipNotesIfEmpty(const juce::String& clipId, std::vector<NoteData> notes)` | 业务／适配 | [ProjectModel.h:1477](../juce/src/ProjectModel.h#L1477) |
| `std::size_t markNativeUnpitchedRegions(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1478](../juce/src/ProjectModel.h#L1478) |
| `bool setNativeTrimSourceAnalysis(const juce::File& file, const std::vector<NoteData>& sourceNotes, const juce::String& expectedSourceFingerprint = {}, std::uint64_t expectedDocument = 0)` | 业务／适配 | [ProjectModel.h:1479](../juce/src/ProjectModel.h#L1479) |
| `bool restorePendingTrimAnalysis(const juce::File&,const juce::String& fingerprint,std::uint64_t document)` | 业务／适配 | [ProjectModel.h:1482](../juce/src/ProjectModel.h#L1482) |
| `bool setClipAudioAnalysis(const juce::String& clipId, std::vector<NoteData> notes, const ClipData& importedClip = ClipData{}, std::uint64_t expectedDocument = 0)` | 业务／适配 | [ProjectModel.h:1483](../juce/src/ProjectModel.h#L1483) |
| `bool addMidiFile(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1485](../juce/src/ProjectModel.h#L1485) |
| `static std::vector<MidiTrackChoice> midiTrackChoices(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:1495](../juce/src/ProjectModel.h#L1495) |
| `juce::String addMidiTrack(const juce::File& file, int trackIndex, juce::String& error)` | 业务／适配 | [ProjectModel.h:1502](../juce/src/ProjectModel.h#L1502) |
| `static bool writeMidiFile(const ProjectData& data, const juce::File& file, juce::String& error, const juce::String& trackId = {}, bool includeMuted = false)` | 业务／适配 | [ProjectModel.h:1510](../juce/src/ProjectModel.h#L1510) |
| `bool addUstFile(const juce::File& file, juce::String& error, juce::StringArray& warnings, UstImportMode mode = UstImportMode::addTrack, juce::String* importedTrackId = nullptr, int encoding = 0, TrackType destinationType = TrackType::hachi)` | 业务／适配 | [ProjectModel.h:1528](../juce/src/ProjectModel.h#L1528) |
| `bool exportUst(const juce::File& file, const juce::String& trackId, juce::String& error, juce::StringArray& warnings, int encoding = 0) const` | 业务／适配 | [ProjectModel.h:1533](../juce/src/ProjectModel.h#L1533) |
| `void setTempo(double bpm, int numerator, int denominator = 4)` | 业务／适配 | [ProjectModel.h:1535](../juce/src/ProjectModel.h#L1535) |
| `void setTempoChange(double quarterPosition, double bpm, bool synchronizeNotes = true)` | 业务／适配 | [ProjectModel.h:1538](../juce/src/ProjectModel.h#L1538) |
| `juce::int64 contentFingerprint() const` | 业务／适配 | [ProjectModel.h:1542](../juce/src/ProjectModel.h#L1542) |
| `static juce::String canonicalStateFingerprint(const ProjectData&)` | 业务／适配 | [ProjectModel.h:1545](../juce/src/ProjectModel.h#L1545) |
| `static juce::String registrationMusicSourceFingerprint(const ProjectData&)` | 业务／适配 | [ProjectModel.h:1547](../juce/src/ProjectModel.h#L1547) |
| `bool adoptRegisteredMaterialBindings(std::uint64_t expectedRevision, const juce::String& expectedFingerprint, const std::vector<ProjectMaterialRegistrationOwnerBinding>& owners, const std::vector<ProjectMaterialRegistrationNoteBinding>& notes, juce::String& error)` | 业务／适配 | [ProjectModel.h:1548](../juce/src/ProjectModel.h#L1548) |
| `void setGridDivision(const juce::String& division)` | 业务／适配 | [ProjectModel.h:1553](../juce/src/ProjectModel.h#L1553) |
| `void setNoteEditDivision(int division)` | 业务／适配 | [ProjectModel.h:1554](../juce/src/ProjectModel.h#L1554) |
| `void setBaseScale(const juce::String& scale)` | 业务／适配 | [ProjectModel.h:1555](../juce/src/ProjectModel.h#L1555) |
| `void setTrackCompose(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1556](../juce/src/ProjectModel.h#L1556) |
| `void setTrackMuted(const juce::String& trackId, bool muted)` | 业务／适配 | [ProjectModel.h:1557](../juce/src/ProjectModel.h#L1557) |
| `bool applyTrackMix(const juce::String& trackId,std::uint64_t expectedRevision, std::optional<bool> muted,std::optional<bool> solo,std::optional<float> volume,std::optional<float> pan)` | 业务／适配 | [ProjectModel.h:1558](../juce/src/ProjectModel.h#L1558) |
| `void setTrackSolo(const juce::String& trackId, bool solo)` | 业务／适配 | [ProjectModel.h:1560](../juce/src/ProjectModel.h#L1560) |
| `void setTrackVolume(const juce::String& trackId, float volume)` | 业务／适配 | [ProjectModel.h:1561](../juce/src/ProjectModel.h#L1561) |
| `void setClipGainEnvelope(const juce::String& clipId, std::vector<GainEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1562](../juce/src/ProjectModel.h#L1562) |
| `void setTrackPan(const juce::String& trackId, float pan)` | 业务／适配 | [ProjectModel.h:1563](../juce/src/ProjectModel.h#L1563) |
| `void setTrackSmoothOverlaps(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1564](../juce/src/ProjectModel.h#L1564) |
| `void setTrackNormalizeVolume(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1565](../juce/src/ProjectModel.h#L1565) |
| `void setTrackNsfSmoothPitchTransitions(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1566](../juce/src/ProjectModel.h#L1566) |
| `void setTrackNsfNoiseProtection(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1567](../juce/src/ProjectModel.h#L1567) |
| `void setTrackNsfHnsepEnabled(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1568](../juce/src/ProjectModel.h#L1568) |
| `void setTrackVoicebankDirectory(const juce::String& trackId, const juce::File& directory)` | 业务／适配 | [ProjectModel.h:1569](../juce/src/ProjectModel.h#L1569) |
| `void setTrackUtauConsonantVelocity(const juce::String& trackId, int velocity)` | 业务／适配 | [ProjectModel.h:1571](../juce/src/ProjectModel.h#L1571) |
| `void setTrackUtauGlobalFlags(const juce::String& trackId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1572](../juce/src/ProjectModel.h#L1572) |
| `void setTrackPianoPreview(const juce::String& trackId,bool enabled)` | 业务／适配 | [ProjectModel.h:1573](../juce/src/ProjectModel.h#L1573) |
| `void setUtauMode(UtauMode mode)` | 业务／适配 | [ProjectModel.h:1574](../juce/src/ProjectModel.h#L1574) |
| `void setTrackUtauMode(const juce::String& trackId, UtauMode mode)` | 业务／适配 | [ProjectModel.h:1575](../juce/src/ProjectModel.h#L1575) |
| `void setTrackEditingType(const juce::String& trackId,TrackType type, std::optional<PitchAlgorithm> algorithm={},std::optional<UtauMode> mode={},bool preserveScore=false)` | 业务／适配 | [ProjectModel.h:1576](../juce/src/ProjectModel.h#L1576) |
| `void setTrackChineseCvvc(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1578](../juce/src/ProjectModel.h#L1578) |
| `void setTrackCvvcCurveCrossfade(const juce::String& trackId, bool curved)` | 业务／适配 | [ProjectModel.h:1579](../juce/src/ProjectModel.h#L1579) |
| `void setTrackOutputEngine(const juce::String& trackId, UtauOutputEngine engine, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 业务／适配 | [ProjectModel.h:1580](../juce/src/ProjectModel.h#L1580) |
| `void setNotesVibrato(const std::vector<juce::String>& noteIds, const NoteData& parameters, bool enabled, std::optional<bool> realLine = std::nullopt)` | 业务／适配 | [ProjectModel.h:1582](../juce/src/ProjectModel.h#L1582) |
| `void setNotesVibratoRealLine(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1585](../juce/src/ProjectModel.h#L1585) |
| `bool bakeNoteVibratoIntoPitch(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1589](../juce/src/ProjectModel.h#L1589) |
| `void setNotesUtauSplice(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1590](../juce/src/ProjectModel.h#L1590) |
| `bool setPointCurves(std::vector<PointCurveEdit> edits, std::uint64_t expectedRevision, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1624](../juce/src/ProjectModel.h#L1624) |
| `bool previewPointCurves(const std::vector<PointCurveEdit>& edits, std::uint64_t expectedRevision, PointCurvePlanPreview&, juce::String& error,bool paintOnly=false, PointCurvePlanPreview* spare=nullptr) const` | 业务／适配 | [ProjectModel.h:1626](../juce/src/ProjectModel.h#L1626) |
| `bool resetCvvcBoundaries(const std::vector<juce::String>& noteIds, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1630](../juce/src/ProjectModel.h#L1630) |
| `bool setCvvcBoundary(const juce::String& noteId, int rightPart, double position, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1631](../juce/src/ProjectModel.h#L1631) |
| `bool setCvvcEnvelopes(std::vector<CvvcEnvelopeEdit>, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1632](../juce/src/ProjectModel.h#L1632) |
| `bool setCvvcEnvelope(const juce::String& noteId, int part, const juce::String& flag, backend::CvvcEnvelopeCurve points, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1633](../juce/src/ProjectModel.h#L1633) |
| `void setNotesUtauFlagCurveEnabled(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1635](../juce/src/ProjectModel.h#L1635) |
| `bool resetNotesUtauFlagCurves(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1642](../juce/src/ProjectModel.h#L1642) |
| `bool resetNotesUtauFlagCurve(const std::vector<juce::String>& noteIds, const juce::String& flag)` | 业务／适配 | [ProjectModel.h:1644](../juce/src/ProjectModel.h#L1644) |
| `bool setNoteUtauFlagCurves(const juce::String& flag, const std::map<juce::String, std::vector<FlagCurvePoint>>& edits, std::optional<std::uint64_t> expectedRevision = std::nullopt, bool enabledOnly = true)` | 业务／适配 | [ProjectModel.h:1648](../juce/src/ProjectModel.h#L1648) |
| `bool setNoteUtauFlagCurve(const juce::String& noteId, const juce::String& flag, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1651](../juce/src/ProjectModel.h#L1651) |
| `void setNotesRegionFlags(const std::vector<juce::String>& noteIds, bool split, const juce::String& first, const juce::String& second, const juce::String& third, const juce::String& fourth)` | 业务／适配 | [ProjectModel.h:1653](../juce/src/ProjectModel.h#L1653) |
| `void setNotesUtauJieSplitCleared(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1657](../juce/src/ProjectModel.h#L1657) |
| `void setNotesUtauJieSplit(const std::vector<juce::String>& noteIds, double first, double second, double third)` | 业务／适配 | [ProjectModel.h:1658](../juce/src/ProjectModel.h#L1658) |
| `void clearNotesUtauJieSplit(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1660](../juce/src/ProjectModel.h#L1660) |
| `void setTrackPitchAlgorithm(const juce::String& trackId, PitchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1661](../juce/src/ProjectModel.h#L1661) |
| `void setTrackStretchAlgorithm(const juce::String& trackId, StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1662](../juce/src/ProjectModel.h#L1662) |
| `void setPitchAlgorithm(PitchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1663](../juce/src/ProjectModel.h#L1663) |
| `void setStretchAlgorithm(StretchAlgorithm algorithm)` | 业务／适配 | [ProjectModel.h:1664](../juce/src/ProjectModel.h#L1664) |
| `void setTrackRenderOrder(const juce::String& trackId, RenderOrder order, std::optional<bool> mergeContiguous = {})` | 业务／适配 | [ProjectModel.h:1665](../juce/src/ProjectModel.h#L1665) |
| `void setTrackMld5UseNativeGrid(const juce::String& trackId, bool useNativeGrid)` | 业务／适配 | [ProjectModel.h:1667](../juce/src/ProjectModel.h#L1667) |
| `void setRenderOrder(RenderOrder order)` | 业务／适配 | [ProjectModel.h:1668](../juce/src/ProjectModel.h#L1668) |
| `void moveClip(const juce::String& clipId, double startSeconds)` | 业务／适配 | [ProjectModel.h:1669](../juce/src/ProjectModel.h#L1669) |
| `bool canSplitClip(const juce::String& clipId, double absoluteSeconds) const` | 业务／适配 | [ProjectModel.h:1670](../juce/src/ProjectModel.h#L1670) |
| `juce::String splitClip(const juce::String& clipId, double absoluteSeconds)` | 业务／适配 | [ProjectModel.h:1673](../juce/src/ProjectModel.h#L1673) |
| `juce::String duplicateClip(const juce::String& clipId, double startSeconds = -1.0, const juce::String& targetTrackId = {}, std::map<juce::String,juce::String>* copiedIds=nullptr)` | 业务／适配 | [ProjectModel.h:1674](../juce/src/ProjectModel.h#L1674) |
| `std::vector<juce::String> duplicateClips(const std::vector<juce::String>&,double,const juce::String&, std::map<juce::String,juce::String>&)` | 业务／适配 | [ProjectModel.h:1678](../juce/src/ProjectModel.h#L1678) |
| `void resizeClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1680](../juce/src/ProjectModel.h#L1680) |
| `bool trimClip(const juce::String& clipId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1682](../juce/src/ProjectModel.h#L1682) |
| `bool setClipEditableLength(const juce::String&,double,std::optional<ClipOutputDraft> output={}, std::optional<std::uint64_t> expectedRevision={})` | 业务／适配 | [ProjectModel.h:1684](../juce/src/ProjectModel.h#L1684) |
| `void setClipGain(const juce::String& clipId, float gain)` | 业务／适配 | [ProjectModel.h:1686](../juce/src/ProjectModel.h#L1686) |
| `void setClipFades(const juce::String& clipId, double fadeInSeconds, double fadeOutSeconds)` | 业务／适配 | [ProjectModel.h:1687](../juce/src/ProjectModel.h#L1687) |
| `void setClipMuted(const juce::String& clipId, bool muted)` | 业务／适配 | [ProjectModel.h:1689](../juce/src/ProjectModel.h#L1689) |
| `void setClipNoteHints(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1690](../juce/src/ProjectModel.h#L1690) |
| `void setClipNormalDisplay(const juce::String& clipId, bool enabled)` | 业务／适配 | [ProjectModel.h:1691](../juce/src/ProjectModel.h#L1691) |
| `void removeClip(const juce::String& clipId)` | 业务／适配 | [ProjectModel.h:1692](../juce/src/ProjectModel.h#L1692) |
| `void removeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1693](../juce/src/ProjectModel.h#L1693) |
| `bool canMergeClips(const std::vector<juce::String>& clipIds) const` | 业务／适配 | [ProjectModel.h:1694](../juce/src/ProjectModel.h#L1694) |
| `juce::String mergeClips(const std::vector<juce::String>& clipIds)` | 业务／适配 | [ProjectModel.h:1695](../juce/src/ProjectModel.h#L1695) |
| `void moveClips(const std::vector<juce::String>& clipIds, double deltaSeconds, int trackDelta = 0)` | 业务／适配 | [ProjectModel.h:1696](../juce/src/ProjectModel.h#L1696) |
| `bool removeTrack(const juce::String& trackId,std::optional<std::uint64_t> expectedRevision={})` | 业务／适配 | [ProjectModel.h:1697](../juce/src/ProjectModel.h#L1697) |
| `bool moveTrackBefore(const juce::String& id,const juce::String& before,std::optional<std::uint64_t> expectedRevision={})` | 业务／适配 | [ProjectModel.h:1698](../juce/src/ProjectModel.h#L1698) |
| `juce::String duplicateTrack(const juce::String& trackId, std::map<juce::String,juce::String>* copiedIds=nullptr,juce::String* error=nullptr)` | 业务／适配 | [ProjectModel.h:1699](../juce/src/ProjectModel.h#L1699) |
| `void transposeNote(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1701](../juce/src/ProjectModel.h#L1701) |
| `void transposeNotes(const std::vector<juce::String>& noteIds, float semitones)` | 业务／适配 | [ProjectModel.h:1702](../juce/src/ProjectModel.h#L1702) |
| `void quantizeNativeNotesToSemitones(const std::vector<juce::String>& noteIds, bool keepFineOffset = false)` | 业务／适配 | [ProjectModel.h:1703](../juce/src/ProjectModel.h#L1703) |
| `bool setPitchGrid(PitchGrid grid)` | 业务／适配 | [ProjectModel.h:1706](../juce/src/ProjectModel.h#L1706) |
| `PitchGrid currentPitchGrid() const` | 业务／适配 | [ProjectModel.h:1707](../juce/src/ProjectModel.h#L1707) |
| `double currentReferencePitchHz() const` | 业务／适配 | [ProjectModel.h:1708](../juce/src/ProjectModel.h#L1708) |
| `bool setReferencePitchHz(double hz)` | 业务／适配 | [ProjectModel.h:1709](../juce/src/ProjectModel.h#L1709) |
| `void updateNotePitchCentres(const std::vector<juce::String>& noteIds, const std::function<std::optional<float>(const TrackData&, const NoteData&)>& target)` | 业务／适配 | [ProjectModel.h:1710](../juce/src/ProjectModel.h#L1710) |
| `bool moveUtauNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1715](../juce/src/ProjectModel.h#L1715) |
| `bool moveNativeNotes(const std::vector<juce::String>& noteIds, double deltaSeconds, float semitones, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1719](../juce/src/ProjectModel.h#L1719) |
| `bool setNativeNoteTransition(const juce::String& noteId,std::optional<double> middleSourceSeconds,juce::String& error)` | 业务／适配 | [ProjectModel.h:1723](../juce/src/ProjectModel.h#L1723) |
| `bool trimNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1724](../juce/src/ProjectModel.h#L1724) |
| `bool resizeNativeNoteEdge(const juce::String& noteId, double deltaSeconds, bool leftEdge)` | 业务／适配 | [ProjectModel.h:1725](../juce/src/ProjectModel.h#L1725) |
| `bool stretchNativeNoteBoundary(const juce::String& leftId,const juce::String& rightId, double deltaSeconds,std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1726](../juce/src/ProjectModel.h#L1726) |
| `bool scaleNativeNotes(const std::vector<juce::String>& ids,const juce::String& handle, double deltaSeconds,std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1728](../juce/src/ProjectModel.h#L1728) |
| `bool alignNotePreutteranceToGrid(const juce::String& noteId, double quarterStep, juce::String& error)` | 业务／适配 | [ProjectModel.h:1732](../juce/src/ProjectModel.h#L1732) |
| `void setNotesMidi(const std::vector<juce::String>& noteIds, float midiNote)` | 业务／适配 | [ProjectModel.h:1733](../juce/src/ProjectModel.h#L1733) |
| `void averageNotesMidi(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1734](../juce/src/ProjectModel.h#L1734) |
| `void quantizeNotesMidi(const std::vector<juce::String>& noteIds, float stepSemitones = 1.0f)` | 业务／适配 | [ProjectModel.h:1735](../juce/src/ProjectModel.h#L1735) |
| `std::vector<juce::String> notesOverlapping( const juce::String& clipId, double fromSeconds, double toSeconds) const` | 业务／适配 | [ProjectModel.h:1739](../juce/src/ProjectModel.h#L1739) |
| `std::vector<juce::String> insertNotes( const juce::String& clipId, const std::vector<NoteData>& noteTemplates, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1741](../juce/src/ProjectModel.h#L1741) |
| `bool cutNativeAudioNotes(const std::vector<juce::String>& ids,std::uint64_t document,std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1744](../juce/src/ProjectModel.h#L1744) |
| `std::vector<juce::String> insertNativeAudioClips( const juce::String& trackId, const std::vector<ClipData>& templates, const std::vector<NativeConnection>& connections, double atSeconds, std::vector<NativeVirtualGroup> groups={},std::vector<NativeLogicalTransition> transitions={})` | 业务／适配 | [ProjectModel.h:1745](../juce/src/ProjectModel.h#L1745) |
| `std::vector<juce::String> duplicateNotes( const std::vector<juce::String>& noteIds, const juce::String& targetClipId, double absoluteStartSeconds)` | 业务／适配 | [ProjectModel.h:1749](../juce/src/ProjectModel.h#L1749) |
| `void resizeNote(const juce::String& noteId, double newStart, double newDuration)` | 业务／适配 | [ProjectModel.h:1752](../juce/src/ProjectModel.h#L1752) |
| `juce::String splitNote(const juce::String& noteId, double localSeconds)` | 业务／适配 | [ProjectModel.h:1753](../juce/src/ProjectModel.h#L1753) |
| `std::vector<juce::String> splitNativeNotesAt( const std::vector<juce::String>& noteIds, double absoluteSeconds)` | 业务／适配 | [ProjectModel.h:1755](../juce/src/ProjectModel.h#L1755) |
| `std::vector<juce::String> separateNotesAsTrills( const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1757](../juce/src/ProjectModel.h#L1757) |
| `juce::String mergeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1759](../juce/src/ProjectModel.h#L1759) |
| `bool canJoinNativeNotes(const juce::String&,const juce::String&) const` | 业务／适配 | [ProjectModel.h:1760](../juce/src/ProjectModel.h#L1760) |
| `juce::String joinNativeNotes(const juce::String&,const juce::String&)` | 业务／适配 | [ProjectModel.h:1761](../juce/src/ProjectModel.h#L1761) |
| `std::vector<juce::String> removeNativeSeparations( const juce::String& leftId, const juce::String& rightId, const std::vector<juce::String>& selectedNoteIds)` | 业务／适配 | [ProjectModel.h:1763](../juce/src/ProjectModel.h#L1763) |
| `void setNotesConnection(const std::vector<juce::String>& noteIds, bool enabled)` | 业务／适配 | [ProjectModel.h:1768](../juce/src/ProjectModel.h#L1768) |
| `bool setNotesPortamento(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error, double durationSeconds = 0.1)` | 业务／适配 | [ProjectModel.h:1771](../juce/src/ProjectModel.h#L1771) |
| `bool forceNativeConnection(const std::vector<juce::String>& noteIds, bool enabled, juce::String& error, double durationSeconds = 0.1)` | 业务／适配 | [ProjectModel.h:1776](../juce/src/ProjectModel.h#L1776) |
| `bool setConnectionPitchCurve(const juce::String& connectionId, std::vector<PitchCurveEditPoint> absolutePoints, juce::String& error)` | 业务／适配 | [ProjectModel.h:1782](../juce/src/ProjectModel.h#L1782) |
| `bool setConnectionPitchPoint(const juce::String& connectionId, int pointIndex, PitchCurveEditPoint absolutePoint, juce::String& error)` | 业务／适配 | [ProjectModel.h:1784](../juce/src/ProjectModel.h#L1784) |
| `juce::String createNativeVirtualConnection(const std::vector<juce::String>& orderedNoteIds, bool automaticPitch,juce::String& error,double durationSeconds=.1,bool automaticallyCreated=false, const NativeSplitTransitionEvidence* splitTransition=nullptr,bool sharedPitch=false)` | 业务／适配 | [ProjectModel.h:1788](../juce/src/ProjectModel.h#L1788) |
| `bool setNativeVirtualConnectionForNotes(const std::vector<juce::String>& noteIds,bool enabled, bool automaticPitch,juce::String& error,double durationSeconds=.1,bool automaticallyCreated=false, const NativeSplitTransitionEvidence* splitTransition=nullptr,bool sharedPitch=false)` | 业务／适配 | [ProjectModel.h:1793](../juce/src/ProjectModel.h#L1793) |
| `bool setNativeVirtualConnectionEnabled(const juce::String& groupId,bool enabled,juce::String& error)` | 业务／适配 | [ProjectModel.h:1796](../juce/src/ProjectModel.h#L1796) |
| `bool setNativeVirtualMovementCoupled(const juce::String& groupId,bool coupled,juce::String& error)` | 业务／适配 | [ProjectModel.h:1797](../juce/src/ProjectModel.h#L1797) |
| `bool removeNativeVirtualConnection(const juce::String& groupId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1798](../juce/src/ProjectModel.h#L1798) |
| `bool setNativeVirtualPitchCurve(const juce::String& groupId, const std::vector<PitchCurveEditPoint>& absolutePoints,juce::String& error)` | 业务／适配 | [ProjectModel.h:1799](../juce/src/ProjectModel.h#L1799) |
| `bool generateNativeVirtualPitch(const juce::String& groupId,juce::String& error, bool replaceExplicitControls=false,juce::String* diagnostic=nullptr, double automaticGlideAmplitude=1.0)` | 业务／适配 | [ProjectModel.h:1804](../juce/src/ProjectModel.h#L1804) |
| `bool resetNativeVirtualPitchCurve(const juce::String& groupId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1807](../juce/src/ProjectModel.h#L1807) |
| `bool setNativeVirtualHandoverWindow(const juce::String& groupId,const juce::String& leftNoteId, const juce::String& rightNoteId,double absoluteFrom,double absoluteTo,juce::String& error)` | 业务／适配 | [ProjectModel.h:1808](../juce/src/ProjectModel.h#L1808) |
| `bool resetNativeVirtualHandoverWindow(const juce::String& groupId,const juce::String& leftNoteId, const juce::String& rightNoteId,juce::String& error)` | 业务／适配 | [ProjectModel.h:1810](../juce/src/ProjectModel.h#L1810) |
| `juce::String mergeMelodyneConsonant(const NativeConsonantMergeEvidence&,juce::String& error)` | 业务／适配 | [ProjectModel.h:1812](../juce/src/ProjectModel.h#L1812) |
| `bool restoreMelodyneConsonant(const juce::String& mergedNoteId,bool discardMergedEdits,juce::String& error)` | 业务／适配 | [ProjectModel.h:1813](../juce/src/ProjectModel.h#L1813) |
| `bool disconnectNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1814](../juce/src/ProjectModel.h#L1814) |
| `bool linkNativeAudio(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1815](../juce/src/ProjectModel.h#L1815) |
| `bool setNativeAudioOverlap(const juce::String& trackId, bool enabled)` | 业务／适配 | [ProjectModel.h:1816](../juce/src/ProjectModel.h#L1816) |
| `juce::String insertPrefixNote(const juce::String& noteId, double targetOverlapSeconds)` | 业务／适配 | [ProjectModel.h:1821](../juce/src/ProjectModel.h#L1821) |
| `void setNoteModulation(const juce::String& noteId, float modulation)` | 业务／适配 | [ProjectModel.h:1823](../juce/src/ProjectModel.h#L1823) |
| `bool canSetNotesModulation(const std::vector<juce::String>& noteIds, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1824](../juce/src/ProjectModel.h#L1824) |
| `bool setNotesModulation(const std::vector<juce::String>& noteIds, float modulation, std::uint64_t expectedRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1825](../juce/src/ProjectModel.h#L1825) |
| `void setNoteDrift(const juce::String& noteId, float drift)` | 业务／适配 | [ProjectModel.h:1827](../juce/src/ProjectModel.h#L1827) |
| `bool canSetNotesDrift(const std::vector<juce::String>& noteIds, juce::String& error) const` | 业务／适配 | [ProjectModel.h:1830](../juce/src/ProjectModel.h#L1830) |
| `bool setNotesDrift(const std::vector<juce::String>& noteIds, float drift, std::uint64_t expectedRevision, juce::String& error, bool requireEditableSource = true)` | 业务／适配 | [ProjectModel.h:1831](../juce/src/ProjectModel.h#L1831) |
| `bool setNoteBodyResidualScale(const juce::String& id, float value, juce::String& error)` | 业务／适配 | [ProjectModel.h:1834](../juce/src/ProjectModel.h#L1834) |
| `bool applyNativeTuning(const std::vector<NativeTuningPatch>&,std::uint64_t document, std::uint64_t expectedRevision,bool preview,juce::String& error)` | 业务／适配 | [ProjectModel.h:1840](../juce/src/ProjectModel.h#L1840) |
| `void setNoteTension(const juce::String& noteId, float tension)` | 业务／适配 | [ProjectModel.h:1842](../juce/src/ProjectModel.h#L1842) |
| `void setNoteBreath(const juce::String& noteId, float breath)` | 业务／适配 | [ProjectModel.h:1843](../juce/src/ProjectModel.h#L1843) |
| `void setNoteFormant(const juce::String& noteId, float semitones)` | 业务／适配 | [ProjectModel.h:1844](../juce/src/ProjectModel.h#L1844) |
| `bool editWcsLane(const juce::String& trackId,const std::vector<juce::String>& ids,const backend::WcsLane& lane,std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1845](../juce/src/ProjectModel.h#L1845) |
| `bool editWcsSelection(const juce::String& trackId,const std::vector<juce::String>& ids, const std::optional<backend::WcsLane>& lane,bool continuous,int kernelChoice,std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1846](../juce/src/ProjectModel.h#L1846) |
| `bool editNoteFormants(const std::vector<juce::String>& ids, float semitones, bool relative, std::optional<std::uint64_t> expectedRevision = {})` | 业务／适配 | [ProjectModel.h:1848](../juce/src/ProjectModel.h#L1848) |
| `void setNoteGain(const juce::String& noteId, float gain)` | 业务／适配 | [ProjectModel.h:1850](../juce/src/ProjectModel.h#L1850) |
| `bool setNoteGains(const std::map<juce::String,float>&,std::optional<std::uint64_t> expectedRevision={})` | 业务／适配 | [ProjectModel.h:1851](../juce/src/ProjectModel.h#L1851) |
| `bool toggleNativeNoteAmplitudeMute(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:1852](../juce/src/ProjectModel.h#L1852) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode)` | 业务／适配 | [ProjectModel.h:1853](../juce/src/ProjectModel.h#L1853) |
| `bool setNotesNativeEnvelope(const std::vector<juce::String>& noteIds, const backend::NativeEnvelopeSettings& settings)` | 业务／适配 | [ProjectModel.h:1854](../juce/src/ProjectModel.h#L1854) |
| `bool setNotesTailFade(const std::vector<juce::String>& noteIds, int mode, const backend::TailFadeSettings& settings)` | 业务／适配 | [ProjectModel.h:1855](../juce/src/ProjectModel.h#L1855) |
| `void setNotesAmplitudeEnvelopeBase(const std::vector<juce::String>& noteIds, float basePercent)` | 业务／适配 | [ProjectModel.h:1857](../juce/src/ProjectModel.h#L1857) |
| `bool editTimeHandle(const juce::String& id,double from,double to,bool release,std::uint64_t expected,juce::String& error,bool restore=false)` | 业务／适配 | [ProjectModel.h:1860](../juce/src/ProjectModel.h#L1860) |
| `bool editTimeHandles(std::vector<std::pair<juce::String,double>> pins,double delta,bool restore,std::uint64_t expected,juce::String& error)` | 业务／适配 | [ProjectModel.h:1861](../juce/src/ProjectModel.h#L1861) |
| `void setNoteAttack(const juce::String& noteId, double consonantSeconds, float attackSpeed)` | 业务／适配 | [ProjectModel.h:1862](../juce/src/ProjectModel.h#L1862) |
| `void setNoteAttackSpeed(const juce::String& noteId, float attackSpeed)` | 业务／适配 | [ProjectModel.h:1863](../juce/src/ProjectModel.h#L1863) |
| `void setNoteLabel(const juce::String& noteId, const juce::String& label)` | 业务／适配 | [ProjectModel.h:1864](../juce/src/ProjectModel.h#L1864) |
| `int convertTrackLyricsToPinyin(const juce::String& trackId)` | 业务／适配 | [ProjectModel.h:1868](../juce/src/ProjectModel.h#L1868) |
| `void setNoteLabels(const std::vector<std::pair<juce::String, juce::String>>& labels)` | 业务／适配 | [ProjectModel.h:1872](../juce/src/ProjectModel.h#L1872) |
| `void setNoteUtauFlags(const juce::String& noteId, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1876](../juce/src/ProjectModel.h#L1876) |
| `void setNotesUtauFlags(const std::vector<juce::String>& noteIds, const juce::String& flags)` | 业务／适配 | [ProjectModel.h:1877](../juce/src/ProjectModel.h#L1877) |
| `bool setNotesUtauConsonantVelocity(const std::vector<juce::String>& noteIds, int velocity, juce::String* error = nullptr)` | 业务／适配 | [ProjectModel.h:1880](../juce/src/ProjectModel.h#L1880) |
| `void setNoteUtauOto(const juce::String& noteId, const backend::UtauOtoOverride& oto)` | 业务／适配 | [ProjectModel.h:1907](../juce/src/ProjectModel.h#L1907) |
| `bool setNoteUtauOtoChecked(const juce::String& noteId, std::uint64_t expectedRevision, const backend::UtauOtoOverride& value, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:1910](../juce/src/ProjectModel.h#L1910) |
| `void clearNotesUtauOto(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:1915](../juce/src/ProjectModel.h#L1915) |
| `void setNotesUtauStp(const std::vector<juce::String>& noteIds, double seconds)` | 业务／适配 | [ProjectModel.h:1917](../juce/src/ProjectModel.h#L1917) |
| `void setNoteUtauTimingOverrides(const juce::String& noteId, bool enabled, double preutteranceSeconds, double overlapSeconds)` | 业务／适配 | [ProjectModel.h:1918](../juce/src/ProjectModel.h#L1918) |
| `void setNoteRobustPitchCurve(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:1921](../juce/src/ProjectModel.h#L1921) |
| `bool rememberDiffSingerParameters(const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1922](../juce/src/ProjectModel.h#L1922) |
| `bool applyDiffSingerParameters(std::uint64_t expectedRevision, const std::map<juce::String, std::vector<FlagCurve>>& curves)` | 业务／适配 | [ProjectModel.h:1923](../juce/src/ProjectModel.h#L1923) |
| `bool setDiffSingerParameterCurve(const juce::String& id, const juce::String& key, std::vector<FlagCurvePoint> points)` | 业务／适配 | [ProjectModel.h:1925](../juce/src/ProjectModel.h#L1925) |
| `bool setDiffSingerPitchOffset(const juce::String& noteId, std::vector<PitchCurveEditPoint> points)` | 业务／适配 | [ProjectModel.h:1927](../juce/src/ProjectModel.h#L1927) |
| `bool setNotePitchCurve(const juce::String& noteId, std::vector<PitchCurveEditPoint> points, bool storeControlPoints = false, bool authorPitchSupport = false, bool userAuthored = false)` | 业务／适配 | [ProjectModel.h:1929](../juce/src/ProjectModel.h#L1929) |
| `bool applyDiffSingerTiming(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, juce::String>>& timings)` | 业务／适配 | [ProjectModel.h:1933](../juce/src/ProjectModel.h#L1933) |
| `bool applyDiffSingerPronunciation(std::uint64_t expectedRevision, const juce::String& trackId, const std::vector<std::pair<juce::String, juce::String>>& readings, const juce::String& dictionary)` | 业务／适配 | [ProjectModel.h:1935](../juce/src/ProjectModel.h#L1935) |
| `bool restoreDiffSingerPitchPoint(std::uint64_t expectedRevision, const juce::String& noteId, const std::vector<PitchCurveEditPoint>& displayedPoints, int index)` | 业务／适配 | [ProjectModel.h:1937](../juce/src/ProjectModel.h#L1937) |
| `bool applyDiffSingerPitch(std::uint64_t expectedRevision, const std::vector<std::pair<juce::String, std::vector<PitchCurveEditPoint>>>& curves, bool preserveOutsideNoteHandles = false)` | 业务／适配 | [ProjectModel.h:1939](../juce/src/ProjectModel.h#L1939) |
| `void setDiffSingerOptions(const juce::String& trackId, const juce::String& language, const juce::String& speaker)` | 业务／适配 | [ProjectModel.h:1942](../juce/src/ProjectModel.h#L1942) |
| `bool setNoteAmplitudeEnvelope(const juce::String& noteId, std::vector<AmplitudeEnvelopePoint> points)` | 业务／适配 | [ProjectModel.h:1944](../juce/src/ProjectModel.h#L1944) |
| `int crossfadeNotes(std::vector<CrossfadeSpan> spans, std::uint64_t expectedRevision, bool curved = false)` | 业务／适配 | [ProjectModel.h:1956](../juce/src/ProjectModel.h#L1956) |
| `bool rememberCvvcPhonemes(const std::vector<std::pair<juce::String,juce::String>>& caches, std::uint64_t expectedRevision)` | 业务／适配 | [ProjectModel.h:1957](../juce/src/ProjectModel.h#L1957) |
| `bool setNotesAmplitudeEnvelopes( std::vector<std::pair<juce::String, std::vector<AmplitudeEnvelopePoint>>> envelopes, std::optional<std::uint64_t> expectedRevision={},std::optional<std::uint64_t> expectedDocument={})` | 业务／适配 | [ProjectModel.h:1959](../juce/src/ProjectModel.h#L1959) |
| `static PlannedNote plannedNoteFor(double startSeconds, double requestedSeconds, double clipSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:1986](../juce/src/ProjectModel.h#L1986) |
| `juce::String addClip(const juce::String& trackId, double startSeconds, double durationSeconds)` | 业务／适配 | [ProjectModel.h:1994](../juce/src/ProjectModel.h#L1994) |
| `bool canAddEmptyTuningClip(const juce::String& trackId, double startSeconds) const` | 业务／适配 | [ProjectModel.h:1996](../juce/src/ProjectModel.h#L1996) |
| `bool setSpliceLanes(const juce::String& trackId, const std::vector<SpliceKind>& lanes, juce::String& error)` | 业务／适配 | [ProjectModel.h:1997](../juce/src/ProjectModel.h#L1997) |
| `bool insertSpliceClips(const juce::String& trackId, std::vector<ClipData> clips, juce::String& error)` | 业务／适配 | [ProjectModel.h:1998](../juce/src/ProjectModel.h#L1998) |
| `bool editSpliceNote(const juce::String& trackId,const juce::String& noteId,double start,double duration, double gain,double fadeIn,double fadeOut,std::uint64_t expectedRevision,juce::String& error)` | 业务／适配 | [ProjectModel.h:1999](../juce/src/ProjectModel.h#L1999) |
| `bool editSpliceClip(const juce::String& trackId, const juce::String& clipId, int lane, double start, double duration, double gain, double fadeIn, double fadeOut, std::uint64_t expectedRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:2001](../juce/src/ProjectModel.h#L2001) |
| `bool removeSpliceClip(const juce::String& trackId, const juce::String& clipId, juce::String& error)` | 业务／适配 | [ProjectModel.h:2004](../juce/src/ProjectModel.h#L2004) |
| `bool moveSpliceNotes(const juce::String& trackId, const std::vector<juce::String>& noteIds, double deltaSeconds, std::optional<int> lane, std::uint64_t expectedRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:2007](../juce/src/ProjectModel.h#L2007) |
| `bool nativeFragmentJoinable(const juce::String& a, const juce::String& b) const` | 业务／适配 | [ProjectModel.h:2010](../juce/src/ProjectModel.h#L2010) |
| `juce::String nativeFragmentNeighbour(const juce::String& id) const` | 业务／适配 | [ProjectModel.h:2011](../juce/src/ProjectModel.h#L2011) |
| `bool splitSpliceClip(const juce::String& trackId, const juce::String& clipId, double absoluteSeconds, juce::String& error)` | 业务／适配 | [ProjectModel.h:2012](../juce/src/ProjectModel.h#L2012) |
| `juce::String addEmptyTuningClip(const juce::String& trackId, double startSeconds, double durationSeconds = 10.0)` | 业务／适配 | [ProjectModel.h:2015](../juce/src/ProjectModel.h#L2015) |
| `static std::vector<std::size_t> regionsToImport( const std::vector<RegionSpan>& regions)` | 业务／适配 | [ProjectModel.h:2032](../juce/src/ProjectModel.h#L2032) |
| `void flattenNotePitch(const std::vector<juce::String>& noteIds, bool snapNativeToSemitone = false)` | 业务／适配 | [ProjectModel.h:2048](../juce/src/ProjectModel.h#L2048) |
| `bool restoreNativeSourcePitch(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:2049](../juce/src/ProjectModel.h#L2049) |
| `static double firstFreeStartFrom(double startSeconds, const std::vector<NoteSpan>& occupied)` | 业务／适配 | [ProjectModel.h:2050](../juce/src/ProjectModel.h#L2050) |
| `juce::String addNote(const juce::String& preferredClipId, double absoluteStart, double duration, float midiNote)` | 业务／适配 | [ProjectModel.h:2053](../juce/src/ProjectModel.h#L2053) |
| `juce::String addNoteFrom(const juce::String& preferredClipId, double absoluteFromSeconds, double maximumDuration, float midiNote, const juce::String& utauTrackId = {})` | 业务／适配 | [ProjectModel.h:2063](../juce/src/ProjectModel.h#L2063) |
| `void removeNote(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:2067](../juce/src/ProjectModel.h#L2067) |
| `void removeNotes(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:2068](../juce/src/ProjectModel.h#L2068) |
| `void removeNotesRippling(const std::vector<juce::String>& noteIds)` | 业务／适配 | [ProjectModel.h:2072](../juce/src/ProjectModel.h#L2072) |
| `void insertGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:2076](../juce/src/ProjectModel.h#L2076) |
| `void closeGapBeforeNote(const juce::String& noteId, double seconds)` | 业务／适配 | [ProjectModel.h:2079](../juce/src/ProjectModel.h#L2079) |
| `void toggleNoteConnection(const juce::String& noteId)` | 业务／适配 | [ProjectModel.h:2080](../juce/src/ProjectModel.h#L2080) |
| `MaterialUpdateReport applySourceSettingsWithReport( const juce::File& source, const std::vector<SampleRegionSetting>& rows, bool apply = true, const juce::String& audioVariantScope = {})` | 业务／适配 | [ProjectModel.h:2101](../juce/src/ProjectModel.h#L2101) |
| `void applySourceSettings(const juce::File& source, const std::vector<SampleRegionSetting>& rows)` | 业务／适配 | [ProjectModel.h:2104](../juce/src/ProjectModel.h#L2104) |
| `bool applyWrenchRegions(const juce::String& clipId,std::uint64_t document,std::uint64_t expectedRevision, const juce::File& recording,const juce::String& sha,const std::vector<SampleRegionSetting>& rows, bool preview,juce::String& error,bool projectOnly=false,const WrenchPlacement* placement=nullptr)` | 业务／适配 | [ProjectModel.h:2113](../juce/src/ProjectModel.h#L2113) |
| `bool applyWrenchRegions(const std::vector<juce::String>& clipIds,std::uint64_t document,std::uint64_t expectedRevision, const juce::File& recording,const juce::String& sha,const std::vector<SampleRegionSetting>& rows, bool preview,juce::String& error,bool projectOnly=false,const WrenchPlacement* placement=nullptr)` | 业务／适配 | [ProjectModel.h:2117](../juce/src/ProjectModel.h#L2117) |
| `bool editWrenchPieces(const std::vector<juce::String>& clipIds,std::uint64_t document,std::uint64_t expectedRevision, const juce::File& recording,const juce::String& sha,const std::vector<SampleRegionSetting>& rows, const WrenchPlacement& placement,juce::String& error)` | 业务／适配 | [ProjectModel.h:2123](../juce/src/ProjectModel.h#L2123) |
| `void setNoteMaterialLocalOverride(const juce::String& noteId, bool enabled)` | 业务／适配 | [ProjectModel.h:2126](../juce/src/ProjectModel.h#L2126) |
| `bool getNoteMaterialLocalBinding(const juce::String& noteId, NoteMaterialLocalBinding&, SampleRegionSetting& row, juce::String& error) const` | 业务／适配 | [ProjectModel.h:2138](../juce/src/ProjectModel.h#L2138) |
| `bool applyNoteMaterialLocalRow(const NoteMaterialLocalBinding&, const SampleRegionSetting&, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:2140](../juce/src/ProjectModel.h#L2140) |
| `bool restoreNoteMaterialLocalRow(const NoteMaterialLocalBinding&, SampleRegionSetting& restored, std::uint64_t& resultingRevision, juce::String& error)` | 业务／适配 | [ProjectModel.h:2142](../juce/src/ProjectModel.h#L2142) |
| `static bool makeClassicNoteMaterialOto(const SampleRegionSetting&, backend::UtauOtoOverride&, juce::String& error)` | 业务／适配 | [ProjectModel.h:2145](../juce/src/ProjectModel.h#L2145) |
| `MaterialSourceReplacementReport applyAutomaticMaterialSources( const std::vector<MaterialSourceChoice>& choices, const std::vector<MaterialBridgeChoice>& bridges, std::uint64_t expectedRevision, juce::String& error, bool apply = true, const std::vector<juce::String>& missingNoteIds = {}, bool replaceSelectedConnections = false, const juce::String& referenceTargetTrackId = {}, bool coverEveryScoredNote = false, bool preserveExistingSources = false)` | 业务／适配 | [ProjectModel.h:2216](../juce/src/ProjectModel.h#L2216) |
| `MaterialSourceReplacementReport replaceNotesMaterialSources( const std::vector<MaterialSourceChoice>& choices, std::uint64_t expectedRevision, juce::String& error, bool apply = true)` | 业务／适配 | [ProjectModel.h:2230](../juce/src/ProjectModel.h#L2230) |
| `MaterialSourceReplacementReport replaceNoteMaterialSource( const juce::String& noteId, const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows, const juce::String& audioId, const juce::String& regionId, const juce::String& chosenAlias, juce::String& error, bool apply = true, bool preserveLabel = false, bool followNewSourcePitch = false)` | 业务／适配 | [ProjectModel.h:2240](../juce/src/ProjectModel.h#L2240) |
| `std::vector<MaterialSourceBindingTicket> pendingMaterialSourceAnalyses() const` | 业务／适配 | [ProjectModel.h:2246](../juce/src/ProjectModel.h#L2246) |
| `bool completeMaterialSourceAnalysis(const MaterialSourceBindingTicket& ticket, const std::vector<NoteData>& fullFileSourceNotes, juce::String& error, std::uint64_t expectedDocument = 0)` | 业务／适配 | [ProjectModel.h:2251](../juce/src/ProjectModel.h#L2251) |
| `bool save(const juce::File& file, juce::String& error) const` | 业务／适配 | [ProjectModel.h:2255](../juce/src/ProjectModel.h#L2255) |
| `bool load(const juce::File& file, juce::String& error)` | 业务／适配 | [ProjectModel.h:2256](../juce/src/ProjectModel.h#L2256) |
| `juce::MemoryBlock serializeState(const juce::File& origin = {}, bool includeDerived = true) const` | 业务／适配 | [ProjectModel.h:2259](../juce/src/ProjectModel.h#L2259) |
| `bool loadSerializedState(const juce::MemoryBlock&, const juce::File& origin, juce::String& error)` | 业务／适配 | [ProjectModel.h:2260](../juce/src/ProjectModel.h#L2260) |
| `static bool saveRecoverySnapshot(ProjectData data, const juce::File& recoveryFile, const juce::File& originalFile, juce::String& error)` | 业务／适配 | [ProjectModel.h:2261](../juce/src/ProjectModel.h#L2261) |

## AudioEngine（116 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit AudioEngine(bool initialiseOutputDevice = true)` | 生命周期 | [AudioEngine.h:91](../juce/src/AudioEngine.h#L91) |
| `~AudioEngine() override` | 生命周期 | [AudioEngine.h:92](../juce/src/AudioEngine.h#L92) |
| `void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override` | 业务／适配 | [AudioEngine.h:94](../juce/src/AudioEngine.h#L94) |
| `void releaseResources() override` | 业务／适配 | [AudioEngine.h:95](../juce/src/AudioEngine.h#L95) |
| `void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override` | 业务／适配 | [AudioEngine.h:96](../juce/src/AudioEngine.h#L96) |
| `void syncProject(const ProjectData& project, bool diffSingerExport = false, WavExportComponent component = WavExportComponent::full)` | 业务／适配 | [AudioEngine.h:100](../juce/src/AudioEngine.h#L100) |
| `std::uint64_t syncProjectAsync(ProjectData project, bool diffSingerExport = false, WavExportComponent component = WavExportComponent::full)` | 业务／适配 | [AudioEngine.h:105](../juce/src/AudioEngine.h#L105) |
| `std::uint64_t queueSnapshot(std::shared_ptr<const ProjectData>,bool exportMode, WavExportComponent component=WavExportComponent::full,std::uint64_t document=0)` | 业务／适配 | [AudioEngine.h:107](../juce/src/AudioEngine.h#L107) |
| `void updateTrackMix(const ProjectData&,std::uint64_t document)` | 业务／适配 | [AudioEngine.h:109](../juce/src/AudioEngine.h#L109) |
| `void previewTrackFader(const juce::String& id,bool pan,float value,std::uint64_t document)` | 业务／适配 | [AudioEngine.h:110](../juce/src/AudioEngine.h#L110) |
| `NativeUpdateReport diagnosticNativeUpdate()const` | 诊断 | [AudioEngine.h:112](../juce/src/AudioEngine.h#L112) |
| `void diagnosticHoldRenderQueue(bool hold)` | 诊断 | [AudioEngine.h:113](../juce/src/AudioEngine.h#L113) |
| `bool preparationPending() const` | 业务／适配 | [AudioEngine.h:114](../juce/src/AudioEngine.h#L114) |
| `std::uint64_t completedPreparationGeneration() const` | 业务／适配 | [AudioEngine.h:116](../juce/src/AudioEngine.h#L116) |
| `unsigned diagnosticReusedPreparationTracks() const` | 诊断 | [AudioEngine.h:118](../juce/src/AudioEngine.h#L118) |
| `unsigned diagnosticBuiltPreparationTracks() const` | 诊断 | [AudioEngine.h:119](../juce/src/AudioEngine.h#L119) |
| `static juce::String componentExportIssue(const ProjectData& project, const juce::File& engine, const juce::String& trackId = {}, const std::vector<juce::String>& noteIds = {}, juce::Range<double> range = {}, const juce::String& auditionTrack = {}, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:120](../juce/src/AudioEngine.h#L120) |
| `void setPlayUntil(double seconds)` | 业务／适配 | [AudioEngine.h:127](../juce/src/AudioEngine.h#L127) |
| `void setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds)` | 业务／适配 | [AudioEngine.h:128](../juce/src/AudioEngine.h#L128) |
| `void setAuditionTrack(const juce::String& trackId)` | 业务／适配 | [AudioEngine.h:131](../juce/src/AudioEngine.h#L131) |
| `void setEditingMixTrack(const juce::String& trackId)` | 业务／适配 | [AudioEngine.h:135](../juce/src/AudioEngine.h#L135) |
| `void setEditingMixPosition(float position01) noexcept` | 业务／适配 | [AudioEngine.h:136](../juce/src/AudioEngine.h#L136) |
| `bool playEditingMix()` | 业务／适配 | [AudioEngine.h:137](../juce/src/AudioEngine.h#L137) |
| `static bool trackIsAudible(bool muted, bool solo, bool anySolo, bool referenceOnly, bool beingWorkedOn)` | 业务／适配 | [AudioEngine.h:140](../juce/src/AudioEngine.h#L140) |
| `int selectEveryUtauNote(const ProjectData& project)` | 业务／适配 | [AudioEngine.h:146](../juce/src/AudioEngine.h#L146) |
| `bool selectAllRenderedUtauNotes(const ProjectData* score=nullptr)` | 业务／适配 | [AudioEngine.h:147](../juce/src/AudioEngine.h#L147) |
| `void setHifiganModelDirectory(const juce::File& directory)` | 业务／适配 | [AudioEngine.h:148](../juce/src/AudioEngine.h#L148) |
| `void setUtauResamplerFile(const juce::File& executable)` | 业务／适配 | [AudioEngine.h:153](../juce/src/AudioEngine.h#L153) |
| `static juce::File configuredUtauResampler(const juce::String&)` | 业务／适配 | [AudioEngine.h:154](../juce/src/AudioEngine.h#L154) |
| `void applyUtauOutputPreferences(const juce::PropertySet&)` | 业务／适配 | [AudioEngine.h:155](../juce/src/AudioEngine.h#L155) |
| `bool utauResamplerDisappeared() const` | 业务／适配 | [AudioEngine.h:156](../juce/src/AudioEngine.h#L156) |
| `void setUtauOutputDefaults(UtauOutputEngine engine, const juce::File& wavtool)` | 业务／适配 | [AudioEngine.h:157](../juce/src/AudioEngine.h#L157) |
| `UtauOutputEngine currentUtauOutputEngine() const` | 业务／适配 | [AudioEngine.h:158](../juce/src/AudioEngine.h#L158) |
| `juce::File currentUtauWavtoolFile() const` | 业务／适配 | [AudioEngine.h:159](../juce/src/AudioEngine.h#L159) |
| `juce::String outputEngineDisplayName(const TrackData& track) const` | 业务／适配 | [AudioEngine.h:160](../juce/src/AudioEngine.h#L160) |
| `static juce::File bundledUtauResampler( const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:165](../juce/src/AudioEngine.h#L165) |
| `static juce::File resolveUtauResampler( const juce::String& configured, const juce::File& executableDirectory)` | 业务／适配 | [AudioEngine.h:168](../juce/src/AudioEngine.h#L168) |
| `juce::File diagnosticUtauResamplerFile() const` | 诊断 | [AudioEngine.h:175](../juce/src/AudioEngine.h#L175) |
| `juce::File currentUtauResamplerFile() const` | 业务／适配 | [AudioEngine.h:179](../juce/src/AudioEngine.h#L179) |
| `void setInferenceConfiguration(backend::InferenceBackend inference, int deviceIndex)` | 业务／适配 | [AudioEngine.h:183](../juce/src/AudioEngine.h#L183) |
| `std::optional<double> probeDuration(const juce::File& file)` | 业务／适配 | [AudioEngine.h:184](../juce/src/AudioEngine.h#L184) |
| `bool setAuditionFile(const juce::File& file)` | 业务／适配 | [AudioEngine.h:185](../juce/src/AudioEngine.h#L185) |
| `void clearAuditionFile()` | 业务／适配 | [AudioEngine.h:186](../juce/src/AudioEngine.h#L186) |
| `void play()` | 业务／适配 | [AudioEngine.h:188](../juce/src/AudioEngine.h#L188) |
| `void stop()` | 业务／适配 | [AudioEngine.h:189](../juce/src/AudioEngine.h#L189) |
| `void setPosition(double seconds)` | 业务／适配 | [AudioEngine.h:190](../juce/src/AudioEngine.h#L190) |
| `double position() const` | 业务／适配 | [AudioEngine.h:191](../juce/src/AudioEngine.h#L191) |
| `double nativeScorePrerollStart() const` | 业务／适配 | [AudioEngine.h:194](../juce/src/AudioEngine.h#L194) |
| `float trackPeak(const juce::String& trackId) const` | 业务／适配 | [AudioEngine.h:195](../juce/src/AudioEngine.h#L195) |
| `std::optional<double> renderProgress() const` | 业务／适配 | [AudioEngine.h:196](../juce/src/AudioEngine.h#L196) |
| `bool playbackNeedsRender(double lookAheadSeconds = 0.75) const` | 业务／适配 | [AudioEngine.h:199](../juce/src/AudioEngine.h#L199) |
| `bool hasPlayableRenderedAudio() const` | 业务／适配 | [AudioEngine.h:200](../juce/src/AudioEngine.h#L200) |
| `bool hasCurrentRenderedAudio() const` | 业务／适配 | [AudioEngine.h:201](../juce/src/AudioEngine.h#L201) |
| `bool rewindToFirstPlayableRenderedAudio(double leadInSeconds = 0.03)` | 业务／适配 | [AudioEngine.h:202](../juce/src/AudioEngine.h#L202) |
| `juce::String activeRenderBackends() const` | 业务／适配 | [AudioEngine.h:203](../juce/src/AudioEngine.h#L203) |
| `juce::String activeRenderWarnings() const` | 业务／适配 | [AudioEngine.h:204](../juce/src/AudioEngine.h#L204) |
| `static juce::StringArray renderCapabilityWarnings( const ProjectData& project, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler)` | 业务／适配 | [AudioEngine.h:210](../juce/src/AudioEngine.h#L210) |
| `static bool clipsJoinAt(const ClipData& clip, const ClipData& neighbour, bool asNext)` | 业务／适配 | [AudioEngine.h:222](../juce/src/AudioEngine.h#L222) |
| `static std::vector<std::vector<const ClipData*>> glideChains( const std::vector<const ClipData*>& orderedClips)` | 业务／适配 | [AudioEngine.h:230](../juce/src/AudioEngine.h#L230) |
| `static backend::Mld5FileRenderRequest mergedRequestFor( const std::vector<const ClipData*>& group, const TrackData& track, const juce::File& hifiganModelDirectory, const backend::OrtExecutionConfig& inference, std::optional<bool> legacyUvCarrier = {}, bool skipSharedPitch = false, const SharedPitchLines* sharedLines = nullptr)` | 业务／适配 | [AudioEngine.h:236](../juce/src/AudioEngine.h#L236) |
| `void setDiagnosticNsfRendering(bool incrementalRender, bool legacyUvCarrier = false, bool skipSharedPitch = false)` | 业务／适配 | [AudioEngine.h:246](../juce/src/AudioEngine.h#L246) |
| `void setDiagnosticUtauTimelinePitch(bool enabled)` | 业务／适配 | [AudioEngine.h:256](../juce/src/AudioEngine.h#L256) |
| `void setDiagnosticUtauOwnPitch(bool enabled)` | 业务／适配 | [AudioEngine.h:257](../juce/src/AudioEngine.h#L257) |
| `void setDiagnosticUtauNominalBridge(bool enabled)` | 业务／适配 | [AudioEngine.h:258](../juce/src/AudioEngine.h#L258) |
| `int diagnosticMergedPhraseCount() const` | 诊断 | [AudioEngine.h:261](../juce/src/AudioEngine.h#L261) |
| `juce::var diagnosticMld5SourceSessions() const` | 诊断 | [AudioEngine.h:262](../juce/src/AudioEngine.h#L262) |
| `std::optional<std::uint64_t> diagnosticLoadedNativeWaveformHash(const juce::String& clipId) const` | 诊断 | [AudioEngine.h:263](../juce/src/AudioEngine.h#L263) |
| `std::uint64_t diagnosticScheduledNsfUtauRenders() const` | 诊断 | [AudioEngine.h:264](../juce/src/AudioEngine.h#L264) |
| `double diagnosticRenderPriorityPosition() const` | 诊断 | [AudioEngine.h:265](../juce/src/AudioEngine.h#L265) |
| `static std::vector<ProjectedNotePitch> projectTrackNotePitch( const TrackData&, const std::vector<NativeConnection>&)` | 业务／适配 | [AudioEngine.h:283](../juce/src/AudioEngine.h#L283) |
| `static std::vector<float> diagnosticNativeTargetMidi( const ProjectData& project, int trackIndex, int clipIndex)` | 诊断 | [AudioEngine.h:289](../juce/src/AudioEngine.h#L289) |
| `static std::vector<std::pair<double,float>> diagnosticPreparedNativeTargetMidi( const ProjectData& project, const juce::String& noteId)` | 诊断 | [AudioEngine.h:296](../juce/src/AudioEngine.h#L296) |
| `static std::vector<PreparedOwnerTargets> diagnosticPreparedNativeTargetsAll(const ProjectData& project, juce::String& error)` | 诊断 | [AudioEngine.h:307](../juce/src/AudioEngine.h#L307) |
| `static backend::Mld5FileRenderRequest diagnosticNativeRequest(const ClipData& clip,const TrackData& track)` | 诊断 | [AudioEngine.h:308](../juce/src/AudioEngine.h#L308) |
| `std::shared_ptr<const std::vector<UtauNoteWaveform>> utauNoteWaveforms() const` | 业务／适配 | [AudioEngine.h:314](../juce/src/AudioEngine.h#L314) |
| `void expectWaveformDocument(std::uint64_t document)` | 业务／适配 | [AudioEngine.h:316](../juce/src/AudioEngine.h#L316) |
| `void refreshUtauWaveforms()` | 业务／适配 | [AudioEngine.h:321](../juce/src/AudioEngine.h#L321) |
| `void refreshNativeWaveforms()` | 业务／适配 | [AudioEngine.h:322](../juce/src/AudioEngine.h#L322) |
| `void prioritiseNativeWaveformRefresh(double fromSeconds,double toSeconds)` | 业务／适配 | [AudioEngine.h:326](../juce/src/AudioEngine.h#L326) |
| `bool nativeWaveformRefreshPending() const` | 业务／适配 | [AudioEngine.h:329](../juce/src/AudioEngine.h#L329) |
| `NativeWaveformRefreshStatus nativeWaveformRefreshStatus() const` | 业务／适配 | [AudioEngine.h:344](../juce/src/AudioEngine.h#L344) |
| `std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeClipWaveforms() const` | 业务／适配 | [AudioEngine.h:345](../juce/src/AudioEngine.h#L345) |
| `static std::uint64_t nativeClipWaveformHash(const ClipData&, const TrackData&, const std::vector<NativeVirtualGroup>* virtualGroups = nullptr)` | 业务／适配 | [AudioEngine.h:349](../juce/src/AudioEngine.h#L349) |
| `static juce::var diagnosticNativePreparation(const TrackData&, const std::vector<NativeVirtualGroup>&)` | 诊断 | [AudioEngine.h:353](../juce/src/AudioEngine.h#L353) |
| `static std::uint64_t utauNoteRenderHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:360](../juce/src/AudioEngine.h#L360) |
| `static std::uint64_t utauNoteAudioHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:363](../juce/src/AudioEngine.h#L363) |
| `static std::uint64_t utauNotePhonemeHash(const NoteData& note)` | 业务／适配 | [AudioEngine.h:364](../juce/src/AudioEngine.h#L364) |
| `static std::uint64_t utauPhonemeMixContextHash(const TrackData& track)` | 业务／适配 | [AudioEngine.h:365](../juce/src/AudioEngine.h#L365) |
| `static std::vector<backend::UtauNoteRenderSpec> diagnosticUtauRequestNotes( const ProjectData& project, const juce::String& clipId, const std::vector<juce::String>& selection = {})` | 诊断 | [AudioEngine.h:369](../juce/src/AudioEngine.h#L369) |
| `static std::vector<backend::UtauNoteRenderSpec> utauRequestNotesForClip( const ProjectData& project, const juce::String& clipId)` | 业务／适配 | [AudioEngine.h:373](../juce/src/AudioEngine.h#L373) |
| `static backend::RequestedVoicebankFamily diagnosticUtauRequestedFamily( const ProjectData& project, const juce::String& clipId)` | 诊断 | [AudioEngine.h:375](../juce/src/AudioEngine.h#L375) |
| `static std::string diagnosticUtauRenderKey( const ProjectData& project, const juce::String& clipId, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler, const juce::File& resampler = {}, const juce::File& wavtool = {})` | 诊断 | [AudioEngine.h:377](../juce/src/AudioEngine.h#L377) |
| `std::unique_ptr<AudioEngine> createExportSession() const` | 业务／适配 | [AudioEngine.h:390](../juce/src/AudioEngine.h#L390) |
| `bool exportWav(const juce::File& file, juce::String& error, const juce::String& trackId = {}, double fromSeconds = 0.0, double toSeconds = 0.0, WavExportOptions options = {}, ExportWait wait = {})` | 业务／适配 | [AudioEngine.h:391](../juce/src/AudioEngine.h#L391) |
| `static bool exportQueuesForPreparation()` | 业务／适配 | [AudioEngine.h:395](../juce/src/AudioEngine.h#L395) |
| `bool cancelPreparationAsync()` | 业务／适配 | [AudioEngine.h:401](../juce/src/AudioEngine.h#L401) |
| `std::uint64_t cancelledPreparationGeneration() const` | 业务／适配 | [AudioEngine.h:404](../juce/src/AudioEngine.h#L404) |
| `std::uint64_t requestedPreparationGeneration() const` | 业务／适配 | [AudioEngine.h:406](../juce/src/AudioEngine.h#L406) |
| `std::optional<float> diagnosticNativeSourceEdgeGain(const juce::String& clipId,double localSeconds) const` | 诊断 | [AudioEngine.h:408](../juce/src/AudioEngine.h#L408) |
| `std::vector<std::pair<double,int>> diagnosticInstallAllMld5HandoverSupport()` | 诊断 | [AudioEngine.h:409](../juce/src/AudioEngine.h#L409) |
| `int diagnosticInstallMld5HandoverSupport(const juce::String& outgoing,const juce::String& bridge,const juce::String& incoming,double at)` | 诊断 | [AudioEngine.h:410](../juce/src/AudioEngine.h#L410) |
| `bool diagnosticInstallMld5PhasePair(const juce::String& left,const juce::String& right,double from,double to)` | 诊断 | [AudioEngine.h:411](../juce/src/AudioEngine.h#L411) |
| `void publishOwnerHandoverHold(const void* renderedKey,const std::vector<float>& rmsFrames,float meanRms)` | 业务／适配 | [AudioEngine.h:414](../juce/src/AudioEngine.h#L414) |
| `std::vector<unsigned char> diagnosticPeriodicOwnerWindow(const juce::String& clipId,double start,int samples) const` | 诊断 | [AudioEngine.h:415](../juce/src/AudioEngine.h#L415) |
| `std::vector<float> diagnosticWeightedOwnerWindow(const juce::String& clipId,double start,int samples,bool weighted=true) const` | 诊断 | [AudioEngine.h:416](../juce/src/AudioEngine.h#L416) |
| `std::optional<float> diagnosticRenderedOwnerRms(const juce::String& clipId,double fromLocal,double toLocal) const` | 诊断 | [AudioEngine.h:417](../juce/src/AudioEngine.h#L417) |
| `bool diagnosticDumpOwners(const juce::File& directory,const TrackData& sourceTrack, const juce::File& project,juce::String& error) const` | 诊断 | [AudioEngine.h:419](../juce/src/AudioEngine.h#L419) |
| `double playbackSampleRate() const` | 业务／适配 | [AudioEngine.h:421](../juce/src/AudioEngine.h#L421) |
| `bool isPlaying() const` | 业务／适配 | [AudioEngine.h:422](../juce/src/AudioEngine.h#L422) |
| `bool playingProject()const` | 业务／适配 | [AudioEngine.h:423](../juce/src/AudioEngine.h#L423) |
| `juce::AudioDeviceManager& devices()` | 业务／适配 | [AudioEngine.h:424](../juce/src/AudioEngine.h#L424) |
| `bool ensureOutputDevice(juce::String& error)` | 业务／适配 | [AudioEngine.h:425](../juce/src/AudioEngine.h#L425) |
| `OutputState pollPlaybackOutput()` | 业务／适配 | [AudioEngine.h:427](../juce/src/AudioEngine.h#L427) |
| `bool outputReconnecting() const` | 业务／适配 | [AudioEngine.h:428](../juce/src/AudioEngine.h#L428) |
| `void restoreDeviceState(juce::PropertiesFile& properties)` | 业务／适配 | [AudioEngine.h:429](../juce/src/AudioEngine.h#L429) |
| `void saveDeviceState(juce::PropertiesFile& properties) const` | 业务／适配 | [AudioEngine.h:430](../juce/src/AudioEngine.h#L430) |

## SampleSettings（38 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File sidecarFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:108](../juce/src/SampleSettings.h#L108) |
| `static juce::File annotationFor(const juce::File& audio)` | 业务／适配 | [SampleSettings.h:110](../juce/src/SampleSettings.h#L110) |
| `static void setMaterialRoots(const juce::StringArray& roots)` | 业务／适配 | [SampleSettings.h:111](../juce/src/SampleSettings.h#L111) |
| `static juce::StringArray materialRoots()` | 业务／适配 | [SampleSettings.h:112](../juce/src/SampleSettings.h#L112) |
| `static bool hasNativeAnnotation(const juce::File& audio, juce::String* error = nullptr)` | 业务／适配 | [SampleSettings.h:113](../juce/src/SampleSettings.h#L113) |
| `static bool copyAnnotations(const juce::File& source, const juce::File& destination, juce::String& error)` | 业务／适配 | [SampleSettings.h:115](../juce/src/SampleSettings.h#L115) |
| `static std::vector<NativeSegment> nativeSegmentsFor( const SampleRegionSetting& row)` | 业务／适配 | [SampleSettings.h:120](../juce/src/SampleSettings.h#L120) |
| `static std::vector<SampleRegionSetting> loadOrDerive(const juce::File& audio, const ProjectData& project, juce::String* error = nullptr, bool explicitLegacyMigration = false, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:124](../juce/src/SampleSettings.h#L124) |
| `static bool save(const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& audioId = {})` | 业务／适配 | [SampleSettings.h:129](../juce/src/SampleSettings.h#L129) |
| `static bool convertMelodyneProject(ProjectData& project, juce::StringArray& warnings, bool autoRegisterTransitions = true,bool publishAnnotations = true)` | 业务／适配 | [SampleSettings.h:134](../juce/src/SampleSettings.h#L134) |
| `static bool importOto(const juce::File& oto, const juce::File& audio, double audioDuration, std::vector<SampleRegionSetting>& rows, juce::String& error)` | 业务／适配 | [SampleSettings.h:136](../juce/src/SampleSettings.h#L136) |
| `static bool exportOto(const juce::File& oto, const juce::File& audio, const std::vector<SampleRegionSetting>& rows, double audioDuration, juce::String& error)` | 业务／适配 | [SampleSettings.h:139](../juce/src/SampleSettings.h#L139) |
| `static bool importVoicebank(const juce::File& root, juce::StringArray& audioFiles, int& sidecarsWritten, int& regionsWritten, juce::StringArray& warnings)` | 业务／适配 | [SampleSettings.h:142](../juce/src/SampleSettings.h#L142) |
| `static backend::UtauOtoOverride noteOtoFromEntry(const VoicebankOtoEntry& entry, bool withRegions)` | 业务／适配 | [SampleSettings.h:150](../juce/src/SampleSettings.h#L150) |
| `static VoicebankOtoEntry entryWithNoteOto(VoicebankOtoEntry entry, const backend::UtauOtoOverride& oto)` | 业务／适配 | [SampleSettings.h:167](../juce/src/SampleSettings.h#L167) |
| `static std::vector<VoicebankOtoEntry> loadVoicebankOto( const juce::File& root, juce::StringArray& warnings, bool jieMode = false, bool mouMode = false, const juce::File& onlyOtoFile = {})` | 业务／适配 | [SampleSettings.h:186](../juce/src/SampleSettings.h#L186) |
| `static std::vector<VoicebankOtoEntry> loadAudioOto(const juce::File& audio, const juce::File& root, UtauMode mode, juce::StringArray& warnings)` | 业务／适配 | [SampleSettings.h:191](../juce/src/SampleSettings.h#L191) |
| `static std::optional<ClipData> nativeAudioFromOto(const VoicebankOtoEntry& entry, UtauMode mode, double sourceDurationSeconds)` | 业务／适配 | [SampleSettings.h:194](../juce/src/SampleSettings.h#L194) |
| `static std::uint64_t voicebankFilesRevision()` | 业务／适配 | [SampleSettings.h:200](../juce/src/SampleSettings.h#L200) |
| `static bool updateVoicebankOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:201](../juce/src/SampleSettings.h#L201) |
| `static bool deleteVoicebankOtoEntries(const std::vector<VoicebankOtoEntry>& entries, juce::String& error)` | 业务／适配 | [SampleSettings.h:206](../juce/src/SampleSettings.h#L206) |
| `static bool setMouRegionCount(const std::vector<VoicebankOtoEntry>& entries, int count, juce::String& error)` | 业务／适配 | [SampleSettings.h:208](../juce/src/SampleSettings.h#L208) |
| `static juce::File jieClassicOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:213](../juce/src/SampleSettings.h#L213) |
| `static bool updateJieVoicebankOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:214](../juce/src/SampleSettings.h#L214) |
| `static bool duplicateVoicebankOtoEntry(const VoicebankOtoEntry& source, const juce::String& newAlias, bool jieMode, juce::String& error)` | 业务／适配 | [SampleSettings.h:219](../juce/src/SampleSettings.h#L219) |
| `static juce::String entryLookupName(const VoicebankOtoEntry& entry)` | 业务／适配 | [SampleSettings.h:227](../juce/src/SampleSettings.h#L227) |
| `static int findEntryForAlias(const std::vector<VoicebankOtoEntry>& entries, const juce::String& alias)` | 业务／适配 | [SampleSettings.h:230](../juce/src/SampleSettings.h#L230) |
| `static juce::File jieOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:232](../juce/src/SampleSettings.h#L232) |
| `static void mergeJieOto(std::vector<VoicebankOtoEntry>& entries)` | 业务／适配 | [SampleSettings.h:234](../juce/src/SampleSettings.h#L234) |
| `static void mergeMouOto(std::vector<VoicebankOtoEntry>& entries)` | 业务／适配 | [SampleSettings.h:237](../juce/src/SampleSettings.h#L237) |
| `static int mouRegionCount(const juce::String& classes)` | 业务／适配 | [SampleSettings.h:240](../juce/src/SampleSettings.h#L240) |
| `static juce::String mouClassesForCount(const juce::String& classes, int count)` | 业务／适配 | [SampleSettings.h:244](../juce/src/SampleSettings.h#L244) |
| `static bool updateMouOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:248](../juce/src/SampleSettings.h#L248) |
| `static bool createMouOto(const juce::File& root, int& written, int& kept, int& merged, juce::String& error)` | 业务／适配 | [SampleSettings.h:256](../juce/src/SampleSettings.h#L256) |
| `static juce::File mouOtoFileFor(const juce::File& otoFile)` | 业务／适配 | [SampleSettings.h:258](../juce/src/SampleSettings.h#L258) |
| `static bool createJieOto(const juce::File& root, int& written, int& kept, juce::String& error)` | 业务／适配 | [SampleSettings.h:261](../juce/src/SampleSettings.h#L261) |
| `static bool createJieOtoFromMou(const juce::File& root, JieFromMouResult& result, juce::String& error)` | 业务／适配 | [SampleSettings.h:266](../juce/src/SampleSettings.h#L266) |
| `static bool updateJieOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)` | 业务／适配 | [SampleSettings.h:268](../juce/src/SampleSettings.h#L268) |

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

## AnalysisService（8 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static AnalysisConfig configFromProperties(const juce::PropertiesFile* properties)` | 业务／适配 | [backend/AnalysisService.h:54](../juce/src/backend/AnalysisService.h#L54) |
| `static AnalysisConfig configFromEnvironment()` | 业务／适配 | [backend/AnalysisService.h:55](../juce/src/backend/AnalysisService.h#L55) |
| `static AnalysisStatus status(const AnalysisConfig& config)` | 业务／适配 | [backend/AnalysisService.h:56](../juce/src/backend/AnalysisService.h#L56) |
| `static juce::String materialConfigSignature(const AnalysisConfig&)` | 业务／适配 | [backend/AnalysisService.h:57](../juce/src/backend/AnalysisService.h#L57) |
| `static AnalysisResult analyse(const juce::File& file, const AnalysisConfig& config, juce::String& error, Progress progress = {})` | 业务／适配 | [backend/AnalysisService.h:58](../juce/src/backend/AnalysisService.h#L58) |
| `static std::size_t applySourcePitch(ClipData& clip, const std::vector<NoteData>& sourceNotes)` | 业务／适配 | [backend/AnalysisService.h:62](../juce/src/backend/AnalysisService.h#L62) |
| `static bool reanalyseProjectSourcePitch(ProjectData& project, const AnalysisConfig& config, juce::String& error, Progress progress = {}, AnalysisStatus* usedStatus = nullptr)` | 业务／适配 | [backend/AnalysisService.h:64](../juce/src/backend/AnalysisService.h#L64) |
| `static juce::String backendText(const AnalysisStatus& status)` | 业务／适配 | [backend/AnalysisService.h:69](../juce/src/backend/AnalysisService.h#L69) |

## RenderService（14 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `RenderService()` | 生命周期 | [backend/RenderService.h:153](../juce/src/backend/RenderService.h#L153) |
| `~RenderService()` | 生命周期 | [backend/RenderService.h:154](../juce/src/backend/RenderService.h#L154) |
| `void renderMld5(Mld5RenderRequest request, Completion completion)` | 业务／适配 | [backend/RenderService.h:155](../juce/src/backend/RenderService.h#L155) |
| `void renderMld5VerifiedElement(Mld5VerifiedElementRender request, FileCompletion completion)` | 业务／适配 | [backend/RenderService.h:156](../juce/src/backend/RenderService.h#L156) |
| `void renderMld5SampledJoin(std::shared_ptr<const juce::AudioBuffer<float>> principal, Mld5SampledJoinPlan plan, Mld5SampledJoinMix mix, FileCompletion completion)` | 业务／适配 | [backend/RenderService.h:159](../juce/src/backend/RenderService.h#L159) |
| `void renderMld5File(Mld5FileRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:162](../juce/src/backend/RenderService.h#L162) |
| `void renderUtau(UtauRenderRequest request, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:164](../juce/src/backend/RenderService.h#L164) |
| `void renderNsfUtau(UtauRenderRequest request, juce::File modelDirectory, OrtExecutionConfig execution, FileCompletion completion, RenderSchedule schedule = {})` | 业务／适配 | [backend/RenderService.h:170](../juce/src/backend/RenderService.h#L170) |
| `void cancelAll()` | 业务／适配 | [backend/RenderService.h:173](../juce/src/backend/RenderService.h#L173) |
| `bool hasActiveJobs()` | 业务／适配 | [backend/RenderService.h:174](../juce/src/backend/RenderService.h#L174) |
| `void setPlaybackPosition(double seconds) noexcept` | 业务／适配 | [backend/RenderService.h:175](../juce/src/backend/RenderService.h#L175) |
| `void beginUpdate()` | 业务／适配 | [backend/RenderService.h:176](../juce/src/backend/RenderService.h#L176) |
| `void endUpdate(const std::unordered_set<std::string>& keys,PlaybackRenderQueue::Placements spans={})` | 业务／适配 | [backend/RenderService.h:177](../juce/src/backend/RenderService.h#L177) |
| `double playbackPriorityPosition() const` | 业务／适配 | [backend/RenderService.h:178](../juce/src/backend/RenderService.h#L178) |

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

## NsfHifiganRenderer（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static void shutdown()` | 业务／适配 | [backend/NsfHifiganRenderer.h:102](../juce/src/backend/NsfHifiganRenderer.h#L102) |
| `static bool modelAvailable(const juce::File& configuredModelDirectory)` | 业务／适配 | [backend/NsfHifiganRenderer.h:103](../juce/src/backend/NsfHifiganRenderer.h#L103) |
| `static double sourceAnalysisContextSeconds(const juce::File& configuredModelDirectory)` | 业务／适配 | [backend/NsfHifiganRenderer.h:106](../juce/src/backend/NsfHifiganRenderer.h#L106) |
| `static NsfHifiganRenderResult render( const juce::AudioBuffer<float>& source, double sampleRate, int targetSamples, double framePeriodMs, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, const std::vector<NsfHifiganTimeMapPoint>& timeMap, const juce::File& configuredModelDirectory, const OrtExecutionConfig& execution, NsfHifiganStretchOrder stretchOrder, bool normalizeVolume = false, const NsfHifiganEdgeGuard& edgeGuard = NsfHifiganEdgeGuard{}, const std::function<bool()>& cancelled = {}, bool protectNativeNoise = false, bool smoothPitchTransitions = true, bool incrementalNativeRender = false, const std::vector<float>& sourceMidi = {}, const NsfHifiganSourceAssembly* sourceAssembly = nullptr, bool enableHnsep = false, double referencePitchHz = 440.0)` | 业务／适配 | [backend/NsfHifiganRenderer.h:107](../juce/src/backend/NsfHifiganRenderer.h#L107) |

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
| `static juce::var noteJson(const NoteData& note, bool includeCurves = true)` | 业务／适配 | [backend/McpServer.h:25](../juce/src/backend/McpServer.h#L25) |
| `void allowFile(const juce::File& file)` | 业务／适配 | [backend/McpServer.h:26](../juce/src/backend/McpServer.h#L26) |
| `static juce::var result(const juce::String& text, bool failed = false)` | 业务／适配 | [backend/McpServer.h:27](../juce/src/backend/McpServer.h#L27) |
| `int run()` | 业务／适配 | [backend/McpServer.h:28](../juce/src/backend/McpServer.h#L28) |
| `static bool pathWithinRoots(const std::vector<juce::File>& roots, const juce::File& target)` | 业务／适配 | [backend/McpServer.h:32](../juce/src/backend/McpServer.h#L32) |
| `static std::vector<juce::File> projectRoots(const ProjectData& data)` | 业务／适配 | [backend/McpServer.h:36](../juce/src/backend/McpServer.h#L36) |
| `static juce::var diagnosticTools()` | 诊断 | [backend/McpServer.h:38](../juce/src/backend/McpServer.h#L38) |
| `static bool resolveUtauRenderSelection(const ProjectData&,const juce::var&,const std::vector<juce::String>& current, std::vector<juce::String>& result,juce::String& error)` | 业务／适配 | [backend/McpServer.h:39](../juce/src/backend/McpServer.h#L39) |

## LiveMcpBridge（5 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `LiveMcpBridge(Handler handler, std::function<juce::var()> describe)` | 生命周期 | [backend/LiveMcpBridge.h:13](../juce/src/backend/LiveMcpBridge.h#L13) |
| `~LiveMcpBridge() override` | 生命周期 | [backend/LiveMcpBridge.h:14](../juce/src/backend/LiveMcpBridge.h#L14) |
| `const juce::String& sessionId() const` | 业务／适配 | [backend/LiveMcpBridge.h:15](../juce/src/backend/LiveMcpBridge.h#L15) |
| `static int runProxy(const juce::String& session = {}, bool listOnly = false,bool background=false)` | 业务／适配 | [backend/LiveMcpBridge.h:16](../juce/src/backend/LiveMcpBridge.h#L16) |
| `static juce::File sessionsDirectory()` | 业务／适配 | [backend/LiveMcpBridge.h:17](../juce/src/backend/LiveMcpBridge.h#L17) |

## ProjectRecovery（14 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `explicit ProjectRecovery(juce::File directory) : root(std::move(directory)), file(root.getChildFile(juce::Uuid().toString()+".hjpx")), lease(std::make_unique<Lease>(file))` | 生命周期 | [ProjectRecovery.h:23](../juce/src/ProjectRecovery.h#L23) |
| `~ProjectRecovery()` | 生命周期 | [ProjectRecovery.h:26](../juce/src/ProjectRecovery.h#L26) |
| `juce::File directory() const` | 业务／适配 | [ProjectRecovery.h:27](../juce/src/ProjectRecovery.h#L27) |
| `juce::File currentFile() const` | 业务／适配 | [ProjectRecovery.h:28](../juce/src/ProjectRecovery.h#L28) |
| `bool busy() const` | 业务／适配 | [ProjectRecovery.h:29](../juce/src/ProjectRecovery.h#L29) |
| `bool captureDue(double now)const` | 业务／适配 | [ProjectRecovery.h:30](../juce/src/ProjectRecovery.h#L30) |
| `std::optional<juce::String> poll()` | 业务／适配 | [ProjectRecovery.h:31](../juce/src/ProjectRecovery.h#L31) |
| `bool capture(const ProjectModel& model, const juce::File& original)` | 业务／适配 | [ProjectRecovery.h:38](../juce/src/ProjectRecovery.h#L38) |
| `std::optional<juce::String> tick(const ProjectModel& model, const juce::File& original, bool dirty, double nowMilliseconds)` | 业务／适配 | [ProjectRecovery.h:59](../juce/src/ProjectRecovery.h#L59) |
| `void finish()` | 业务／适配 | [ProjectRecovery.h:70](../juce/src/ProjectRecovery.h#L70) |
| `void discard()` | 业务／适配 | [ProjectRecovery.h:71](../juce/src/ProjectRecovery.h#L71) |
| `static std::unique_ptr<Lease> tryClaim(const juce::File& file)` | 业务／适配 | [ProjectRecovery.h:80](../juce/src/ProjectRecovery.h#L80) |
| `bool restore(const Entry& entry,ProjectModel& model,juce::String& error)` | 业务／适配 | [ProjectRecovery.h:85](../juce/src/ProjectRecovery.h#L85) |
| `std::vector<Entry> entries() const` | 业务／适配 | [ProjectRecovery.h:99](../juce/src/ProjectRecovery.h#L99) |

## CommunityDatasetIO（6 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool read(const juce::File& root, Dataset&, Report&, Cancel = {}, SourceEndPolicy = SourceEndPolicy::strict, double maximumTailProjectionSeconds = .010)` | 业务／适配 | [CommunityDatasetIO.h:127](../juce/src/CommunityDatasetIO.h#L127) |
| `static bool readTwoPartDictionary(const juce::File&, Dictionary&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:131](../juce/src/CommunityDatasetIO.h#L131) |
| `static bool readDictionary(const juce::File&, Dictionary&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:134](../juce/src/CommunityDatasetIO.h#L134) |
| `static bool autoSelections(const Dataset&, const Dictionary&, const Options&, std::vector<Selection>&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:139](../juce/src/CommunityDatasetIO.h#L139) |
| `static bool planImport(const Dataset&, const Dictionary&, const std::vector<Selection>&, const Options&, Plan&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:141](../juce/src/CommunityDatasetIO.h#L141) |
| `static bool publish(Plan&, Report&, Cancel = {})` | 业务／适配 | [CommunityDatasetIO.h:146](../juce/src/CommunityDatasetIO.h#L146) |

## MaterialAnnotationSession（49 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `juce::String uniqueRegionForRange(juce::Range<double>) const` | 业务／适配 | [MaterialAnnotationSession.h:14](../juce/src/MaterialAnnotationSession.h#L14) |
| `static std::unique_ptr<MaterialAnnotationSession> open(const juce::File& audio, const juce::File& manifest, juce::String& error, const juce::String& selectedAudioId = {})` | 业务／适配 | [MaterialAnnotationSession.h:15](../juce/src/MaterialAnnotationSession.h#L15) |
| `bool enableNoteScope(NoteScopeBinding, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:37](../juce/src/MaterialAnnotationSession.h#L37) |
| `bool refreshNoteScopeBinding(juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:38](../juce/src/MaterialAnnotationSession.h#L38) |
| `bool setEditScope(EditScope, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:39](../juce/src/MaterialAnnotationSession.h#L39) |
| `bool discardAndSetEditScope(EditScope, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:41](../juce/src/MaterialAnnotationSession.h#L41) |
| `bool restoreLocal(juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:42](../juce/src/MaterialAnnotationSession.h#L42) |
| `EditScope editScope() const` | 业务／适配 | [MaterialAnnotationSession.h:43](../juce/src/MaterialAnnotationSession.h#L43) |
| `bool hasNoteScope() const` | 业务／适配 | [MaterialAnnotationSession.h:44](../juce/src/MaterialAnnotationSession.h#L44) |
| `bool isClassicNoteScope() const` | 业务／适配 | [MaterialAnnotationSession.h:45](../juce/src/MaterialAnnotationSession.h#L45) |
| `bool canRestoreLocal() const` | 业务／适配 | [MaterialAnnotationSession.h:47](../juce/src/MaterialAnnotationSession.h#L47) |
| `const NoteScopeBinding& noteScopeBinding() const` | 业务／适配 | [MaterialAnnotationSession.h:48](../juce/src/MaterialAnnotationSession.h#L48) |
| `bool dirty() const` | 业务／适配 | [MaterialAnnotationSession.h:49](../juce/src/MaterialAnnotationSession.h#L49) |
| `bool suggestBasicRegions(std::vector<SampleRegionSetting>,juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:51](../juce/src/MaterialAnnotationSession.h#L51) |
| `bool provisional() const` | 业务／适配 | [MaterialAnnotationSession.h:52](../juce/src/MaterialAnnotationSession.h#L52) |
| `bool setPlacementRows(std::vector<SampleRegionSetting> rows,std::vector<SampleRegionSetting> context,juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:56](../juce/src/MaterialAnnotationSession.h#L56) |
| `void setContextRows(std::vector<SampleRegionSetting> context)` | 业务／适配 | [MaterialAnnotationSession.h:57](../juce/src/MaterialAnnotationSession.h#L57) |
| `const std::vector<SampleRegionSetting>& contextRows() const` | 业务／适配 | [MaterialAnnotationSession.h:58](../juce/src/MaterialAnnotationSession.h#L58) |
| `const std::vector<SampleRegionSetting>& rows() const` | 业务／适配 | [MaterialAnnotationSession.h:60](../juce/src/MaterialAnnotationSession.h#L60) |
| `double durationSeconds() const` | 业务／适配 | [MaterialAnnotationSession.h:61](../juce/src/MaterialAnnotationSession.h#L61) |
| `const juce::String& normalizationSummary() const` | 业务／适配 | [MaterialAnnotationSession.h:62](../juce/src/MaterialAnnotationSession.h#L62) |
| `bool createPronunciation(double sourceStart, double sourceEnd, const juce::String& alias, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:63](../juce/src/MaterialAnnotationSession.h#L63) |
| `bool previewAdjacentRange(const juce::String& anchorId, bool before, double freeEdge, double& sourceStart, double& sourceEnd, juce::String& error) const` | 业务／适配 | [MaterialAnnotationSession.h:66](../juce/src/MaterialAnnotationSession.h#L66) |
| `bool createAdjacentPronunciation(const juce::String& anchorId, bool before, double freeEdge, const juce::String& alias, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:68](../juce/src/MaterialAnnotationSession.h#L68) |
| `bool removeAlias(const juce::String& regionId, const juce::String& alias, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:70](../juce/src/MaterialAnnotationSession.h#L70) |
| `bool split(const std::vector<double>& sourceTimes, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:71](../juce/src/MaterialAnnotationSession.h#L71) |
| `bool splitVowel(const juce::String& regionId, const juce::String& segmentId, double sourceCut, const juce::String& leftName, const juce::String& rightName, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:74](../juce/src/MaterialAnnotationSession.h#L74) |
| `bool editVowel(const juce::String& regionId, const juce::String& segmentId, const juce::String& name, double stretchWeight, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:76](../juce/src/MaterialAnnotationSession.h#L76) |
| `bool mergeVowels(const juce::String& regionId, const juce::String& leftSegmentId, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:78](../juce/src/MaterialAnnotationSession.h#L78) |
| `static bool planSplitVowel(SampleRegionSetting&, const juce::String& segmentId, double sourceCut, const juce::String& leftName, const juce::String& rightName, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:79](../juce/src/MaterialAnnotationSession.h#L79) |
| `static bool planEditVowel(SampleRegionSetting&, const juce::String& segmentId, const juce::String& name, double stretchWeight, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:81](../juce/src/MaterialAnnotationSession.h#L81) |
| `static bool planMergeVowels(SampleRegionSetting&, const juce::String& leftSegmentId, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:83](../juce/src/MaterialAnnotationSession.h#L83) |
| `bool moveBoundary(const juce::String& leftRegionId, double sourceSeconds, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:84](../juce/src/MaterialAnnotationSession.h#L84) |
| `bool rename(const juce::StringArray& orderedAliases, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:85](../juce/src/MaterialAnnotationSession.h#L85) |
| `bool nameSelection(const std::vector<juce::String>& ids,const juce::String& text,juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:86](../juce/src/MaterialAnnotationSession.h#L86) |
| `bool setRow(const juce::String& regionId, const SampleRegionSetting&, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:87](../juce/src/MaterialAnnotationSession.h#L87) |
| `bool merge(const std::vector<juce::String>& regionIds, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:88](../juce/src/MaterialAnnotationSession.h#L88) |
| `bool erase(const std::vector<juce::String>& regionIds, juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:89](../juce/src/MaterialAnnotationSession.h#L89) |
| `bool undo()` | 业务／适配 | [MaterialAnnotationSession.h:90](../juce/src/MaterialAnnotationSession.h#L90) |
| `bool redo()` | 业务／适配 | [MaterialAnnotationSession.h:90](../juce/src/MaterialAnnotationSession.h#L90) |
| `bool canUndo() const` | 业务／适配 | [MaterialAnnotationSession.h:91](../juce/src/MaterialAnnotationSession.h#L91) |
| `bool canRedo() const` | 业务／适配 | [MaterialAnnotationSession.h:92](../juce/src/MaterialAnnotationSession.h#L92) |
| `bool save(juce::String& error)` | 业务／适配 | [MaterialAnnotationSession.h:93](../juce/src/MaterialAnnotationSession.h#L93) |
| `const juce::File& sourceAudio() const` | 业务／适配 | [MaterialAnnotationSession.h:94](../juce/src/MaterialAnnotationSession.h#L94) |
| `const juce::String& audioVariantId() const` | 业务／适配 | [MaterialAnnotationSession.h:95](../juce/src/MaterialAnnotationSession.h#L95) |
| `bool hasPublishedAudioVariant() const` | 业务／适配 | [MaterialAnnotationSession.h:96](../juce/src/MaterialAnnotationSession.h#L96) |
| `const juce::File& manifestFile() const` | 业务／适配 | [MaterialAnnotationSession.h:97](../juce/src/MaterialAnnotationSession.h#L97) |
| `const juce::String& revisionToken() const` | 业务／适配 | [MaterialAnnotationSession.h:98](../juce/src/MaterialAnnotationSession.h#L98) |
| `std::function<bool(const std::vector<SampleRegionSetting>&, juce::String&)> validatePublication` | 业务／适配 | [MaterialAnnotationSession.h:100](../juce/src/MaterialAnnotationSession.h#L100) |

## MaterialPronunciationCatalog（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool continuousRows(const std::vector<SampleRegionSetting>& completeRows, const juce::String& leftRegion, const juce::String& rightRegion, juce::String& error)` | 业务／适配 | [MaterialPronunciationCatalog.h:49](../juce/src/MaterialPronunciationCatalog.h#L49) |
| `static bool matchSequences(const std::vector<Entry>&, const juce::StringArray& remainingLyrics, std::vector<Sequence>&, juce::String& error, Cancel cancel = {})` | 业务／适配 | [MaterialPronunciationCatalog.h:52](../juce/src/MaterialPronunciationCatalog.h#L52) |
| `static Result index(const std::vector<Root>& roots, Cancel cancel = {})` | 业务／适配 | [MaterialPronunciationCatalog.h:58](../juce/src/MaterialPronunciationCatalog.h#L58) |
| `static bool resolve(const Entry& selected, Entry& current, juce::String& error, std::vector<SampleRegionSetting>* fullRows = nullptr)` | 业务／适配 | [MaterialPronunciationCatalog.h:96](../juce/src/MaterialPronunciationCatalog.h#L96) |

## ProjectMaterialRegistration（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool resolveOwnerScope(const ProjectData&, const OwnerScope&, std::vector<Locator>& selected, juce::String& error)` | 业务／适配 | [ProjectMaterialRegistration.h:25](../juce/src/ProjectMaterialRegistration.h#L25) |
| `static Plan prepare(const ProjectData&, std::uint64_t expectedRevision, const juce::File& destinationParent, const juce::String& newFolderName, const std::vector<VariantFacts>&, const Fingerprint&, Cancel = {}, const OwnerScope& selectedOwners = std::nullopt)` | 业务／适配 | [ProjectMaterialRegistration.h:78](../juce/src/ProjectMaterialRegistration.h#L78) |
| `static bool makeCandidate(const ProjectData&, const Plan&, const Fingerprint&, ProjectData& candidate, juce::String& error)` | 业务／适配 | [ProjectMaterialRegistration.h:84](../juce/src/ProjectMaterialRegistration.h#L84) |
| `static std::unique_ptr<Lease> stage(const Plan&, juce::String& error, Cancel = {})` | 业务／适配 | [ProjectMaterialRegistration.h:121](../juce/src/ProjectMaterialRegistration.h#L121) |

## OttoMaterialIO（16 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File findManifest(const juce::File& audio)` | 业务／适配 | [OttoMaterialIO.h:35](../juce/src/OttoMaterialIO.h#L35) |
| `static bool loadAudio(const juce::File& manifest, const juce::File& audio, std::vector<SampleRegionSetting>& rows, juce::String& error, juce::String* loadedFingerprint = nullptr, const juce::String& audioId = {})` | 业务／适配 | [OttoMaterialIO.h:39](../juce/src/OttoMaterialIO.h#L39) |
| `static bool saveAudio(const juce::File& manifest, const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& expectedFingerprint = {}, const juce::String& audioId = {})` | 业务／适配 | [OttoMaterialIO.h:43](../juce/src/OttoMaterialIO.h#L43) |
| `static bool containsAudio(const juce::File& manifest, const juce::File& audio, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:48](../juce/src/OttoMaterialIO.h#L48) |
| `static bool listAudioVariants(const juce::File& manifest, const juce::File& audio, std::vector<Audio>& variants, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:51](../juce/src/OttoMaterialIO.h#L51) |
| `static bool replaceAudio(Document& document, const juce::File& manifest, const juce::File& audio, const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& audioId = {})` | 业务／适配 | [OttoMaterialIO.h:57](../juce/src/OttoMaterialIO.h#L57) |
| `static bool replaceAudios(Document& document, const juce::File& manifest, const std::vector<AudioReplacement>& replacements, juce::String& error, const std::vector<juce::String>& removeAudioIds = {})` | 业务／适配 | [OttoMaterialIO.h:77](../juce/src/OttoMaterialIO.h#L77) |
| `static bool decode(const juce::String& text, Document& document, juce::String& error,unsigned preparationWorkers=0)` | 业务／适配 | [OttoMaterialIO.h:84](../juce/src/OttoMaterialIO.h#L84) |
| `static bool encode(const Document& document, juce::String& text, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:85](../juce/src/OttoMaterialIO.h#L85) |
| `static bool encodeWitnesses(const std::vector<Audio>&,std::vector<juce::String>& texts, juce::String& error,unsigned preparationWorkers=0)` | 业务／适配 | [OttoMaterialIO.h:90](../juce/src/OttoMaterialIO.h#L90) |
| `static bool validate(const Document& document, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:92](../juce/src/OttoMaterialIO.h#L92) |
| `static std::shared_ptr<const Document> sharedDocument(const juce::File& manifest, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:97](../juce/src/OttoMaterialIO.h#L97) |
| `static bool validateSharedManifest(const juce::File& manifest, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:100](../juce/src/OttoMaterialIO.h#L100) |
| `static void clearSharedDocuments()` | 业务／适配 | [OttoMaterialIO.h:101](../juce/src/OttoMaterialIO.h#L101) |
| `static bool saveDocument(const juce::File& manifest, Document& document, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:102](../juce/src/OttoMaterialIO.h#L102) |
| `static bool loadDocument(const juce::File& manifest, Document& document, juce::String& error)` | 业务／适配 | [OttoMaterialIO.h:103](../juce/src/OttoMaterialIO.h#L103) |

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
| `static juce::var inspectTracks(const juce::File& file, juce::String& error)` | 业务／适配 | [backend/MelodyneImporter.h:68](../juce/src/backend/MelodyneImporter.h#L68) |
| `static juce::var inspectJoinGraph(const juce::File& file,juce::String& error)` | 业务／适配 | [backend/MelodyneImporter.h:71](../juce/src/backend/MelodyneImporter.h#L71) |
| `static std::optional<MelodyneImportResult> importProject(const juce::File& file, juce::String& error, Progress progress = {}, MelodyneImportOptions options = {})` | 业务／适配 | [backend/MelodyneImporter.h:74](../juce/src/backend/MelodyneImporter.h#L74) |
| `static std::vector<MelodyneConsonantMapping> consonantCandidates(const std::vector<NoteData>& notes)` | 业务／适配 | [backend/MelodyneImporter.h:81](../juce/src/backend/MelodyneImporter.h#L81) |

## UstImporter（5 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static UstProject parse(const juce::String& text, juce::StringArray& warnings)` | 业务／适配 | [backend/UstImporter.h:134](../juce/src/backend/UstImporter.h#L134) |
| `static juce::String decode(const juce::MemoryBlock& bytes, juce::String& encodingUsed)` | 业务／适配 | [backend/UstImporter.h:144](../juce/src/backend/UstImporter.h#L144) |
| `static juce::String decode(const juce::MemoryBlock& bytes, juce::String& encodingUsed, int localCodePage)` | 业务／适配 | [backend/UstImporter.h:148](../juce/src/backend/UstImporter.h#L148) |
| `static std::optional<UstProject> read(const juce::File& file, juce::String& error, juce::StringArray& warnings, int encoding = 0)` | 业务／适配 | [backend/UstImporter.h:152](../juce/src/backend/UstImporter.h#L152) |
| `static constexpr double quarterNotes(int ticks)` | 业务／适配 | [backend/UstImporter.h:158](../juce/src/backend/UstImporter.h#L158) |

## UstxImporter（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static std::optional<UstProject> parse( std::string_view utf8, juce::String& error, juce::StringArray& warnings)` | 业务／适配 | [backend/UstxImporter.h:25](../juce/src/backend/UstxImporter.h#L25) |
| `static std::optional<UstProject> read( const juce::File& file, juce::String& error, juce::StringArray& warnings)` | 业务／适配 | [backend/UstxImporter.h:27](../juce/src/backend/UstxImporter.h#L27) |

## Mld3Renderer（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `juce::AudioBuffer<float> render(const Mld3RenderRequest& request) const` | 业务／适配 | [backend/Mld3Renderer.h:39](../juce/src/backend/Mld3Renderer.h#L39) |

## Mld5Renderer（4 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static constexpr const char* implementationIdFor(bool useNativeGrid) noexcept` | 业务／适配 | [backend/Mld5Renderer.h:104](../juce/src/backend/Mld5Renderer.h#L104) |
| `static ControlSnapshot diagnosticControlAt(const Mld5RenderRequest&,double seconds)` | 诊断 | [backend/Mld5Renderer.h:107](../juce/src/backend/Mld5Renderer.h#L107) |
| `juce::AudioBuffer<float> renderSampledElement(const Mld5SampledElementRequest&, juce::String* error=nullptr) const` | 业务／适配 | [backend/Mld5Renderer.h:108](../juce/src/backend/Mld5Renderer.h#L108) |
| `juce::AudioBuffer<float> render(const Mld5RenderRequest& request, juce::String* error=nullptr) const` | 业务／适配 | [backend/Mld5Renderer.h:110](../juce/src/backend/Mld5Renderer.h#L110) |

## WorldRenderer（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::AudioBuffer<float> renderAssembly( const std::vector<NsfHifiganSourcePart>& assembly, int targetSamples, double sampleRate, double framePeriodMs, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, juce::AudioBuffer<float>* noiseOutput = nullptr, double referencePitchHz = 440.0)` | 业务／适配 | [backend/WorldRenderer.h:21](../juce/src/backend/WorldRenderer.h#L21) |
| `static juce::AudioBuffer<float> render( const juce::AudioBuffer<float>& source, int targetSamples, double sampleRate, double framePeriodMs, const std::vector<float>& sourceMidi, const std::vector<float>& targetMidi, const std::vector<float>& formantSemitones, const std::vector<WorldTimeMapPoint>& timeMap, juce::AudioBuffer<float>* noiseOutput = nullptr, double referencePitchHz = 440.0)` | 业务／适配 | [backend/WorldRenderer.h:28](../juce/src/backend/WorldRenderer.h#L28) |

## WcsNativeRenderer（2 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static juce::File executable()` | 业务／适配 | [backend/WcsNativeRenderer.h:13](../juce/src/backend/WcsNativeRenderer.h#L13) |
| `static juce::AudioBuffer<float> render( const juce::AudioBuffer<float>& source, int targetSamples, double sampleRate, const Mld5FileRenderRequest& request, juce::AudioBuffer<float>* noiseOutput = nullptr, const std::function<bool()>& cancel = {}, Components* evidence = nullptr,juce::String* route=nullptr)` | 业务／适配 | [backend/WcsNativeRenderer.h:27](../juce/src/backend/WcsNativeRenderer.h#L27) |

## JapanesePhonemeAsr（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool transcribe(const AnnotationAudio&, const juce::File& modelDirectory, const OrtExecutionConfig&, JapaneseAsrResult&, juce::String& error, const AnnotationCancel& cancel = {})` | 业务／适配 | [backend/JapanesePhonemeAsr.h:17](../juce/src/backend/JapanesePhonemeAsr.h#L17) |

## TifaJapaneseAligner（1 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `static bool align(const AnnotationAudio&, const juce::StringArray& phones, const std::vector<std::int64_t>& groups, const juce::File& modelDirectory, const OrtExecutionConfig&, TifaAlignmentResult&, juce::String& error, const AnnotationCancel& cancel = {})` | 业务／适配 | [backend/TifaJapaneseAligner.h:25](../juce/src/backend/TifaJapaneseAligner.h#L25) |

## I18n（14 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `I18n()` | 生命周期 | [I18n.h:12](../juce/src/I18n.h#L12) |
| `void setLanguage(Language languageToUse)` | 业务／适配 | [I18n.h:13](../juce/src/I18n.h#L13) |
| `static juce::String uiText(const char* sourceLiteral)` | 业务／适配 | [I18n.h:15](../juce/src/I18n.h#L15) |
| `Language getLanguage() const` | 业务／适配 | [I18n.h:16](../juce/src/I18n.h#L16) |
| `juce::String text(const juce::String& key) const` | 业务／适配 | [I18n.h:17](../juce/src/I18n.h#L17) |
| `juce::String text(const char* utf8Key) const` | 业务／适配 | [I18n.h:18](../juce/src/I18n.h#L18) |
| `static juce::File translationFile()` | 业务／适配 | [I18n.h:27](../juce/src/I18n.h#L27) |
| `static LoadReport loadTranslations(const juce::File& file = translationFile())` | 业务／适配 | [I18n.h:28](../juce/src/I18n.h#L28) |
| `static bool exportTranslations(const juce::File& file, juce::String& error, const juce::StringArray& extraLiterals = {})` | 业务／适配 | [I18n.h:31](../juce/src/I18n.h#L31) |
| `static int builtInRowCount()` | 业务／适配 | [I18n.h:33](../juce/src/I18n.h#L33) |
| `static juce::StringArray missingTranslationKeys()` | 业务／适配 | [I18n.h:34](../juce/src/I18n.h#L34) |
| `static void clearMissingTranslationKeys()` | 业务／适配 | [I18n.h:35](../juce/src/I18n.h#L35) |
| `static juce::String message(const juce::String& diagnostic)` | 业务／适配 | [I18n.h:38](../juce/src/I18n.h#L38) |
| `static juce::String pairText(const char* zh, const char* en, Language)` | 业务／适配 | [I18n.h:41](../juce/src/I18n.h#L41) |

## NativeMaterialWaveformEditor（120 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `NativeMaterialWaveformEditor(VoicebankOtoEntry entry, bool jieMode, bool mouMode, std::function<void()> savedCallback)` | 生命周期 | [NativeMaterialWaveformEditor.h:31](../juce/src/NativeMaterialWaveformEditor.h#L31) |
| `~NativeMaterialWaveformEditor() override` | 生命周期 | [NativeMaterialWaveformEditor.h:34](../juce/src/NativeMaterialWaveformEditor.h#L34) |
| `static std::unique_ptr<NativeMaterialWaveformEditor> forMaterial( const juce::File& audio, const juce::File& manifest, I18n& strings, std::function<void(const std::vector<SampleRegionSetting>&)> onSaved, bool quick = false, juce::String* error = nullptr, const juce::String& selectedAudioId = {})` | 业务／适配 | [NativeMaterialWaveformEditor.h:37](../juce/src/NativeMaterialWaveformEditor.h#L37) |
| `bool enableNoteScope(NoteScopeBinding, EditScope initial, juce::String& error)` | 业务／适配 | [NativeMaterialWaveformEditor.h:46](../juce/src/NativeMaterialWaveformEditor.h#L46) |
| `bool refreshNoteScopeBinding(juce::String& error)` | 业务／适配 | [NativeMaterialWaveformEditor.h:47](../juce/src/NativeMaterialWaveformEditor.h#L47) |
| `juce::String diagnosticNoteContextId() const` | 诊断 | [NativeMaterialWaveformEditor.h:48](../juce/src/NativeMaterialWaveformEditor.h#L48) |
| `bool setEditScope(EditScope, juce::String& error)` | 业务／适配 | [NativeMaterialWaveformEditor.h:50](../juce/src/NativeMaterialWaveformEditor.h#L50) |
| `bool discardAndSetEditScope(EditScope, juce::String& error)` | 业务／适配 | [NativeMaterialWaveformEditor.h:51](../juce/src/NativeMaterialWaveformEditor.h#L51) |
| `bool restoreLocal(juce::String& error)` | 业务／适配 | [NativeMaterialWaveformEditor.h:52](../juce/src/NativeMaterialWaveformEditor.h#L52) |
| `EditScope editScope() const` | 业务／适配 | [NativeMaterialWaveformEditor.h:53](../juce/src/NativeMaterialWaveformEditor.h#L53) |
| `bool diagnosticScopeDirty() const` | 诊断 | [NativeMaterialWaveformEditor.h:54](../juce/src/NativeMaterialWaveformEditor.h#L54) |
| `std::function<void(const juce::File& audio,const juce::File& manifest)> onRequestJapaneseAutoAnnotation` | 业务／适配 | [NativeMaterialWaveformEditor.h:55](../juce/src/NativeMaterialWaveformEditor.h#L55) |
| `bool hasMaterialNoteContext() const` | 业务／适配 | [NativeMaterialWaveformEditor.h:56](../juce/src/NativeMaterialWaveformEditor.h#L56) |
| `juce::String materialAudioVariantId() const` | 业务／适配 | [NativeMaterialWaveformEditor.h:57](../juce/src/NativeMaterialWaveformEditor.h#L57) |
| `bool retargetCleanSourceVariant(const juce::File& manifest,const juce::String& exactAudioId,juce::String& error)` | 业务／适配 | [NativeMaterialWaveformEditor.h:58](../juce/src/NativeMaterialWaveformEditor.h#L58) |
| `void setMaterialSourcePublicationCallbacks(std::function<void(const std::vector<SampleRegionSetting>&)> saved, std::function<bool(const std::vector<SampleRegionSetting>&,juce::String&)> preflight)` | 业务／适配 | [NativeMaterialWaveformEditor.h:59](../juce/src/NativeMaterialWaveformEditor.h#L59) |
| `juce::File materialSourceAudio() const` | 业务／适配 | [NativeMaterialWaveformEditor.h:61](../juce/src/NativeMaterialWaveformEditor.h#L61) |
| `bool hasUnpublishedMaterialEdits() const` | 业务／适配 | [NativeMaterialWaveformEditor.h:62](../juce/src/NativeMaterialWaveformEditor.h#L62) |
| `void notifyExternalSourceChange()` | 业务／适配 | [NativeMaterialWaveformEditor.h:65](../juce/src/NativeMaterialWaveformEditor.h#L65) |
| `void diagnosticEdgeFields(bool enabled,const juce::String& entryMs,const juce::String& exitMs,bool notify = true)` | 诊断 | [NativeMaterialWaveformEditor.h:66](../juce/src/NativeMaterialWaveformEditor.h#L66) |
| `bool diagnosticCommitEdgeFields(juce::String& error)` | 诊断 | [NativeMaterialWaveformEditor.h:67](../juce/src/NativeMaterialWaveformEditor.h#L67) |
| `std::optional<juce::Point<float>> diagnosticWaveformEdgeHandle(bool entry) const` | 诊断 | [NativeMaterialWaveformEditor.h:69](../juce/src/NativeMaterialWaveformEditor.h#L69) |
| `void diagnosticDragWaveformEdge(bool entry, juce::Point<float> to)` | 诊断 | [NativeMaterialWaveformEditor.h:70](../juce/src/NativeMaterialWaveformEditor.h#L70) |
| `juce::String diagnosticEdgeEntryText() const` | 诊断 | [NativeMaterialWaveformEditor.h:71](../juce/src/NativeMaterialWaveformEditor.h#L71) |
| `bool diagnosticEdgeControlsEnabled() const` | 诊断 | [NativeMaterialWaveformEditor.h:72](../juce/src/NativeMaterialWaveformEditor.h#L72) |
| `juce::var diagnosticEdgeFieldState() const` | 诊断 | [NativeMaterialWaveformEditor.h:73](../juce/src/NativeMaterialWaveformEditor.h#L73) |
| `void diagnosticEdgeHistory(bool undo)` | 诊断 | [NativeMaterialWaveformEditor.h:74](../juce/src/NativeMaterialWaveformEditor.h#L74) |
| `bool requestJapaneseAutoAnnotation()` | 业务／适配 | [NativeMaterialWaveformEditor.h:76](../juce/src/NativeMaterialWaveformEditor.h#L76) |
| `void setPublicationValidator(std::function<bool( const std::vector<SampleRegionSetting>&, juce::String&)> validator)` | 业务／适配 | [NativeMaterialWaveformEditor.h:78](../juce/src/NativeMaterialWaveformEditor.h#L78) |
| `bool selectMaterialPronunciation(const juce::String& regionId, bool detail = false)` | 业务／适配 | [NativeMaterialWaveformEditor.h:80](../juce/src/NativeMaterialWaveformEditor.h#L80) |
| `bool focusMaterialSourceRange(juce::Range<double>,bool detail=false)` | 业务／适配 | [NativeMaterialWaveformEditor.h:81](../juce/src/NativeMaterialWaveformEditor.h#L81) |
| `auto diagnosticSourcePreviewRange() const` | 诊断 | [NativeMaterialWaveformEditor.h:82](../juce/src/NativeMaterialWaveformEditor.h#L82) |
| `bool diagnosticMaterialOverview() const` | 诊断 | [NativeMaterialWaveformEditor.h:83](../juce/src/NativeMaterialWaveformEditor.h#L83) |
| `bool diagnosticOuterRangeLocked() const` | 诊断 | [NativeMaterialWaveformEditor.h:84](../juce/src/NativeMaterialWaveformEditor.h#L84) |
| `bool diagnosticMaterialBack()` | 诊断 | [NativeMaterialWaveformEditor.h:85](../juce/src/NativeMaterialWaveformEditor.h#L85) |
| `std::vector<SampleRegionSetting> diagnosticMaterialRows() const` | 诊断 | [NativeMaterialWaveformEditor.h:86](../juce/src/NativeMaterialWaveformEditor.h#L86) |
| `void diagnosticMaterialMode(int id)` | 诊断 | [NativeMaterialWaveformEditor.h:87](../juce/src/NativeMaterialWaveformEditor.h#L87) |
| `void diagnosticDragMaterialBoundary(int index, double seconds)` | 诊断 | [NativeMaterialWaveformEditor.h:88](../juce/src/NativeMaterialWaveformEditor.h#L88) |
| `bool diagnosticCreateMaterialAlias(double start, double end, const juce::String& alias, juce::String& error)` | 诊断 | [NativeMaterialWaveformEditor.h:89](../juce/src/NativeMaterialWaveformEditor.h#L89) |
| `bool diagnosticRemoveMaterialAlias(const juce::String& id, const juce::String& alias, juce::String& error)` | 诊断 | [NativeMaterialWaveformEditor.h:90](../juce/src/NativeMaterialWaveformEditor.h#L90) |
| `void diagnosticMaterialAdjacent(bool enabled)` | 诊断 | [NativeMaterialWaveformEditor.h:91](../juce/src/NativeMaterialWaveformEditor.h#L91) |
| `juce::Component* diagnosticMaterialOverviewWaveform()` | 诊断 | [NativeMaterialWaveformEditor.h:92](../juce/src/NativeMaterialWaveformEditor.h#L92) |
| `void diagnosticSetNoteView(bool visible)` | 诊断 | [NativeMaterialWaveformEditor.h:95](../juce/src/NativeMaterialWaveformEditor.h#L95) |
| `bool diagnosticNoteViewVisible() const` | 诊断 | [NativeMaterialWaveformEditor.h:96](../juce/src/NativeMaterialWaveformEditor.h#L96) |
| `int diagnosticNoteViewBlobCount() const` | 诊断 | [NativeMaterialWaveformEditor.h:97](../juce/src/NativeMaterialWaveformEditor.h#L97) |
| `bool diagnosticNoteViewMeasured() const` | 诊断 | [NativeMaterialWaveformEditor.h:98](../juce/src/NativeMaterialWaveformEditor.h#L98) |
| `std::optional<float> diagnosticNoteViewBlobPitch(int row) const` | 诊断 | [NativeMaterialWaveformEditor.h:99](../juce/src/NativeMaterialWaveformEditor.h#L99) |
| `bool diagnosticNoteViewClick(int row, bool doubleClick, bool toggle = false)` | 诊断 | [NativeMaterialWaveformEditor.h:100](../juce/src/NativeMaterialWaveformEditor.h#L100) |
| `std::vector<juce::String> diagnosticOverviewSelectedIds() const` | 诊断 | [NativeMaterialWaveformEditor.h:101](../juce/src/NativeMaterialWaveformEditor.h#L101) |
| `bool diagnosticMaterialDetail() const` | 诊断 | [NativeMaterialWaveformEditor.h:102](../juce/src/NativeMaterialWaveformEditor.h#L102) |
| `void diagnosticMaterialAliasText(const juce::String& text)` | 诊断 | [NativeMaterialWaveformEditor.h:103](../juce/src/NativeMaterialWaveformEditor.h#L103) |
| `void diagnosticCreateSelectedMaterialAlias()` | 诊断 | [NativeMaterialWaveformEditor.h:104](../juce/src/NativeMaterialWaveformEditor.h#L104) |
| `void diagnosticPronunciationKind(int id)` | 诊断 | [NativeMaterialWaveformEditor.h:105](../juce/src/NativeMaterialWaveformEditor.h#L105) |
| `void diagnosticSimplifiedConsonant(bool enabled)` | 诊断 | [NativeMaterialWaveformEditor.h:106](../juce/src/NativeMaterialWaveformEditor.h#L106) |
| `void diagnosticConsonantGap(const juce::String& milliseconds)` | 诊断 | [NativeMaterialWaveformEditor.h:107](../juce/src/NativeMaterialWaveformEditor.h#L107) |
| `void diagnosticDragMaterialAlignmentTo(double milliseconds)` | 诊断 | [NativeMaterialWaveformEditor.h:108](../juce/src/NativeMaterialWaveformEditor.h#L108) |
| `void diagnosticDragMaterialConsonantTo(double milliseconds)` | 诊断 | [NativeMaterialWaveformEditor.h:109](../juce/src/NativeMaterialWaveformEditor.h#L109) |
| `void diagnosticBeginMaterialVowelSplit()` | 诊断 | [NativeMaterialWaveformEditor.h:110](../juce/src/NativeMaterialWaveformEditor.h#L110) |
| `bool diagnosticConfirmMaterialVowelSplit(const juce::String& leftName, const juce::String& rightName)` | 诊断 | [NativeMaterialWaveformEditor.h:111](../juce/src/NativeMaterialWaveformEditor.h#L111) |
| `void diagnosticCancelMaterialVowelSplit()` | 诊断 | [NativeMaterialWaveformEditor.h:112](../juce/src/NativeMaterialWaveformEditor.h#L112) |
| `bool diagnosticSplitMaterialVowel(const juce::String& leftName, const juce::String& rightName)` | 诊断 | [NativeMaterialWaveformEditor.h:113](../juce/src/NativeMaterialWaveformEditor.h#L113) |
| `void diagnosticSelectMaterialVowel(int ordinal)` | 诊断 | [NativeMaterialWaveformEditor.h:114](../juce/src/NativeMaterialWaveformEditor.h#L114) |
| `bool diagnosticEditMaterialVowel(const juce::String& name, const juce::String& weight)` | 诊断 | [NativeMaterialWaveformEditor.h:115](../juce/src/NativeMaterialWaveformEditor.h#L115) |
| `juce::StringArray diagnosticMaterialVowelItems() const` | 诊断 | [NativeMaterialWaveformEditor.h:116](../juce/src/NativeMaterialWaveformEditor.h#L116) |
| `static std::unique_ptr<NativeMaterialWaveformEditor> forNote( ProjectModel& project, const juce::String& noteId, juce::String& error)` | 业务／适配 | [NativeMaterialWaveformEditor.h:123](../juce/src/NativeMaterialWaveformEditor.h#L123) |
| `static std::unique_ptr<NativeMaterialWaveformEditor> forClassicNote( ProjectModel&, const juce::String& noteId, I18n&, const backend::UtauRenderer::ResolvedSample&, std::uint64_t resolvedAtRevision, juce::String& error, EditScope initial = EditScope::thisNote, const juce::String& selectedAudioId = {}, const juce::String& selectedRegionId = {}, std::function<void(const std::vector<SampleRegionSetting>&)> onSourceSaved = {})` | 业务／适配 | [NativeMaterialWaveformEditor.h:127](../juce/src/NativeMaterialWaveformEditor.h#L127) |
| `bool diagnosticClassicScalarScope() const` | 诊断 | [NativeMaterialWaveformEditor.h:133](../juce/src/NativeMaterialWaveformEditor.h#L133) |
| `bool diagnosticNativeAuthoringEnabled() const` | 诊断 | [NativeMaterialWaveformEditor.h:135](../juce/src/NativeMaterialWaveformEditor.h#L135) |
| `const VoicebankOtoEntry& originalEntry() const` | 业务／适配 | [NativeMaterialWaveformEditor.h:137](../juce/src/NativeMaterialWaveformEditor.h#L137) |
| `void saveToNoteInstead(std::function<void(const VoicebankOtoEntry&)> handoff)` | 业务／适配 | [NativeMaterialWaveformEditor.h:140](../juce/src/NativeMaterialWaveformEditor.h#L140) |
| `void stopPlaybackPreview()` | 业务／适配 | [NativeMaterialWaveformEditor.h:161](../juce/src/NativeMaterialWaveformEditor.h#L161) |
| `void setPlaybackHost(PlaybackHost host)` | 业务／适配 | [NativeMaterialWaveformEditor.h:162](../juce/src/NativeMaterialWaveformEditor.h#L162) |
| `void diagnosticSave()` | 诊断 | [NativeMaterialWaveformEditor.h:165](../juce/src/NativeMaterialWaveformEditor.h#L165) |
| `juce::String diagnosticSaveCaption() const` | 诊断 | [NativeMaterialWaveformEditor.h:166](../juce/src/NativeMaterialWaveformEditor.h#L166) |
| `bool diagnosticHasPlaybackHost() const` | 诊断 | [NativeMaterialWaveformEditor.h:175](../juce/src/NativeMaterialWaveformEditor.h#L175) |
| `void diagnosticPressPlay()` | 诊断 | [NativeMaterialWaveformEditor.h:176](../juce/src/NativeMaterialWaveformEditor.h#L176) |
| `juce::String diagnosticPlayCaption() const` | 诊断 | [NativeMaterialWaveformEditor.h:177](../juce/src/NativeMaterialWaveformEditor.h#L177) |
| `bool diagnosticPreviewPlaying() const` | 诊断 | [NativeMaterialWaveformEditor.h:181](../juce/src/NativeMaterialWaveformEditor.h#L181) |
| `bool diagnosticPreviewAttached() const` | 诊断 | [NativeMaterialWaveformEditor.h:182](../juce/src/NativeMaterialWaveformEditor.h#L182) |
| `std::optional<double> diagnosticPlayheadMs() const` | 诊断 | [NativeMaterialWaveformEditor.h:183](../juce/src/NativeMaterialWaveformEditor.h#L183) |
| `int diagnosticPullPreview(juce::AudioBuffer<float>& out, double outputRate, double maxSeconds)` | 诊断 | [NativeMaterialWaveformEditor.h:187](../juce/src/NativeMaterialWaveformEditor.h#L187) |
| `void setSaveOverride(std::function<bool(const VoicebankOtoEntry&, juce::String&)> handler)` | 业务／适配 | [NativeMaterialWaveformEditor.h:194](../juce/src/NativeMaterialWaveformEditor.h#L194) |
| `void paint(juce::Graphics& g) override` | 业务／适配 | [NativeMaterialWaveformEditor.h:199](../juce/src/NativeMaterialWaveformEditor.h#L199) |
| `void resized() override` | 业务／适配 | [NativeMaterialWaveformEditor.h:200](../juce/src/NativeMaterialWaveformEditor.h#L200) |
| `void lookAndFeelChanged() override` | 业务／适配 | [NativeMaterialWaveformEditor.h:201](../juce/src/NativeMaterialWaveformEditor.h#L201) |
| `juce::String diagnosticParameterText(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:203](../juce/src/NativeMaterialWaveformEditor.h#L203) |
| `void diagnosticSetRegionCount(int count)` | 诊断 | [NativeMaterialWaveformEditor.h:210](../juce/src/NativeMaterialWaveformEditor.h#L210) |
| `int diagnosticRegionCount() const` | 诊断 | [NativeMaterialWaveformEditor.h:211](../juce/src/NativeMaterialWaveformEditor.h#L211) |
| `juce::String diagnosticClasses() const` | 诊断 | [NativeMaterialWaveformEditor.h:212](../juce/src/NativeMaterialWaveformEditor.h#L212) |
| `void diagnosticTickConsonant(int index, bool consonant)` | 诊断 | [NativeMaterialWaveformEditor.h:213](../juce/src/NativeMaterialWaveformEditor.h#L213) |
| `bool diagnosticConsonantTicked(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:217](../juce/src/NativeMaterialWaveformEditor.h#L217) |
| `bool diagnosticConsonantEnabled(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:222](../juce/src/NativeMaterialWaveformEditor.h#L222) |
| `juce::String diagnosticRegionName(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:227](../juce/src/NativeMaterialWaveformEditor.h#L227) |
| `bool diagnosticParameterAttached(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:230](../juce/src/NativeMaterialWaveformEditor.h#L230) |
| `juce::String diagnosticParameterLabel(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:238](../juce/src/NativeMaterialWaveformEditor.h#L238) |
| `bool diagnosticParameterShown(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:244](../juce/src/NativeMaterialWaveformEditor.h#L244) |
| `void diagnosticDragOffsetTo(double ms)` | 诊断 | [NativeMaterialWaveformEditor.h:249](../juce/src/NativeMaterialWaveformEditor.h#L249) |
| `void diagnosticDragBoundary(int index, double ms)` | 诊断 | [NativeMaterialWaveformEditor.h:254](../juce/src/NativeMaterialWaveformEditor.h#L254) |
| `juce::String diagnosticHandleAtX(float x) const` | 诊断 | [NativeMaterialWaveformEditor.h:259](../juce/src/NativeMaterialWaveformEditor.h#L259) |
| `float diagnosticXForBoundary(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:263](../juce/src/NativeMaterialWaveformEditor.h#L263) |
| `double diagnosticBoundaryMs(int index) const` | 诊断 | [NativeMaterialWaveformEditor.h:267](../juce/src/NativeMaterialWaveformEditor.h#L267) |
| `double diagnosticEntrySpanMs() const` | 诊断 | [NativeMaterialWaveformEditor.h:272](../juce/src/NativeMaterialWaveformEditor.h#L272) |
| `void diagnosticTypeParameter(int index, const juce::String& text)` | 诊断 | [NativeMaterialWaveformEditor.h:274](../juce/src/NativeMaterialWaveformEditor.h#L274) |
| `bool diagnosticZoomCaptionsFit(juce::String* report = nullptr) const` | 诊断 | [NativeMaterialWaveformEditor.h:283](../juce/src/NativeMaterialWaveformEditor.h#L283) |
| `void diagnosticZoomOut()` | 诊断 | [NativeMaterialWaveformEditor.h:284](../juce/src/NativeMaterialWaveformEditor.h#L284) |
| `double diagnosticTotalMs() const` | 诊断 | [NativeMaterialWaveformEditor.h:285](../juce/src/NativeMaterialWaveformEditor.h#L285) |
| `double diagnosticVisibleMs() const` | 诊断 | [NativeMaterialWaveformEditor.h:286](../juce/src/NativeMaterialWaveformEditor.h#L286) |
| `juce::Rectangle<int> diagnosticScrollBounds() const` | 诊断 | [NativeMaterialWaveformEditor.h:287](../juce/src/NativeMaterialWaveformEditor.h#L287) |
| `bool diagnosticScrollEnabled() const` | 诊断 | [NativeMaterialWaveformEditor.h:288](../juce/src/NativeMaterialWaveformEditor.h#L288) |
| `bool diagnosticAnalysisReady()` | 诊断 | [NativeMaterialWaveformEditor.h:289](../juce/src/NativeMaterialWaveformEditor.h#L289) |
| `std::shared_ptr<const backend::OtoAudioAnalysisData> diagnosticAnalysis() const` | 诊断 | [NativeMaterialWaveformEditor.h:290](../juce/src/NativeMaterialWaveformEditor.h#L290) |
| `void diagnosticSetAnalysisLayers(bool spectrum, bool f0)` | 诊断 | [NativeMaterialWaveformEditor.h:291](../juce/src/NativeMaterialWaveformEditor.h#L291) |
| `juce::Rectangle<int> diagnosticSpectrumBounds() const` | 诊断 | [NativeMaterialWaveformEditor.h:297](../juce/src/NativeMaterialWaveformEditor.h#L297) |
| `juce::Rectangle<int> diagnosticWaveformBounds() const` | 诊断 | [NativeMaterialWaveformEditor.h:298](../juce/src/NativeMaterialWaveformEditor.h#L298) |
| `float diagnosticXForTime(double ms) const` | 诊断 | [NativeMaterialWaveformEditor.h:299](../juce/src/NativeMaterialWaveformEditor.h#L299) |
| `void diagnosticZoomIn()` | 诊断 | [NativeMaterialWaveformEditor.h:300](../juce/src/NativeMaterialWaveformEditor.h#L300) |
| `void diagnosticScrollTo(double ms)` | 诊断 | [NativeMaterialWaveformEditor.h:301](../juce/src/NativeMaterialWaveformEditor.h#L301) |
| `juce::Component& diagnosticWaveformComponent()` | 诊断 | [NativeMaterialWaveformEditor.h:302](../juce/src/NativeMaterialWaveformEditor.h#L302) |
| `juce::String diagnosticPitchReadout() const` | 诊断 | [NativeMaterialWaveformEditor.h:303](../juce/src/NativeMaterialWaveformEditor.h#L303) |
| `juce::String diagnosticPitchTimeReadout() const` | 诊断 | [NativeMaterialWaveformEditor.h:304](../juce/src/NativeMaterialWaveformEditor.h#L304) |

## OtoWaveformEditorComponent（103 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `OtoWaveformEditorComponent(VoicebankOtoEntry entry, bool jieMode, bool mouMode, std::function<void()> savedCallback)` | 生命周期 | [OtoWaveformEditorComponent.h:31](../juce/src/OtoWaveformEditorComponent.h#L31) |
| `~OtoWaveformEditorComponent() override` | 生命周期 | [OtoWaveformEditorComponent.h:34](../juce/src/OtoWaveformEditorComponent.h#L34) |
| `static std::unique_ptr<OtoWaveformEditorComponent> forVoicebankSample( const juce::File& root, UtauMode mode, const backend::UtauRenderer::ResolvedSample& sample, std::function<void()> onSaved, juce::String& error)` | 业务／适配 | [OtoWaveformEditorComponent.h:37](../juce/src/OtoWaveformEditorComponent.h#L37) |
| `static std::unique_ptr<OtoWaveformEditorComponent> forMaterial( const juce::File& audio, const juce::File& manifest, I18n& strings, std::function<void(const std::vector<SampleRegionSetting>&)> onSaved, bool quick = false, juce::String* error = nullptr, const juce::String& selectedAudioId = {})` | 业务／适配 | [OtoWaveformEditorComponent.h:42](../juce/src/OtoWaveformEditorComponent.h#L42) |
| `bool enableNoteScope(NoteScopeBinding, EditScope initial, juce::String& error)` | 业务／适配 | [OtoWaveformEditorComponent.h:51](../juce/src/OtoWaveformEditorComponent.h#L51) |
| `bool refreshNoteScopeBinding(juce::String& error)` | 业务／适配 | [OtoWaveformEditorComponent.h:52](../juce/src/OtoWaveformEditorComponent.h#L52) |
| `juce::String diagnosticNoteContextId() const` | 诊断 | [OtoWaveformEditorComponent.h:53](../juce/src/OtoWaveformEditorComponent.h#L53) |
| `bool setEditScope(EditScope, juce::String& error)` | 业务／适配 | [OtoWaveformEditorComponent.h:55](../juce/src/OtoWaveformEditorComponent.h#L55) |
| `bool discardAndSetEditScope(EditScope, juce::String& error)` | 业务／适配 | [OtoWaveformEditorComponent.h:56](../juce/src/OtoWaveformEditorComponent.h#L56) |
| `bool restoreLocal(juce::String& error)` | 业务／适配 | [OtoWaveformEditorComponent.h:57](../juce/src/OtoWaveformEditorComponent.h#L57) |
| `EditScope editScope() const` | 业务／适配 | [OtoWaveformEditorComponent.h:58](../juce/src/OtoWaveformEditorComponent.h#L58) |
| `std::function<void(const juce::File&, const juce::File&)> onRequestJapaneseAutoAnnotation` | 业务／适配 | [OtoWaveformEditorComponent.h:59](../juce/src/OtoWaveformEditorComponent.h#L59) |
| `bool requestJapaneseAutoAnnotation()` | 业务／适配 | [OtoWaveformEditorComponent.h:60](../juce/src/OtoWaveformEditorComponent.h#L60) |
| `bool diagnosticScopeDirty() const` | 诊断 | [OtoWaveformEditorComponent.h:61](../juce/src/OtoWaveformEditorComponent.h#L61) |
| `void setPublicationValidator(std::function<bool( const std::vector<SampleRegionSetting>&, juce::String&)> validator)` | 业务／适配 | [OtoWaveformEditorComponent.h:62](../juce/src/OtoWaveformEditorComponent.h#L62) |
| `bool selectMaterialPronunciation(const juce::String& regionId, bool detail = false)` | 业务／适配 | [OtoWaveformEditorComponent.h:64](../juce/src/OtoWaveformEditorComponent.h#L64) |
| `bool focusMaterialSourceRange(juce::Range<double> sourceRange, bool detail = true)` | 业务／适配 | [OtoWaveformEditorComponent.h:65](../juce/src/OtoWaveformEditorComponent.h#L65) |
| `void bindMaterialViewPreferences(juce::PropertiesFile&)` | 业务／适配 | [OtoWaveformEditorComponent.h:66](../juce/src/OtoWaveformEditorComponent.h#L66) |
| `bool setSingleSyllableMaterial(bool enabled)` | 业务／适配 | [OtoWaveformEditorComponent.h:67](../juce/src/OtoWaveformEditorComponent.h#L67) |
| `bool diagnosticSingleSyllableMaterial() const` | 诊断 | [OtoWaveformEditorComponent.h:68](../juce/src/OtoWaveformEditorComponent.h#L68) |
| `juce::String diagnosticMaterialRegionId() const` | 诊断 | [OtoWaveformEditorComponent.h:69](../juce/src/OtoWaveformEditorComponent.h#L69) |
| `std::optional<juce::Range<double>> diagnosticMaterialSourceSelection() const` | 诊断 | [OtoWaveformEditorComponent.h:70](../juce/src/OtoWaveformEditorComponent.h#L70) |
| `juce::Range<double> diagnosticMaterialVisibleRange() const` | 诊断 | [OtoWaveformEditorComponent.h:71](../juce/src/OtoWaveformEditorComponent.h#L71) |
| `bool diagnosticMaterialOverview() const` | 诊断 | [OtoWaveformEditorComponent.h:74](../juce/src/OtoWaveformEditorComponent.h#L74) |
| `bool diagnosticOuterRangeLocked() const` | 诊断 | [OtoWaveformEditorComponent.h:75](../juce/src/OtoWaveformEditorComponent.h#L75) |
| `bool diagnosticMaterialBack()` | 诊断 | [OtoWaveformEditorComponent.h:76](../juce/src/OtoWaveformEditorComponent.h#L76) |
| `std::vector<SampleRegionSetting> diagnosticMaterialRows() const` | 诊断 | [OtoWaveformEditorComponent.h:77](../juce/src/OtoWaveformEditorComponent.h#L77) |
| `void diagnosticMaterialMode(int id)` | 诊断 | [OtoWaveformEditorComponent.h:78](../juce/src/OtoWaveformEditorComponent.h#L78) |
| `void diagnosticDragMaterialBoundary(int index, double seconds)` | 诊断 | [OtoWaveformEditorComponent.h:79](../juce/src/OtoWaveformEditorComponent.h#L79) |
| `bool diagnosticCreateMaterialAlias(double start, double end, const juce::String& alias, juce::String& error)` | 诊断 | [OtoWaveformEditorComponent.h:80](../juce/src/OtoWaveformEditorComponent.h#L80) |
| `bool diagnosticRemoveMaterialAlias(const juce::String& id, const juce::String& alias, juce::String& error)` | 诊断 | [OtoWaveformEditorComponent.h:81](../juce/src/OtoWaveformEditorComponent.h#L81) |
| `void diagnosticMaterialAdjacent(bool enabled)` | 诊断 | [OtoWaveformEditorComponent.h:82](../juce/src/OtoWaveformEditorComponent.h#L82) |
| `juce::Component* diagnosticMaterialOverviewWaveform()` | 诊断 | [OtoWaveformEditorComponent.h:83](../juce/src/OtoWaveformEditorComponent.h#L83) |
| `void diagnosticMaterialAliasText(const juce::String& text)` | 诊断 | [OtoWaveformEditorComponent.h:84](../juce/src/OtoWaveformEditorComponent.h#L84) |
| `void diagnosticCreateSelectedMaterialAlias()` | 诊断 | [OtoWaveformEditorComponent.h:85](../juce/src/OtoWaveformEditorComponent.h#L85) |
| `void diagnosticPronunciationKind(int id)` | 诊断 | [OtoWaveformEditorComponent.h:86](../juce/src/OtoWaveformEditorComponent.h#L86) |
| `void diagnosticSimplifiedConsonant(bool enabled)` | 诊断 | [OtoWaveformEditorComponent.h:87](../juce/src/OtoWaveformEditorComponent.h#L87) |
| `void diagnosticConsonantGap(const juce::String& milliseconds)` | 诊断 | [OtoWaveformEditorComponent.h:88](../juce/src/OtoWaveformEditorComponent.h#L88) |
| `void diagnosticDragMaterialAlignmentTo(double milliseconds)` | 诊断 | [OtoWaveformEditorComponent.h:89](../juce/src/OtoWaveformEditorComponent.h#L89) |
| `void diagnosticDragMaterialConsonantTo(double milliseconds)` | 诊断 | [OtoWaveformEditorComponent.h:90](../juce/src/OtoWaveformEditorComponent.h#L90) |
| `void diagnosticBeginMaterialVowelSplit()` | 诊断 | [OtoWaveformEditorComponent.h:91](../juce/src/OtoWaveformEditorComponent.h#L91) |
| `bool diagnosticConfirmMaterialVowelSplit(const juce::String& leftName, const juce::String& rightName)` | 诊断 | [OtoWaveformEditorComponent.h:92](../juce/src/OtoWaveformEditorComponent.h#L92) |
| `void diagnosticCancelMaterialVowelSplit()` | 诊断 | [OtoWaveformEditorComponent.h:93](../juce/src/OtoWaveformEditorComponent.h#L93) |
| `bool diagnosticSplitMaterialVowel(const juce::String& leftName, const juce::String& rightName)` | 诊断 | [OtoWaveformEditorComponent.h:94](../juce/src/OtoWaveformEditorComponent.h#L94) |
| `void diagnosticSelectMaterialVowel(int ordinal)` | 诊断 | [OtoWaveformEditorComponent.h:95](../juce/src/OtoWaveformEditorComponent.h#L95) |
| `bool diagnosticEditMaterialVowel(const juce::String& name, const juce::String& weight)` | 诊断 | [OtoWaveformEditorComponent.h:96](../juce/src/OtoWaveformEditorComponent.h#L96) |
| `juce::StringArray diagnosticMaterialVowelItems() const` | 诊断 | [OtoWaveformEditorComponent.h:97](../juce/src/OtoWaveformEditorComponent.h#L97) |
| `static std::unique_ptr<OtoWaveformEditorComponent> forNote( ProjectModel& project, const juce::String& noteId, juce::String& error)` | 业务／适配 | [OtoWaveformEditorComponent.h:104](../juce/src/OtoWaveformEditorComponent.h#L104) |
| `static std::unique_ptr<OtoWaveformEditorComponent> forClassicNote( ProjectModel&, const juce::String& noteId, I18n&, const backend::UtauRenderer::ResolvedSample&, std::uint64_t resolvedAtRevision, juce::String& error, EditScope initial = EditScope::thisNote, const juce::String& selectedAudioId = {}, const juce::String& selectedRegionId = {}, std::function<void(const std::vector<SampleRegionSetting>&)> onSourceSaved = {})` | 业务／适配 | [OtoWaveformEditorComponent.h:108](../juce/src/OtoWaveformEditorComponent.h#L108) |
| `bool diagnosticClassicScalarScope() const` | 诊断 | [OtoWaveformEditorComponent.h:114](../juce/src/OtoWaveformEditorComponent.h#L114) |
| `bool diagnosticNativeAuthoringEnabled() const` | 诊断 | [OtoWaveformEditorComponent.h:116](../juce/src/OtoWaveformEditorComponent.h#L116) |
| `const VoicebankOtoEntry& originalEntry() const` | 业务／适配 | [OtoWaveformEditorComponent.h:118](../juce/src/OtoWaveformEditorComponent.h#L118) |
| `void saveToNoteInstead(std::function<void(const VoicebankOtoEntry&)> handoff)` | 业务／适配 | [OtoWaveformEditorComponent.h:121](../juce/src/OtoWaveformEditorComponent.h#L121) |
| `void stopPlaybackPreview()` | 业务／适配 | [OtoWaveformEditorComponent.h:135](../juce/src/OtoWaveformEditorComponent.h#L135) |
| `void setPlaybackHost(PlaybackHost host)` | 业务／适配 | [OtoWaveformEditorComponent.h:136](../juce/src/OtoWaveformEditorComponent.h#L136) |
| `void diagnosticSave()` | 诊断 | [OtoWaveformEditorComponent.h:139](../juce/src/OtoWaveformEditorComponent.h#L139) |
| `juce::String diagnosticSaveCaption() const` | 诊断 | [OtoWaveformEditorComponent.h:140](../juce/src/OtoWaveformEditorComponent.h#L140) |
| `bool diagnosticHasPlaybackHost() const` | 诊断 | [OtoWaveformEditorComponent.h:149](../juce/src/OtoWaveformEditorComponent.h#L149) |
| `void diagnosticPressPlay()` | 诊断 | [OtoWaveformEditorComponent.h:150](../juce/src/OtoWaveformEditorComponent.h#L150) |
| `juce::String diagnosticPlayCaption() const` | 诊断 | [OtoWaveformEditorComponent.h:151](../juce/src/OtoWaveformEditorComponent.h#L151) |
| `bool diagnosticPreviewPlaying() const` | 诊断 | [OtoWaveformEditorComponent.h:155](../juce/src/OtoWaveformEditorComponent.h#L155) |
| `bool diagnosticPreviewAttached() const` | 诊断 | [OtoWaveformEditorComponent.h:156](../juce/src/OtoWaveformEditorComponent.h#L156) |
| `std::optional<double> diagnosticPlayheadMs() const` | 诊断 | [OtoWaveformEditorComponent.h:157](../juce/src/OtoWaveformEditorComponent.h#L157) |
| `int diagnosticPullPreview(juce::AudioBuffer<float>& out, double outputRate, double maxSeconds)` | 诊断 | [OtoWaveformEditorComponent.h:161](../juce/src/OtoWaveformEditorComponent.h#L161) |
| `void setSaveOverride(std::function<bool(const VoicebankOtoEntry&, juce::String&)> handler)` | 业务／适配 | [OtoWaveformEditorComponent.h:168](../juce/src/OtoWaveformEditorComponent.h#L168) |
| `void paint(juce::Graphics& g) override` | 业务／适配 | [OtoWaveformEditorComponent.h:173](../juce/src/OtoWaveformEditorComponent.h#L173) |
| `void resized() override` | 业务／适配 | [OtoWaveformEditorComponent.h:174](../juce/src/OtoWaveformEditorComponent.h#L174) |
| `void lookAndFeelChanged() override` | 业务／适配 | [OtoWaveformEditorComponent.h:175](../juce/src/OtoWaveformEditorComponent.h#L175) |
| `juce::String diagnosticParameterText(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:177](../juce/src/OtoWaveformEditorComponent.h#L177) |
| `void diagnosticSetRegionCount(int count)` | 诊断 | [OtoWaveformEditorComponent.h:184](../juce/src/OtoWaveformEditorComponent.h#L184) |
| `int diagnosticRegionCount() const` | 诊断 | [OtoWaveformEditorComponent.h:185](../juce/src/OtoWaveformEditorComponent.h#L185) |
| `juce::String diagnosticClasses() const` | 诊断 | [OtoWaveformEditorComponent.h:186](../juce/src/OtoWaveformEditorComponent.h#L186) |
| `void diagnosticTickConsonant(int index, bool consonant)` | 诊断 | [OtoWaveformEditorComponent.h:187](../juce/src/OtoWaveformEditorComponent.h#L187) |
| `bool diagnosticConsonantTicked(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:191](../juce/src/OtoWaveformEditorComponent.h#L191) |
| `bool diagnosticConsonantEnabled(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:196](../juce/src/OtoWaveformEditorComponent.h#L196) |
| `juce::String diagnosticRegionName(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:201](../juce/src/OtoWaveformEditorComponent.h#L201) |
| `bool diagnosticParameterAttached(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:204](../juce/src/OtoWaveformEditorComponent.h#L204) |
| `juce::String diagnosticParameterLabel(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:212](../juce/src/OtoWaveformEditorComponent.h#L212) |
| `bool diagnosticParameterShown(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:218](../juce/src/OtoWaveformEditorComponent.h#L218) |
| `void diagnosticDragOffsetTo(double ms)` | 诊断 | [OtoWaveformEditorComponent.h:223](../juce/src/OtoWaveformEditorComponent.h#L223) |
| `void diagnosticDragBoundary(int index, double ms)` | 诊断 | [OtoWaveformEditorComponent.h:228](../juce/src/OtoWaveformEditorComponent.h#L228) |
| `juce::String diagnosticHandleAtX(float x) const` | 诊断 | [OtoWaveformEditorComponent.h:233](../juce/src/OtoWaveformEditorComponent.h#L233) |
| `float diagnosticXForBoundary(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:237](../juce/src/OtoWaveformEditorComponent.h#L237) |
| `double diagnosticBoundaryMs(int index) const` | 诊断 | [OtoWaveformEditorComponent.h:241](../juce/src/OtoWaveformEditorComponent.h#L241) |
| `double diagnosticEntrySpanMs() const` | 诊断 | [OtoWaveformEditorComponent.h:246](../juce/src/OtoWaveformEditorComponent.h#L246) |
| `void diagnosticTypeParameter(int index, const juce::String& text)` | 诊断 | [OtoWaveformEditorComponent.h:248](../juce/src/OtoWaveformEditorComponent.h#L248) |
| `bool diagnosticZoomCaptionsFit(juce::String* report = nullptr) const` | 诊断 | [OtoWaveformEditorComponent.h:257](../juce/src/OtoWaveformEditorComponent.h#L257) |
| `void diagnosticZoomOut()` | 诊断 | [OtoWaveformEditorComponent.h:258](../juce/src/OtoWaveformEditorComponent.h#L258) |
| `double diagnosticTotalMs() const` | 诊断 | [OtoWaveformEditorComponent.h:259](../juce/src/OtoWaveformEditorComponent.h#L259) |
| `double diagnosticVisibleMs() const` | 诊断 | [OtoWaveformEditorComponent.h:260](../juce/src/OtoWaveformEditorComponent.h#L260) |
| `juce::Rectangle<int> diagnosticScrollBounds() const` | 诊断 | [OtoWaveformEditorComponent.h:261](../juce/src/OtoWaveformEditorComponent.h#L261) |
| `bool diagnosticScrollEnabled() const` | 诊断 | [OtoWaveformEditorComponent.h:262](../juce/src/OtoWaveformEditorComponent.h#L262) |
| `bool diagnosticAnalysisReady()` | 诊断 | [OtoWaveformEditorComponent.h:263](../juce/src/OtoWaveformEditorComponent.h#L263) |
| `std::shared_ptr<const backend::OtoAudioAnalysisData> diagnosticAnalysis() const` | 诊断 | [OtoWaveformEditorComponent.h:264](../juce/src/OtoWaveformEditorComponent.h#L264) |
| `void diagnosticSetAnalysisLayers(bool spectrum, bool f0)` | 诊断 | [OtoWaveformEditorComponent.h:265](../juce/src/OtoWaveformEditorComponent.h#L265) |
| `juce::Rectangle<int> diagnosticSpectrumBounds() const` | 诊断 | [OtoWaveformEditorComponent.h:271](../juce/src/OtoWaveformEditorComponent.h#L271) |
| `juce::Rectangle<int> diagnosticWaveformBounds() const` | 诊断 | [OtoWaveformEditorComponent.h:272](../juce/src/OtoWaveformEditorComponent.h#L272) |
| `float diagnosticXForTime(double ms) const` | 诊断 | [OtoWaveformEditorComponent.h:273](../juce/src/OtoWaveformEditorComponent.h#L273) |
| `void diagnosticZoomIn()` | 诊断 | [OtoWaveformEditorComponent.h:274](../juce/src/OtoWaveformEditorComponent.h#L274) |
| `void diagnosticScrollTo(double ms)` | 诊断 | [OtoWaveformEditorComponent.h:275](../juce/src/OtoWaveformEditorComponent.h#L275) |
| `juce::Component& diagnosticWaveformComponent()` | 诊断 | [OtoWaveformEditorComponent.h:276](../juce/src/OtoWaveformEditorComponent.h#L276) |
| `juce::String diagnosticPitchReadout() const` | 诊断 | [OtoWaveformEditorComponent.h:277](../juce/src/OtoWaveformEditorComponent.h#L277) |
| `juce::String diagnosticPitchTimeReadout() const` | 诊断 | [OtoWaveformEditorComponent.h:278](../juce/src/OtoWaveformEditorComponent.h#L278) |

## MainComponent（243 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `bool diagnosticHamood(const juce::File& directory)` | 诊断 | [MainComponent.h:116](../juce/src/MainComponent.h#L116) |
| `bool diagnosticLocalAi(const juce::File& directory)` | 诊断 | [MainComponent.h:117](../juce/src/MainComponent.h#L117) |
| `bool diagnosticAiToolContract(const juce::File& directory)` | 诊断 | [MainComponent.h:118](../juce/src/MainComponent.h#L118) |
| `void applyRenderingPreference()` | 业务／适配 | [MainComponent.h:119](../juce/src/MainComponent.h#L119) |
| `void startLiveMcp()` | 业务／适配 | [MainComponent.h:120](../juce/src/MainComponent.h#L120) |
| `void stopLiveMcp()` | 业务／适配 | [MainComponent.h:121](../juce/src/MainComponent.h#L121) |
| `void pollLiveMcp()` | 业务／适配 | [MainComponent.h:122](../juce/src/MainComponent.h#L122) |
| `void checkLiveDsJobs()` | 业务／适配 | [MainComponent.h:123](../juce/src/MainComponent.h#L123) |
| `void cancelPendingMcpPlayback()` | 业务／适配 | [MainComponent.h:124](../juce/src/MainComponent.h#L124) |
| `void stopEditorTransport(bool rewind)` | 业务／适配 | [MainComponent.h:125](../juce/src/MainComponent.h#L125) |
| `bool mcpExportInProgress() const` | 业务／适配 | [MainComponent.h:126](../juce/src/MainComponent.h#L126) |
| `void liveMcpDocumentChanged()` | 业务／适配 | [MainComponent.h:127](../juce/src/MainComponent.h#L127) |
| `void showDiffSingerError(const juce::String& message)` | 业务／适配 | [MainComponent.h:128](../juce/src/MainComponent.h#L128) |
| `juce::String validateDsScope(bool whole,const juce::String& noteId={}) const` | 业务／适配 | [MainComponent.h:129](../juce/src/MainComponent.h#L129) |
| `void requestDsGeneration(bool pitch,bool whole,const juce::String& noteId={})` | 业务／适配 | [MainComponent.h:130](../juce/src/MainComponent.h#L130) |
| `juce::var handleLiveMcp(const juce::var&, bool& respond)` | 业务／适配 | [MainComponent.h:131](../juce/src/MainComponent.h#L131) |
| `juce::var liveMcpStatus() const` | 业务／适配 | [MainComponent.h:132](../juce/src/MainComponent.h#L132) |
| `juce::var liveMcpNotes(const juce::var& args, bool selectionOnly) const` | 业务／适配 | [MainComponent.h:133](../juce/src/MainComponent.h#L133) |
| `void finishMcpDiffSinger(bool ok, const juce::String& message = {})` | 业务／适配 | [MainComponent.h:134](../juce/src/MainComponent.h#L134) |
| `bool reportMcpDiffSingerError(const juce::String& message)` | 业务／适配 | [MainComponent.h:135](../juce/src/MainComponent.h#L135) |
| `static ClipPasteTarget clipPasteTargetFor( const juce::String& pointerTrackId, std::optional<double> pointerSeconds, const juce::String& trackInHand, double playheadSeconds, double sourceStartSeconds, double sourceDurationSeconds)` | 业务／适配 | [MainComponent.h:159](../juce/src/MainComponent.h#L159) |
| `static PasteClipPlan pasteClipPlanFor(const ProjectData& data, const juce::String& trackId, double atSeconds)` | 业务／适配 | [MainComponent.h:184](../juce/src/MainComponent.h#L184) |
| `static juce::String pasteTargetClipIn(const ProjectData& data, const juce::String& trackId, double atSeconds)` | 业务／适配 | [MainComponent.h:187](../juce/src/MainComponent.h#L187) |
| `static bool ustImportNeedsChoice(const ProjectData& data)` | 业务／适配 | [MainComponent.h:193](../juce/src/MainComponent.h#L193) |
| `static double pasteTargetSeconds( bool sameTrack, double playheadSeconds, double originSeconds, std::optional<double> selectionStartSeconds, std::optional<double> askedFor, std::optional<double> pointerSeconds)` | 业务／适配 | [MainComponent.h:197](../juce/src/MainComponent.h#L197) |
| `static WheelAction wheelActionFor(const juce::ModifierKeys& modifiers)` | 业务／适配 | [MainComponent.h:222](../juce/src/MainComponent.h#L222) |
| `static EnvelopeLane nextEnvelopeLane(EnvelopeLane open, EnvelopeLane clicked)` | 业务／适配 | [MainComponent.h:232](../juce/src/MainComponent.h#L232) |
| `void setEnvelopeLane(EnvelopeLane lane)` | 业务／适配 | [MainComponent.h:234](../juce/src/MainComponent.h#L234) |
| `void closeEnvelopeLanes()` | 业务／适配 | [MainComponent.h:235](../juce/src/MainComponent.h#L235) |
| `EnvelopeLane openEnvelopeLane() const` | 业务／适配 | [MainComponent.h:236](../juce/src/MainComponent.h#L236) |
| `static std::vector<int> stretchAlgorithmItemsFor(int pitchAlgorithmItemId)` | 业务／适配 | [MainComponent.h:238](../juce/src/MainComponent.h#L238) |
| `static DeleteTarget deleteTargetFor(bool notesSelected, bool clipSelected)` | 业务／适配 | [MainComponent.h:248](../juce/src/MainComponent.h#L248) |
| `void deleteSelectedClip()` | 业务／适配 | [MainComponent.h:249](../juce/src/MainComponent.h#L249) |
| `static ViewOptions viewOptionsFrom(const juce::PropertySet& properties)` | 业务／适配 | [MainComponent.h:281](../juce/src/MainComponent.h#L281) |
| `static void storeViewOptions(juce::PropertySet& properties, const ViewOptions& options)` | 业务／适配 | [MainComponent.h:282](../juce/src/MainComponent.h#L282) |
| `static ViewOptions afterViewMenuChoice(ViewOptions options, int chosen, bool utauEditorActive = true)` | 业务／适配 | [MainComponent.h:285](../juce/src/MainComponent.h#L285) |
| `static ViewOptions afterViewMenuChoice(ViewOptions options, int chosen, TrackType type)` | 业务／适配 | [MainComponent.h:288](../juce/src/MainComponent.h#L288) |
| `static bool viewMenuItemEnabled(int chosen, TrackType type)` | 业务／适配 | [MainComponent.h:289](../juce/src/MainComponent.h#L289) |
| `static bool viewMenuItemEnabled(int chosen, bool utauEditorActive)` | 业务／适配 | [MainComponent.h:290](../juce/src/MainComponent.h#L290) |
| `TrackType selectedEditorTrackType() const` | 业务／适配 | [MainComponent.h:291](../juce/src/MainComponent.h#L291) |
| `bool diagnosticEngineViewCapabilities(const juce::File& output)` | 诊断 | [MainComponent.h:292](../juce/src/MainComponent.h#L292) |
| `juce::PopupMenu pitchPointModeMenu() const` | 业务／适配 | [MainComponent.h:301](../juce/src/MainComponent.h#L301) |
| `void selectPitchPointMode(int chosen)` | 业务／适配 | [MainComponent.h:302](../juce/src/MainComponent.h#L302) |
| `void showPitchPointModeMenu(juce::Point<int> screenPosition)` | 业务／适配 | [MainComponent.h:303](../juce/src/MainComponent.h#L303) |
| `juce::PopupMenu flagEditModeMenu() const` | 业务／适配 | [MainComponent.h:304](../juce/src/MainComponent.h#L304) |
| `juce::PopupMenu autoCrossfadeModeMenu() const` | 业务／适配 | [MainComponent.h:305](../juce/src/MainComponent.h#L305) |
| `void selectAutoCrossfadeMode(int chosen)` | 业务／适配 | [MainComponent.h:306](../juce/src/MainComponent.h#L306) |
| `void showFlagEditModeMenu(juce::Point<int> screenPosition)` | 业务／适配 | [MainComponent.h:307](../juce/src/MainComponent.h#L307) |
| `void selectFlagEditMode(int chosen)` | 业务／适配 | [MainComponent.h:308](../juce/src/MainComponent.h#L308) |
| `void showDrawSettingsMenu(juce::Point<int> screenPosition)` | 业务／适配 | [MainComponent.h:309](../juce/src/MainComponent.h#L309) |
| `void setDrawLengthDivision(int division)` | 业务／适配 | [MainComponent.h:310](../juce/src/MainComponent.h#L310) |
| `void showTrackAreaMenu(juce::Point<int> screenPosition, std::optional<TimelineComponent::Anchor> anchor = {})` | 业务／适配 | [MainComponent.h:311](../juce/src/MainComponent.h#L311) |
| `juce::PopupMenu trackAreaMenu(std::optional<TimelineComponent::Anchor> anchor = {})` | 业务／适配 | [MainComponent.h:313](../juce/src/MainComponent.h#L313) |
| `void trackAreaMenuItemChosen(int chosen, std::optional<TimelineComponent::Anchor> anchor = {})` | 业务／适配 | [MainComponent.h:314](../juce/src/MainComponent.h#L314) |
| `void addTrackFromMenu(TrackType type)` | 业务／适配 | [MainComponent.h:315](../juce/src/MainComponent.h#L315) |
| `void addTrackFromMenu(bool compose)` | 业务／适配 | [MainComponent.h:316](../juce/src/MainComponent.h#L316) |
| `void refreshTrackEditingInterface(const TrackData* track)` | 业务／适配 | [MainComponent.h:317](../juce/src/MainComponent.h#L317) |
| `void refreshTrackPitchItems(const TrackData* track)` | 业务／适配 | [MainComponent.h:318](../juce/src/MainComponent.h#L318) |
| `void addReferenceTrackFromMenu()` | 业务／适配 | [MainComponent.h:323](../juce/src/MainComponent.h#L323) |
| `void addAccompanimentTrackFromMenu()` | 业务／适配 | [MainComponent.h:324](../juce/src/MainComponent.h#L324) |
| `bool selectedTrackIsAccompaniment() const` | 业务／适配 | [MainComponent.h:325](../juce/src/MainComponent.h#L325) |
| `void importMidiTrack()` | 业务／适配 | [MainComponent.h:328](../juce/src/MainComponent.h#L328) |
| `void importMidiTrackFrom(const juce::File& file)` | 业务／适配 | [MainComponent.h:329](../juce/src/MainComponent.h#L329) |
| `void addMidiTrackFrom(const juce::File& file, int trackIndex)` | 业务／适配 | [MainComponent.h:330](../juce/src/MainComponent.h#L330) |
| `std::uint64_t syncAudio(ProjectData data)` | 业务／适配 | [MainComponent.h:337](../juce/src/MainComponent.h#L337) |
| `std::uint64_t syncAudioSnapshot(std::shared_ptr<const ProjectData>)` | 业务／适配 | [MainComponent.h:338](../juce/src/MainComponent.h#L338) |
| `static juce::String audioInputDigest(const ProjectData& data)` | 业务／适配 | [MainComponent.h:344](../juce/src/MainComponent.h#L344) |
| `void rememberDiffSingerParameters()` | 业务／适配 | [MainComponent.h:346](../juce/src/MainComponent.h#L346) |
| `void flushStoppedSong()` | 业务／适配 | [MainComponent.h:353](../juce/src/MainComponent.h#L353) |
| `void deleteSelectedTrack()` | 业务／适配 | [MainComponent.h:354](../juce/src/MainComponent.h#L354) |
| `static juce::String selectionAfterRemoving( const std::vector<TrackData>& tracks, const juce::String& removedId)` | 业务／适配 | [MainComponent.h:362](../juce/src/MainComponent.h#L362) |
| `static std::optional<double> viewSecondsLeavingSourceEdit( bool wasEnabled, bool nowEnabled, double timelineSeconds)` | 业务／适配 | [MainComponent.h:365](../juce/src/MainComponent.h#L365) |
| `static std::optional<int> followViewPosition( int viewLeft, int viewWidth, int playheadX, int leftMargin, const std::optional<juce::Range<int>>& run)` | 业务／适配 | [MainComponent.h:367](../juce/src/MainComponent.h#L367) |
| `static juce::File exportStartFile(const juce::File& remembered, const juce::String& suggestedName)` | 业务／适配 | [MainComponent.h:379](../juce/src/MainComponent.h#L379) |
| `static std::vector<ExportTarget> exportTargets( const ProjectData& project, const juce::File& destination, const juce::String& onlyTrackId, const juce::String& untitledName,const juce::String& auditionTrackId={})` | 业务／适配 | [MainComponent.h:382](../juce/src/MainComponent.h#L382) |
| `MainComponent()` | 生命周期 | [MainComponent.h:385](../juce/src/MainComponent.h#L385) |
| `~MainComponent() override` | 生命周期 | [MainComponent.h:386](../juce/src/MainComponent.h#L386) |
| `void paint(juce::Graphics& g) override` | 业务／适配 | [MainComponent.h:388](../juce/src/MainComponent.h#L388) |
| `void paintOverChildren(juce::Graphics& g) override` | 业务／适配 | [MainComponent.h:391](../juce/src/MainComponent.h#L391) |
| `juce::String waveformRefreshNoticeText( const AudioEngine::NativeWaveformRefreshStatus& refresh) const` | 业务／适配 | [MainComponent.h:395](../juce/src/MainComponent.h#L395) |
| `void resized() override` | 业务／适配 | [MainComponent.h:397](../juce/src/MainComponent.h#L397) |
| `void mouseDown(const juce::MouseEvent& event) override` | 业务／适配 | [MainComponent.h:398](../juce/src/MainComponent.h#L398) |
| `void mouseDrag(const juce::MouseEvent& event) override` | 业务／适配 | [MainComponent.h:399](../juce/src/MainComponent.h#L399) |
| `void mouseUp(const juce::MouseEvent& event) override` | 业务／适配 | [MainComponent.h:400](../juce/src/MainComponent.h#L400) |
| `void mouseDoubleClick(const juce::MouseEvent& event) override` | 业务／适配 | [MainComponent.h:401](../juce/src/MainComponent.h#L401) |
| `void showStatusText(const juce::String& text, double holdMilliseconds = 20000.0)` | 业务／适配 | [MainComponent.h:404](../juce/src/MainComponent.h#L404) |
| `void restoreWindowPlacement(juce::DocumentWindow& window)` | 业务／适配 | [MainComponent.h:407](../juce/src/MainComponent.h#L407) |
| `void saveWindowPlacement(juce::DocumentWindow& window)` | 业务／适配 | [MainComponent.h:408](../juce/src/MainComponent.h#L408) |
| `void setTrackSettingsVisible(bool visible)` | 业务／适配 | [MainComponent.h:409](../juce/src/MainComponent.h#L409) |
| `bool trackSettingsShown() const` | 业务／适配 | [MainComponent.h:410](../juce/src/MainComponent.h#L410) |
| `juce::Rectangle<int> diagnosticPianoBounds() const` | 诊断 | [MainComponent.h:411](../juce/src/MainComponent.h#L411) |
| `juce::Rectangle<int> diagnosticTrackAreaBounds() const` | 诊断 | [MainComponent.h:412](../juce/src/MainComponent.h#L412) |
| `juce::StringArray diagnosticOverflowItems() const` | 诊断 | [MainComponent.h:413](../juce/src/MainComponent.h#L413) |
| `int diagnosticEditBarRows() const` | 诊断 | [MainComponent.h:414](../juce/src/MainComponent.h#L414) |
| `bool diagnosticGui198Layout(const juce::File& directory, juce::String& report)` | 诊断 | [MainComponent.h:416](../juce/src/MainComponent.h#L416) |
| `bool diagnosticFileOnlyTranslationUi(const juce::File& directory)` | 诊断 | [MainComponent.h:417](../juce/src/MainComponent.h#L417) |
| `bool diagnosticRegistrationInfoBarShown() const` | 诊断 | [MainComponent.h:418](../juce/src/MainComponent.h#L418) |
| `void openExternalFile(const juce::File& file)` | 业务／适配 | [MainComponent.h:419](../juce/src/MainComponent.h#L419) |
| `void requestClose(std::function<void()> approved)` | 业务／适配 | [MainComponent.h:420](../juce/src/MainComponent.h#L420) |
| `void startProjectRecovery()` | 业务／适配 | [MainComponent.h:421](../juce/src/MainComponent.h#L421) |
| `bool keyPressed(const juce::KeyPress& key) override` | 业务／适配 | [MainComponent.h:422](../juce/src/MainComponent.h#L422) |
| `bool keyStateChanged(bool isKeyDown) override` | 业务／适配 | [MainComponent.h:423](../juce/src/MainComponent.h#L423) |
| `bool isInterestedInFileDrag(const juce::StringArray& files) override` | 业务／适配 | [MainComponent.h:424](../juce/src/MainComponent.h#L424) |
| `void filesDropped(const juce::StringArray& files, int x, int y) override` | 业务／适配 | [MainComponent.h:425](../juce/src/MainComponent.h#L425) |
| `bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails&) override` | 业务／适配 | [MainComponent.h:426](../juce/src/MainComponent.h#L426) |
| `void itemDropped(const juce::DragAndDropTarget::SourceDetails&) override` | 业务／适配 | [MainComponent.h:427](../juce/src/MainComponent.h#L427) |
| `bool shouldDropFilesWhenDraggedExternally(const juce::DragAndDropTarget::SourceDetails&, juce::StringArray&, bool&) override` | 业务／适配 | [MainComponent.h:428](../juce/src/MainComponent.h#L428) |
| `void diagnosticPressTool(PianoRollComponent::Tool wanted)` | 诊断 | [MainComponent.h:434](../juce/src/MainComponent.h#L434) |
| `std::optional<bool> diagnosticEditMenuItemEnabled(int itemId)` | 诊断 | [MainComponent.h:439](../juce/src/MainComponent.h#L439) |
| `void diagnosticChooseMenuItem(int itemId)` | 诊断 | [MainComponent.h:440](../juce/src/MainComponent.h#L440) |
| `void diagnosticSelectTrack(const juce::String& trackId)` | 诊断 | [MainComponent.h:441](../juce/src/MainComponent.h#L441) |
| `bool canChangeEditor(const TrackData&) const` | 业务／适配 | [MainComponent.h:448](../juce/src/MainComponent.h#L448) |
| `void addEditorTypeMenu(juce::PopupMenu&,const TrackData&)` | 业务／适配 | [MainComponent.h:449](../juce/src/MainComponent.h#L449) |
| `void selectTrackEditor(const juce::String&,int)` | 业务／适配 | [MainComponent.h:450](../juce/src/MainComponent.h#L450) |
| `void duplicateTrackFromMenu(const juce::String&)` | 业务／适配 | [MainComponent.h:451](../juce/src/MainComponent.h#L451) |
| `std::vector<MenuItemState> diagnosticTrackAreaMenu()` | 诊断 | [MainComponent.h:466](../juce/src/MainComponent.h#L466) |
| `juce::String diagnosticSelectedTrack() const` | 诊断 | [MainComponent.h:467](../juce/src/MainComponent.h#L467) |
| `void diagnosticSelectNotes(const std::vector<juce::String>& ids)` | 诊断 | [MainComponent.h:468](../juce/src/MainComponent.h#L468) |
| `juce::String diagnosticStatusText() const` | 诊断 | [MainComponent.h:469](../juce/src/MainComponent.h#L469) |
| `ProjectModel& diagnosticProject()` | 诊断 | [MainComponent.h:470](../juce/src/MainComponent.h#L470) |
| `void diagnosticAssetAudio(const juce::File& output, const juce::File& source, std::function<void(bool)> completed)` | 诊断 | [MainComponent.h:471](../juce/src/MainComponent.h#L471) |
| `void diagnosticOtoAudio(const juce::File& output, std::function<void(bool)> completed)` | 诊断 | [MainComponent.h:473](../juce/src/MainComponent.h#L473) |
| `PianoRollComponent& diagnosticPianoRoll()` | 诊断 | [MainComponent.h:474](../juce/src/MainComponent.h#L474) |
| `TimelineComponent& diagnosticTimeline()` | 诊断 | [MainComponent.h:475](../juce/src/MainComponent.h#L475) |
| `PianoRollComponent::Tool diagnosticTool() const` | 诊断 | [MainComponent.h:476](../juce/src/MainComponent.h#L476) |
| `void diagnosticRefreshControls()` | 诊断 | [MainComponent.h:477](../juce/src/MainComponent.h#L477) |
| `juce::ToggleButton& diagnosticNativeAudioOverlapButton()` | 诊断 | [MainComponent.h:478](../juce/src/MainComponent.h#L478) |
| `bool diagnosticDiffSingerExpressionLane()` | 诊断 | [MainComponent.h:479](../juce/src/MainComponent.h#L479) |
| `void diagnosticLoadDiffSingerBank(const juce::String& trackId, const juce::File& directory)` | 诊断 | [MainComponent.h:480](../juce/src/MainComponent.h#L480) |
| `bool diagnosticPitchPersistence(const juce::File& original, const juce::File& output, bool reopenOnly)` | 诊断 | [MainComponent.h:481](../juce/src/MainComponent.h#L481) |
| `bool diagnosticPitchRestore(const juce::File& output)` | 诊断 | [MainComponent.h:482](../juce/src/MainComponent.h#L482) |
| `bool diagnosticPitchOffset(const juce::File& output)` | 诊断 | [MainComponent.h:483](../juce/src/MainComponent.h#L483) |
| `bool diagnosticAccompaniment(const juce::File& output)` | 诊断 | [MainComponent.h:484](../juce/src/MainComponent.h#L484) |
| `void diagnosticAccompanimentTempo(const juce::File& output, const juce::File& audioFile, std::function<void(bool)> completed)` | 诊断 | [MainComponent.h:485](../juce/src/MainComponent.h#L485) |
| `void diagnosticWavExport(const juce::File& output, std::function<void(bool)> done)` | 诊断 | [MainComponent.h:487](../juce/src/MainComponent.h#L487) |
| `void diagnosticIsolatedExport(const juce::File&,std::function<void(bool)>)` | 诊断 | [MainComponent.h:488](../juce/src/MainComponent.h#L488) |
| `void diagnosticExportPreparationQueue(const juce::File& output, juce::File projectFile, std::function<void(bool)> done)` | 诊断 | [MainComponent.h:494](../juce/src/MainComponent.h#L494) |
| `void diagnosticParameterRetake(const juce::File& output, const juce::File& bank, std::function<void(bool)> done)` | 诊断 | [MainComponent.h:497](../juce/src/MainComponent.h#L497) |
| `bool diagnosticContinuousFlag(const juce::File& output)` | 诊断 | [MainComponent.h:498](../juce/src/MainComponent.h#L498) |
| `bool diagnosticClassicFlagLane(const juce::File& output)` | 诊断 | [MainComponent.h:499](../juce/src/MainComponent.h#L499) |
| `EnvelopePresetLayout diagnosticEnvelopePresetLayout(juce::Image* preview = nullptr)` | 诊断 | [MainComponent.h:508](../juce/src/MainComponent.h#L508) |
| `void diagnosticRefreshTexts()` | 诊断 | [MainComponent.h:510](../juce/src/MainComponent.h#L510) |
| `bool diagnosticHasEditorViewItems()` | 诊断 | [MainComponent.h:511](../juce/src/MainComponent.h#L511) |
| `bool diagnosticSingleEntryUi(const juce::File& output)` | 诊断 | [MainComponent.h:512](../juce/src/MainComponent.h#L512) |
| `bool diagnosticTrackEditingInterfacesUi(const juce::File& output)` | 诊断 | [MainComponent.h:513](../juce/src/MainComponent.h#L513) |
| `bool diagnosticNativeWorkflow(const juce::File& output, const juce::File& nsfModel)` | 诊断 | [MainComponent.h:514](../juce/src/MainComponent.h#L514) |
| `bool diagnosticMaterialSourceReplacementUi(const juce::File& output, const juce::File& nsfModel)` | 诊断 | [MainComponent.h:515](../juce/src/MainComponent.h#L515) |
| `bool diagnosticMaterialCycleUi(const juce::File& output)` | 诊断 | [MainComponent.h:516](../juce/src/MainComponent.h#L516) |
| `bool diagnosticNativeThreeSliderUi(const juce::File& output, const juce::File& projectFile, const juce::File& libraryRoot)` | 诊断 | [MainComponent.h:519](../juce/src/MainComponent.h#L519) |
| `bool diagnosticContinuousMiddleReplaceUi(const juce::File& output, const juce::File& projectFile, const juce::File& libraryRoot)` | 诊断 | [MainComponent.h:524](../juce/src/MainComponent.h#L524) |
| `bool diagnosticNativePitchEditingUi(const juce::File& input,const juce::File& output)` | 诊断 | [MainComponent.h:526](../juce/src/MainComponent.h#L526) |
| `bool diagnosticAsyncProjectOpenUi(const juce::File& input,const juce::File& output)` | 诊断 | [MainComponent.h:527](../juce/src/MainComponent.h#L527) |
| `juce::String diagnosticMaterialCycleSnapshot() const` | 诊断 | [MainComponent.h:528](../juce/src/MainComponent.h#L528) |
| `bool diagnosticMaterialPickerScopeUi(const juce::File& output, const juce::File& readOnlyLibrary = {})` | 诊断 | [MainComponent.h:529](../juce/src/MainComponent.h#L529) |
| `PronunciationCandidateBox* diagnosticMaterialPicker() const` | 诊断 | [MainComponent.h:530](../juce/src/MainComponent.h#L530) |
| `bool diagnosticMaterialPickerReady() const` | 诊断 | [MainComponent.h:531](../juce/src/MainComponent.h#L531) |
| `juce::String diagnosticMaterialPickerQuery() const` | 诊断 | [MainComponent.h:532](../juce/src/MainComponent.h#L532) |
| `bool diagnosticMaterialWheelActive() const` | 诊断 | [MainComponent.h:533](../juce/src/MainComponent.h#L533) |
| `int diagnosticMaterialInventoryBuilds() const` | 诊断 | [MainComponent.h:534](../juce/src/MainComponent.h#L534) |
| `std::uint64_t diagnosticMaterialInventoryToken() const` | 诊断 | [MainComponent.h:535](../juce/src/MainComponent.h#L535) |
| `juce::String diagnosticMaterialPickerPhase() const` | 诊断 | [MainComponent.h:536](../juce/src/MainComponent.h#L536) |
| `juce::String diagnosticMaterialPickerQueryStatus() const` | 诊断 | [MainComponent.h:537](../juce/src/MainComponent.h#L537) |
| `juce::String diagnosticMaterialPickerMode() const` | 诊断 | [MainComponent.h:538](../juce/src/MainComponent.h#L538) |
| `juce::String diagnosticMaterialPickerReason() const` | 诊断 | [MainComponent.h:539](../juce/src/MainComponent.h#L539) |
| `int diagnosticMaterialPickerCandidateCount() const` | 诊断 | [MainComponent.h:540](../juce/src/MainComponent.h#L540) |
| `double diagnosticMaterialPickerBusyStartedMs() const` | 诊断 | [MainComponent.h:541](../juce/src/MainComponent.h#L541) |
| `double diagnosticMaterialPickerElapsedMs() const` | 诊断 | [MainComponent.h:542](../juce/src/MainComponent.h#L542) |
| `juce::var diagnosticMaterialPickerQueryEvidence() const` | 诊断 | [MainComponent.h:543](../juce/src/MainComponent.h#L543) |
| `void diagnosticMaterialPickerExpireLookupForTest()` | 诊断 | [MainComponent.h:544](../juce/src/MainComponent.h#L544) |
| `bool diagnosticMaterialVariantHandoffUi(const juce::File& output)` | 诊断 | [MainComponent.h:545](../juce/src/MainComponent.h#L545) |
| `bool diagnosticSpliceEditing(const juce::File& output,const juce::File& song)` | 诊断 | [MainComponent.h:546](../juce/src/MainComponent.h#L546) |
| `bool diagnosticSplicePitch(const juce::File& output,const juce::File& song,const juce::StringArray& recordings)` | 诊断 | [MainComponent.h:547](../juce/src/MainComponent.h#L547) |
| `bool diagnosticWrenchSync(const juce::File& output,const juce::File& song={})` | 诊断 | [MainComponent.h:548](../juce/src/MainComponent.h#L548) |
| `bool diagnosticProjectRegistrationUi(const juce::File& output)` | 诊断 | [MainComponent.h:549](../juce/src/MainComponent.h#L549) |
| `bool diagnosticRegistrationJapaneseChoiceUi(const juce::File& output)` | 诊断 | [MainComponent.h:550](../juce/src/MainComponent.h#L550) |
| `bool diagnosticSourcePreviewUi(const juce::File& output)` | 诊断 | [MainComponent.h:551](../juce/src/MainComponent.h#L551) |
| `bool diagnosticNativeMaterialOverlapUi(const juce::File& output)` | 诊断 | [MainComponent.h:552](../juce/src/MainComponent.h#L552) |
| `bool diagnosticNativeScoreReplacementUi(const juce::File& output, const juce::File& nsfModel)` | 诊断 | [MainComponent.h:553](../juce/src/MainComponent.h#L553) |
| `bool diagnosticNativeModulationInspectorUi(const juce::File& output)` | 诊断 | [MainComponent.h:554](../juce/src/MainComponent.h#L554) |
| `bool diagnosticJapanesePronunciationUi(const juce::File& output)` | 诊断 | [MainComponent.h:555](../juce/src/MainComponent.h#L555) |
| `bool diagnosticRealMultiBridgeWindow(const juce::File& projectFile,const juce::File& output)` | 诊断 | [MainComponent.h:556](../juce/src/MainComponent.h#L556) |
| `bool diagnosticInteractionProfile(const juce::File& projectFile,const juce::File& output)` | 诊断 | [MainComponent.h:558](../juce/src/MainComponent.h#L558) |
| `void diagnosticPrintRegisteredMaterialRoots() const` | 诊断 | [MainComponent.h:561](../juce/src/MainComponent.h#L561) |
| `bool diagnosticNativeForceConnectionUi(const juce::File& output)` | 诊断 | [MainComponent.h:562](../juce/src/MainComponent.h#L562) |
| `bool diagnosticTuningFragmentUi(const juce::File& output)` | 诊断 | [MainComponent.h:565](../juce/src/MainComponent.h#L565) |
| `bool diagnosticDeliverableWindow(const juce::File& project, const juce::File& output)` | 诊断 | [MainComponent.h:568](../juce/src/MainComponent.h#L568) |
| `void diagnosticCommunityDatasetImportUi(const juce::File& output, std::function<void(bool)> finished)` | 诊断 | [MainComponent.h:569](../juce/src/MainComponent.h#L569) |
| `void diagnosticMaterialLanguageUi(const juce::File&,std::function<void(bool)>)` | 诊断 | [MainComponent.h:570](../juce/src/MainComponent.h#L570) |
| `void diagnosticAutomaticMaterialSelectionUi(const juce::File& output, std::function<void(bool)> finished)` | 诊断 | [MainComponent.h:571](../juce/src/MainComponent.h#L571) |
| `void diagnosticMaterialOperationsProfile(const juce::File& bank,const juce::File& output,std::function<void(bool)> finished)` | 诊断 | [MainComponent.h:572](../juce/src/MainComponent.h#L572) |
| `void diagnosticJapaneseAutoAnnotationUi(const juce::File& output, const juce::File& modelRoot, const juce::File& recording, std::function<void(bool)> finished)` | 诊断 | [MainComponent.h:573](../juce/src/MainComponent.h#L573) |
| `bool diagnosticRenderOrderPicker()` | 诊断 | [MainComponent.h:575](../juce/src/MainComponent.h#L575) |
| `bool diagnosticIntegratedLayout(const juce::File& directory)` | 诊断 | [MainComponent.h:576](../juce/src/MainComponent.h#L576) |
| `bool diagnosticScrollZoom(const juce::File& directory)` | 诊断 | [MainComponent.h:577](../juce/src/MainComponent.h#L577) |
| `bool diagnosticClipSplit(const juce::File& directory)` | 诊断 | [MainComponent.h:578](../juce/src/MainComponent.h#L578) |
| `bool diagnosticClipTrim(const juce::File& directory)` | 诊断 | [MainComponent.h:579](../juce/src/MainComponent.h#L579) |
| `bool diagnosticTimelineSelection(const juce::File& directory)` | 诊断 | [MainComponent.h:580](../juce/src/MainComponent.h#L580) |
| `bool diagnosticClipMerge(const juce::File& directory)` | 诊断 | [MainComponent.h:581](../juce/src/MainComponent.h#L581) |
| `bool diagnosticClipGainKnob(const juce::File& directory)` | 诊断 | [MainComponent.h:582](../juce/src/MainComponent.h#L582) |
| `bool diagnosticNativeRenderedWaveform(const juce::File& directory, const juce::File& modelDirectory = {})` | 诊断 | [MainComponent.h:583](../juce/src/MainComponent.h#L583) |
| `bool diagnosticNativeWaveformPreview(const juce::File& directory)` | 诊断 | [MainComponent.h:584](../juce/src/MainComponent.h#L584) |
| `bool diagnosticNativeNoteMove(const juce::File& directory)` | 诊断 | [MainComponent.h:585](../juce/src/MainComponent.h#L585) |
| `bool diagnosticNativeNoteCopyPaste(const juce::File& directory)` | 诊断 | [MainComponent.h:586](../juce/src/MainComponent.h#L586) |
| `bool diagnosticNativeSourcePitch(const juce::File& directory, const juce::File& models)` | 诊断 | [MainComponent.h:587](../juce/src/MainComponent.h#L587) |
| `bool diagnosticTimelineNotes(const juce::File& directory)` | 诊断 | [MainComponent.h:589](../juce/src/MainComponent.h#L589) |
| `bool diagnosticTrackGainEnvelope(const juce::File& directory)` | 诊断 | [MainComponent.h:590](../juce/src/MainComponent.h#L590) |
| `bool diagnosticAdvancedEnvelope(const juce::File& directory)` | 诊断 | [MainComponent.h:591](../juce/src/MainComponent.h#L591) |
| `bool diagnosticModelessOto(const juce::File& directory)` | 诊断 | [MainComponent.h:592](../juce/src/MainComponent.h#L592) |
| `bool diagnosticOtoContinuity(const juce::File& directory,const juce::File& profileBank = {})` | 诊断 | [MainComponent.h:593](../juce/src/MainComponent.h#L593) |
| `bool diagnosticAdvancedEnvelopePanel(const juce::File& directory)` | 诊断 | [MainComponent.h:594](../juce/src/MainComponent.h#L594) |
| `bool diagnosticNativeEnvelope(const juce::File& directory)` | 诊断 | [MainComponent.h:595](../juce/src/MainComponent.h#L595) |
| `bool diagnosticEmptyTuningClip(const juce::File& directory)` | 诊断 | [MainComponent.h:596](../juce/src/MainComponent.h#L596) |
| `bool diagnosticClipEditorScope(const juce::File& directory)` | 诊断 | [MainComponent.h:597](../juce/src/MainComponent.h#L597) |
| `bool diagnosticNoteHints(const juce::File& directory)` | 诊断 | [MainComponent.h:598](../juce/src/MainComponent.h#L598) |
| `bool diagnosticCrossRegionEditing(const juce::File& directory)` | 诊断 | [MainComponent.h:599](../juce/src/MainComponent.h#L599) |
| `bool diagnosticHamoodPersistence(const juce::File& directory)` | 诊断 | [MainComponent.h:600](../juce/src/MainComponent.h#L600) |
| `bool diagnosticProjectSafety(const juce::File& directory)` | 诊断 | [MainComponent.h:601](../juce/src/MainComponent.h#L601) |
| `bool diagnosticTrackViews(const juce::File&)` | 诊断 | [MainComponent.h:602](../juce/src/MainComponent.h#L602) |
| `bool diagnosticTrackReorder(const juce::File&)` | 诊断 | [MainComponent.h:603](../juce/src/MainComponent.h#L603) |
| `bool diagnosticDecibelInput(const juce::File&)` | 诊断 | [MainComponent.h:604](../juce/src/MainComponent.h#L604) |
| `bool diagnosticPanelSplit(bool restore)` | 诊断 | [MainComponent.h:605](../juce/src/MainComponent.h#L605) |
| `bool diagnosticClipLength(const juce::File&)` | 诊断 | [MainComponent.h:606](../juce/src/MainComponent.h#L606) |
| `bool diagnosticMaterialOwner(const juce::File&)` | 诊断 | [MainComponent.h:607](../juce/src/MainComponent.h#L607) |
| `void diagnosticAnalysisDelivery(const juce::File&,std::function<void(bool)>)` | 诊断 | [MainComponent.h:608](../juce/src/MainComponent.h#L608) |
| `bool diagnosticDsScope()` | 诊断 | [MainComponent.h:609](../juce/src/MainComponent.h#L609) |
| `bool diagnosticDiffSingerHistoryPlayback(const juce::File&,const juce::File&)` | 诊断 | [MainComponent.h:610](../juce/src/MainComponent.h#L610) |
| `bool diagnosticUtauSelectionScope(const juce::File&)` | 诊断 | [MainComponent.h:611](../juce/src/MainComponent.h#L611) |
| `bool diagnosticUtauSelectionPlayback(const juce::File&,const juce::File&)` | 诊断 | [MainComponent.h:612](../juce/src/MainComponent.h#L612) |
| `bool diagnosticPianoTransport(const juce::File&,const juce::File&)` | 诊断 | [MainComponent.h:613](../juce/src/MainComponent.h#L613) |
| `bool diagnosticSelectionTransport()` | 诊断 | [MainComponent.h:614](../juce/src/MainComponent.h#L614) |
| `bool diagnosticMcpTransport(const juce::File&)` | 诊断 | [MainComponent.h:615](../juce/src/MainComponent.h#L615) |
| `bool diagnosticDsJobs()` | 诊断 | [MainComponent.h:616](../juce/src/MainComponent.h#L616) |
| `void diagnosticSavePoint(const juce::File&,std::function<void(bool)>)` | 诊断 | [MainComponent.h:617](../juce/src/MainComponent.h#L617) |
| `bool diagnosticNormalDisplay(const juce::File& directory)` | 诊断 | [MainComponent.h:618](../juce/src/MainComponent.h#L618) |
| `bool diagnosticIndependentZoom()` | 诊断 | [MainComponent.h:619](../juce/src/MainComponent.h#L619) |
| `bool diagnosticNsfPicker()` | 诊断 | [MainComponent.h:620](../juce/src/MainComponent.h#L620) |
| `bool diagnosticMld5Picker(const juce::File& output)` | 诊断 | [MainComponent.h:621](../juce/src/MainComponent.h#L621) |
| `bool diagnosticMld5RenderOrderUi(const juce::File& output)` | 诊断 | [MainComponent.h:622](../juce/src/MainComponent.h#L622) |
| `bool diagnosticEditingMixMenu(const juce::File& fixture,const juce::File& output)` | 诊断 | [MainComponent.h:623](../juce/src/MainComponent.h#L623) |
| `bool diagnosticVoicebankSelection(const juce::File& output, const juce::File& bank)` | 诊断 | [MainComponent.h:624](../juce/src/MainComponent.h#L624) |
| `void diagnosticNativeVibrato(const juce::File& folder, std::function<void(bool)> finished)` | 诊断 | [MainComponent.h:625](../juce/src/MainComponent.h#L625) |
| `bool diagnosticOutputEngine(const juce::File& folder, const juce::File& modelFolder, const juce::File& wavtool)` | 诊断 | [MainComponent.h:626](../juce/src/MainComponent.h#L626) |
| `bool diagnosticChineseCvvc(const juce::File& folder, const juce::File& modelFolder)` | 诊断 | [MainComponent.h:627](../juce/src/MainComponent.h#L627) |

## PianoRollComponent（375 个声明）

| 实际签名 | 类型 | 定义入口 |
| --- | --- | --- |
| `void resetConsonant(const juce::String& noteId)` | 业务／适配 | [PianoRollComponent.h:44](../juce/src/PianoRollComponent.h#L44) |
| `void deleteSelectedNotesRippling(const juce::String& noteId)` | 业务／适配 | [PianoRollComponent.h:46](../juce/src/PianoRollComponent.h#L46) |
| `static bool allowsSpeechTool(Tool t)` | 业务／适配 | [PianoRollComponent.h:48](../juce/src/PianoRollComponent.h#L48) |
| `static const std::array<EditorShortcut, 10>& editorShortcuts()` | 业务／适配 | [PianoRollComponent.h:89](../juce/src/PianoRollComponent.h#L89) |
| `static juce::String shortcutKeyCaption(const EditorShortcut& shortcut)` | 业务／适配 | [PianoRollComponent.h:91](../juce/src/PianoRollComponent.h#L91) |
| `static juce::String shortcutLabel(const EditorShortcut& shortcut, const I18n& strings)` | 业务／适配 | [PianoRollComponent.h:93](../juce/src/PianoRollComponent.h#L93) |
| `static juce::String shortcutLabelFor(ShortcutAction action, const I18n& strings)` | 业务／适配 | [PianoRollComponent.h:95](../juce/src/PianoRollComponent.h#L95) |
| `static juce::String shortcutKeyCaptionFor(ShortcutAction action)` | 业务／适配 | [PianoRollComponent.h:98](../juce/src/PianoRollComponent.h#L98) |
| `bool shortcutConditionHolds(ShortcutCondition condition) const` | 业务／适配 | [PianoRollComponent.h:101](../juce/src/PianoRollComponent.h#L101) |
| `static bool shortcutTableEnabled()` | 业务／适配 | [PianoRollComponent.h:105](../juce/src/PianoRollComponent.h#L105) |
| `PianoRollComponent(ProjectModel& modelToUse, const I18n& stringsToUse)` | 生命周期 | [PianoRollComponent.h:107](../juce/src/PianoRollComponent.h#L107) |
| `void setNoteDanceEnabled(bool enabled)` | 业务／适配 | [PianoRollComponent.h:108](../juce/src/PianoRollComponent.h#L108) |
| `bool isNoteDanceEnabled() const` | 业务／适配 | [PianoRollComponent.h:114](../juce/src/PianoRollComponent.h#L114) |
| `void advanceNoteDance()` | 业务／适配 | [PianoRollComponent.h:115](../juce/src/PianoRollComponent.h#L115) |
| `std::vector<DiagnosticNote> diagnosticNotes() const` | 诊断 | [PianoRollComponent.h:134](../juce/src/PianoRollComponent.h#L134) |
| `bool diagnosticHasSoundingSpan(const juce::String& id) const` | 诊断 | [PianoRollComponent.h:138](../juce/src/PianoRollComponent.h#L138) |
| `std::pair<double, double> diagnosticSoundingSpan( const juce::String& id) const` | 诊断 | [PianoRollComponent.h:145](../juce/src/PianoRollComponent.h#L145) |
| `std::vector<AmplitudeEnvelopePoint> diagnosticDrawnEnvelope( const juce::String& id) const` | 诊断 | [PianoRollComponent.h:155](../juce/src/PianoRollComponent.h#L155) |
| `void diagnosticRefresh()` | 诊断 | [PianoRollComponent.h:160](../juce/src/PianoRollComponent.h#L160) |
| `void diagnosticDeliverThumbnails()` | 诊断 | [PianoRollComponent.h:161](../juce/src/PianoRollComponent.h#L161) |
| `juce::Rectangle<float> diagnosticOverlapSourceBounds(const juce::String& id) const` | 诊断 | [PianoRollComponent.h:162](../juce/src/PianoRollComponent.h#L162) |
| `void setShowOverlap(bool show)` | 业务／适配 | [PianoRollComponent.h:164](../juce/src/PianoRollComponent.h#L164) |
| `bool showsOverlap() const` | 业务／适配 | [PianoRollComponent.h:165](../juce/src/PianoRollComponent.h#L165) |
| `const std::vector<std::pair<juce::String,juce::Rectangle<float>>>& diagnosticOverlapLines() const` | 诊断 | [PianoRollComponent.h:166](../juce/src/PianoRollComponent.h#L166) |
| `std::size_t diagnosticOverlapCardCount() const` | 诊断 | [PianoRollComponent.h:167](../juce/src/PianoRollComponent.h#L167) |
| `juce::String diagnosticOverlapSelectorTarget() const` | 诊断 | [PianoRollComponent.h:169](../juce/src/PianoRollComponent.h#L169) |
| `juce::Rectangle<float> diagnosticOverlapSelectorCloseBounds() const` | 诊断 | [PianoRollComponent.h:171](../juce/src/PianoRollComponent.h#L171) |
| `void refreshFromModel()` | 业务／适配 | [PianoRollComponent.h:173](../juce/src/PianoRollComponent.h#L173) |
| `std::vector<std::pair<juce::String,double>> nativeForcedSeams() const` | 业务／适配 | [PianoRollComponent.h:174](../juce/src/PianoRollComponent.h#L174) |
| `int crossfadeSelectedNotes(bool curved = false)` | 业务／适配 | [PianoRollComponent.h:176](../juce/src/PianoRollComponent.h#L176) |
| `std::function<void(int)> onCrossfadeTimingResolved` | 业务／适配 | [PianoRollComponent.h:177](../juce/src/PianoRollComponent.h#L177) |
| `~PianoRollComponent() override` | 生命周期 | [PianoRollComponent.h:178](../juce/src/PianoRollComponent.h#L178) |
| `void setNoteStyle(NoteStyle style)` | 业务／适配 | [PianoRollComponent.h:181](../juce/src/PianoRollComponent.h#L181) |
| `NoteStyle noteStyleValue() const` | 业务／适配 | [PianoRollComponent.h:182](../juce/src/PianoRollComponent.h#L182) |
| `const std::vector<NativeMaterialSeam>& diagnosticMaterialSeams() const` | 诊断 | [PianoRollComponent.h:183](../juce/src/PianoRollComponent.h#L183) |
| `void setPixelsPerSecond(float value)` | 业务／适配 | [PianoRollComponent.h:184](../juce/src/PianoRollComponent.h#L184) |
| `void setRowHeight(float value)` | 业务／适配 | [PianoRollComponent.h:185](../juce/src/PianoRollComponent.h#L185) |
| `void setBottomControlHeight(int height)` | 业务／适配 | [PianoRollComponent.h:186](../juce/src/PianoRollComponent.h#L186) |
| `void setSourceEditMode(bool enabled)` | 业务／适配 | [PianoRollComponent.h:187](../juce/src/PianoRollComponent.h#L187) |
| `void enterRegistrationView(std::shared_ptr<MaterialAnnotationSession> session, const juce::String& focusRegionId, std::map<juce::String, float> noteMidi = {})` | 业务／适配 | [PianoRollComponent.h:194](../juce/src/PianoRollComponent.h#L194) |
| `void exitRegistrationView()` | 业务／适配 | [PianoRollComponent.h:196](../juce/src/PianoRollComponent.h#L196) |
| `bool registrationViewActive() const` | 业务／适配 | [PianoRollComponent.h:197](../juce/src/PianoRollComponent.h#L197) |
| `std::shared_ptr<MaterialAnnotationSession> registrationSession() const` | 业务／适配 | [PianoRollComponent.h:198](../juce/src/PianoRollComponent.h#L198) |
| `std::vector<juce::String> registrationSelection() const` | 业务／适配 | [PianoRollComponent.h:199](../juce/src/PianoRollComponent.h#L199) |
| `bool finishRegistrationInput(bool accept,int direction=0)` | 业务／适配 | [PianoRollComponent.h:200](../juce/src/PianoRollComponent.h#L200) |
| `bool registrationInputActive()const` | 业务／适配 | [PianoRollComponent.h:201](../juce/src/PianoRollComponent.h#L201) |
| `std::function<void()> onRegistrationExitRequested` | 业务／适配 | [PianoRollComponent.h:202](../juce/src/PianoRollComponent.h#L202) |
| `std::function<void()> onRegistrationSaveRequested` | 业务／适配 | [PianoRollComponent.h:203](../juce/src/PianoRollComponent.h#L203) |
| `std::function<void()> onRegistrationAudition` | 业务／适配 | [PianoRollComponent.h:204](../juce/src/PianoRollComponent.h#L204) |
| `std::function<void()> onRegistrationOpenClassic` | 业务／适配 | [PianoRollComponent.h:205](../juce/src/PianoRollComponent.h#L205) |
| `std::function<void()> onRegistrationChanged` | 业务／适配 | [PianoRollComponent.h:206](../juce/src/PianoRollComponent.h#L206) |
| `std::function<void()> onRegistrationSelectionChanged` | 业务／适配 | [PianoRollComponent.h:207](../juce/src/PianoRollComponent.h#L207) |
| `std::function<void(bool redo)> onRegistrationUndo` | 业务／适配 | [PianoRollComponent.h:208](../juce/src/PianoRollComponent.h#L208) |
| `void setRegistrationSelection(const std::vector<juce::String>& regionIds)` | 业务／适配 | [PianoRollComponent.h:209](../juce/src/PianoRollComponent.h#L209) |
| `void setRegistrationParents(std::vector<PianoRollRegistrationParent> parents, bool live)` | 业务／适配 | [PianoRollComponent.h:210](../juce/src/PianoRollComponent.h#L210) |
| `void registrationRowsReplaced()` | 业务／适配 | [PianoRollComponent.h:211](../juce/src/PianoRollComponent.h#L211) |
| `void setRegistrationNotePitches(std::map<juce::String, float> midi)` | 业务／适配 | [PianoRollComponent.h:212](../juce/src/PianoRollComponent.h#L212) |
| `void registrationEdited(bool ok, const juce::String& error)` | 业务／适配 | [PianoRollComponent.h:213](../juce/src/PianoRollComponent.h#L213) |
| `std::vector<PianoRollRegistrationParent> registrationParents() const` | 业务／适配 | [PianoRollComponent.h:214](../juce/src/PianoRollComponent.h#L214) |
| `juce::Rectangle<float> registrationParentBounds(const PianoRollRegistrationParent&) const` | 业务／适配 | [PianoRollComponent.h:215](../juce/src/PianoRollComponent.h#L215) |
| `int diagnosticRegistrationBlobCount() const` | 诊断 | [PianoRollComponent.h:216](../juce/src/PianoRollComponent.h#L216) |
| `bool diagnosticRegistrationMeasured() const` | 诊断 | [PianoRollComponent.h:217](../juce/src/PianoRollComponent.h#L217) |
| `std::optional<juce::Rectangle<float>> diagnosticRegistrationBlob(const juce::String& regionId) const` | 诊断 | [PianoRollComponent.h:218](../juce/src/PianoRollComponent.h#L218) |
| `std::optional<float> diagnosticRegistrationPMarkerX(const juce::String& regionId) const` | 诊断 | [PianoRollComponent.h:219](../juce/src/PianoRollComponent.h#L219) |
| `void cancelPendingEditingForTrackChange()` | 业务／适配 | [PianoRollComponent.h:219](../juce/src/PianoRollComponent.h#L219) |
| `void setFocusedClip(const juce::String& clipId)` | 业务／适配 | [PianoRollComponent.h:220](../juce/src/PianoRollComponent.h#L220) |
| `void setFocusedTrack(const juce::String& trackId)` | 业务／适配 | [PianoRollComponent.h:221](../juce/src/PianoRollComponent.h#L221) |
| `std::function<void()> onTrackFocusChanging` | 业务／适配 | [PianoRollComponent.h:222](../juce/src/PianoRollComponent.h#L222) |
| `std::vector<juce::String> restoreVisibleSelection(const std::vector<juce::String>& ids)` | 业务／适配 | [PianoRollComponent.h:223](../juce/src/PianoRollComponent.h#L223) |
| `std::function<void(const juce::String&)> onTrackFocusChanged` | 业务／适配 | [PianoRollComponent.h:224](../juce/src/PianoRollComponent.h#L224) |
| `double viewSecondsAtPixel(int x) const` | 业务／适配 | [PianoRollComponent.h:225](../juce/src/PianoRollComponent.h#L225) |
| `double viewMidiAtPixel(int y) const` | 业务／适配 | [PianoRollComponent.h:226](../juce/src/PianoRollComponent.h#L226) |
| `int viewPixelForMidi(double midi) const` | 业务／适配 | [PianoRollComponent.h:227](../juce/src/PianoRollComponent.h#L227) |
| `bool hasFocusedTrack(const juce::String& id) const` | 业务／适配 | [PianoRollComponent.h:228](../juce/src/PianoRollComponent.h#L228) |
| `bool hasFocusedClip(const juce::String& id) const` | 业务／适配 | [PianoRollComponent.h:229](../juce/src/PianoRollComponent.h#L229) |
| `void setAutomaticGlideAmplitude(double value)` | 业务／适配 | [PianoRollComponent.h:230](../juce/src/PianoRollComponent.h#L230) |
| `std::function<void(double)> onAutomaticGlideAmplitudeChanged` | 业务／适配 | [PianoRollComponent.h:232](../juce/src/PianoRollComponent.h#L232) |
| `void setShowNoteLabels(bool enabled)` | 业务／适配 | [PianoRollComponent.h:233](../juce/src/PianoRollComponent.h#L233) |
| `void setShowPhonemeInfo(bool enabled)` | 业务／适配 | [PianoRollComponent.h:234](../juce/src/PianoRollComponent.h#L234) |
| `bool phonemeInformationVisible(const juce::String& id) const` | 业务／适配 | [PianoRollComponent.h:235](../juce/src/PianoRollComponent.h#L235) |
| `std::vector<backend::UtauPhonemeSpan> diagnosticPhonemeSpans(const juce::String& id) const` | 诊断 | [PianoRollComponent.h:237](../juce/src/PianoRollComponent.h#L237) |
| `void setReadsVoicebankInBackground(bool enabled)` | 业务／适配 | [PianoRollComponent.h:244](../juce/src/PianoRollComponent.h#L244) |
| `void setShowWaveforms(bool enabled)` | 业务／适配 | [PianoRollComponent.h:245](../juce/src/PianoRollComponent.h#L245) |
| `void setUtauNoteWaveforms( std::shared_ptr<const std::vector<UtauNoteWaveform>> waveforms)` | 业务／适配 | [PianoRollComponent.h:249](../juce/src/PianoRollComponent.h#L249) |
| `void setShowNativeRenderedWaveforms(bool show)` | 业务／适配 | [PianoRollComponent.h:253](../juce/src/PianoRollComponent.h#L253) |
| `void setNativeClipWaveforms(std::shared_ptr<const std::vector<NativeRenderedWaveform>> waveforms)` | 业务／适配 | [PianoRollComponent.h:254](../juce/src/PianoRollComponent.h#L254) |
| `std::pair<double,double> visibleTimeRange() const` | 业务／适配 | [PianoRollComponent.h:257](../juce/src/PianoRollComponent.h#L257) |
| `void setNativeWaveformRefreshPending(bool pending)` | 业务／适配 | [PianoRollComponent.h:261](../juce/src/PianoRollComponent.h#L261) |
| `void setNativeWaveformRefreshState(bool pending, int settled, int total, double elapsedMs, bool fullBanner = true)` | 业务／适配 | [PianoRollComponent.h:266](../juce/src/PianoRollComponent.h#L266) |
| `juce::String nativeWaveformBannerText() const` | 业务／适配 | [PianoRollComponent.h:271](../juce/src/PianoRollComponent.h#L271) |
| `void setShowNativeWaveforms(bool show)` | 业务／适配 | [PianoRollComponent.h:272](../juce/src/PianoRollComponent.h#L272) |
| `void setCleanNotes(bool clean)` | 业务／适配 | [PianoRollComponent.h:273](../juce/src/PianoRollComponent.h#L273) |
| `bool usesCleanNotes()const` | 业务／适配 | [PianoRollComponent.h:278](../juce/src/PianoRollComponent.h#L278) |
| `bool showsSourceWave()const` | 业务／适配 | [PianoRollComponent.h:279](../juce/src/PianoRollComponent.h#L279) |
| `bool showsRenderedWave()const` | 业务／适配 | [PianoRollComponent.h:280](../juce/src/PianoRollComponent.h#L280) |
| `bool blocksPlaybackFollow()const` | 业务／适配 | [PianoRollComponent.h:281](../juce/src/PianoRollComponent.h#L281) |
| `void setShowLyrics(bool show)` | 业务／适配 | [PianoRollComponent.h:282](../juce/src/PianoRollComponent.h#L282) |
| `void setShowIntendedNotes(bool show)` | 业务／适配 | [PianoRollComponent.h:286](../juce/src/PianoRollComponent.h#L286) |
| `void setShowScoreReferenceGhosts(bool show)` | 业务／适配 | [PianoRollComponent.h:287](../juce/src/PianoRollComponent.h#L287) |
| `bool showsIntendedNotes() const` | 业务／适配 | [PianoRollComponent.h:288](../juce/src/PianoRollComponent.h#L288) |
| `bool showsScoreReferenceGhosts() const` | 业务／适配 | [PianoRollComponent.h:289](../juce/src/PianoRollComponent.h#L289) |
| `void setShowUtauWaveforms(bool enabled)` | 业务／适配 | [PianoRollComponent.h:290](../juce/src/PianoRollComponent.h#L290) |
| `static juce::StringArray splitBatchLyrics(const juce::String& text)` | 业务／适配 | [PianoRollComponent.h:297](../juce/src/PianoRollComponent.h#L297) |
| `void diagnosticShowBatchLyrics(const juce::String& id)` | 诊断 | [PianoRollComponent.h:298](../juce/src/PianoRollComponent.h#L298) |
| `std::vector<juce::String> diagnosticBatchTargets(const juce::String& id) const` | 诊断 | [PianoRollComponent.h:299](../juce/src/PianoRollComponent.h#L299) |
| `static std::vector<int> noteMenuItemsFor(bool utauTrack)` | 业务／适配 | [PianoRollComponent.h:313](../juce/src/PianoRollComponent.h#L313) |
| `void flattenPitchLine(const juce::String& noteId, bool snapNativeToSemitone = false)` | 业务／适配 | [PianoRollComponent.h:318](../juce/src/PianoRollComponent.h#L318) |
| `void restoreOriginalPitch(const juce::String& noteId)` | 业务／适配 | [PianoRollComponent.h:319](../juce/src/PianoRollComponent.h#L319) |
| `static std::optional<float> anchorMidiForFrequency(double hertz)` | 业务／适配 | [PianoRollComponent.h:329](../juce/src/PianoRollComponent.h#L329) |
| `static double anchorFrequencyForMidi(float midi)` | 业务／适配 | [PianoRollComponent.h:330](../juce/src/PianoRollComponent.h#L330) |
| `double referencePitchHz() const` | 业务／适配 | [PianoRollComponent.h:331](../juce/src/PianoRollComponent.h#L331) |
| `std::optional<float> projectAnchorMidiForFrequency(double hertz) const` | 业务／适配 | [PianoRollComponent.h:332](../juce/src/PianoRollComponent.h#L332) |
| `double projectAnchorFrequencyForMidi(float midi) const` | 业务／适配 | [PianoRollComponent.h:333](../juce/src/PianoRollComponent.h#L333) |
| `bool setReferencePitchHz(double hz)` | 业务／适配 | [PianoRollComponent.h:334](../juce/src/PianoRollComponent.h#L334) |
| `static std::vector<PitchCurveEditPoint> anchorsWithFrequency( std::vector<PitchCurveEditPoint> anchors, int anchorIndex, double hertz)` | 业务／适配 | [PianoRollComponent.h:342](../juce/src/PianoRollComponent.h#L342) |
| `static bool anchorMenuChoiceHandled(int choice)` | 业务／适配 | [PianoRollComponent.h:351](../juce/src/PianoRollComponent.h#L351) |
| `std::vector<int> diagnosticAnchorMenuIds( const juce::String& noteId, int anchorIndex)` | 诊断 | [PianoRollComponent.h:352](../juce/src/PianoRollComponent.h#L352) |
| `std::vector<int> diagnosticEnabledAnchorMenuIds( const juce::String& noteId, int anchorIndex)` | 诊断 | [PianoRollComponent.h:354](../juce/src/PianoRollComponent.h#L354) |
| `std::optional<double> pasteAnchorSeconds() const` | 业务／适配 | [PianoRollComponent.h:364](../juce/src/PianoRollComponent.h#L364) |
| `std::vector<int> diagnosticEnabledNoteMenuIds( const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:368](../juce/src/PianoRollComponent.h#L368) |
| `void applyNoteMenuChoice(const juce::String& noteId, int result, double split, const std::vector<juce::String>& mergeIds, double contextSeconds = std::numeric_limits<double>::quiet_NaN())` | 业务／适配 | [PianoRollComponent.h:373](../juce/src/PianoRollComponent.h#L373) |
| `std::vector<int> diagnosticNoteMenuIds(const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:376](../juce/src/PianoRollComponent.h#L376) |
| `void diagnosticJoinFragment(const juce::String& noteId)` | 诊断 | [PianoRollComponent.h:377](../juce/src/PianoRollComponent.h#L377) |
| `juce::String diagnosticNoteMenuLabel(const juce::String& noteId, int itemId) const` | 诊断 | [PianoRollComponent.h:381](../juce/src/PianoRollComponent.h#L381) |
| `std::vector<juce::String> diagnosticNoteMenuLayout( const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:382](../juce/src/PianoRollComponent.h#L382) |
| `static std::vector<int> drawLengthDivisions()` | 业务／适配 | [PianoRollComponent.h:389](../juce/src/PianoRollComponent.h#L389) |
| `void setDrawLengthDivision(int division)` | 业务／适配 | [PianoRollComponent.h:392](../juce/src/PianoRollComponent.h#L392) |
| `int drawLengthDivision() const` | 业务／适配 | [PianoRollComponent.h:393](../juce/src/PianoRollComponent.h#L393) |
| `static double drawnLengthFor(double draggedSeconds, double unitSeconds, double availableSeconds)` | 业务／适配 | [PianoRollComponent.h:399](../juce/src/PianoRollComponent.h#L399) |
| `bool diagnosticDrawingNote() const` | 诊断 | [PianoRollComponent.h:404](../juce/src/PianoRollComponent.h#L404) |
| `double diagnosticDrawnStart() const` | 诊断 | [PianoRollComponent.h:405](../juce/src/PianoRollComponent.h#L405) |
| `double diagnosticDrawnLength() const` | 诊断 | [PianoRollComponent.h:406](../juce/src/PianoRollComponent.h#L406) |
| `bool showsUtauWaveforms() const` | 业务／适配 | [PianoRollComponent.h:408](../juce/src/PianoRollComponent.h#L408) |
| `std::optional<std::pair<double, double>> diagnosticWaveformSpan( const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:412](../juce/src/PianoRollComponent.h#L412) |
| `void setShowNoteRange(bool enabled)` | 业务／适配 | [PianoRollComponent.h:417](../juce/src/PianoRollComponent.h#L417) |
| `void setShowEnvelope(bool enabled)` | 业务／适配 | [PianoRollComponent.h:418](../juce/src/PianoRollComponent.h#L418) |
| `void setShowPitchLine(bool enabled)` | 业务／适配 | [PianoRollComponent.h:423](../juce/src/PianoRollComponent.h#L423) |
| `bool showsPitchLine() const` | 业务／适配 | [PianoRollComponent.h:424](../juce/src/PianoRollComponent.h#L424) |
| `void setShowOriginalPitchLine(bool show)` | 业务／适配 | [PianoRollComponent.h:425](../juce/src/PianoRollComponent.h#L425) |
| `bool showsOriginalPitchLine() const` | 业务／适配 | [PianoRollComponent.h:426](../juce/src/PianoRollComponent.h#L426) |
| `void setConsonantPitchDashed(bool show)` | 业务／适配 | [PianoRollComponent.h:427](../juce/src/PianoRollComponent.h#L427) |
| `bool showsConsonantPitchDashed() const` | 业务／适配 | [PianoRollComponent.h:428](../juce/src/PianoRollComponent.h#L428) |
| `bool diagnosticConsonantAnalysisPending() const` | 诊断 | [PianoRollComponent.h:429](../juce/src/PianoRollComponent.h#L429) |
| `juce::Path diagnosticDiffSingerPitchReference(const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:430](../juce/src/PianoRollComponent.h#L430) |
| `void diagnosticSetCulling(bool enabled)` | 诊断 | [PianoRollComponent.h:434](../juce/src/PianoRollComponent.h#L434) |
| `juce::Rectangle<float> diagnosticPrefixBadgeBounds(const juce::String& id) const` | 诊断 | [PianoRollComponent.h:437](../juce/src/PianoRollComponent.h#L437) |
| `bool diagnosticAliasEditorOpen() const` | 诊断 | [PianoRollComponent.h:442](../juce/src/PianoRollComponent.h#L442) |
| `void diagnosticCancelAliasEdit()` | 诊断 | [PianoRollComponent.h:447](../juce/src/PianoRollComponent.h#L447) |
| `void commitPendingAliasEdit()` | 业务／适配 | [PianoRollComponent.h:448](../juce/src/PianoRollComponent.h#L448) |
| `juce::String diagnosticAliasEditorNoteId() const` | 诊断 | [PianoRollComponent.h:450](../juce/src/PianoRollComponent.h#L450) |
| `juce::String diagnosticAliasEditorText() const` | 诊断 | [PianoRollComponent.h:454](../juce/src/PianoRollComponent.h#L454) |
| `bool diagnosticAliasEditorHasFocus() const` | 诊断 | [PianoRollComponent.h:458](../juce/src/PianoRollComponent.h#L458) |
| `bool diagnosticAliasEditorAllSelected() const` | 诊断 | [PianoRollComponent.h:463](../juce/src/PianoRollComponent.h#L463) |
| `juce::Rectangle<int> diagnosticAliasEditorBounds() const` | 诊断 | [PianoRollComponent.h:468](../juce/src/PianoRollComponent.h#L468) |
| `void diagnosticTypeInAliasEditor(const juce::String& text)` | 诊断 | [PianoRollComponent.h:473](../juce/src/PianoRollComponent.h#L473) |
| `juce::String diagnosticConsonantHandleAt( juce::Point<float> position) const` | 诊断 | [PianoRollComponent.h:481](../juce/src/PianoRollComponent.h#L481) |
| `void setPaintDiagnosticEnabled(bool enabled)` | 业务／适配 | [PianoRollComponent.h:521](../juce/src/PianoRollComponent.h#L521) |
| `const PaintDiagnostic& diagnosticPaint() const` | 诊断 | [PianoRollComponent.h:522](../juce/src/PianoRollComponent.h#L522) |
| `void setDiagnosticVisiblePitchReference(bool enabled)` | 业务／适配 | [PianoRollComponent.h:523](../juce/src/PianoRollComponent.h#L523) |
| `std::optional<juce::Point<float>> diagnosticVibratoHandle( const juce::String& noteId, const juce::String& which) const` | 诊断 | [PianoRollComponent.h:527](../juce/src/PianoRollComponent.h#L527) |
| `std::vector<PitchCurveEditPoint> diagnosticPitchAnchors(const juce::String& id)` | 诊断 | [PianoRollComponent.h:529](../juce/src/PianoRollComponent.h#L529) |
| `std::optional<TransitionBridge> diagnosticTransitionBridge( const juce::String& id)` | 诊断 | [PianoRollComponent.h:545](../juce/src/PianoRollComponent.h#L545) |
| `std::optional<float> diagnosticPitchLineAt(const juce::String& id, double absoluteSeconds)` | 诊断 | [PianoRollComponent.h:547](../juce/src/PianoRollComponent.h#L547) |
| `std::optional<std::pair<double, double>> diagnosticPitchLineSpan( const juce::String& id)` | 诊断 | [PianoRollComponent.h:549](../juce/src/PianoRollComponent.h#L549) |
| `PitchGrid diagnosticPitchGrid() const` | 诊断 | [PianoRollComponent.h:553](../juce/src/PianoRollComponent.h#L553) |
| `std::vector<int> diagnosticGridKeyRows() const` | 诊断 | [PianoRollComponent.h:555](../juce/src/PianoRollComponent.h#L555) |
| `bool diagnosticSetPitchGrid(PitchGrid grid)` | 诊断 | [PianoRollComponent.h:563](../juce/src/PianoRollComponent.h#L563) |
| `void diagnosticQuantise(const std::vector<juce::String>& ids)` | 诊断 | [PianoRollComponent.h:566](../juce/src/PianoRollComponent.h#L566) |
| `std::vector<PitchCurveEditPoint> diagnosticOfferedPitchAnchors( const juce::String& id)` | 诊断 | [PianoRollComponent.h:571](../juce/src/PianoRollComponent.h#L571) |
| `bool diagnosticDraggingAnchor() const` | 诊断 | [PianoRollComponent.h:573](../juce/src/PianoRollComponent.h#L573) |
| `juce::String diagnosticPitchGestureState() const` | 诊断 | [PianoRollComponent.h:577](../juce/src/PianoRollComponent.h#L577) |
| `void diagnosticCommitAliasEdit(const juce::String& text)` | 诊断 | [PianoRollComponent.h:585](../juce/src/PianoRollComponent.h#L585) |
| `float diagnosticYForMidi(float midi) const` | 诊断 | [PianoRollComponent.h:593](../juce/src/PianoRollComponent.h#L593) |
| `juce::Rectangle<float> diagnosticNativeYellowBounds(const juce::String& id) const` | 诊断 | [PianoRollComponent.h:599](../juce/src/PianoRollComponent.h#L599) |
| `std::size_t diagnosticPendingNativeWaveforms(juce::Rectangle<int> area) const` | 诊断 | [PianoRollComponent.h:600](../juce/src/PianoRollComponent.h#L600) |
| `std::size_t diagnosticHitCount() const` | 诊断 | [PianoRollComponent.h:601](../juce/src/PianoRollComponent.h#L601) |
| `float diagnosticHitX(std::size_t index) const` | 诊断 | [PianoRollComponent.h:602](../juce/src/PianoRollComponent.h#L602) |
| `juce::Rectangle<float> diagnosticHitBounds(std::size_t index) const` | 诊断 | [PianoRollComponent.h:606](../juce/src/PianoRollComponent.h#L606) |
| `juce::String diagnosticHitNoteId(std::size_t index) const` | 诊断 | [PianoRollComponent.h:611](../juce/src/PianoRollComponent.h#L611) |
| `juce::Rectangle<float> diagnosticHitNominalBounds(std::size_t index) const` | 诊断 | [PianoRollComponent.h:616](../juce/src/PianoRollComponent.h#L616) |
| `bool diagnosticNativeTrimDragging() const` | 诊断 | [PianoRollComponent.h:621](../juce/src/PianoRollComponent.h#L621) |
| `void diagnosticBeginMoveDrag(const juce::String& noteId, double deltaSeconds)` | 诊断 | [PianoRollComponent.h:624](../juce/src/PianoRollComponent.h#L624) |
| `juce::Rectangle<int> diagnosticDragRepaintArea(float mouseX) const` | 诊断 | [PianoRollComponent.h:625](../juce/src/PianoRollComponent.h#L625) |
| `std::array<double, 3> diagnosticRegionEdges(std::size_t index) const` | 诊断 | [PianoRollComponent.h:628](../juce/src/PianoRollComponent.h#L628) |
| `int diagnosticRegionCount(std::size_t index) const` | 诊断 | [PianoRollComponent.h:630](../juce/src/PianoRollComponent.h#L630) |
| `juce::StringArray diagnosticRegionFlagFields( const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:632](../juce/src/PianoRollComponent.h#L632) |
| `bool diagnosticGapItemsEnabled(const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:635](../juce/src/PianoRollComponent.h#L635) |
| `juce::String diagnosticFlagPointValueText( const juce::String& noteId, int index) const` | 诊断 | [PianoRollComponent.h:641](../juce/src/PianoRollComponent.h#L641) |
| `juce::String diagnosticFlagPointValueBlurb( const juce::String& noteId, int index) const` | 诊断 | [PianoRollComponent.h:646](../juce/src/PianoRollComponent.h#L646) |
| `juce::String diagnosticGapAt(juce::Point<float> position) const` | 诊断 | [PianoRollComponent.h:651](../juce/src/PianoRollComponent.h#L651) |
| `void diagnosticCloseGapAt(juce::Point<float> position)` | 诊断 | [PianoRollComponent.h:660](../juce/src/PianoRollComponent.h#L660) |
| `juce::String diagnosticInsertNoteAt(juce::Point<float> position)` | 诊断 | [PianoRollComponent.h:665](../juce/src/PianoRollComponent.h#L665) |
| `double diagnosticGapUnitSeconds(const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:670](../juce/src/PianoRollComponent.h#L670) |
| `double diagnosticQuarterBarSeconds(const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:674](../juce/src/PianoRollComponent.h#L674) |
| `bool diagnosticJieHandleAt(juce::Point<float> position) const` | 诊断 | [PianoRollComponent.h:679](../juce/src/PianoRollComponent.h#L679) |
| `float diagnosticEdgeX(double seconds) const` | 诊断 | [PianoRollComponent.h:683](../juce/src/PianoRollComponent.h#L683) |
| `float diagnosticNoteY(std::size_t index) const` | 诊断 | [PianoRollComponent.h:687](../juce/src/PianoRollComponent.h#L687) |
| `void diagnosticBeginConsonantDrag(const juce::String& noteId, double previewPreutterance)` | 诊断 | [PianoRollComponent.h:690](../juce/src/PianoRollComponent.h#L690) |
| `bool diagnosticGrabConsonantHandle(std::size_t index)` | 诊断 | [PianoRollComponent.h:695](../juce/src/PianoRollComponent.h#L695) |
| `double diagnosticConsonantRangeMin() const` | 诊断 | [PianoRollComponent.h:696](../juce/src/PianoRollComponent.h#L696) |
| `double diagnosticConsonantRangeMax() const` | 诊断 | [PianoRollComponent.h:700](../juce/src/PianoRollComponent.h#L700) |
| `bool diagnosticConsonantSetsPin() const` | 诊断 | [PianoRollComponent.h:704](../juce/src/PianoRollComponent.h#L704) |
| `double diagnosticConsonantPreview() const` | 诊断 | [PianoRollComponent.h:705](../juce/src/PianoRollComponent.h#L705) |
| `int diagnosticConsonantVelocity() const` | 诊断 | [PianoRollComponent.h:706](../juce/src/PianoRollComponent.h#L706) |
| `void diagnosticDragConsonantTo(double preutteranceSeconds)` | 诊断 | [PianoRollComponent.h:709](../juce/src/PianoRollComponent.h#L709) |
| `void diagnosticReleaseDrag()` | 诊断 | [PianoRollComponent.h:715](../juce/src/PianoRollComponent.h#L715) |
| `void diagnosticBeginResizeDrag(const juce::String& noteId, double previewStart, double previewDuration)` | 诊断 | [PianoRollComponent.h:716](../juce/src/PianoRollComponent.h#L716) |
| `juce::Rectangle<int> diagnosticPlayheadBand() const` | 诊断 | [PianoRollComponent.h:719](../juce/src/PianoRollComponent.h#L719) |
| `double diagnosticPreviewMoveDelta() const` | 诊断 | [PianoRollComponent.h:723](../juce/src/PianoRollComponent.h#L723) |
| `void ensureDefaultEnvelope(const juce::String& noteId)` | 业务／适配 | [PianoRollComponent.h:729](../juce/src/PianoRollComponent.h#L729) |
| `int applyTailFade(int mode)` | 业务／适配 | [PianoRollComponent.h:730](../juce/src/PianoRollComponent.h#L730) |
| `std::vector<OtoRegionGuide> otoRegionGuidesFor(const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:731](../juce/src/PianoRollComponent.h#L731) |
| `std::vector<AmplitudeEnvelopePoint> tailFadeBaseEnvelope(const juce::String& id) const` | 业务／适配 | [PianoRollComponent.h:732](../juce/src/PianoRollComponent.h#L732) |
| `std::optional<backend::UtauTailFadeSpan> headEnvelopeSpanFor(const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:733](../juce/src/PianoRollComponent.h#L733) |
| `std::optional<backend::UtauTailFadeSpan> tailFadeSpanFor(const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:734](../juce/src/PianoRollComponent.h#L734) |
| `std::optional<backend::UtauTailFadeSpan> diagnosticTailFadeSpan(const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:735](../juce/src/PianoRollComponent.h#L735) |
| `std::vector<AmplitudeEnvelopePoint> diagnosticTailFadePicture(const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:736](../juce/src/PianoRollComponent.h#L736) |
| `static const std::vector<EnvelopePreset>& envelopePresets()` | 业务／适配 | [PianoRollComponent.h:762](../juce/src/PianoRollComponent.h#L762) |
| `static std::vector<AmplitudeEnvelopePoint> envelopePresetPoints( const EnvelopePreset& preset, double first, double last)` | 业务／适配 | [PianoRollComponent.h:765](../juce/src/PianoRollComponent.h#L765) |
| `int applyEnvelopePreset(const EnvelopePreset& preset)` | 业务／适配 | [PianoRollComponent.h:769](../juce/src/PianoRollComponent.h#L769) |
| `int applyEnvelopePresetToSelection(const EnvelopePreset&,const std::vector<juce::String>& ids, const juce::String& nativeTrack,std::uint64_t revision,std::uint64_t document)` | 业务／适配 | [PianoRollComponent.h:770](../juce/src/PianoRollComponent.h#L770) |
| `int applyEnvelopePreset(double attackSeconds, double releaseSeconds, float plateauEndDb)` | 业务／适配 | [PianoRollComponent.h:774](../juce/src/PianoRollComponent.h#L774) |
| `static std::vector<AmplitudeEnvelopePoint> envelopeWithPointAt( std::vector<AmplitudeEnvelopePoint> envelope, double timeSeconds)` | 业务／适配 | [PianoRollComponent.h:778](../juce/src/PianoRollComponent.h#L778) |
| `float diagnosticAmplitudeLaneY(float gainDb) const` | 诊断 | [PianoRollComponent.h:783](../juce/src/PianoRollComponent.h#L783) |
| `std::vector<juce::Point<float>> diagnosticCvvcEnvelopeHandles( const juce::String& noteId, int part, bool amplitude) const` | 诊断 | [PianoRollComponent.h:787](../juce/src/PianoRollComponent.h#L787) |
| `juce::Rectangle<float> diagnosticCvvcPhonemeTab(const juce::String&, int part) const` | 诊断 | [PianoRollComponent.h:789](../juce/src/PianoRollComponent.h#L789) |
| `juce::Rectangle<float> diagnosticCvvcBoundary(const juce::String&, int part) const` | 诊断 | [PianoRollComponent.h:790](../juce/src/PianoRollComponent.h#L790) |
| `bool hasSelectedCvvcPhoneme() const` | 业务／适配 | [PianoRollComponent.h:791](../juce/src/PianoRollComponent.h#L791) |
| `std::optional<CvvcEnvelopeSelection> selectedCvvcEnvelope() const` | 业务／适配 | [PianoRollComponent.h:799](../juce/src/PianoRollComponent.h#L799) |
| `std::vector<AmplitudeEnvelopePoint> diagnosticDisplayEnvelope(const juce::String& id) const` | 诊断 | [PianoRollComponent.h:802](../juce/src/PianoRollComponent.h#L802) |
| `std::uint64_t displayedRevision()const` | 业务／适配 | [PianoRollComponent.h:804](../juce/src/PianoRollComponent.h#L804) |
| `std::vector<AmplitudeEnvelopePoint> displayedNoteEnvelope( const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:805](../juce/src/PianoRollComponent.h#L805) |
| `static float diagnosticAmplitudeDbAt( const std::vector<AmplitudeEnvelopePoint>& points, double timeSeconds)` | 诊断 | [PianoRollComponent.h:816](../juce/src/PianoRollComponent.h#L816) |
| `std::optional<DrawnNoteWaveform> diagnosticDrawnNoteWaveform( const juce::String& noteId) const` | 诊断 | [PianoRollComponent.h:830](../juce/src/PianoRollComponent.h#L830) |
| `std::vector<AmplitudeEnvelopePoint> diagnosticMapAmplitudeEnvelope( const std::vector<AmplitudeEnvelopePoint>& source, const juce::String& sourceNoteId, const juce::String& targetNoteId) const` | 诊断 | [PianoRollComponent.h:832](../juce/src/PianoRollComponent.h#L832) |
| `void setSampleRegions(const std::vector<SampleRegionSetting>& regions, int activeRegion)` | 业务／适配 | [PianoRollComponent.h:835](../juce/src/PianoRollComponent.h#L835) |
| `void setPlayheadSeconds(double seconds)` | 业务／适配 | [PianoRollComponent.h:836](../juce/src/PianoRollComponent.h#L836) |
| `void setTool(Tool nextTool)` | 业务／适配 | [PianoRollComponent.h:837](../juce/src/PianoRollComponent.h#L837) |
| `bool separationToolsAvailable() const` | 业务／适配 | [PianoRollComponent.h:838](../juce/src/PianoRollComponent.h#L838) |
| `Tool currentTool() const` | 业务／适配 | [PianoRollComponent.h:839](../juce/src/PianoRollComponent.h#L839) |
| `std::function<void()> onToolChanged` | 业务／适配 | [PianoRollComponent.h:841](../juce/src/PianoRollComponent.h#L841) |
| `DrawAction drawAction() const` | 业务／适配 | [PianoRollComponent.h:842](../juce/src/PianoRollComponent.h#L842) |
| `void setDrawAction(DrawAction action)` | 业务／适配 | [PianoRollComponent.h:843](../juce/src/PianoRollComponent.h#L843) |
| `PitchScope pitchScope() const` | 业务／适配 | [PianoRollComponent.h:844](../juce/src/PianoRollComponent.h#L844) |
| `void setPitchScope(PitchScope scope)` | 业务／适配 | [PianoRollComponent.h:845](../juce/src/PianoRollComponent.h#L845) |
| `std::vector<ResolvedConnectionPitchCurve> diagnosticConnectionPitchCurves() const` | 诊断 | [PianoRollComponent.h:846](../juce/src/PianoRollComponent.h#L846) |
| `std::optional<juce::Point<float>> diagnosticConnectionPitchPoint(const juce::String&, int) const` | 诊断 | [PianoRollComponent.h:847](../juce/src/PianoRollComponent.h#L847) |
| `std::optional<juce::Point<float>> diagnosticConnectionPitchBezierHandle(const juce::String&,int,int) const` | 诊断 | [PianoRollComponent.h:848](../juce/src/PianoRollComponent.h#L848) |
| `bool diagnosticConnectionPitchShape(const juce::String&, int, PitchCurveShape)` | 诊断 | [PianoRollComponent.h:849](../juce/src/PianoRollComponent.h#L849) |
| `bool diagnosticRestoreConnectionPitchCurve(const juce::String& id,int index)` | 诊断 | [PianoRollComponent.h:850](../juce/src/PianoRollComponent.h#L850) |
| `bool diffSingerPitchRestoreAvailable() const` | 业务／适配 | [PianoRollComponent.h:851](../juce/src/PianoRollComponent.h#L851) |
| `bool diffSingerPitchRestoreMode() const` | 业务／适配 | [PianoRollComponent.h:852](../juce/src/PianoRollComponent.h#L852) |
| `void setDiffSingerPitchRestoreMode(bool enabled)` | 业务／适配 | [PianoRollComponent.h:853](../juce/src/PianoRollComponent.h#L853) |
| `bool diffSingerPitchOffsetAvailable() const` | 业务／适配 | [PianoRollComponent.h:854](../juce/src/PianoRollComponent.h#L854) |
| `bool diffSingerPitchOffsetMode() const` | 业务／适配 | [PianoRollComponent.h:855](../juce/src/PianoRollComponent.h#L855) |
| `void setDiffSingerPitchOffsetMode(bool enabled)` | 业务／适配 | [PianoRollComponent.h:856](../juce/src/PianoRollComponent.h#L856) |
| `bool cancelDiffSingerPitchOffsetGesture()` | 业务／适配 | [PianoRollComponent.h:857](../juce/src/PianoRollComponent.h#L857) |
| `std::function<void()> onPitchPointModeChanged` | 业务／适配 | [PianoRollComponent.h:858](../juce/src/PianoRollComponent.h#L858) |
| `juce::String flagLaneFlag() const` | 业务／适配 | [PianoRollComponent.h:863](../juce/src/PianoRollComponent.h#L863) |
| `FlagEditMode flagEditMode() const` | 业务／适配 | [PianoRollComponent.h:865](../juce/src/PianoRollComponent.h#L865) |
| `void setFlagEditMode(FlagEditMode mode)` | 业务／适配 | [PianoRollComponent.h:866](../juce/src/PianoRollComponent.h#L866) |
| `void setFlagLaneFlag(const juce::String& flag)` | 业务／适配 | [PianoRollComponent.h:867](../juce/src/PianoRollComponent.h#L867) |
| `void setDiffSingerFlagContext(bool enabled, const juce::var& capabilities)` | 业务／适配 | [PianoRollComponent.h:868](../juce/src/PianoRollComponent.h#L868) |
| `void setHifisamplerFlagContext(bool enabled)` | 业务／适配 | [PianoRollComponent.h:869](../juce/src/PianoRollComponent.h#L869) |
| `void setNativeWcsFlagContext(bool)` | 业务／适配 | [PianoRollComponent.h:870](../juce/src/PianoRollComponent.h#L870) |
| `void setReFlagResampler(const juce::File&)` | 业务／适配 | [PianoRollComponent.h:871](../juce/src/PianoRollComponent.h#L871) |
| `bool usesReFlagLane() const` | 业务／适配 | [PianoRollComponent.h:872](../juce/src/PianoRollComponent.h#L872) |
| `bool setDiffSingerParameterLayer(bool actual)` | 业务／适配 | [PianoRollComponent.h:873](../juce/src/PianoRollComponent.h#L873) |
| `bool hasDiffSingerParameters() const` | 业务／适配 | [PianoRollComponent.h:874](../juce/src/PianoRollComponent.h#L874) |
| `juce::Rectangle<float> flagLaneLayerBounds(bool actual) const` | 业务／适配 | [PianoRollComponent.h:875](../juce/src/PianoRollComponent.h#L875) |
| `juce::Rectangle<float> flagLaneOffsetEnableBounds() const` | 业务／适配 | [PianoRollComponent.h:876](../juce/src/PianoRollComponent.h#L876) |
| `std::function<void()> onDiffSingerParameterLaneRequested` | 业务／适配 | [PianoRollComponent.h:877](../juce/src/PianoRollComponent.h#L877) |
| `bool flagLaneParameterSupported(const juce::String& flag) const` | 业务／适配 | [PianoRollComponent.h:878](../juce/src/PianoRollComponent.h#L878) |
| `juce::StringArray unsupportedDiffSingerFlagCurves() const` | 业务／适配 | [PianoRollComponent.h:879](../juce/src/PianoRollComponent.h#L879) |
| `juce::Rectangle<float> flagLaneSwitchBounds() const` | 业务／适配 | [PianoRollComponent.h:880](../juce/src/PianoRollComponent.h#L880) |
| `std::pair<float, float> flagLaneWindow() const` | 业务／适配 | [PianoRollComponent.h:885](../juce/src/PianoRollComponent.h#L885) |
| `float flagLaneZoom() const` | 业务／适配 | [PianoRollComponent.h:886](../juce/src/PianoRollComponent.h#L886) |
| `void nudgeFlagLaneZoom(bool zoomIn)` | 业务／适配 | [PianoRollComponent.h:887](../juce/src/PianoRollComponent.h#L887) |
| `juce::Rectangle<float> flagLaneZoomButtonBounds(bool zoomIn) const` | 业务／适配 | [PianoRollComponent.h:888](../juce/src/PianoRollComponent.h#L888) |
| `juce::Rectangle<float> flagLaneBounds() const` | 业务／适配 | [PianoRollComponent.h:889](../juce/src/PianoRollComponent.h#L889) |
| `std::vector<FlagCurvePoint> flagLaneCurveFor( const NoteData& note) const` | 业务／适配 | [PianoRollComponent.h:895](../juce/src/PianoRollComponent.h#L895) |
| `std::pair<double, double> flagLaneSpanFor( const NoteData& note) const` | 业务／适配 | [PianoRollComponent.h:900](../juce/src/PianoRollComponent.h#L900) |
| `std::pair<double, double> flagLaneDrawnSpan( const NoteData& note, double absoluteStart) const` | 业务／适配 | [PianoRollComponent.h:905](../juce/src/PianoRollComponent.h#L905) |
| `juce::Point<float> diagnosticFlagHandleCentre( const juce::String& noteId, int index) const` | 诊断 | [PianoRollComponent.h:908](../juce/src/PianoRollComponent.h#L908) |
| `std::vector<juce::String> chosenNoteIds( const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:912](../juce/src/PianoRollComponent.h#L912) |
| `bool flagResetAvailable( const std::vector<juce::String>& noteIds) const` | 业务／适配 | [PianoRollComponent.h:918](../juce/src/PianoRollComponent.h#L918) |
| `bool ownOtoRestoreAvailable( const std::vector<juce::String>& noteIds) const` | 业务／适配 | [PianoRollComponent.h:922](../juce/src/PianoRollComponent.h#L922) |
| `bool flagResetAvailableForNote(const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:927](../juce/src/PianoRollComponent.h#L927) |
| `std::vector<juce::String> laneNoteIds() const` | 业务／适配 | [PianoRollComponent.h:929](../juce/src/PianoRollComponent.h#L929) |
| `bool flagResetAvailableForLane() const` | 业务／适配 | [PianoRollComponent.h:931](../juce/src/PianoRollComponent.h#L931) |
| `void showFlagLaneSwitchContextMenu(juce::Point<int> screenPosition)` | 业务／适配 | [PianoRollComponent.h:932](../juce/src/PianoRollComponent.h#L932) |
| `const TrackData* trackForNote(const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:933](../juce/src/PianoRollComponent.h#L933) |
| `bool flagCurveActiveFor(const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:937](../juce/src/PianoRollComponent.h#L937) |
| `juce::Rectangle<float> flagLanePlotBounds() const` | 业务／适配 | [PianoRollComponent.h:938](../juce/src/PianoRollComponent.h#L938) |
| `float flagLaneY(float value) const` | 业务／适配 | [PianoRollComponent.h:939](../juce/src/PianoRollComponent.h#L939) |
| `float flagValueFromLaneY(float y) const` | 业务／适配 | [PianoRollComponent.h:940](../juce/src/PianoRollComponent.h#L940) |
| `static juce::String amplitudeZoomLabel(bool zoomIn)` | 业务／适配 | [PianoRollComponent.h:945](../juce/src/PianoRollComponent.h#L945) |
| `static FlagPointMenuState flagPointMenuState(int pointCount, float value)` | 业务／适配 | [PianoRollComponent.h:959](../juce/src/PianoRollComponent.h#L959) |
| `static bool keyboardLabelVisible(int midi, float rowHeight)` | 业务／适配 | [PianoRollComponent.h:965](../juce/src/PianoRollComponent.h#L965) |
| `SpliceCrossing spliceCrossingFor( const NoteData& note, double absoluteStart, double firstTime, double lastTime) const` | 业务／适配 | [PianoRollComponent.h:976](../juce/src/PianoRollComponent.h#L976) |
| `void selectAllNotes()` | 业务／适配 | [PianoRollComponent.h:979](../juce/src/PianoRollComponent.h#L979) |
| `std::size_t diagnosticSelectedCount() const` | 诊断 | [PianoRollComponent.h:980](../juce/src/PianoRollComponent.h#L980) |
| `void clearNoteSelection()` | 业务／适配 | [PianoRollComponent.h:981](../juce/src/PianoRollComponent.h#L981) |
| `void setSelectedNoteIds(const std::vector<juce::String>& noteIds,bool notify=true)` | 业务／适配 | [PianoRollComponent.h:982](../juce/src/PianoRollComponent.h#L982) |
| `std::vector<juce::String> selectedNoteIds() const` | 业务／适配 | [PianoRollComponent.h:983](../juce/src/PianoRollComponent.h#L983) |
| `bool canEditSelectedNativeVibrato() const` | 业务／适配 | [PianoRollComponent.h:984](../juce/src/PianoRollComponent.h#L984) |
| `void showSelectedNativeVibratoDialog()` | 业务／适配 | [PianoRollComponent.h:985](../juce/src/PianoRollComponent.h#L985) |
| `void deleteSelectedNotes()` | 业务／适配 | [PianoRollComponent.h:987](../juce/src/PianoRollComponent.h#L987) |
| `std::optional<juce::Range<double>> selectedNotesTimeSpan(bool* utauSelection=nullptr) const` | 业务／适配 | [PianoRollComponent.h:990](../juce/src/PianoRollComponent.h#L990) |
| `int pixelForSeconds(double seconds) const` | 业务／适配 | [PianoRollComponent.h:991](../juce/src/PianoRollComponent.h#L991) |
| `double secondsForPixel(int pixel) const` | 业务／适配 | [PianoRollComponent.h:992](../juce/src/PianoRollComponent.h#L992) |
| `void paint(juce::Graphics& g) override` | 业务／适配 | [PianoRollComponent.h:993](../juce/src/PianoRollComponent.h#L993) |
| `void lookAndFeelChanged() override` | 业务／适配 | [PianoRollComponent.h:995](../juce/src/PianoRollComponent.h#L995) |
| `void mouseMove(const juce::MouseEvent& event) override` | 业务／适配 | [PianoRollComponent.h:996](../juce/src/PianoRollComponent.h#L996) |
| `void mouseExit(const juce::MouseEvent& event) override` | 业务／适配 | [PianoRollComponent.h:997](../juce/src/PianoRollComponent.h#L997) |
| `void mouseDown(const juce::MouseEvent& event) override` | 业务／适配 | [PianoRollComponent.h:998](../juce/src/PianoRollComponent.h#L998) |
| `void mouseDoubleClick(const juce::MouseEvent& event) override` | 业务／适配 | [PianoRollComponent.h:999](../juce/src/PianoRollComponent.h#L999) |
| `void mouseDrag(const juce::MouseEvent& event) override` | 业务／适配 | [PianoRollComponent.h:1000](../juce/src/PianoRollComponent.h#L1000) |
| `void mouseUp(const juce::MouseEvent& event) override` | 业务／适配 | [PianoRollComponent.h:1001](../juce/src/PianoRollComponent.h#L1001) |
| `bool keyPressed(const juce::KeyPress& key) override` | 业务／适配 | [PianoRollComponent.h:1002](../juce/src/PianoRollComponent.h#L1002) |
| `void focusLost(FocusChangeType) override` | 业务／适配 | [PianoRollComponent.h:1003](../juce/src/PianoRollComponent.h#L1003) |
| `std::function<void(double)> onSeek` | 业务／适配 | [PianoRollComponent.h:1004](../juce/src/PianoRollComponent.h#L1004) |
| `std::function<void(double)> onEditingMixBackgroundDoubleClick` | 业务／适配 | [PianoRollComponent.h:1005](../juce/src/PianoRollComponent.h#L1005) |
| `std::function<void(const juce::String&,const juce::String&)> onReferenceRoleSwap` | 业务／适配 | [PianoRollComponent.h:1006](../juce/src/PianoRollComponent.h#L1006) |
| `std::size_t diagnosticAudioReferenceBlobCount() const` | 诊断 | [PianoRollComponent.h:1007](../juce/src/PianoRollComponent.h#L1007) |
| `juce::Rectangle<float> diagnosticAudioReferenceBlobBounds(std::size_t i) const` | 诊断 | [PianoRollComponent.h:1008](../juce/src/PianoRollComponent.h#L1008) |
| `juce::String diagnosticAudioReferenceBlobTrack(std::size_t i) const` | 诊断 | [PianoRollComponent.h:1009](../juce/src/PianoRollComponent.h#L1009) |
| `std::function<void(double)> onEditPosition` | 业务／适配 | [PianoRollComponent.h:1013](../juce/src/PianoRollComponent.h#L1013) |
| `std::function<juce::String()> onLoadVibratoPresets` | 业务／适配 | [PianoRollComponent.h:1016](../juce/src/PianoRollComponent.h#L1016) |
| `std::function<void(const juce::String&)> onSaveVibratoPresets` | 业务／适配 | [PianoRollComponent.h:1017](../juce/src/PianoRollComponent.h#L1017) |
| `static juce::StringArray vibratoBuiltInPresets()` | 业务／适配 | [PianoRollComponent.h:1022](../juce/src/PianoRollComponent.h#L1022) |
| `static juce::StringArray vibratoPresetValues(const juce::String& line)` | 业务／适配 | [PianoRollComponent.h:1023](../juce/src/PianoRollComponent.h#L1023) |
| `static juce::String vibratoPresetsWith( const juce::String& saved, const juce::String& name, const juce::StringArray& values)` | 业务／适配 | [PianoRollComponent.h:1027](../juce/src/PianoRollComponent.h#L1027) |
| `std::function<void(const juce::String&)> onNoteSelected` | 业务／适配 | [PianoRollComponent.h:1030](../juce/src/PianoRollComponent.h#L1030) |
| `ReferenceNoteInfo referenceNote(const juce::String& noteId) const` | 业务／适配 | [PianoRollComponent.h:1041](../juce/src/PianoRollComponent.h#L1041) |
| `juce::String scoreReferencePopupTarget(juce::Point<float> position) const` | 业务／适配 | [PianoRollComponent.h:1042](../juce/src/PianoRollComponent.h#L1042) |
| `std::vector<DiagnosticHit> diagnosticNoteHits() const` | 诊断 | [PianoRollComponent.h:1048](../juce/src/PianoRollComponent.h#L1048) |
| `std::function<void(const juce::String&)> onEditRejected` | 业务／适配 | [PianoRollComponent.h:1054](../juce/src/PianoRollComponent.h#L1054) |
| `std::function<void(const juce::String&)> onNoteAliasCommitted` | 业务／适配 | [PianoRollComponent.h:1055](../juce/src/PianoRollComponent.h#L1055) |
| `std::function<void(const juce::String&, const juce::String&)> onRequestMaterialSourceInput` | 业务／适配 | [PianoRollComponent.h:1056](../juce/src/PianoRollComponent.h#L1056) |
| `std::function<void(const juce::String&,int)> onCycleMaterialSource` | 业务／适配 | [PianoRollComponent.h:1057](../juce/src/PianoRollComponent.h#L1057) |
| `bool handleMaterialSampleWheel(const juce::MouseEvent&,const juce::MouseWheelDetails&)` | 业务／适配 | [PianoRollComponent.h:1058](../juce/src/PianoRollComponent.h#L1058) |
| `void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails&) override` | 业务／适配 | [PianoRollComponent.h:1059](../juce/src/PianoRollComponent.h#L1059) |
| `std::vector<std::pair<juce::String,juce::String>> materialSourceFocusChoices(const juce::String&) const` | 业务／适配 | [PianoRollComponent.h:1060](../juce/src/PianoRollComponent.h#L1060) |
| `void focusMaterialSource(const juce::String&)` | 业务／适配 | [PianoRollComponent.h:1061](../juce/src/PianoRollComponent.h#L1061) |
| `std::function<void(const std::vector<juce::String>&,const juce::String& clickedNote)> onRequestMaterialSourceSequence` | 业务／适配 | [PianoRollComponent.h:1063](../juce/src/PianoRollComponent.h#L1063) |
| `std::function<void()> onCopyAudioNotes,onCutAudioNotes` | 业务／适配 | [PianoRollComponent.h:1068](../juce/src/PianoRollComponent.h#L1068) |
| `std::function<void(double)> onPasteAudioNotes` | 业务／适配 | [PianoRollComponent.h:1069](../juce/src/PianoRollComponent.h#L1069) |
| `std::function<bool()> canPasteAudioNotes` | 业务／适配 | [PianoRollComponent.h:1070](../juce/src/PianoRollComponent.h#L1070) |
| `std::function<void(const std::vector<juce::String>&)> onRequestAutomaticMaterialSelection` | 业务／适配 | [PianoRollComponent.h:1075](../juce/src/PianoRollComponent.h#L1075) |
| `std::function<void(const std::vector<juce::String>& noteIds)> onCaptureTuningFragment` | 业务／适配 | [PianoRollComponent.h:1083](../juce/src/PianoRollComponent.h#L1083) |
| `std::function<void(const juce::String& fragmentId, const juce::String& contextNoteId, double atSeconds)> onApplyTuningFragment` | 业务／适配 | [PianoRollComponent.h:1085](../juce/src/PianoRollComponent.h#L1085) |
| `std::function<void(const juce::String& fragmentId)> onRemoveTuningFragment` | 业务／适配 | [PianoRollComponent.h:1086](../juce/src/PianoRollComponent.h#L1086) |
| `bool diagnosticBeginAliasEdit(const juce::String& noteId)` | 诊断 | [PianoRollComponent.h:1089](../juce/src/PianoRollComponent.h#L1089) |
| `bool suspendInlineAliasInput(const juce::String& noteId)` | 业务／适配 | [PianoRollComponent.h:1090](../juce/src/PianoRollComponent.h#L1090) |
| `void resumeInlineAliasInput(const juce::String& noteId, bool discard = false)` | 业务／适配 | [PianoRollComponent.h:1091](../juce/src/PianoRollComponent.h#L1091) |
| `std::function<void(const juce::String&)> onOpenRegionEditor` | 业务／适配 | [PianoRollComponent.h:1093](../juce/src/PianoRollComponent.h#L1093) |
| `std::function<void()> onOpenNativeEnvelope` | 业务／适配 | [PianoRollComponent.h:1094](../juce/src/PianoRollComponent.h#L1094) |
| `std::size_t diagnosticVirtualGroupViewCount() const` | 诊断 | [PianoRollComponent.h:1100](../juce/src/PianoRollComponent.h#L1100) |
| `std::size_t diagnosticVirtualMarkerCount() const` | 诊断 | [PianoRollComponent.h:1101](../juce/src/PianoRollComponent.h#L1101) |
| `std::optional<juce::Point<float>> diagnosticVirtualHandoverGrip(const juce::String& group,const juce::String& left,const juce::String& right,bool start) const` | 诊断 | [PianoRollComponent.h:1102](../juce/src/PianoRollComponent.h#L1102) |
| `std::optional<std::pair<double,double>> diagnosticVirtualHandoverWindow(const juce::String& group,const juce::String& left,const juce::String& right) const` | 诊断 | [PianoRollComponent.h:1104](../juce/src/PianoRollComponent.h#L1104) |
| `juce::Rectangle<float> diagnosticVirtualMarkerBounds(std::size_t index) const` | 诊断 | [PianoRollComponent.h:1106](../juce/src/PianoRollComponent.h#L1106) |
| `juce::String diagnosticExpandedVirtualGroup() const` | 诊断 | [PianoRollComponent.h:1107](../juce/src/PianoRollComponent.h#L1107) |
| `std::size_t diagnosticLogicalTransitionMemberCount() const` | 诊断 | [PianoRollComponent.h:1108](../juce/src/PianoRollComponent.h#L1108) |
| `std::function<void(const juce::String& noteId)> onRevealMaterial` | 业务／适配 | [PianoRollComponent.h:1113](../juce/src/PianoRollComponent.h#L1113) |
| `void setMaterialUseHighlight(std::vector<juce::String> noteIds)` | 业务／适配 | [PianoRollComponent.h:1114](../juce/src/PianoRollComponent.h#L1114) |
| `const std::unordered_set<std::string>& diagnosticMaterialUseHighlight() const` | 诊断 | [PianoRollComponent.h:1115](../juce/src/PianoRollComponent.h#L1115) |
| `std::function<void(const juce::String&)> onDiffSingerPronunciation, onDiffSingerPitch, onDiffSingerParameters` | 业务／适配 | [PianoRollComponent.h:1116](../juce/src/PianoRollComponent.h#L1116) |
| `std::function<void(const juce::String&)> onOpenNoteOtoEditor` | 业务／适配 | [PianoRollComponent.h:1118](../juce/src/PianoRollComponent.h#L1118) |
| `std::function<void(int, const SampleRegionSetting&, bool)> onSampleRegionEdited` | 业务／适配 | [PianoRollComponent.h:1119](../juce/src/PianoRollComponent.h#L1119) |
| `bool diagnosticTimingPending() const` | 诊断 | [PianoRollComponent.h:1825](../juce/src/PianoRollComponent.h#L1825) |
| `std::size_t diagnosticOverlapMarkerCount() const` | 诊断 | [PianoRollComponent.h:1863](../juce/src/PianoRollComponent.h#L1863) |
| `std::optional<juce::Point<float>> diagnosticOverlapMarker(std::size_t index) const` | 诊断 | [PianoRollComponent.h:1864](../juce/src/PianoRollComponent.h#L1864) |
| `bool applyNativeOverlapOrganize(std::size_t markerIndex, int action, juce::String& error)` | 业务／适配 | [PianoRollComponent.h:1868](../juce/src/PianoRollComponent.h#L1868) |

## MCP 命令目录

Headless 命令来自 `McpServer::diagnosticTools`；Live 复用它并叠加窗口命令，并非两套完整独立业务实现。Live 写操作另有 expected_revision、会话和草稿提交约束。字段类型／必填项以链接处 schema 为准；不是所有 GUI 功能都有 MCP 命令。

| 命令 | 注册位置 | 源码描述 |
| --- | --- | --- |
| `project_new` | [backend/McpServer.cpp:473](../juce/src/backend/McpServer.cpp#L473) | Create an empty HachiShifter project / 新建工程 |
| `project_open` | [backend/McpServer.cpp:474](../juce/src/backend/McpServer.cpp#L474) | Open HJPX, legacy HSPX, MPD, MIDI, or audio from path / 打开工程或素材 |
| `project_save` | [backend/McpServer.cpp:485](../juce/src/backend/McpServer.cpp#L485) | Save current project as HJPX / 保存工程 |
| `project_snapshot` | [backend/McpServer.cpp:489](../juce/src/backend/McpServer.cpp#L489) | Read every current track, clip, note, pitch and marker / 读取全部工程内容 |
| `import_audio` | [backend/McpServer.cpp:490](../juce/src/backend/McpServer.cpp#L490) | Import audio at start_seconds. Accompaniment tracks keep raw audio without vocal analysis / 伴奏轨直接导入，不分析人声 |
| `analyse_audio` | [backend/McpServer.cpp:499](../juce/src/backend/McpServer.cpp#L499) | Run configured GAME+FCPE analysis with native fallback and return actual backend / 执行 GAME+FCPE 分析并报告实际后端 |
| `analysis_status` | [backend/McpServer.cpp:505](../juce/src/backend/McpServer.cpp#L505) | Inspect GAME large/small, FCPE and inference availability / 查看 GAME、FCPE 与推理状态 |
| `import_midi` | [backend/McpServer.cpp:507](../juce/src/backend/McpServer.cpp#L507) | Import MIDI notes and tempo / 导入 MIDI |
| `export_midi` | [backend/McpServer.cpp:511](../juce/src/backend/McpServer.cpp#L511) | Write all tracks or one track as MIDI, retaining conductor tempo/meter and lyrics / 导出 MIDI |
| `export_ust` | [backend/McpServer.cpp:519](../juce/src/backend/McpServer.cpp#L519) | Export one monophonic track as UST, retaining imported opaque data / 导出单轨 UST |
| `import_ust` | [backend/McpServer.cpp:524](../juce/src/backend/McpServer.cpp#L524) | Import a UTAU project as a plain UTAU track / 导入 UST |
| `import_melodyne` | [backend/McpServer.cpp:529](../juce/src/backend/McpServer.cpp#L529) | Import Melodyne MPD edits; recursive_media, preserve_edits and source_pitch control import / 导入 Melodyne 工程并控制素材搜索、工程编辑与原始 F0 |
| `restore_merged_consonant` | [backend/McpServer.cpp:547](../juce/src/backend/McpServer.cpp#L547) | Restore archived original consonant/vowel fragments through the common Model authority |
| `set_tempo` | [backend/McpServer.cpp:551](../juce/src/backend/McpServer.cpp#L551) | Set BPM and time signature / 设置速度与拍号 |
| `add_track` | [backend/McpServer.cpp:559](../juce/src/backend/McpServer.cpp#L559) | Create a melodic, audio or accompaniment track / 新建旋律、普通或伴奏轨道 |
| `set_track` | [backend/McpServer.cpp:567](../juce/src/backend/McpServer.cpp#L567) | Set compose, mute, solo, gain, pan and render algorithms / 设置轨道及算法 |
| `set_clip` | [backend/McpServer.cpp:611](../juce/src/backend/McpServer.cpp#L611) | Set clip gain, fades and mute state / 设置采样增益、淡入淡出和静音 |
| `move_clip` | [backend/McpServer.cpp:622](../juce/src/backend/McpServer.cpp#L622) | Move a clip on the timeline / 移动采样 |
| `resize_clip` | [backend/McpServer.cpp:628](../juce/src/backend/McpServer.cpp#L628) | Stretch a whole clip while preserving its source media / 整体拉伸采样并保留原始素材 |
| `duplicate_clip` | [backend/McpServer.cpp:636](../juce/src/backend/McpServer.cpp#L636) | Deep-copy a clip and its notes to a timeline position / 深度复制采样及其音符到指定位置 |
| `transpose_note` | [backend/McpServer.cpp:644](../juce/src/backend/McpServer.cpp#L644) | Move a note and its whole contour / 整体移动音高线 |
| `edit_notes_pitch` | [backend/McpServer.cpp:650](../juce/src/backend/McpServer.cpp#L650) | Batch transpose, set, average or quantize note pitches / 批量移调、设置、平均或量化音符 |
| `duplicate_notes` | [backend/McpServer.cpp:666](../juce/src/backend/McpServer.cpp#L666) | Deep-copy selected notes into a target clip / 深度复制所选音符到目标采样 |
| `resize_note` | [backend/McpServer.cpp:676](../juce/src/backend/McpServer.cpp#L676) | Change note time bounds / 修改音符时间 |
| `set_note` | [backend/McpServer.cpp:684](../juce/src/backend/McpServer.cpp#L684) | Set pitch, Robust Pitch Curve, tension, breath, formant, gain, Attack and consonant parameters / 设置稳健音高线及全部音符参数 |
| `set_pitch_curve` | [backend/McpServer.cpp:759](../juce/src/backend/McpServer.cpp#L759) | Draw an absolute target-pitch curve without replacing source F0 / 绘制目标音高线并保留原始 F0 |
| `add_note` | [backend/McpServer.cpp:766](../juce/src/backend/McpServer.cpp#L766) | Create a note in a clip / 在采样中创建音符 |
| `remove_note` | [backend/McpServer.cpp:776](../juce/src/backend/McpServer.cpp#L776) | Delete a note / 删除音符 |
| `toggle_note_connection` | [backend/McpServer.cpp:780](../juce/src/backend/McpServer.cpp#L780) | Connect or separate adjacent notes / 连接或分离相邻音符 |
| `set_notes_portamento` | [backend/McpServer.cpp:785](../juce/src/backend/McpServer.cpp#L785) | Set real pitch-only glide bridges; never join source audio or change envelopes / 设置真实滑音连接，不拼接素材 |
| `remove_clip` | [backend/McpServer.cpp:791](../juce/src/backend/McpServer.cpp#L791) | Delete a clip / 删除采样 |
| `remove_track` | [backend/McpServer.cpp:795](../juce/src/backend/McpServer.cpp#L795) | Delete a track / 删除轨道 |
| `undo` | [backend/McpServer.cpp:799](../juce/src/backend/McpServer.cpp#L799) | Undo the last project edit / 撤销工程编辑 |
| `redo` | [backend/McpServer.cpp:800](../juce/src/backend/McpServer.cpp#L800) | Redo the last project edit / 重做工程编辑 |
| `utau_render_selection` | [backend/McpServer.cpp:801](../juce/src/backend/McpServer.cpp#L801) | Choose exact UTAU/DS render scope; [] clears it, omitted IDs use GUI selection (headless: empty) / 仅渲染所选音符 |
| `set_utau_resampler` | [backend/McpServer.cpp:810](../juce/src/backend/McpServer.cpp#L810) | Point UTAU rendering at a resampler executable / 指定 UTAU 重采样器 |
| `render_prepare` | [backend/McpServer.cpp:815](../juce/src/backend/McpServer.cpp#L815) | Pre-render the current project with its selected algorithms / 按当前所选算法预渲染工程 |
| `render_status` | [backend/McpServer.cpp:821](../juce/src/backend/McpServer.cpp#L821) | Read pre-render progress and active backends / 读取预渲染进度与实际后端 |
| `export_wav` | [backend/McpServer.cpp:822](../juce/src/backend/McpServer.cpp#L822) | Render every note and export to WAV; track_id exports one track alone, from_seconds/to_seconds one stretch / 渲染全曲并导出 WAV，track_id 可单独导出一个轨道 |
| `transport_play` | [backend/McpServer.cpp:837](../juce/src/backend/McpServer.cpp#L837) | Render if needed and start playback; play_until_seconds stops where a selection ends / 必要时预渲染并开始播放 |
| `transport_stop` | [backend/McpServer.cpp:845](../juce/src/backend/McpServer.cpp#L845) | Stop transport playback / 停止播放 |
| `transport_seek` | [backend/McpServer.cpp:846](../juce/src/backend/McpServer.cpp#L846) | Seek transport to position_seconds / 跳转播放位置 |
| `transport_status` | [backend/McpServer.cpp:850](../juce/src/backend/McpServer.cpp#L850) | Read playback position and render state / 读取播放位置与渲染状态 |
| `sample_settings_read` | [backend/McpServer.cpp:851](../juce/src/backend/McpServer.cpp#L851) | Read or derive audio otto.ini regions / 读取或生成音频 otto.ini 分段 |
| `sample_settings_save` | [backend/McpServer.cpp:856](../juce/src/backend/McpServer.cpp#L856) | Save audio regions to otto.ini / 保存音频分段到 otto.ini |
| `oto_import` | [backend/McpServer.cpp:863](../juce/src/backend/McpServer.cpp#L863) | Import one audio file's regions from UTAU oto.ini / 从 UTAU oto.ini 导入单个音频分段 |
| `oto_export` | [backend/McpServer.cpp:872](../juce/src/backend/McpServer.cpp#L872) | Export one audio file's regions to UTAU oto.ini / 将单个音频分段导出为 UTAU oto.ini |
| `jie_oto_create` | [backend/McpServer.cpp:878](../juce/src/backend/McpServer.cpp#L878) | Seed a voicebank's four-region oto4.ini from its oto.ini / 按 oto.ini 生成界•OTO |
| `voicebank_import` | [backend/McpServer.cpp:882](../juce/src/backend/McpServer.cpp#L882) | Inspect a UTAU or native material folder without writing annotations / 只读检查 UTAU 或原生素材目录，不写入标注 |
| `read_file` | [backend/McpServer.cpp:886](../juce/src/backend/McpServer.cpp#L886) | Read a byte range as base64 / 读取任意文件内容 |
| `list_directory` | [backend/McpServer.cpp:894](../juce/src/backend/McpServer.cpp#L894) | List a directory with type and size / 列出目录内容 |
| `editor_selection` | [MainComponentMcp.cpp:70](../juce/src/MainComponentMcp.cpp#L70) | Read ONLY notes currently selected in the editor / 读取当前选区。Use FIRST for 'these notes', 'this phrase', or 'what did I select'. Returns lyrics, note names, timing and tracks; empty selection returns no notes, NEVER the whole project. |
| `editor_status` | [MainComponentMcp.cpp:73](../juce/src/MainComponentMcp.cpp#L73) | Read the connected window, current file, revision, selection, playback and DS state |
| `material_listen` | [MainComponentMcp.cpp:74](../juce/src/MainComponentMcp.cpp#L74) | Export a bounded original WAV from the manager selection or one selected note's physical recording. No upload. Listen to the returned WAV before suggesting labels. Times are absolute source seconds. |
| `material_annotation_preview` | [MainComponentMcp.cpp:82](../juce/src/MainComponentMcp.cpp#L82) | Validate proposed regions against the latest listening interval. No file or project changes. Show the user the draft before publication. |
| `material_annotation_commit` | [MainComponentMcp.cpp:84](../juce/src/MainComponentMcp.cpp#L84) | After explicit approval, store a new annotation variant with a verified managed audio copy. Does not overwrite the source or edit project notes. |
| `material_collection_list` | [MainComponentMcp.cpp:86](../juce/src/MainComponentMcp.cpp#L86) | Search personal material collections and legacy tuning favourites. Background job; no payload or raw audio returned. |
| `material_collection_save` | [MainComponentMcp.cpp:90](../juce/src/MainComponentMcp.cpp#L90) | Create an editable favourite. Managed copies original recordings, reference keeps paths. Does not add the item to automatic selection. |
| `material_collection_audition` | [MainComponentMcp.cpp:94](../juce/src/MainComponentMcp.cpp#L94) | Render a favourite with its stored settings to a temporary WAV. No live project changes. Poll editor_job_status. |
| `material_collection_place` | [MainComponentMcp.cpp:96](../juce/src/MainComponentMcp.cpp#L96) | Place an editable favourite on a native track, preserving internal relative time. One Undo. Missing or changed media is rejected. |
| `native_workflow_status` | [MainComponentMcp.cpp:99](../juce/src/MainComponentMcp.cpp#L99) | Inspect track roles, pairing, material binding and analysis readiness counts. Includes empty tuning lanes; no lyrics or curves. |
| `native_materialize_reference` | [MainComponentMcp.cpp:100](../juce/src/MainComponentMcp.cpp#L100) | Create or reuse tuning targets for explicitly listed score reference notes on a paired native tuning track. One undo; reference never edited. Does not choose a recording. |
| `native_tuning_preview` | [MainComponentMcp.cpp:114](../juce/src/MainComponentMcp.cpp#L114) | Validate edits to selected native notes without mutation. Returns parameter deltas (not audio) and a one-use preview_id. Request approval before committing. |
| `native_expression_preview` | [MainComponentMcp.cpp:121](../juce/src/MainComponentMcp.cpp#L121) | Natural language assistant: interpret the request first, then give relative changes and optional end changes interpolated by chronological note onset. No automatic keyword guessing. Preserves lyrics, recordings, timing and manual pitch. Report skipped notes and audition before asking for approval. |
| `native_engine_preview` | [MainComponentMcp.cpp:126](../juce/src/MainComponentMcp.cpp#L126) | Preview one whole native track engine change without editing. Selection limits only audition. Focus the track; obtain approval before commit. |
| `native_tuning_commit` | [MainComponentMcp.cpp:128](../juce/src/MainComponentMcp.cpp#L128) | Commit the last native parameter, curve or whole-track engine preview as one Undo. Refuses changed document, revision or selection. |
| `native_tuning_audition` | [MainComponentMcp.cpp:131](../juce/src/MainComponentMcp.cpp#L131) | Render before and proposed WAVs without modifying the project. One native track, up to 30 seconds. Engine previews use selected notes or the whole short track. Poll editor_job_status. |
| `native_tuning_inspect` | [MainComponentMcp.cpp:134](../juce/src/MainComponentMcp.cpp#L134) | Selected native notes only. Sample editable note-local pitch before shared glides and render budgeting, expose source evidence and review flags. Not measured output F0. |
| `native_curve_preview` | [MainComponentMcp.cpp:149](../juce/src/MainComponentMcp.cpp#L149) | Preview local pitch strokes and amplitude edits through the editor gesture planner. Use native_tuning_commit with the returned token for one Undo. |
| `native_glide_preview` | [MainComponentMcp.cpp:151](../juce/src/MainComponentMcp.cpp#L151) | Plan pitch transitions for one existing enabled virtual group. Select every member including VC first. Does not rewrite timing or source bindings. Audition then commit the token. |
| `editor_query` | [MainComponentMcp.cpp:154](../juce/src/MainComponentMcp.cpp#L154) | Read selected notes by default; scope=project with note_ids reads exact IDs across tracks. Ranges use absolute project seconds; curves are opt-in |
| `editor_select` | [MainComponentMcp.cpp:160](../juce/src/MainComponentMcp.cpp#L160) | Change real GUI selection and focus; [] clears it |
| `native_material_picker` | [MainComponentMcp.cpp:161](../juce/src/MainComponentMcp.cpp#L161) | Search without a popup for one selected native tuning note. Poll native_material_candidates. An alternate pronunciation does not edit the lyric or apply a recording. |
| `native_material_candidates` | [MainComponentMcp.cpp:165](../juce/src/MainComponentMcp.cpp#L165) | Read ranked candidates or final picker status. Poll until ready/committed/closed/failed. Only committed denotes an actual change. |
| `native_material_action` | [MainComponentMcp.cpp:170](../juce/src/MainComponentMcp.cpp#L170) | Use a specific picker candidate. Confirm the recording before choose; applying is asynchronous. Query native_material_candidates then re-read the binding. |
| `editor_review_material` | [MainComponentMcp.cpp:173](../juce/src/MainComponentMcp.cpp#L173) | Open the existing replacement picker for exactly one bound native note. Read editor_query first. Opening is not a commit: only a user choice changes the project. Never modifies the bank or global ranking. |
| `editor_batch` | [MainComponentMcp.cpp:182](../juce/src/MainComponentMcp.cpp#L182) | Apply up to 128 project edit commands atomically with one Undo; imports, file and transport commands are excluded |
| `editor_job_status` | [MainComponentMcp.cpp:183](../juce/src/MainComponentMcp.cpp#L183) | Read a background job's state/result; completed does not imply success, check result.isError |
| `editor_cancel_job` | [MainComponentMcp.cpp:184](../juce/src/MainComponentMcp.cpp#L184) | Cancel a pending job; staged edits are discarded, external file writes may already have completed |
| `ds_generate_pitch` | [MainComponentMcp.cpp:185](../juce/src/MainComponentMcp.cpp#L185) | Regenerate DS pitch using GUI logic; selection required unless whole_track=true |
| `ds_generate_parameters` | [MainComponentMcp.cpp:186](../juce/src/MainComponentMcp.cpp#L186) | Regenerate DS prediction parameters using GUI logic; preserve offsets and unselected notes |
| `ds_query_phonemes` | [MainComponentMcp.cpp:187](../juce/src/MainComponentMcp.cpp#L187) | Predict phoneme timing in full phrase context, returning only selected notes by default; includes stable note IDs and timing context |
| `ds_capabilities` | [MainComponentMcp.cpp:188](../juce/src/MainComponentMcp.cpp#L188) | Inspect the focused DS voicebank and its parameter support asynchronously |
| `ds_set_pitch_offset` | [MainComponentMcp.cpp:189](../juce/src/MainComponentMcp.cpp#L189) | Set an independent additive semitone curve; preserves the original prediction reference |
| `ds_set_parameter` | [MainComponentMcp.cpp:191](../juce/src/MainComponentMcp.cpp#L191) | Set a DS actual parameter or offset curve; supports only parameters exposed by this voicebank |
| `ds_set_pronunciation` | [MainComponentMcp.cpp:194](../juce/src/MainComponentMcp.cpp#L194) | Set per-note pronunciation override; empty text restores automatic conversion |
| `ds_set_timing` | [MainComponentMcp.cpp:196](../juce/src/MainComponentMcp.cpp#L196) | Set phoneme onset overrides from an inspected timing context; null restores prediction |
| `hamood_analyse_audio` | [MainComponentMcp.cpp:198](../juce/src/MainComponentMcp.cpp#L198) | Analyse one accompaniment clip with Beat This! small0 + BTC; background job, cached by source audio/model hash. Read-only project operation. No pitch or tempo edits. |
| `hamood_alignment_preview` | [MainComponentMcp.cpp:200](../juce/src/MainComponentMcp.cpp#L200) | Preview a small beat-phase offset against the existing project tempo grid. Does NOT resolve whole-bar ambiguity or change audio/tempo. Inspect start/middle/end windows before applying move_clip. |
| `hamood_audio_context` | [MainComponentMcp.cpp:204](../juce/src/MainComponentMcp.cpp#L204) | Read cached timestamped chords, low-register chroma candidates, beats and downbeats on the CURRENT project timeline. Scores are not calibrated probabilities. Defaults to selected-note time range; explicit range or whole_clip required otherwise. |
| `hamood_get_context` | [MainComponentMcp.cpp:209](../juce/src/MainComponentMcp.cpp#L209) | Read project-persisted HAMOOD settings, manual key ranges, chord timeline, section labels and confirmation states. Timeline positions use quarter notes. |
| `hamood_set_context` | [MainComponentMcp.cpp:210](../juce/src/MainComponentMcp.cpp#L210) | Replace HAMOOD project metadata with one undo step; read hamood_get_context first and preserve unrelated entries. schema=1; settings object; chords, sections, key_predictions arrays. Chords require start_quarter/end_quarter, label, pitch_classes 0..11, score 0..1 and confirmed. Confirmed chords survive audio reanalysis. |
| `hamood_preview` | [MainComponentMcp.cpp:212](../juce/src/MainComponentMcp.cpp#L212) | 只读预览和声方案 |
| `hamood_generate` | [MainComponentMcp.cpp:212](../juce/src/MainComponentMcp.cpp#L212) | 生成独立和声轨道，一次撤销 |

## 内联命令入口

参数数目不计命令本身，为主程序及委托分支的静态数量条件，不保证输入有效。不含附加开关；不是运行通过清单，调用前仍须核对源码及副作用。

| 命令 | 参数条件 | 分支位置 |
| --- | --- | --- |
| `--apply-native-slow-drift-policy` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:417](../juce/src/NativeAutoMaterialDiagnostics.cpp#L417) |
| `--assemble-native-verified-lane` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:179](../juce/src/NativeAutoMaterialDiagnostics.cpp#L179) |
| `--audit-hamood-keys` | 至少 2 | [Main.cpp:1487](../juce/src/Main.cpp#L1487) |
| `--audit-native-articulation` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:354](../juce/src/NativeAutoMaterialDiagnostics.cpp#L354) |
| `--audit-native-auto-pitch` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:555](../juce/src/NativeAutoMaterialDiagnostics.cpp#L555) |
| `--audit-native-output-pitch` | 至少 2 | [NativeSeamDiagnostics.cpp:99](../juce/src/NativeSeamDiagnostics.cpp#L99) |
| `--audit-native-prepared-pitch` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:950](../juce/src/NativeAutoMaterialDiagnostics.cpp#L950) |
| `--audit-native-prepared-pitch-all` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:977](../juce/src/NativeAutoMaterialDiagnostics.cpp#L977) |
| `--audit-native-sustain` | 至少 2 | [NativeSeamDiagnostics.cpp:24](../juce/src/NativeSeamDiagnostics.cpp#L24) |
| `--audit-native-tail-glides` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:1037](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1037) |
| `--audit-native-vc-registration` | 至少 2 | [NativeSeamDiagnostics.cpp:73](../juce/src/NativeSeamDiagnostics.cpp#L73) |
| `--audit-native-vc-routes` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:154](../juce/src/NativeAutoMaterialDiagnostics.cpp#L154) |
| `--audit-project-material-registration` | 至少 2 | [Main.cpp:1239](../juce/src/Main.cpp#L1239) |
| `--audit-project-pitch` | 至少 2 | [Main.cpp:1077](../juce/src/Main.cpp#L1077) |
| `--build-native-auto-material-variants` | 至少 4 | [NativeAutoMaterialDiagnostics.cpp:585](../juce/src/NativeAutoMaterialDiagnostics.cpp#L585) |
| `--build-native-compatible-variants` | 至少 6 | [NativeAutoMaterialDiagnostics.cpp:585](../juce/src/NativeAutoMaterialDiagnostics.cpp#L585) |
| `--check-mld-consonant-clocks` | 恰好 1 | [Main.cpp:2198](../juce/src/Main.cpp#L2198) |
| `--copy-native-half-body-residual` | 恰好 3 | [NativeAutoMaterialDiagnostics.cpp:393](../juce/src/NativeAutoMaterialDiagnostics.cpp#L393) |
| `--copy-native-project-mld5` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:702](../juce/src/NativeAutoMaterialDiagnostics.cpp#L702) |
| `--diagnose-pitch-window` | 至少 6 | [NativeAutoMaterialDiagnostics.cpp:1092](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1092) |
| `--diagnose-project-summary` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:844](../juce/src/NativeAutoMaterialDiagnostics.cpp#L844) |
| `--ds-native` | 恰好 3 | [Main.cpp:530](../juce/src/Main.cpp#L530) |
| `--export-otto-folder` | 至少 1 | [Main.cpp:366](../juce/src/Main.cpp#L366) |
| `--export-translations` | 至少 0 | [Main.cpp:1033](../juce/src/Main.cpp#L1033) |
| `--finalize-native-auto-material-variant` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:541](../juce/src/NativeAutoMaterialDiagnostics.cpp#L541) |
| `--import-dataset-annotations` | 至少 3 | [Main.cpp:645](../juce/src/Main.cpp#L645) |
| `--import-mpd` | 至少 2 | [Main.cpp:21904](../juce/src/Main.cpp#L21904) |
| `--inspect-analysis` | 至少 0 | [Main.cpp:21385](../juce/src/Main.cpp#L21385) |
| `--inspect-audio` | 至少 1 | [Main.cpp:21869](../juce/src/Main.cpp#L21869) |
| `--inspect-fcpe` | 至少 2 | [Main.cpp:21407](../juce/src/Main.cpp#L21407) |
| `--inspect-melodyne-tracks` | 至少 1 | [Main.cpp:9739](../juce/src/Main.cpp#L9739) |
| `--inspect-midi` | 至少 1 | [Main.cpp:21846](../juce/src/Main.cpp#L21846) |
| `--inspect-mpd` | 至少 1 | [Main.cpp:22000](../juce/src/Main.cpp#L22000) |
| `--inspect-mpd-joins` | 至少 2 | [Main.cpp:21993](../juce/src/Main.cpp#L21993) |
| `--inspect-mpd-split-transitions` | 至少 2 | [Main.cpp:21939](../juce/src/Main.cpp#L21939) |
| `--inspect-piano-project` | 至少 2 | [Main.cpp:21106](../juce/src/Main.cpp#L21106) |
| `--inspect-project` | 至少 1 | [Main.cpp:21308](../juce/src/Main.cpp#L21308) |
| `--inspect-settings` | 至少 0 | [Main.cpp:21345](../juce/src/Main.cpp#L21345) |
| `--list-material-roots` | 至少 0 | [Main.cpp:390](../juce/src/Main.cpp#L390) |
| `--mcp` | 至少 0 | [Main.cpp:2375](../juce/src/Main.cpp#L2375) |
| `--mcp-list-sessions` | 至少 0 | [Main.cpp:2355](../juce/src/Main.cpp#L2355) |
| `--mcp-live` | 至少 0 | [Main.cpp:2355](../juce/src/Main.cpp#L2355) |
| `--mcp-live-background` | 至少 0 | [Main.cpp:2355](../juce/src/Main.cpp#L2355) |
| `--migrate-otto-folder` | 至少 1 | [Main.cpp:365](../juce/src/Main.cpp#L365) |
| `--mld3-frontend-analyze` | 至少 2 | [backend/Mld3SourceFrontend.cpp:1216](../juce/src/backend/Mld3SourceFrontend.cpp#L1216) |
| `--mld3-frontend-calibrate` | 至少 1 | [backend/Mld3SourceFrontend.cpp:1299](../juce/src/backend/Mld3SourceFrontend.cpp#L1299) |
| `--mld3-frontend-rows` | 至少 2 | [backend/Mld3SourceFrontend.cpp:1265](../juce/src/backend/Mld3SourceFrontend.cpp#L1265) |
| `--native-vocal-envelope` | 至少 2 | [Main.cpp:2093](../juce/src/Main.cpp#L2093) |
| `--prepare-native-auto-material-library` | 至少 4 | [NativeAutoMaterialDiagnostics.cpp:585](../juce/src/NativeAutoMaterialDiagnostics.cpp#L585) |
| `--preview-japanese-batch` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:101](../juce/src/NativeAutoMaterialDiagnostics.cpp#L101) |
| `--preview-note-dance` | 至少 1 | [Main.cpp:2332](../juce/src/Main.cpp#L2332) |
| `--probe-melodyne-vst3-instance` | 至少 0 | [Main.cpp:9775](../juce/src/Main.cpp#L9775) |
| `--probe-mld5-formants` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:385](../juce/src/NativeAutoMaterialDiagnostics.cpp#L385) |
| `--probe-native-vc-alternatives` | 至少 5 | [NativeAutoMaterialDiagnostics.cpp:252](../juce/src/NativeAutoMaterialDiagnostics.cpp#L252) |
| `--probe-roundtrip` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:387](../juce/src/NativeAutoMaterialDiagnostics.cpp#L387) |
| `--profile-interaction` | 至少 2 | [Main.cpp:396](../juce/src/Main.cpp#L396) |
| `--profile-main-native-pitch-editing` | 至少 2 | [Main.cpp:455](../juce/src/Main.cpp#L455) |
| `--profile-material-operations` | 至少 2 | [Main.cpp:467](../juce/src/Main.cpp#L467) |
| `--profile-material-performance` | 至少 2 | [Main.cpp:402](../juce/src/Main.cpp#L402) |
| `--profile-native-note-drag` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:513](../juce/src/NativeAutoMaterialDiagnostics.cpp#L513) |
| `--profile-native-open` | 至少 2 | [NativeSeamDiagnostics.cpp:62](../juce/src/NativeSeamDiagnostics.cpp#L62) |
| `--profile-native-pitch-editing` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:524](../juce/src/NativeAutoMaterialDiagnostics.cpp#L524) |
| `--profile-native-score-import` | 恰好 1 | [NativeAutoMaterialDiagnostics.cpp:484](../juce/src/NativeAutoMaterialDiagnostics.cpp#L484) |
| `--profile-teio-request-fingerprint` | 至少 1 | [Main.cpp:805](../juce/src/Main.cpp#L805) |
| `--real-partial-cut-drag` | 至少 2 | [Main.cpp:909](../juce/src/Main.cpp#L909) |
| `--register-material-analysis` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:569](../juce/src/NativeAutoMaterialDiagnostics.cpp#L569) |
| `--reissue-native-material-library-receipt` | 至少 4 | [NativeAutoMaterialDiagnostics.cpp:561](../juce/src/NativeAutoMaterialDiagnostics.cpp#L561) |
| `--render-mld5-orders` | 至少 2 | [Main.cpp:729](../juce/src/Main.cpp#L729) |
| `--render-mld5-original-authoring` | 至少 2 | [Main.cpp:727](../juce/src/Main.cpp#L727) |
| `--render-native-seam` | 至少 4 | [NativeSeamDiagnostics.cpp:128](../juce/src/NativeSeamDiagnostics.cpp#L128) |
| `--render-project` | 至少 2 | [Main.cpp:21111](../juce/src/Main.cpp#L21111) |
| `--render-project-mld3` | 至少 2 | [Main.cpp:21113](../juce/src/Main.cpp#L21113) |
| `--render-project-mld3-no-transition` | 至少 2 | [Main.cpp:21116](../juce/src/Main.cpp#L21116) |
| `--render-project-mld3-smooth` | 至少 2 | [Main.cpp:21112](../juce/src/Main.cpp#L21112) |
| `--render-project-mld3-splice` | 至少 2 | [Main.cpp:21114](../juce/src/Main.cpp#L21114) |
| `--render-project-mld5` | 至少 2 | [Main.cpp:21113](../juce/src/Main.cpp#L21113) |
| `--render-project-mld5-no-transition` | 至少 2 | [Main.cpp:21115](../juce/src/Main.cpp#L21115) |
| `--render-project-mld5-splice` | 至少 2 | [Main.cpp:21114](../juce/src/Main.cpp#L21114) |
| `--render-project-world` | 至少 2 | [Main.cpp:21111](../juce/src/Main.cpp#L21111) |
| `--render-saved-nsf-three` | 至少 3 | [Main.cpp:800](../juce/src/Main.cpp#L800) |
| `--render-teio-full-virtual` | 至少 3 | [Main.cpp:817](../juce/src/Main.cpp#L817) |
| `--repair-mou-oto` | 至少 1 | [Main.cpp:3536](../juce/src/Main.cpp#L3536) |
| `--repair-native-project-sources` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:668](../juce/src/NativeAutoMaterialDiagnostics.cpp#L668) |
| `--replay-native-material-selection` | 至少 3 | [NativeAutoMaterialDiagnostics.cpp:1231](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1231) |
| `--smoke-accompaniment` | 至少 1 | [Main.cpp:1542](../juce/src/Main.cpp#L1542) |
| `--smoke-accompaniment-tempo` | 至少 1 | [Main.cpp:1526](../juce/src/Main.cpp#L1526) |
| `--smoke-active-resampler` | 至少 0 | [Main.cpp:15857](../juce/src/Main.cpp#L15857) |
| `--smoke-adjacent-pronunciation` | 至少 1 | [Main.cpp:1330](../juce/src/Main.cpp#L1330) |
| `--smoke-advanced-envelope` | 至少 1 | [Main.cpp:1917](../juce/src/Main.cpp#L1917) |
| `--smoke-advanced-envelope-panel` | 至少 1 | [Main.cpp:1917](../juce/src/Main.cpp#L1917) |
| `--smoke-ai-sidebar` | 至少 0 | [Main.cpp:2116](../juce/src/Main.cpp#L2116) |
| `--smoke-ai-tool-contract` | 恰好 1 | [Main.cpp:1089](../juce/src/Main.cpp#L1089) |
| `--smoke-amplitude-waveform` | 至少 0 | [Main.cpp:10569](../juce/src/Main.cpp#L10569) |
| `--smoke-analysis-cache` | 至少 3 | [Main.cpp:2108](../juce/src/Main.cpp#L2108) |
| `--smoke-analysis-delivery` | 恰好 1 | [Main.cpp:555](../juce/src/Main.cpp#L555) |
| `--smoke-anchor-frequency` | 至少 0 | [Main.cpp:15960](../juce/src/Main.cpp#L15960) |
| `--smoke-asset-audio` | 至少 2 | [Main.cpp:18798](../juce/src/Main.cpp#L18798) |
| `--smoke-asset-context` | 至少 1 | [Main.cpp:1432](../juce/src/Main.cpp#L1432) |
| `--smoke-asset-manager` | 至少 0 | [Main.cpp:18827](../juce/src/Main.cpp#L18827) |
| `--smoke-asset-register-dir` | 至少 1 | [Main.cpp:18741](../juce/src/Main.cpp#L18741) |
| `--smoke-asset-search` | 至少 1 | [Main.cpp:18818](../juce/src/Main.cpp#L18818) |
| `--smoke-audition-position` | 至少 1 | [Main.cpp:5046](../juce/src/Main.cpp#L5046) |
| `--smoke-auto-crossfade` | 至少 1 | [Main.cpp:1892](../juce/src/Main.cpp#L1892) |
| `--smoke-batch-lyrics` | 至少 0 | [Main.cpp:9946](../juce/src/Main.cpp#L9946) |
| `--smoke-bundled-resampler` | 至少 0 | [Main.cpp:15902](../juce/src/Main.cpp#L15902) |
| `--smoke-cache-project` | 至少 3 | [Main.cpp:2103](../juce/src/Main.cpp#L2103) |
| `--smoke-candidate-note-row` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1260](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1260) |
| `--smoke-chinese-cvvc` | 至少 1 | [Main.cpp:1720](../juce/src/Main.cpp#L1720) |
| `--smoke-classic-flag-ui` | 至少 0 | [Main.cpp:1614](../juce/src/Main.cpp#L1614) |
| `--smoke-classic-note-scope` | 至少 1 | [Main.cpp:487](../juce/src/Main.cpp#L487) |
| `--smoke-clip-across-tracks` | 至少 0 | [Main.cpp:6935](../juce/src/Main.cpp#L6935) |
| `--smoke-clip-editor-scope` | 至少 1 | [Main.cpp:1987](../juce/src/Main.cpp#L1987) |
| `--smoke-clip-gain-knob` | 至少 1 | [Main.cpp:2272](../juce/src/Main.cpp#L2272) |
| `--smoke-clip-length` | 至少 1 | [Main.cpp:566](../juce/src/Main.cpp#L566) |
| `--smoke-clip-merge` | 至少 1 | [Main.cpp:2280](../juce/src/Main.cpp#L2280) |
| `--smoke-clip-split` | 至少 1 | [Main.cpp:2305](../juce/src/Main.cpp#L2305) |
| `--smoke-clip-trim` | 至少 1 | [Main.cpp:2296](../juce/src/Main.cpp#L2296) |
| `--smoke-community-dataset` | 至少 1 | [Main.cpp:651](../juce/src/Main.cpp#L651) |
| `--smoke-community-dataset-menu` | 至少 1 | [Main.cpp:497](../juce/src/Main.cpp#L497) |
| `--smoke-community-import-gui` | 至少 2 | [Main.cpp:1197](../juce/src/Main.cpp#L1197) |
| `--smoke-compressed-source` | 恰好 2 | [Main.cpp:2124](../juce/src/Main.cpp#L2124) |
| `--smoke-connection-pitch-ui` | 至少 1 | [Main.cpp:1268](../juce/src/Main.cpp#L1268) |
| `--smoke-consonant-edge` | 至少 1 | [Main.cpp:19452](../juce/src/Main.cpp#L19452) |
| `--smoke-consonant-hold` | 至少 0 | [Main.cpp:2942](../juce/src/Main.cpp#L2942) |
| `--smoke-consonant-reset` | 至少 1 | [Main.cpp:19608](../juce/src/Main.cpp#L19608) |
| `--smoke-continuous-flag` | 至少 1 | [Main.cpp:1607](../juce/src/Main.cpp#L1607) |
| `--smoke-cross-region-editing` | 至少 1 | [Main.cpp:1853](../juce/src/Main.cpp#L1853) |
| `--smoke-cvvc-layout-cache` | 至少 2 | [Main.cpp:1887](../juce/src/Main.cpp#L1887) |
| `--smoke-cvvc-linear-project` | 至少 3 | [Main.cpp:1950](../juce/src/Main.cpp#L1950) |
| `--smoke-cvvc-pitch-project` | 至少 3 | [Main.cpp:1945](../juce/src/Main.cpp#L1945) |
| `--smoke-cvvc-position` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1276](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1276) |
| `--smoke-decibel-input` | 至少 1 | [Main.cpp:578](../juce/src/Main.cpp#L578) |
| `--smoke-delete-clip` | 至少 0 | [Main.cpp:8586](../juce/src/Main.cpp#L8586) |
| `--smoke-deleted-notes-silent` | 至少 0 | [Main.cpp:8439](../juce/src/Main.cpp#L8439) |
| `--smoke-dialog-enter` | 至少 0 | [Main.cpp:2822](../juce/src/Main.cpp#L2822) |
| `--smoke-diffsinger` | 至少 2 | [Main.cpp:1713](../juce/src/Main.cpp#L1713) |
| `--smoke-diffsinger-cache` | 至少 3 | [Main.cpp:1636](../juce/src/Main.cpp#L1636) |
| `--smoke-diffsinger-consonants` | 至少 2 | [Main.cpp:1683](../juce/src/Main.cpp#L1683) |
| `--smoke-diffsinger-expressions` | 至少 0 | [Main.cpp:1676](../juce/src/Main.cpp#L1676) |
| `--smoke-diffsinger-history-playback` | 至少 2 | [Main.cpp:1699](../juce/src/Main.cpp#L1699) |
| `--smoke-diffsinger-inference` | 至少 2 | [Main.cpp:1623](../juce/src/Main.cpp#L1623) |
| `--smoke-diffsinger-parameter-retake` | 至少 2 | [Main.cpp:1629](../juce/src/Main.cpp#L1629) |
| `--smoke-diffsinger-parameters` | 至少 1 | [Main.cpp:1671](../juce/src/Main.cpp#L1671) |
| `--smoke-diffsinger-pitch-handles` | 至少 1 | [Main.cpp:1588](../juce/src/Main.cpp#L1588) |
| `--smoke-diffsinger-pitch-offset` | 至少 1 | [Main.cpp:1519](../juce/src/Main.cpp#L1519) |
| `--smoke-diffsinger-pitch-persistence` | 至少 2 | [Main.cpp:1580](../juce/src/Main.cpp#L1580) |
| `--smoke-diffsinger-pitch-reference` | 至少 1 | [Main.cpp:1601](../juce/src/Main.cpp#L1601) |
| `--smoke-diffsinger-pitch-restore` | 至少 1 | [Main.cpp:1594](../juce/src/Main.cpp#L1594) |
| `--smoke-diffsinger-timing` | 至少 2 | [Main.cpp:1689](../juce/src/Main.cpp#L1689) |
| `--smoke-diffsinger-timing-selection` | 至少 2 | [Main.cpp:1704](../juce/src/Main.cpp#L1704) |
| `--smoke-diffsinger-ui` | 至少 2 | [Main.cpp:1704](../juce/src/Main.cpp#L1704) |
| `--smoke-dragged-transition` | 至少 0 | [Main.cpp:14318](../juce/src/Main.cpp#L14318) |
| `--smoke-draw-drag` | 至少 0 | [Main.cpp:8886](../juce/src/Main.cpp#L8886) |
| `--smoke-draw-overlap` | 至少 0 | [Main.cpp:9058](../juce/src/Main.cpp#L9058) |
| `--smoke-draw-unit` | 至少 0 | [Main.cpp:8683](../juce/src/Main.cpp#L8683) |
| `--smoke-dropdown-arrow` | 至少 0 | [Main.cpp:9244](../juce/src/Main.cpp#L9244) |
| `--smoke-ds-history-fixture` | 恰好 1 | [Main.cpp:1668](../juce/src/Main.cpp#L1668) |
| `--smoke-ds-jobs` | 恰好 1 | [Main.cpp:517](../juce/src/Main.cpp#L517) |
| `--smoke-ds-scope` | 恰好 1 | [Main.cpp:547](../juce/src/Main.cpp#L547) |
| `--smoke-ds-timing-fixture` | 恰好 1 | [Main.cpp:1696](../juce/src/Main.cpp#L1696) |
| `--smoke-duplicate-track` | 至少 1 | [Main.cpp:598](../juce/src/Main.cpp#L598) |
| `--smoke-edit-follow` | 至少 1 | [Main.cpp:20247](../juce/src/Main.cpp#L20247) |
| `--smoke-editing-mix-audio` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:370](../juce/src/NativeAutoMaterialDiagnostics.cpp#L370) |
| `--smoke-editing-mix-menu` | 至少 2 | [Main.cpp:743](../juce/src/Main.cpp#L743) |
| `--smoke-empty-lyric-piano` | 至少 1 | [Main.cpp:1645](../juce/src/Main.cpp#L1645) |
| `--smoke-empty-tuning-clip` | 至少 1 | [Main.cpp:1995](../juce/src/Main.cpp#L1995) |
| `--smoke-engine-view-capabilities` | 至少 1 | [Main.cpp:626](../juce/src/Main.cpp#L626) |
| `--smoke-envelope-base` | 至少 0 | [Main.cpp:10248](../juce/src/Main.cpp#L10248) |
| `--smoke-envelope-lanes` | 至少 0 | [Main.cpp:10038](../juce/src/Main.cpp#L10038) |
| `--smoke-envelope-point-selection` | 至少 1 | [Main.cpp:1907](../juce/src/Main.cpp#L1907) |
| `--smoke-envelope-presets` | 至少 1 | [Main.cpp:21042](../juce/src/Main.cpp#L21042) |
| `--smoke-envelope-shapes` | 至少 0 | [Main.cpp:20725](../juce/src/Main.cpp#L20725) |
| `--smoke-export` | 至少 2 | [Main.cpp:21433](../juce/src/Main.cpp#L21433) |
| `--smoke-export-preparation-queue` | 至少 1 | [Main.cpp:1568](../juce/src/Main.cpp#L1568) |
| `--smoke-export-targets` | 至少 0 | [Main.cpp:4940](../juce/src/Main.cpp#L4940) |
| `--smoke-file-only-translation-ui` | 至少 1 | [Main.cpp:9844](../juce/src/Main.cpp#L9844) |
| `--smoke-flag-curve-mode` | 至少 0 | [Main.cpp:6118](../juce/src/Main.cpp#L6118) |
| `--smoke-flag-lane` | 至少 2 | [Main.cpp:3997](../juce/src/Main.cpp#L3997) |
| `--smoke-flag-overlap` | 至少 2 | [Main.cpp:6391](../juce/src/Main.cpp#L6391) |
| `--smoke-flag-point-value` | 至少 1 | [Main.cpp:6301](../juce/src/Main.cpp#L6301) |
| `--smoke-flags-field` | 至少 2 | [Main.cpp:20008](../juce/src/Main.cpp#L20008) |
| `--smoke-flatten-pitch-line` | 至少 0 | [Main.cpp:6619](../juce/src/Main.cpp#L6619) |
| `--smoke-focused-defaults` | 至少 1 | [Main.cpp:755](../juce/src/Main.cpp#L755) |
| `--smoke-follow-rule` | 至少 0 | [Main.cpp:19877](../juce/src/Main.cpp#L19877) |
| `--smoke-forced-portamento` | 至少 1 | [Main.cpp:1309](../juce/src/Main.cpp#L1309) |
| `--smoke-forced-portamento-audio` | 至少 2 | [Main.cpp:1298](../juce/src/Main.cpp#L1298) |
| `--smoke-forward-bend` | 至少 0 | [Main.cpp:14541](../juce/src/Main.cpp#L14541) |
| `--smoke-full-source-fcpe` | 至少 3 | [Main.cpp:2127](../juce/src/Main.cpp#L2127) |
| `--smoke-game-defaults` | 至少 1 | [Main.cpp:21379](../juce/src/Main.cpp#L21379) |
| `--smoke-gap-menu` | 至少 1 | [Main.cpp:18952](../juce/src/Main.cpp#L18952) |
| `--smoke-glide-seam` | 至少 0 | [Main.cpp:18225](../juce/src/Main.cpp#L18225) |
| `--smoke-graph-pitch-edit-batch` | 至少 1 | [Main.cpp:1288](../juce/src/Main.cpp#L1288) |
| `--smoke-gui198-layout` | 至少 1 | [Main.cpp:9849](../juce/src/Main.cpp#L9849) |
| `--smoke-hamood` | 至少 1 | [Main.cpp:1512](../juce/src/Main.cpp#L1512) |
| `--smoke-hamood-persistence` | 至少 1 | [Main.cpp:1853](../juce/src/Main.cpp#L1853) |
| `--smoke-hamood-utau` | 至少 3 | [Main.cpp:1506](../juce/src/Main.cpp#L1506) |
| `--smoke-hanzi-pinyin` | 至少 0 | [Main.cpp:11287](../juce/src/Main.cpp#L11287) |
| `--smoke-hf-daemon-owner` | 至少 2 | [Main.cpp:13655](../juce/src/Main.cpp#L13655) |
| `--smoke-hf-prewarm` | 至少 1 | [Main.cpp:13668](../juce/src/Main.cpp#L13668) |
| `--smoke-hifisampler` | 至少 2 | [Main.cpp:1799](../juce/src/Main.cpp#L1799) |
| `--smoke-hifisampler-envelope` | 至少 1 | [Main.cpp:2363](../juce/src/Main.cpp#L2363) |
| `--smoke-hifishifter-mel` | 至少 2 | [Main.cpp:1799](../juce/src/Main.cpp#L1799) |
| `--smoke-hn-cache` | 至少 3 | [Main.cpp:1792](../juce/src/Main.cpp#L1792) |
| `--smoke-host-pitch-projection` | 至少 1 | [Main.cpp:1278](../juce/src/Main.cpp#L1278) |
| `--smoke-independent-zoom` | 至少 0 | [Main.cpp:2314](../juce/src/Main.cpp#L2314) |
| `--smoke-insert-gap` | 至少 1 | [Main.cpp:19071](../juce/src/Main.cpp#L19071) |
| `--smoke-integrated` | 至少 0 | [Main.cpp:9873](../juce/src/Main.cpp#L9873) |
| `--smoke-integrated-ui` | 至少 1 | [Main.cpp:9864](../juce/src/Main.cpp#L9864) |
| `--smoke-isolated-export` | 恰好 1 | [Main.cpp:1549](../juce/src/Main.cpp#L1549) |
| `--smoke-japanese-annotation-safety` | 至少 3 | [Main.cpp:1161](../juce/src/Main.cpp#L1161) |
| `--smoke-japanese-auto-annotation` | 至少 2 | [Main.cpp:1183](../juce/src/Main.cpp#L1183) |
| `--smoke-japanese-dialog` | 至少 3 | [Main.cpp:662](../juce/src/Main.cpp#L662) |
| `--smoke-japanese-inference-dialog` | 至少 3 | [Main.cpp:662](../juce/src/Main.cpp#L662) |
| `--smoke-japanese-inference-modes` | 至少 3 | [Main.cpp:675](../juce/src/Main.cpp#L675) |
| `--smoke-japanese-modes` | 至少 1 | [Main.cpp:667](../juce/src/Main.cpp#L667) |
| `--smoke-japanese-packaged` | 至少 2 | [Main.cpp:1166](../juce/src/Main.cpp#L1166) |
| `--smoke-japanese-pronunciation` | 至少 1 | [Main.cpp:443](../juce/src/Main.cpp#L443) |
| `--smoke-japanese-safety` | 至少 3 | [Main.cpp:1161](../juce/src/Main.cpp#L1161) |
| `--smoke-joined-vibrato` | 恰好 1 | [Main.cpp:593](../juce/src/Main.cpp#L593) |
| `--smoke-keyboard-labels` | 至少 1 | [Main.cpp:4858](../juce/src/Main.cpp#L4858) |
| `--smoke-lane-labels` | 至少 0 | [Main.cpp:4912](../juce/src/Main.cpp#L4912) |
| `--smoke-lane-marquee` | 至少 1 | [Main.cpp:3896](../juce/src/Main.cpp#L3896) |
| `--smoke-legacy-native-source-usage` | 至少 1 | [Main.cpp:2175](../juce/src/Main.cpp#L2175) |
| `--smoke-legacy-native-usage` | 至少 2 | [Main.cpp:759](../juce/src/Main.cpp#L759) |
| `--smoke-live-edit` | 至少 1 | [Main.cpp:2098](../juce/src/Main.cpp#L2098) |
| `--smoke-load-timing` | 至少 1 | [Main.cpp:6506](../juce/src/Main.cpp#L6506) |
| `--smoke-local-ai` | 至少 1 | [Main.cpp:1094](../juce/src/Main.cpp#L1094) |
| `--smoke-local-material-scope` | 至少 1 | [Main.cpp:1263](../juce/src/Main.cpp#L1263) |
| `--smoke-lyric-envelope` | 至少 3 | [Main.cpp:5088](../juce/src/Main.cpp#L5088) |
| `--smoke-lyric-gate` | 至少 0 | [Main.cpp:7853](../juce/src/Main.cpp#L7853) |
| `--smoke-lyric-tab` | 至少 0 | [Main.cpp:7950](../juce/src/Main.cpp#L7950) |
| `--smoke-lyric-timing` | 至少 4 | [Main.cpp:5160](../juce/src/Main.cpp#L5160) |
| `--smoke-main-async-project-open` | 至少 2 | [Main.cpp:449](../juce/src/Main.cpp#L449) |
| `--smoke-main-auto-material-ui` | 至少 1 | [Main.cpp:474](../juce/src/Main.cpp#L474) |
| `--smoke-main-community` | 至少 1 | [Main.cpp:1190](../juce/src/Main.cpp#L1190) |
| `--smoke-main-community-import` | 至少 1 | [Main.cpp:1190](../juce/src/Main.cpp#L1190) |
| `--smoke-main-continuous-middle-replace` | 至少 3 | [Main.cpp:407](../juce/src/Main.cpp#L407) |
| `--smoke-main-deliverable-window` | 至少 2 | [Main.cpp:1100](../juce/src/Main.cpp#L1100) |
| `--smoke-main-japanese` | 至少 3 | [Main.cpp:1149](../juce/src/Main.cpp#L1149) |
| `--smoke-main-japanese-annotation` | 至少 3 | [Main.cpp:1149](../juce/src/Main.cpp#L1149) |
| `--smoke-main-material-cycle` | 至少 1 | [Main.cpp:461](../juce/src/Main.cpp#L461) |
| `--smoke-main-material-picker-scope` | 至少 1 | [Main.cpp:437](../juce/src/Main.cpp#L437) |
| `--smoke-main-material-variants` | 至少 1 | [Main.cpp:1233](../juce/src/Main.cpp#L1233) |
| `--smoke-main-native-three-slider` | 至少 3 | [Main.cpp:414](../juce/src/Main.cpp#L414) |
| `--smoke-main-project-registration-ui` | 至少 1 | [Main.cpp:481](../juce/src/Main.cpp#L481) |
| `--smoke-main-real-multi-bridge-window` | 至少 2 | [Main.cpp:823](../juce/src/Main.cpp#L823) |
| `--smoke-main-source-replacement-ui` | 至少 2 | [Main.cpp:1378](../juce/src/Main.cpp#L1378) |
| `--smoke-main-tuning-fragment-ui` | 至少 1 | [Main.cpp:1115](../juce/src/Main.cpp#L1115) |
| `--smoke-manual-material-join` | 至少 1 | [Main.cpp:426](../juce/src/Main.cpp#L426) |
| `--smoke-material-annotation` | 至少 1 | [Main.cpp:1447](../juce/src/Main.cpp#L1447) |
| `--smoke-material-asset-tree` | 至少 1 | [Main.cpp:1441](../juce/src/Main.cpp#L1441) |
| `--smoke-material-binding` | 至少 1 | [Main.cpp:1453](../juce/src/Main.cpp#L1453) |
| `--smoke-material-catalog-resolution-session` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1275](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1275) |
| `--smoke-material-collection` | 至少 1 | [Main.cpp:1106](../juce/src/Main.cpp#L1106) |
| `--smoke-material-format-auto` | 至少 1 | [Main.cpp:1414](../juce/src/Main.cpp#L1414) |
| `--smoke-material-insertion` | 至少 1 | [Main.cpp:1426](../juce/src/Main.cpp#L1426) |
| `--smoke-material-japanese-fixture` | 恰好 1 | [Main.cpp:1470](../juce/src/Main.cpp#L1470) |
| `--smoke-material-japanese-language` | 至少 3 | [Main.cpp:1459](../juce/src/Main.cpp#L1459) |
| `--smoke-material-language-fixture` | 恰好 1 | [Main.cpp:1474](../juce/src/Main.cpp#L1474) |
| `--smoke-material-language-ui` | 恰好 1 | [Main.cpp:1464](../juce/src/Main.cpp#L1464) |
| `--smoke-material-library-flow` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:78](../juce/src/NativeAutoMaterialDiagnostics.cpp#L78) |
| `--smoke-material-owner` | 恰好 1 | [Main.cpp:561](../juce/src/Main.cpp#L561) |
| `--smoke-material-pronunciation-catalog` | 至少 1 | [Main.cpp:1283](../juce/src/Main.cpp#L1283) |
| `--smoke-material-root-registration` | 至少 1 | [Main.cpp:502](../juce/src/Main.cpp#L502) |
| `--smoke-material-source-analysis-cache` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1278](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1278) |
| `--smoke-material-source-cache` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:92](../juce/src/NativeAutoMaterialDiagnostics.cpp#L92) |
| `--smoke-material-source-replacement` | 至少 1 | [Main.cpp:1340](../juce/src/Main.cpp#L1340) |
| `--smoke-material-topology` | 至少 1 | [Main.cpp:1402](../juce/src/Main.cpp#L1402) |
| `--smoke-material-topology-audio` | 至少 1 | [Main.cpp:1360](../juce/src/Main.cpp#L1360) |
| `--smoke-material-variants` | 至少 1 | [Main.cpp:640](../juce/src/Main.cpp#L640) |
| `--smoke-mcp-roots` | 至少 0 | [Main.cpp:14046](../juce/src/Main.cpp#L14046) |
| `--smoke-mcp-schema` | 至少 0 | [Main.cpp:14153](../juce/src/Main.cpp#L14153) |
| `--smoke-mcp-transport-guard` | 恰好 1 | [Main.cpp:521](../juce/src/Main.cpp#L521) |
| `--smoke-melodyne-japanese-slice-contract` | 至少 1 | [Main.cpp:715](../juce/src/Main.cpp#L715) |
| `--smoke-melodyne-japanese-slices` | 至少 3 | [Main.cpp:719](../juce/src/Main.cpp#L719) |
| `--smoke-melodyne-optimization-entry` | 至少 1 | [Main.cpp:859](../juce/src/Main.cpp#L859) |
| `--smoke-melodyne-pitch-support` | 至少 1 | [Main.cpp:731](../juce/src/Main.cpp#L731) |
| `--smoke-melodyne-provider` | 至少 0 | [Main.cpp:9750](../juce/src/Main.cpp#L9750) |
| `--smoke-melodyne-timing` | 至少 2 | [Main.cpp:1132](../juce/src/Main.cpp#L1132) |
| `--smoke-melodyne-workflow` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1281](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1281) |
| `--smoke-midi-export` | 至少 0 | [Main.cpp:15063](../juce/src/Main.cpp#L15063) |
| `--smoke-midi-export-scope` | 至少 1 | [Main.cpp:1366](../juce/src/Main.cpp#L1366) |
| `--smoke-midi-track-import` | 至少 0 | [Main.cpp:14713](../juce/src/Main.cpp#L14713) |
| `--smoke-missing-alias-piano` | 至少 0 | [Main.cpp:5991](../juce/src/Main.cpp#L5991) |
| `--smoke-mld3-melodic` | 至少 1 | [Main.cpp:753](../juce/src/Main.cpp#L753) |
| `--smoke-mld5` | 至少 3 | [Main.cpp:21463](../juce/src/Main.cpp#L21463) |
| `--smoke-mld5-continuous-audio` | 至少 1 | [Main.cpp:739](../juce/src/Main.cpp#L739) |
| `--smoke-mld5-continuous-plan` | 至少 1 | [Main.cpp:741](../juce/src/Main.cpp#L741) |
| `--smoke-mld5-false-uv-audio` | 至少 1 | [Main.cpp:733](../juce/src/Main.cpp#L733) |
| `--smoke-mld5-live-view` | 至少 2 | [Main.cpp:747](../juce/src/Main.cpp#L747) |
| `--smoke-mld5-native-control` | 至少 1 | [Main.cpp:737](../juce/src/Main.cpp#L737) |
| `--smoke-mld5-original-analysis` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:383](../juce/src/NativeAutoMaterialDiagnostics.cpp#L383) |
| `--smoke-mld5-picker` | 至少 1 | [Main.cpp:1842](../juce/src/Main.cpp#L1842) |
| `--smoke-mld5-recovered` | 至少 1 | [Main.cpp:751](../juce/src/Main.cpp#L751) |
| `--smoke-mld5-render-order-ui` | 至少 1 | [Main.cpp:745](../juce/src/Main.cpp#L745) |
| `--smoke-mld5-sampled-cross-rate` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:372](../juce/src/NativeAutoMaterialDiagnostics.cpp#L372) |
| `--smoke-mld5-sampled-element` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:376](../juce/src/NativeAutoMaterialDiagnostics.cpp#L376) |
| `--smoke-mld5-sampled-join` | 至少 2 | [NativeAutoMaterialDiagnostics.cpp:374](../juce/src/NativeAutoMaterialDiagnostics.cpp#L374) |
| `--smoke-mld5-source-pitch-recovery` | 至少 1 | [Main.cpp:735](../juce/src/Main.cpp#L735) |
| `--smoke-model-self-check` | 至少 0 | [Main.cpp:2121](../juce/src/Main.cpp#L2121) |
| `--smoke-modeless-oto` | 至少 1 | [Main.cpp:1872](../juce/src/Main.cpp#L1872) |
| `--smoke-mou-boundary-drag` | 至少 2 | [Main.cpp:3406](../juce/src/Main.cpp#L3406) |
| `--smoke-mou-consonant-ticks` | 至少 2 | [Main.cpp:3253](../juce/src/Main.cpp#L3253) |
| `--smoke-mou-note-regions` | 至少 3 | [Main.cpp:5372](../juce/src/Main.cpp#L5372) |
| `--smoke-mou-oto-file` | 至少 1 | [Main.cpp:3557](../juce/src/Main.cpp#L3557) |
| `--smoke-mou-panel-counts` | 至少 1 | [Main.cpp:3162](../juce/src/Main.cpp#L3162) |
| `--smoke-mou-to-jie` | 至少 1 | [Main.cpp:1860](../juce/src/Main.cpp#L1860) |
| `--smoke-named-vowel` | 至少 1 | [Main.cpp:1314](../juce/src/Main.cpp#L1314) |
| `--smoke-native-analysis-context` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1244](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1244) |
| `--smoke-native-articulation-budget` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:152](../juce/src/NativeAutoMaterialDiagnostics.cpp#L152) |
| `--smoke-native-assembly-support-clock` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1251](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1251) |
| `--smoke-native-asset-transition-display` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1247](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1247) |
| `--smoke-native-async-preparation` | 至少 1 | [Main.cpp:431](../juce/src/Main.cpp#L431) |
| `--smoke-native-audio-coverage` | 至少 1 | [Main.cpp:1214](../juce/src/Main.cpp#L1214) |
| `--smoke-native-audio-disconnect` | 至少 1 | [Main.cpp:2228](../juce/src/Main.cpp#L2228) |
| `--smoke-native-audio-link` | 至少 1 | [Main.cpp:2077](../juce/src/Main.cpp#L2077) |
| `--smoke-native-audio-overlap` | 至少 1 | [Main.cpp:2036](../juce/src/Main.cpp#L2036) |
| `--smoke-native-audio-overlap-focus` | 至少 1 | [Main.cpp:2030](../juce/src/Main.cpp#L2030) |
| `--smoke-native-audio-trim` | 至少 1 | [Main.cpp:2212](../juce/src/Main.cpp#L2212) |
| `--smoke-native-auto-glide-pitch-guard` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1252](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1252) |
| `--smoke-native-auto-material` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:82](../juce/src/NativeAutoMaterialDiagnostics.cpp#L82) |
| `--smoke-native-auto-material-apply` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1266](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1266) |
| `--smoke-native-auto-material-index` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1268](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1268) |
| `--smoke-native-auto-material-low-resource` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1269](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1269) |
| `--smoke-native-auto-material-multitrack` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1261](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1261) |
| `--smoke-native-auto-material-pitch-modes` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1270](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1270) |
| `--smoke-native-auto-material-plan` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1265](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1265) |
| `--smoke-native-auto-material-ui` | 至少 1 | [Main.cpp:474](../juce/src/Main.cpp#L474) |
| `--smoke-native-automatic-body-dwell` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1253](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1253) |
| `--smoke-native-automatic-material-quality` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1280](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1280) |
| `--smoke-native-body-pitch-calibration` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:150](../juce/src/NativeAutoMaterialDiagnostics.cpp#L150) |
| `--smoke-native-boundary-stretch` | 至少 1 | [Main.cpp:2131](../juce/src/Main.cpp#L2131) |
| `--smoke-native-connection-graph` | 至少 1 | [Main.cpp:1408](../juce/src/Main.cpp#L1408) |
| `--smoke-native-consonant-display` | 至少 1 | [Main.cpp:2064](../juce/src/Main.cpp#L2064) |
| `--smoke-native-consonant-merge-detection` | 至少 1 | [Main.cpp:922](../juce/src/Main.cpp#L922) |
| `--smoke-native-consonant-merge-model` | 至少 1 | [Main.cpp:927](../juce/src/Main.cpp#L927) |
| `--smoke-native-consonant-merge-plan` | 至少 1 | [Main.cpp:932](../juce/src/Main.cpp#L932) |
| `--smoke-native-context-views` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1264](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1264) |
| `--smoke-native-crossfade-handle` | 至少 1 | [Main.cpp:2134](../juce/src/Main.cpp#L2134) |
| `--smoke-native-cvvc-interior-transition` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1267](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1267) |
| `--smoke-native-dataset-lossless` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1263](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1263) |
| `--smoke-native-dataset-physical-projection` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1271](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1271) |
| `--smoke-native-dataset-standalone-consonant` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1272](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1272) |
| `--smoke-native-edge-profile-gui` | 至少 1 | [Main.cpp:692](../juce/src/Main.cpp#L692) |
| `--smoke-native-envelope` | 至少 1 | [Main.cpp:1882](../juce/src/Main.cpp#L1882) |
| `--smoke-native-envelope-base` | 至少 0 | [Main.cpp:18289](../juce/src/Main.cpp#L18289) |
| `--smoke-native-final-pitch-editing` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1256](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1256) |
| `--smoke-native-force-connection` | 至少 1 | [Main.cpp:1127](../juce/src/Main.cpp#L1127) |
| `--smoke-native-force-connection-ui` | 至少 1 | [Main.cpp:1121](../juce/src/Main.cpp#L1121) |
| `--smoke-native-gap-stretch` | 至少 1 | [Main.cpp:2188](../juce/src/Main.cpp#L2188) |
| `--smoke-native-hjm` | 至少 0 | [Main.cpp:9879](../juce/src/Main.cpp#L9879) |
| `--smoke-native-hnsep-default` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:535](../juce/src/NativeAutoMaterialDiagnostics.cpp#L535) |
| `--smoke-native-import-display` | 至少 2 | [Main.cpp:2137](../juce/src/Main.cpp#L2137) |
| `--smoke-native-import-performance` | 至少 2 | [Main.cpp:2241](../juce/src/Main.cpp#L2241) |
| `--smoke-native-incremental` | 至少 2 | [Main.cpp:1762](../juce/src/Main.cpp#L1762) |
| `--smoke-native-initial-pitch` | 至少 1 | [Main.cpp:2140](../juce/src/Main.cpp#L2140) |
| `--smoke-native-linked-envelope` | 至少 1 | [Main.cpp:1912](../juce/src/Main.cpp#L1912) |
| `--smoke-native-linked-pitch` | 至少 1 | [Main.cpp:2042](../juce/src/Main.cpp#L2042) |
| `--smoke-native-logical-transition-name` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1248](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1248) |
| `--smoke-native-logical-transition-registration` | 至少 1 | [Main.cpp:942](../juce/src/Main.cpp#L942) |
| `--smoke-native-loudness` | 至少 1 | [Main.cpp:2143](../juce/src/Main.cpp#L2143) |
| `--smoke-native-manual-material-bridge` | 至少 1 | [Main.cpp:426](../juce/src/Main.cpp#L426) |
| `--smoke-native-manual-material-bridge-real` | 至少 3 | [Main.cpp:421](../juce/src/Main.cpp#L421) |
| `--smoke-native-material-analysis-registration` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1262](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1262) |
| `--smoke-native-material-appearance` | 至少 1 | [Main.cpp:1067](../juce/src/Main.cpp#L1067) |
| `--smoke-native-material-audibility` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:391](../juce/src/NativeAutoMaterialDiagnostics.cpp#L391) |
| `--smoke-native-material-overlap` | 至少 1 | [Main.cpp:686](../juce/src/Main.cpp#L686) |
| `--smoke-native-material-pitch-compatibility` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1249](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1249) |
| `--smoke-native-material-recommendation` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1243](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1243) |
| `--smoke-native-melodyne-yellow` | 至少 2 | [Main.cpp:761](../juce/src/Main.cpp#L761) |
| `--smoke-native-midi-material` | 至少 1 | [Main.cpp:1062](../juce/src/Main.cpp#L1062) |
| `--smoke-native-mld5-virtual-owner-mix` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1255](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1255) |
| `--smoke-native-mod100-drift` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1087](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1087) |
| `--smoke-native-modulation-inspector` | 至少 1 | [Main.cpp:443](../juce/src/Main.cpp#L443) |
| `--smoke-native-modulation-resolved` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1242](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1242) |
| `--smoke-native-musical-source-capability` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1241](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1241) |
| `--smoke-native-noise` | 至少 3 | [Main.cpp:1778](../juce/src/Main.cpp#L1778) |
| `--smoke-native-noise-option` | 至少 2 | [Main.cpp:1754](../juce/src/Main.cpp#L1754) |
| `--smoke-native-nonlinear-timing` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1277](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1277) |
| `--smoke-native-note-clicks` | 至少 1 | [Main.cpp:1084](../juce/src/Main.cpp#L1084) |
| `--smoke-native-note-copy-paste` | 至少 1 | [Main.cpp:2234](../juce/src/Main.cpp#L2234) |
| `--smoke-native-note-join` | 至少 1 | [Main.cpp:2083](../juce/src/Main.cpp#L2083) |
| `--smoke-native-note-move` | 至少 1 | [Main.cpp:2018](../juce/src/Main.cpp#L2018) |
| `--smoke-native-note-separation` | 至少 1 | [Main.cpp:2180](../juce/src/Main.cpp#L2180) |
| `--smoke-native-note-transition-menu` | 至少 1 | [Main.cpp:795](../juce/src/Main.cpp#L795) |
| `--smoke-native-nsf-compatibility` | 至少 1 | [Main.cpp:1345](../juce/src/Main.cpp#L1345) |
| `--smoke-native-only-compatibility` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1279](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1279) |
| `--smoke-native-partial-cut-drag-gesture` | 至少 1 | [Main.cpp:904](../juce/src/Main.cpp#L904) |
| `--smoke-native-partial-cut-move` | 至少 1 | [Main.cpp:917](../juce/src/Main.cpp#L917) |
| `--smoke-native-permanent-seam` | 至少 1 | [Main.cpp:765](../juce/src/Main.cpp#L765) |
| `--smoke-native-pitch-points` | 至少 0 | [Main.cpp:7304](../juce/src/Main.cpp#L7304) |
| `--smoke-native-pitch-seam` | 至少 0 | [Main.cpp:7232](../juce/src/Main.cpp#L7232) |
| `--smoke-native-pitch-visibility` | 至少 1 | [Main.cpp:2071](../juce/src/Main.cpp#L2071) |
| `--smoke-native-point-first` | 至少 1 | [Main.cpp:2146](../juce/src/Main.cpp#L2146) |
| `--smoke-native-preparation-cache` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1250](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1250) |
| `--smoke-native-pronunciation-edge-edit` | 至少 1 | [Main.cpp:697](../juce/src/Main.cpp#L697) |
| `--smoke-native-real-multi-split-audio` | 至少 2 | [Main.cpp:829](../juce/src/Main.cpp#L829) |
| `--smoke-native-reference-pitch` | 至少 1 | [Main.cpp:2150](../juce/src/Main.cpp#L2150) |
| `--smoke-native-rendered-waveform` | 至少 1 | [Main.cpp:2011](../juce/src/Main.cpp#L2011) |
| `--smoke-native-score-material-replacement` | 至少 1 | [Main.cpp:1018](../juce/src/Main.cpp#L1018) |
| `--smoke-native-score-replacement-ui` | 至少 2 | [Main.cpp:1012](../juce/src/Main.cpp#L1012) |
| `--smoke-native-seam-ui` | 至少 2 | [Main.cpp:2153](../juce/src/Main.cpp#L2153) |
| `--smoke-native-separation-ui` | 至少 1 | [Main.cpp:2184](../juce/src/Main.cpp#L2184) |
| `--smoke-native-shutdown` | 至少 2 | [Main.cpp:1770](../juce/src/Main.cpp#L1770) |
| `--smoke-native-source-assembly` | 至少 2 | [Main.cpp:707](../juce/src/Main.cpp#L707) |
| `--smoke-native-source-edge-mixer` | 至少 1 | [Main.cpp:1007](../juce/src/Main.cpp#L1007) |
| `--smoke-native-source-edge-plan` | 至少 1 | [Main.cpp:1138](../juce/src/Main.cpp#L1138) |
| `--smoke-native-source-pitch` | 至少 2 | [Main.cpp:2248](../juce/src/Main.cpp#L2248) |
| `--smoke-native-source-pitch-restore` | 至少 1 | [Main.cpp:2024](../juce/src/Main.cpp#L2024) |
| `--smoke-native-source-reopen-scope` | 至少 1 | [Main.cpp:680](../juce/src/Main.cpp#L680) |
| `--smoke-native-source-slice-edges` | 至少 1 | [Main.cpp:702](../juce/src/Main.cpp#L702) |
| `--smoke-native-source-sustain` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1245](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1245) |
| `--smoke-native-source-trend` | 至少 1 | [Main.cpp:1052](../juce/src/Main.cpp#L1052) |
| `--smoke-native-sparse-pitch` | 至少 1 | [Main.cpp:2156](../juce/src/Main.cpp#L2156) |
| `--smoke-native-split-transition-detection` | 至少 1 | [Main.cpp:947](../juce/src/Main.cpp#L947) |
| `--smoke-native-split-transition-mixer` | 至少 1 | [Main.cpp:952](../juce/src/Main.cpp#L952) |
| `--smoke-native-split-transition-plan` | 至少 1 | [Main.cpp:957](../juce/src/Main.cpp#L957) |
| `--smoke-native-time-handles` | 恰好 1 | [Main.cpp:2202](../juce/src/Main.cpp#L2202) |
| `--smoke-native-timing` | 至少 0 | [Main.cpp:9787](../juce/src/Main.cpp#L9787) |
| `--smoke-native-transition-detection` | 至少 1 | [Main.cpp:1047](../juce/src/Main.cpp#L1047) |
| `--smoke-native-transition-shape` | 至少 1 | [Main.cpp:1057](../juce/src/Main.cpp#L1057) |
| `--smoke-native-trim-edges` | 至少 1 | [Main.cpp:2193](../juce/src/Main.cpp#L2193) |
| `--smoke-native-trim-expand` | 至少 1 | [Main.cpp:2088](../juce/src/Main.cpp#L2088) |
| `--smoke-native-unpitched-regions` | 至少 1 | [Main.cpp:2056](../juce/src/Main.cpp#L2056) |
| `--smoke-native-unregistered-manual` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1246](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1246) |
| `--smoke-native-utau-independent` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:364](../juce/src/NativeAutoMaterialDiagnostics.cpp#L364) |
| `--smoke-native-vibrato` | 至少 1 | [Main.cpp:1737](../juce/src/Main.cpp#L1737) |
| `--smoke-native-vibrato-render` | 至少 2 | [Main.cpp:1748](../juce/src/Main.cpp#L1748) |
| `--smoke-native-virtual-auto` | 至少 1 | [Main.cpp:962](../juce/src/Main.cpp#L962) |
| `--smoke-native-virtual-chain-extension` | 至少 1 | [Main.cpp:869](../juce/src/Main.cpp#L869) |
| `--smoke-native-virtual-chain-shared` | 至少 1 | [Main.cpp:884](../juce/src/Main.cpp#L884) |
| `--smoke-native-virtual-connection-ui` | 至少 1 | [Main.cpp:937](../juce/src/Main.cpp#L937) |
| `--smoke-native-virtual-coupled-move` | 至少 1 | [Main.cpp:790](../juce/src/Main.cpp#L790) |
| `--smoke-native-virtual-curve-tool` | 至少 1 | [Main.cpp:844](../juce/src/Main.cpp#L844) |
| `--smoke-native-virtual-entrypoints` | 至少 1 | [Main.cpp:992](../juce/src/Main.cpp#L992) |
| `--smoke-native-virtual-export-parity` | 至少 1 | [Main.cpp:894](../juce/src/Main.cpp#L894) |
| `--smoke-native-virtual-flat-bezier` | 至少 1 | [Main.cpp:785](../juce/src/Main.cpp#L785) |
| `--smoke-native-virtual-generate-pitch` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1254](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1254) |
| `--smoke-native-virtual-glide-audio` | 至少 1 | [Main.cpp:899](../juce/src/Main.cpp#L899) |
| `--smoke-native-virtual-groups` | 至少 3 | [Main.cpp:2159](../juce/src/Main.cpp#L2159) |
| `--smoke-native-virtual-handover-gesture` | 至少 1 | [Main.cpp:780](../juce/src/Main.cpp#L780) |
| `--smoke-native-virtual-handover-window` | 至少 1 | [Main.cpp:775](../juce/src/Main.cpp#L775) |
| `--smoke-native-virtual-hop-curve` | 至少 1 | [Main.cpp:834](../juce/src/Main.cpp#L834) |
| `--smoke-native-virtual-mixer` | 至少 1 | [Main.cpp:987](../juce/src/Main.cpp#L987) |
| `--smoke-native-virtual-model` | 至少 1 | [Main.cpp:997](../juce/src/Main.cpp#L997) |
| `--smoke-native-virtual-move` | 至少 1 | [Main.cpp:972](../juce/src/Main.cpp#L972) |
| `--smoke-native-virtual-multi-split` | 至少 1 | [Main.cpp:864](../juce/src/Main.cpp#L864) |
| `--smoke-native-virtual-nonlinear-curve` | 至少 1 | [Main.cpp:849](../juce/src/Main.cpp#L849) |
| `--smoke-native-virtual-outer-trim` | 至少 1 | [Main.cpp:763](../juce/src/Main.cpp#L763) |
| `--smoke-native-virtual-peer-waveform` | 至少 1 | [Main.cpp:839](../juce/src/Main.cpp#L839) |
| `--smoke-native-virtual-pitch-edit` | 至少 1 | [Main.cpp:967](../juce/src/Main.cpp#L967) |
| `--smoke-native-virtual-pitch-plan` | 至少 1 | [Main.cpp:982](../juce/src/Main.cpp#L982) |
| `--smoke-native-virtual-pitch-request` | 至少 1 | [Main.cpp:977](../juce/src/Main.cpp#L977) |
| `--smoke-native-virtual-plan` | 至少 1 | [Main.cpp:1002](../juce/src/Main.cpp#L1002) |
| `--smoke-native-virtual-same-file-skip` | 至少 1 | [Main.cpp:854](../juce/src/Main.cpp#L854) |
| `--smoke-native-virtual-shared-pitch-gesture` | 至少 1 | [Main.cpp:879](../juce/src/Main.cpp#L879) |
| `--smoke-native-virtual-single-line` | 至少 1 | [Main.cpp:770](../juce/src/Main.cpp#L770) |
| `--smoke-native-virtual-unavailable-group` | 至少 1 | [Main.cpp:874](../juce/src/Main.cpp#L874) |
| `--smoke-native-virtual-waveform-hash` | 至少 1 | [Main.cpp:889](../juce/src/Main.cpp#L889) |
| `--smoke-native-waveform-preview` | 至少 1 | [Main.cpp:2256](../juce/src/Main.cpp#L2256) |
| `--smoke-native-workflow-e2e` | 至少 2 | [Main.cpp:1351](../juce/src/Main.cpp#L1351) |
| `--smoke-new-track-draw` | 至少 0 | [Main.cpp:8777](../juce/src/Main.cpp#L8777) |
| `--smoke-normal-display` | 至少 1 | [Main.cpp:1971](../juce/src/Main.cpp#L1971) |
| `--smoke-note-across-tracks` | 至少 0 | [Main.cpp:6779](../juce/src/Main.cpp#L6779) |
| `--smoke-note-drag-threshold` | 至少 1 | [Main.cpp:20347](../juce/src/Main.cpp#L20347) |
| `--smoke-note-hints` | 至少 1 | [Main.cpp:1979](../juce/src/Main.cpp#L1979) |
| `--smoke-note-material-local-override` | 至少 1 | [Main.cpp:1258](../juce/src/Main.cpp#L1258) |
| `--smoke-note-menu-split` | 至少 0 | [Main.cpp:7671](../juce/src/Main.cpp#L7671) |
| `--smoke-note-oto` | 至少 0 | [Main.cpp:16146](../juce/src/Main.cpp#L16146) |
| `--smoke-note-stp` | 至少 0 | [Main.cpp:17402](../juce/src/Main.cpp#L17402) |
| `--smoke-note-waveform` | 至少 2 | [Main.cpp:12283](../juce/src/Main.cpp#L12283) |
| `--smoke-nsf-native-expression` | 至少 1 | [Main.cpp:1394](../juce/src/Main.cpp#L1394) |
| `--smoke-nsf-picker` | 至少 0 | [Main.cpp:1844](../juce/src/Main.cpp#L1844) |
| `--smoke-nsf-pitch-transitions` | 至少 2 | [Main.cpp:1816](../juce/src/Main.cpp#L1816) |
| `--smoke-nsf-project-note` | 至少 4 | [Main.cpp:2369](../juce/src/Main.cpp#L2369) |
| `--smoke-nsf-regions` | 至少 2 | [Main.cpp:1808](../juce/src/Main.cpp#L1808) |
| `--smoke-nsf-utau-f0` | 至少 0 | [Main.cpp:18453](../juce/src/Main.cpp#L18453) |
| `--smoke-nsf-utau-mix` | 至少 0 | [Main.cpp:18498](../juce/src/Main.cpp#L18498) |
| `--smoke-nsf-utau-phrase` | 至少 0 | [Main.cpp:18373](../juce/src/Main.cpp#L18373) |
| `--smoke-nsf-utau-plan` | 至少 0 | [Main.cpp:18563](../juce/src/Main.cpp#L18563) |
| `--smoke-nsf-utau-synth` | 至少 0 | [Main.cpp:18405](../juce/src/Main.cpp#L18405) |
| `--smoke-oto-audio` | 至少 1 | [Main.cpp:18785](../juce/src/Main.cpp#L18785) |
| `--smoke-oto-continuity` | 至少 1 | [Main.cpp:1877](../juce/src/Main.cpp#L1877) |
| `--smoke-oto-editor` | 至少 2 | [Main.cpp:2589](../juce/src/Main.cpp#L2589) |
| `--smoke-oto-hjm-discipline` | 至少 1 | [Main.cpp:18671](../juce/src/Main.cpp#L18671) |
| `--smoke-oto-overlap` | 至少 1 | [Main.cpp:1866](../juce/src/Main.cpp#L1866) |
| `--smoke-oto-playback` | 至少 0 | [Main.cpp:2389](../juce/src/Main.cpp#L2389) |
| `--smoke-oto-provenance` | 至少 1 | [Main.cpp:492](../juce/src/Main.cpp#L492) |
| `--smoke-oto-spectrum` | 至少 1 | [Main.cpp:21372](../juce/src/Main.cpp#L21372) |
| `--smoke-otto-material` | 至少 0 | [Main.cpp:1478](../juce/src/Main.cpp#L1478) |
| `--smoke-otto-material-batch` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1273](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1273) |
| `--smoke-output-engine` | 至少 3 | [Main.cpp:1728](../juce/src/Main.cpp#L1728) |
| `--smoke-output-selection` | 恰好 1 | [Main.cpp:617](../juce/src/Main.cpp#L617) |
| `--smoke-output-watch-fixture` | 恰好 1 | [Main.cpp:1665](../juce/src/Main.cpp#L1665) |
| `--smoke-overlap-selector` | 至少 1 | [Main.cpp:1293](../juce/src/Main.cpp#L1293) |
| `--smoke-pane-split` | 恰好 1 | [Main.cpp:571](../juce/src/Main.cpp#L571) |
| `--smoke-paste-at-pointer` | 至少 0 | [Main.cpp:7528](../juce/src/Main.cpp#L7528) |
| `--smoke-paste-notes` | 至少 1 | [Main.cpp:19276](../juce/src/Main.cpp#L19276) |
| `--smoke-piano-roll` | 至少 1 | [Main.cpp:21058](../juce/src/Main.cpp#L21058) |
| `--smoke-piano-transport` | 至少 1 | [Main.cpp:1650](../juce/src/Main.cpp#L1650) |
| `--smoke-pitch-curve-natural-local` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1257](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1257) |
| `--smoke-pitch-line` | 至少 0 | [Main.cpp:9335](../juce/src/Main.cpp#L9335) |
| `--smoke-pitch-overlay-sharing` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1258](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1258) |
| `--smoke-pitch-point-selection` | 至少 1 | [Main.cpp:1897](../juce/src/Main.cpp#L1897) |
| `--smoke-play-until` | 至少 1 | [Main.cpp:19949](../juce/src/Main.cpp#L19949) |
| `--smoke-playback-priority` | 至少 2 | [Main.cpp:1922](../juce/src/Main.cpp#L1922) |
| `--smoke-playback-recovery` | 恰好 2 | [Main.cpp:1661](../juce/src/Main.cpp#L1661) |
| `--smoke-playhead-band` | 至少 1 | [Main.cpp:20553](../juce/src/Main.cpp#L20553) |
| `--smoke-point-first-pitch` | 至少 2 | [Main.cpp:2162](../juce/src/Main.cpp#L2162) |
| `--smoke-point-group` | 至少 1 | [Main.cpp:1902](../juce/src/Main.cpp#L1902) |
| `--smoke-prefix-jie` | 至少 0 | [Main.cpp:16576](../juce/src/Main.cpp#L16576) |
| `--smoke-prefix-map` | 至少 2 | [Main.cpp:3495](../juce/src/Main.cpp#L3495) |
| `--smoke-prefix-note` | 至少 0 | [Main.cpp:16730](../juce/src/Main.cpp#L16730) |
| `--smoke-prefix-pair` | 恰好 1 | [Main.cpp:1273](../juce/src/Main.cpp#L1273) |
| `--smoke-prefix-waveform` | 至少 3 | [Main.cpp:1955](../juce/src/Main.cpp#L1955) |
| `--smoke-project-material-memory` | 至少 1 | [Main.cpp:1436](../juce/src/Main.cpp#L1436) |
| `--smoke-project-material-registration` | 至少 1 | [Main.cpp:1253](../juce/src/Main.cpp#L1253) |
| `--smoke-project-material-registration-model` | 至少 1 | [Main.cpp:1248](../juce/src/Main.cpp#L1248) |
| `--smoke-project-safety` | 至少 1 | [Main.cpp:1963](../juce/src/Main.cpp#L1963) |
| `--smoke-project-sharing` | 恰好 1 | [Main.cpp:1924](../juce/src/Main.cpp#L1924) |
| `--smoke-project-voicebank-assets` | 至少 1 | [Main.cpp:18812](../juce/src/Main.cpp#L18812) |
| `--smoke-pronunciation-timing` | 至少 1 | [Main.cpp:1325](../juce/src/Main.cpp#L1325) |
| `--smoke-psola-speech` | 至少 1 | [Main.cpp:1837](../juce/src/Main.cpp#L1837) |
| `--smoke-reference-layered-real-project` | 至少 3 | [Main.cpp:749](../juce/src/Main.cpp#L749) |
| `--smoke-reference-track` | 至少 0 | [Main.cpp:7084](../juce/src/Main.cpp#L7084) |
| `--smoke-reference-tuning-layers` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:366](../juce/src/NativeAutoMaterialDiagnostics.cpp#L366) |
| `--smoke-region-guides` | 至少 1 | [Main.cpp:5658](../juce/src/Main.cpp#L5658) |
| `--smoke-region-split` | 至少 2 | [Main.cpp:19715](../juce/src/Main.cpp#L19715) |
| `--smoke-registered-project-audio` | 至少 3 | [Main.cpp:1203](../juce/src/Main.cpp#L1203) |
| `--smoke-registration-facts` | 至少 1 | [Main.cpp:1209](../juce/src/Main.cpp#L1209) |
| `--smoke-registration-japanese-choice` | 至少 1 | [Main.cpp:717](../juce/src/Main.cpp#L717) |
| `--smoke-render-capability` | 至少 0 | [Main.cpp:18620](../juce/src/Main.cpp#L18620) |
| `--smoke-render-key` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:389](../juce/src/NativeAutoMaterialDiagnostics.cpp#L389) |
| `--smoke-render-order` | 至少 0 | [Main.cpp:18041](../juce/src/Main.cpp#L18041) |
| `--smoke-rest-lyric` | 至少 2 | [Main.cpp:5828](../juce/src/Main.cpp#L5828) |
| `--smoke-rest-playback` | 至少 3 | [Main.cpp:5732](../juce/src/Main.cpp#L5732) |
| `--smoke-ripple-delete` | 至少 1 | [Main.cpp:19187](../juce/src/Main.cpp#L19187) |
| `--smoke-roll-cull` | 至少 1 | [Main.cpp:20606](../juce/src/Main.cpp#L20606) |
| `--smoke-roll-drag` | 至少 1 | [Main.cpp:20422](../juce/src/Main.cpp#L20422) |
| `--smoke-roll-timing` | 至少 1 | [Main.cpp:20679](../juce/src/Main.cpp#L20679) |
| `--smoke-save-point` | 恰好 1 | [Main.cpp:1934](../juce/src/Main.cpp#L1934) |
| `--smoke-score-baseline` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:368](../juce/src/NativeAutoMaterialDiagnostics.cpp#L368) |
| `--smoke-scroll-sync` | 至少 1 | [Main.cpp:20166](../juce/src/Main.cpp#L20166) |
| `--smoke-scroll-zoom` | 至少 1 | [Main.cpp:2323](../juce/src/Main.cpp#L2323) |
| `--smoke-selection-transport-fixture` | 恰好 1 | [Main.cpp:1641](../juce/src/Main.cpp#L1641) |
| `--smoke-shared-pitch-line` | 至少 0 | [Main.cpp:11426](../juce/src/Main.cpp#L11426) |
| `--smoke-single-entry-ui` | 至少 1 | [Main.cpp:1386](../juce/src/Main.cpp#L1386) |
| `--smoke-single-syllable` | 至少 0 | [Main.cpp:8332](../juce/src/Main.cpp#L8332) |
| `--smoke-source-breathiness` | 至少 1 | [Main.cpp:2049](../juce/src/Main.cpp#L2049) |
| `--smoke-source-edit-view` | 至少 1 | [Main.cpp:2880](../juce/src/Main.cpp#L2880) |
| `--smoke-source-preview-ui` | 至少 1 | [Main.cpp:1143](../juce/src/Main.cpp#L1143) |
| `--smoke-splice-editing` | 至少 1 | [Main.cpp:1218](../juce/src/Main.cpp#L1218) |
| `--smoke-splice-editor` | 至少 1 | [Main.cpp:2223](../juce/src/Main.cpp#L2223) |
| `--smoke-splice-envelope` | 至少 1 | [Main.cpp:2712](../juce/src/Main.cpp#L2712) |
| `--smoke-splice-pitch` | 至少 1 | [Main.cpp:1223](../juce/src/Main.cpp#L1223) |
| `--smoke-stretch-items` | 至少 0 | [Main.cpp:17989](../juce/src/Main.cpp#L17989) |
| `--smoke-syllable-cuts` | 至少 0 | [Main.cpp:8150](../juce/src/Main.cpp#L8150) |
| `--smoke-teio-transition-registration` | 至少 3 | [Main.cpp:1042](../juce/src/Main.cpp#L1042) |
| `--smoke-tempo-change` | 至少 0 | [Main.cpp:2340](../juce/src/Main.cpp#L2340) |
| `--smoke-time-handles` | 至少 1 | [Main.cpp:2207](../juce/src/Main.cpp#L2207) |
| `--smoke-time-handles-mld5` | 恰好 1 | [Main.cpp:2202](../juce/src/Main.cpp#L2202) |
| `--smoke-timeline-notes` | 至少 1 | [Main.cpp:2264](../juce/src/Main.cpp#L2264) |
| `--smoke-timeline-pit` | 至少 0 | [Main.cpp:2349](../juce/src/Main.cpp#L2349) |
| `--smoke-timeline-selection` | 至少 1 | [Main.cpp:2288](../juce/src/Main.cpp#L2288) |
| `--smoke-track-area-menu` | 至少 0 | [Main.cpp:17888](../juce/src/Main.cpp#L17888) |
| `--smoke-track-editing-interfaces-ui` | 至少 1 | [Main.cpp:633](../juce/src/Main.cpp#L633) |
| `--smoke-track-editor-view` | 至少 1 | [Main.cpp:583](../juce/src/Main.cpp#L583) |
| `--smoke-track-gain-envelope` | 至少 1 | [Main.cpp:2003](../juce/src/Main.cpp#L2003) |
| `--smoke-track-meter-refresh` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1259](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1259) |
| `--smoke-track-pitch-scope` | 至少 1 | [Main.cpp:1304](../juce/src/Main.cpp#L1304) |
| `--smoke-track-reorder` | 至少 1 | [Main.cpp:578](../juce/src/Main.cpp#L578) |
| `--smoke-track-source-pitch` | 至少 1 | [Main.cpp:2165](../juce/src/Main.cpp#L2165) |
| `--smoke-track-toggle-tips` | 至少 0 | [Main.cpp:17641](../juce/src/Main.cpp#L17641) |
| `--smoke-track-types` | 至少 1 | [Main.cpp:621](../juce/src/Main.cpp#L621) |
| `--smoke-track-views` | 恰好 1 | [Main.cpp:588](../juce/src/Main.cpp#L588) |
| `--smoke-transition-pair-import-options` | 至少 1 | [Main.cpp:757](../juce/src/Main.cpp#L757) |
| `--smoke-translation-file` | 至少 1 | [Main.cpp:1028](../juce/src/Main.cpp#L1028) |
| `--smoke-translation-no-file` | 至少 1 | [Main.cpp:1023](../juce/src/Main.cpp#L1023) |
| `--smoke-tts-material-import` | 至少 2 | [Main.cpp:2168](../juce/src/Main.cpp#L2168) |
| `--smoke-tts-plugin` | 至少 1 | [Main.cpp:2171](../juce/src/Main.cpp#L2171) |
| `--smoke-tts-transfer` | 恰好 1 | [Main.cpp:551](../juce/src/Main.cpp#L551) |
| `--smoke-tuning-fragment-store` | 至少 1 | [Main.cpp:1072](../juce/src/Main.cpp#L1072) |
| `--smoke-unified-draw-action` | 至少 1 | [Main.cpp:1372](../juce/src/Main.cpp#L1372) |
| `--smoke-unified-material-editor` | 至少 1 | [Main.cpp:1420](../juce/src/Main.cpp#L1420) |
| `--smoke-unsaved-project` | 至少 1 | [Main.cpp:1935](../juce/src/Main.cpp#L1935) |
| `--smoke-ust` | 至少 1 | [Main.cpp:15652](../juce/src/Main.cpp#L15652) |
| `--smoke-ust-encoding` | 至少 1 | [Main.cpp:15500](../juce/src/Main.cpp#L15500) |
| `--smoke-ust-fidelity` | 至少 1 | [Main.cpp:1923](../juce/src/Main.cpp#L1923) |
| `--smoke-ust-import` | 至少 0 | [Main.cpp:15356](../juce/src/Main.cpp#L15356) |
| `--smoke-ust-pitch` | 至少 0 | [Main.cpp:13229](../juce/src/Main.cpp#L13229) |
| `--smoke-ust-vibrato` | 至少 0 | [Main.cpp:13801](../juce/src/Main.cpp#L13801) |
| `--smoke-ustx-importer` | 至少 1 | [Main.cpp:657](../juce/src/Main.cpp#L657) |
| `--smoke-ustx-pitch-corners` | 至少 1 | [NativeAutoMaterialDiagnostics.cpp:1274](../juce/src/NativeAutoMaterialDiagnostics.cpp#L1274) |
| `--smoke-utau` | 至少 0 | [Main.cpp:21760](../juce/src/Main.cpp#L21760) |
| `--smoke-utau-mode` | 至少 1 | [Main.cpp:3756](../juce/src/Main.cpp#L3756) |
| `--smoke-utau-overlap` | 至少 0 | [Main.cpp:17087](../juce/src/Main.cpp#L17087) |
| `--smoke-utau-overlap-pitch` | 至少 2 | [Main.cpp:1940](../juce/src/Main.cpp#L1940) |
| `--smoke-utau-resampler-settings` | 恰好 1 | [Main.cpp:605](../juce/src/Main.cpp#L605) |
| `--smoke-utau-selection` | 至少 1 | [Main.cpp:21563](../juce/src/Main.cpp#L21563) |
| `--smoke-utau-selection-playback` | 至少 1 | [Main.cpp:1655](../juce/src/Main.cpp#L1655) |
| `--smoke-utau-selection-scope` | 至少 1 | [Main.cpp:525](../juce/src/Main.cpp#L525) |
| `--smoke-utau-voicebank` | 至少 1 | [Main.cpp:21677](../juce/src/Main.cpp#L21677) |
| `--smoke-utau-waveform` | 至少 2 | [Main.cpp:12589](../juce/src/Main.cpp#L12589) |
| `--smoke-variant-asset-ui` | 至少 1 | [Main.cpp:507](../juce/src/Main.cpp#L507) |
| `--smoke-vertical-drag` | 至少 1 | [Main.cpp:20073](../juce/src/Main.cpp#L20073) |
| `--smoke-vibrato-bake` | 至少 1 | [Main.cpp:5259](../juce/src/Main.cpp#L5259) |
| `--smoke-vibrato-end` | 至少 0 | [Main.cpp:11027](../juce/src/Main.cpp#L11027) |
| `--smoke-vibrato-presets` | 至少 0 | [Main.cpp:19807](../juce/src/Main.cpp#L19807) |
| `--smoke-view-menu` | 至少 0 | [Main.cpp:9626](../juce/src/Main.cpp#L9626) |
| `--smoke-voicebank-family` | 至少 1 | [Main.cpp:512](../juce/src/Main.cpp#L512) |
| `--smoke-voicebank-import` | 至少 2 | [Main.cpp:1822](../juce/src/Main.cpp#L1822) |
| `--smoke-voicebank-index` | 至少 0 | [Main.cpp:12763](../juce/src/Main.cpp#L12763) |
| `--smoke-voicebank-multiselect` | 至少 1 | [Main.cpp:609](../juce/src/Main.cpp#L609) |
| `--smoke-voicebank-selection` | 至少 2 | [Main.cpp:1828](../juce/src/Main.cpp#L1828) |
| `--smoke-vowel-stretch-alignment` | 至少 1 | [Main.cpp:1335](../juce/src/Main.cpp#L1335) |
| `--smoke-vowel-timing-audio` | 至少 2 | [Main.cpp:1319](../juce/src/Main.cpp#L1319) |
| `--smoke-wav-export-options` | 至少 1 | [Main.cpp:1555](../juce/src/Main.cpp#L1555) |
| `--smoke-waveform-alignment` | 至少 2 | [Main.cpp:12084](../juce/src/Main.cpp#L12084) |
| `--smoke-waveform-toggle` | 至少 0 | [Main.cpp:10138](../juce/src/Main.cpp#L10138) |
| `--smoke-wcs-case` | 至少 1 | [Main.cpp:1936](../juce/src/Main.cpp#L1936) |
| `--smoke-wcs-dialect` | 恰好 1 | [Main.cpp:1959](../juce/src/Main.cpp#L1959) |
| `--smoke-wcs-k2-length` | 至少 0 | [Main.cpp:18173](../juce/src/Main.cpp#L18173) |
| `--smoke-wcs-native` | 至少 1 | [Main.cpp:2218](../juce/src/Main.cpp#L2218) |
| `--smoke-wcs-nonloop` | 至少 2 | [Main.cpp:1785](../juce/src/Main.cpp#L1785) |
| `--smoke-wheel` | 至少 0 | [Main.cpp:10097](../juce/src/Main.cpp#L10097) |
| `--smoke-world-source-assembly` | 至少 1 | [Main.cpp:711](../juce/src/Main.cpp#L711) |
| `--smoke-wrench-sync` | 至少 1 | [Main.cpp:1228](../juce/src/Main.cpp#L1228) |
| `--version` | 至少 0 | [Main.cpp:363](../juce/src/Main.cpp#L363) |

## 范围与静态体量

扫描自有 `juce/src` 非测试 `.h/.cpp/.inc`：381 个文件，193,660 行（包括注释和空行）。不含 juce/third_party、tests 和名称带 Smoke 的包含单元。

| 文件 | 行数 |
| --- | --- |
| [juce/src/Main.cpp](../juce/src/Main.cpp) | 22,215 |
| [juce/src/ProjectModel.cpp](../juce/src/ProjectModel.cpp) | 16,941 |
| [juce/src/PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) | 15,311 |
| [juce/src/MainComponent.cpp](../juce/src/MainComponent.cpp) | 11,324 |
| [juce/src/AudioEngine.cpp](../juce/src/AudioEngine.cpp) | 9,775 |
| [juce/src/NativeMaterialWaveformEditor.cpp](../juce/src/NativeMaterialWaveformEditor.cpp) | 3,172 |
| [juce/src/backend/UtauRenderer.cpp](../juce/src/backend/UtauRenderer.cpp) | 3,049 |
| [juce/src/OtoWaveformEditorComponent.cpp](../juce/src/OtoWaveformEditorComponent.cpp) | 2,960 |
| [juce/src/PinyinTable.inc](../juce/src/PinyinTable.inc) | 2,709 |
| [juce/src/backend/DiffSingerNative.cpp](../juce/src/backend/DiffSingerNative.cpp) | 2,471 |
| [juce/src/ProjectModel.h](../juce/src/ProjectModel.h) | 2,408 |
| [juce/src/AssetManagerComponent.cpp](../juce/src/AssetManagerComponent.cpp) | 2,398 |
| [juce/src/SampleSettings.cpp](../juce/src/SampleSettings.cpp) | 2,372 |
| [juce/src/backend/NsfHifiganRenderer.cpp](../juce/src/backend/NsfHifiganRenderer.cpp) | 2,359 |
| [juce/src/backend/McpServer.cpp](../juce/src/backend/McpServer.cpp) | 2,291 |

完整扫描指纹及接口条目：[interface-audit-inventory.json](interface-audit-inventory.json)。行数用于导航和识别职责集中，不是性能或质量评分。
