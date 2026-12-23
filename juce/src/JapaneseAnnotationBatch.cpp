#include "JapaneseAnnotationBatch.h"
#include "MaterialSourceAnalysisCache.h"
#include <juce_cryptography/juce_cryptography.h>
#include <set>

namespace hachi
{
namespace
{
// Linguistic timing and acoustic observations have different cardinalities.
// Measure the TIFA nucleus only, never count a /sh/ or /ch/ as a missed F0.
juce::String reviewNucleus(const JapaneseAutoAnnotation::Result& r,size_t i,
                          const backend::AnalysisResult& facts,int& reviewCount)
{
    const int v=r.sequence.syllables[i].vowelPhone;
    if(v<0)return "closure: protected";
    const auto& phone=r.alignment.phones.at(size_t(v));
    const double a=phone.startSeconds,b=phone.endSeconds;
    int overlaps=0,frames=0;std::vector<float> pitch;
    for(const auto& n:facts.notes)
        if(!n.nativeUnpitched&&std::min(b,n.startSeconds+n.durationSeconds)-std::max(a,n.startSeconds)>.000001)++overlaps;
    for(const auto& n:facts.sourcePitchNotes)
    {
        if(n.startSeconds+n.durationSeconds<a||n.startSeconds>=b)continue;
        auto point=std::lower_bound(n.contour.begin(),n.contour.end(),a-n.startSeconds,[](const auto& p,double t){return p.timeSeconds<t;});
        for(;point!=n.contour.end()&&point->timeSeconds+n.startSeconds<b;++point)
        {
            ++frames;const auto midi=n.sourceMidiCenter+point->relativeCents*.01f;
            if(point->voiced&&n.sourceMidiCenter>=0&&std::isfinite(midi)&&midi>0&&midi<=127)pitch.push_back(midi);
        }
    }
    juce::String text="GAME="+juce::String(overlaps)+" FCPE="+juce::String(int(pitch.size()))+"/"+juce::String(frames);
    if(!pitch.empty())
    {
        std::sort(pitch.begin(),pitch.end());const auto mid=pitch.size()/2;
        text+=" MIDI="+juce::String(.5*(pitch[mid]+pitch[(pitch.size()-1)/2]),2);
    }
    text+=" TIFA-cos="+juce::String(phone.cosineAgreement,3);
    juce::StringArray reasons;
    if(!frames)reasons.add("no F0 coverage");
    else if(pitch.empty())reasons.add(phone.phone=="u"||phone.phone=="i"?"possible devoicing":"UV nucleus");
    if(overlaps>1)reasons.add("multiple notes; keep vowel intact");
    if(!overlaps&&!pitch.empty())reasons.add("F0 outside GAME notes");
    if(!reasons.isEmpty()){++reviewCount;text+=" REVIEW: "+reasons.joinIntoString("; ");}
    return text;
}
}
bool JapaneseAnnotationBatch::preview(const Input& input,Plan& output,juce::String& error,
    const backend::AnnotationCancel& cancel,const std::function<void(const juce::String&)>& progress)
{
    error.clear();Plan plan;plan.root=input.root;plan.mode=input.mode;
    if(!JapaneseAutoAnnotation::planMode(input.mode,plan.stagePlan,error))return false;
    if(!plan.root.isDirectory()){error="Choose an existing material folder";return false;}
    plan.manifest=plan.root.getChildFile("otto.ini");
    // Recognition-only never constructs a publication candidate and must not
    // require a valid/migrated annotation document merely to obtain text.
    if(plan.stagePlan.canPublish)
    {
        if(plan.manifest.existsAsFile())
        {if(!OttoMaterialIO::loadDocument(plan.manifest,plan.candidate,error))return false;}
        else for(const auto& entry:juce::RangedDirectoryIterator(plan.root,true,"*.ini",juce::File::findFiles))
        {
            const auto name=entry.getFile().getFileName().toLowerCase();
            if(name=="oto.ini"||name=="oto.jie.ini"||name=="oto4.ini"||name=="otomou.ini")
            {error="Migrate the legacy OTO folder with the existing migration action before Japanese annotation; original annotations will not be shadowed";return false;}
        }
    }
    auto files=input.recordings;
    if(files.empty())
    {
        for(const auto& entry:juce::RangedDirectoryIterator(plan.root,true,"*",juce::File::findFiles))
        {
            if(cancel&&cancel()){error="Annotation cancelled";return false;}
            const auto file=entry.getFile();
            if(file.hasFileExtension("wav;flac;aif;aiff"))files.push_back(file);
            if(files.size()>10000){error="Annotation folder contains too many recordings";return false;}
        }
        std::sort(files.begin(),files.end(),[](const auto& a,const auto& b){return a.getFullPathName()<b.getFullPathName();});
    }
    if(files.empty()){error="No supported recordings in the selected folder";return false;}
    const bool manualMode=input.mode==JapaneseAutoAnnotation::InferenceMode::alignOnly;
    if(manualMode&&!input.correctedTokens.isEmpty()&&files.size()!=1)
    {error="Explicit transcript correction is only available for the current recording";return false;}
    if(input.focusAudio!=juce::File{})
    {
        if(std::find(files.begin(),files.end(),input.focusAudio)==files.end())
        {error="The focused recording is outside this inference request";return false;}
        plan.focusAudio=input.focusAudio;
    }
    else if(files.size()==1)plan.focusAudio=files.front();
    std::set<juce::String> visited;
    auto config=input.acoustics.value_or(backend::AnalysisConfig{});config.preserveFullSourcePitch=true;
    juce::String signature,modelIssue;
    if(input.acoustics&&plan.stagePlan.canPublish)
    {
        signature=MaterialSourceAnalysisCache::signature(config,modelIssue);
        if(signature.isEmpty())plan.report+="GAME/FCPE models unavailable; only verified stored facts may be used. "+modelIssue+"\n";
    }
    for(std::size_t i=0;i<files.size();++i)
    {
        if(cancel&&cancel()){error="Annotation cancelled";return false;}
        const auto& file=files[i];
        if(!file.existsAsFile()||!file.isAChildOf(plan.root))
        {error="Recording is missing or outside the selected material folder";return false;}
        if(!visited.insert(file.getFullPathName().toLowerCase()).second)
        {error="Duplicate recording in annotation request";return false;}
        juce::StringArray manual;
        if(manualMode)
        {
            const auto found=input.manualInputs.find(file.getFullPathName());
            if(found!=input.manualInputs.end())manual=found->second;
            else if(files.size()==1)manual=input.correctedTokens;
        }
        JapaneseAutoAnnotation::Result result,lastStages;
        const auto recognized=[&](const JapaneseAutoAnnotation::Result& snapshot)
        {
            if(snapshot.normalizedSyllables.isEmpty())return;
            const auto found=std::find_if(plan.recognitions.begin(),plan.recognitions.end(),[&](const auto& old){return old.audio==snapshot.audio;});
            if(found==plan.recognitions.end())plan.recognitions.push_back(snapshot);else *found=snapshot;
        };
        const bool inferred=JapaneseAutoAnnotation::infer(file,input.modelRoot,input.execution,input.mode,manual,result,error,cancel,
            [&](const juce::String& stage){if(progress)progress(juce::String(int(i+1))+"/"+juce::String(int(files.size()))+" "+file.getFileName()+": "+stage);},
            recognized,[&](const JapaneseAutoAnnotation::Result& snapshot){lastStages=snapshot;});
        plan.audioLoadCount+=lastStages.audioLoadCount;plan.asrCallCount+=lastStages.asrCallCount;plan.alignmentCallCount+=lastStages.alignmentCallCount;
        if(!inferred)
        {
            if(cancel&&cancel()){error="Annotation cancelled";return false;}
            plan.failures.add(file.getRelativePathFrom(plan.root)+": "+error);error.clear();continue;
        }
        plan.report+=file.getRelativePathFrom(plan.root)+"\nASR raw: "+result.recognizedTokens.joinIntoString(" ")
            +"\nSyllables: "+result.normalizedSyllables.joinIntoString(" ")+"\nPhones: "+result.sequence.phones.joinIntoString(" ")+"\n";
        if(!plan.stagePlan.canPublish)
        {
            plan.report+="Recognition-only: no alignment, rows or OTTO publication candidate. ASR="+result.asrBackend+"\n\n";
            continue;
        }
        if(!result.ready||result.rows.empty()){error="Inference did not produce validated aligned annotation rows";return false;}
        // Explicit aligned operations add siblings, never overwrite authored rows.
        if(std::any_of(plan.candidate.audio.begin(),plan.candidate.audio.end(),[&](const auto& old){return old.id==result.audioId;}))
            result.audioId+="_"+juce::Uuid().toString().removeCharacters("-").substring(0,12);
        for(auto& row:result.rows)row.materialAudioId=result.audioId;
        if(!OttoMaterialIO::replaceAudios(plan.candidate,plan.manifest,
            {{file,result.rows,result.audioId,std::nullopt,juce::String("ja")}},error))return false;
        backend::AnalysisResult facts;bool hasFacts=false;
        if(input.acoustics)
        {
            juce::String issue;
            hasFacts=MaterialSourceAnalysisCache::lookup(plan.candidate,plan.manifest,file,result.sourceFingerprint,signature,facts,issue)
                &&facts.status.gameModel==config.gameModel&&!facts.sourcePitchNotes.empty();
            if(hasFacts){++plan.acousticHits;plan.report+="GAME/FCPE: verified cache\n";}
            else if(signature.isNotEmpty())
            {
                if(cancel&&cancel()){error="Annotation cancelled";return false;}
                if(progress)progress("GAME + FCPE: "+file.getFileName());
                ++plan.acousticCalls;issue.clear();facts=backend::AnalysisService::analyse(file,config,issue,{});
                if(cancel&&cancel()){error="Annotation cancelled";return false;}
                juce::String encoded;
                hasFacts=issue.isEmpty()&&MaterialSourceAnalysisCache::encode(file,result.sourceFingerprint,signature,facts,encoded,issue);
                if(hasFacts)
                {
                    plan.report+="GAME/FCPE: measured on original source\n";
                    if(!MaterialSourceAnalysisCache::store(plan.candidate,plan.manifest,file,encoded,issue))
                        plan.report+="Analysis not cached: "+issue+"\n";
                }
            }
            if(!hasFacts)plan.report+="TIFA only; acoustic evidence unavailable: "+issue+"\n";
        }
        size_t rowIndex=0;
        for(const auto& row:result.rows)
        {
            plan.report+=row.name+" ["+juce::String(row.regionStartSeconds,3)+", "+juce::String(row.regionEndSeconds,3)
                +"] P "+juce::String(row.alignmentSeconds,3)+" C "+juce::String(row.regionStartSeconds+row.fixedDurationSeconds,3)
                +" overlap "+juce::String(row.overlapSeconds,3);
            if(hasFacts)plan.report+="  "+reviewNucleus(result,rowIndex,facts,plan.reviewRows);
            ++rowIndex;plan.report+="\n";
        }
        plan.report+="ASR="+result.asrBackend+"; TIFA="+result.alignmentBackend+"\n\n";
        plan.results.push_back(std::move(result));
    }
    if(!plan.failures.isEmpty())plan.report+="NOT PUBLISHED / NEEDS REVIEW:\n"+plan.failures.joinIntoString("\n")+"\n";
    if(plan.results.empty()&&plan.recognitions.empty())
    {error=plan.failures.isEmpty()?juce::String("No recognition/alignment results were produced"):plan.failures.joinIntoString("\n");return false;}
    if(!plan.results.empty())
    {if(!OttoMaterialIO::validate(plan.candidate,error))return false;plan.ready=true;}
    // Useful normalized text survives TIFA failure, but cannot enable Publish.
    if(plan.results.empty()&&!plan.recognitions.empty()&&plan.stagePlan.runAlignment)
        plan.report+="Recognized/normalized text is available for correction; alignment has not produced publishable rows.\n";
    output=std::move(plan);return true;
}

bool JapaneseAnnotationBatch::verifyAppend(const Plan& plan,juce::String& error)
{
    error.clear();
    const auto reject=[&](const char* text){error=text;return false;};
    if(!plan.ready||plan.results.empty()||!plan.root.isDirectory()||plan.manifest!=plan.root.getChildFile("otto.ini"))
        return reject("Invalid annotation destination or preview");
    OttoMaterialIO::Document expected;
    if(plan.manifest.existsAsFile()&&!OttoMaterialIO::loadDocument(plan.manifest,expected,error))return false;
    if(expected.existed!=plan.candidate.existed||expected.fingerprint!=plan.candidate.fingerprint)
        return reject("Material manifest changed since preview");
    if(!expected.existed&&plan.root.getChildFile("oto.ini").existsAsFile())return reject("Classic OTO folder requires migration");
    std::set<juce::String> ids;
    for(const auto& old:expected.audio)ids.insert(old.id);
    std::vector<OttoMaterialIO::AudioReplacement> additions;
    std::set<juce::File> recordings;
    for(const auto& result:plan.results){
        if(!result.ready||result.mode!=plan.mode||result.mode==JapaneseAutoAnnotation::InferenceMode::recognizeOnly
            ||result.audioId.isEmpty()||!ids.insert(result.audioId).second||result.rows.empty()||!result.audio.isAChildOf(plan.root))
            return reject("Expected a fresh aligned material variant");
        for(const auto& row:result.rows)if(row.materialAudioId!=result.audioId||row.materialRegionId.isEmpty())
            return reject("Annotation row does not belong to the aligned variant");
        recordings.insert(result.audio);
        additions.push_back({result.audio,result.rows,result.audioId,std::nullopt,juce::String("ja")});
    }
    if(!OttoMaterialIO::replaceAudios(expected,plan.manifest,additions,error))return false;
    auto actual=plan.candidate;
    if(!OttoMaterialIO::validate(actual,error))return false;
    // Only the physical recordings processed by this preview may have a new
    // derived cache. Every authored section, its ordering and source metadata
    // must match the append reconstructed from the aligned results.
    for(auto* doc:{&expected,&actual})for(auto& audio:doc->audio)
        if(recordings.contains(plan.root.getChildFile(audio.relativePath)))audio.analysisCache.clear();
    juce::String before,after;
    if(!OttoMaterialIO::encode(expected,before,error)||!OttoMaterialIO::encode(actual,after,error))return false;
    return before==after||reject("Annotation candidate is not an exact append");
}

bool JapaneseAnnotationBatch::publish(Plan& plan,juce::String& error,const backend::AnnotationCancel& cancel)
{
    if(plan.mode==JapaneseAutoAnnotation::InferenceMode::recognizeOnly
        ||std::any_of(plan.results.begin(),plan.results.end(),[](const auto& result){return result.mode==JapaneseAutoAnnotation::InferenceMode::recognizeOnly;}))
    {error="Recognition-only results cannot publish OTTO annotations; run alignment first";return false;}
    if(!plan.ready||plan.results.empty()){error="Create a fresh aligned annotation preview first";return false;}
    if(cancel&&cancel()){error="Annotation cancelled";return false;}
    if(!verifyAppend(plan,error))return false;
    for(const auto& result:plan.results)
    {
        if(cancel&&cancel()){error="Annotation cancelled";return false;}
        if(!result.audio.existsAsFile()||juce::SHA256(result.audio).toHexString()!=result.sourceFingerprint)
        {error="Recording changed since preview; no annotations were published";return false;}
    }
    if(cancel&&cancel()){error="Annotation cancelled";return false;}
    if(!OttoMaterialIO::saveDocument(plan.manifest,plan.candidate,error))return false;
    plan.ready=false;return true;
}
}
