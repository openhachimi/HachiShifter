#pragma once
#include "../PronunciationCandidateBox.h"
#include "../Theme.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// The picker lists recordings as notes: a block whose width is the material's
// length, its pronunciation written on the block, the waveform inside it, and
// the duration stated as a duration. Also checks that painting a page does not
// open the whole library and that listing latency stays bounded.
inline bool runCandidateNoteRowSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    // Real WAV files: a short cut and a long vowel, so block widths must differ.
    const auto writeWave=[&](const juce::File& file,double seconds,double hz)
    {
        auto stream=file.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),44100,1,16,{},0):nullptr);
        if(!writer)return false;
        juce::AudioBuffer<float> pcm(1,int(44100*seconds));
        for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,float(.3*std::sin(juce::MathConstants<double>::twoPi*hz*i/44100.)));
        return writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto shortFile=output.getChildFile("short-ka.wav"),longFile=output.getChildFile("long-a.wav");
    check("real_short_and_long_recordings",writeWave(shortFile,.12,220)&&writeWave(longFile,1.4,330));
    std::vector<PronunciationCandidateBox::Candidate> rows;
    const auto add=[&](const juce::File& file,const juce::String& alias,double from,double to,std::optional<double> pitch)
    {PronunciationCandidateBox::Candidate c;c.audio=file;c.audioId="audio";c.regionId="region-"+alias;c.alias=alias;c.startSeconds=from;c.endSeconds=to;c.annotatedPitchSemitones=pitch;rows.push_back(std::move(c));};
    add(shortFile,"ka",.10,.22,0.0);add(longFile,"a",.30,1.70,-2.5);
    for(int i=0;i<40;++i)add(longFile,"pad"+juce::String(i),.0,.5,std::nullopt);
    I18n strings;bool chosen=false;PronunciationCandidateBox box(strings,rows,[&](const auto&){chosen=true;},[]{});
    box.setSize(560,420);box.resized();
    const auto& first=rows[0];const auto& second=rows[1];
    const auto blockShort=PronunciationCandidateBox::noteBlockFor(first,{0,0,540,PronunciationCandidateBox::rowHeight});
    const auto blockLong=PronunciationCandidateBox::noteBlockFor(second,{0,0,540,PronunciationCandidateBox::rowHeight});
    check("long_material_gets_a_longer_note_block",blockLong.getWidth()>blockShort.getWidth()+20);
    check("block_stays_inside_the_row",blockLong.getRight()<=540&&blockShort.getX()>=0);
    check("duration_is_stated_as_a_duration",box.diagnosticRowText(0).endsWith(" s")&&!box.diagnosticRowText(0).contains("ms"));
    check("duration_matches_the_material",box.diagnosticRowText(1).startsWith("1.40"));
    // Paint the whole visible page: blocks must be drawn, waveforms must load
    // lazily and the open-recording cap must hold.
    juce::Image page(juce::Image::RGB,560,420,true,juce::SoftwareImageType{});
    {juce::Graphics g(page);g.fillAll(Palette::panel);for(int row=0;row<std::min(9,box.diagnosticCandidateCount());++row)box.diagnosticPaintRow(row,g,540,PronunciationCandidateBox::rowHeight,row==1);}
    check("painting_a_page_opens_only_a_bounded_number_of_recordings",box.diagnosticOpenedRecordings()<=2);
    check("open_recordings_never_exceed_the_cap",box.diagnosticOpenRecordings()<=int(CandidateWaveformCache::maximumOpenRecordings));
    // Paint the short row alone as well: the page loop intentionally repaints
    // one compact ListBox row repeatedly at y=0, so later rows must not hide
    // this assertion. The waveform/pitch guide must be visible before any click.
    juce::Image shortRow(juce::Image::RGB,560,PronunciationCandidateBox::rowHeight,true,juce::SoftwareImageType{});
    {juce::Graphics g(shortRow);g.fillAll(Palette::panel);box.diagnosticPaintRow(0,g,540,PronunciationCandidateBox::rowHeight,false);}
    int ink=0;for(int y=4;y<PronunciationCandidateBox::rowHeight-4;++y)for(int x=blockShort.getX()+2;x<blockShort.getRight()-2;++x)
        if(shortRow.getPixelAt(x,y).getBrightness()>Palette::panel.getBrightness()+.02f)++ink;
    check("waveform_or_label_ink_is_present_in_the_block",ink>0);
    // A scalar tuning offset must NEVER become a fabricated horizontal F0.
    auto measured=std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for(int i=0;i<=100;++i){const auto t=.30+1.4*i/100.;const float midi=60.f+float(1.2*std::sin(i*.13));measured->push_back({t,midi,midi,i<40||i>55});}
    box.setSourcePitch(rows[1],measured);
    check("full_measured_contour_and_UV_retained",box.diagnosticSourcePitch(rows[1])==measured&&measured->at(20).midi!=measured->at(30).midi&&!measured->at(50).voiced);
    juce::Image contourImage(juce::Image::RGB,540,PronunciationCandidateBox::rowHeight,true,juce::SoftwareImageType{});
    {juce::Graphics g(contourImage);g.fillAll(Palette::panel);box.diagnosticPaintRow(1,g,540,PronunciationCandidateBox::rowHeight,false);}
    auto imageStream=output.getChildFile("measured-contour-row.png").createOutputStream();juce::PNGImageFormat png;
    check("actual_measured_pitch_row_snapshot_saved",imageStream&&png.writeImageToStream(contourImage,*imageStream));
    check("empty_row_reports_no_duration",box.diagnosticRowText(9999).isEmpty());
    check("choosing_still_works",[&]{box.diagnosticSelect(0);box.diagnosticCommit();return chosen;}());
    const auto started=juce::Time::getMillisecondCounterHiRes();
    PronunciationCandidateBox again(strings,rows,[](const auto&){},[]{});
    const auto constructionMs=juce::Time::getMillisecondCounterHiRes()-started;
    check("listing_41_rows_does_not_open_recordings",again.diagnosticOpenedRecordings()==0);
    check("listing_41_rows_stays_under_50ms",constructionMs<50.);
    log+="construction_ms="+juce::String(constructionMs,3)+"\n";
    return output.getChildFile("candidate-note-row-verification.txt").replaceWithText(log)&&ok;
}
}
