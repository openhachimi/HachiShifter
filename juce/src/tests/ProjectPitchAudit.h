#pragma once
#include "../AudioEngine.h"
#include "../ProjectModel.h"
#include "../NativeAutoMaterialPlan.h"
#include "../backend/AnalysisService.h"
#include "../backend/FcpeAnalyzer.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>

namespace hachi
{
// 48 ms normalized difference / periodicity on the raw PCM, 65-1250 Hz. This is
// the same estimator tools/audit-isolated-output-f0.py uses, ported so one run
// can compare FCPE with a measure that does not prefer a strong harmonic.
struct PeriodPitch
{
    bool voiced = false;
    double midi = 0.;
    double periodicity = 0.;
    double levelDb = -200.;
};
inline PeriodPitch estimateOutputPeriod(double rate, const std::vector<float>& pcm, double at)
{
    PeriodPitch result;
    const auto centre = std::size_t(std::llround(at * rate));
    const auto half = std::size_t(std::llround(.024 * rate));
    if (centre < half || centre + half > pcm.size() || half < 8) return result;
    std::vector<double> x(pcm.begin() + long(centre - half), pcm.begin() + long(centre + half));
    double sum = 0.; for (const auto value : x) sum += value;
    const auto mean = sum / double(x.size());
    double energy = 0.; for (auto& value : x) { value -= mean; energy += value * value; }
    result.levelDb = 20. * std::log10(std::max(std::sqrt(energy / double(x.size())), 1.e-12));
    if (result.levelDb < -55. || energy <= 0.) return result;
    const auto high = std::min<long>(long(x.size()) - 2, long(rate / 65.));
    const auto low = std::max<long>(2, long(rate / 1250.));
    if (high <= low) return result;
    // Direct normalized square difference; the window is short, so the O(n*l)
    // search stays cheap and needs no FFT dependency here.
    std::vector<double> nsdf(std::size_t(high) + 2, 0.);
    std::vector<double> prefix(x.size() + 1, 0.);
    for (std::size_t i = 0; i < x.size(); ++i) prefix[i + 1] = prefix[i] + x[i] * x[i];
    const auto count = long(x.size());
    for (long lag = 0; lag <= high; ++lag)
    {
        double correlation = 0.;
        for (long i = 0; i + lag < count; ++i) correlation += x[std::size_t(i)] * x[std::size_t(i + lag)];
        const auto left = prefix[std::size_t(count - lag)];
        const auto right = prefix[std::size_t(count)] - prefix[std::size_t(lag)];
        const auto denominator = std::max(left + right, 1.e-16);
        nsdf[std::size_t(lag)] = 2. * correlation / denominator;
    }
    double best = 0.;
    for (long lag = low; lag <= high; ++lag)
        if (nsdf[std::size_t(lag)] >= nsdf[std::size_t(lag - 1)] && nsdf[std::size_t(lag)] > nsdf[std::size_t(lag + 1)])
            best = std::max(best, nsdf[std::size_t(lag)]);
    if (best < .65) { result.periodicity = best; return result; }
    long chosen = -1;
    for (long lag = low; lag <= high; ++lag)
        if (nsdf[std::size_t(lag)] >= nsdf[std::size_t(lag - 1)] && nsdf[std::size_t(lag)] > nsdf[std::size_t(lag + 1)]
            && nsdf[std::size_t(lag)] >= std::max(.65, .9 * best)) { chosen = lag; break; }
    if (chosen < 0) { result.periodicity = best; return result; }
    const auto a = nsdf[std::size_t(chosen - 1)], b = nsdf[std::size_t(chosen)], c = nsdf[std::size_t(chosen + 1)];
    const auto curve = a - 2. * b + c;
    const auto delta = std::abs(curve) > 1.e-10 ? .5 * (a - c) / curve : 0.;
    const auto period = (double(chosen) + delta) / rate;
    if (!(period > 0.)) { result.periodicity = best; return result; }
    result.voiced = true;
    result.periodicity = b;
    result.midi = 69. + 12. * std::log2(1. / (period * 440.));
    return result;
}

// Per-note intonation audit of the ACTUAL rendered audio.
//
// The delivered project is exported one compose track at a time, so the measured
// F0 belongs to one voice instead of a mix of sources, then every ordinary note
// is compared with the pitch its score asks for. This is the number the ear
// hears as "out of tune": the median deviation of the note body, plus the
// largest step inside a note, which is what a disordered pitch line sounds like.
struct ProjectPitchAuditOptions
{
    bool sourceExpression = false; // also report the slow/fast split
    double bodyBeginSeconds = .030; // skip the consonant/attack
    double bodyEndSeconds = .025;   // skip the release
    double minimumBodySeconds = .040;
};

inline bool runProjectPitchAudit(const juce::File& projectFile,const juce::File& output,
    ProjectPitchAuditOptions options = {},juce::File fcpeModel = {})
{
    if(output.createDirectory().failed())return false;
    ProjectModel model;juce::String error;
    if(!model.load(projectFile,error)){std::cerr<<error<<std::endl;return false;}
    const auto data=model.snapshot();
    auto config=backend::AnalysisService::configFromEnvironment();config.preserveFullSourcePitch=true;
    if(fcpeModel!=juce::File{})config.fcpeModelPath=fcpeModel;
    const auto status=backend::AnalysisService::status(config);
    if(!status.fcpeModelReady||!status.onnxRuntimeReady)
    {std::cerr<<"An FCPE runtime and model are required for the output measurement"<<std::endl;return false;}

    double projectEndSeconds=0.;
    for(const auto& track:data.tracks)for(const auto& clip:track.clips)
        projectEndSeconds=std::max(projectEndSeconds,clip.startSeconds+clip.audioLength());
    juce::Array<juce::var> perTrack;std::vector<std::pair<double,juce::String>> worst;
    double sumAbs=0.,sumSlow=0.,sumFast=0.,sumPeriodAbs=0.;std::size_t notes=0,over25=0,over50=0,over100=0;
    std::size_t periodNotes=0,periodOver50=0,agreeing=0,fpceOnlyOver50=0,periodUnstable=0;
    double worstStep=0.;juce::String worstStepNote;
    for(std::size_t ti=0;ti<data.tracks.size();++ti)
    {
        const auto& track=data.tracks[ti];
        if(!track.compose||track.accompaniment||track.scoreReferenceOnly)continue;
        bool hasNote=false;
        for(const auto& clip:track.clips)for(const auto& note:clip.notes)
            hasNote=hasNote||(note.pronunciationKind==PronunciationKind::normal&&!note.nativeUnpitched);
        if(!hasNote)continue;
        const auto wav=output.getChildFile("track-"+juce::String(int(ti))+"-"+track.name.replaceCharacter('/','_').replaceCharacter(' ','_')+".wav");
        juce::String exportError;
        // Solo the lane in the data instead of trusting a track filter: the F0
        // measurement must not hear a second voice.
        auto solo=data;solo.tracks={track};
        std::erase_if(solo.nativeVirtualGroups,[&](const auto& group){return group.trackId!=track.id;});
        std::erase_if(solo.logicalTransitions,[&](const auto& annotation)
        {return std::none_of(track.clips.begin(),track.clips.end(),[&](const auto& clip)
            {return std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note)
                {return note.id==annotation.evidence.frontNoteId;});});});
        // A fresh engine per lane: a reused one may still hold the previous
        // project while the new preparation has not started, and exporting then
        // measures the wrong voice entirely.
    
