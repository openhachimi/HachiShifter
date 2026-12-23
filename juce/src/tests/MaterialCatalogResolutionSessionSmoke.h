#pragma once
#include "../MaterialPronunciationCatalog.h"
#include "../OttoMaterialIO.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <map>

namespace hachi
{
// Self-owned files only. Trusted snapshots must be loaded by the session, not
// supplied as Documents. Checks cache counts, exact variants and final hashes.
inline bool runMaterialCatalogResolutionSessionSmoke(const juce::File& output)
{
    using C=MaterialPronunciationCatalog;const auto root=output.getChildFile("catalog-session-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass)
    {ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+(pass||error.isEmpty()?juce::String{}:" | "+error)+"\n";};
    const auto wave=[](const juce::File& file)
    {
        if(file.getParentDirectory().createDirectory().failed())return false;
        auto stream=file.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,float(.1*std::sin(i*.03)));
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto a=root.getChildFile("nativeA"),b=root.getChildFile("nativeB"),classic=root.getChildFile("classic");
    const auto aa=a.getChildFile("a.wav"),ab=a.getChildFile("sub/a.wav"),ba=b.getChildFile("a.wav"),ca=classic.getChildFile("a.wav");
    check("owned_audio_fixtures",wave(aa)&&wave(ab)&&wave(ba)&&wave(ca));
    const auto row=[](const char* audioId,const char* id,const char* alias,double start,double end)
    {SampleRegionSetting r;r.materialAudioId=audioId;r.materialRegionId=id;r.name=alias;r.regionStartSeconds=start;r.regionEndSeconds=end;r.alignmentSeconds=start+.04;r.fixedDurationSeconds=.04;return r;};
    auto primary=row("variantA","rowA","same",.1,.3);primary.additionalAliases={"secondary"};
    auto next=row("variantA","rowNext","next",.3,.5);
    auto sibling=row("variantSibling","rowSibling","same",.4,.7);
    auto other=row("variantOther","rowOther","same",.2,.6);
    OttoMaterialIO::Document da,db;da.audio={{"variantA","a.wav",{primary,next}},
        {"variantSibling","a.wav",{sibling}},{"variantOther","sub/a.wav",{other}}};
    auto foreign=row("variantA","rowA","same",.25,.65);db.audio={{"variantA","a.wav",{foreign}}};
    const auto ma=a.getChildFile("otto.ini"),mb=b.getChildFile("otto.ini"),oto=classic.getChildFile("oto.ini");
    check("owned_native_manifests",OttoMaterialIO::saveDocument(ma,da,error)&&OttoMaterialIO::saveDocument(mb,db,error));
    check("owned_classic_manifest",oto.replaceWithText("a.wav=classic,100,100,-500,80,20\na.wav=classic-alt,200,100,-400,60,20\n"));
    std::map<juce::String,juce::String> hashes;
    for(const auto& file:{aa,ab,ba,ca,ma,mb,oto})hashes[file.getFullPathName()]=juce::SHA256(file).toHexString();
    const auto indexed=C::index({{a},{b},{classic}});check("index_native_siblings_secondary_and_classic",indexed.ok()&&indexed.entries.size()==8);
    C::Entry selectedA,secondary,selectedSibling,selectedClassic;
    for(const auto& e:indexed.entries)
    {
        if(e.root==a&&e.audioId=="variantA"&&e.alias=="same")selectedA=e;
        if(e.root==a&&e.alias=="secondary")secondary=e;
        if(e.root==a&&e.audioId=="variantSibling")selectedSibling=e;
        if(e.root==classic&&e.alias=="classic")selectedClassic=e;
    }
    OttoMaterialIO::Document expected;check("prepare_expected_bytes",OttoMaterialIO::loadDocument(ma,expected,error));
    C::ResolutionSession session;check("session_self_loads_and_checks_prepare_bytes",session.expectManifest(ma,expected.fingerprint,error));
    bool equivalent=true;C::SharedRows firstRows,secondaryRows,siblingRows;
    for(const auto& e:indexed.entries)
    {
        C::Entry one,many;std::vector<SampleRegionSetting> oldRows;C::SharedRows shared;
        const bool oneOk=C::resolve(e,one,error,&oldRows),manyOk=session.resolve(e,many,error,&shared);
        equivalent&=oneOk&&manyOk&&shared&&oldRows.size()==shared->size()&&one.alias==many.alias
            &&one.audioId==many.audioId&&one.regionId==many.regionId&&one.row.regionStartSeconds==many.row.regionStartSeconds
            &&one.row.regionEndSeconds==many.row.regionEndSeconds;
        if(oneOk&&manyOk&&shared)
        {
            OttoMaterialIO::Document x,y;x.audio={{many.audioId,e.audio.getFileName(),oldRows}};y.audio={{many.audioId,e.audio.getFileName(),*shared}};
            juce::String sx,sy;equivalent&=OttoMaterialIO::encode(x,sx,error)&&OttoMaterialIO::encode(y,sy,error)&&sx==sy;
        }
        if(e.root==a&&e.audioId=="variantA"&&e.alias=="same")firstRows=shared;
        if(e.root==a&&e.alias=="secondary")secondaryRows=shared;
        if(e.root==a&&e.audioId=="variantSibling")siblingRows=shared;
    }
    check("one_shot_wrapper_and_session_rows_aliases_identical",equivalent);
    check("same_variant_shares_one_immutable_vector",firstRows&&firstRows==secondaryRows&&firstRows->size()==2);
    check("same_path_siblings_never_mix_full_rows",siblingRows&&siblingRows!=firstRows&&siblingRows->size()==1
        &&siblingRows->front().materialAudioId=="variantSibling");
    check("imported_audio_SHA_uses_actual_trusted_snapshot",session.expectAudioSHA(aa,hashes.at(aa.getFullPathName()),error));
    auto forged=selectedA;forged.row.regionEndSeconds=999;C::Entry trusted;
    check("caller_row_cannot_replace_canonical_trusted_file",session.resolve(forged,trusted,error)&&trusted.row.regionEndSeconds==primary.regionEndSeconds);
    const auto stats=session.statistics();
    check("each_modern_manifest_loaded_once_not_per_variant",stats.manifestLoads==2);
    check("headers_shared_per_physical_audio_and_classic_conversion",stats.audioHeaderReads==4&&stats.classicReads==1);
    check("final_full_hash_guard",session.finish(error,true)&&session.statistics().finalFileHashes>=7);
    C::Entry sentinel;sentinel.alias="unchanged";C::SharedRows sentinelRows=firstRows;
    auto wrongAlias=selectedA;wrongAlias.alias="absent";
    check("wrong_alias_fails_without_touching_outputs",!session.resolve(wrongAlias,sentinel,error,&sentinelRows)&&sentinel.alias=="unchanged"&&sentinelRows==firstRows);
    auto wrongId=selectedA;wrongId.audioId="missing";
    check("wrong_audioId_never_falls_back_to_alias",!session.resolve(wrongId,sentinel,error));
    auto wrongPath=selectedA;wrongPath.audio=ab;
    check("audioId_must_belong_to_exact_root_relative_path",!session.resolve(wrongPath,sentinel,error));
    auto wrongFormat=selectedA;wrongFormat.format=C::Format::classicOto;
    check("governing_format_cannot_be_forged",!session.resolve(wrongFormat,sentinel,error));
    C::ResolutionSession wrongExpected;juce::MemoryBlock fakeBytes("not-a-caller-document",21);
    check("caller_bytes_are_only_expected_guard_not_trusted_Document",!wrongExpected.expectManifest(ma,fakeBytes,error)
        &&wrongExpected.statistics().manifestLoads==1&&wrongExpected.expectManifest(ma,expected.fingerprint,error));
    const auto roundoff=root.getChildFile("roundoff");check("roundoff_audio_fixture",wave(roundoff.getChildFile("a.wav")));
    auto edge=row("roundoff","edge","edge",0,std::nextafter(1.,2.));OttoMaterialIO::Document edgeDoc;
    edgeDoc.audio={{"roundoff","a.wav",{edge}}};
    const bool edgeSaved=OttoMaterialIO::saveDocument(roundoff.getChildFile("otto.ini"),edgeDoc,error);
    const auto edgeIndex=C::index({{roundoff}});C::ResolutionSession edgeSession;C::Entry edgeResolved;
    check("sub_sample_decimal_roundoff_does_not_reject_valid_EOF",edgeSaved&&edgeIndex.entries.size()==1
        &&edgeSession.resolve(edgeIndex.entries.front(),edgeResolved,error)&&edgeSession.finish(error));
    // Native logical validity does not prove physical coverage: inspect ALL rows
    // in the selected variant, even if its requested row is physically valid.
    const auto bounds=root.getChildFile("bounds");check("physical_bound_fixture",wave(bounds.getChildFile("a.wav")));
    auto good=row("bound","good","good",0,.3),bad=row("bound","bad","bad",.3,1.2);
    OttoMaterialIO::Document beyond;beyond.audio={{"bound","a.wav",{good,bad}}};
    check("logically_valid_out_of_PCM_fixture",OttoMaterialIO::saveDocument(bounds.getChildFile("otto.ini"),beyond,error));
    const auto bounded=C::index({{bounds}});C::Entry goodSelected;
    for(const auto& e:bounded.entries)if(e.alias=="good")goodSelected=e;
    C::ResolutionSession physical;
    check("unselected_bad_row_in_variant_still_rejects_physical_bounds",bounded.ok()&&!physical.resolve(goodSelected,sentinel,error));
    const auto invalid=root.getChildFile("invalid");check("bad_manifest_audio_fixture",wave(invalid.getChildFile("a.wav")));
    check("bad_manifest_fixture",invalid.getChildFile("otto.ini").replaceWithText("[otto]\nversion=999\nunit=ms\n")
        &&invalid.getChildFile("oto.ini").replaceWithText("a.wav=fallback,0,100,-500,80,20\n"));
    auto invalidEntry=selectedA;invalidEntry.root=invalid;invalidEntry.manifest=invalid.getChildFile("otto.ini");invalidEntry.audio=invalid.getChildFile("a.wav");
    C::ResolutionSession invalidSession;
    check("bad_native_manifest_never_invokes_classic_fallback",!invalidSession.resolve(invalidEntry,sentinel,error)&&invalidSession.statistics().classicReads==0);
    bool unchanged=true;for(const auto& [path,sha]:hashes)unchanged&=juce::SHA256(juce::File(path)).toHexString()==sha;
    check("all_resolution_was_read_only",unchanged);
    // Fixture edits ONLY below. Same size + restored mtime must still be caught
    // by finish(), rather than a caller incorrectly trusting cheap stat checks.
    const auto originalText=ma.loadFileAsString();const auto originalTime=ma.getLastModificationTime();
    C::ResolutionSession edited;C::Entry current;
    const bool cached=edited.resolve(selectedA,current,error);
    const auto changedText=originalText.replace("same","tame");
    // Raw bytes: File::replaceWithText's platform newline policy must not turn
    // the LF manifest into CRLF and accidentally test a SIZE change instead.
    const bool changed=ma.replaceWithData(changedText.toRawUTF8(),changedText.getNumBytesAsUTF8())
        &&ma.setLastModificationTime(originalTime)&&ma.getSize()==originalText.getNumBytesAsUTF8();
    check("same_size_same_mtime_manifest_edit_caught_by_finish_SHA",cached&&changed&&edited.checkFresh(error)&&!edited.finish(error,true));
    check("restore_own_manifest_fixture",ma.replaceWithData(originalText.toRawUTF8(),originalText.getNumBytesAsUTF8())&&ma.setLastModificationTime(originalTime));
    C::ResolutionSession audioChanged;const bool audioCached=audioChanged.resolve(selectedA,current,error);
    juce::MemoryBlock pcmBytes;aa.loadFileAsData(pcmBytes);auto mutated=pcmBytes;
    if(mutated.getSize())static_cast<unsigned char*>(mutated.getData())[mutated.getSize()-1]^=1;
    const auto audioTime=aa.getLastModificationTime();const bool changedAudio=aa.replaceWithData(mutated.getData(),mutated.getSize())&&aa.setLastModificationTime(audioTime);
    check("same_header_size_mtime_audio_edit_caught_by_final_SHA",audioCached&&changedAudio&&audioChanged.checkFresh(error)&&!audioChanged.finish(error,true));
    check("restore_own_audio_fixture",aa.replaceWithData(pcmBytes.getData(),pcmBytes.getSize())&&aa.setLastModificationTime(audioTime));
    C::ResolutionSession oldClassic;const bool classicCached=oldClassic.resolve(selectedClassic,current,error);
    check("classic_stale_OTO_edit_fixture",oto.appendText(";changed-source-bytes\n"));
    check("classic_cached_alias_cannot_outlive_source_fingerprint",classicCached&&!oldClassic.finish(error,true)&&!C::resolve(selectedClassic,current,error));
    C::ResolutionSession cancelled([]{return true;});
    check("session_cancel_has_no_partial_success",!cancelled.resolve(selectedA,sentinel,error)&&!cancelled.finish(error));
    const auto written=root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<"material_catalog_resolution_session="<<ok<<"|fixture="<<root.getFullPathName()<<std::endl;
    if(!ok)std::cerr<<log<<std::endl;return ok&&written;
}
}
