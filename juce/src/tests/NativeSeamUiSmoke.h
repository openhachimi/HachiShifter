#pragma once
namespace hachi
{
bool MainComponent::diagnosticNativeSeamUi(const juce::File& fixture,const juce::File& out)
{
    juce::String error;
    if(juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{}).isEmpty()
       ||out.createDirectory().failed()||!project.load(fixture,error))return false;
    project.dispatchPendingMessages();
    const auto data=project.snapshot();
    if(data.tracks.empty())return false;
    const auto& t=data.tracks.front();
    std::vector<juce::String> notes;
    for(const auto& clip:t.clips)for(const auto& note:clip.notes)notes.push_back(note.id);
    diagnosticSelectTrack(t.id);pianoRoll.setSelectedNoteIds(notes);
    project.dispatchPendingMessages();
    const auto revision=project.revisionNumber();
    menuItemSelected(nativeSeamMenuItem,1);
    auto* window=seamWindows.findVisible<NativeSeamPanel>();
    if(!window)return false;
    auto& panel=*static_cast<NativeSeamPanel*>(window->getContentComponent());
    bool ok=true;
    const auto check=[&](const char* key,bool value){
        std::cout<<key<<"="<<value<<std::endl;ok&=value;
    };
    check("seam_one_MLD",panel.backend.getNumItems()==3&&panel.variant.isVisible()
        &&panel.usesMld5()&&panel.grid.isEnabled()&&panel.backendKey()=="mld5");
    for(const auto* key:{"mld3","mld3-smooth","mld5"})
    {
        auto* box=dynamic_cast<juce::ToggleButton*>(panel.variant.findChildWithID(key));
        if(box)box->setToggleState(true,juce::sendNotificationSync);
        const bool five=juce::String(key)=="mld5";
        check("seam_selected_variant",box&&panel.backendKey()==key&&panel.grid.isEnabled()==five&&panel.phase.isEnabled()==five);
    }
    panel.backend.setSelectedId(4,juce::sendNotificationSync);
    check("seam_WORLD",!panel.variant.isVisible()&&!panel.grid.isEnabled()&&panel.backendKey()=="world");
    panel.backend.setSelectedId(5,juce::sendNotificationSync);
    check("seam_project",!panel.variant.isVisible()&&panel.backendKey()=="project");
    panel.backend.setSelectedId(1,juce::sendNotificationSync);
    check("seam_selected_range",panel.value(panel.fromBox)==0&&panel.value(panel.toBox)>1.7);
    panel.toBox.setText("12",false);panel.run.onClick();
    check("seam_reject_long",!panel.job);
    panel.useSelection.onClick();
    panel.phase.setToggleState(true,juce::dontSendNotification);
    panel.run.onClick();
    const auto wait=[&]{
        const auto limit=juce::Time::getMillisecondCounterHiRes()+50000.;
        while(panel.job&&!panel.job->done&&juce::Time::getMillisecondCounterHiRes()<limit)juce::Thread::sleep(20);
        panel.timerCallback();
    };
    wait();
    std::cout<<panel.status.getText()<<std::endl;
    if(!panel.result||panel.job){seamWindows.clear();return false;}
    check("seam_playable",panel.play.isEnabled()&&panel.pcm.getNumSamples()>80000);
    check("seam_edges",panel.joins.getNumItems()==2&&panel.clips.getNumItems()>=7);
    check("seam_phase",panel.result->folder.getChildFile("trial.wav").existsAsFile());
    const auto image=panel.createComponentSnapshot(panel.getLocalBounds());
    {
        juce::FileOutputStream stream(out.getChildFile("panel.png"));
        stream.setPosition(0);stream.truncate();
        check("seam_snapshot",juce::PNGImageFormat{}.writeImageToStream(image,stream));
    }
    panel.joins.setSelectedId(2,juce::sendNotificationSync);
    check("seam_second_edge",panel.joinRange()&&panel.joinRange()->getStart()>1.);
    for(int k=1;k<=panel.clips.getNumItems();++k)
    {
        panel.clips.setSelectedId(k,juce::sendNotificationSync);
        check("seam_pcm",panel.pcm.getNumSamples()>0&&panel.play.isEnabled());
    }
    juce::File target;
    check("seam_evidence",panel.exportReport(out,*panel.result,target)&&!target.getChildFile("snapshot.hjpx").exists());
    const auto temp=panel.result->folder;
    panel.run.onClick();panel.run.onClick();wait();
    check("seam_cancel",!panel.job&&panel.result&&panel.result->folder==temp);
    seamWindows.clear();
    check("seam_clean",!temp.exists());
    check("seam_read_only",project.revisionNumber()==revision);
    return ok;
}
}
