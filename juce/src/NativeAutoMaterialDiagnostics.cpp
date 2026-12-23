#include "NativeAutoMaterialDiagnostics.h"
#include "JapaneseAutoAnnotation.h"
#include "NativeVcEdgeRepair.h"
#include "NativeArticulationAudit.h"
#include "tests/NativeAutomaticMaterialEdgeAudit.h"
#include "tests/NativeBodyPitchCalibrationSmoke.h"
#include "tests/NativeArticulationBudgetSmoke.h"
#include "NativeSeamDiagnostics.h"
#include "backend/Mld3SourceFrontend.h"
#include "tests/NativeHnsepDefaultSmoke.h"
#include "tests/NativeAnalysisContextSmoke.h"
#include "tests/NativeMod100DriftSmoke.h"
#include "tests/NativeMaterialAudibilitySmoke.h"
#include "tests/NativeUtauIndependentSmoke.h"
#include "tests/ReferenceTuningLayersSmoke.h"
#include "tests/ScoreBaselineSmoke.h"
#include "tests/RenderKeySmoke.h"
#include "tests/Mld5FormantProbe.h"
#include "tests/Mld5OriginalAnalysisSmoke.h"
#include "tests/Mld5SampledElementSmoke.h"
#include "tests/Mld5SampledJoinSmoke.h"
#include "tests/Mld5SampledCrossRateSmoke.h"
#include "tests/EditingMixAudioSmoke.h"
#include "tests/RoundTripProbe.h"
#include "tests/NativeMaterialRecommendationSmoke.h"
#include "tests/NativeMusicalSourceCapabilitySmoke.h"
#include "tests/NativeModulationResolvedSmoke.h"
#include "tests/NativeSourceSustainSmoke.h"
#include "tests/NativeUnregisteredManualSmoke.h"
#include "tests/NativeAssetTransitionDisplaySmoke.h"
#include "tests/NativeLogicalTransitionNameSmoke.h"
#include "tests/NativeAssemblySupportClockSmoke.h"
#include "tests/NativePreparationCacheSmoke.h"
#include "tests/NativeMaterialPitchCompatibilitySmoke.h"
#include "tests/NativeFinalPitchEditingSmoke.h"
#include "tests/NativePitchEditingPerformance.h"
#include "tests/NativeNoteDragPerformance.h"
#include "tests/PitchCurveNaturalLocalSmoke.h"
#include "tests/PitchOverlaySharingSmoke.h"
#include "tests/TrackMeterRefreshSmoke.h"
#include "tests/CandidateNoteRowSmoke.h"
#include "tests/NativeMld5VirtualOwnerMixSmoke.h"
#include "newtests/NativeAutoGlidePitchGuardSmoke.h"
#include "newtests/NativeAutomaticBodyDwellSmoke.h"
#include "newtests/NativeVirtualGeneratePitchSmoke.h"
#include "NativeAutoMaterialProjectBuilder.h"
#include "tests/NativeAutoMaterialMultitrackSmoke.h"
#include "tests/NativeMaterialAnalysisRegistrationSmoke.h"
#include "tests/NativeDatasetLosslessSmoke.h"
#include "tests/NativeContextMaterialViewsSmoke.h"
#include "tests/NativeAutoMaterialPlanSmoke.h"
#include "tests/NativeAutoMaterialApplySmoke.h"
#include "tests/NativeCvvcInteriorTransitionSmoke.h"
#include "tests/NativeAutoMaterialSelectionReplay.h"
#include "tests/NativeAutoMaterialIndexSmoke.h"
#include "tests/NativeAutoMaterialLowResourceSmoke.h"
#include "tests/NativeAutoMaterialPitchModesSmoke.h"
#include "tests/NativeDatasetPhysicalProjectionSmoke.h"
#include "tests/NativeDatasetStandaloneConsonantSmoke.h"
#include "tests/OttoMaterialBatchSmoke.h"
#include "tests/UstxPitchCornersSmoke.h"
#include "tests/MaterialCatalogResolutionSessionSmoke.h"
#include "tests/CvvcPositionSmoke.h"
#include "tests/MelodyneWorkflowSmoke.h"
#include "tests/NativeNonlinearTimingSmoke.h"
#include "tests/MaterialSourceAnalysisCacheSmoke.h"
#include "tests/MaterialModelIdentitySmoke.h"
#include "tests/MaterialLibraryFlowSmoke.h"
#include "tests/NativeOnlyCompatibilitySmoke.h"
#include "tests/NativeAutomaticMaterialQualitySmoke.h"
#include <iostream>