        AudioEngine engine(false);engine.prepareToPlay(257,48000);
        engine.syncProject(solo);
        for(int spin=0;spin<12000;++spin)
        {
            const auto progress=engine.renderProgress();
            if(progress&&*progress<.999999){juce::Thread::sleep(5);continue;}
            if(engine.hasCurrentRenderedAudio())break;
            juce::Thread::sleep(5);
        }
        if(!engine.hasCurrentRenderedAudio())
        {std::cerr<<"lane "<<track.name<<" produced no rendered audio"<<std::endl;return false;}
        // Export may start before project time zero (negative-head support), so
        // measured frame times are audio-relative. Align them with the score.
        const auto preroll=engine.nativeScorePrerollStart();
        // Export the whole song for this lane: a lane-trimmed file cannot be
        // aligned with absolute score times, and every window would then read a
        // neighbouring note.
        if(!engine.exportWav(wav,exportError,{},0.,projectEndSeconds)||!wav.existsAsFile())
        {
            std::cout<<"track="<<track.name<<" export failed: "<<exportError<<std::endl;
            return false;
        }
        std::vector<backend::FcpeFrame> measured;juce::String f0Error;
        const auto got=backend::FcpeAnalyzer::analyse(wav,status.fcpeModelPath,
            {config.inference,config.deviceIndex,juce::jlimit(1,4,juce::SystemStats::getNumCpus()/2)},f0Error,{});
        if(f0Error.isNotEmpty()||got.empty()){std::cerr<<"F0 measurement failed: "<<f0Error<<std::endl;return false;}
        measured=got;
        std::vector<double> times,midis;std::vector<bool> voiced;
        times.reserve(measured.size());midis.reserve(measured.size());voiced.reserve(measured.size());
        for(const auto& p:measured){times.push_back(p.timeSeconds);midis.push_back(double(p.midi));voiced.push_back(p.voiced);}
        // Independent raw-PCM measure of the same audio, so a harmonic chosen by
        // FCPE cannot be mistaken for a real intonation error.
        juce::AudioFormatManager formats;juce::AudioFormatReader* reader=nullptr;std::unique_ptr<juce::AudioFormatReader> owned;
        formats.registerBasicFormats();owned.reset(formats.createReaderFor(wav));
        reader=owned.get();
        std::vector<float> pcm;double sampleRate=48000.;
        if(reader!=nullptr)
        {
            sampleRate=reader->sampleRate;
            const auto frames=int(reader->lengthInSamples);
            juce::AudioBuffer<float> buffer(1,frames);
            reader->read(&buffer,0,frames,0,true,false);
            pcm.assign(buffer.getReadPointer(0),buffer.getReadPointer(0)+frames);
        }
        double periodSpreadCents=-1.;
        const auto periodCents=[&](double from,double to)->std::optional<std::pair<double,double>>
        {
            periodSpreadCents=-1.;
            if(pcm.empty())return {};
            std::vector<double> values;
            for(double t=from;t<=to;t+=.010)
            {
                const auto p=estimateOutputPeriod(sampleRate,pcm,t);
                if(p.voiced&&p.periodicity>=.65)values.push_back(p.midi);
            }
            if(values.size()<3)return {};
            std::sort(values.begin(),values.end());
            periodSpreadCents=(values.back()-values.front())*100.;
            // Stability gate. A window whose periodic frames disagree by more than
            // a semitone carries no single pitch: breathy onsets, overlapping
            // voices and low-level tails all produce high periodicity at drifting
            // lags. Reporting the median there manufactures a confident-looking
            // number that no wide-range estimator reproduces (127.931s and
            // 50.430s in the delivered projects both read +70..+113c this way).
            // "Unmeasured" is the honest answer, so the caller can exclude it.
            if(periodSpreadCents>120.)return {};
            return std::make_pair(values[values.size()/2],double(values.size()));
        };
        double trackSum=0.,trackSlow=0.,trackFast=0.,trackWorstStep=0.;std::size_t trackNotes=0,trackOver50=0;
        for(const auto& clip:track.clips)
            for(const auto& note:clip.notes)
            {
                if(note.pronunciationKind!=PronunciationKind::normal||note.nativeUnpitched)continue;
                native_auto_material::ScoreNote scoreIntent;
                scoreIntent.label=note.label;
                if(native_auto_material::isBarrier(scoreIntent))continue; // no sung target to assess
                if(!(note.durationSeconds>.08))continue;
                const auto begin=clip.startSeconds+note.startSeconds;
                const auto from=begin-preroll+std::max(options.bodyBeginSeconds,
                    std::min(note.consonantSeconds,note.durationSeconds*.25));
                const auto to=begin-preroll+note.durationSeconds-options.bodyEndSeconds;
                if(!(to-from>=options.minimumBodySeconds))continue;
                std::vector<double> cents,stamps;
                for(std::size_t i=0;i<times.size();++i)
                    if(voiced[i]&&times[i]>=from&&times[i]<=to)
                    {cents.push_back((midis[i]-double(note.midiNote))*100.);stamps.push_back(times[i]);}
                if(cents.size()<4)continue;
                std::vector<double> sorted(cents);std::sort(sorted.begin(),sorted.end());
                const auto median=sorted[sorted.size()/2];
                // Slow component: 151ms centred mean, the part a singer hears as
                // drift rather than as vibrato or articulation.
                double slowMax=0.,fastMax=0.,step=0.;
                for(std::size_t i=0;i<cents.size();++i)
                {
                    double weight=0.,weighted=0.;
                    for(std::size_t j=0;j<cents.size();++j)
                    {
                        const auto dt=std::abs(stamps[i]-stamps[j]);
                        if(dt>.075)continue;
                        const auto w=1.-dt/.075;weighted+=w*cents[j];weight+=w;
                    }
                    const auto slow=weight>1.e-9?weighted/weight:cents[i];
                    slowMax=std::max(slowMax,std::abs(slow));
                    fastMax=std::max(fastMax,std::abs(cents[i]-slow));
                }
                for(std::size_t i=1;i<cents.size();++i)
                    if(stamps[i]-stamps[i-1]<=.02)step=std::max(step,std::abs(cents[i]-cents[i-1]));
                const auto absMedian=std::abs(median);
                const auto period=periodCents(from,to);
                // Distinguish "no usable pitch in this window" from "not enough
                // frames": only the former means the number would have been a
                // fabrication.
                if(!period&&periodSpreadCents>120.)++periodUnstable;
                const auto periodMedian=period?(*period).first:std::nan("");
                const auto periodCentsValue=period?(periodMedian-double(note.midiNote))*100.:std::nan("");
                const auto agree=period&&std::abs(periodCentsValue-median)<=50.;
                trackSum+=absMedian;++trackNotes;trackSlow=std::max(trackSlow,slowMax);trackFast=std::max(trackFast,fastMax);
                trackWorstStep=std::max(trackWorstStep,step);
                sumAbs+=absMedian;sumSlow=std::max(sumSlow,slowMax);sumFast=std::max(sumFast,fastMax);
                ++notes;
                if(absMedian>25.)++over25;
                if(absMedian>50.){++over50;++trackOver50;}
                if(absMedian>100.)++over100;
                if(step>worstStep){worstStep=step;worstStepNote=note.id+" @"+juce::String(begin,3)+" "+track.name;}
                const auto reported=period?std::abs(periodCentsValue):absMedian;
                if(period){++periodNotes;sumPeriodAbs+=std::abs(periodCentsValue);if(std::abs(periodCentsValue)>50.)++periodOver50;
                    if(agree)++agreeing;else if(std::abs(median)>50.)++fpceOnlyOver50;}
                worst.emplace_back(reported,juce::String(begin,4)+"s "+track.name+" "+note.id
                    +" fcpe="+juce::String(median,1)+"c period="+juce::String(periodCentsValue,1)
                    +"c agree="+juce::String(agree?1:0)+" slow="+juce::String(slowMax,1)
                    +"c fast="+juce::String(fastMax,1)+"c step="+juce::String(step,1)+"c"
                    +" spread="+juce::String(periodSpreadCents,0)+"c");
            }
        auto* record=new juce::DynamicObject;
        record->setProperty("track",track.name);record->setProperty("index",int(ti));
        record->setProperty("auditedNotes",juce::int64(trackNotes));
        record->setProperty("medianAbsCents",trackNotes?trackSum/double(trackNotes):0.);
        record->setProperty("maxSlowCents",trackSlow);record->setProperty("maxFastCents",trackFast);
        record->setProperty("maxStepCents",trackWorstStep);
        record->setProperty("notesOver50Cents",juce::int64(trackOver50));
        perTrack.add(juce::var(record));
        std::cout<<"track="<<track.name<<" notes="<<trackNotes
            <<" meanAbsMedian="<<juce::String(trackNotes?trackSum/double(trackNotes):0.,2)
            <<" maxSlow="<<juce::String(trackSlow,1)<<" maxFast="<<juce::String(trackFast,1)
            <<" maxStep="<<juce::String(trackWorstStep,1)<<" over50="<<trackOver50<<std::endl;
    }
    std::sort(worst.begin(),worst.end(),[](const auto& a,const auto& b){return a.first>b.first;});
    auto* root=new juce::DynamicObject;
    root->setProperty("schema","hachi.project-pitch-audit.v1");
    root->setProperty("project",projectFile.getFullPathName());
    root->setProperty("auditedNotes",juce::int64(notes));
    root->setProperty("meanAbsMedianCents",notes?sumAbs/double(notes):0.);
    root->setProperty("maxSlowCents",sumSlow);root->setProperty("maxFastCents",sumFast);
    root->setProperty("notesOver25Cents",juce::int64(over25));
    root->setProperty("notesOver50Cents",juce::int64(over50));
    root->setProperty("notesOver100Cents",juce::int64(over100));
    root->setProperty("worstStepCents",worstStep);root->setProperty("worstStepNote",worstStepNote);
    root->setProperty("periodMeasuredNotes",juce::int64(periodNotes));
    root->setProperty("periodMeanAbsCents",periodNotes?sumPeriodAbs/double(periodNotes):0.);
    root->setProperty("periodNotesOver50Cents",juce::int64(periodOver50));
    root->setProperty("estimatorsAgreeing",juce::int64(agreeing));
    root->setProperty("fcpeOnlyOver50Cents",juce::int64(fpceOnlyOver50));
    // Windows with no stable pitch. These are excluded from every period-based
    // statistic above; a non-zero count means the FCPE column cannot be
    // corroborated on those notes, not that they are in tune.
    root->setProperty("periodUnstableNotes",juce::int64(periodUnstable));
    root->setProperty("tracks",juce::var(perTrack));
    juce::Array<juce::var> worstList;
    // 200, not 40: sites that exceed 50c by the *corroborated* method sit far
    // below the FCPE-only entries in this ranking, so a short list hides exactly
    // the notes worth acting on.
    for(std::size_t i=0;i<std::min<std::size_t>(200,worst.size());++i)worstList.add(worst[i].second);
    root->setProperty("worstNotes",juce::var(worstList));
    output.getChildFile("project-pitch-audit.json").replaceWithText(juce::JSON::toString(juce::var(root),true));
    std::cout<<"notes="<<notes<<" fcpeMean="<<juce::String(notes?sumAbs/double(notes):0.,2)
        <<"c periodMean="<<juce::String(periodNotes?sumPeriodAbs/double(periodNotes):0.,2)
        <<"c periodOver50="<<periodOver50<<"/"<<periodNotes
        <<" agree="<<agreeing<<" fcpeOnlyOver50="<<fpceOnlyOver50
        <<" periodUnstable="<<periodUnstable
        <<" worstStep="<<juce::String(worstStep,1)<<"c @ "<<worstStepNote<<std::endl;
    for(std::size_t i=0;i<std::min<std::size_t>(12,worst.size());++i)std::cout<<"worst: "<<worst[i].second<<std::endl;
    return true;
}
}
