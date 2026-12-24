#pragma once
#include "../SettingsComponent.h"
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
bool SettingsComponent::diagnosticResamplerSelection(const juce::File& resampler)
{
    if(!resampler.existsAsFile())return false;
    juce::TemporaryFile temp(".settings");
    juce::PropertiesFile::Options options;
    options.applicationName="HachiShifterNext";
    options.storageFormat=juce::PropertiesFile::storeAsXML;
    juce::AudioDeviceManager devices;
    I18n lang;
    bool ok=true;
    const auto check=[&](const char* what,bool pass){std::cout<<what<<"="<<pass<<std::endl;ok&=pass;};
    const auto path=resampler.getFullPathName();
    int applied=0;
    {
        juce::PropertiesFile props(temp.getFile(),options);
        props.setValue("algorithm.utauOutputEngine","pc-nsf-hifigan");
        props.setValue("algorithm.utauResampler",path);
        SettingsComponent page(lang,devices,props,[&]{++applied;});
        const auto id=[&]{return page.utauOutputEngine.getSelectedId();};
        check("load_keeps_manual_engine",id()==2);
        page.resamplerPicked({});
        check("cancel_unchanged",id()==2&&page.utauResamplerPath.getText()==path);
        page.resamplerPicked(resampler);
        check("browse_same_file_switches",id()==1);
        page.applyButton.onClick();
        check("apply_resampler",applied==1&&props.getValue("algorithm.utauOutputEngine")=="resampler"
             &&props.getValue("algorithm.utauResampler")==path);
        page.utauOutputEngine.setSelectedId(2,juce::dontSendNotification);
        page.applyButton.onClick();
        check("manual_hifisampler_wins",id()==2&&props.getValue("algorithm.utauOutputEngine")=="pc-nsf-hifigan");
        auto* input=dynamic_cast<juce::TextEditor*>(page.utauResamplerPath.getChildComponent(0));
        if(!input||!input->onTextChange)return false;
        for(const auto& invalid:{juce::String(),path+".missing.exe",resampler.getParentDirectory().getFullPathName(),
            temp.getFile().getFullPathName(),resampler.getParentDirectory().getParentDirectory().getChildFile("WCSNDM-CS.exe").getFullPathName()})
        {
            input->setText(invalid,false);input->onTextChange();
            check("invalid_does_not_select_engine",id()==2);
        }
        page.utauWavtoolPath.setText(path);
        check("wavtool_independent",id()==2);
        page.utauWavtoolPath.setText({});
        input->setText("  \""+path+"\"  ",false);input->onTextChange();
        check("quoted_paste_switches",id()==1);
        page.applyButton.onClick();
        check("normalized_path",props.getValue("algorithm.utauResampler")==path);
        page.utauOutputEngine.setSelectedId(2,juce::dontSendNotification);
        page.applyButton.onClick();
    }
    check("apply_not_repeated_on_close",applied==4);
    {
        juce::PropertiesFile props(temp.getFile(),options);
        SettingsComponent page(lang,devices,props,[&]{++applied;});
        check("manual_choice_reopens",page.utauOutputEngine.getSelectedId()==2);
        page.utauResamplerPath.setText({});
        page.updateUtauResampler();
        page.utauResamplerPath.setText(path);
    }
    {
        juce::PropertiesFile props(temp.getFile(),options);
        check("close_flushes_pending_paste",applied==5&&props.getValue("algorithm.utauOutputEngine")=="resampler"
            &&props.getValue("algorithm.utauResampler")==path&&props.getValue("algorithm.utauWavtool").isEmpty());
    }
    {
        juce::PropertiesFile props(temp.getFile(),options);
        AudioEngine engine(false);
        const auto hifi=[&]{return engine.currentUtauOutputEngine()==UtauOutputEngine::pcNsfHifigan;};
        const auto apply=[&]{engine.applyUtauOutputPreferences(props);};
        apply();
        check("valid_persisted_path_external",!hifi()&&engine.currentUtauResamplerFile()==resampler);
        {
            SettingsComponent page(lang,devices,props,apply);
            page.utauResamplerPath.setText("   ");
            page.updateUtauResampler();
            check("clear_switches_to_hifi",page.utauOutputEngine.getSelectedId()==2
                && !page.utauOutputEngine.isItemEnabled(1));
            page.applyButton.onClick();
            check("empty_applied",hifi()&&props.getValue("algorithm.utauResampler").isEmpty()
                &&props.getValue("algorithm.utauOutputEngine")=="pc-nsf-hifigan");
            page.resamplerPicked(resampler);
            page.applyButton.onClick();
            check("valid_after_clear",!hifi()&&page.utauOutputEngine.isItemEnabled(1));
            page.utauResamplerPath.setText(path+".missing.exe");
        }
        check("missing_on_close",hifi()&&props.getValue("algorithm.utauOutputEngine")=="pc-nsf-hifigan");
        props.setValue("algorithm.utauOutputEngine","resampler");
        apply();
        check("legacy_stale_preference",hifi());
        juce::TemporaryFile probe(".exe");
        const auto file=probe.getFile();
        if(!file.replaceWithText("temporary test fixture"))return false;
        {
            SettingsComponent page(lang,devices,props,apply);
            check("invalid_on_load",page.utauOutputEngine.getSelectedId()==2);
            page.resamplerPicked(file);
            page.applyButton.onClick();
            check("before_moving_file",!hifi()&&engine.currentUtauResamplerFile()==file);
            if(!file.deleteFile())return false;
            check("disappeared_detected",engine.utauResamplerDisappeared());
            engine.syncProject(ProjectData{});
            check("live_fallback_on_sync",hifi()&&!engine.utauResamplerDisappeared());
            page.updateUtauResampler();
            check("unchanged_path_rechecked",page.utauOutputEngine.getSelectedId()==2);
            page.applyButton.onClick();
            check("stale_path_retained",props.getValue("algorithm.utauResampler")==file.getFullPathName()
                &&props.getValue("algorithm.utauOutputEngine")=="pc-nsf-hifigan");
            page.resamplerPicked(resampler);
            page.applyButton.onClick();
            page.utauResamplerPath.setText({});
        }
        check("clear_on_close",hifi()&&props.getValue("algorithm.utauResampler").isEmpty());
    }
    return ok;
}
}