namespace hachi
{
std::optional<int> runNativeAutoMaterialDiagnostic(const juce::StringArray& arguments)
{
    if(arguments.isEmpty())return {};
    if(arguments[0]=="--smoke-material-library-flow"){
        if(arguments.size()<3)return 4;
        return runMaterialLibraryFlowSmoke(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()))?0:4;
    }
    if(arguments[0]=="--smoke-native-auto-material"){
        if(arguments.size()<2)return 4;
        const juce::File out(arguments[1].unquoted());
        if(out.exists()||out.createDirectory().failed())return 4;
        const bool planned=runNativeAutoMaterialPlanSmoke(out.getChildFile("plan"));
        const bool applied=runNativeAutoMaterialApplySmoke(out.getChildFile("apply"));
        if(!planned||!applied)return 4;
        if(arguments.size()==2)return 0;
        return checkOptionalMaterialBank(out,juce::File(arguments[2].unquoted()))?0:4;
    }
    if(arguments[0]=="--smoke-material-source-cache")
    {
        if(arguments.size()<2)return 4;
        const juce::File output(arguments[1].unquoted());
        if(output.exists()||output.createDirectory().failed())return 4;
        const bool identity=runMaterialModelIdentitySmoke(output);
        const bool embedded=runMaterialSourceAnalysisCacheSmoke(output);
        return identity&&embedded?0:4;
    }
    if(arguments[0]=="--preview-japanese-batch")
    {
        // A review file, not publication authority. Same inference and skipped-phone
        // checks as the editor. Keep per-recording errors alongside successful takes.
        if(arguments.size()<4){std::cerr<<"Required: INPUT.tsv JAPANESE_MODELS NEW_REPORT.json\n";return 4;}
        const juce::File input(arguments[1].unquoted()),models(arguments[2].unquoted()),report(arguments[3].unquoted());
        if(!input.existsAsFile()||input.getSize()>4*1024*1024||!models.isDirectory()||report.exists()||!report.hasFileExtension("json"))return 4;
        const auto checkpoints=report.getSiblingFile(report.getFileName()+".partial");
        if(checkpoints.createDirectory().failed())return 4;
        juce::String signature="ja-batch-preview-v1";
        auto resources=models.findChildFiles(juce::File::findFiles,true,"*.onnx;*.json;*.txt;*.data");
        std::sort(resources.begin(),resources.end());
        for(const auto& file:resources)signature+="\n"+file.getRelativePathFrom(models)+":"+juce::SHA256(file).toHexString();
        juce::Array<juce::var> results;int failed=0;
        for(const auto& raw:juce::StringArray::fromLines(input.loadFileAsString()))
        {
            if(raw.trim().isEmpty())continue;
            const auto path=raw.upToFirstOccurrenceOf("\t",false,false).trim();
            if(!juce::File::isAbsolutePath(path)||results.size()>=1024){std::cerr<<"Invalid recording path or too many entries\n";return 4;}
            auto tokens=juce::StringArray::fromTokens(raw.fromFirstOccurrenceOf("\t",false,false)," \t","");tokens.removeEmptyStrings();
            using JA=JapaneseAutoAnnotation;JA::Result data;juce::String error;
            const auto mode=tokens.isEmpty()?JA::InferenceMode::recognizeAndAlign:JA::InferenceMode::alignOnly;
            const juce::File audio(path);const auto sha=juce::SHA256(audio).toHexString();
            const auto identity=signature+"\n"+raw+"\n"+sha;
            const auto key=juce::SHA256(identity.toRawUTF8(),identity.getNumBytesAsUTF8()).toHexString();
            const auto checkpoint=checkpoints.getChildFile(key+".json");
            if(audio.existsAsFile()&&checkpoint.existsAsFile()&&checkpoint.getSize()<2*1024*1024)
            {
                const auto prior=juce::JSON::parse(checkpoint);
                if(prior.isObject()&&prior["inputKey"].toString()==key&&prior["file"].toString()==path&&prior["sha"].toString()==sha&&bool(prior["ready"]))
                {results.add(prior);std::cout<<results.size()<<" resumed "<<audio.getFileName()<<std::endl;continue;}
            }
            backend::OrtExecutionConfig execution;execution.requested=backend::InferenceBackend::cpu;execution.intraOpThreads=4;
            const bool ok=JA::infer(audio,models,execution,mode,tokens,data,error,{},{},[&](const auto& partial){data=partial;});
            juce::var entry(new juce::DynamicObject());auto& o=*entry.getDynamicObject();
            o.setProperty("inputKey",key);
            o.setProperty("file",path);o.setProperty("sha",data.sourceFingerprint);o.setProperty("model",data.alignment.modelFingerprint);
            o.setProperty("syllables",data.normalizedSyllables.joinIntoString(" "));o.setProperty("recognized",data.recognizedTokens.joinIntoString(" "));
            o.setProperty("ready",ok&&data.ready);o.setProperty("error",error);juce::Array<juce::var> spans;
            for(const auto& ph:data.alignment.phones)spans.add(juce::Array<juce::var>{ph.phone,ph.startSeconds,ph.endSeconds,ph.cosineAgreement});
            o.setProperty("spans",spans);juce::Array<juce::var> sizes;
            for(const auto& s:data.sequence.syllables)sizes.add(s.phoneCount);
            o.setProperty("sizes",sizes);results.add(entry);if(!ok||!data.ready)++failed;
            if(!checkpoint.replaceWithText(juce::JSON::toString(entry)))return 4;
            std::cout<<results.size()<<" "<<juce::File(path).getFileName()<<" "<<error<<std::endl;
        }
        if(results.isEmpty()||report.exists()||!report.replaceWithText(juce::JSON::toString(results)))return 4;
        return failed?4:0;
    }
    if(arguments[0]=="--smoke-native-body-pitch-calibration")
    {if(arguments.size()<2)return 4;return runNativeBodyPitchCalibrationSmoke(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-native-articulation-budget")
    {if(arguments.size()<2)return 4;return runNativeArticulationBudgetSmoke(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--audit-native-vc-routes")
    {
        if(arguments.size()<3){std::cerr<<"Expected --audit-native-vc-routes PROJECT OUT.json\n";return 4;}
        ProjectModel model;juce::String error;
        if(!model.load(juce::File(arguments[1].unquoted()),error)){std::cerr<<error;return 4;}
        const auto audit=auditNativeAutomaticMaterialEdges(model.snapshot());
        auto* out=new juce::DynamicObject;
        const juce::var result(out);
        out->setProperty("tracks",juce::int64(audit.tracks));
        out->setProperty("ordinaryNotes",juce::int64(audit.notes));
        out->setProperty("realVcEdges",juce::int64(audit.bridged));
        out->setProperty("containedVcEdges",juce::int64(audit.containedBridges));
        out->setProperty("physicalContinuityEdges",juce::int64(audit.continuous));
        out->setProperty("pureVowelExceptions",juce::int64(audit.pureVowelExceptions));
        out->setProperty("missing",juce::int64(audit.missing));
        out->setProperty("unbridgedOrInvalid",juce::int64(audit.unbridged));
        juce::Array<juce::var> why;for(const auto& line:audit.diagnostics)why.add(line);
        out->setProperty("diagnostics",juce::var(why));
        const juce::File destination(arguments[2].unquoted());
        if(!destination.replaceWithText(juce::JSON::toString(result,true)))
        {std::cerr<<"Cannot write VC route audit: "<<destination.getFullPathName()<<std::endl;return 4;}
        std::cout<<"realVC="<<audit.bridged<<" containedVC="<<audit.containedBridges<<" continuous="<<audit.continuous
            <<" unbridged="<<audit.unbridged<<std::endl;
        return 0;
    }
    if (arguments[0] == "--assemble-native-verified-lane")
    {
        const auto fail = [](const juce::String& why) { std::cerr << why << std::endl; return 4; };
        if (arguments.size() < 4 || arguments[3].unquoted().isEmpty())
            return fail("Required: FULL_PROJECT SINGLE_LANE_PROJECT NEW_PROJECT");
        const juce::File input(arguments[1].unquoted()), laneFile(arguments[2].unquoted()), output(arguments[3].unquoted());
        if (output.exists() || output == input || output == laneFile) return fail("A new output path is required");
        const auto inputSha = juce::SHA256(input).toHexString();
        const auto laneSha = juce::SHA256(laneFile).toHexString();
        ProjectModel original, donor;
        juce::String error;
        if (!original.load(input, error) || !donor.load(laneFile, error)) return fail(error);
        auto data = original.snapshot();
        auto lane = donor.snapshot();
        if (lane.tracks.size() != 1 || lane.tracks.front().scoreReferenceOnly) return fail("Expected one tuning lane");
        const auto& candidate = lane.tracks.front();
        const auto slot = std::find_if(data.tracks.begin(), data.tracks.end(), [&](const auto& track)
            { return track.id == candidate.id && !track.scoreReferenceOnly; });
        if (slot == data.tracks.end() || slot->pitchAlgorithm != candidate.pitchAlgorithm
            || slot->renderOrder != candidate.renderOrder || candidate.referenceTrackId.isNotEmpty())
            return fail("Lane identity, renderer or reference pairing differs");
        const auto ids = [](const TrackData& track, bool ordinaryOnly)
        {
            std::set<juce::String> result;
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (!ordinaryOnly || note.pronunciationKind != PronunciationKind::transition) result.insert(note.id);
            return result;
        };
        if (ids(*slot, true) != ids(candidate, true)) return fail("Ordinary note identities differ");
        const auto oldAudit = auditNativeAutomaticMaterialEdges(data);
        const auto oldIds = ids(*slot, false);
        const auto owns = [&](const auto& id) { return oldIds.count(id) != 0; };
        for (const auto& edge : data.nativeConnections)
            if (owns(edge.leftNoteId) != owns(edge.rightNoteId)) return fail("Cross-lane connection");
        for (const auto& edge : data.logicalTransitions)
            if (owns(edge.evidence.frontNoteId) != owns(edge.evidence.backNoteId)) return fail("Cross-lane logical transition");
        std::erase_if(data.nativeConnections, [&](const auto& edge) { return owns(edge.leftNoteId); });
        std::erase_if(data.logicalTransitions, [&](const auto& edge) { return owns(edge.evidence.frontNoteId); });
        std::erase_if(data.nativeVirtualGroups, [&](const auto& group) { return group.trackId == slot->id; });
        std::erase_if(data.consonantMerges, [&](const auto& archive) { return archive.trackId == slot->id; });
        const auto index = static_cast<int>(slot - data.tracks.begin());
        auto trackMetadata = *slot;
        trackMetadata.clips.clear();
        if (!NativeAutoMaterialProjectBuilder::mergeTrackResult(data, index, std::move(lane), error)) return fail(error);
        trackMetadata.clips = std::move(data.tracks[std::size_t(index)].clips);
        data.tracks[std::size_t(index)] = std::move(trackMetadata);
        const auto routesMatch = [&](const auto& a)
        {
            auto oldDiagnostics = oldAudit.diagnostics;
            auto newDiagnostics = a.diagnostics;
            oldDiagnostics.sort(true);
            newDiagnostics.sort(true);
            return a.bridged == oldAudit.bridged && a.containedBridges == oldAudit.containedBridges
                && a.continuous == oldAudit.continuous && a.unbridged == oldAudit.unbridged
                && a.notes == oldAudit.notes && a.missing == oldAudit.missing && oldDiagnostics == newDiagnostics;
        };
        if (!routesMatch(auditNativeAutomaticMaterialEdges(data))) return fail("The combined lane changed route coverage");
        ProjectModel combined;
        combined.resetDocument(std::move(data));
        const auto proof = ProjectModel::canonicalStateFingerprint(combined.snapshot());
        if (juce::SHA256(input).toHexString() != inputSha || juce::SHA256(laneFile).toHexString() != laneSha)
            return fail("An input changed during assembly");
        if (!combined.save(output, error)) return fail(error);
        ProjectModel cold;
        if (!cold.load(output, error)) return fail(error);
        const auto reopened = cold.snapshot();
        if (ProjectModel::canonicalStateFingerprint(reopened) != proof || !routesMatch(auditNativeAutomaticMaterialEdges(reopened)))
            return fail("Cold assembly differs from the validated project");
        std::cout << "cold_verified=1|tracks=" << reopened.tracks.size() << "|realVC=" << oldAudit.bridged
            << "|unbridged=" << oldAudit.unbridged << "|outputSHA256=" << juce::SHA256(output).toHexString() << std::endl;
        return 0;
    }
    if(arguments[0]=="--probe-native-vc-alternatives")
    {
        if (arguments.size() < 6)
        {
            std::cerr << "Expected --probe-native-vc-alternatives PROJECT LIBRARY TRACK LEFT_ID RIGHT_ID\n";
            return 4;
        }
        ProjectModel model;
        juce::String error;
        if (!model.load(juce::File(arguments[1].unquoted()), error)) { std::cerr << error; return 4; }
        const auto data = model.snapshot();
        const auto trackName = arguments[3].unquoted();
        const auto leftId = arguments[4].unquoted(), rightId = arguments[5].unquoted();
        const auto input = juce::File(arguments[1].unquoted());
        const auto writeIndex = arguments.indexOf("--write-repair");
        const bool includeOutgoing = arguments.contains("--include-outgoing");
        const bool reselectLeft = arguments.contains("--reselect-left");
        const bool listReceivers = arguments.contains("--list-receivers");
        const auto receiverIndex = arguments.indexOf("--receiver");
        ProjectModel::MaterialSourceChoice receiver;
        if (receiverIndex >= 0)
        {
            if (receiverIndex + 4 >= arguments.size())
            {
                std::cerr << "Required after --receiver: WAV AUDIO_ID REGION_ID ALIAS\n";
                return 4;
            }
            receiver.noteId = rightId;
            receiver.audio = juce::File(arguments[receiverIndex + 1].unquoted());
            receiver.audioId = arguments[receiverIndex + 2].unquoted();
            receiver.regionId = arguments[receiverIndex + 3].unquoted();
            receiver.alias = arguments[receiverIndex + 4].unquoted();
            if (!receiver.audio.existsAsFile() || receiver.audioId.isEmpty()
                || receiver.regionId.isEmpty() || receiver.alias.isEmpty()) return 4;
        }
        juce::File destination;
        if (writeIndex >= 0)
        {
            if (!includeOutgoing || writeIndex + 1 >= arguments.size()) return 4;
            destination = juce::File(arguments[writeIndex + 1].unquoted());
            if (destination == input || destination.exists()) return 4;
        }
        const bool replaceExisting = arguments.contains("--replace-existing-vc");
        const bool keepExistingRoute = arguments.contains("--keep-existing-vc-route");
        if (keepExistingRoute && !replaceExisting) return 4;
        const auto leftFromIndex = arguments.indexOf("--left-from");
        if (replaceExisting && (writeIndex < 0 || !reselectLeft || leftFromIndex < 0 || receiverIndex < 0))
        { std::cerr << "--replace-existing-vc requires explicit left and right source identities and a new output\n"; return 4; }
        ProjectModel::MaterialSourceChoice leftSource;
        std::optional<ClipData> incomingClock;
        const bool useDonorClock=arguments.contains("--retain-route-donor-clock");
        if(useDonorClock && (!keepExistingRoute || leftFromIndex<0))return 4;
        if (leftFromIndex >= 0)
        {
            if (!reselectLeft || (writeIndex >= 0 && !replaceExisting) || leftFromIndex + 2 >= arguments.size())
            { std::cerr << "--left-from DONOR_HJPX NOTE_ID requires --reselect-left and either read-only or --replace-existing-vc\n"; return 4; }
            ProjectModel donor;
            if (!donor.load(juce::File(arguments[leftFromIndex+1].unquoted()), error))
            { std::cerr << error; return 4; }
            const auto donorId=arguments[leftFromIndex+2].unquoted();
            const auto donorData=donor.snapshot();
            if(useDonorClock){
                juce::String bridge;
                for(const auto& g:donorData.nativeVirtualGroups)if(g.enabled)for(size_t i=2;i<g.orderedNoteIds.size();++i)if(g.orderedNoteIds[i]==donorId){if(bridge.isNotEmpty())return 4;bridge=g.orderedNoteIds[i-1];}
                for(const auto& t:donorData.tracks)for(const auto& c:t.clips)if(c.parts.empty()&&c.notes.size()==1&&c.notes.front().id==bridge&&c.notes.front().pronunciationKind==PronunciationKind::transition){if(incomingClock)return 4;incomingClock=c;}
                if(!incomingClock)return 4;
            }
            int matches=0;
            for (const auto& lane:donorData.tracks) if(!lane.scoreReferenceOnly)
                for (const auto& clip:lane.clips) for(const auto& note:clip.notes) if(note.id==donorId)
                {
                    ++matches;
                    const ClipData* owner=clip.parts.empty()?&clip:nullptr;
                    for(const auto& part:clip.parts)if(part.id==note.clipPartId)owner=&part;
                    if(!owner)continue;
                    leftSource.noteId=leftId;leftSource.audio=owner->sourceFile;
                    leftSource.audioId=note.materialAudioId;leftSource.regionId=note.materialRegionId;
                    leftSource.alias=note.materialBoundAlias;
                }
            if(matches!=1||!leftSource.audio.existsAsFile()||leftSource.audioId.isEmpty()
                ||leftSource.regionId.isEmpty()||leftSource.alias.isEmpty())
            { std::cerr<<"Donor note must have one exact material binding\n";return 4; }
        }
        const int tailIndex=arguments.indexOf("--trio-tail");
        ProjectModel::MaterialSourceChoice tail;
        if(tailIndex>=0){if(tailIndex+4>=arguments.size())return 4;
            tail.audio=juce::File(arguments[tailIndex+1].unquoted());tail.audioId=arguments[tailIndex+2].unquoted();
            tail.regionId=arguments[tailIndex+3].unquoted();tail.alias=arguments[tailIndex+4].unquoted();
            if(!tail.audio.existsAsFile()||tail.audioId.isEmpty()||tail.regionId.isEmpty()||tail.alias.isEmpty())return 4;}
        if (!repairNativeVcEdge(model, data, juce::File(arguments[2].unquoted()), trackName,
            leftId, rightId, includeOutgoing, reselectLeft, writeIndex >= 0, std::cout,
            listReceivers, receiverIndex >= 0 ? &receiver : nullptr, leftFromIndex >= 0 ? &leftSource : nullptr, replaceExisting, keepExistingRoute, tailIndex>=0 ? &tail : nullptr, incomingClock ? &*incomingClock : nullptr)) return 4;
        if (writeIndex < 0) return 0;
        const auto after = auditNativeAutomaticMaterialEdges(model.snapshot());
        if (!model.save(destination, error)) { std::cerr << error; return 4; }
        ProjectModel cold;
        if (!cold.load(destination, error) || auditNativeAutomaticMaterialEdges(cold.snapshot()).diagnostics != after.diagnostics)
        { std::cerr << "Cold repair validation failed: " << error; return 4; }
        std::cout << "verified_repaired_edge=" << leftId << " -> " << rightId << '|'
            << "realVC=" << after.bridged << "|unbridged=" << after.unbridged << std::endl;
        return 0;
    }
    if(arguments[0]=="--audit-native-articulation")
    {
        if(arguments.size()<3)return 4;ProjectModel model;juce::String error;
        if(!model.load(juce::File(arguments[1].unquoted()),error)){std::cerr<<error;return 4;}
        const auto audit=auditNativeTargetArticulation(model.snapshot());
        if(!juce::File(arguments[2].unquoted()).replaceWithText(juce::JSON::toString(audit,true)))return 4;
        std::cout<<"bound="<<audit.getProperty("boundNotes",0).toString()<<" missing="<<audit.getProperty("missingNotes",0).toString()
            <<" shortV="<<audit.getProperty("shortVGeometryNotes",0).toString()<<" shortDominantV="<<audit.getProperty("shortDominantOwnVNotes",0).toString()<<std::endl;
        return 0;
    }
    if(arguments[0]=="--smoke-native-utau-independent")
    {if(arguments.size()<2)return 4;return runNativeUtauIndependentSmoke(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-reference-tuning-layers")
    {if(arguments.size()<2)return 4;return runReferenceTuningLayersSmoke(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-score-baseline")
    {if(arguments.size()<2)return 4;return runScoreBaselineSmoke(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-editing-mix-audio")
    {if(arguments.size()<2)return 4;return tests::smokeEditingMixAudio(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-mld5-sampled-cross-rate")
    {if(arguments.size()<3)return 4;return tests::smokeMld5SampledCrossRate(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-mld5-sampled-join")
    {if(arguments.size()<3)return 4;return tests::smokeMld5SampledJoin(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-mld5-sampled-element")
    {
        if(arguments.size()<3)return 4;
        const auto cold=arguments.size()>3?arguments[3].unquoted().trim():juce::String{};
        return tests::smokeMld5SampledElement(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),
            cold.isNotEmpty()?juce::File(cold):juce::File{})?0:4;
    }
    if(arguments[0]=="--smoke-mld5-original-analysis")
    {if(arguments.size()<3)return 4;return tests::smokeMld5OriginalAnalysis(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()))?0:4;}
    if(arguments[0]=="--probe-mld5-formants")
    {if(arguments.size()<2)return 4;return tests::probeMld5Formants(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--probe-roundtrip")
    {if(arguments.size()<2)return 4;return runRoundTripProbe(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-render-key")
    {if(arguments.size()<2)return 4;return runRenderKeySmoke(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--smoke-native-material-audibility")
    {if(arguments.size()<2)return 4;return runNativeMaterialAudibilitySmoke(juce::File(arguments[1].unquoted()))?0:4;}
    if(arguments[0]=="--copy-native-half-body-residual")
    {
        int argc=arguments.size();while(argc>0&&arguments[argc-1].trim().isEmpty())--argc;
        if(argc!=4){std::cerr<<"Required: SOURCE_HJPX NEW_HJPX NOTE_ID\n";return 4;}
        const juce::File src(arguments[1].unquoted()),dst(arguments[2].unquoted());
        if(!src.existsAsFile()||dst.exists()||src==dst)return 4;
        const auto id=arguments[3].unquoted(),sha=juce::SHA256(src).toHexString();
        const auto digest=[](const ProjectModel& m){return ProjectModel::canonicalStateFingerprint(m.snapshot());};
        ProjectModel m;juce::String why;
        if(!m.load(src,why))return 4;
        auto expected=m.snapshot();const auto before=ProjectModel::canonicalStateFingerprint(expected);const auto rev=m.revisionNumber();
        size_t count=0;for(auto& t:expected.tracks)for(auto& c:t.clips)for(auto& n:c.notes)if(n.id==id){++count;n.bodyResidualScale=.5f;}
        if(count!=1)return 4;
        const auto expectedAfter=ProjectModel::canonicalStateFingerprint(expected);expected=ProjectData{};
        if(!m.setNoteBodyResidualScale(id,.5f,why)||m.revisionNumber()!=rev+1){std::cerr<<"Edit refused or unchanged: "<<why;return 4;}
        const auto after=digest(m);
        if(after!=expectedAfter){std::cerr<<"Unexpected collateral project change";return 4;}
        // Reapplying the same scalar must not consume another undo step.
        if(!m.setNoteBodyResidualScale(id,.5f,why)||m.revisionNumber()!=rev+1||digest(m)!=after)return 4;
        if(before==after||!m.undo()||digest(m)!=before||!m.redo()||digest(m)!=after){std::cerr<<"Undo/redo mismatch";return 4;}
        if(!m.save(dst,why)){std::cerr<<why;return 4;}
        ProjectModel cold;if(!cold.load(dst,why)||digest(cold)!=after||juce::SHA256(src).toHexString()!=sha){std::cerr<<"Cold verification failed: "<<why;return 4;}
        std::cout<<"verified_half_body="<<id<<"|singleUndo=1|coldVerified=1|sourceUnchanged=1"<<std::endl;return 0;
    }
    if(arguments[0]=="--apply-native-slow-drift-policy")
    {
        // Reapplies the MLD5/Melodyne slow-drift default (100%) to a saved
        // project through the SAME authority the F2 drift gesture uses: one
        // undo step, no source/clock/curve rewrite. Writes a NEW file and
        // proves nothing else changed.
        if(arguments.size()<4){std::cerr<<"Required: SOURCE_HJPX NEW_HJPX DRIFT(0..2)\n";return 4;}
        const juce::File source(arguments[1].unquoted()), destination(arguments[2].unquoted());
        const auto drift=arguments[3].getFloatValue();
        if(!source.existsAsFile()||destination.exists()||source==destination)
        {std::cerr<<"Refusing missing source or existing destination\n";return 4;}
        if(!std::isfinite(drift)||drift<0.f||drift>2.f){std::cerr<<"Drift must be 0..2\n";return 4;}
        const auto sourceSHA=juce::SHA256(source).toHexString();
        ProjectModel model;juce::String error;
        if(!model.load(source,error)){std::cerr<<"Load failed: "<<error<<'\n';return 4;}
        if(error.isNotEmpty())std::cout<<"load_note="<<error<<'\n';
        const auto before=model.snapshot();
        const auto beforeFingerprint=ProjectModel::canonicalStateFingerprint(before);
        std::vector<juce::String> ids;int already=0;
        for(const auto& track:before.tracks)for(const auto& clip:track.clips)for(const auto& note:clip.notes)
        {
            if(note.pronunciationKind!=PronunciationKind::normal)continue;
            if(note.modulation<=1.0e-4f)continue; // an explicit flat-note edit
            if(std::abs(note.drift-drift)<=1.0e-6f){++already;continue;}
            ids.push_back(note.id);
        }
        if(!ids.empty()&&!model.setNotesDrift(ids,drift,model.revisionNumber(),error))
        {std::cerr<<"Drift policy refused: "<<error<<'\n';return 4;}
        const auto after=model.snapshot();
        int applied=0,stillDifferent=0;
        for(const auto& track:after.tracks)for(const auto& clip:track.clips)for(const auto& note:clip.notes)
        {
            if(note.pronunciationKind!=PronunciationKind::normal)continue;
            if(note.modulation<=1.0e-4f)continue;
            if(std::abs(note.drift-drift)<=1.0e-6f)++applied;else ++stillDifferent;
        }
        if(stillDifferent!=0){std::cerr<<"Some ordinary notes kept a different drift\n";return 4;}
        // Audio/curve payload identity: only the drift factor may differ.
        std::size_t compared=0,differing=0;
        for(std::size_t t=0;t<before.tracks.size()&&t<after.tracks.size();++t)
            for(std::size_t c=0;c<before.tracks[t].clips.size()&&c<after.tracks[t].clips.size();++c)
                for(std::size_t n=0;n<before.tracks[t].clips[c].notes.size()&&n<after.tracks[t].clips[c].notes.size();++n)
                {
                    const auto& a=before.tracks[t].clips[c].notes[n];const auto& b=after.tracks[t].clips[c].notes[n];
                    ++compared;
                    if(a.id!=b.id||a.label!=b.label||a.midiNote!=b.midiNote||a.sourceMidiCenter!=b.sourceMidiCenter
                        ||a.startSeconds!=b.startSeconds||a.durationSeconds!=b.durationSeconds||a.modulation!=b.modulation
                        ||a.contour.size()!=b.contour.size()||a.pitchControlPoints.size()!=b.pitchControlPoints.size()
                        ||a.materialAudioId!=b.materialAudioId||a.materialRegionId!=b.materialRegionId)++differing;
                }
        if(before.nativeVirtualGroups.size()!=after.nativeVirtualGroups.size()
            ||before.nativeConnections.size()!=after.nativeConnections.size()||differing!=0)
        {std::cerr<<"Policy change touched data beyond drift\n";return 4;}
        if(!model.save(destination,error)){std::cerr<<error<<'\n';return 4;}
        ProjectModel cold;juce::String coldError;
        if(!cold.load(destination,coldError)){std::cerr<<"Cold reopen failed: "<<coldError<<'\n';return 4;}
        int coldApplied=0;
        for(const auto& track:cold.snapshot().tracks)for(const auto& clip:track.clips)for(const auto& note:clip.notes)
            if(note.pronunciationKind==PronunciationKind::normal&&note.modulation>1.0e-4f
                &&std::abs(note.drift-drift)<=1.0e-6f)++coldApplied;
        std::cout<<"saved="<<destination.getFullPathName()<<"\nsource_sha_unchanged="
            <<(juce::SHA256(source).toHexString()==sourceSHA?1:0)
            <<"\nnotes_with_policy_drift="<<applied<<"|already="<<already<<"|notes_compared="<<compared
            <<"|cold_reopen_applied="<<coldApplied
            <<"|drift="<<juce::String(drift,4)<<"\n";
        return juce::SHA256(source).toHexString()==sourceSHA&&coldApplied==applied?0:4;
    }
    if(arguments[0]=="--profile-native-score-import")
    {
        auto count=arguments.size();
        while(count>2&&arguments[count-1].unquoted().trim().isEmpty())--count;
        if(count!=2){std::cerr<<"Required: SCORE_UST_OR_USTX\n";return 4;}
        const juce::File source(arguments[1].unquoted());
        if(!source.existsAsFile()||!source.hasFileExtension("ust;ustx"))return 4;
        const auto sha=juce::SHA256(source).toHexString();
        std::vector<double> times;
        for(int i=0;i<5;++i)
        {
            ProjectModel model;juce::String error;juce::StringArray warnings;
            const auto start=juce::Time::getMillisecondCounterHiRes();
            const bool loaded=model.addUstFile(source,error,warnings,ProjectModel::UstImportMode::replaceProject,nullptr,0,TrackType::hachi);
            const auto elapsed=juce::Time::getMillisecondCounterHiRes()-start;
            if(!loaded){std::cerr<<error<<'\n';return 4;}
            const auto data=model.snapshot();std::size_t notes=0;
            for(const auto& t:data.tracks)for(const auto& c:t.clips)notes+=c.notes.size();
            if(notes==0)return 4;
            times.push_back(elapsed);
            std::cout<<"import_ms="<<elapsed<<"|tracks="<<data.tracks.size()<<"|notes="<<notes<<"|warnings="<<warnings.size()<<'\n';
        }
        const auto first=times.front();
        std::sort(times.begin()+1,times.end());
        const auto unchanged=juce::SHA256(source).toHexString()==sha;
        std::cout<<"first_ms="<<first<<"|repeat_median_ms="<<(times[2]+times[3])*.5<<"|repeat_min_ms="<<times[1]
            <<"|repeat_max_ms="<<times[4]<<"|source_unchanged="<<unchanged<<'\n';
        return unchanged?0:4;
    }
    if(arguments[0]=="--profile-native-note-drag")
    {
        // Task card 2 of the perf audit: the note move/resize drag path, which
        // --profile-native-pitch-editing does not cover.
        if(arguments.size()<3){std::cerr<<"Required: PROJECT_HJPX OUTPUT [--native-peer]\n";return 4;}
        int frames=0;
        for(int i=3;i<arguments.size();++i)
            if(arguments[i].startsWith("--frames="))frames=arguments[i].fromFirstOccurrenceOf("=",false,false).getIntValue();
        return runNativeNoteDragPerformance(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),
            arguments.contains("--native-peer"),arguments.contains("--plain-paint"),frames)?0:4;
    }
    if(arguments[0]=="--profile-native-pitch-editing")
    {
        if(arguments.size()<3){std::cerr<<"Required: PROJECT_HJPX OUTPUT [--check-budget]\n";return 4;}
        return runNativePitchEditingPerformance(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),arguments.contains("--check-budget"),arguments.contains("--native-peer"),arguments.contains("--software-peer"),arguments.contains("--verify-visible"))?0:4;
    }
    if(const auto seam=runNativeSeamDiagnostic(arguments))return seam;
    if(!arguments.isEmpty()&&(arguments[0]=="--mld3-frontend-analyze"||arguments[0]=="--mld3-frontend-calibrate"||arguments[0]=="--mld3-frontend-rows"))
    {
        const auto frontend=backend::runMld3SourceFrontendAnalyze(arguments);
        if(frontend>=0)return frontend;
    }
    if(arguments[0]=="--smoke-native-hnsep-default")
    {
        if(arguments.size()<2)return 4;
        const bool ok=runNativeHnsepDefaultSmoke(juce::File(arguments[1].unquoted()),arguments.size()>2?juce::File(arguments[2].unquoted()):juce::File{});
        std::cout<<"hnsep-default="<<ok<<std::endl;return ok?0:4;
    }
    if(arguments[0]=="--finalize-native-auto-material-variant")
    {
        if(arguments.size()<4){std::cerr<<"Required: VERIFIED_SOURCE_STAGE MODE(utau|source-mod100) OUTPUT_HJPX\n";return 4;}
        const auto key=arguments[2].unquoted();
        if(key!="utau"&&key!="source-mod100"&&key!="source-modulation100"&&key!="source-body-centered"){std::cerr<<"Unknown pitch mode\n";return 4;}
        NativeAutoMaterialPitchModes::Report report;juce::String error;
        const auto mode=key=="utau"?NativeAutoMaterialPitchModes::Mode::importedUtauTarget:
            key=="source-body-centered"?NativeAutoMaterialPitchModes::Mode::sourceBodyCenteredTrend:
            key=="source-modulation100"?NativeAutoMaterialPitchModes::Mode::sourceModulation100:NativeAutoMaterialPitchModes::Mode::sourceTrendMod100;
        const bool ok=NativeAutoMaterialPitchModes::replayFile(juce::File(arguments[1].unquoted()),mode,juce::File(arguments[3].unquoted()),report,error);
        std::cout<<"finalized="<<ok<<"|activeCurves="<<report.activeCurves<<"|virtualCurves="<<report.virtualCurves<<"|outsideError="<<report.maximumOutsideGlideErrorCents<<"|sourceError="<<report.maximumSourceTargetErrorCents<<std::endl;
        for(const auto& warning:report.warnings)std::cout<<"pitch_warning="<<warning<<std::endl;
        if(!ok)std::cerr<<error<<std::endl;return ok?0:4;
    }
    if(arguments[0]=="--audit-native-auto-pitch")
    {
        if(arguments.size()<4){std::cerr<<"Required: PROJECT ABSOLUTE_SECONDS OUTPUT_JSON\n";return 4;}
        juce::String error;const bool ok=NativeAutoMaterialPitchModes::diagnose(juce::File(arguments[1].unquoted()),arguments[2].getDoubleValue(),juce::File(arguments[3].unquoted()),error);
        if(!ok)std::cerr<<error<<std::endl;return ok?0:4;
    }
    if(arguments[0]=="--reissue-native-material-library-receipt")
    {
        if(arguments.size()<5){std::cerr<<"Required: OLD_RECEIPT EXACT_BEFORE_OTTO CURRENT_BANK NEW_RECEIPT\n";return 4;}
        juce::String error;const bool ok=NativeAutoMaterialProjectBuilder::reissuePreparedLibraryReceipt(juce::File(arguments[1].unquoted()),
            juce::File(arguments[2].unquoted()),juce::File(arguments[3].unquoted()),juce::File(arguments[4].unquoted()),error);
        if(!ok)std::cerr<<error<<std::endl;else std::cout<<"new_library_receipt="<<arguments[4].unquoted()<<std::endl;
        return ok?0:4;
    }
    if(arguments[0]=="--register-material-analysis")
    {
        if(arguments.size()<2){std::cerr<<"Required: REGISTERED_BANK [REPORT_JSON] [--source-analysis-cache OWNED_CACHE_DIRECTORY]\n";return 4;}
        juce::File report,cache;
        for(int i=2;i<arguments.size();++i)
        {
            const auto option=arguments[i].unquoted().trim();if(option.isEmpty())continue;
            if(option=="--source-analysis-cache")
            {if(++i>=arguments.size()||arguments[i].unquoted().trim().isEmpty()){std::cerr<<"Missing owned cache directory\n";return 4;}cache=juce::File(arguments[i].unquoted());}
            else if(!option.startsWith("--")&&report==juce::File{})report=juce::File(option);
            else {std::cerr<<"Unknown registration analysis argument: "<<option<<std::endl;return 4;}
        }
        juce::String error;const bool ok=NativeAutoMaterialProjectBuilder::registerMaterialAnalysis(juce::File(arguments[1].unquoted()),
            backend::AnalysisService::configFromEnvironment(),report,error,[](const juce::String& message){std::cout<<message<<std::endl;},cache);
        if(!ok)std::cerr<<error<<std::endl;return ok?0:4;
    }
    if(arguments[0]=="--build-native-auto-material-variants"||arguments[0]=="--prepare-native-auto-material-library"||arguments[0]=="--build-native-compatible-variants")
    {
        if(arguments.size()<5){std::cerr<<"Required: SCORE.ustx STAGED_DATASET DICTIONARY OUTPUT_DIRECTORY\n";return 4;}
        NativeAutoMaterialProjectBuilder::Input input;input.score=juce::File(arguments[1].unquoted());
        input.datasetRoot=juce::File(arguments[2].unquoted());input.dictionary=juce::File(arguments[3].unquoted());
        input.outputDirectory=juce::File(arguments[4].unquoted());input.analysis=backend::AnalysisService::configFromEnvironment();
        input.prepareLibraryOnly=arguments[0]=="--prepare-native-auto-material-library";
        if(arguments[0]=="--build-native-compatible-variants")
        {
            if(arguments.size()<7){std::cerr<<"Required: SCORE DATASET DICTIONARY NEW_OUTPUT READ_ONLY_LIBRARY_RECEIPT VERIFIED_PITCH_CACHE\n";return 4;}
            input.readOnlyPreparedLibraryReceipt=juce::File(arguments[5].unquoted());input.verifiedPitchCacheDirectory=juce::File(arguments[6].unquoted());
        }
        const int optionStart=arguments[0]=="--build-native-compatible-variants"?7:5;
        bool allTracks=false;
        for(int i=optionStart;i<arguments.size();++i)
        {
            const auto option=arguments[i].unquoted().trim();
            if(option.isEmpty())continue; // JUCE/Windows may retain a final empty token
            if(option=="--all-tracks"){input.firstTrackOnly=false;allTracks=true;}
            else if(option=="--reuse-completed-tracks")input.reuseCompletedTracks=true;
            else if(option=="--no-automatic-continuity")input.automaticContinuity=false;
            else if(option=="--automatic-continuity")input.automaticContinuity=true;
            else if(option=="--strict-utau-selection")input.recoverAvailablePronunciations=false;
            else if(option=="--recover-available-pronunciations")input.recoverAvailablePronunciations=true;
            else if(option=="--retain-source-macro-drift"){input.bodyCenteredSourcePitch=false;input.retainSourceMacroDrift=true;}
            else if(option=="--source-modulation100"){input.bodyCenteredSourcePitch=false;input.retainSourceMacroDrift=false;}
            else if(option=="--preserve-source-expression"){input.bodyCenteredSourcePitch=true;input.retainSourceMacroDrift=false;}
            else if(option=="--glide-amplitude")            {
                if(++i>=arguments.size()){std::cerr<<"--glide-amplitude requires 0..100 percent\n";return 4;}
                const auto text=arguments[i].trim();
                if(text.isEmpty()||!text.containsOnly("0123456789.")){std::cerr<<"Invalid glide amplitude\n";return 4;}
                input.glideAmplitude=text.getDoubleValue()/100.;
                if(!std::isfinite(input.glideAmplitude)||input.glideAmplitude<0||input.glideAmplitude>1){std::cerr<<"Glide amplitude outside 0..100\n";return 4;}
            }
            else if(option=="--glide-seconds")
            {
                if(++i>=arguments.size()){std::cerr<<"--glide-seconds requires 0.002..30 seconds\n";return 4;}
                const auto text=arguments[i].unquoted().trim();
                if(text.isEmpty()||!text.containsOnly("0123456789.")||text.indexOfChar('.')!=text.lastIndexOfChar('.')){std::cerr<<"Invalid glide seconds\n";return 4;}
                input.glideSeconds=text.getDoubleValue();
                if(!std::isfinite(input.glideSeconds)||input.glideSeconds<.002||input.glideSeconds>30){std::cerr<<"Glide seconds outside 0.002..30\n";return 4;}
            }
            else if(option=="--mod-slope-limit")
            {
                if(++i>=arguments.size()){std::cerr<<"--mod-slope-limit requires semitones per second (0 disables)\n";return 4;}
                const auto text=arguments[i].trim();
                if(text.isEmpty()||!text.containsOnly("0123456789.")){std::cerr<<"Invalid modulation slope limit\n";return 4;}
                input.modulationSlopeLimitSemitonesPerSecond=text.getDoubleValue();
                if(!std::isfinite(input.modulationSlopeLimitSemitonesPerSecond)||input.modulationSlopeLimitSemitonesPerSecond<0
                    ||input.modulationSlopeLimitSemitonesPerSecond>200){std::cerr<<"Modulation slope limit outside 0..200 semitones/second\n";return 4;}
            }
            else if(option=="--prefer-smooth-material")input.preferSmoothMaterial=true;
            else if(option=="--pin-takes")
            {
                if(++i>=arguments.size()||input.pinnedTakes!=juce::File{}||!juce::File::isAbsolutePath(arguments[i].unquoted()))return 4;
                input.pinnedTakes=juce::File(arguments[i].unquoted());
            }
            else if(option=="--nonlinear-segment-stretch")input.nonlinearSegmentStretch=true;
            else if(option=="--analyse-and-cache"||option=="--register-analysis")input.analyseAndCache=true;
            else if(option=="--source-track-index")
            {
                if(++i>=arguments.size()||arguments[i].isEmpty()||arguments[i].length()>9||!arguments[i].containsOnly("0123456789"))
                {std::cerr<<"--source-track-index requires a zero-based imported lane index (including empty lanes)\n";return 4;}
                input.sourceTrackIndex=arguments[i].getIntValue();
            }
            else if(option=="--read-only-library-receipt"||option=="--verified-pitch-cache"||option=="--source-analysis-cache"||option=="--utau-reference-oto")
            {
                if(++i>=arguments.size()||arguments[i].unquoted().trim().isEmpty()){std::cerr<<"Missing path for "<<option<<std::endl;return 4;}
                if(option=="--read-only-library-receipt")input.readOnlyPreparedLibraryReceipt=juce::File(arguments[i].unquoted());
                else if(option=="--verified-pitch-cache")input.verifiedPitchCacheDirectory=juce::File(arguments[i].unquoted());
                else if(option=="--utau-reference-oto")input.utauReferenceOto=juce::File(arguments[i].unquoted());
                else input.sourceAnalysisCacheDirectory=juce::File(arguments[i].unquoted());
            }
            else {std::cerr<<"Unknown native producer option: "<<option<<std::endl;return 4;}
        }
        if(allTracks&&input.sourceTrackIndex>=0){std::cerr<<"Choose --all-tracks OR --source-track-index, not both\n";return 4;}
        if(input.reuseCompletedTracks&&!allTracks){std::cerr<<"--reuse-completed-tracks requires --all-tracks and this SAME stamped output directory\n";return 4;}
        NativeAutoMaterialProjectBuilder::Output output;juce::String error;
        const bool ok=NativeAutoMaterialProjectBuilder::build(input,output,error);
        if(ok)std::cout<<"utau_project="<<output.utauTargetProject.getFullPathName()<<"\nsource_project="<<output.sourceTrendProject.getFullPathName()<<"\nprepared_library_receipt="<<output.preparedLibraryReceipt.getFullPathName()<<std::endl;
        else std::cerr<<error<<std::endl;
        return ok?0:4;
    }
    if(arguments[0]=="--repair-native-project-sources")
    {
        if(arguments.size()<4){std::cerr<<"Required: SOURCE_HJPX NEW_HJPX MATERIAL_LIBRARY\n";return 4;}
        const juce::File source(arguments[1].unquoted()),destination(arguments[2].unquoted()),library(arguments[3].unquoted());
        if(destination.exists()){std::cerr<<"Refusing existing destination\n";return 4;}
        ProjectModel model;juce::String error;
        if(!model.load(source,error)){std::cerr<<error<<std::endl;return 4;}
        const auto manifest=library.getChildFile("otto.ini");
        if(!manifest.existsAsFile()){std::cerr<<"Missing material manifest: "<<manifest.getFullPathName()<<std::endl;return 4;}
        std::unordered_map<juce::String,juce::File> audioById;
        for(const auto& raw:juce::StringArray::fromLines(manifest.loadFileAsString()))
        {
            auto line=raw.trim();if(!line.startsWithChar('[')||!line.endsWithChar(']'))continue;
            line=line.substring(1,line.length()-1);const auto colon=line.indexOfChar(':');if(colon<=0)continue;
            const auto id=line.substring(0,colon);const auto relative=line.substring(colon+1);
            if(!audioById.count(id))audioById.emplace(id,library.getChildFile(relative));
        }
        auto data=model.snapshot();int repaired=0,missing=0,emptyOwners=0,emptyMaterialNotes=0;
        for(auto& track:data.tracks)for(auto& parent:track.clips)
        {
            auto repairNote=[&](NoteData& note,ClipData& owner)
            {
                if(owner.sourceFile.existsAsFile()||note.materialAudioId.isEmpty()){if(owner.sourceFile==juce::File{}&&note.materialAudioId.isEmpty())++emptyMaterialNotes;return;}
                ++emptyOwners;const auto found=audioById.find(note.materialAudioId);if(found==audioById.end()||!found->second.existsAsFile()){++missing;return;}
                owner.sourceFile=found->second;++repaired;
            };
            if(parent.parts.empty())for(auto& note:parent.notes)repairNote(note,parent);
            else for(auto& note:parent.notes)for(auto& part:parent.parts)if(part.id==note.clipPartId){repairNote(note,part);break;}
        }
        if(repaired==0){std::cerr<<"No source links repaired; emptyOwners="<<emptyOwners<<" emptyMaterialNotes="<<emptyMaterialNotes<<" missing="<<missing<<std::endl;return 4;}
        if(!model.replaceIfCurrent(std::move(data),model.documentIdentity(),model.revisionNumber())){std::cerr<<"Project changed while repairing\n";return 4;}
        if(!model.save(destination,error)){std::cerr<<error<<std::endl;return 4;}
        std::cout<<"repaired="<<repaired<<"|missing="<<missing<<"|output="<<destination.getFullPathName()<<std::endl;return 0;
    }
    if(arguments[0]=="--copy-native-project-mld5")
    {
        // Delivery-only renderer choice through the existing Model codec. No
        // material selection, pitch generation, audio processing or source IO writes.
        if(arguments.size()<3){std::cerr<<"Required: SOURCE_HJPX NEW_OUTPUT_HJPX\n";return 4;}
        const juce::File source(arguments[1].unquoted()),dest(arguments[2].unquoted());
        if(source==dest||dest.exists()){std::cerr<<"Refusing existing destination\n";return 4;}
        const auto sha=juce::SHA256(source).toHexString();ProjectModel original;juce::String error;
        if(!original.load(source,error)||error.isNotEmpty()){std::cerr<<error;return 4;}
        auto data=original.snapshot();const auto baseline=data;
        // Import the frozen score before writing anything. The tuned source may
        // include added VC notes, so it cannot serve as the original score.
        ProjectData referenceScore;
        std::map<juce::String,std::size_t> referenceLaneByTunedId;
        auto argumentCount = arguments.size();
        while (argumentCount > 3 && arguments[argumentCount - 1].unquoted().trim().isEmpty()) --argumentCount;
        if (argumentCount != 3)
        {
            if (argumentCount != 5 || arguments[3].unquoted() != "--attach-score-references")
            {
                std::cerr << "Usage: --copy-native-project-mld5 SOURCE NEW [--attach-score-references ORIGINAL.ustx]\n";
                return 4;
            }
            ProjectModel importer;
            juce::StringArray warnings;
            if (!importer.addUstFile(juce::File(arguments[4].unquoted()), error, warnings,
                ProjectModel::UstImportMode::replaceProject, nullptr, 0, TrackType::hachi))
            {
                std::cerr << error << std::endl;
                return 4;
            }
            referenceScore = importer.snapshot();
            const auto scoreKey=[](const TrackData& lane)
            {
                std::vector<std::tuple<long long,long long,float,juce::String>> key;
                for(const auto& c:lane.clips)for(const auto& n:c.notes)
                    if(n.pronunciationKind!=PronunciationKind::transition)
                        key.emplace_back(std::llround((c.startSeconds+n.startSeconds)*1.e6),
                              std::llround(n.durationSeconds*1.e6),n.midiNote,n.label.trim());
                std::sort(key.begin(),key.end());return key;
            };
            std::set<std::size_t> pairedScoreLanes;
            for (const auto& track : baseline.tracks)
            {
                if (!trackShowsAllNativeRegions(track) || track.scoreReferenceOnly || track.clips.empty()) continue;
                std::vector<std::size_t> matches;
                for(std::size_t i=0;i<referenceScore.tracks.size();++i)
                    if(referenceScore.tracks[i].name==track.name&&!referenceScore.tracks[i].clips.empty())matches.push_back(i);
                if(matches.size()>1)
                {
                    const auto tunedKey=scoreKey(track);
                    std::erase_if(matches,[&](auto i){return tunedKey.empty()||scoreKey(referenceScore.tracks[i])!=tunedKey;});
                }
                if(matches.size()!=1||!pairedScoreLanes.insert(matches.front()).second)
                {std::cerr<<"No unique original score lane for "<<track.name<<" ["<<track.id<<"]\n";return 4;}
                referenceLaneByTunedId.emplace(track.id,matches.front());
            }
        }
        for(auto& t:data.tracks)if(trackShowsAllNativeRegions(t)&&!t.accompaniment)
        {t.pitchAlgorithm=PitchAlgorithm::mld5;t.mld5RenderPolicyInitialized=true;} // retain explicit existing render policy on cold load
        ProjectModel copy;copy.resetDocument(std::move(data));
        if(!copy.save(dest,error)){std::cerr<<error;return 4;}
        ProjectModel cold;if(!cold.load(dest,error)||error.isNotEmpty()){std::cerr<<error;return 4;}
        auto restored=cold.snapshot();
        if(restored.tracks.size()!=baseline.tracks.size()){std::cerr<<"Track count changed";return 4;}
        for(std::size_t i=0;i<restored.tracks.size();++i)
        {
            if(restored.tracks[i].id!=baseline.tracks[i].id){std::cerr<<"Track identity changed";return 4;}
            if(trackShowsAllNativeRegions(baseline.tracks[i])&&!baseline.tracks[i].accompaniment&&restored.tracks[i].pitchAlgorithm!=PitchAlgorithm::mld5)return 4;
            restored.tracks[i].pitchAlgorithm=baseline.tracks[i].pitchAlgorithm;
            restored.tracks[i].mld5RenderPolicyInitialized=baseline.tracks[i].mld5RenderPolicyInitialized;
        }
        ProjectModel check;check.resetDocument(std::move(restored));
        if(check.contentFingerprint()!=original.contentFingerprint()||juce::SHA256(source).toHexString()!=sha)
        {std::cerr<<"Content changed beyond renderer choice; delivery verification failed";return 4;}
        std::cout<<"saved_mld5="<<dest.getFullPathName()<<"\ntracks="<<baseline.tracks.size()<<"\nall_other_authoring_unchanged=1\nsource_sha_unchanged=1\n";
        // Optional deliverable layer, appended AFTER the strict renderer-only
        // verification above, so that check keeps judging exactly the tuned data.
        // Each tuned lane gets an immutable, paired copy of the score it came
        // from; the lane's own ids/notes/groups/acoustics are untouched.
        if (!referenceScore.tracks.empty())
        {
            ProjectModel attach;if(!attach.load(dest,error)||error.isNotEmpty()){std::cerr<<error;return 4;}
            const auto tunedLanes=attach.snapshot();
            std::vector<std::pair<juce::String,juce::String>> added;
            for(const auto& lane:tunedLanes.tracks)
            {
                if(!trackShowsAllNativeRegions(lane)||lane.scoreReferenceOnly)continue;
                const auto originalLane = referenceLaneByTunedId.find(lane.id);
                // Retain an empty pair for the producer's empty default lane.
                const TrackData emptyScoreLane;
                const auto id=attach.appendScoreReferenceCopy(
                    originalLane == referenceLaneByTunedId.end() ? emptyScoreLane : referenceScore.tracks[originalLane->second],
                    lane.id,lane.name+" (score)",error);
                if(id.isEmpty()){std::cerr<<error;return 4;}
                added.emplace_back(lane.id,id);
            }
            if(!attach.save(dest,error)){std::cerr<<error;return 4;}
            ProjectModel reread;if(!reread.load(dest,error)||error.isNotEmpty()){std::cerr<<error;return 4;}
            const auto final=reread.snapshot();
            int paired=0,immutable=0;
            for(const auto& [tunedId,referenceId]:added)
            {
                const TrackData* reference=nullptr;const TrackData* tuned=nullptr;
                for(const auto& t:final.tracks)
                {
                    if(t.id==referenceId)reference=&t;
                    if(t.id==tunedId)tuned=&t;
                }
                if(!reference||!tuned)return 4;
                if(reference->scoreReferenceOnly&&!reference->compose&&tuned->referenceTrackId==referenceId)++paired;
                if(!trackShowsAllNativeRegions(*reference))++immutable;
            }
            // Compare the full cold-read tuning payload after removing only the
            // new reference lanes and restoring the expected pairing fields.
            auto tunedOnly = std::move(final);
            std::erase_if(tunedOnly.tracks, [&](const auto& track)
            {
                return std::any_of(added.begin(), added.end(), [&](const auto& pair) { return pair.second == track.id; });
            });
            auto expected = check.snapshot();
            for (auto& track : expected.tracks)
                if (trackShowsAllNativeRegions(track) && !track.accompaniment)
                {
                    track.pitchAlgorithm = PitchAlgorithm::mld5;
                    track.mld5RenderPolicyInitialized = true;
                }
            for (auto& track : tunedOnly.tracks)
                if (const auto it = std::find_if(expected.tracks.begin(), expected.tracks.end(),
                    [&](const auto& previous) { return previous.id == track.id; }); it != expected.tracks.end())
                    track.referenceTrackId = it->referenceTrackId;
            ProjectModel tunedVerifier, expectedVerifier;
            tunedVerifier.resetDocument(std::move(tunedOnly));
            expectedVerifier.resetDocument(std::move(expected));
            const bool tuningPreserved = tunedVerifier.contentFingerprint() == expectedVerifier.contentFingerprint();
            std::cout << "score_references=" << added.size() << "|paired=" << paired << "|never_rendered=" << immutable
                << "|full_tuning_payload_preserved=" << tuningPreserved << std::endl;
            if (paired != int(added.size()) || immutable != int(added.size()) || !tuningPreserved)
            { std::cerr << "Score reference layer verification failed"; return 4; }
        }
        return 0;
    }
    if(arguments[0]=="--diagnose-project-summary")
    {
        // Read-only structural summary of a saved HJPX: how each note carries its
        // pitch and source, so two generations can be compared without guessing.
        if(arguments.size()<3){std::cerr<<"Required: PROJECT_HJPX OUTPUT_JSON\n";return 4;}
        ProjectModel model;juce::String error;
        if(!model.load(juce::File(arguments[1].unquoted()),error)){std::cerr<<"load: "<<error<<std::endl;return 4;}
        const auto data=model.snapshot();
        juce::DynamicObject::Ptr out(new juce::DynamicObject());
        juce::Array<juce::var> tracks;
        for(const auto& track:data.tracks)
        {
            juce::DynamicObject::Ptr t(new juce::DynamicObject());
            t->setProperty("id",track.id);t->setProperty("pitchAlgorithm",int(track.pitchAlgorithm));
            t->setProperty("stretchAlgorithm",int(track.stretchAlgorithm));
            t->setProperty("consonantVelocity",track.utauConsonantVelocity);
            juce::Array<juce::var> notes,transitions;int sourceTrend=0,withCurve=0,withHandles=0,automaticVelocity=0;
            double modulationSum=0,driftSum=0;int counted=0;
            std::vector<double> curveSpan;
            for(const auto& parent:track.clips)for(const auto& n:parent.notes)
            {
                if(n.pronunciationKind==PronunciationKind::transition)
                {
                    juce::DynamicObject::Ptr row(new juce::DynamicObject());
                    row->setProperty("id",n.id);row->setProperty("label",n.label);
                    row->setProperty("parent",parent.id);row->setProperty("ownerPart",n.clipPartId);
                    row->setProperty("parentNotes",int(parent.notes.size()));row->setProperty("parentParts",int(parent.parts.size()));
                    row->setProperty("locked",n.materialTargetPitchLocked);row->setProperty("scoreAligned",n.nativeScoreMaterialAligned);
                    row->setProperty("typed",n.nativeTransition.has_value());row->setProperty("provenance",n.nativeProvenance);
                    row->setProperty("handles",n.nativePitchHandlesPlaced);row->setProperty("userAuthored",n.pitchUserAuthored);
                    row->setProperty("controls",int(n.pitchControlPoints.size()));
                    row->setProperty("manualContour",std::any_of(n.contour.begin(),n.contour.end(),[](const auto& p){return p.hasManualTarget;}));
                    transitions.add(juce::var(row));continue;
                }
                juce::DynamicObject::Ptr row(new juce::DynamicObject());
                row->setProperty("id",n.id);row->setProperty("label",n.label);
                row->setProperty("midi",double(n.midiNote));row->setProperty("sourceCentre",double(n.sourceMidiCenter));
                row->setProperty("sourceMeasured",n.sourcePitchMeasured);
                row->setProperty("sourceTrend",n.nativeSourceTrendTranspose);
                row->setProperty("targetLocked",n.materialTargetPitchLocked);
                row->setProperty("modulation",double(n.modulation));row->setProperty("drift",double(n.drift));
                row->setProperty("controlPoints",int(n.pitchControlPoints.size()));
                row->setProperty("contourPoints",int(n.contour.size()));
                row->setProperty("handlesPlaced",n.nativePitchHandlesPlaced);
                row->setProperty("materialAudio",n.materialAudioId);row->setProperty("materialRegion",n.materialRegionId);
                row->setProperty("autoVelocity",n.automaticConsonantVelocity?*n.automaticConsonantVelocity:-1.0);
                row->setProperty("utauVelocity",n.utauConsonantVelocity);
                double lo=1e9,hi=-1e9;
                for(const auto& p:n.contour)if(p.voiced){lo=std::min(lo,double(p.relativeCents));hi=std::max(hi,double(p.relativeCents));}
                if(hi>lo)curveSpan.push_back(hi-lo);
                row->setProperty("contourCentsSpan",hi>lo?hi-lo:-1.0);
                notes.add(juce::var(row));
                sourceTrend+=n.nativeSourceTrendTranspose?1:0;
                withCurve+=n.pitchControlPoints.size()>=2?1:0;
                withHandles+=n.nativePitchHandlesPlaced?1:0;
                automaticVelocity+=n.automaticConsonantVelocity.has_value()?1:0;
                modulationSum+=n.modulation;driftSum+=n.drift;++counted;
            }
            t->setProperty("notes",juce::var(notes));
            t->setProperty("transitions",juce::var(transitions));
            t->setProperty("noteCount",counted);
            t->setProperty("sourceTrendNotes",sourceTrend);
            t->setProperty("withAbsoluteCurve",withCurve);
            t->setProperty("withPlacedHandles",withHandles);
            t->setProperty("notesWithAutomaticVelocity",automaticVelocity);
            t->setProperty("meanModulation",counted?modulationSum/counted:0.0);
            t->setProperty("meanDrift",counted?driftSum/counted:0.0);
            std::sort(curveSpan.begin(),curveSpan.end());
            t->setProperty("contourSpanMedianCents",curveSpan.empty()?-1.0:curveSpan[curveSpan.size()/2]);
            t->setProperty("contourSpanMaxCents",curveSpan.empty()?-1.0:curveSpan.back());
            tracks.add(juce::var(t));
        }
        out->setProperty("project",arguments[1].unquoted());
        out->setProperty("virtualGroups",int(data.nativeVirtualGroups.size()));
        juce::Array<juce::var> groups;
        for(const auto& g:data.nativeVirtualGroups)
        {
            juce::DynamicObject::Ptr row(new juce::DynamicObject());
            row->setProperty("id",g.id);row->setProperty("trackId",g.trackId);
            row->setProperty("enabled",g.enabled);row->setProperty("automaticPitch",g.automaticPitch);
            row->setProperty("sharedPitch",g.sharedPitch);row->setProperty("automaticallyCreated",g.automaticallyCreated);
            row->setProperty("pitchCurvePoints",int(g.pitchCurve.size()));
            row->setProperty("pitchCurveEncoding",g.pitchCurveEncoding);
            row->setProperty("hopPitchCurves",int(g.hopPitchCurves.size()));
            row->setProperty("pitchDurationSeconds",g.pitchDurationSeconds);
            row->setProperty("members",int(g.orderedNoteIds.size()));
            juce::Array<juce::var> hopEndpoints;
            for(const auto& hop:g.hopPitchCurves)
            {
                juce::DynamicObject::Ptr h(new juce::DynamicObject());
                h->setProperty("left",hop.leftNoteId);h->setProperty("right",hop.rightNoteId);
                h->setProperty("points",int(hop.pitchCurve.size()));
                hopEndpoints.add(juce::var(h));
            }
            row->setProperty("hopEndpoints",hopEndpoints);
            double lo=1e9,hi=-1e9;
            for(const auto& p:g.pitchCurve){lo=std::min(lo,double(p.targetMidi));hi=std::max(hi,double(p.targetMidi));}
            row->setProperty("pitchCurveSpanSemitones",hi>lo?hi-lo:-1.0);
            groups.add(juce::var(row));
        }
        out->setProperty("groups",juce::var(groups));
        out->setProperty("tracks",juce::var(tracks));
        juce::File(arguments[2].unquoted()).replaceWithText(juce::JSON::toString(juce::var(out),true));
        std::cout<<"tracks="<<data.tracks.size()<<" groups="<<data.nativeVirtualGroups.size()<<std::endl;
        return 0;
    }
    if(arguments[0]=="--audit-native-prepared-pitch")
    {
        if(arguments.size()<4){std::cerr<<"Required: PROJECT NOTE_ID OUTPUT_JSON\n";return 4;}
        ProjectModel model;juce::String error;
        if(!model.load(juce::File(arguments[1].unquoted()),error)){std::cerr<<error;return 4;}
        const auto data=model.snapshot();const auto noteId=arguments[2].unquoted();
        const NoteData* note=nullptr;double origin=0.;
        for(const auto& track:data.tracks)for(const auto& clip:track.clips)for(const auto& n:clip.notes)
            if(n.id==noteId){if(note)return 4;note=&n;origin=clip.startSeconds+n.startSeconds;}
        if(!note){std::cerr<<"No unique requested note";return 4;}
        const auto request=AudioEngine::diagnosticPreparedNativeTargetMidi(data,noteId);
        if(request.empty()){std::cerr<<"Unable to prepare actual owner request";return 4;}
        auto own=ownPitchPoints(*note);for(auto& p:own)p.timeSeconds+=origin;
        juce::Array<juce::var> samples;
        for(const auto& [t,midi]:request)
        {
            juce::DynamicObject::Ptr sample(new juce::DynamicObject());sample->setProperty("t",t);sample->setProperty("targetMidi",double(midi));
            const auto base=own.empty()?note->midiNote:evaluatePitchCurve(own,t);
            sample->setProperty("ownMidi",double(base));sample->setProperty("deltaCents",midi>0?(midi-base)*100.:0.);
            sample->setProperty("voiced",midi>0);samples.add(juce::var(sample));
        }
        juce::DynamicObject::Ptr out(new juce::DynamicObject());out->setProperty("schema","hachi.prepared-owner-pitch.v1");
        out->setProperty("noteId",noteId);out->setProperty("label",note->label);out->setProperty("origin",origin);
        out->setProperty("duration",note->durationSeconds);out->setProperty("samples",juce::var(samples));
        if(!juce::File(arguments[3].unquoted()).replaceWithText(juce::JSON::toString(juce::var(out),true)))return 4;
        std::cout<<"preparedOwnerFrames="<<samples.size()<<std::endl;return 0;
    }
    if(arguments[0]=="--audit-native-prepared-pitch-all")
    {
        // Final per-owner request target (the exact MLD5 targetMidi) against the
        // SCORE pitch over each ordinary note's own nominal span. Read-only;
        // expression is reported, not judged: attack (first min(60ms,30%)),
        // body (20..80%) and release are summarised separately.
        if(arguments.size()<3){std::cerr<<"Required: PROJECT OUTPUT_JSON\n";return 4;}
        ProjectModel model;juce::String error;
        if(!model.load(juce::File(arguments[1].unquoted()),error)){std::cerr<<error;return 4;}
        const auto data=model.snapshot();
        const auto owners=AudioEngine::diagnosticPreparedNativeTargetsAll(data,error);
        if(owners.empty()){std::cerr<<"No prepared owners: "<<error<<std::endl;return 4;}
        auto expanded=data;expandProjectClipParts(expanded);
        std::map<juce::String,std::pair<const NoteData*,double>> notes;std::map<juce::String,juce::String> trackNames;
        for(const auto& t:expanded.tracks){trackNames[t.id]=t.name;for(const auto& c:t.clips)for(const auto& n:c.notes)notes[n.id]={&n,c.startSeconds+n.startSeconds};}
        juce::Array<juce::var> rows;int counted=0,body50=0,body100=0,attack200=0;std::vector<double> bodyAbs;
        for(const auto& owner:owners)
        {
            // Owner-supplied identity: never infer membership from clip-id text.
            // Part-expanded ids differ from the renderer's, and the old prefix
            // match then measured a neighbouring owner (4 frames instead of 7
            // for the same note), so the audit disagreed with the request it
            // claimed to describe.
            for(const auto& ownerNoteId:owner.noteIds)
            {
                const auto found=notes.find(ownerNoteId);
                if(found==notes.end())continue;
                const auto* n=found->second.first;const auto origin=found->second.second;
                if(n->pronunciationKind!=PronunciationKind::normal||n->nativeUnpitched||n->durationSeconds<=0)continue;
                std::vector<double> attack,body,release;
                const auto attackEnd=std::min(.06,n->durationSeconds*.3);
                for(const auto& [t,midi]:owner.frames)
                {
                    const auto local=t-origin;if(local<0||local>=n->durationSeconds||midi<=0)continue;
                    const auto cents=(double(midi)-n->midiNote)*100.;
                    if(local<attackEnd)attack.push_back(cents);
                    else if(local>=n->durationSeconds*.2&&local<=n->durationSeconds*.8)body.push_back(cents);
                    else if(local>n->durationSeconds*.8)release.push_back(cents);
                }
                const auto summary=[](std::vector<double> v){juce::DynamicObject::Ptr s(new juce::DynamicObject());s->setProperty("frames",int(v.size()));
                    if(!v.empty()){std::sort(v.begin(),v.end());s->setProperty("median",v[v.size()/2]);s->setProperty("min",v.front());s->setProperty("max",v.back());}
                    return juce::var(s);};
                double med=0;if(!body.empty()){auto b=body;std::sort(b.begin(),b.end());med=b[b.size()/2];++counted;bodyAbs.push_back(std::abs(med));body50+=std::abs(med)>50;body100+=std::abs(med)>100;}
                double attackWorst=0;for(auto c:attack)attackWorst=std::max(attackWorst,std::abs(c));attack200+=attackWorst>200;
                juce::DynamicObject::Ptr row(new juce::DynamicObject());
                row->setProperty("track",trackNames[owner.trackId]);row->setProperty("noteId",n->id);row->setProperty("label",n->label);
                row->setProperty("start",origin);row->setProperty("duration",n->durationSeconds);row->setProperty("scoreMidi",n->midiNote);
                row->setProperty("sourceCentre",n->sourceMidiCenter);row->setProperty("attack",summary(attack));row->setProperty("body",summary(body));row->setProperty("release",summary(release));
                rows.add(juce::var(row));
            }
        }
        std::sort(bodyAbs.begin(),bodyAbs.end());
        juce::DynamicObject::Ptr out(new juce::DynamicObject());out->setProperty("schema","hachi.prepared-request-vs-score.v1");
        out->setProperty("notesWithBody",counted);out->setProperty("bodyMedianOver50c",body50);out->setProperty("bodyMedianOver100c",body100);out->setProperty("attackOver200c",attack200);
        if(!bodyAbs.empty()){out->setProperty("bodyAbsMedianOfMedians",bodyAbs[bodyAbs.size()/2]);out->setProperty("bodyAbsP95",bodyAbs[std::min(bodyAbs.size()-1,bodyAbs.size()*95/100)]);}
        out->setProperty("notes",juce::var(rows));
        out->setProperty("boundary","Request target vs score only; not output F0 and not listening.");
        if(!juce::File(arguments[2].unquoted()).replaceWithText(juce::JSON::toString(juce::var(out),true)))return 4;
        std::cout<<"notes="<<counted<<" body>50c="<<body50<<" body>100c="<<body100<<" attack>200c="<<attack200<<std::endl;return 0;
    }
    if(arguments[0]=="--audit-native-tail-glides")
    {
        if(arguments.size()<3){std::cerr<<"Required: PROJECT OUTPUT_JSON [TOTAL_GLIDE_SECONDS]\n";return 4;}
        const auto budget=arguments.size()>3?arguments[3].getDoubleValue():.1;
        if(!std::isfinite(budget)||budget<.002||budget>30)return 4;
        ProjectModel model;juce::String error;
        if(!model.load(juce::File(arguments[1].unquoted()),error)){std::cerr<<error;return 4;}
        const auto data=model.snapshot();juce::Array<juce::var> rows;
        int early=0,longWindow=0;double maximumLead=0,maximumSpan=0;
        for(const auto& track:data.tracks)
        {
            struct NoteAt{const NoteData* note=nullptr;double start=0;};
            std::map<juce::String,NoteAt> notes;
            for(const auto& clip:track.clips)for(const auto& note:clip.notes)notes.emplace(note.id,NoteAt{&note,clip.startSeconds+note.startSeconds});
            for(const auto& curve:nativeVirtualPitchCurvesForTrack(track,data.nativeVirtualGroups))
            {
                if(!curve.active||curve.points.size()<2)continue;
                if(std::any_of(data.nativeVirtualGroups.begin(),data.nativeVirtualGroups.end(),[&](const auto& g)
                    {return g.id==curve.connectionId&&g.sharedPitch&&g.pitchCurve.empty();}))continue;
                const auto a=notes.find(curve.leftNoteId),b=notes.find(curve.rightNoteId);
                if(a==notes.end()||b==notes.end()||a->second.note->pronunciationKind==PronunciationKind::transition||b->second.note->pronunciationKind==PronunciationKind::transition)continue;
                const auto from=curve.points.front().timeSeconds,to=curve.points.back().timeSeconds,seam=b->second.start;
                auto allowedFrom=seam-std::min(budget*.5,a->second.note->durationSeconds*.20);
                const auto allowedTo=seam+std::min(budget*.5,b->second.note->durationSeconds*.20);
                NativeVirtualMember left,right;juce::String why;
                if(resolveNativeVirtualMember(track,a->first,left,why)&&resolveNativeVirtualMember(track,b->first,right,why)
                    &&std::min(left.to,right.to)>std::max(left.from,right.from)+1.e-7)allowedFrom=std::max(allowedFrom,std::max(left.from,right.from));
                const bool startsEarly=from<allowedFrom-1.e-7,tooLong=to-from>budget+1.e-7;
                early+=startsEarly;longWindow+=tooLong;maximumLead=std::max(maximumLead,seam-from);maximumSpan=std::max(maximumSpan,to-from);
                juce::DynamicObject::Ptr row(new juce::DynamicObject());
                row->setProperty("track",track.name);row->setProperty("id",curve.connectionId);
                row->setProperty("leftId",a->first);row->setProperty("rightId",b->first);
                row->setProperty("leftLyric",a->second.note->label);row->setProperty("rightLyric",b->second.note->label);
                row->setProperty("rightScoreStart",seam);row->setProperty("from",from);row->setProperty("to",to);
                row->setProperty("leadMs",(seam-from)*1000.);row->setProperty("spanMs",(to-from)*1000.);
                row->setProperty("allowedFrom",allowedFrom);row->setProperty("allowedTo",allowedTo);
                row->setProperty("startsTooEarly",startsEarly);row->setProperty("exceedsTotalBudget",tooLong);
                row->setProperty("endsTooLate",to>allowedTo+1.e-7);rows.add(juce::var(row));
            }
        }
        juce::DynamicObject::Ptr out(new juce::DynamicObject());
        out->setProperty("schema","hachi.ordinary-seam-glide-audit.v1");out->setProperty("totalGlideSeconds",budget);
        out->setProperty("curves",juce::var(rows));out->setProperty("curveCount",rows.size());
        out->setProperty("startsTooEarly",early);out->setProperty("exceedsTotalBudget",longWindow);
        out->setProperty("maximumLeadMs",maximumLead*1000.);out->setProperty("maximumSpanMs",maximumSpan*1000.);
        if(!juce::File(arguments[2].unquoted()).replaceWithText(juce::JSON::toString(juce::var(out),true)))return 4;
        std::cout<<"curves="<<rows.size()<<" early="<<early<<" overBudget="<<longWindow
            <<" maxLeadMs="<<maximumLead*1000.<<" maxSpanMs="<<maximumSpan*1000.<<std::endl;
        return 0; // assessment includes saved/manual controls; never edits input
    }
    if(arguments[0]=="--smoke-native-mod100-drift")
    {
        if(arguments.size()<2){std::cerr<<"Required: OUTPUT_DIR\n";return 4;}
        return runNativeMod100DriftSmoke(juce::File(arguments[1].unquoted()))?0:4;
    }
    if(arguments[0]=="--diagnose-pitch-window")
    {
        // Read-only: compare the projected host target of one prepared state
        // against a frozen reference around a seam, so a target-preservation
        // failure can be reproduced in seconds instead of a full producer run.
        if(arguments.size()<7)
        {
            std::cerr<<"Required: FROZEN_HJPX COMPARED_HJPX TRACK_ID NOTE_ID CENTER_SECONDS OUTPUT_JSON\n";return 4;
        }
        ProjectModel frozenModel,comparisonModel;juce::String error;
        if(!frozenModel.load(juce::File(arguments[1].unquoted()),error)
            ||!comparisonModel.load(juce::File(arguments[2].unquoted()),error))
        {std::cerr<<"load: "<<error<<std::endl;return 4;}
        const auto frozen=frozenModel.snapshot(),compared=comparisonModel.snapshot();
        const auto trackId=arguments[3].unquoted();const auto noteId=arguments[4].unquoted();
        const auto centre=arguments[5].unquoted().getDoubleValue();
        const auto findTrack=[](const ProjectData& data,const juce::String& id)->const TrackData*
        {if(id.isEmpty()||id=="auto")return data.tracks.empty()?nullptr:&data.tracks.front();
         for(const auto& t:data.tracks)if(t.id==id)return &t;return nullptr;};
        const auto* frozenTrack=findTrack(frozen,trackId);
        const auto* comparedTrack=findTrack(compared,trackId);
        if(!frozenTrack||!comparedTrack){std::cerr<<"track not found\n";return 4;}
        const auto a=AudioEngine::projectTrackNotePitch(*frozenTrack,frozen.nativeConnections);
        const auto b=AudioEngine::projectTrackNotePitch(*comparedTrack,compared.nativeConnections);
        const auto valueAt=[](const std::vector<AudioEngine::ProjectedNotePitch>& notes,const juce::String& id,double t)->std::optional<double>
        {
            for(const auto& n:notes)if(n.noteId==id)
            {
                if(!n.continuousLocalCents)return std::nullopt;
                return double(n.midiNote)+n.continuousLocalCents(t-n.absoluteStartSeconds)/100.0;
            }
            return std::nullopt;
        };
        juce::Array<juce::var> rows;double worst=0,worstLine=0,worstLineT=0;
        double leftDrift=0,rightDrift=0;
        // The renderer reads the ONE shared per-track line, which can differ from
        // the per-note projection near seams; dump both so the mismatch is visible.
        const auto frozenLines=overlayNativeVirtualSingleLine(*frozenTrack,sharedPitchLines(*frozenTrack,frozen.nativeConnections),frozen.nativeVirtualGroups);
        const auto comparedLines=overlayNativeVirtualSingleLine(*comparedTrack,sharedPitchLines(*comparedTrack,compared.nativeConnections),compared.nativeVirtualGroups);
        for(int i=-40;i<=40;++i)
        {
            const auto t=centre+double(i)*.001;
            const auto x=valueAt(a,noteId,t),y=valueAt(b,noteId,t);
            if(!x||!y)continue;
            worst=std::max(worst,std::abs(*x-*y));
            const auto* fx=frozenLines.memberFor(noteId);
            const auto* cx=comparedLines.memberFor(noteId);
            const auto lx=fx&&fx->line?double(fx->line->midiAt(t)):0.0;
            const auto ly=cx&&cx->line?double(cx->line->midiAt(t)):0.0;
            const auto d=std::abs(ly-lx);
            if(d>worstLine){worstLine=d;worstLineT=t;}
            juce::DynamicObject::Ptr row(new juce::DynamicObject());
            row->setProperty("t",t);row->setProperty("frozen",*x);row->setProperty("compared",*y);
            row->setProperty("deltaCents",(*y-*x)*100.0);
            row->setProperty("frozenLine",lx);row->setProperty("comparedLine",ly);
            row->setProperty("lineDeltaCents",(ly-lx)*100.0);
            rows.add(juce::var(row));
            if(t<centre)leftDrift+=ly-lx;else rightDrift+=ly-lx;
        }
        juce::DynamicObject::Ptr out(new juce::DynamicObject());
        out->setProperty("trackId",trackId);out->setProperty("noteId",noteId);out->setProperty("centre",centre);
        out->setProperty("worstSemitones",worst);out->setProperty("worstLineSemitones",worstLine);
        out->setProperty("worstLineTime",worstLineT);
        out->setProperty("leftDriftCents",leftDrift);out->setProperty("rightDriftCents",rightDrift);
        out->setProperty("samples",juce::var(rows));
        // Ownership evidence: which imported notes and which virtual windows sit
        // around the probe time. This is what decides whose value the single line
        // reports just before a seam.
        juce::Array<juce::var> noteRows;
        for(const auto& parent:comparedTrack->clips)for(const auto& n:parent.notes)
        {
            const auto start=parent.startSeconds+n.startSeconds;
            if(start>centre+.25||start+n.durationSeconds<centre-.25)continue;
            juce::DynamicObject::Ptr row(new juce::DynamicObject());
            row->setProperty("id",n.id);row->setProperty("label",n.label);
            row->setProperty("start",start);row->setProperty("duration",n.durationSeconds);
            row->setProperty("midi",double(n.midiNote));row->setProperty("sourceCentre",double(n.sourceMidiCenter));
            row->setProperty("contourPoints",int(n.contour.size()));row->setProperty("controlPoints",int(n.pitchControlPoints.size()));
            row->setProperty("sourceTrend",n.nativeSourceTrendTranspose);
            noteRows.add(juce::var(row));
        }
        out->setProperty("notes",juce::var(noteRows));
        juce::Array<juce::var> windows;
        for(const auto& group:compared.nativeVirtualGroups)
        {
            if(group.trackId!=comparedTrack->id)continue;
            NativeVirtualConnectionPlan geometry;juce::String why;
            if(!resolveNativeVirtualGroup(*comparedTrack,group,geometry,why))continue;
            if(geometry.members.empty())continue;
            const auto from=geometry.members.front().to+group.pitchFromOffsetSeconds;
            const auto to=geometry.members.back().from+group.pitchToOffsetSeconds;
            juce::DynamicObject::Ptr row(new juce::DynamicObject());
            row->setProperty("id",group.id);row->setProperty("automatic",group.automaticPitch);
            row->setProperty("curvePoints",int(group.pitchCurve.size()));row->setProperty("encoding",group.pitchCurveEncoding);
            row->setProperty("memberFrom",geometry.members.front().from);
            row->setProperty("memberTo",geometry.members.back().to);
            row->setProperty("offsetFrom",group.pitchFromOffsetSeconds);row->setProperty("offsetTo",group.pitchToOffsetSeconds);
            row->setProperty("windowFrom",from);row->setProperty("windowTo",to);
            row->setProperty("coversProbe",from<=centre&&centre<=to);
            windows.add(juce::var(row));
        }
        out->setProperty("virtualWindows",juce::var(windows));
        juce::File(arguments[6].unquoted()).replaceWithText(juce::JSON::toString(juce::var(out),true));
        // Staged attribution: which overlay stage introduces the seam value.
        {
            auto staged=sharedPitchLines(*comparedTrack,compared.nativeConnections);
            const auto sample=[&](const char* name,juce::Array<juce::var>& into)
            {
                const auto* member=staged.memberFor(noteId);
                if(!member||!member->line)return;
                juce::DynamicObject::Ptr row(new juce::DynamicObject());
                row->setProperty("stage",juce::String(name));row->setProperty("midi",double(member->line->midiAt(centre)));
                into.add(juce::var(row));
            };
            juce::Array<juce::var> stages;sample("base",stages);
            overlayNativeVirtualSharedPitchLines(staged,*comparedTrack,compared.nativeVirtualGroups);sample("shared",stages);
            auto graphCurves=nativeVirtualPitchCurvesForTrack(*comparedTrack,compared.nativeVirtualGroups,false);
            std::erase_if(graphCurves,[&](const auto& curve){return std::any_of(compared.nativeVirtualGroups.begin(),compared.nativeVirtualGroups.end(),
                [&](const auto& group){return group.sharedPitch&&group.pitchCurve.empty()&&curve.connectionId==group.id;});});
            staged=overlayResolvedConnectionPitchCurves(*comparedTrack,std::move(staged),std::move(graphCurves));sample("graph",stages);
            std::vector<ResolvedConnectionPitchCurve> continuity;
            for(const auto& group:compared.nativeVirtualGroups)if(group.enabled&&group.trackId==comparedTrack->id)
            {
                NativeVirtualConnectionPlan plan;juce::String issue;
                if(!resolveNativeVirtualGroup(*comparedTrack,group,plan,issue))continue;
                auto curves=nativeVirtualContinuityCurves(*comparedTrack,group.id,plan,staged,juce::String{},nullptr);
                continuity.insert(continuity.end(),curves.begin(),curves.end());
            }
            if(!continuity.empty())staged=overlayResolvedConnectionPitchCurves(*comparedTrack,std::move(staged),std::move(continuity));
            sample("continuity",stages);
            for(const auto& group:compared.nativeVirtualGroups)if(group.enabled&&group.trackId==comparedTrack->id)
            {NativeVirtualConnectionPlan plan;juce::String issue;if(resolveNativeVirtualGroup(*comparedTrack,group,plan,issue))bindNativeVirtualSinglePitch(staged,*comparedTrack,group.id,plan);}
            sample("bound",stages);
            out->setProperty("stages",juce::var(stages));
            juce::File(arguments[6].unquoted()).replaceWithText(juce::JSON::toString(juce::var(out),true));
        }
        std::cout<<"worstSemitones="<<worst<<" worstLineSemitones="<<worstLine<<std::endl;
        return 0;
    }
    if(arguments[0]=="--replay-native-material-selection")
    {
        if(arguments.size()<4){std::cerr<<"Required: FROZEN_CHECKPOINT FAILED_BUILD_JSON NEW_REPORT_JSON [NEW_PENDING_HJPX]\n";return 4;}
        juce::String error;
        const bool ok=replayNativeAutomaticMaterialSelection(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),
            juce::File(arguments[3].unquoted()),arguments.size()>4&&!arguments[4].unquoted().trim().isEmpty()?juce::File(arguments[4].unquoted()):juce::File{},error);
        if(!ok)std::cerr<<error<<std::endl;return ok?0:4;
    }
    using Test=bool(*)(const juce::File&);
    const std::pair<const char*,Test> tests[]{
        {"--smoke-native-musical-source-capability",runNativeMusicalSourceCapabilitySmoke},
        {"--smoke-native-modulation-resolved",runNativeModulationResolvedSmoke},
        {"--smoke-native-material-recommendation",runNativeMaterialRecommendationSmoke},
        {"--smoke-native-analysis-context",runNativeAnalysisContextSmoke},
        {"--smoke-native-source-sustain",runNativeSourceSustainSmoke},
        {"--smoke-native-unregistered-manual",runNativeUnregisteredManualSmoke},
        {"--smoke-native-asset-transition-display",runNativeAssetTransitionDisplaySmoke},
        {"--smoke-native-logical-transition-name",runNativeLogicalTransitionNameSmoke},
        {"--smoke-native-material-pitch-compatibility",runNativeMaterialPitchCompatibilitySmoke},
        {"--smoke-native-preparation-cache",runNativePreparationCacheSmoke},
        {"--smoke-native-assembly-support-clock",runNativeAssemblySupportClockSmoke},
        {"--smoke-native-auto-glide-pitch-guard",runNativeAutoGlidePitchGuardSmoke},
        {"--smoke-native-automatic-body-dwell",runNativeAutomaticBodyDwellSmoke},
        {"--smoke-native-virtual-generate-pitch",runNativeVirtualGeneratePitchSmoke},
        {"--smoke-native-mld5-virtual-owner-mix",runNativeMld5VirtualOwnerMixSmoke},
        {"--smoke-native-final-pitch-editing",runNativeFinalPitchEditingSmoke},
        {"--smoke-pitch-curve-natural-local",runPitchCurveNaturalLocalSmoke},
        {"--smoke-pitch-overlay-sharing",runPitchOverlaySharingSmoke},
        {"--smoke-track-meter-refresh",runTrackMeterRefreshSmoke},
        {"--smoke-candidate-note-row",runCandidateNoteRowSmoke},
        {"--smoke-native-auto-material-multitrack",runNativeAutoMaterialMultitrackSmoke},
        {"--smoke-native-material-analysis-registration",runNativeMaterialAnalysisRegistrationSmoke},
        {"--smoke-native-dataset-lossless",runNativeDatasetLosslessSmoke},
        {"--smoke-native-context-views",runNativeContextMaterialViewsSmoke},
        {"--smoke-native-auto-material-plan",runNativeAutoMaterialPlanSmoke},
        {"--smoke-native-auto-material-apply",runNativeAutoMaterialApplySmoke},
        {"--smoke-native-cvvc-interior-transition",runNativeCvvcInteriorTransitionSmoke},
        {"--smoke-native-auto-material-index",runNativeAutoMaterialIndexSmoke},
        {"--smoke-native-auto-material-low-resource",runNativeAutoMaterialLowResourceSmoke},
        {"--smoke-native-auto-material-pitch-modes",runNativeAutoMaterialPitchModesSmoke},
        {"--smoke-native-dataset-physical-projection",runNativeDatasetPhysicalProjectionSmoke},
        {"--smoke-native-dataset-standalone-consonant",runNativeDatasetStandaloneConsonantSmoke},
        {"--smoke-otto-material-batch",runOttoMaterialBatchSmoke},
        {"--smoke-ustx-pitch-corners",runUstxPitchCornersSmoke},
        {"--smoke-material-catalog-resolution-session",runMaterialCatalogResolutionSessionSmoke},
        {"--smoke-cvvc-position",runCvvcPositionSmoke},
        {"--smoke-native-nonlinear-timing",runNativeNonlinearTimingSmoke},
        {"--smoke-material-source-analysis-cache",runMaterialSourceAnalysisCacheSmoke},
        {"--smoke-native-only-compatibility",runNativeOnlyCompatibilitySmoke},
        {"--smoke-native-automatic-material-quality",runNativeAutomaticMaterialQualitySmoke},
        {"--smoke-melodyne-workflow",runMelodyneWorkflowSmoke}
    };
    for(const auto& [flag,test]:tests)if(arguments[0]==flag)
    {
        if(arguments.size()<2){std::cerr<<"An output directory is required\n";return 4;}
        const bool ok=test(juce::File(arguments[1].unquoted()));std::cout<<flag<<"="<<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:4;
    }
    return {};
}
}
