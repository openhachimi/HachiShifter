#include "../MainComponent.h"
#include "../ProjectFileIO.h"
#include <iostream>
#include <cmath>
#include <limits>

namespace hachi
{
bool MainComponent::diagnosticTrackEditorView(const juce::File& folder)
{
    folder.createDirectory();stopTimer();bool ok=true;
    const auto check=[&](const char* label,bool value){ok&=value;std::cout<<label<<'='<<value<<std::endl;};
    setSize(1400,900);resized();
    const auto media=folder.getChildFile("view-source.wav");
    juce::AudioBuffer<float> samples(1,12000);samples.clear();
    juce::WavAudioFormat format;auto stream=media.createOutputStream();
    if(stream){stream->setPosition(0);stream->truncate();}
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(),48000,1,16,{},0));
    if(!writer)return false;stream.release();writer->writeFromAudioSampleBuffer(samples,0,samples.getNumSamples());writer.reset();
    ProjectData fixture;
    const std::array<juce::String,3> ids{"view-native","view-utau","view-ds"};
    for(int i=0;i<3;++i)
    {
        TrackData t;t.id=ids[i];t.name=ids[i];t.compose=false;
        t.trackType=i==0?TrackType::hachi:i==1?TrackType::utau:TrackType::diffSinger;
        ClipData c;c.id="view-clip-"+juce::String(i);c.sourceFile=media;c.durationSeconds=120;c.sourceDurationSeconds=.25;
        t.clips.push_back(c);fixture.tracks.push_back(t);
    }
    project.resetDocument(fixture);project.dispatchPendingMessages();
    currentProjectFile=juce::File{};savedProjectRevision=project.revisionNumber();
    const auto read=[&]{return TrackEditorView{zoomSlider.getValue(),vZoomSlider.getValue(),
        pianoRoll.viewSecondsAtPixel(pianoViewport.getViewPositionX()),pianoRoll.viewMidiAtPixel(pianoViewport.getViewPositionY())};};
    const auto same=[](const TrackEditorView& a,const TrackEditorView& b)
    {return std::abs(a.horizontalZoom-b.horizontalZoom)<.01&&std::abs(a.verticalZoom-b.verticalZoom)<.001
        &&std::abs(a.leftSeconds-b.leftSeconds)<1.1/a.horizontalZoom&&std::abs(a.topMidi-b.topMidi)<.06;};
    const auto position=[&](double h,double v,double seconds,double midi)
    {
        zoomSlider.setValue(h,juce::sendNotificationSync);vZoomSlider.setValue(v,juce::sendNotificationSync);
        pianoViewport.setViewPosition(pianoRoll.pixelForSeconds(seconds),pianoRoll.viewPixelForMidi(midi));
        return read();
    };
    const auto revision=project.revisionNumber();const auto fingerprint=project.contentFingerprint();
    trackList.onTrackSelected(ids[0]);const auto a=position(220,1.5,12,77);
    trackList.onTrackSelected(ids[1]);const auto b=position(460,.75,37,72);
    trackList.onTrackSelected(ids[2]);const auto c=position(1000,1.25,80,81);
    trackList.onTrackSelected(ids[0]);
    check("track_view_switch_restores_native",same(read(),a));
    trackList.onTrackSelected(ids[1]);check("track_view_switch_restores_utau",same(read(),b));
    trackList.onTrackSelected(ids[2]);check("track_view_switch_restores_ds",same(read(),c));
    trackList.onTrackSelected(ids[0]);timerCallback();
    check("track_view_timer_does_not_pull_restored_view_back",same(read(),a));
    check("track_view_upper_ruler_follows_restored_time",std::abs(timeline.secondsForPixel(timelineViewport.getViewPositionX())-a.leftSeconds)<.02);
    check("track_view_no_music_revision_undo_or_fingerprint",project.revisionNumber()==revision&&!project.canUndo()&&project.contentFingerprint()==fingerprint);
    const auto fileA=folder.getChildFile("views-a.hjpx"),fileB=folder.getChildFile("views-b.hjpx");juce::String error;
    check("track_view_save_current_and_departed_tracks",saveProjectTo(fileA));
    ProjectModel fresh;
    check("track_view_three_states_persist",fresh.load(fileA,error)&&fresh.snapshot().trackEditorViews.size()==3
        &&same(fresh.snapshot().trackEditorViews.at(ids[0]),a)&&same(fresh.snapshot().trackEditorViews.at(ids[1]),b)
        &&same(fresh.snapshot().trackEditorViews.at(ids[2]),c));
    position(55,.5,3,70);
    check("track_view_browsing_saved_file_stays_clean",!hasUnsavedProject());
    check("track_view_load_restores_active_track",loadProjectFile(fileA,false,false)&&selectedTrackId==ids[0]);
    project.dispatchPendingMessages();timerCallback();
    check("track_view_load_restores_scale_and_position",same(read(),a));
    trackList.onTrackSelected(ids[1]);check("track_view_reopened_other_track_restores",same(read(),b));
    project.setTrackName(ids[1],"Renamed");project.moveTrackBefore(ids[1],ids[0]);project.dispatchPendingMessages();
    check("track_view_name_order_changes_preserve_view",same(read(),b));
    rememberTrackEditorView();
    check("track_view_undo_keeps_current_view",project.undo()&&same(project.snapshot().trackEditorViews.at(ids[1]),b));
    check("track_view_redo_keeps_current_view",project.redo()&&same(project.snapshot().trackEditorViews.at(ids[1]),b));
    auto other=fixture;other.lastActiveTrackId=ids[0];other.trackEditorViews[ids[0]]={320,1.0,62,76};
    ProjectModel otherModel;otherModel.resetDocument(other);check("track_view_other_project_saved",otherModel.save(fileB,error));
    const auto oldSession=project.snapshot().materialBrowserSessionId;
    check("track_view_other_project_loaded",loadProjectFile(fileB,false,false));project.dispatchPendingMessages();
    check("track_view_same_track_ids_different_projects_are_isolated",same(read(),other.trackEditorViews.at(ids[0])));
    project.setTrackEditorView(ids[0],a,oldSession);
    check("track_view_old_document_callback_rejected",same(project.snapshot().trackEditorViews.at(ids[0]),other.trackEditorViews.at(ids[0])));
    timeline.setSize(100,timeline.getHeight());
    check("track_view_back_to_first_project",loadProjectFile(fileA,false,false));project.dispatchPendingMessages();
    check("track_view_first_project_state_survives",same(read(),a));
    check("track_view_load_rebuilds_upper_canvas_before_scroll",std::abs(timeline.secondsForPixel(timelineViewport.getViewPositionX())-a.leftSeconds)<.02);
    trackList.onTrackSelected(ids[2]);
    rememberTrackEditorView();project.setLastActiveTrack(ids[2]);
    const auto recovery=folder.getChildFile("views-recovery.hjpx");
    check("track_view_recovery_saved",ProjectModel::saveRecoverySnapshot(project.snapshot(),recovery,fileA,error));
    check("track_view_recovery_loaded",loadProjectFile(recovery,true,false));project.dispatchPendingMessages();
    check("track_view_recovery_restores_selected_track_and_view",selectedTrackId==ids[2]&&same(read(),c));
    // Loading before the lower viewport has bounds must apply after layout.
    pianoViewport.setSize(0,0);
    check("track_view_load_before_layout",loadProjectFile(fileA,false,false));
    resized();project.dispatchPendingMessages();timerCallback();
    check("track_view_deferred_layout_restores",same(read(),a));
    trackList.onTrackSelected(ids[0]);const auto origin=position(220,1.5,0,77);
    pianoViewport.setViewPosition(0,pianoViewport.getViewPositionY());const auto gutter=read();
    trackList.onTrackSelected(ids[1]);trackList.onTrackSelected(ids[0]);
    check("track_view_time_zero_keeps_keyboard_gutter",pianoViewport.getViewPositionX()==0&&same(read(),gutter));
    (void)origin;
    const auto session=project.snapshot().materialBrowserSessionId;
    project.setTrackEditorView(ids[0],{0,1,0,70},session);
    project.setTrackEditorView(ids[0],{220,1,std::numeric_limits<double>::quiet_NaN(),70},session);
    check("track_view_invalid_runtime_values_ignored",same(project.snapshot().trackEditorViews.at(ids[0]),gutter));
    juce::MemoryBlock bytes;fileA.loadFileAsData(bytes);auto tree=projectio::validatedTree(bytes);
    for(int i=tree.getNumChildren()-1;i>=0;--i)if(tree.getChild(i).hasType("TrackEditorView"))tree.removeChild(i,nullptr);
    juce::MemoryOutputStream legacy;tree.writeToStream(legacy);const auto legacyFile=folder.getChildFile("views-legacy.hjpx");legacyFile.replaceWithData(legacy.getData(),legacy.getDataSize());
    check("track_view_old_file_has_no_view_state",fresh.load(legacyFile,error)&&fresh.snapshot().trackEditorViews.empty());
    juce::ValueTree invalid("TrackEditorView");invalid.setProperty("trackId",ids[0],nullptr);invalid.setProperty("horizontalZoom",-20,nullptr);
    invalid.setProperty("verticalZoom",1,nullptr);invalid.setProperty("leftSeconds",4,nullptr);invalid.setProperty("topMidi",75,nullptr);tree.addChild(invalid,-1,nullptr);
    juce::MemoryOutputStream invalidBytes;tree.writeToStream(invalidBytes);legacyFile.replaceWithData(invalidBytes.getData(),invalidBytes.getDataSize());
    check("track_view_invalid_saved_state_ignored",fresh.load(legacyFile,error)&&fresh.snapshot().trackEditorViews.empty());
    check("track_view_legacy_gui_load",loadProjectFile(legacyFile,false,false));project.dispatchPendingMessages();
    check("track_view_legacy_keeps_valid_current_zoom",std::isfinite(zoomSlider.getValue())&&zoomSlider.getValue()>=40&&zoomSlider.getValue()<=8000);
    savedProjectRevision=project.revisionNumber();newProject();project.dispatchPendingMessages();
    check("track_view_new_document_clears_all_track_states",project.snapshot().trackEditorViews.empty());
    std::cout<<"track_editor_view="<<ok<<std::endl;return ok;
}
}
