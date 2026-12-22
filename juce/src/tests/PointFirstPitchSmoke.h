#pragma once
namespace hachi
{
inline bool pointFirstPitchSmoke(const juce::File& output,const juce::File& input)
{
    output.createDirectory();bool ok=true;juce::String log,error;
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;log+=name+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto verify=[&](const ProjectData& data,const juce::String& tag)
    {
        ProjectModel model;model.resetDocument(data);I18n strings;PianoRollComponent roll(model,strings);
        roll.setSize(1400,700);roll.setPixelsPerSecond(600);roll.setTool(PianoRollComponent::Tool::points);
        double maximum=0,displayMaximum=0,requestMaximum=0;int count=0;juce::String detail;
        for(const auto& track:data.tracks)
        {
            if(effectiveTrackType(track)!=TrackType::utau)continue;
            roll.setFocusedTrack(track.id);
            const auto plan=AudioEngine::projectTrackNotePitch(track,data.nativeConnections);
            for(const auto& clip:track.clips)
            {
                roll.setFocusedClip(clip.id);
                const auto request=AudioEngine::utauRequestNotesForClip(data,clip.id);
                size_t noteIndex=0;
                for(const auto& n:clip.notes)
                {
                    const auto index=noteIndex++;
                    const auto p=std::find_if(plan.begin(),plan.end(),[&](const auto& x){return x.noteId==n.id;});
                    if(p==plan.end()||!p->continuousLocalCents)continue;
                    for(const auto& a:roll.diagnosticOfferedPitchAnchors(n.id))
                    {
                        if(n.pitchControlPoints.empty())continue;
                        const auto vibrato=float(vibratoCentsAt(n,juce::jlimit(0.,n.durationSeconds,a.timeSeconds)));
                        const auto actual=p->midiNote*100+p->continuousLocalCents(a.timeSeconds)-vibrato;
                        const auto delta=std::abs(double(actual-a.targetMidi*100));maximum=std::max(maximum,delta);++count;
                        if(index<request.size()&&request[index].timelinePitchCents)
                        {
                            const auto mismatch=std::abs(double(request[index].midiNote*100+request[index].timelinePitchCents(a.timeSeconds)-vibrato-a.targetMidi*100));
                            if(mismatch>.15)detail+=n.label+",request,"+juce::String(a.timeSeconds,9)+","+juce::String(mismatch,6)+"\n";
                            requestMaximum=std::max(requestMaximum,mismatch);
                        }
                        if(const auto shown=roll.diagnosticPitchLineAt(n.id,clip.startSeconds+n.startSeconds+a.timeSeconds))
                            displayMaximum=std::max(displayMaximum,std::abs(double(*shown*100-vibrato-a.targetMidi*100)));
                        else displayMaximum=10000;
                        if(delta>.02)detail+=n.label+","+n.id+","+juce::String(a.timeSeconds,9)+","+juce::String(delta,6)+"\n";
                    }
                }
            }
        }
        output.getChildFile(tag+"-mismatches.csv").replaceWithText("lyric,id,local_time,error_cents\n"+detail);
        std::cout<<tag<<"_points="<<count<<" render_error_cents="<<maximum<<" display_error_cents="<<displayMaximum<<std::endl;
        check(tag+"_curve_passes_through_points",count>0&&maximum<.02&&displayMaximum<.02);
        check(tag+"_notes_read_line_at_points",requestMaximum<.15);
        if(tag=="real_project"&&!data.tracks.empty()&&!data.tracks[0].clips.empty())
        {
            const auto& realTrack=data.tracks.front();
            const auto& realClip=realTrack.clips.front();
            if(realClip.notes.size()>=2)
            {
                roll.setFocusedTrack(realTrack.id);roll.setFocusedClip(realClip.id);roll.diagnosticRefresh();
                const auto realRequest=AudioEngine::utauRequestNotesForClip(data,realClip.id);
                const auto& left=realClip.notes[0];const auto& right=realClip.notes[1];
                const auto start=realClip.startSeconds+left.startSeconds;
                if(realRequest.size()>=2 && !left.pitchControlPoints.empty() && !right.pitchControlPoints.empty()
                    && realRequest[0].timelinePitchCents && realRequest[1].timelinePitchCents)
                {
                    const auto end=realClip.startSeconds+right.startSeconds;
                    juce::String trace="seconds,display,left_request,right_request\n";
                    const auto from=start+left.pitchControlPoints.back().timeSeconds;
                    const auto to=end+right.pitchControlPoints.front().timeSeconds;
                    for(int i=0;i<=100;++i)
                    {
                        const auto t=from+(to-from)*i/100.;
                        trace+=juce::String(t,9)+","+juce::String(roll.diagnosticPitchLineAt(left.id,t).value_or(-1),6)
                            +","+juce::String(realRequest[0].midiNote+realRequest[0].timelinePitchCents(t-start)/100.f,6)
                            +","+juce::String(realRequest[1].midiNote+realRequest[1].timelinePitchCents(t-end)/100.f,6)+"\n";
                    }
                    output.getChildFile("first-seam.csv").replaceWithText(trace);
                }
                roll.setSize(2000,1100);
                auto image=roll.createComponentSnapshot({int(roll.diagnosticEdgeX(start)) - 115,int(roll.diagnosticYForMidi(left.midiNote)) - 55,700,350});
                auto out=output.getChildFile("first-seam.png").createOutputStream();
                if(out){out->setPosition(0);out->truncate();juce::PNGImageFormat{}.writeImageToStream(image,*out);}
            }
        }
        if(tag=="synthetic")
        {
            const auto top=int(roll.diagnosticYForMidi(62))-25;
            const auto bottom=int(roll.diagnosticYForMidi(53))+25;
            auto image=roll.createComponentSnapshot({260,top,900,bottom-top});auto stream=output.getChildFile("points.png").createOutputStream();
            if(stream){stream->setPosition(0);stream->truncate();juce::PNGImageFormat{}.writeImageToStream(image,*stream);}
        }
    };
    ProjectData data;TrackData track;track.id="track";track.trackType=TrackType::utau;track.pitchAlgorithm=PitchAlgorithm::utau;
    ClipData clip;clip.id="clip";clip.durationSeconds=3;
    NoteData a;a.id="a";a.label="sheng";a.startSeconds=.5;a.durationSeconds=.5;a.midiNote=60;a.utauAutoPitchTransition=true;
    a.pitchControlPoints={{.08,60},{.48,60}};
    NoteData b=a;b.id="b";b.label="ge";b.startSeconds=1;b.midiNote=55;b.pitchControlPoints={{.12,55},{.4,55}};
    clip.notes={a,b};track.clips={clip};data.tracks={track};
    verify(data,"synthetic");
    for(const auto mode:{UtauMode::classic,UtauMode::jie,UtauMode::mou})
    {
        data.tracks[0].utauMode=mode;
        verify(data,"mode"+juce::String(int(mode)));
        auto moved=data;moved.tracks[0].clips[0].notes[0].pitchControlPoints.back()={.49,61.5f};
        moved.tracks[0].clips[0].notes[1].pitchControlPoints.front()={-.03,58.f};
        verify(moved,"crossed"+juce::String(int(mode)));
    }
    // An imported straight UST note carries a generated PBS in its baseline.
    // After editing the handles, the 40 ms between gei1 and ni must follow
    // the same natural curve as the rest of the phrase, even with auto off.
    a.label="gei1";a.startSeconds=1.5;a.durationSeconds=.375;a.midiNote=62;
    b.label="ni";b.startSeconds=1.875;b.durationSeconds=.125;b.midiNote=59;
    a.utauAutoPitchTransition=b.utauAutoPitchTransition=false;
    a.pitchSupportAuthored=b.pitchSupportAuthored=true;
    a.ustSourceSectionIndex=3;b.ustSourceSectionIndex=4;
    a.ustSourceSection="[#0001]\r\nLength=360\r\nLyric=gei1\r\nNoteNum=62\r\n";
    b.ustSourceSection="[#0002]\r\nLength=120\r\nLyric=ni\r\nNoteNum=59\r\n";
    a.ustBaseline=R"({"PBS":"0;0","PBW":"375","PBY":"0","PBM":"s"})";
    b.ustBaseline=R"({"PBS":"0;0","PBW":"125","PBY":"0","PBM":"s"})";
    a.pitchControlPoints={{-.008835809,58.45454f},{.074297189,62.04546f},{.234939759,60.81818f}};
    b.pitchControlPoints={{-.099899598,58.40909f},{.125,59.f}};
    data.tracks[0].clips[0].notes={a,b};
    std::vector<PitchCurveEditPoint> phrase;
    for(const auto& note:data.tracks[0].clips[0].notes)
        for(auto p:note.pitchControlPoints){p.timeSeconds+=note.startSeconds;phrase.push_back(p);}
    for(const auto mode:{UtauMode::classic,UtauMode::jie,UtauMode::mou})
    {
        const auto tag="edited_ust_"+juce::String(int(mode))+"_";
        data.tracks[0].utauMode=mode;
        ProjectModel model;model.resetDocument(data);I18n strings;PianoRollComponent roll(model,strings);
        roll.setSize(1400,700);roll.setPixelsPerSecond(600);roll.setFocusedTrack(track.id);
        roll.setFocusedClip(clip.id);roll.setTool(PianoRollComponent::Tool::points);roll.diagnosticRefresh();
        const auto request=AudioEngine::utauRequestNotesForClip(data,clip.id);
        const auto matches=[&](size_t i,double time)
        {
            if(i>=request.size()||!request[i].timelinePitchCents)return false;
            const auto& note=data.tracks[0].clips[0].notes[i];
            const auto drawn=roll.diagnosticPitchLineAt(note.id,time);
            const auto expected=evaluatePitchCurve(phrase,time);
            const auto sent=request[i].midiNote+request[i].timelinePitchCents(time-note.startSeconds)/100.f;
            return drawn&&std::abs(*drawn-expected)<.0015f&&std::abs(sent-expected)<.0015f;
        };
        const auto left=phrase[2].timeSeconds,right=phrase[3].timeSeconds;
        check(tag+"endpoints",matches(0,left)&&matches(0,right)&&matches(1,right));
        bool smooth=true;
        for(int i=1;i<32;++i)smooth&=matches(0,left+(right-left)*i/32.);
        check(tag+"natural_bridge_no_step",smooth&&matches(0,right-.00001)&&matches(1,right+.00001));
        check(tag+"overlap_reads_same_line",matches(0,(right+b.startSeconds)/2)&&matches(1,(right+b.startSeconds)/2));

        // Exercise the real points tool, including its uncommitted preview.
        const auto event=[&](juce::Point<float> at,juce::Point<float> from)
        {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1.f,0.f,0.f,0.f,0.f,
                &roll,&roll,juce::Time::getCurrentTime(),from,juce::Time::getCurrentTime(),1,false);
        };
        const juce::Point<float> grab(roll.diagnosticEdgeX(phrase[0].timeSeconds),roll.diagnosticYForMidi(phrase[0].targetMidi));
        const auto drop=grab.translated(-72.f,0.f);
        roll.mouseDown(event(grab,grab));
        const bool held=roll.diagnosticDraggingAnchor();
        roll.mouseDrag(event(grab.translated(-36.f,0.f),grab));
        roll.mouseDrag(event(drop,grab));
        const auto preview=roll.diagnosticOfferedPitchAnchors(a.id);
        const auto previewSpan=roll.diagnosticPitchLineSpan(a.id);
        const auto during=roll.diagnosticPitchLineAt(a.id,a.startSeconds-.05);
        roll.mouseUp(event(drop,grab));roll.diagnosticRefresh();
        const auto saved=model.snapshot();
        const auto& points=saved.tracks[0].clips[0].notes[0].pitchControlPoints;
        check(tag+"first_handle_preview",held&&preview.size()==3&&preview.front().timeSeconds<-.10
              &&previewSpan&&previewSpan->first<=a.startSeconds+preview.front().timeSeconds+1.e-6);
        const auto after=roll.diagnosticPitchLineAt(a.id,a.startSeconds-.05);
        const auto rendered=AudioEngine::utauRequestNotesForClip(saved,clip.id);
        check(tag+"first_handle_commit",points.size()==3&&points.front().timeSeconds<-.10
              &&!preview.empty()&&std::abs(points.front().timeSeconds-preview.front().timeSeconds)<1.e-6
              &&during&&after&&*during>phrase[0].targetMidi+.1f&&std::abs(*during-*after)<.0015f
              &&!rendered.empty()&&rendered[0].timelinePitchCents
              &&std::abs(*after-rendered[0].midiNote-rendered[0].timelinePitchCents(-.05)/100.f)<.0015f);
    }
    // Drag only the left tail. The untouched UST head is already a valid
    // endpoint, even when it comes from a dense contour rather than a handle.
    for (const auto mode : {UtauMode::classic, UtauMode::jie, UtauMode::mou})
    {
        auto pair = data;
        pair.tracks.front().utauMode = mode;
        auto& notes = pair.tracks.front().clips.front().notes;
        for (auto& n : notes)
        {
            n.pitchSupportAuthored = false;
            n.pitchControlPoints.clear();
            n.contour = {{0.,0.f,0.f,true},{n.durationSeconds,0.f,0.f,true}};
        }
        auto& left = notes[0];
        auto& right = notes[1];
        const auto tag = "tail_only_" + juce::String(int(mode)) + "_";
        const auto boundary = right.startSeconds;
        ProjectModel model; model.resetDocument(pair);
        I18n strings; PianoRollComponent roll(model, strings);
        roll.setSize(1500,800); roll.setPixelsPerSecond(650);
        roll.setFocusedTrack(track.id); roll.setFocusedClip(clip.id);
        roll.setTool(PianoRollComponent::Tool::points); roll.diagnosticRefresh();
        const auto event = [&](juce::Point<float> at, juce::Point<float> from)
        {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1.f,0.f,0.f,0.f,0.f,
                &roll,&roll,juce::Time::getCurrentTime(),from,juce::Time::getCurrentTime(),1,false);
        };
        const juce::Point<float> grab(roll.diagnosticEdgeX(boundary),roll.diagnosticYForMidi(left.midiNote));
        const juce::Point<float> drop(grab.x-78.f,roll.diagnosticYForMidi(60.8f));
        roll.mouseDown(event(grab, grab));
        const bool grabbed = roll.diagnosticDraggingAnchor();
        roll.mouseDrag(event(drop, grab));
        const auto draft = roll.diagnosticOfferedPitchAnchors(left.id);
        const auto head = roll.diagnosticOfferedPitchAnchors(right.id);
        const bool valid = grabbed && draft.size()==2 && draft.back().timeSeconds < left.durationSeconds-.08
            && !head.empty() && std::abs(head.front().timeSeconds)<1.e-8;
        check(tag+"drag_keeps_head",valid);
        if (!valid) { roll.mouseUp(event(drop, grab)); continue; }
        auto expected = draft;
        for (auto& p : expected) p.timeSeconds+=left.startSeconds;
        const auto from = expected.back().timeSeconds;
        expected.push_back({boundary,right.midiNote});
        expected.push_back({boundary+right.durationSeconds,right.midiNote});
        const auto samplesMatch = [&](auto at)
        {
            for (int j=0; j<=32; ++j)
            {
                const auto t = from + (boundary-from)*j/32.;
                if (std::abs(at(t)-evaluatePitchCurve(expected,t))>.0015f) return false;
            }
            return true;
        };
        const auto displayed = [&](double t){ return roll.diagnosticPitchLineAt(left.id,t).value_or(-1.f); };
        check(tag+"preview",samplesMatch(displayed));
        roll.mouseUp(event(drop, grab)); roll.diagnosticRefresh();
        const auto committed = model.snapshot();
        const auto& next = committed.tracks.front().clips.front().notes[1];
        check(tag+"released",samplesMatch(displayed) && next.pitchControlPoints.empty() && !next.pitchSupportAuthored);
        const auto requestMatches = [&](const ProjectData& project)
        {
            const auto request = AudioEngine::utauRequestNotesForClip(project,clip.id);
            return request.size()==2 && request[0].timelinePitchCents && request[1].timelinePitchCents
                && samplesMatch([&](double t){return request[0].midiNote+request[0].timelinePitchCents(t-left.startSeconds)/100.f;})
                && samplesMatch([&](double t){return request[1].midiNote+request[1].timelinePitchCents(t-boundary)/100.f;});
        };
        check(tag+"both_requests",requestMatches(committed));
        if (mode==UtauMode::mou)
        {
            const auto region = juce::Rectangle<int>(int(grab.x)-312,int(grab.y)-75,455,245);
            auto stream=output.getChildFile("tail-only.png").createOutputStream();
            if (stream) { stream->setPosition(0);stream->truncate();juce::PNGImageFormat{}.writeImageToStream(roll.createComponentSnapshot(region),*stream); }
            ProjectModel reopened;
            const auto file=output.getChildFile("tail-only.hjpx");
            juce::String reason;
            check(tag+"reload",model.save(file,reason) && reopened.load(file,reason) && requestMatches(reopened.snapshot()));
            // Preserve disconnected boundaries, but use the real head time
            // when the imported note has an untouched negative Mode 2 bend.
            const auto heldTail = [&](const ProjectData& project, float midi)
            {
                const auto plan=AudioEngine::projectTrackNotePitch(project.tracks.front(),{});
                return !plan.empty() && plan.front().continuousLocalCents
                    && std::abs(plan.front().midiNote+plan.front().continuousLocalCents(
                        left.durationSeconds-.03)/100.f-midi)<.0015f;
            };
            check(tag+"unedited_pair",heldTail(pair,left.midiNote));
            auto separated=committed;
            auto& neighbour=separated.tracks.front().clips.front().notes[1];
            neighbour.startSeconds+=.1;
            check(tag+"gap",heldTail(separated,draft.back().targetMidi));
            neighbour.startSeconds-=.2;
            check(tag+"independent_overlap",heldTail(separated,draft.back().targetMidi));
            neighbour=next; neighbour.label="RR";
            check(tag+"rest",heldTail(separated,draft.back().targetMidi));
            neighbour=next;
            neighbour.pitchControlPoints={{-.04,60.f},{.04,59.f,PitchCurveShape::smooth}};
            const auto bend=AudioEngine::projectTrackNotePitch(separated.tracks.front(),{});
            const auto mid=(from+boundary-.04)*.5;
            const bool reachesHead=bend.size()==2 && bend[0].continuousLocalCents && bend[1].continuousLocalCents
                && bend[0].ustTakeoverSeconds && std::abs(*bend[0].ustTakeoverSeconds-boundary+.04)<1.e-8
                && bend[0].continuousLocalCents(mid-left.startSeconds)<(draft.back().targetMidi-left.midiNote)*100.f-1.f
                && std::abs(bend[1].midiNote+bend[1].continuousLocalCents(-.04)/100.f-60.f)<.0015f
                && std::abs(bend[1].midiNote+bend[1].continuousLocalCents(.0)/100.f-59.5f)<.0015f;
            check(tag+"imported_bend",reachesHead);
            auto dense=committed;
            auto& contour=dense.tracks[0].clips[0].notes[1].contour;
            contour.insert(contour.begin()+1,PitchPoint{.005,0.f,0.f,true});
            contour[1].hasManualTarget=true; contour[1].manualTargetCents=25.f;
            const auto line=AudioEngine::projectTrackNotePitch(dense.tracks.front(),{});
            check(tag+"keep_dense_attack",line.size()==2 && line[1].continuousLocalCents
                && std::abs(line[1].continuousLocalCents(.005)-25.f)<.15f && requestMatches(dense));
        }
        check(tag+"undo",model.undo() && model.snapshot().tracks.front().clips.front().notes[0].pitchControlPoints.empty());
    }
    ProjectModel real;check("load_user_project",real.load(input,error));if(error.isEmpty())verify(real.snapshot(),"real_project");
    output.getChildFile("checks.txt").replaceWithText(log);return ok;
}
}
