#pragma once
#include <iostream>
namespace hachi
{
inline bool MainComponent::diagnosticAsyncProjectOpenUi(const juce::File& input,const juce::File& output)
{
    if(output.createDirectory().failed())return false;
   #if !JUCE_WINDOWS
    return false;
   #else
    stopTimer();audio.stop();audio.devices().closeAudioDevice();
    const auto now=[](){return juce::Time::getMillisecondCounterHiRes();};
    const auto sourceSHA=juce::SHA256(input).toHexString();
    bool ok=true;juce::Array<juce::var> checks;
    const auto check=[&](const char* name,bool pass){ok&=pass;auto* row=new juce::DynamicObject;row->setProperty("name",name);row->setProperty("pass",pass);checks.add(juce::var(row));std::cout<<name<<"="<<pass<<std::endl;};
    const auto pump=[](){MSG message{};int n=0;while(n++<32&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){if(message.message==WM_QUIT)return false;TranslateMessage(&message);DispatchMessageW(&message);}return true;};
    const auto start=now();loadProjectFileAsync(input);const auto dispatchMs=now()-start;
    check("real_open_dispatch_does_not_read_parse_or_prepare_audio_inline",dispatchMs<100.);
    std::atomic<int> ticks{0};
    struct Heartbeat final:juce::Timer{std::atomic<int>& count;explicit Heartbeat(std::atomic<int>& c):count(c){startTimer(5);}void timerCallback()override{++count;}} heartbeat(ticks);
    const auto deadline=now()+60000.;double maxPumpMs=0.;
    while((currentProjectFile!=input||audio.preparationPending())&&now()<deadline)
    {const auto t=now();if(!pump())break;maxPumpMs=std::max(maxPumpMs,now()-t);MsgWaitForMultipleObjectsEx(0,nullptr,2,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}
    project.dispatchPendingMessages();
    while(audio.preparationPending()&&now()<deadline){const auto t=now();if(!pump())break;maxPumpMs=std::max(maxPumpMs,now()-t);MsgWaitForMultipleObjectsEx(0,nullptr,2,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}
    const auto initialReadyMs=now()-start;
    check("real_project_publishes_after_background_IO",currentProjectFile==input&&!project.snapshot().tracks.empty());
    check("audio_preparation_finishes_without_blocking_open_dispatch",!audio.preparationPending());
    check("message_loop_heartbeat_runs_during_open",ticks.load()>2);
    check("read_only_input_project_unchanged",juce::SHA256(input).toHexString()==sourceSHA);
    // A request overtaken by a real edit must not clobber that edit on completion.
    const auto before=project.documentIdentity();loadProjectFileAsync(input);
    auto changed=project.snapshot();changed.name="async-open-newer-author-edit";project.resetDocument(std::move(changed));
    projectOpenPool.removeAllJobs(false,-1); // fixture waits for owned I/O; the UI path never does
    for(int i=0;i<8;++i)pump();
    check("stale_open_cannot_overwrite_newer_document",project.documentIdentity()!=before&&project.snapshot().name=="async-open-newer-author-edit");
    auto* result=new juce::DynamicObject;result->setProperty("ok",ok);result->setProperty("checks",checks);
    result->setProperty("open_dispatch_ms",dispatchMs);result->setProperty("open_and_prepare_ms",initialReadyMs);
    result->setProperty("total_test_ms",now()-start);
    result->setProperty("message_pump_max_ms",maxPumpMs);result->setProperty("heartbeat_ticks",ticks.load());
    result->setProperty("scope","Actual Main open command, message pump, immutable background Model load and AudioEngine async publication; no listening acceptance");
    return output.getChildFile("main-async-open.json").replaceWithText(juce::JSON::toString(juce::var(result),true))&&ok;
   #endif
}
}
