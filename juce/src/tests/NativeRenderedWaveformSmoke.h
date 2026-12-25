#pragma once
#include "../SourceWaveformPreview.h"
#include "SmokeTrace.h"
namespace hachi
{
inline bool MainComponent::diagnosticNativeRenderedWaveform(const juce::File& folder,const juce::File& modelDirectory)
{
    folder.createDirectory();stopTimer();bool ok=true;
    const auto check=[&](const char* name,bool pass){ok=ok&&pass;std::cout<<name<<'='<<pass<<std::endl;};
    const auto save=[&](const char* name,const juce::Image& image)
    {auto stream=folder.getChildFile(juce::String(name)+".png").createOutputStream();if(!stream)return false;
        stream->setPosition(0);stream->truncate();return juce::PNGImageFormat().writeImageToStream(image,*stream);};
    juce::PropertySet settings;const auto defaults=viewOptionsFrom(settings);
    check("real_waveform_is_an_optional_view",!defaults.nativeRenderedWaveform&&defaults.nativeWaveform);
    const auto toggled=afterViewMenuChoice(defaults,5,false);
    check("real_waveform_toggle_does_not_change_source_toggle",toggled.nativeRenderedWaveform&&toggled.nativeWaveform);
    storeViewOptions(settings,toggled);check("real_waveform_option_persists",viewOptionsFrom(settings).nativeRenderedWaveform);
    check("native_menu_has_real_waveform_option",viewMenuItemEnabled(5,false)&&!viewMenuItemEnabled(5,true));
    juce::AudioBuffer<float> precise(2,97);precise.clear();precise.setSample(0,0,-.0004f);
    precise.setSample(1,31,.75f);precise.setSample(0,32,-.2f);precise.setSample(1,96,.33f);
    const auto exact=measureNativeRenderedPeaks(precise,48000);
    check("float_peaks_keep_quiet_samples_and_stereo",exact->minima.size()==4&&exact->minima[0]==-.0004f
        &&exact->maxima[0]==.75f&&exact->minima[1]==-.2f&&exact->maxima[3]==.33f);
    check("silent_buckets_are_exactly_zero",exact->minima[2]==0&&exact->maxima[2]==0);
    const auto source=folder.getChildFile("native-source.wav");
    juce::AudioBuffer<float> buffer(1,48000);
    for(int i=0;i<48000;++i){const auto t=i/48000.0;const auto level=.84*std::exp(-std::pow((t-.22)/.075,2))
        +.76*std::exp(-std::pow((t-.72)/.12,2));buffer.setSample(0,i,static_cast<float>(level*std::sin(2*juce::MathConstants<double>::pi*440*t)));}
    juce::WavAudioFormat format;auto out=source.createOutputStream();if(out){out->setPosition(0);out->truncate();}
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(out.get(),48000,1,24,{},0));
    if(!writer){check("source_written",false);return false;}out.release();writer->writeFromAudioSampleBuffer(buffer,0,48000);writer.reset();
    ClipData clip;clip.id="actual-clip";clip.sourceFile=source;clip.startSeconds=.5;clip.sourceDurationSeconds=1;clip.durationSeconds=1;
    NoteData first;first.id="first";first.label="a";first.midiNote=72;first.sourceMidiCenter=69;first.durationSeconds=.5;
    first.consonantSeconds=0;first.gain=.65f;first.contour={{0,0,0,true},{.5,0,0,true}};first.amplitudeEnvelope={{0,0},{.5,0}};
    auto second=first;second.id="second";second.label="i";second.startSeconds=.5;second.midiNote=69;second.gain=.18f;
    clip.notes={first,second};TrackData track;track.id="native-track";track.name="Native rendered";track.compose=true;
    track.pitchAlgorithm=PitchAlgorithm::world;track.normalizeVolume=false;track.volume=.1f;track.clips={clip};ProjectData data;data.tracks={track};
    ProjectModel project;project.replace(data);PianoRollComponent roll(project,strings);roll.setFocusedTrack(track.id);roll.setFocusedClip(clip.id);
    roll.setPixelsPerSecond(400);roll.setRowHeight(26);roll.setSize(800,roll.getHeight());
    TimelineComponent lane(project);lane.setPixelsPerSecond(400);lane.setRowHeight(110);lane.setShowNativeRenderedWaveforms(true);
    roll.setShowNativeRenderedWaveforms(true);juce::Thread::sleep(120);
    // Update 195 replaced the warm/blue waveform split with one phase ink
    // (#7F69CA body, #F4C000 preutterance, green transition) and made
    // SourceWaveformPreview's tint parameter a no-op, so a rendered waveform
    // can no longer be recognised by its colour: "pale blue pixels" counted
    // zero for a correctly drawn waveform. The property under test is
    // unchanged and is measured instead by drawing the SAME view state twice,
    // once with the rendered-waveform view on and once off, and counting the
    // pixels only one of the two frames contains. That is exactly the rendered
    // waveform: the note blocks and every other layer are identical in both.
    const auto viewArea=[&](const juce::Rectangle<int>& area,bool rendered)
    {
        roll.setShowNativeRenderedWaveforms(rendered);
        auto image=roll.createComponentSnapshot(area);
        roll.setShowNativeRenderedWaveforms(true);
        return image;
    };
    const auto band=[&]{return juce::Rectangle<int>{240,static_cast<int>(roll.diagnosticNoteY(0))-55,430,200};};
    const auto capture=[&]{return roll.createComponentSnapshot(band());};
    const auto inkDelta=[](const juce::Image& renderedView,const juce::Image& plainView,int tolerance=24)
    {
        int count=0;
        for(int y=0;y<renderedView.getHeight();++y)
            for(int x=0;x<renderedView.getWidth();++x)
            {
                const auto a=renderedView.getPixelAt(x,y);const auto b=plainView.getPixelAt(x,y);
                if(std::abs(a.getRed()-b.getRed())>tolerance||std::abs(a.getGreen()-b.getGreen())>tolerance
                    ||std::abs(a.getBlue()-b.getBlue())>tolerance)++count;
            }
        return count;
    };
    const auto renderedInk=[&](const juce::Rectangle<int>& area){return inkDelta(viewArea(area,true),viewArea(area,false));};
    const auto meanLuma=[](const juce::Image& image)
    {
        double sum=0;int count=0;
        for(int y=0;y<image.getHeight();++y)
            for(int x=0;x<image.getWidth();++x)
            {const auto c=image.getPixelAt(x,y);sum+=static_cast<double>(c.getRed())+c.getGreen()+c.getBlue();++count;}
        return count>0?sum/count:0.0;
    };
    const auto before=capture();
    check("pending_render_keeps_warm_source_preview",inkDelta(before,viewArea(band(),false))==0);
    AudioEngine engine;engine.prepareToPlay(256,48000);engine.syncProject(data);
    const auto wait=[&]{for(int i=0;i<1000&&engine.renderProgress();++i)juce::Thread::sleep(10);engine.refreshNativeWaveforms();};
    wait();auto waveforms=engine.nativeClipWaveforms();
    check("real_native_render_completed",engine.hasCurrentRenderedAudio()&&waveforms&&waveforms->size()==1);
    if(!waveforms||waveforms->size()!=1){std::cout<<engine.activeRenderWarnings()<<std::endl;return false;}
    const auto& rendered=waveforms->front();const auto& peaks=*rendered.peaks;
    check("native_snapshot_uses_current_clip_hash",rendered.audioHash==AudioEngine::nativeClipWaveformHash(clip,track));
    check("real_waveform_uses_decoder_sample_grid",peaks.sampleRate==48000&&std::abs(peaks.sampleCount-48000)<=1);
    const auto raw=measureNativeRenderedPeaks(buffer,48000);
    const auto windowPeak=[](const NativeRenderedPeaks& wave,double from,double to)
    {float peak=0;const auto a=static_cast<int>(from*wave.sampleRate/NativeRenderedPeaks::samplesPerBucket);
        const auto b=std::min(static_cast<int>(wave.maxima.size()),static_cast<int>(std::ceil(to*wave.sampleRate/NativeRenderedPeaks::samplesPerBucket)));
        for(int i=a;i<b;++i)peak=std::max({peak,std::abs(wave.minima[static_cast<std::size_t>(i)]),std::abs(wave.maxima[static_cast<std::size_t>(i)])});return peak;};
    check("real_waveform_contains_note_gain_processing",windowPeak(peaks,.6,.85)<windowPeak(*raw,.6,.85)*.5f
        &&windowPeak(peaks,.1,.3)>.05f);
    // Low track gain keeps the output limiter inactive for this sample comparison.
    WavExportOptions exportOptions;exportOptions.sampleRate=48000;exportOptions.channels=2;exportOptions.bitDepth=32;
    juce::String exportError;const auto exportedFile=folder.getChildFile("actual-render.wav");
    const auto exported=engine.exportWav(exportedFile,exportError,track.id,.5,1.5,exportOptions);
    check("real_native_audio_exported",exported);
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(exportedFile));
    bool audioMatches=exported&&reader&&reader->sampleRate==48000;float largestError=0;
    if(audioMatches)
    {
        juce::AudioBuffer<float> exportedAudio(2,static_cast<int>(reader->lengthInSamples));
        reader->read(&exportedAudio,0,exportedAudio.getNumSamples(),0,true,true);
        for(std::size_t b=100;b+100<peaks.maxima.size();++b)
        {
            float low=0,high=0;
            const auto begin=static_cast<int>(b)*NativeRenderedPeaks::samplesPerBucket;
            const auto end=std::min(begin+NativeRenderedPeaks::samplesPerBucket,exportedAudio.getNumSamples());
            for(int i=begin;i<end;++i){const auto value=exportedAudio.getSample(0,i)/(.1f*std::sqrt(.5f));low=std::min(low,value);high=std::max(high,value);}
            largestError=std::max({largestError,std::abs(low-peaks.minima[b]),std::abs(high-peaks.maxima[b])});
        }
        audioMatches=largestError<.0001f;
    }
    check("cached_waveform_matches_exported_audio_samples",audioMatches);
    std::cout<<"export_peak_error="<<largestError<<std::endl;
    const auto same=engine.nativeClipWaveforms();engine.refreshNativeWaveforms();
    check("unchanged_timer_reuses_snapshot",engine.nativeClipWaveforms()==same);
    roll.setNativeClipWaveforms(waveforms);lane.setNativeClipWaveforms(waveforms);const auto actual=capture();
    check("actual_note_blocks_are_pale_blue",renderedInk(band())>100);
    check("actual_note_demo_written",save("actual-native-notes",actual));
    check("actual_upper_demo_written",save("actual-native-timeline",lane.createComponentSnapshot({0,0,800,lane.getHeight()})));
    // Only the rendered peaks can survive with the source preview switched off,
    // so this still proves the blocks come from the rendered audio alone.
    roll.setShowNativeWaveforms(false);check("actual_waveform_can_show_without_source_preview",renderedInk(band())>100);
    // Same configuration: with the rendered view off nothing may draw ink at
    // all, so the frame must lose both the changed pixels and their brightness.
    check("actual_waveform_switch_hides_blue_blocks",inkDelta(viewArea(band(),true),viewArea(band(),false))>100
        &&meanLuma(viewArea(band(),true))>meanLuma(viewArea(band(),false))+.5);
    roll.setShowNativeWaveforms(true);
    roll.setShowNativeRenderedWaveforms(true);roll.setShowNativeWaveforms(true);
    project.transposeNote(first.id,1);project.dispatchPendingMessages();roll.diagnosticRefresh();
    check("pitch_edit_hides_stale_real_waveform",renderedInk(band())==0);
    const auto changed=project.snapshot();const auto changedHash=AudioEngine::nativeClipWaveformHash(changed.tracks[0].clips[0],changed.tracks[0]);
    engine.syncProject(changed);engine.refreshNativeWaveforms();const auto pending=engine.nativeClipWaveforms();
    check("old_playback_fallback_not_published_as_new_waveform",!pending||std::all_of(pending->begin(),pending->end(),[&](const auto& wave){return wave.audioHash==changedHash;}));
    wait();roll.setNativeClipWaveforms(engine.nativeClipWaveforms());check("rerender_restores_blue_waveform",renderedInk(band())>100);
    project.setNoteGain(first.id,.25f);project.dispatchPendingMessages();roll.diagnosticRefresh();check("note_gain_edit_hides_stale_waveform",renderedInk(band())==0);
    // Diagnostic only: does a byte-identical re-sync re-render? If it does not
    // but a moved clip does, the render key is position-dependent and the
    // "moving a clip rebinds the ready waveform" expectation cannot hold.
    engine.syncProject(changed);engine.refreshNativeWaveforms();
    {const auto waves=engine.nativeClipWaveforms();
     smokeTrace("noop_sync: waves=" + juce::String(waves ? static_cast<int>(waves->size()) : -1)
        + " progress=" + juce::String(static_cast<int>(engine.renderProgress().has_value())));}
    auto moved=changed;moved.tracks[0].clips[0].startSeconds=1.5;engine.syncProject(moved);engine.refreshNativeWaveforms();
    const auto movedWaves=engine.nativeClipWaveforms();check("moving_clip_rebinds_ready_waveform",movedWaves&&movedWaves->size()==1
        &&movedWaves->front().audioHash==AudioEngine::nativeClipWaveformHash(moved.tracks[0].clips[0],moved.tracks[0])&&!engine.renderProgress());
    smokeTrace("moving_clip: waves=" + juce::String(movedWaves ? static_cast<int>(movedWaves->size()) : -1)
        + " hashMatch=" + juce::String(movedWaves && movedWaves->size() == 1 ? static_cast<int>(
            movedWaves->front().audioHash == AudioEngine::nativeClipWaveformHash(moved.tracks[0].clips[0], moved.tracks[0])) : -1)
        + " progress=" + juce::String(static_cast<int>(engine.renderProgress().has_value()))
        + " hashBefore=" + juce::String(static_cast<juce::int64>(AudioEngine::nativeClipWaveformHash(changed.tracks[0].clips[0], changed.tracks[0])))
        + " hashMoved=" + juce::String(static_cast<juce::int64>(AudioEngine::nativeClipWaveformHash(moved.tracks[0].clips[0], moved.tracks[0]))));
    auto merged=clip;merged.notes[0].clipPartId="a";merged.notes[1].clipPartId="b";
    auto partA=clip;partA.id="a";partA.startSeconds=0;partA.durationSeconds=.5;partA.sourceDurationSeconds=.5;partA.sourceTimeMap.clear();
    auto partB=partA;partB.id="b";partB.startSeconds=.5;partB.sourceOffsetSeconds=.5;merged.parts={partA,partB};
    // The editor and the engine both expand a merged clip through
    // expandProjectClipParts, which is the step that stamps every part with its
    // pitch-group identity (clip:part) and locks both layouts to one group.
    // Calling expandedClipParts directly skipped that stamp, so the edit form
    // was keyed on "actual-clip:a"/"actual-clip:b" while the view form (whose
    // parts carry the parent id) was keyed on "actual-clip" -- two different
    // shared pitch contexts could never produce the same waveform identity.
    auto mergedData=data;mergedData.tracks[0].clips={merged};
    auto editForm=mergedData;expandProjectClipParts(editForm);
    auto viewForm=mergedData;expandProjectClipParts(viewForm,true);
    bool matches=editForm.tracks[0].clips.size()==2&&viewForm.tracks[0].clips.size()==2;
    for(std::size_t i=0;i<editForm.tracks[0].clips.size()&&matches;++i)
        matches=AudioEngine::nativeClipWaveformHash(editForm.tracks[0].clips[i],editForm.tracks[0])
            ==AudioEngine::nativeClipWaveformHash(viewForm.tracks[0].clips[i],viewForm.tracks[0]);
    check("merged_parts_share_render_and_view_identity",matches);
    for(std::size_t i=0;i<editForm.tracks[0].clips.size();++i)
        smokeTrace("merged_part" + juce::String(static_cast<int>(i))
            + ": editId=" + editForm.tracks[0].clips[i].id + " viewId=" + viewForm.tracks[0].clips[i].id
            + " editGroup=" + editForm.tracks[0].clips[i].nativePitchGroupId
            + " viewGroup=" + viewForm.tracks[0].clips[i].nativePitchGroupId
            + " editHash=" + juce::String(static_cast<juce::int64>(AudioEngine::nativeClipWaveformHash(editForm.tracks[0].clips[i],editForm.tracks[0])))
            + " viewHash=" + juce::String(static_cast<juce::int64>(AudioEngine::nativeClipWaveformHash(viewForm.tracks[0].clips[i],viewForm.tracks[0]))));
    project.replace(data);project.dispatchPendingMessages();roll.diagnosticRefresh();roll.setNativeClipWaveforms(waveforms);
    check("undo_compatible_identity_restores_real_waveform",renderedInk(band())>100);
    project.replace(data);project.dispatchPendingMessages();
    const auto rightId=project.splitClip(clip.id,clip.startSeconds+.5);project.dispatchPendingMessages();roll.diagnosticRefresh();
    engine.syncProject(project.snapshot());wait();const auto splitWaves=engine.nativeClipWaveforms();
    check("split_regions_publish_separate_real_waveforms",rightId.isNotEmpty()&&splitWaves&&splitWaves->size()==2);
    roll.setNativeClipWaveforms(splitWaves);roll.setFocusedClip(clip.id);
    const auto leftRegion=[&]{return juce::Rectangle<int>{500,static_cast<int>(roll.diagnosticNoteY(1))-40,140,90};};
    const auto rightRegion=[&]{return juce::Rectangle<int>{490,static_cast<int>(roll.diagnosticNoteY(1))-40,150,90};};
    check("real_waveform_shows_other_native_regions_by_default",renderedInk(leftRegion())>50);
    check("split_native_waveform_preview_written",save("actual-native-split-regions",capture()));
    roll.setFocusedClip(rightId);check("other_split_region_can_show_real_waveform",renderedInk(rightRegion())>50);
    if(modelDirectory.isDirectory())
    {
        auto joined=data;auto& t=joined.tracks[0];t.pitchAlgorithm=PitchAlgorithm::nsfHifigan;t.renderOrder=RenderOrder::stretchSpliceThenPitch;
        auto a=clip;a.id="joined-a";a.durationSeconds=.5;a.sourceDurationSeconds=.5;a.notes={first};a.notes[0].connectedToNext=true;a.glideConnectedToNext=true;
        auto b=clip;b.id="joined-b";b.startSeconds=1;b.sourceOffsetSeconds=.5;b.durationSeconds=.5;b.sourceDurationSeconds=.5;
        b.notes={second};b.notes[0].startSeconds=0;b.notes[0].connectedToPrevious=true;b.glideConnectedFromPrevious=true;t.clips={a,b};
        engine.setHifiganModelDirectory(modelDirectory);engine.setInferenceConfiguration(backend::InferenceBackend::cpu,-1);engine.syncProject(joined);
        for(int i=0;i<6000&&engine.renderProgress();++i)juce::Thread::sleep(10);engine.refreshNativeWaveforms();
        const auto joinedWaves=engine.nativeClipWaveforms();
        check("native_nsf_merged_phrase_completed",engine.diagnosticMergedPhraseCount()==1&&engine.hasCurrentRenderedAudio());
        bool allSlices=joinedWaves&&joinedWaves->size()==2;
        if(allSlices)for(const auto& c:t.clips)
        {
            const auto hash=AudioEngine::nativeClipWaveformHash(c,t);
            const auto found=std::find_if(joinedWaves->begin(),joinedWaves->end(),[&](const auto& wave){return wave.audioHash==hash;});
            allSlices=allSlices&&found!=joinedWaves->end();
            if(found!=joinedWaves->end())allSlices=allSlices&&found->peaks->sampleCount==24000;
        }
        check("native_nsf_merged_slices_have_real_peaks",allSlices);
        engine.syncProject(joined);engine.refreshNativeWaveforms();
        const auto cached=engine.nativeClipWaveforms();
        check("cached_merged_phrase_republishes_ready_slices",cached&&cached->size()==2&&!engine.renderProgress());
    }
    // Visual QA: the hollow native range/envelope must remain legible over
    // both source preview and freshly rendered audio, including selection.
    auto appearance=data;appearance.tracks[0].clips[0].notes[0].amplitudeEnvelope={{0,-60},{.06,0},{.38,0},{.5,-60}};
    appearance.tracks[0].clips[0].notes[0].nativeSegments={{"onset","a",NativeSegmentRole::vowel,0,.5}};
    project.replace(appearance);project.dispatchPendingMessages();roll.diagnosticRefresh();
    roll.setShowEnvelope(true);roll.setShowNoteRange(true);roll.setShowPitchLine(true);
    roll.setShowNativeRenderedWaveforms(false);
    check("native_hollow_source_preview_written",save("native-hollow-source",capture()));
    engine.syncProject(appearance);wait();roll.setNativeClipWaveforms(engine.nativeClipWaveforms());
    roll.setShowNativeRenderedWaveforms(true);
    check("native_hollow_rendered_preview_written",save("native-hollow-rendered",capture()));
    roll.setSelectedNoteIds({first.id});
    check("native_selected_outline_preview_written",save("native-hollow-selected",capture()));
    roll.setTool(PianoRollComponent::Tool::amplitude);
    check("native_envelope_tool_preview_written",save("native-hollow-amplitude",capture()));
    // Native movement previews must not reuse the old audio or invalidate
    // the stable cache addresses when the pointer returns to its start.
    roll.setTool(PianoRollComponent::Tool::note);
    const auto inkBefore=renderedInk(band());const auto revisionBefore=project.revisionNumber();
    check("rendered_preview_available_before_move",inkBefore>100);
    roll.diagnosticBeginMoveDrag(first.id,.1);
    const auto inkMoving=renderedInk(band());
    // A timing preview keeps the note outline moving, which is a handful of
    // antialiased pixels; the rendered waveform was hundreds of interior ones.
    std::cout<<"rendered_ink_before="<<inkBefore<<"; preview_ink="<<inkMoving<<std::endl;
    check("time_drag_hides_stale_rendered_waveform",inkMoving<inkBefore/4);
    check("native_timing_preview_written",save("native-timing-move-preview",capture()));
    roll.diagnosticBeginMoveDrag(first.id,0);
    check("returning_pointer_recovers_rendered_preview",renderedInk(band())>100);
    roll.diagnosticReleaseDrag();
    check("preview_restores_stable_waveform_cache",renderedInk(band())==inkBefore);
    check("returning_drag_to_origin_does_not_create_edit",project.revisionNumber()==revisionBefore);
    const auto clipOther=folder.getChildFile("test.hjpx");juce::String saveError;check("view_option_does_not_modify_project_data",project.save(clipOther,saveError));

    // --- A-2: a waveform measurement is not a render ---------------------
    // The banner used to draw strings.text("status.rendering") -- the key the
    // status bar uses for the audio pre-render -- so "the song is still being
    // rendered" was shown while only the picture was catching up. The two are
    // separate keys now, and the measurement's counts are carried through.
    const auto bannerKey=strings.text("status.remeasuringWaveforms");
    const auto renderKey=strings.text("status.rendering");
    check("waveform_banner_does_not_reuse_the_render_key",bannerKey!=renderKey&&bannerKey.isNotEmpty());
    // A missing key comes back as "[key]" (I18n.cpp), so this is a real check
    // that the three new cancel/measurement rows are translated, not just named.
    check("new_status_keys_are_translated",
        !bannerKey.startsWithChar('[')&&!strings.text("status.renderCancelling").startsWithChar('[')
        &&!strings.text("status.renderCancelled").startsWithChar('[')
        &&!strings.text("status.exportCancelling").startsWithChar('[')
        &&!strings.text("render.cancelPreparation").startsWithChar('['));
    check("waveform_banner_key_carries_counts",
        bannerKey.contains("{done}")&&bannerKey.contains("{total}")
        &&!renderKey.contains("{done}")&&!renderKey.contains("{total}"));
    // A rebuild that finishes in a few ticks must not flash a caption.
    const auto waveBannerSwitch=uiWaveBannerEnabled();
    roll.setNativeWaveformRefreshState(true,3,1189,80.0,waveBannerSwitch);
    if(waveBannerSwitch)
        check("waveform_banner_is_quiet_for_a_quick_rebuild",roll.nativeWaveformBannerText().isEmpty());
    else
        check("old_path_banner_shows_on_the_first_pending_tick",
            roll.nativeWaveformBannerText()==renderKey);
    roll.setNativeWaveformRefreshState(true,812,1189,1200.0,waveBannerSwitch);
    const auto bannerText=roll.nativeWaveformBannerText();
    if(waveBannerSwitch)
        check("waveform_banner_names_its_own_operation_and_shows_counts",
            bannerText!=renderKey&&bannerText.contains("812")&&bannerText.contains("1189"));
    else
        check("old_path_banner_still_reuses_the_render_key",bannerText==renderKey);
    // The arrangement lane draws the same waveforms and had no notice at all.
    AudioEngine::NativeWaveformRefreshStatus notice;
    notice.pending=true;notice.settled=812;notice.total=1189;notice.elapsedMs=1200.0;
    const auto laneText=waveformRefreshNoticeText(notice);
    if(waveBannerSwitch)check("timeline_notice_matches_the_roll_and_uses_the_same_counts",laneText==bannerText);
    else check("old_path_has_no_timeline_notice",laneText.isEmpty());
    notice.elapsedMs=80.0;
    check("timeline_notice_is_quiet_for_a_quick_rebuild",waveformRefreshNoticeText(notice).isEmpty());
    notice.pending=false;notice.elapsedMs=5000.0;
    check("timeline_notice_disappears_when_the_measurement_ends",waveformRefreshNoticeText(notice).isEmpty());
    // The engine side: the counts the banner needs used to be a bare bool.
    const auto engineStatus=engine.nativeWaveformRefreshStatus();
    check("waveform_status_reports_counts_not_only_a_bool",
        engineStatus.pending==engine.nativeWaveformRefreshPending()
        &&(!engineStatus.pending||engineStatus.total>0));
    roll.setNativeWaveformRefreshState(false,0,0,0.0,true);

    // --- A-3: a whole-song pre-render can be stopped --------------------
    // The entry point must refuse a stale click (nothing to stop prints no
    // "cancelled"), and a real cancel must end the pass, settle the clips it
    // abandoned and leave the engine usable for the next edit.
    {
        for(int i=0;i<400&&(engine.preparationPending()||engine.renderProgress());++i)juce::Thread::sleep(5);
        check("nothing_to_cancel_is_not_reported_as_a_cancel",
            !engine.cancelPreparationAsync()&&engine.cancelledPreparationGeneration()==0);
        auto cancelProject=data;
        // Enough clips that the pass is still in flight when the click lands.
        for(int i=0;i<24;++i)
        {
            auto extra=clip;extra.id="cancel-clip-"+juce::String(i);
            extra.startSeconds=4.0+static_cast<double>(i)*1.2;
            extra.notes[0].id="cancel-note-a-"+juce::String(i);
            extra.notes[1].id="cancel-note-b-"+juce::String(i);
            cancelProject.tracks[0].clips.push_back(extra);
        }
        auto requested=false;
        for(int attempt=0;attempt<6&&!requested;++attempt)
        {
            engine.syncProjectAsync(cancelProject);
            requested=engine.cancelPreparationAsync();
            if(!requested)
                for(int i=0;i<200&&engine.preparationPending();++i)juce::Thread::sleep(5);
        }
        check("prerender_cancel_entry_point_accepts_a_running_pass",requested);
        const auto settledAt=juce::Time::getMillisecondCounterHiRes()+8000.0;
        while((engine.preparationPending()||engine.renderProgress())
            &&juce::Time::getMillisecondCounterHiRes()<settledAt)
            juce::Thread::sleep(5);
        check("prerender_cancel_settles_the_pass",
            !engine.preparationPending()&&!engine.renderProgress());
        const auto cancelledQueued=engine.cancelledPreparationGeneration();
        std::cout<<"cancel_generation="<<static_cast<long long>(cancelledQueued)
            <<"; completed="<<static_cast<long long>(engine.completedPreparationGeneration())
            <<"; requested="<<static_cast<long long>(engine.requestedPreparationGeneration())
            <<"; warnings="<<engine.activeRenderWarnings()<<std::endl;
        check("prerender_cancel_is_recorded_against_the_generation_it_stopped",
            cancelledQueued!=0
            &&engine.completedPreparationGeneration()>=engine.requestedPreparationGeneration());
        // The harder case: the pass has already published its snapshot and its
        // clips are still rendering. That is the state the status bar reports as
        // "pre-rendering n%" for minutes, with no control -- and the one where a
        // cancel must leave nothing half-measured behind.
        engine.syncProjectAsync(cancelProject);
        auto sawRendering=false;
        for(int i=0;i<6000;++i)
        {
            if(!engine.preparationPending()&&engine.renderProgress()){sawRendering=true;break;}
            if(!engine.preparationPending()&&!engine.renderProgress())break;
            juce::Thread::sleep(2);
        }
        const auto acceptedRunning=sawRendering?engine.cancelPreparationAsync():false;
        std::cout<<"cancel_saw_rendering="<<sawRendering<<"; accepted="<<acceptedRunning<<std::endl;
        const auto settledAt2=juce::Time::getMillisecondCounterHiRes()+8000.0;
        while((engine.preparationPending()||engine.renderProgress())
            &&juce::Time::getMillisecondCounterHiRes()<settledAt2)
            juce::Thread::sleep(5);
        check("prerender_cancel_abandons_a_running_render",
            sawRendering&&acceptedRunning&&!engine.preparationPending()
            &&!engine.renderProgress());
        std::cout<<"cancel_running_generation="<<static_cast<long long>(engine.cancelledPreparationGeneration())
            <<"; warnings="<<engine.activeRenderWarnings()<<std::endl;
        check("prerender_cancel_of_a_running_pass_is_recorded",
            engine.cancelledPreparationGeneration()!=0);
        // Editing afterwards is not blocked: the next snapshot renders and
        // exports through the ordinary path.
        auto afterCancel=cancelProject;
        afterCancel.tracks[0].clips.resize(1);
        afterCancel.tracks[0].clips[0].notes[0].gain*=.5f;
        afterCancel.tracks[0].clips[0].notes[0].midiNote+=1;
        std::cout<<"after_cancel_sync_begin"<<std::endl;
        engine.syncProject(afterCancel);
        std::cout<<"after_cancel_sync_done"<<std::endl;
        for(int i=0;i<4000&&(engine.preparationPending()||engine.renderProgress());++i)juce::Thread::sleep(5);
        WavExportOptions cancelOptions;cancelOptions.sampleRate=48000;cancelOptions.channels=2;cancelOptions.bitDepth=32;
        juce::String cancelExportError;
        const auto cancelRendered=!engine.preparationPending()&&!engine.renderProgress();
        std::cout<<"after_cancel_render="<<cancelRendered<<"; warnings="<<engine.activeRenderWarnings()<<std::endl;
        const auto afterOk=cancelRendered&&engine.exportWav(folder.getChildFile("after-cancel-export.wav"),
            cancelExportError,track.id,.5,1.5,cancelOptions);
        std::cout<<"after_cancel_export="<<afterOk<<"; error="<<cancelExportError<<std::endl;
        check("an_edit_after_a_cancel_still_renders_and_exports",afterOk);
    }

    std::cout<<"native_rendered_waveform_ok="<<ok<<std::endl;return ok;
}
}
