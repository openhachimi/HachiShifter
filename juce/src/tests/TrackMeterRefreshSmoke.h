#pragma once
#include "../TrackListComponent.h"
#include "../Theme.h"
#include <iostream>
namespace hachi
{
inline bool runTrackMeterRefreshSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    ProjectData data;TrackData t;t.id="meter-track";t.name="native meter";t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::mld5;t.compose=true;t.accompaniment=false;data.tracks={t};
    ProjectModel model;model.resetDocument(data);I18n strings;TrackListComponent view(model,strings);view.setBounds(0,0,320,240);view.setSelectedTrack(t.id);
    float peak=0;juce::String caption="MLD5";int captionQueries=0;
    view.peakProvider=[&](const auto&){return peak;};view.outputEngineNameProvider=[&](const auto&){++captionQueries;return caption;};
    check("initial_caption_refreshes_complete_row",view.refreshMeters());
    check("unchanged_caption_refreshes_meters_only",!view.refreshMeters());caption="MLD5 updated";
    check("runtime_engine_caption_change_still_refreshes_row",view.refreshMeters());
    const auto draw=[&](){juce::Image image(juce::Image::RGB,320,240,true,juce::SoftwareImageType{});juce::Graphics g(image);view.paint(g);return image;};
    const auto old=draw();peak=.75f;const auto expected=draw();auto partial=old.createCopy();const auto beforeQueries=captionQueries;
    {juce::Graphics g(partial);g.reduceClipRegion({292,0,28,240});view.paint(g);}
    check("meter_clip_does_not_shape_static_track_caption",captionQueries==beforeQueries);
    bool same=true;juce::Image::BitmapData a(partial,juce::Image::BitmapData::readOnly),b(expected,juce::Image::BitmapData::readOnly);
    for(int y=0;y<240&&same;++y)for(int x=0;x<320;++x)if(a.getPixelColour(x,y)!=b.getPixelColour(x,y)){same=false;break;}
    check("meter_only_repaint_matches_complete_repaint_pixels",same);
    return output.getChildFile("meter-refresh-verification.txt").replaceWithText(log)&&ok;
}
}
