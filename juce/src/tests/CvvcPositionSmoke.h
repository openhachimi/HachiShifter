#pragma once
#include "../CvvcPosition.h"
#include "../ProjectModel.h"
#include "../CommunityDatasetIO.h"
#include "../NativeContextMaterialViews.h"
#include "../NativeAutoMaterialIndex.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

namespace hachi
{
// Pure geometry regression for the CVVC position authority ported from the
// accepted bank generator. No PCM, NN, project IO or OTO file is touched.
inline bool runCvvcPositionSmoke(const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(pass ? "PASS " : "FAIL ") + name + " | " + error + "\n"; error.clear(); };
    const auto near = [](double a, double b, double tolerance = 1e-9) { return std::abs(a - b) <= tolerance; };

    // ---- plain soft CV: fixed region >= 40 ms of the vowel, overlap <= 30 ms --
    {
        const auto p = planCvvcCv(1.00, 1.10, 1.10, 1.50, std::nullopt);
        check("cv_offset_is_consonant_start", near(p.offsetSeconds, 1.00));
        check("cv_preutterance_is_annotated_vowel_start", near(p.preutteranceSeconds, 1.10));
        // A long vowel takes 20% (80 ms here); the 40 ms floor only binds on
        // short vowels, exactly like the accepted generator's max().
        check("cv_fixed_is_larger_of_20pct_and_40ms", near(p.cutoffSeconds, 1.10 + 0.40 * 0.20));
        check("cv_fixed_never_exceeds_cutoff", p.cutoffSeconds <= 1.10 + 0.40 * 0.7 + 1e-9);
        check("cv_soft_overlap_capped_30ms", near(p.overlapSeconds, 1.00 + std::min(0.10 / 3.0, 0.030)));
        check("cv_positions_ordered", cvvcPositionValid(p, 2.0, error));
    }
    // ---- plosive CV: offset pulled to 45 ms before the burst ------------------
    {
        const auto p = planCvvcCv(1.00, 1.30, 1.30, 1.60, 1.30 - 0.02);
        check("plosive_cv_detected", p.plosive && p.burstResolved);
        check("plosive_cv_offset_45ms_before_burst", near(p.offsetSeconds, 1.28 - 0.045));
        check("plosive_cv_overlap_inside_closure", p.overlapSeconds > p.offsetSeconds
            && p.overlapSeconds < p.preutteranceSeconds);
        check("plosive_cv_never_extends_before_consonant", p.offsetSeconds >= 1.00 - 1e-12);
    }
    // ---- VC, plosive: the cut must not contain the second burst --------------
    {
        const auto p = planCvvcVc(2.00, 2.20, 2.20, 2.35, 2.35, 2.30);
        check("vc_offset_at_40_percent_of_vowel", near(p.offsetSeconds, 2.08));
        check("vc_overlap_at_90_percent_of_vowel", near(p.overlapSeconds, 2.18));
        check("vc_preutterance_is_vowel_end", near(p.preutteranceSeconds, 2.20));
        check("vc_plosive_cut_is_5ms_before_burst", near(p.cutoffSeconds, 2.30 - 0.005));
        check("vc_plosive_cut_excludes_burst", p.cutoffSeconds < 2.30);
        check("vc_positions_ordered", cvvcPositionValid(p, 2.35, error));
    }
    // ---- VC, soft consonant: cut 10 ms before the next vowel -----------------
    {
        const auto p = planCvvcVc(3.00, 3.20, 3.20, 3.40, 3.40, std::nullopt);
        check("vc_soft_cut_10ms_before_next_vowel", near(p.cutoffSeconds, 3.40 - 0.010));
        check("vc_soft_cut_not_inside_previous_vowel", p.cutoffSeconds > p.preutteranceSeconds - 1e-12);
    }
    // ---- short closure / no burst: half closure, never a negative window -----
    {
        const auto p = planCvvcVc(4.00, 4.20, 4.20, 4.21, 4.30, 4.203);
        check("vc_tiny_closure_falls_back_to_half_closure", near(p.cutoffSeconds, (4.20 + 4.203) * 0.5));
        check("vc_tiny_closure_still_ordered", p.cutoffSeconds > p.preutteranceSeconds - 1e-12);
    }
    // ---- invalid geometry is rejected instead of clamped silently ------------
    {
        // Zero-length vowel AND a zero-length source: nothing playable exists.
        const auto p = planCvvcVc(5.00, 5.00, 5.00, 5.10, 5.10, std::nullopt);
        check("degenerate_vowel_rejected", !cvvcPositionValid(p, 5.00, error));
        // Ordered but the cutoff would fall on or before the preutterance.
        CvvcPosition flat;
        flat.offsetSeconds = 1.0; flat.overlapSeconds = 1.0;
        flat.preutteranceSeconds = 1.2; flat.cutoffSeconds = 1.2;
        check("cutoff_that_leaves_no_body_rejected", !cvvcPositionValid(flat, 2.0, error));
        // A position beyond the recording is rejected, never clamped.
        CvvcPosition outside;
        outside.offsetSeconds = 1.0; outside.overlapSeconds = 1.1;
        outside.preutteranceSeconds = 1.2; outside.cutoffSeconds = 9.0;
        check("position_outside_recording_rejected", !cvvcPositionValid(outside, 2.0, error));
    }
    // ---- CV segmentation of an imported syllable row -------------------------
    {
        SampleRegionSetting row;
        row.name = "ka";
        row.materialRegionId = "p_test";
        row.materialAudioId = "a_test";
        row.regionStartSeconds = 1.00;
        row.regionEndSeconds = 1.50;
        row.alignmentSeconds = 1.10;
        row.fixedDurationSeconds = 0.10;
        row.role = NativeSegmentRole::consonant;
        check("cv_segmentation_needs_c_v_span", applyCvvcCvSegments(row, error));
        check("cv_segmentation_produces_two_segments", row.segments.size() == 2);
        if (row.segments.size() == 2)
        {
            check("cv_segmentation_consonant_protected",
                row.segments[0].role == NativeSegmentRole::consonant && !row.segments[0].stretchable);
            check("cv_segmentation_consonant_ends_at_annotated_boundary",
                near(row.segments[0].sourceEndSeconds, 1.10));
            check("cv_segmentation_vowel_is_stretchable",
                row.segments[1].role == NativeSegmentRole::vowel && row.segments[1].stretchable);
        }
        check("cv_segmentation_keeps_outer_source_bounds",
            near(row.regionStartSeconds, 1.00) && near(row.regionEndSeconds, 1.50));
        SampleRegionSetting pure;
        pure.name = "a"; pure.regionStartSeconds = 2.0; pure.regionEndSeconds = 2.4; pure.alignmentSeconds = 2.2;
        pure.fixedDurationSeconds = 0;
        check("pure_vowel_is_not_force_split", !applyCvvcCvSegments(pure, error));
        check("pure_vowel_unchanged", pure.segments.empty() && near(pure.alignmentSeconds, 2.2));
    }
    // ---- typed VC transition between two kept rows ---------------------------
    {
        SampleRegionSetting vowelRow; vowelRow.name = "a"; vowelRow.regionStartSeconds = 2.0; vowelRow.regionEndSeconds = 2.2;
        SampleRegionSetting consonantRow; consonantRow.name = "k"; consonantRow.regionStartSeconds = 2.2; consonantRow.regionEndSeconds = 2.35;
        const auto build = buildCvvcTransition(vowelRow, 2.0, 2.2, consonantRow, 2.2, 2.35, 2.35, 2.30, "a_x", "p_trans");
        check("transition_built", build.ready);
        if (build.ready)
        {
            check("transition_is_typed_region", build.row.pronunciationKind == PronunciationKind::transition);
            check("transition_has_interior_boundary",
                build.row.nativeTransition && near(build.row.nativeTransition->boundarySourceSeconds, 2.2));
            check("transition_cut_excludes_burst", build.row.regionEndSeconds < 2.30);
            check("transition_has_two_segments", build.row.segments.size() == 2);
            check("transition_identity_is_explicit",
                build.row.materialRegionId == "p_trans" && build.row.materialAudioId == "a_x");
            check("transition_starts_at_cvvc_offset", near(build.row.regionStartSeconds, 2.08));
            check("transition_alias_uses_exact_phones", build.row.name == "a_k");
        }
    }
    // End-to-end regression for the screenshot: de -> su -> a used to lose e_s
    // because the importer looked at the a AFTER su rather than u INSIDE su.
    {
        using IO = CommunityDatasetIO;
        const auto root = output.getChildFile("cvvc-dataset-" + juce::Uuid().toString());
        root.getChildFile("wavs").createDirectory();
        const auto wav = root.getChildFile("wavs/fixture.wav");
        juce::WavAudioFormat format; auto stream = wav.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(),48000,1,16,{},0) : nullptr);
        juce::AudioBuffer<float> pcm(1,48000); pcm.clear();
        for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,.08f*float(std::sin(i*.03)));
        check("fixture_audio", writer && writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples())); writer.reset();
        root.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nfixture,d e s u a ny a sh i,.02 .08 .04 .10 .10 .006 .10 .04 .10\n");
        root.getChildFile("dictionary.json").replaceWithText(R"({"syllables":{"de":["d","e"],"su":["s","u"],"a":["a"],"nya":["ny","a"],"shi":["sh","i"]},"vowels":["e","u","a","i"],"consonants":["d","s","ny","sh"],"special":["SP","AP","EP","GS","cl"]})");
        IO::Dataset data; IO::Dictionary dictionary; IO::Report report; IO::Plan plan; IO::Options options;
        options.confirmNucleusAsAlignmentAndConsonant=true; options.specials=IO::Specials::preserveDeclaredEvents;
        options.autoSelectPronunciations=true; options.cvvcSegmentation=true; options.cvvcTransitions=true;
        const bool planned=IO::read(root,data,report) && IO::readDictionary(root.getChildFile("dictionary.json"),dictionary,report)
            && IO::planImport(data,dictionary,{},options,plan,report);
        error=report.errors.joinIntoString("; "); check("real_cvvc_dataset_planned",planned);
        if(planned)
        {
            const auto& base=plan.document.audio.front(); int bridges=0; juce::StringArray aliases;
            for(const auto& row:base.rows)if(row.nativeTransition){++bridges;aliases.add(row.name);}
            check("all_three_real_vc_pairs_registered",bridges==3 && aliases.contains("e_s") && aliases.contains("a_ny") && aliases.contains("a_sh"));
            auto facts=base.sourceAnnotation.getProperty("viewRows",{});
            bool proved=true, rejected=false;
            if(const auto* values=facts.getArray())for(const auto& fact:*values)
                for(const auto& row:base.rows)if(row.materialRegionId==fact.getProperty("rowId",{}).toString())
                {
                    proved &= validateCvvcTransitionEvidence(row,fact,base.sourceAnnotation,plan.document.sourceProvenance,error);
                    auto changed=row;changed.regionEndSeconds+=.002;
                    rejected |= !validateCvvcTransitionEvidence(changed,fact,base.sourceAnnotation,plan.document.sourceProvenance,error);
                }
            check("raw_phone_witnesses_revalidate",proved);check("edited_bridge_cannot_retain_physical_proof",rejected);
            NativeContextMaterialViews::Options viewOptions;viewOptions.contextual=false;viewOptions.bridges=false;
            NativeContextMaterialViews::Report views;
            check("only_internal_vowel_body_projection",NativeContextMaterialViews::append(plan,viewOptions,views,error)
                &&views.contextual==0&&views.bridges==0&&views.vowelBodies==4);
            check("fixture_published_atomically",IO::publish(plan,report));
            ProjectData score;TrackData track;track.id="cvvc-track";track.pitchAlgorithm=PitchAlgorithm::world;
            ClipData clip;clip.id="score";clip.durationSeconds=2.;
            NoteData de;de.id="de-note";de.label="de";de.startSeconds=.5;de.durationSeconds=.5;de.midiNote=60;
            NoteData su=de;su.id="su-note";su.label="su";su.startSeconds=1.;clip.notes={de,su};track.clips={clip};score.tracks={track};
            NativeAutoMaterialIndex::Options indexOptions;indexOptions.maximumChainNotes=1;
            NativeAutoMaterialIndex::Prepared indexed;
            const bool indexedOk=NativeAutoMaterialIndex::prepare(score,track.id,{},{{root,UtauMode::classic}},indexOptions,indexed,error);
            check("actual_index_accepts_imported_cvvc_facts",indexedOk);
            if(indexedOk)
            {
                check("short_OTO_style_VC_cannot_masquerade_as_complete_C",indexed.bridges.empty());
                const bool resolved=NativeAutoMaterialIndex::resolve(indexed,error);
                // This legacy fixture ALSO inserts overlapping short VC rows in
                // the base variant. They interrupt its actual ordered-chain
                // proof; never waive Catalog continuity just to keep a green test.
                check("legacy_mixed_base_rejects_unproved_direct_CV_route",!resolved&&indexed.bridgeChoices.empty());
            }
            const auto nativeRoot=output.getChildFile("native-full-C-"+juce::Uuid().toString());nativeRoot.getChildFile("wavs").createDirectory();
            wav.copyFileTo(nativeRoot.getChildFile("wavs/fixture.wav"));
            // Independent native-chain fixture keeps >=240ms V for a 500ms
            // score interval (<=2.5x); the original 80/100ms geometry fixture
            // above intentionally remains unchanged. Quality-1 stays enabled.
            nativeRoot.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nfixture,d e s u a ny a sh i,.02 .24 .04 .24 .10 .006 .10 .04 .10\n");
            root.getChildFile("dictionary.json").copyFileTo(nativeRoot.getChildFile("dictionary.json"));
            auto nativeOptions=options;nativeOptions.cvvcTransitions=false;
            IO::Dataset nativeData;IO::Dictionary nativeDictionary;IO::Report nativeReport;IO::Plan nativePlan;
            NativeContextMaterialViews::Options nativeViews;
            nativeViews.contextual=false;nativeViews.bridges=true;nativeViews.minimumPrefixSeconds=.001;nativeViews.prefixFraction=.6;
            NativeContextMaterialViews::Report nativeViewReport;
            const bool nativePublished=IO::read(nativeRoot,nativeData,nativeReport)
                &&IO::readDictionary(nativeRoot.getChildFile("dictionary.json"),nativeDictionary,nativeReport)
                &&IO::planImport(nativeData,nativeDictionary,{},nativeOptions,nativePlan,nativeReport)
                &&NativeContextMaterialViews::append(nativePlan,nativeViews,nativeViewReport,error)&&IO::publish(nativePlan,nativeReport);
            if(!nativePublished)error+=nativeReport.errors.joinIntoString("; ");
            check("native_projection_keeps_base_chain_and_full_C_bridges",nativePublished&&nativeViewReport.bridges==3);
            NativeAutoMaterialIndex::Prepared continuous;
            if(nativePublished)
            {
                const bool ready=NativeAutoMaterialIndex::prepare(score,track.id,{},{{nativeRoot,UtauMode::classic}},indexOptions,continuous,error)
                    &&NativeAutoMaterialIndex::resolve(continuous,error);
                check("genuine_continuous_recording_needs_no_duplicate_VC",ready&&continuous.bridgeChoices.empty()&&continuous.choices.size()==2);
                if(ready&&continuous.choices.size()==2)
                {
                    ProjectModel model;model.resetDocument(score);
                    const auto applied=model.applyAutomaticMaterialSources(continuous.choices,continuous.bridgeChoices,model.revisionNumber(),error,true);
                    check("continuous_partial_cut_applied_by_real_model",!applied.rejected&&applied.changed);
                }
            }
        }
    }
    // Optional actual bank: run the SAME Index/Model transaction read-only on
    // real registrations, not just the synthetic unit geometry above.
    const juce::File realBank(juce::SystemStats::getEnvironmentVariable("HACHI_CVVC_LIBRARY_ROOT", {}));
    if(realBank.isDirectory())
    {
        ProjectData score;TrackData track;track.id="real-vc-track";track.pitchAlgorithm=PitchAlgorithm::world;
        ClipData clip;clip.id="real-score";clip.durationSeconds=3.;
        NoteData de;de.id="real-de";de.label="de";de.startSeconds=1.;de.durationSeconds=.5;de.midiNote=60;
        NoteData su=de;su.id="real-shi";su.label="shi";su.startSeconds=1.5;clip.notes={de,su};track.clips={clip};score.tracks={track};
        NativeAutoMaterialIndex::Options options;options.maximumChainNotes=1;
        NativeAutoMaterialIndex::Prepared prepared;
        const bool ready=NativeAutoMaterialIndex::prepare(score,track.id,{},{{realBank,UtauMode::classic}},options,prepared,error);
        check("real_bank_index_ready",ready);
        if(ready)
        {
            int verified=0;for(const auto& fact:prepared.facts)if(fact.kind=="VC"&&fact.sourceTruthKnown)++verified;
            log+="real_bank_verified_VC_facts="+juce::String(verified)+" eligible_de_shi_bridges="+juce::String(int(prepared.bridges.size()))+"\n";
            check("real_bank_has_verified_and_eligible_VC",verified>0&&!prepared.bridges.empty());
            const bool resolved=NativeAutoMaterialIndex::resolve(prepared,error);
            check("real_bank_VC_selected",resolved&&!prepared.bridgeChoices.empty());
            if(resolved&&!prepared.bridgeChoices.empty())
            {
                ProjectModel model;model.resetDocument(score);
                const auto report=model.applyAutomaticMaterialSources(prepared.choices,prepared.bridgeChoices,model.revisionNumber(),error,true);
                check("real_bank_VC_actual_Model_commit",!report.rejected&&report.changed);
                const auto saved=output.getChildFile("real-bank-vc-binding.hjpx");ProjectModel cold;
                check("real_bank_binding_cold_read",model.save(saved,error)&&cold.load(saved,error)
                    &&!cold.snapshot().nativeVirtualGroups.empty());
            }
        }
    }
    std::cout << log;
    output.getChildFile("cvvc-position.txt").replaceWithText(log);
    return ok;
}
}
