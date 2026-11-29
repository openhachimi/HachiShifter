#pragma once
// One-shot import of an existing DiffSinger-style dataset (transcriptions CSV +
// dictionary + recordings) into the folder's native OTTO manifest, through the
// SAME CommunityDatasetIO authorities the GUI uses. No OTO is read or invented:
// the generated OTO is a product of this annotation, never its source.
#include "../CommunityDatasetIO.h"
#include "../NativeContextMaterialViews.h"
#include <iostream>

namespace hachi
{
inline bool runDatasetAnnotationImport(const juce::File& root, const juce::File& dictionary,
                                       const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    juce::String log; const auto note = [&](const juce::String& line) { log += line + "\n"; std::cout << line << std::endl; };
    CommunityDatasetIO::Report report;
    CommunityDatasetIO::Dataset dataset;
    CommunityDatasetIO::Dictionary dict;
    // Explicit documented policy: retain the exact raw annotation and allow only
    // a <=10 ms terminal playback projection onto the physical audio end. Raw
    // phone times and CSV bytes stay unchanged; nothing is clamped silently.
    if (!CommunityDatasetIO::read(root, dataset, report, {},
            CommunityDatasetIO::SourceEndPolicy::retainRawProjectPlayback, .010))
    { note("read_failed=" + report.errors.joinIntoString("; ")); output.getChildFile("import.txt").replaceWithText(log); return false; }
    note("dataset_recordings=" + juce::String(int(dataset.recordings.size())));    if (!CommunityDatasetIO::readDictionary(dictionary, dict, report))
    { note("dictionary_failed=" + report.errors.joinIntoString("; ")); output.getChildFile("import.txt").replaceWithText(log); return false; }
    CommunityDatasetIO::Options options;
    // Explicit consent: this dataset declares no independent native P/C pair, so
    // the declared nucleus onset becomes both markers through PronunciationTiming.
    options.confirmNucleusAsAlignmentAndConsonant = true;
    options.specials = CommunityDatasetIO::Specials::preserveDeclaredEvents;
    options.autoSelectPronunciations = true;
    // CVVC layout contract is opted in by the caller so a failure can be
    // isolated to CV segmentation or to VC transition generation.
    options.cvvcSegmentation = juce::SystemStats::getEnvironmentVariable("HACHI_CVVC_SEGMENTATION", "1") != "0";
    // Native virtual VC + P-start body needs COMPLETE C, unlike an OTO VC
    // trimmed before the burst/vowel and then followed by another full CV.
    // Keep base rows a true continuous chain and project signed full-C bridges.
    options.cvvcTransitions = juce::SystemStats::getEnvironmentVariable("HACHI_CVVC_TRANSITIONS", "0") == "1";
    std::vector<CommunityDatasetIO::Selection> selections;
    if (!CommunityDatasetIO::autoSelections(dataset, dict, options, selections, report))
    { note("selection_failed=" + report.errors.joinIntoString("; ") + " warnings=" + report.warnings.joinIntoString("; ")); output.getChildFile("import.txt").replaceWithText(log); return false; }
    note("selections=" + juce::String(int(selections.size())));
    CommunityDatasetIO::Plan plan;
    if (!CommunityDatasetIO::planImport(dataset, dict, selections, options, plan, report))
    { note("plan_failed=" + report.errors.joinIntoString("; ") + " warnings=" + report.warnings.joinIntoString("; ")); output.getChildFile("import.txt").replaceWithText(log); return false; }
    note("planned_audio=" + juce::String(int(plan.audio.size())));
    NativeContextMaterialViews::Options views;
    views.contextual = false; views.bridges = !options.cvvcTransitions;
    views.minimumPrefixSeconds=.001;views.prefixFraction=.6;views.maximumPrefixSeconds=.070;
    NativeContextMaterialViews::Report viewReport; juce::String viewError;
    if (!NativeContextMaterialViews::append(plan, views, viewReport, viewError))
    { note("body_projection_failed=" + viewError); output.getChildFile("import.txt").replaceWithText(log); return false; }
    note("signed_full_consonant_bridges=" + juce::String(viewReport.bridges));
    note("hidden_vowel_bodies=" + juce::String(viewReport.vowelBodies));
    if (!CommunityDatasetIO::publish(plan, report))
    { note("publish_failed=" + report.errors.joinIntoString("; ")); output.getChildFile("import.txt").replaceWithText(log); return false; }
    note("published_manifest=" + plan.manifest.getFullPathName());
    for (const auto& warning : report.warnings) note("warning=" + warning.substring(0, 512));
    output.getChildFile("import.txt").replaceWithText(log);
    return true;
}
}
