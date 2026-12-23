#pragma once
namespace hachi {
inline int runPrefixWaveformSmoke(const juce::StringArray& arguments)
{
    ProjectModel model;
    juce::String error;
    if (!model.load(juce::File(arguments[1].unquoted()), error))
    { std::cout << error << std::endl; return 2; }
    const auto data = model.snapshot();
    if (data.tracks.empty() || data.tracks[0].clips.empty() || data.tracks[0].clips[0].notes.size()!=2)
    { return 2; }
    const auto& track = data.tracks.front();
    const auto& clip = track.clips.front();
    const auto& left = clip.notes[0];
    const auto& right = clip.notes[1];
    const auto automatic = !left.amplitudeEnvelope.empty() && !right.amplitudeEnvelope.empty()
        && left.amplitudeEnvelope.back().autoFade == backend::AutoFadeSide::tail
        && right.amplitudeEnvelope.front().autoFade == backend::AutoFadeSide::head;
    const juce::File folder(arguments[3].unquoted());
    if(folder.exists()||!juce::File(arguments[2].unquoted()).existsAsFile()||folder.createDirectory().failed())return 4;
    auto engine = std::make_unique<AudioEngine>(false);
    engine->setUtauResamplerFile(juce::File(arguments[2].unquoted()));
    engine->prepareToPlay(512,48000.);
    engine->selectEveryUtauNote(data);
    engine->syncProject(data);
    for (int i=0;i<600 && (engine->preparationPending()||engine->renderProgress());++i) juce::Thread::sleep(100);
    engine->refreshUtauWaveforms();
    const auto waves = engine->utauNoteWaveforms();
    bool ok = !engine->preparationPending()&&!engine->renderProgress()&&waves && waves->size()==2;
    if (ok)
    {
        const auto& a=waves->at(0);
        const auto& b=waves->at(1);
        const auto& mix=a.prefixMix;
        ok = !a.unshapedMaxima.empty() && !b.unshapedMaxima.empty()
            && (automatic ? mix && mix==b.prefixMix : !mix && !b.prefixMix);
        if (automatic && ok)
        {
            const auto at=right.amplitudeEnvelope.front().timeSeconds;
            const auto end=left.amplitudeEnvelope.back().timeSeconds;
            ok=std::abs(mix->from-at)<.0001 && std::abs(mix->duration-(end-at))<.0001
                && !mix->maxima.empty() && mix->maxima.size()==mix->minima.size()
                && *std::max_element(mix->maxima.begin(),mix->maxima.end())>.001f;
            juce::String peaks="min,max\n";
            for(size_t i=0;i<mix->maxima.size();++i)
                peaks+=juce::String(mix->minima[i],8)+","+juce::String(mix->maxima[i],8)+"\n";
            folder.getChildFile("seam.csv").replaceWithText(peaks);
        }
        I18n strings;
        auto roll=std::make_unique<PianoRollComponent>(model,strings);
        roll->setSize(1900,1100);
        roll->setPixelsPerSecond(1800.f);
        roll->setFocusedTrack(track.id);
        roll->setFocusedClip(clip.id);
        roll->setShowUtauWaveforms(true);
        roll->setUtauNoteWaveforms(waves);
        roll->diagnosticRefresh();
        auto image=roll->createComponentSnapshot({int(roll->diagnosticEdgeX(clip.startSeconds+right.startSeconds))-170,
            int(roll->diagnosticYForMidi(right.midiNote))-120,700,240});
        auto out=folder.getChildFile("wave.png").createOutputStream();
        if(out){out->setPosition(0);out->truncate();juce::PNGImageFormat{}.writeImageToStream(image,*out);}

        // Exercise the real scrolling coordinate system with the two overlapped notes.
        juce::Viewport viewport;
        viewport.setSize(700, 240);
        viewport.setViewedComponent(roll.get(), false);
        viewport.setViewPosition(int(roll->diagnosticEdgeX(clip.startSeconds + right.startSeconds)) - 170,
                                 int(roll->diagnosticYForMidi(right.midiNote)) - 120);
        const auto badge = roll->diagnosticPrefixBadgeBounds(left.id);
        const auto pos = badge.getCentre();
        const auto time = juce::Time::getCurrentTime();
        const auto revision = model.revisionNumber();
        roll->setSelectedNoteIds({right.id});
        juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), pos,
            juce::ModifierKeys::leftButtonModifier, 1.f, 0.f, 0.f, 0.f, 0.f,
            roll.get(), roll.get(), time, pos, time, 2, false);
        roll->mouseDown(click);
        roll->mouseUp(click);
        const auto picked = !badge.isEmpty() && viewport.getViewArea().toFloat().contains(badge)
            && roll->selectedNoteIds() == std::vector<juce::String>{left.id};
        roll->mouseDoubleClick(click);
        const auto editsPrefix = roll->diagnosticAliasEditorNoteId() == left.id
            && roll->diagnosticAliasEditorText() == left.label;
        roll->diagnosticCancelAliasEdit();
        std::cout << "badge_selected=" << picked << " badge_lyric=" << editsPrefix << std::endl;
        ok &= picked && editsPrefix && model.revisionNumber() == revision;
    }
    std::cout<<"auto="<<automatic<<" waves="<<(waves?waves->size():0)<<" ok="<<ok<<std::endl;
    return ok?0:4;
}
}
