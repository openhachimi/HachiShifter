#include "NativeAudioClipboard.h"
#include "WindowLayout.h"
#include "DecibelGainDialog.h"
#include "PanValueDialog.h"
#include "VoicebankFolderChooser.h"
#include "MainComponent.h"
#include "FbfqLabels.h"
#include "TtsMaterialMove.h"
#include "TtsMaterialExport.h"
#include "FlatPitchHost.h"
#include "SpliceEditor.h"
#include "WcsTonePanel.h"
#include "backend/WcsNeural.h"
#include "backend/NativeAnalysisCache.h"
#include "LocalAiPanel.h"
#include "AboutPanel.h"
#include "ExportWaitAuthority.h"
#include "TuningFragmentStore.h"
#include "MaterialInbox.h"
#include "MaterialCollection.h"
#include "NativeSourceTimeMap.h"
#include "NativeNoteTiming.h"
#include "StartupLog.h"
#include "backend/NsfHifiganRenderer.h"
#include "backend/DiffSingerRenderer.h"
#include "OtoWaveformEditorComponent.h"
#include "NativeMaterialWaveformEditor.h"
#include "OttoMaterialIO.h"
#include "OttoMaterialMigration.h"
#include "PronunciationCandidateBox.h"
#include "MaterialPronunciationCatalog.h"
#include "NativeAutoMaterialIndex.h"
#include "MaterialSourceAnalysisCache.h"
#include <mutex>
#include <juce_cryptography/juce_cryptography.h>
#include "AdvancedEnvelopePanel.h"
#include "AccompanimentTempoPanel.h"
#include "UtauOutputEnginePanel.h"
#include "NativeAudioOverlap.h"
#include "NativeVirtualAutoConnect.h"
#include "NativeConsonantMergeDetection.h"
#include "MelodyneImportOptimization.h"
#include "MelodyneTrackSelector.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <thread>
#include <future>
#include <set>

namespace hachi
{
namespace
{
juce::String utf8(const char* text) { return I18n::uiText(text); }
// D-3 batch 1: a dialog button or error prompt now reads a key from
// resources/lang/translations.tsv instead of existing only as Chinese text.
// The literal is still the pre-D-3 text, restored by HACHI_UI_I18N_BATCH1=0.
juce::String keyedText(const char* key, const char* literal)
{
    return juce::SystemStats::getEnvironmentVariable("HACHI_UI_I18N_BATCH1","1")!="0" ? I18n{}.text(key) : utf8(literal);
}
constexpr bool nsfPickerItem(int id) { return id == 2; }

std::optional<double> clipLengthSeconds(const juce::String& input)
{
    const auto text = input.trim();
    if (text.isEmpty() || !text.containsOnly("0123456789.")
        || text.retainCharacters(".").length() > 1
        || text.retainCharacters("0123456789").isEmpty()) return {};
    const auto value = text.getDoubleValue();
    if (!std::isfinite(value) || value < 0.01) return {};
    return value;
}

// Draft controls only. The existing output tool picker edits these paths;
// project setters run only when the enclosing Edit dialog is applied.
class ClipEditDialog final : public juce::AlertWindow
{
public:
    ClipEditDialog(I18n& i18n, const TrackData& track, const ClipData& clip, juce::Component* owner)
        : juce::AlertWindow(i18n.text("clip.editLength"), i18n.text("clip.lengthHint"),
                           juce::MessageBoxIconType::NoIcon, owner),
          strings(i18n), trackId(track.id), trackName(track.name),
          resampler(track.outputResampler), wavtool(track.outputWavtool)
    {
        addTextEditor("length", juce::String(clip.durationSeconds, 6), strings.text("clip.lengthSeconds"));
        addComboBox("output", {strings.text("output.inherit"), juce::String::fromUTF8("HiFisampler（PC-NSF-HiFiGAN）"),
            strings.text("output.resampler")}, strings.text("clip.outputEngine"));
        auto* choice = getComboBoxComponent("output");
        choice->setSelectedId(track.outputEngine == UtauOutputEngine::inherit ? 1 : track.outputEngine == UtauOutputEngine::pcNsfHifigan ? 2 : 3,
                              juce::dontSendNotification);
        canChooseOutput = trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track);
        choice->setEnabled(canChooseOutput);
        configure.setButtonText(strings.text("clip.configureResampler"));
        configure.setSize(300, 30); addCustomComponent(&configure);
        choice->onChange = [this] { configure.setEnabled(canChooseOutput && getComboBoxComponent("output")->getSelectedId() == 3); };
        choice->onChange();
        configure.onClick = [this]
        {
            auto panel = std::make_unique<UtauOutputEnginePanel>(strings, trackName, resampler, wavtool);
            juce::Component::SafePointer<ClipEditDialog> safe(this);
            panel->onApply = [safe](const juce::File& r, const juce::File& w)
            { if (safe) { safe->resampler = r; safe->wavtool = w; } };
            juce::DialogWindow::LaunchOptions options;
            options.dialogTitle = strings.text("output.resampler"); options.dialogBackgroundColour = Palette::panel;
            options.content.setOwned(panel.release()); options.componentToCentreAround = this;
            options.useNativeTitleBar = true; options.escapeKeyTriggersCloseButton = true; options.resizable = true;
            windowLayout::launchDialog(options);
        };
        addButton(strings.text("dialog.apply"), 1, juce::KeyPress(juce::KeyPress::returnKey));
        addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        getTextEditor("length")->onTextChange = [this]
        { getButton(0)->setEnabled(clipLengthSeconds(getTextEditorContents("length")).has_value()); };
    }
    UtauOutputEngine selectedEngine() const
    {
        const auto id = getComboBoxComponent("output")->getSelectedId();
        return id == 2 ? UtauOutputEngine::pcNsfHifigan : id == 3 ? UtauOutputEngine::resampler : UtauOutputEngine::inherit;
    }
    I18n& strings;
    juce::String trackId, trackName;
    juce::File resampler, wavtool;
    bool canChooseOutput = false;
    std::uint64_t openedRevision=0;
    juce::TextButton configure;
};

class EnvelopePresetMenuItem final : public juce::PopupMenu::CustomComponent
{
public:
    explicit EnvelopePresetMenuItem(const PianoRollComponent::EnvelopePreset& value) : preset(value)
    {
        setName(I18n::uiText(preset.name.toRawUTF8()));
    }
    void getIdealSize(int& width, int& height) override
    { width=std::max(166,juce::roundToInt(getLookAndFeel().getPopupMenuFont().getStringWidthFloat(I18n::uiText(preset.name.toRawUTF8())))+106);height=34; }
    void paint(juce::Graphics& g) override
    {
        const auto highlighted=isItemHighlighted();
        g.fillAll(findColour(highlighted ? juce::PopupMenu::highlightedBackgroundColourId
                                        : juce::PopupMenu::backgroundColourId));
        const juce::Rectangle<float> plot(10.0f,8.0f,66.0f,18.0f);
        using From=PianoRollComponent::EnvelopePresetPoint::From;
        struct Knot { double seconds; bool fromEnd; float gainDb; };
        std::vector<Knot> knots{{0.0,false,-60.0f}};
        for(const auto& point:preset.points)
            knots.push_back({point.from==From::beat ? 0.06+point.seconds : point.seconds,
                             point.from==From::soundEnd,point.gainDb});
        knots.push_back({0.0,true,-60.0f});
        // Retain the old thumbnail proportions: make short ramps legible.
        double rampSeconds=0.0;
        for(size_t i=1;i<knots.size();++i)
            if(knots[i].fromEnd==knots[i-1].fromEnd)
                rampSeconds+=std::abs(knots[i].seconds-knots[i-1].seconds);
        const auto scale=plot.getWidth()*0.62/std::max(1.0e-6,rampSeconds);
        juce::Path shape;
        for(size_t i=0;i<knots.size();++i)
        {
            const auto& knot=knots[i];
            const auto x=static_cast<float>(knot.fromEnd ? plot.getRight()-scale*knot.seconds
                                                       : plot.getX()+scale*knot.seconds);
            const auto level=knot.gainDb<=-59.9f ? 0.0f : std::pow(10.0f,knot.gainDb/20.0f);
            const auto y=plot.getBottom()-plot.getHeight()*level;
            if(i==0)shape.startNewSubPath(x,y);else shape.lineTo(x,y);
        }
        shape.closeSubPath();
        const auto tint=juce::Colour(0xff72d6aa);
        g.setColour(tint.withAlpha(highlighted ? 0.42f : 0.26f));g.fillPath(shape);
        g.setColour(tint);g.strokePath(shape,juce::PathStrokeType(1.5f));
        g.setColour(findColour(highlighted ? juce::PopupMenu::highlightedTextColourId
                                         : juce::PopupMenu::textColourId));
        g.setFont(getLookAndFeel().getPopupMenuFont());
        g.drawText(I18n::uiText(preset.name.toRawUTF8()),86,0,getWidth()-96,getHeight(),juce::Justification::centredLeft);
    }
private:
    PianoRollComponent::EnvelopePreset preset;
};

class WavExportAdvanced final : public juce::Component
{
public:
    WavExportAdvanced(const I18n& strings, const juce::String& unavailable)
        : caption(strings.text("export.advanced")), supported(unavailable.isEmpty())
    {
        header.setComponentID("export-advanced");
        breath.setComponentID("export-breath");
        nonBreath.setComponentID("export-non-breath");
        breath.setButtonText(strings.text("export.breathOnly"));
        nonBreath.setButtonText(strings.text("export.nonBreathOnly"));
        breath.setEnabled(supported); nonBreath.setEnabled(supported);
        breath.setTooltip(unavailable); nonBreath.setTooltip(unavailable);
        help.setText(supported ? strings.text("export.componentHelp") : unavailable, juce::dontSendNotification);
        // An unavailable component export is a warning, not a hint: the text
        // says why the option cannot be used, so it wears the palette's warning
        // ink (readable on this surface) instead of the ordinary label colour.
        if (!supported && Palette::warningTokenEnabled())
            help.setColour(juce::Label::textColourId, Palette::warningInk(Palette::panel));
        help.setFont(juce::FontOptions(13.0f));
        help.setJustificationType(juce::Justification::topLeft);
        addAndMakeVisible(header); addChildComponent(breath); addChildComponent(nonBreath); addChildComponent(help);
        breath.onClick = [this] { if (breath.getToggleState()) nonBreath.setToggleState(false, juce::dontSendNotification); };
        nonBreath.onClick = [this] { if (nonBreath.getToggleState()) breath.setToggleState(false, juce::dontSendNotification); };
        header.onClick = [this]
        {
            expanded = !expanded;
            breath.setVisible(expanded); nonBreath.setVisible(expanded); help.setVisible(expanded);
            updateCaption();
            if (onExpand) onExpand();
        };
        updateCaption(); setSize(430, 32);
    }
    WavExportComponent selected() const
    {
        if (!supported) return WavExportComponent::full;
        return breath.getToggleState() ? WavExportComponent::breath
            : nonBreath.getToggleState() ? WavExportComponent::nonBreath : WavExportComponent::full;
    }
    int preferredHeight() const { return expanded ? 164 : 32; }
    std::function<void()> onExpand;
    void resized() override
    {
        auto bounds = getLocalBounds();
        header.setBounds(bounds.removeFromTop(30)); bounds.removeFromTop(6);
        breath.setBounds(bounds.removeFromTop(29));
        nonBreath.setBounds(bounds.removeFromTop(29)); bounds.removeFromTop(6);
        help.setBounds(bounds);
    }
private:
    void updateCaption()
    {
        auto text = (expanded ? juce::String::fromUTF8("▾ ") : juce::String::fromUTF8("▸ ")) + caption;
        if (!expanded && selected() != WavExportComponent::full)
            text += " · " + (selected() == WavExportComponent::breath ? breath.getButtonText() : nonBreath.getButtonText());
        header.setButtonText(text);
    }
    juce::TextButton header;
    juce::ToggleButton breath, nonBreath;
    juce::Label help;
    juce::String caption;
    bool supported = false, expanded = false;
};

}

juce::Rectangle<int> DropdownButton::textAreaFor(juce::Rectangle<int> bounds)
{
    return bounds.reduced(4, 0).withTrimmedRight(HachiLookAndFeel::dropdownArrowWidth);
}

void DropdownButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground(g, *this,
        findColour(juce::TextButton::buttonColourId), highlighted, down);
    g.setColour(findColour(getToggleState() ? juce::TextButton::textColourOnId
                                            : juce::TextButton::textColourOffId)
                    .withAlpha(highlighted || down ? 1.0f : 0.86f));
    g.setFont(getLookAndFeel().getTextButtonFont(*this, getHeight()));
    g.drawText(getButtonText(), textAreaFor(getLocalBounds()),
               juce::Justification::centred, false);
    HachiLookAndFeel::drawDropdownArrow(g, getLocalBounds());
}

struct MainComponent::MaterialInputSession
{
    MaterialInputAction action=MaterialInputAction::insert;
    juce::String noteId,aliasNoteId,trackId,query,bindingKey,previewKey;
    double atSeconds=0;std::uint64_t serial=0;bool aliasSuspended=false,ready=false,resolving=false;
    std::atomic_bool active{true};
    // Small diagnostics only; atomics permit progress observation without
    // touching worker-owned Catalog data or extending a cancelled lifetime.
    std::atomic<int> diagnosticPhase{0},diagnosticCatalogEntries{0},diagnosticCandidates{0};
    double diagnosticCreatedMs=juce::Time::getMillisecondCounterHiRes();
    std::atomic<double> diagnosticIndexStartMs{0},diagnosticIndexEndMs{0};
    std::atomic<double> diagnosticInventoryPrepareMs{0},diagnosticRetargetMs{0};
    std::atomic<std::uint64_t> diagnosticInventoryToken{0};
    std::atomic_bool diagnosticRetargeted{false},diagnosticPitchDurationOnly{false};
    std::atomic<int> diagnosticListingHashes{0},diagnosticListingCacheLookups{0},diagnosticListingClockApprovals{0},diagnosticListingQualityWork{0};
    juce::String diagnosticFinishReason; // message-thread only
    std::vector<MaterialPronunciationCatalog::Entry> entries,chosenEntries;
    std::vector<MaterialPronunciationCatalog::Sequence> sequences;
    std::vector<juce::String> noteIds;
    juce::StringArray lyrics;
    std::map<juce::String,juce::String> bindingKeys;
    std::size_t nextNote=0;
    std::uint64_t expectedRevision=0,openedDocument=0;
    juce::String openedTrack,openedClip,openedNote;
    std::vector<juce::String> openedSelection;
    std::atomic<std::uint64_t> previewSerial{0};
    juce::String contextState,contextError,contextCandidate;
    juce::File contextWave;
    bool scoreSequence=false,wheelMode=false;
    bool liveQuery=false;
    int wheelSteps=0;
    juce::String cycleContextKey;
    std::vector<MaterialPronunciationCandidate> recommendations;
    // Worker-built immutable canonical index; never cloned into the widget.
    std::shared_ptr<const NativeAutoMaterialIndex::Prepared> recommendationIndex;
    std::shared_ptr<RegisteredAnalysisBatch> registeredBatch; // same window/query chain: one model signature
    // Accessed only on the existing serial owned annotation worker. Visible
    // preview rows share one cache-envelope index per immutable manifest.
    std::map<juce::String,std::unique_ptr<MaterialSourceAnalysisCache::LookupSession>> previewPitchLookups;
    native_auto_material::Options recommendationPolicy;
    struct QueryView
    {
        NativeAutoMaterialIndex::QueryDiagnostics counts;
        juce::String mode="exact",matched;
        std::size_t textMatches=0,incidentFiltered=0;
    };
    QueryView queryView;
    juce::String lookupError,rendererName,pendingQuery;
    bool browseAll=false,timedOut=false,hasPendingQuery=false,automaticRetryUsed=false;
    double busyStartedMs=juce::Time::getMillisecondCounterHiRes(),lookupCompletedMs=0;
    // The commit has its own clock. Reusing the lookup start time made the stall
    // watchdog fire the instant a click set `resolving`, because the listing had
    // been open far longer than the watchdog window.
    double commitStartedMs=0;
    std::atomic<int> diagnosticRootCount{0};
    std::vector<bool> bodyTargets;
    struct IncidentPhones
    {
        bool incoming=false,outgoing=false,blocked=false;
        juce::String incomingC,incomingV,outgoingV;
    };
    std::vector<IncidentPhones> incidentPhones;
    std::map<juce::String,juce::String> observedManifestSHAs;
    bool entryFitsIncident(std::size_t position,std::size_t ei) const
    {
        if(position>=incidentPhones.size())return true;
        const auto& required=incidentPhones[position];if(required.blocked)return false;
        if(!required.incoming&&!required.outgoing)return true;
        if(!recommendationIndex||ei>=recommendationIndex->facts.size())return false;
        const auto& f=recommendationIndex->facts[ei];
        if(!f.sourceTruthKnown)return false; // raw signed phones, never alias parsing
        return (!required.incoming||(f.kind=="vowelBody"&&f.consonant==required.incomingC&&f.vowel==required.incomingV))
            &&(!required.outgoing||f.vowel==required.outgoingV);
    }
    void choicesForPosition(std::size_t position,
        std::vector<MaterialPronunciationCatalog::Entry>& singles,
        std::vector<MaterialPronunciationCatalog::Sequence>& chains,
        std::vector<MaterialPronunciationCandidate>& ranked,QueryView* view=nullptr) const
    {
        singles.clear();chains.clear();ranked.clear();if(!recommendationIndex||position>=bodyTargets.size())return;
        const auto& prepared=*recommendationIndex;
        for(const auto& rank:NativeAutoMaterialIndex::rankedSingleEntries(prepared,position,prepared.pitchDurationOnly?std::optional<bool>{}:std::optional<bool>{bodyTargets[position]},recommendationPolicy))
        {
            if(!prepared.pitchDurationOnly&&!entryFitsIncident(position,rank.entryIndex))continue;
            const auto& e=prepared.catalogue.entries[rank.entryIndex];singles.push_back(e);
            MaterialPronunciationCandidate c{e.audio,e.manifest,e.audioId,e.regionId,e.alias,e.row.regionStartSeconds,e.row.regionEndSeconds,e.row.pronunciationKind};
            // Annotated tone only: the oto/OTTO row's own pitch fact, so the
            // picker can show it without measuring anything.
            c.alignmentSeconds=e.row.alignmentSeconds;
            c.recommendationOrder=int(ranked.size());c.sourceElasticSeconds=rank.sourceElasticSeconds;c.targetElasticSeconds=rank.targetElasticSeconds;ranked.push_back(std::move(c));
        }
        if(!prepared.pitchDurationOnly)for(const auto& c:prepared.candidates)
        {
            if(c.firstNote!=position||c.noteCount<2||!c.chainVerified||!c.geometryVerified||c.entryIndices.size()!=c.noteCount||c.perNote.size()!=c.noteCount)continue;
            bool valid=position+c.noteCount<=bodyTargets.size()&&position+c.noteCount<=prepared.notes.size();
            for(std::size_t j=0;valid&&j<c.noteCount;++j)
            {
                const auto ei=c.entryIndices[j];valid=ei<prepared.facts.size()&&ei<prepared.catalogue.entries.size()
                    &&!c.perNote[j].unsafe&&native_auto_material::musicalSourceEligible(prepared.notes[position+j].musicalIntent,c.perNote[j].musicalCapability)
                    &&(prepared.facts[ei].kind=="vowelBody")==bodyTargets[position+j]&&entryFitsIncident(position+j,ei);
            }
            if(valid){MaterialPronunciationCatalog::Sequence chain;for(const auto ei:c.entryIndices)chain.members.push_back(prepared.catalogue.entries[ei]);chains.push_back(std::move(chain));}
        }
        QueryView result;result.counts=position<prepared.noteQueries.size()?prepared.noteQueries[position]:prepared.query;
        const auto text=position<std::size_t(lyrics.size())?lyrics[int(position)].trim():juce::String{};
        result.matched=text;
        if(!wheelMode&&(browseAll||(ranked.empty()&&chains.empty()&&result.counts.exactPronunciationMatches==0)))
        {
            std::vector<std::size_t> entries;juce::String why;bool searched=true;
            if(browseAll){result.mode="browse";searched=NativeAutoMaterialIndex::browseAliases(prepared,200,entries,why);}
            else
            {
                result.mode="substring";searched=NativeAutoMaterialIndex::searchAliases(prepared,text,200,entries,why);
                for(int length=text.length()-1;searched&&entries.empty()&&length>0;--length)
                {result.mode="prefix";result.matched=text.substring(0,length);searched=NativeAutoMaterialIndex::searchAliases(prepared,result.matched,200,entries,why);}
            }
            singles.clear();chains.clear();ranked.clear();result.textMatches=entries.size();
            if(!searched){result.mode="error";result.matched=why;}
            else for(const auto ei:entries)
            {
                if(ei>=prepared.catalogue.entries.size()||ei>=prepared.facts.size())continue;
                if(!prepared.pitchDurationOnly&&(!entryFitsIncident(position,ei)||(prepared.facts[ei].kind=="vowelBody")!=bodyTargets[position])){++result.incidentFiltered;continue;}
                const auto& e=prepared.catalogue.entries[ei];singles.push_back(e);
                MaterialPronunciationCandidate c{e.audio,e.manifest,e.audioId,e.regionId,e.alias,e.row.regionStartSeconds,e.row.regionEndSeconds,e.row.pronunciationKind};
                c.alignmentSeconds=e.row.alignmentSeconds;
                c.recommendationOrder=int(ranked.size());ranked.push_back(std::move(c));
            }
        }
        if(view)*view=std::move(result);
    }
    std::map<std::tuple<juce::String,juce::String,juce::String>,NativeSustainEvidence> sustainEvidence;
    std::map<juce::String,std::pair<juce::int64,juce::int64>> rootStamps;
    juce::Component::SafePointer<PronunciationCandidateBox> picker;
    std::vector<MaterialPronunciationCatalog::Entry> candidateEntries(const MaterialPronunciationCandidate& candidate,juce::String& error) const
    {
        std::vector<MaterialPronunciationCatalog::Entry> result;error.clear();
        if(candidate.regionIds.size()>1)
        {
            if(candidate.aliases.size()!=candidate.regionIds.size()){error="Incomplete source-chain identity";return {};}
            for(const auto& chain:sequences)
            {
                if(chain.members.size()!=std::size_t(candidate.regionIds.size()))continue;bool same=true;
                for(std::size_t i=0;i<chain.members.size();++i)
                {const auto& e=chain.members[i];same&=e.audio==candidate.audio&&e.manifest==candidate.manifest&&e.audioId==candidate.audioId&&e.regionId==candidate.regionIds[int(i)]&&e.alias==candidate.aliases[int(i)];}
                if(same){if(!result.empty()){error="The candidate source chain is ambiguous";return {};}result=chain.members;}
            }
        }
        else for(const auto& e:entries)
            if(e.audio==candidate.audio&&e.manifest==candidate.manifest&&e.audioId==candidate.audioId&&e.regionId==candidate.regionId&&e.alias==candidate.alias)
            {if(!result.empty()){error="The candidate source identity is ambiguous";return {};}result={e};}
        // The visible row's alias is a LABEL, not the audio identity. A note inside
        // continuous material is listed with its bound alias, while the session's
        // resolved entries carry the alias of the same physical row; requiring the
        // two spellings to be equal made a perfectly valid row unclickable
        // ("row no longer in the library"), which reads as a dead click.
        //
        // This fallback must never change WHICH PHONEME is selected: it is allowed
        // only when the physical tuple resolves to exactly one entry AND either the
        // shown alias is that entry's alias, or the shown alias does not name any
        // row of this physical region in the catalogue (a stale display label).
        // Anything else stays ambiguous and is refused.
        if(result.empty()&&candidate.regionIds.size()<=1)
        {
            std::vector<MaterialPronunciationCatalog::Entry> physical;
            for(const auto& e:entries)
                if(e.audio==candidate.audio&&e.manifest==candidate.manifest&&e.audioId==candidate.audioId&&e.regionId==candidate.regionId)
                    physical.push_back(e);
            if(physical.size()==1)
            {
                const auto& only=physical.front();
                const auto shownNamesAnotherRow=std::any_of(entries.begin(),entries.end(),[&](const auto& e)
                {return e.audio==candidate.audio&&e.audioId==candidate.audioId&&e.regionId==candidate.regionId&&e.alias==candidate.alias;});
                if(only.alias==candidate.alias){result=std::move(physical);error.clear();}
                else if(!shownNamesAnotherRow){result=std::move(physical);error.clear();}
                else error="The candidate alias names a different row of this physical source; reopen the picker";
            }
            else if(physical.size()>1)error="The candidate source identity is ambiguous";
        }
        if(result.empty())error="The requested source identity is no longer available";
        return result;
    }
};
struct MainComponent::RegisteredAnalysisBatch
{
    backend::AnalysisConfig config;
    std::once_flag signatureOnce;
    juce::String signature,signatureError;
    bool currentModelsAvailable=false;
    struct Lookup{std::shared_ptr<const OttoMaterialIO::Document> document;std::unique_ptr<MaterialSourceAnalysisCache::LookupSession> session;};
    juce::CriticalSection lookupLock;
    std::map<juce::String,Lookup> lookups; // immutable manifest snapshot once per action, never per note/file
};
struct MainComponent::MaterialPickerInventoryCache
{
    // One owned executor serializes these inventory/config fields. Only the
    // stop/build counters are observed outside that worker.
    std::atomic_bool stopping{false};std::atomic<int> builds{0},reuses{0},selectedHydrations{0},registeredHits{0},cacheMisses{0},selectedAnalysisRequests{0};
    juce::String inventoryKey,modelConfigKey;
    std::map<juce::String,std::pair<juce::int64,juce::int64>> modelStamps,signatureRootStamps;
    std::shared_ptr<RegisteredAnalysisBatch> signatureBatch;
    std::shared_ptr<const NativeAutoMaterialIndex::Prepared> inventory;
    std::map<juce::String,juce::String> observedManifestSHAs;
    std::uint64_t token=0,manifestToken=0;
};
std::shared_ptr<MainComponent::RegisteredAnalysisBatch> MainComponent::makeRegisteredAnalysisBatch() const
{
    auto batch=std::make_shared<RegisteredAnalysisBatch>();
    batch->config=backend::AnalysisService::configFromProperties(preferences.get());batch->config.preserveFullSourcePitch=true;
    return batch;
}
struct MainComponent::NativeAnalysisTask
{
    struct Recipient{juce::String clipId;ClipData importedClip;std::optional<ProjectModel::MaterialSourceBindingTicket> ticket;};
    juce::File file;juce::String key,fingerprint,failureKey;std::vector<Recipient> recipients;
    juce::CriticalSection recipientLock;bool accepting=true;
    std::atomic<bool> cancelled{false};std::uint64_t document=0;
};
namespace
{
// Coalescing/retry episode only, NEVER proof of source bytes. Every worker still
// computes full SHA before cache/NN and Model independently verifies adoption.
juce::String nativeAnalysisEpisodeKey(const juce::File& file,std::uint64_t document,const juce::String& fingerprint={})
{
    return file.getFullPathName()+":"+juce::String(static_cast<juce::int64>(document))+":"
        +(fingerprint.isNotEmpty()?fingerprint:juce::String(file.getSize())+":"+juce::String(file.getLastModificationTime().toMilliseconds()));
}
juce::String materialBindingKey(const ProjectData& data,const juce::String& id)
{
    juce::String result;int count=0;
    for(const auto& t:data.tracks)for(const auto& parent:t.clips)for(const auto& n:parent.notes)if(n.id==id)
    {
        const auto* owner=exactMaterialOwner(parent,&n);
        if(!owner)return {};
        result=t.id+"|"+parent.id+"|"+owner->id+"|"+owner->sourceFile.getFullPathName()+"|"+owner->materialSourceFingerprint+"|"+n.materialAudioId+"|"+n.materialRegionId;
        if(n.materialAudioId.isNotEmpty())result+="|"+(n.materialBoundAlias.isEmpty()?n.label:n.materialBoundAlias);
        ++count;
    }
    return count==1?result:juce::String{};
}
juce::String materialCycleContextKey(const ProjectData& data,const juce::String& id)
{
    juce::MemoryOutputStream bytes;juce::File ownFile;
    for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
    {const ClipData* owner=&c;for(const auto& p:c.parts)if(p.id==n.clipPartId)owner=&p;ownFile=owner->sourceFile;}
    for(const auto& t:data.tracks)
    {
        bytes.writeString(t.id);bytes.writeInt(int(t.pitchAlgorithm));bytes.writeString(t.voicebankDirectory.getFullPathName());
        for(const auto& c:t.clips)
        {
            for(const auto& n:c.notes)
            {
                bytes.writeString(n.id);bytes.writeString(n.label);bytes.writeDouble(c.startSeconds+n.startSeconds);bytes.writeDouble(n.durationSeconds);bytes.writeFloat(n.midiNote);
                for(const auto& p:n.pitchControlPoints){bytes.writeDouble(p.timeSeconds);bytes.writeFloat(p.targetMidi);bytes.writeInt(int(p.shape));bytes.writeFloat(p.bezierX1);bytes.writeFloat(p.bezierY1);bytes.writeFloat(p.bezierX2);bytes.writeFloat(p.bezierY2);}
                for(const auto& p:n.contour)if(p.hasManualTarget){bytes.writeDouble(p.timeSeconds);bytes.writeFloat(p.manualTargetCents);}
                if(n.id!=id){bytes.writeString(n.materialAudioId);bytes.writeString(n.materialRegionId);}
            }
            const auto evidence=[&](const ClipData& source)
            {
                // A guarded analysis completion for OUR selected source does not
                // destroy the recommendation snapshot on every wheel notch.
                if(source.sourceFile==ownFile)return;
                bytes.writeString(source.sourceFile.getFullPathName());bytes.writeString(source.materialSourceFingerprint);
                bytes.writeBool(source.nativeSourcePitchComplete);bytes.writeBool(source.materialSourceAnalysisPending);
                bytes.writeInt64(juce::int64(reinterpret_cast<std::uintptr_t>(source.nativeSourcePitch.get())));
            };
            if(c.parts.empty())evidence(c);else for(const auto& p:c.parts)evidence(p);
        }
    }
    return juce::SHA256(bytes.getMemoryBlock()).toHexString();
}
}

MainComponent::MainComponent()
    : tooltipWindow(this, 450), menuBar(nullptr), progressBar(progress),
      trackList(project, strings), timeline(project), pianoRoll(project, strings)
{
    startupLog("MainComponent: members constructed");
    juce::PropertiesFile::Options options;
    options.applicationName = "HachiShifterNext";
    options.filenameSuffix = "settings";
    options.folderName = juce::SystemStats::getEnvironmentVariable(
        "HACHI_TEST_SETTINGS_DIR", "HachiShifterNext");
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    preferences = std::make_unique<juce::PropertiesFile>(options);
    startupLog("MainComponent: preferences opened");
    restoreRecentProjects();
    markCurrentSaved();
    audio.restoreDeviceState(*preferences);
    applyPreferences();
    startupLog("MainComponent: preferences applied");
    setLookAndFeel(&lookAndFeel);
    // Give application dialogs and import forms the same palette as the main UI.
    juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);
    setOpaque(true);
    setWantsKeyboardFocus(true);

    for (auto* button : std::initializer_list<juce::TextButton*>{
                          &playButton, &stopButton, &noteEditButton, &wrenchButton, &drawNoteButton,
                          &lineButton, &pointButton, &trimButton, &connectButton,&timeHandleButton,
                          &separationButton, &separationTypeButton, &pitchParamButton,
                          &driftParamButton, &attackParamButton,
                          &breathParamButton, &tensionParamButton, &formantParamButton,
                          &volumeParamButton,
                          &spliceButton, &utauVoicebankHeading, &utauVoicebankButton, &flagCurveButton, &flagEnvelopeButton })
        addAndMakeVisible(*button);
    addAndMakeVisible(phonemizerButton);
    addAndMakeVisible(pianoPreviewButton);
    pianoPreviewButton.onClick=[this]{
        if(pianoPreviewButton.isEnabled()&&pianoPreviewButton.isVisible())
            project.setTrackPianoPreview(selectedTrackId,pianoPreviewButton.getToggleState());
    };
    phonemizerButton.onClick = [this] { showPhonemizerMenu(); };
    addAndMakeVisible(nativeAudioOverlapButton);
    addAndMakeVisible(nsfPitchTransitionsButton);
    addAndMakeVisible(nsfNoiseProtectionButton);
    addAndMakeVisible(nsfHnsepButton);
    addAndMakeVisible(nativeVibratoButton);
    addAndMakeVisible(wcsToneButton);
    wcsToneButton.setComponentID("wcs-tone");
    wcsToneButton.onClick=[this]{
        if(spliceView||sourceEditActive||!wcsToneButton.isVisible())return;
        const auto ids=pianoRoll.selectedNoteIds();const auto revision=project.revisionNumber();
        auto facts=project.selectedNoteFacts(ids,selectedNoteId);std::vector<NoteData> notes;std::vector<double> starts;
        for(size_t i=0;i<facts.notes.size();++i)if(!facts.notes[i].nativeUnpitched){notes.push_back(std::move(facts.notes[i]));starts.push_back(facts.absoluteStarts[i]);}
        if(notes.empty())return;
        auto panel=std::make_unique<WcsTonePanel>(notes,starts,[this](auto key){return strings.text(key);},
            [safe=juce::Component::SafePointer<MainComponent>(this),ids,revision,track=selectedTrackId,doc=project.documentIdentity()](std::optional<backend::WcsLane> lane,bool span,int kernel){
                if(!safe)return false;
                if(safe->project.documentIdentity()!=doc||safe->project.revisionNumber()!=revision||safe->selectedTrackId!=track||safe->pianoRoll.selectedNoteIds()!=ids)
                {safe->showStatusText(safe->strings.text("wcs.stale"));return true;}
                if((kernel==19||kernel==20)&&!backend::wcs_neural::available(juce::File(safe->preferences->getValue("algorithm.hifiganPath")),kernel==20))
                {safe->showStatusText(safe->strings.text("wcs.missing"));return false;}
                safe->project.editWcsSelection(track,ids,lane,span,kernel,revision);return true;});
        juce::CallOutBox::launchAsynchronously(std::move(panel),wcsToneButton.getBounds().isEmpty()?moreActionsButton.getScreenBounds():wcsToneButton.getScreenBounds(),nullptr);
    };
    addAndMakeVisible(advancedEnvelopeButton);
    addAndMakeVisible(drawButton);
    for (auto* component : { static_cast<juce::Component*>(&menuBar),
                             static_cast<juce::Component*>(&bpmCaption),
                             static_cast<juce::Component*>(&bpmEditor),
                             static_cast<juce::Component*>(&beatsCaption),
                             static_cast<juce::Component*>(&beatsEditor),
                             static_cast<juce::Component*>(&denominatorLabel),
                             static_cast<juce::Component*>(&gridCaption),
                             static_cast<juce::Component*>(&gridSelector),
                             static_cast<juce::Component*>(&stretchCaption),
                             static_cast<juce::Component*>(&stretchSelector),
                             static_cast<juce::Component*>(&scaleCaption),
                             static_cast<juce::Component*>(&scaleSelector),
                             static_cast<juce::Component*>(&pitchAlgorithm),
                             static_cast<juce::Component*>(&stretchAlgorithm),
                             static_cast<juce::Component*>(&renderOrder),
                             static_cast<juce::Component*>(&pitchLabel),
                             static_cast<juce::Component*>(&stretchLabel),
                             static_cast<juce::Component*>(&renderOrderLabel),
                             static_cast<juce::Component*>(&statusLabel),
                             static_cast<juce::Component*>(&cancelExportButton),
                             static_cast<juce::Component*>(&cancelRenderButton),
                             static_cast<juce::Component*>(&sourceEditHint),
                             static_cast<juce::Component*>(&sampleRegionSelector),
                             static_cast<juce::Component*>(&sampleAliasEditor),
                             static_cast<juce::Component*>(&sampleStartEditor),
                             static_cast<juce::Component*>(&sampleEndEditor),
                             static_cast<juce::Component*>(&sampleAlignmentEditor),
                             static_cast<juce::Component*>(&sampleFixedEditor),
                             static_cast<juce::Component*>(&sampleAliasLabel),
                             static_cast<juce::Component*>(&sampleStartLabel),
                             static_cast<juce::Component*>(&sampleEndLabel),
                             static_cast<juce::Component*>(&sampleAlignmentLabel),
                             static_cast<juce::Component*>(&sampleFixedLabel),
                             static_cast<juce::Component*>(&sampleSaveButton),
                             static_cast<juce::Component*>(&otoImportButton),
                             static_cast<juce::Component*>(&otoExportButton),
                             static_cast<juce::Component*>(&noteAliasLabel),
                             static_cast<juce::Component*>(&noteAliasEditor),
                             static_cast<juce::Component*>(&noteConsonantVelocityLabel),
                             static_cast<juce::Component*>(&noteConsonantVelocityEditor),
                             static_cast<juce::Component*>(&noteFlagsLabel),
                             static_cast<juce::Component*>(&noteFlagsEditor),
                             static_cast<juce::Component*>(&parameterTitle),
                             static_cast<juce::Component*>(&smoothCaption),
                             static_cast<juce::Component*>(&smoothSlider),
                             static_cast<juce::Component*>(&driftCaption),
                             static_cast<juce::Component*>(&driftSlider),
                             static_cast<juce::Component*>(&robustPitchCurveButton),
                             static_cast<juce::Component*>(&progressBar),
                             static_cast<juce::Component*>(&collapseTracksButton),
                             static_cast<juce::Component*>(&trackViewport),
                             static_cast<juce::Component*>(&timelineViewport),
                             static_cast<juce::Component*>(&pianoViewport),
                             static_cast<juce::Component*>(&panelSplitter) })
        addAndMakeVisible(*component);

    panelSplitter.setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    panelSplitter.addMouseListener(this, false);

    for (auto* editor : { &sampleAliasEditor, &sampleStartEditor, &sampleEndEditor,
                          &sampleAlignmentEditor, &sampleFixedEditor })
        editor->setSelectAllWhenFocused(true);
    for (auto* editor : { &sampleStartEditor, &sampleEndEditor,
                          &sampleAlignmentEditor, &sampleFixedEditor })
        editor->setInputRestrictions(14, "0123456789.-");
    sampleRegionSelector.onChange = [this]
    {
        commitSampleEditors();
        activeSampleSetting = std::max(0, sampleRegionSelector.getSelectedItemIndex());
        refreshSampleEditors();
    };
    const auto commit = [this] { commitSampleEditors(); };
    sampleAliasEditor.onFocusLost = commit;
    sampleStartEditor.onFocusLost = commit;
    sampleEndEditor.onFocusLost = commit;
    sampleAlignmentEditor.onFocusLost = commit;
    sampleFixedEditor.onFocusLost = commit;
    sampleSaveButton.onClick = [this] { saveSampleSettings(); };
    otoImportButton.onClick = [this] { importOto(); };
    otoExportButton.onClick = [this] { exportOto(); };
    noteAliasEditor.setSelectAllWhenFocused(true);
    noteAliasEditor.onTextChange = [this]
    {
        // Typing saves, like the Flags and consonant-velocity fields beside it.
        // Only the value is written here; switching the track to UTAU, binding a
        // default voicebank and refreshing the layout stay on focus loss and
        // Return so they do not run once per keystroke.
        if (selectedNoteId.isEmpty() || !noteAliasEditor.isEnabled()) return;
        project.setNoteLabel(selectedNoteId, noteAliasEditor.getText());
        pianoRoll.ensureDefaultEnvelope(selectedNoteId);
    };
    noteAliasEditor.onFocusLost = [this] { commitNoteAlias(); };
    noteAliasEditor.onReturnKey = [this] { commitNoteAlias(); };
    noteFlagsEditor.setSelectAllWhenFocused(true);
    noteFlagsEditor.onTextChange = [this]
    {
        noteFlagsDirty = true;
        commitNoteFlags();
    };
    noteFlagsEditor.onFocusLost = [this] { commitNoteFlags(); };
    noteFlagsEditor.onReturnKey = [this] { commitNoteFlags(); };
    noteConsonantVelocityEditor.setSelectAllWhenFocused(true);
    noteConsonantVelocityEditor.setComponentID("note.attackValue");noteConsonantVelocitySlider.setComponentID("note.attackSlider");
    noteConsonantVelocityEditor.setInputRestrictions(0, "-0123456789");
    noteConsonantVelocityEditor.setJustification(juce::Justification::centred);
    noteConsonantVelocityEditor.onTextChange = [this]
    {
        noteConsonantVelocityDirty = true;
        if(!timeHandleButton.isEnabled())commitNoteConsonantVelocity();
    };
    noteConsonantVelocityEditor.onFocusLost = [this]
    {
        commitNoteConsonantVelocity();
        refreshSelectedNoteParameter();
    };
    noteConsonantVelocityEditor.onReturnKey = [this] { commitNoteConsonantVelocity(); };
    // The numeric editor is the exact entry; a slider is the same value with a
    // continuous handle, so the user can drag it instead of typing digits.
    noteConsonantVelocitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    // No text box: the numeric editor beside it already shows the exact value, and
    // a box inside an 84 px group left only a few pixels of track (it rendered as
    // a lone dot). The whole width is the draggable track.
    noteConsonantVelocitySlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    noteConsonantVelocitySlider.setRange(0, 200, 1);
    noteConsonantVelocitySlider.setTextValueSuffix("");
    noteConsonantVelocitySlider.onValueChange = [this]
    {
        if (updatingVelocitySlider) return;
        // Live feedback only. Committing on every drag tick rebuilt the track's
        // shared pitch line and natural warp per pixel, which stalled large
        // projects; the value is committed once when the drag ends.
        noteConsonantVelocityDirty = true;
        noteConsonantVelocityEditor.setText(juce::String(juce::roundToInt(noteConsonantVelocitySlider.getValue())), false);
    };
    noteConsonantVelocitySlider.onDragStart = [this] { velocitySliderDragging = true; };
    noteConsonantVelocitySlider.onDragEnd = [this]
    {
        velocitySliderDragging = false;
        commitNoteConsonantVelocity();
        refreshSelectedNoteParameter();
    };
    addAndMakeVisible(noteConsonantVelocitySlider);
    pianoRoll.onSampleRegionEdited = [this](int index, const SampleRegionSetting& row, bool)
    {
        if (index < 0 || index >= static_cast<int>(sampleSettingsRows.size())) return;
        activeSampleSetting = index;
        sampleSettingsRows[static_cast<std::size_t>(index)] = row;
        sampleRegionSelector.setSelectedItemIndex(index, juce::dontSendNotification);
        refreshSampleEditors();
    };

    refreshCollapseIcon();
    playButton.setComponentID("icon.play");
    addAndMakeVisible(followButton);followButton.setComponentID("transport.follow");
    followButton.setWantsKeyboardFocus(false);
    followButton.onClick=[this]{applyEditorViewChoice(17);};
    stopButton.setComponentID("icon.stop");
    drawNoteButton.setComponentID("icon.drawNote");
    noteEditButton.setComponentID("icon.pointer");
    drawButton.setComponentID("icon.draw");
    lineButton.setComponentID("icon.line");
    pointButton.setComponentID("icon.points");
    wrenchButton.setComponentID("icon.wrench");
    trimButton.setComponentID("icon.trim");
    timeHandleButton.setComponentID("tool.timeHandle");
    attackParamButton.setComponentID("tool.attackSpeed");
    connectButton.setComponentID("icon.connect");

    bpmEditor.setEditable(true, false, false);
    beatsEditor.setEditable(true, false, false);
    for (auto* editor : { &bpmEditor, &beatsEditor })
    {
        editor->setJustificationType(juce::Justification::centred);
        editor->setColour(juce::Label::backgroundColourId, Palette::background);
        editor->setColour(juce::Label::outlineColourId, Palette::grid);
    }
    bpmEditor.onTextChange = [this]
    {
        const auto value = bpmEditor.getText().getDoubleValue();
        if (value >= 20.0 && value <= 400.0)
        {
            const auto data = project.snapshot();
            project.setTempo(value, data.numerator, data.denominator);
        }
    };
    beatsEditor.onTextChange = [this]
    {
        const auto value = beatsEditor.getText().getIntValue();
        if (value >= 1 && value <= 32)
        {
            const auto data = project.snapshot();
            project.setTempo(data.bpm, value, data.denominator);
        }
    };

    for (const auto& value : { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64",
                               "1/4.", "1/8.", "1/16.", "1/4t", "1/8t", "1/16t" })
        gridSelector.addItem(value, gridSelector.getNumItems() + 1);
    for (const auto& value : { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" })
        scaleSelector.addItem(value, scaleSelector.getNumItems() + 1);
    // Item ids are the denominators themselves, so the id is the setting.
    for (const auto value : { 2, 4, 8, 16, 32, 64, 128 })
        stretchSelector.addItem("1/" + juce::String(value), value);
    gridSelector.onChange = [this] {
        project.setGridDivision(gridSelector.getText());
        if(spliceView)spliceEditor->followGrid(true);
    };
    stretchSelector.onChange = [this]
    {
        project.setNoteEditDivision(stretchSelector.getSelectedId());
        if(spliceView)spliceEditor->followGrid(false);
    };
    scaleSelector.onChange = [this] { project.setBaseScale(scaleSelector.getText()); };

    trackViewport.setViewedComponent(&trackList, false);
    trackViewport.setScrollBarsShown(true, false);
    trackViewport.setScrollBarThickness(10);
    timelineViewport.setViewedComponent(&timeline, false);
    timelineViewport.enableZoomHandles();
    timelineViewport.setScrollBarsShown(true, true);
    timelineViewport.setScrollBarThickness(16);
    pianoViewport.setViewedComponent(&pianoRoll, false);
    pianoViewport.enableZoomHandles();
    pianoViewport.setScrollBarsShown(true, true);
    pianoViewport.setScrollBarThickness(16);
    laneTabs.attach(pianoViewport,*preferences);
    pianoRoll.setBottomControlHeight(ParameterLaneTabs::stripHeight);
    laneTabs.onSelect=[this](EnvelopeLane lane){
        if(sourceEditActive||spliceView||pianoRoll.registrationViewActive()||!projectedTrackEditable||trackInterfaceOwner!=selectedTrackId)return;
        if(lane==EnvelopeLane::flagCurve&&pianoRoll.diffSingerFlagContext)pianoRoll.setDiffSingerParameterLayer(false);
        setEnvelopeLane(lane);
    };
    // The wheel scrolls and the modifiers zoom, which is the way round every
    // other editor of this kind works:
    //
    //     wheel              scroll up and down
    //     shift + wheel      scroll back and forth
    //     ctrl + wheel       zoom vertically
    //     ctrl + shift       zoom horizontally
    //
    // Plain scrolling is left to the Viewport itself rather than reimplemented,
    // and the sideways one is handed to the horizontal scrollbar with the
    // wheel's delta moved onto the axis that bar reads -- so both directions
    // move by the same amount per notch instead of by two hand-picked ones.
    const auto wheelFor = [this](EditorViewport& viewport)
    {
        return [this, &viewport](const juce::MouseEvent& event,
                                 const juce::MouseWheelDetails& wheel) -> bool
        {
            if(&viewport==&pianoViewport&&pianoRoll.handleMaterialSampleWheel(event.getEventRelativeTo(&pianoRoll),wheel))return true;
            auto delta = wheel.deltaY;
            if (wheel.isReversed) delta = -delta;
            const auto factor = std::exp(static_cast<double>(delta) * 1.35);
            switch (wheelActionFor(event.mods))
            {
                case WheelAction::zoomHorizontally:
                    adjustHorizontalZoom(factor, &viewport != &pianoViewport);
                    return true;
                case WheelAction::zoomVertically:
                    adjustVerticalZoom(factor, &viewport != &pianoViewport);
                    return true;
                case WheelAction::scrollHorizontally:
                {
                    if (&viewport == &trackViewport) return false;
                    auto sideways = wheel;
                    sideways.deltaX = wheel.deltaY;
                    sideways.deltaY = 0.0f;
                    viewport.getHorizontalScrollBar().mouseWheelMove(event, sideways);
                    return true;
                }
                case WheelAction::scrollVertically:
                    break;
            }
            // Unhandled, so the Viewport scrolls the way it always has.
            return false;
        };
    };
    timelineViewport.onWheel = wheelFor(timelineViewport);
    trackViewport.onWheel = wheelFor(trackViewport);
    pianoViewport.onWheel = wheelFor(pianoViewport);
    // Move both viewports before the next paint instead of posting a second
    // full-window invalidation up to one timer tick later. The timer remains
    // the fallback for layout changes, and playback owns both views itself.
    pianoViewport.onHorizontalPan=[this](int x){
        if(syncingScroll||closingUI||sourceEditActive||spliceView||(audio.isPlaying()&&viewOptions.followPlayback)||!isShowing()||!timelineViewport.isVisible())return;
        const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
        timelineViewport.setViewPosition(std::max(0,timeline.pixelForSeconds(pianoRoll.secondsForPixel(x))),timelineViewport.getViewPositionY());
        lastPianoX=x;lastTimelineX=timelineViewport.getViewPositionX();
    };
    timelineViewport.onHorizontalPan=[this](int x){
        if(syncingScroll||closingUI||sourceEditActive||spliceView||(audio.isPlaying()&&viewOptions.followPlayback)||!isShowing()||!timelineViewport.isVisible())return;
        const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
        pianoViewport.setViewPosition(std::max(0,pianoRoll.pixelForSeconds(timeline.secondsForPixel(x))),pianoViewport.getViewPositionY());
        lastTimelineX=x;lastPianoX=pianoViewport.getViewPositionX();
    };

    fbfq::updateChoices(pitchAlgorithm, strings);
    pitchAlgorithm.addItem("nsf-hifigan", 2);
    pitchAlgorithm.addItem("WORLD", 3);
    pitchAlgorithm.addItem("PSOLA", psolaItem);
    pitchAlgorithm.addItem(strings.text("algo.pitch.speech"), speechItem);
    for(auto& c:nativeWcsChoices)if(visibleWcs(c.algorithm))pitchAlgorithm.addItem(c.label,c.id);
    pitchAlgorithm.addItem("UTAU", 7);
    // The other UTAU modes.  Same algorithm as item 7 plus TrackData::utauMode,
    // so every UTAU affordance is inherited rather than reimplemented.
    pitchAlgorithm.addItem(utf8("界•UTAU"), 8);
    pitchAlgorithm.addItem(utf8("谋•UTAU"), 9);
    const auto defaultPitchId = pitchAlgorithmPickerItem(defaultPitchAlgorithm());
    pitchAlgorithm.setSelectedId(defaultPitchId,juce::dontSendNotification);
    refreshStretchAlgorithmItems(defaultPitchId);
    pitchAlgorithm.onChange = [this]
    {
        auto id = pitchAlgorithm.getSelectedId();
        if(id==10||!projectedTrackEditable||trackInterfaceOwner!=selectedTrackId||diffSingerBusy||sourceEditActive
            ||communityDatasetImportBlocksProjectEdits()||exportBlocksProjectEdits()||pitchAlgorithm.indexOfItemId(id)<0)
        {refreshProjectControls();return;}
        if (nsfPickerItem(id))
        {
            const auto configured = preferences != nullptr
                ? juce::File(preferences->getValue("algorithm.hifiganPath"))
                : juce::File{};
            if (!backend::NsfHifiganRenderer::modelAvailable(configured))
            {
                showError(keyedText("error.nsfModelMissing",
                               "NSF-HiFiGAN 模型未找到，未更改当前算法。\n"
                               "请将 pc_nsf_hifigan.onnx 和 config.json 放入软件目录下的\n"
                               "models/nsf_hifigan 文件夹，或在算法设置中填写模型目录。"));
                refreshProjectControls();
                return;
            }
        }
        const auto chosenUtau = utauModeForPickerItem(id);
        const auto utauItem = chosenUtau.has_value();
        const auto* wcs=wcsPickerChoice(id);
        if(wcs&&!visibleWcs(wcs->algorithm)){refreshProjectControls();return;}
        if(wcs){
            if(!projectedTrackEditable||trackInterfaceOwner!=selectedTrackId||displayedTrackType!=TrackType::hachi)
            {refreshProjectControls();return;}
            if((id==19||id==20)&&!backend::wcs_neural::available(juce::File(preferences->getValue("algorithm.hifiganPath")),id==20))
            {refreshProjectControls();showStatusText(strings.text("wcs.missing"));return;}
        }
        if (pitchAlgorithm.getSelectedId() == 0 && utauAmplitudeEnvelopeActive)
        {
            closeEnvelopeLanes();
            pianoRoll.setTool(PianoRollComponent::Tool::note);
            setToolButton(noteEditButton);
        }
        else if (utauItem && volumeParamButton.getToggleState()
                 && !utauAmplitudeEnvelopeActive)
        {
            pianoRoll.setTool(PianoRollComponent::Tool::note);
            setToolButton(noteEditButton);
        }
        if(id==0)return;
        const auto previousStretch = stretchAlgorithm.getSelectedId();
        refreshStretchAlgorithmItems(previousStretch);
        const auto algorithm = id == 1 ? PitchAlgorithm::mld5
            : nsfPickerItem(id) ? PitchAlgorithm::nsfHifigan
            : id == 3 ? PitchAlgorithm::world
            : id == psolaItem ? PitchAlgorithm::psola
            : id == speechItem ? PitchAlgorithm::speech
            : id == 4 ? PitchAlgorithm::vocalShifter
            : id == pitchAlgorithmPickerItem(PitchAlgorithm::mld3) ? PitchAlgorithm::mld3
            : id == pitchAlgorithmPickerItem(PitchAlgorithm::mld3Smooth) ? PitchAlgorithm::mld3Smooth
            : wcs ? wcs->algorithm
            : utauItem ? PitchAlgorithm::utau : PitchAlgorithm::wcsK2;
        const auto utauMode = chosenUtau.value_or(UtauMode::classic);
        const auto data = project.snapshot();
        const auto selectedTrack = std::find_if(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track)
            {
                return track.id == selectedTrackId;
            });
        if (selectedTrack != data.tracks.end())
        {
            if(utauItem){selectTrackEditor(selectedTrack->id,editorTypeFirst+1+(id-7));return;}
            project.setTrackPitchAlgorithm(selectedTrack->id, algorithm);
        }
        else
        {
            if(isWcsPitch(algorithm)){refreshProjectControls();return;}
            project.setPitchAlgorithm(algorithm);
            project.setUtauMode(utauMode);
        }
        if (previousStretch != stretchAlgorithm.getSelectedId())
        {
            if (selectedTrack != data.tracks.end())
                project.setTrackStretchAlgorithm(selectedTrack->id,
                                                  StretchAlgorithm::melodyneHybrid);
            else
                project.setStretchAlgorithm(StretchAlgorithm::melodyneHybrid);
        }
        refreshProjectControls();
        refreshSelectedNoteParameter();
        resized();
    };
    renderOrder.onChange = [this]
    {
        const auto item = renderOrder.getSelectedId();
        if (item < 1 || item > 3) return;
        const auto data = project.snapshot();
        const auto selectedTrack = std::find_if(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track)
            {
                return track.id == selectedTrackId;
            });
        // A track-local picker must never fall back to editing every track, or
        // apply a stale/hidden native choice to UTAU or DiffSinger.
        if (selectedTrack == data.tracks.end()
            || effectiveTrackType(*selectedTrack) != TrackType::hachi
            || !trackShowsAllNativeRegions(*selectedTrack)
            || trackUsesVoicebankSynthesis(*selectedTrack)
             || (selectedTrack->pitchAlgorithm != PitchAlgorithm::mld5
                && selectedTrack->pitchAlgorithm != PitchAlgorithm::mld3
                && selectedTrack->pitchAlgorithm != PitchAlgorithm::mld3Smooth
                && selectedTrack->pitchAlgorithm != PitchAlgorithm::nsfHifigan && !isWcsPitch(selectedTrack->pitchAlgorithm))) return;
        const auto order = item == 2
            ? RenderOrder::stretchSpliceThenPitch : RenderOrder::processThenSplice;
        project.setTrackRenderOrder(selectedTrack->id, order, item == 3);
        refreshProjectControls();
    };
    stretchAlgorithm.onChange = [this]
    {
        const auto id = stretchAlgorithm.getSelectedId();
        const auto algorithm = id == 2 ? StretchAlgorithm::variableMelHop
            : id == 3 ? StretchAlgorithm::loop
            : id == 4 ? StretchAlgorithm::soundTouch
            : id == 7 ? StretchAlgorithm::wcsNonLoop
            : id == 6 ? StretchAlgorithm::hifiShifterMel
            : id == 5 ? StretchAlgorithm::nsfShiftThenSplice
            : StretchAlgorithm::melodyneHybrid;
        const auto data = project.snapshot();
        const auto selectedTrack = std::find_if(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track)
            {
                return track.id == selectedTrackId;
            });
        if (selectedTrack != data.tracks.end())
            project.setTrackStretchAlgorithm(selectedTrack->id, algorithm);
        else
            project.setStretchAlgorithm(algorithm);
    };

    smoothSlider.setRange(0.0, 200.0, 1.0);
    smoothSlider.setValue(0.0);
    smoothSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    smoothSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
    for (int i = 0; i < smoothSlider.getNumChildComponents(); ++i)
        if (auto* label = dynamic_cast<juce::Label*>(smoothSlider.getChildComponent(i))) label->addListener(this);
    smoothSlider.setComponentID("note.modulation-parameter");
    smoothSlider.textFromValueFunction = [this](double value)
    {
        if (parameterMode == ParameterMode::pitchSmooth && modulationSelectionMixed)
            return juce::String::fromUTF8("—");
        // JUCE appends getTextValueSuffix() after this callback.
        return juce::String(value, smoothSlider.getInterval() < 1.0 ? 1 : 0);
    };
    smoothSlider.valueFromTextFunction = [this](const juce::String& text)
    {
        // Focusing/leaving an honest mixed marker is not a request for zero.
        if (text.trim() == juce::String::fromUTF8("—")) return smoothSlider.getValue();
        return text.retainCharacters("0123456789.-").getDoubleValue();
    };
    smoothSlider.onValueChange = [this]
    {
        if (updatingSmoothSlider || selectedNoteId.isEmpty() || !smoothSlider.isEnabled()) return;
        modulationSelectionMixed = false;
        if (parameterMode == ParameterMode::pitchSmooth) smoothSlider.setTextValueSuffix("%");
        smoothSlider.updateText();
        if (smoothSliderDragging) { smoothGestureChanged = true; return; }
        applySelectedNoteParameter();
    };
    smoothSlider.onDragStart = [this]
    {
        smoothSliderDragging = true;
        smoothGestureChanged = false;
        smoothGestureNoteIds = pianoRoll.selectedNoteIds();
        smoothGestureRevision = project.revisionNumber();
        smoothGestureMode = parameterMode;
    };
    smoothSlider.onDragEnd = [this]
    {
        smoothSliderDragging = false;
        const auto unchangedSelection = smoothGestureNoteIds == pianoRoll.selectedNoteIds();
        if (smoothGestureChanged && unchangedSelection && smoothGestureMode == parameterMode
            && smoothGestureRevision == project.revisionNumber()
            && selectedNoteId.isNotEmpty() && smoothSlider.isEnabled())
            applySelectedNoteParameter();
        smoothGestureNoteIds.clear();
        smoothGestureChanged = false;
        refreshSelectedNoteParameter();
    };
    // Permanent drift control: 100% removes the source's slow trajectory, 0%
    // keeps it, negative values retain imported emphasis above 1.0. It edits the
    // same persisted factor as the drift mode, in one undo per gesture.
    driftSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    driftSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    driftSlider.setComponentID("note.drift-parameter");
    driftSlider.setRange(-100.0, 100.0, 1.0);
    driftSlider.textFromValueFunction = [this](double value)
    {
        if (driftSelectionMixed) return juce::String::fromUTF8("—");
        return juce::String(value, 0);
    };
    driftSlider.valueFromTextFunction = [this](const juce::String& text)
    {
        if (text.trim() == juce::String::fromUTF8("—")) return driftSlider.getValue();
        return text.retainCharacters("0123456789.-").getDoubleValue();
    };
    driftSlider.onValueChange = [this]
    {
        if (updatingDriftSlider || selectedNoteId.isEmpty() || !driftSlider.isEnabled()) return;
        driftSelectionMixed = false;
        driftSlider.updateText();
        commitDriftSlider(false);
    };
    driftSlider.onDragStart = [this]
    {
        driftSliderDragging = true;
        driftGestureChanged = false;
        driftGestureNoteIds = pianoRoll.selectedNoteIds();
        driftGestureRevision = project.revisionNumber();
    };
    driftSlider.onDragEnd = [this]
    {
        driftSliderDragging = false;
        commitDriftSlider(true);
        driftGestureNoteIds.clear();
        driftGestureChanged = false;
        refreshSelectedNoteParameter();
    };
    robustPitchCurveButton.onClick = [this]
    {
        if (updatingRobustPitchCurve || selectedNoteId.isEmpty()
            || !robustPitchCurveButton.isEnabled()) return;
        project.setNoteRobustPitchCurve(selectedNoteId,
            robustPitchCurveButton.getToggleState());
    };

    // Far enough in that a millisecond is eight pixels wide, which is the
    // smallest gap two pitch points are allowed to keep -- so the view can now
    // resolve the finest edit the model permits, rather than stopping at a
    // little over half a pixel per millisecond.
    zoomSlider.setRange(40.0, 8000.0, 1.0);
    // Without a skew the first tenth of the slider would hold everything from
    // reading a whole phrase to ordinary note editing.
    zoomSlider.setSkewFactorFromMidPoint(280.0);
    zoomSlider.setValue(140.0);
    zoomSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    zoomSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    zoomSlider.onValueChange = [this]
    {
        const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
        const auto zoom = static_cast<float>(zoomSlider.getValue());
        // What the zoom should hold still, decided before the scale changes.
        // The red playhead is the editing focus and stays centred whenever it
        // is actually in view; when it is not, centring on it threw the view
        // across the piece for no reason the user could see, so what is on
        // screen is held instead.  This callback also covers the toolbar
        // slider, mouse-wheel zoom, menu commands and the +/- buttons.
        const auto viewWidth = pianoViewport.getViewWidth();
        const auto viewLeft = pianoViewport.getViewPositionX();
        const auto playheadPixel = pianoRoll.pixelForSeconds(audio.position());
        const auto playheadInView = playheadPixel >= viewLeft
            && playheadPixel < viewLeft + viewWidth;
        const auto anchorSeconds = playheadInView
            ? audio.position()
            : pianoRoll.secondsForPixel(viewLeft + viewWidth / 2);
        pianoRoll.setPixelsPerSecond(zoom);
        if (viewWidth > 0)
        {
            const auto nextViewX = std::max(0,
                pianoRoll.pixelForSeconds(anchorSeconds) - viewWidth / 2);
            pianoViewport.setViewPosition(nextViewX, pianoViewport.getViewPositionY());
            // A zoom changes the viewport origin, but is not a request to scroll the other pane.
            lastPianoX = pianoViewport.getViewPositionX();
            lastTimelineX = timelineViewport.getViewPositionX();
        }
    };

    vZoomSlider.setRange(0.5, 2.0, 0.05);
    vZoomSlider.setValue(1.0);
    vZoomSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    vZoomSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    vZoomSlider.onValueChange = [this]
    {
        const auto factor = static_cast<float>(vZoomSlider.getValue());
        const auto pianoRow = 22.0f * factor;
        pianoRoll.setRowHeight(pianoRow);
        if (preferences != nullptr)
            preferences->setValue("ui.vZoom", vZoomSlider.getValue());
    };
    timelineViewport.onZoomBegin = [this](bool vertical, bool leading)
    {
        auto& anchor = timelineScrollZoomAnchor;
        anchor.leading = leading;
        anchor.zoom = vertical ? timelineVerticalZoom : timelineHorizontalZoom;
        if (vertical)
        {
            const auto y = timelineViewport.getViewPositionY()
                + (leading ? timelineViewport.getViewHeight() : 0);
            anchor.anchor = juce::jmax(0.0, (y - timeline.getRulerHeight())
                / static_cast<double>(timeline.getRowHeight()));
            // Keep the fixed-height ruler in place when resizing from the origin.
            anchor.pixelOffset = anchor.anchor * timeline.getRowHeight()
                + timeline.getRulerHeight() - timelineViewport.getViewPositionY();
        }
        else
        {
            const auto x = timelineViewport.getViewPositionX()
                + (leading ? timelineViewport.getViewWidth() : 0);
            anchor.anchor = timeline.secondsForPixel(x);
        }
    };
    timelineViewport.onZoomDrag = [this](bool vertical, double scale)
    {
        const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
        const auto& anchor = timelineScrollZoomAnchor;
        if (vertical)
        {
            timelineVerticalZoom = juce::jlimit(0.5, 2.0, std::round(anchor.zoom * scale * 20.0) / 20.0);
            timeline.setRowHeight(static_cast<float>(96.0 * timelineVerticalZoom));
            trackList.setRowHeight(static_cast<float>(96.0 * timelineVerticalZoom));
            const auto y = juce::roundToInt(anchor.anchor * timeline.getRowHeight()
                + timeline.getRulerHeight() - (anchor.leading ? timelineViewport.getViewHeight() : anchor.pixelOffset));
            timelineViewport.setViewPosition(timelineViewport.getViewPositionX(), juce::jmax(0, y));
            trackViewport.setViewPosition(0, timelineViewport.getViewPositionY());
            lastTimelineY = timelineViewport.getViewPositionY();
            lastTrackY = trackViewport.getViewPositionY();
            if (preferences != nullptr) preferences->setValue("ui.timelineVZoom", timelineVerticalZoom);
        }
        else
        {
            timelineHorizontalZoom = juce::jlimit(40.0, 8000.0, std::round(anchor.zoom * scale));
            timeline.setPixelsPerSecond(static_cast<float>(timelineHorizontalZoom));
            const auto x = timeline.pixelForSeconds(anchor.anchor)
                - (anchor.leading ? timelineViewport.getViewWidth() : 0);
            timelineViewport.setViewPosition(juce::jmax(0, x), timelineViewport.getViewPositionY());
        }
        // A zoom-induced position change must not be treated as a shared scroll.
        lastTimelineX = timelineViewport.getViewPositionX();
        lastPianoX = pianoViewport.getViewPositionX();
    };
    pianoViewport.onZoomBegin = [this](bool vertical, bool leading)
    {
        scrollZoomAnchor.leading = leading;
        scrollZoomAnchor.zoom = vertical ? vZoomSlider.getValue() : zoomSlider.getValue();
        if (vertical)
        {
            const auto y = pianoViewport.getViewPositionY() + (leading ? pianoViewport.getViewHeight() : 0);
            scrollZoomAnchor.anchor = y / juce::jlimit(12.0, 48.0, 22.0 * scrollZoomAnchor.zoom);
        }
        else
        {
            const auto x = pianoViewport.getViewPositionX() + (leading ? pianoViewport.getViewWidth() : 0);
            scrollZoomAnchor.anchor = pianoRoll.secondsForPixel(x);
            // At the origin, the fixed keyboard gutter precedes time zero.
            scrollZoomAnchor.pixelOffset = pianoRoll.pixelForSeconds(scrollZoomAnchor.anchor)
                - pianoViewport.getViewPositionX();
        }
    };
    pianoViewport.onZoomDrag = [this](bool vertical, double scale)
    {
        const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
        if (vertical)
        {
            vZoomSlider.setValue(scrollZoomAnchor.zoom * scale, juce::sendNotificationSync);
            const auto row = juce::jlimit(12.0, 48.0, 22.0 * vZoomSlider.getValue());
            const auto y = juce::roundToInt(scrollZoomAnchor.anchor * row)
                - (scrollZoomAnchor.leading ? pianoViewport.getViewHeight() : 0);
            pianoViewport.setViewPosition(pianoViewport.getViewPositionX(), juce::jmax(0, y));
        }
        else
        {
            zoomSlider.setValue(scrollZoomAnchor.zoom * scale, juce::sendNotificationSync);
            const auto x = pianoRoll.pixelForSeconds(scrollZoomAnchor.anchor)
                - (scrollZoomAnchor.leading ? pianoViewport.getViewWidth()
                    : juce::roundToInt(scrollZoomAnchor.pixelOffset));
            pianoViewport.setViewPosition(juce::jmax(0, x), pianoViewport.getViewPositionY());
            lastPianoX = pianoViewport.getViewPositionX();
            lastTimelineX = timelineViewport.getViewPositionX();
        }
    };
    timeline.onSeek = [this](double seconds) { audio.setPosition(seconds); };
    // The same menu from either half of the track area: the headers on the
    // left and the lanes on the right are one surface to the person using it.
    const auto trackAreaMenu = [this](juce::Point<int> at) { showTrackAreaMenu(at); };
    timeline.onEmptyAreaMenu = [this](juce::Point<int> at) { showTrackAreaMenu(at,timeline.pointerAnchor()); };
    trackList.onEmptyAreaMenu = trackAreaMenu;
    timeline.onClipSelected = [this](const juce::String& clipId)
    {
        if (selectedClipId != clipId) focusClip(clipId);
        // A region click takes display focus from the last edited note. Keep
        // other regions visible, but don't let an old note dim the clicked one.
        const auto data=project.snapshot();
        for(const auto& track:data.tracks)if(trackShowsAllNativeRegions(track))
            if(std::any_of(track.clips.begin(),track.clips.end(),[&](const auto& c){return c.id==clipId;}))
            {pianoRoll.setSelectedNoteIds({});break;}
    };
    timeline.onTracksSelected = [this](const auto& ids) { trackList.setHighlightedTracks(ids); };
    timeline.onDeleteSelected = [this] { deleteSelectedClip(); };
    timeline.onClipMenu = [this](const juce::String& clipId, double seconds, juce::Point<int> at)
    {
        juce::Component::SafePointer<MainComponent> safe(this);
        clipContextMenu(clipId, seconds).showMenuAsync(
            juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(at.x, at.y, 1, 1)),
            [safe, clipId, seconds,document=project.documentIdentity()](int result)
            {
                if (safe && safe->project.documentIdentity()==document) safe->clipContextMenuItemChosen(result, clipId, seconds);
            });
    };
    trackList.onTrackGainRequested=[this](const auto& id){showTrackMixDialog(id,false);};
    trackList.onTrackPanRequested=[this](const auto& id){showTrackMixDialog(id,true);};
    timeline.onClipGainRequested = [this](const juce::String& clipId)
    {
        selectedClipId = clipId;
        showClipGainDialog();
    };
    pianoRoll.onSeek = [this](double seconds) { audio.setPosition(seconds); };
    pianoRoll.onEditingMixBackgroundDoubleClick = [this](double seconds)
    { requestEditingMixPlayback(editingMixPosition,seconds); };
    pianoRoll.onReferenceRoleSwap = [this](const juce::String& editId,const juce::String& refId)
    {
        juce::String error;if(!project.swapReferenceTrackRoles(editId,refId,error)){if(error.isNotEmpty())showError(error);return;}
        pendingEditingMixTrack.clear();if(trackList.onTrackSelected)trackList.onTrackSelected(refId);
    };
    pianoRoll.onLoadVibratoPresets = [this]
    {
        return preferences != nullptr
            ? preferences->getValue("ui.vibratoPresets") : juce::String();
    };
    pianoRoll.onSaveVibratoPresets = [this](const juce::String& text)
    {
        if (preferences != nullptr) preferences->setValue("ui.vibratoPresets", text);
    };
    pianoRoll.onEditPosition = [this](double seconds)
    {
        // Following the edit must never derail playback: while something is
        // playing the playhead belongs to the transport, not to the cursor.
        if (!audio.isPlaying()) audio.setPosition(seconds);
    };
    for(auto* c:{static_cast<juce::Component*>(&trackEditingHeading),static_cast<juce::Component*>(&diffSingerContextLabel),static_cast<juce::Component*>(&diffSingerModelButton),
        static_cast<juce::Component*>(&diffSingerTimingButton),static_cast<juce::Component*>(&diffSingerPronunciationButton),static_cast<juce::Component*>(&diffSingerPitchButton),
        static_cast<juce::Component*>(&diffSingerParametersButton),static_cast<juce::Component*>(&diffSingerSettingsButton)})addChildComponent(c);
    trackEditingHeading.setFont(juce::Font(14.0f,juce::Font::bold));trackEditingHeading.setColour(juce::Label::textColourId,Palette::accentLight);
    trackEditingHeading.setComponentID("track-editing-interface");diffSingerContextLabel.setComponentID("diffsinger-track-properties");
    diffSingerModelButton.setComponentID("diffsinger-choose-model");diffSingerTimingButton.setComponentID("diffsinger-phoneme-timing");
    diffSingerPronunciationButton.setComponentID("diffsinger-pronunciation");diffSingerPitchButton.setComponentID("diffsinger-generate-pitch");
    diffSingerParametersButton.setComponentID("diffsinger-variance-parameters");diffSingerSettingsButton.setComponentID("diffsinger-language-speaker");
    diffSingerModelButton.onClick=[this]{showAssetManager();};
    diffSingerTimingButton.onClick=[this]{showDiffSingerPhonemeEditor(selectedTrackId,selectedNoteId);};
    diffSingerPronunciationButton.onClick=[this]{showDiffSingerPronunciationEditor(selectedNoteId);};
    diffSingerPitchButton.onClick=[this]{requestDsGeneration(true,false);};
    diffSingerParametersButton.onClick=[this]{showDiffSingerParameterLane();};
    diffSingerSettingsButton.onClick=[this]{for(const auto& t:project.snapshot().tracks)if(t.id==selectedTrackId){showDiffSingerSettings(t);break;}};
    addAndMakeVisible(selectionSummaryLabel);
    selectionSummaryLabel.setJustificationType(juce::Justification::centredRight);
    pianoRoll.nativeAnalysisConfig=[this]{return backend::AnalysisService::configFromProperties(preferences.get());};
    pianoRoll.onEditRejected=[this](const juce::String& message){showStatusText(I18n::message(message),8000);};
    pianoRoll.onCopyAudioNotes=[this]{copySelectedNotes(false);};
    pianoRoll.onCutAudioNotes=[this]{copySelectedNotes(true);};
    pianoRoll.canPasteAudioNotes=[this]{return !sourceEditActive&&projectedTrackEditable&&displayedTrackType==TrackType::hachi
        &&!copiedNativeClips.empty()&&!exportBlocksProjectEdits()&&!mcpExportInProgress()&&!communityDatasetImportBlocksProjectEdits();};
    pianoRoll.onPasteAudioNotes=[this](double at){if(pianoRoll.canPasteAudioNotes())pasteCopiedNotes(at);};
    pianoRoll.onNoteSelected = [this](const juce::String& noteId)
    {
        if(!sourceEditActive&&!focusingNote&&!focusingClip&&noteId.isNotEmpty())
        {
            const auto ids=pianoRoll.selectedNoteIds();
            if(const auto facts=project.nativeSelection(ids,noteId,selectedTrackId,selectedClipId);
                facts&&(facts->keepRegion||(pianoRoll.hasFocusedClip(facts->clip)&&selectedClipId==facts->clip&&timeline.isClipSelected(facts->clip))))
            {
                if(!facts->keepRegion)stopSourcePreview();
                selectedNoteId=noteId;refreshSelectedNoteParameter();timeline.setNativeFocusedNote(noteId);
                activeUtauSelectionCount=int(ids.size());audio.setUtauRenderNoteSelection(ids);
                if(!ids.empty()&&!audio.isPlaying())
                {
                    accumulatedUtauNoteIds.clear();for(const auto& id:facts->found)accumulatedUtauNoteIds.insert(id.toStdString());
                    if(facts->first)audio.setPosition(std::max(0.,*facts->first-.05));
                    audio.setAuditionTrack(selectedTrackId);
                }
                refreshSpliceButton();return;
            }
        }
        focusNote(noteId);
        timeline.setNativeFocusedNote(noteId);
        updateUtauRenderSelection();
        // Splicing needs a boundary, so the button follows the selection.
        refreshSpliceButton();
    };
    pianoRoll.onOpenRegionEditor = [this](const juce::String& noteId)
    {
        showRegionEditorForNote(noteId);
    };
    pianoRoll.onDiffSingerPronunciation = [this](const juce::String& id) { showDiffSingerPronunciationEditor(id); };
    pianoRoll.onDiffSingerPitch = [this](const juce::String& id) { requestDsGeneration(true,false,id); };
    pianoRoll.onDiffSingerParameters = [this](const juce::String& id) { requestDsGeneration(false,false,id); };
    pianoRoll.onOpenNoteOtoEditor = [this](const juce::String& noteId)
    {
        showNoteOtoEditorForNote(noteId);
    };
    pianoRoll.onAutomaticGlideAmplitudeChanged=[this](double value)
    {if(preferences)preferences->setValue("native.autoMaterial.glideAmplitude",value);};
    pianoRoll.onCycleMaterialSource=[this](const juce::String& id,int steps){cycleMaterialSource(id,steps);};
    pianoRoll.onRequestMaterialSourceInput = [this](const juce::String& noteId,const juce::String& query)    {showMaterialPronunciationInput(MaterialInputAction::replace,noteId,query,{},0,query.isNotEmpty());};
    pianoRoll.onRequestMaterialSourceSequence=[this](const std::vector<juce::String>& ids,const juce::String& clicked)
    {showMaterialPronunciationInput(MaterialInputAction::replace,clicked,{},ids);};
    pianoRoll.onRequestAutomaticMaterialSelection=[this](const std::vector<juce::String>& ids)
    {showAutomaticMaterialSelection(ids,true);};
    pianoRoll.listTuningFragments=[this]
    {
        std::vector<std::pair<juce::String,juce::String>> rows;
        std::vector<TuningFragment> stored;juce::String error;
        if(TuningFragmentStore(tuningFragmentLibraryFile()).load(stored,error))
            for(const auto& f:stored)rows.emplace_back(f.id,f.name);
        return rows;
    };
    pianoRoll.onCaptureTuningFragment=[this](const std::vector<juce::String>& ids){promptCaptureTuningFragment(ids);};
    pianoRoll.onApplyTuningFragment=[this](const juce::String& fragmentId,const juce::String& noteId,double at)
    {
        juce::String error;
        if(!applyTuningFragmentById(fragmentId,noteId,at,error)&&error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,strings.text("fragment.failed"),error);
    };
    pianoRoll.onRemoveTuningFragment=[this](const juce::String& fragmentId)
    {
        juce::String error;
        if(!removeTuningFragmentById(fragmentId,error)&&error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,strings.text("fragment.failed"),error);
    };
    pianoRoll.onNoteAliasCommitted = [this](const juce::String& noteId)
    {
        noteLabelCommitted(noteId);
    };
    trackList.onTrackMenu = [this](const juce::String& id, juce::Point<int> at) { showOutputEngineMenu(id, at); };
    timeline.outputEngineNameProvider = [this](const auto& track) { return audio.outputEngineDisplayName(track); };
    trackList.outputEngineNameProvider = timeline.outputEngineNameProvider;
    trackList.peakProvider = [this](const juce::String& trackId) { return audio.trackPeak(trackId); };
    trackList.onMixPreview=[this](const auto& id,bool pan,float value,bool restore){
        if(closingUI)return;
        const auto document=project.documentIdentity();
        if(!restore)audio.previewTrackFader(id,pan,value,document);
        else audio.updateTrackMix(project.trackListSnapshot(),document);
    };
    pianoRoll.onTrackFocusChanging=[this]{rememberTrackEditorView();};
    pianoRoll.onTrackFocusChanged=[this](const auto& id){restoreTrackEditorView(id);};
    trackList.onTrackSelected = [this](const juce::String& trackId)
    {
        // notify=false: this handler refreshes once below. Notifying made a
        // single track-header click run three full refreshes (each a project
        // snapshot plus a whole edit-bar layout).
        timeline.setSelectedClips({}, false);
        const bool switching=selectedTrackId!=trackId;
        if (switching){pendingEditingMixTrack.clear();selectedClipId.clear();selectedNoteId.clear();}
        selectedTrackId = trackId;
        pianoRoll.setFocusedTrack(trackId);
        if(switching)restoreTrackSelection(trackId);
        refreshProjectControls();
    };

    collapseTracksButton.onClick = [this] { setTracksCollapsed(!tracksCollapsed); };
    aiChatButton.setComponentID("aiChat.toggle");
    aiChatButton.onClick=[this]{toggleAiChat();};
    addChildComponent(aiChatButton);
    aiChatButton.setVisible(!preferences||preferences->getBoolValue("ui.showAiButton",true));
    playButton.onClick = [this] { togglePlayback(); };
    stopButton.onClick = [this]{stopEditorTransport(true);};
    noteEditButton.onClick = [this]
    {
        if(spliceView){spliceEditor->selectTool();return;}
        setSourceEditMode(false);
        pianoRoll.setTool(PianoRollComponent::Tool::note, true);
        setToolButton(noteEditButton);
    };
    wrenchButton.onClick = [this] { if(spliceView)setSpliceView(false);toggleRegistrationView(); };
    drawNoteButton.onClick = [this]
    {
        if (!drawNoteButton.isVisible() || !drawNoteButton.isEnabled()) return;
        closeEnvelopeLanes();
        pianoRoll.setTool(PianoRollComponent::Tool::drawNote);
    };
    drawButton.onSecondaryClick = [this](juce::Point<int> at)
    { if(drawButton.isEnabled())showDrawSettingsMenu(at); };
    drawButton.onClick = [this]
    {
        closeEnvelopeLanes();
        setSourceEditMode(false);
        pianoRoll.setTool(PianoRollComponent::Tool::draw);
        setToolButton(drawButton);
    };
    lineButton.onClick = [this]
    {
        closeEnvelopeLanes();
        setSourceEditMode(false);
        pianoRoll.setTool(PianoRollComponent::Tool::line);
        setToolButton(lineButton);
    };
    pointButton.onSecondaryClick = [this](juce::Point<int> at) { if(pointButton.isEnabled())showPitchPointModeMenu(at); };
    pianoRoll.onPitchPointModeChanged = [this]
    {
        if (pianoRoll.diffSingerPitchOffsetMode())
        {
            const auto help=utf8("DS 绘制偏移：拖动线整体平移，双击加点，拖动点调整，Ctrl 拖动自由绘制；右键可增加标点、输入半音或归零，Esc 取消/退出");
            pointButton.setTooltip(help);statusLabel.setText(help,juce::dontSendNotification);return;
        }
        const auto restore = pianoRoll.diffSingerPitchRestoreMode();
        pointButton.setTooltip(restore ? utf8("DS 还原模式：点击标点恢复原始音高；Esc 退出")
            : strings.text("tool.points") + utf8("；右键可选择 DS 音高还原或绘制偏移"));
        statusLabel.setText(restore ? utf8("DS 还原模式：点击标点恢复初始音高线；Esc 退出")
                                   : utf8("普通标点编辑模式"), juce::dontSendNotification);
    };
    pointButton.onClick = [this]
    {
        closeEnvelopeLanes();
        setSourceEditMode(false);
        pianoRoll.setTool(PianoRollComponent::Tool::points);
        setToolButton(pointButton);
    };
    timeHandleButton.onClick=[this]{
        if(spliceView||!timeHandleButton.isEnabled())return;
        const bool active=pianoRoll.currentTool()==PianoRollComponent::Tool::timeHandle;
        closeEnvelopeLanes();setSourceEditMode(false);
        pianoRoll.setTool(active?PianoRollComponent::Tool::note:PianoRollComponent::Tool::timeHandle);
        if(!active)showStatusText(strings.text("timing.help"));
    };
    trimButton.onClick = [this]
    {
        if (!trimButton.isEnabled()) return;
        const auto active = pianoRoll.currentTool() == PianoRollComponent::Tool::trim;
        closeEnvelopeLanes(); setSourceEditMode(false);
        pianoRoll.setTool(active ? PianoRollComponent::Tool::note : PianoRollComponent::Tool::trim);
        setToolButton(active ? noteEditButton : trimButton);
    };
    connectButton.onClick = [this]
    {
        if(spliceView){spliceEditor->connectSelection();return;}
        closeEnvelopeLanes();
        setSourceEditMode(false);
        pianoRoll.setTool(PianoRollComponent::Tool::connect);
        setToolButton(connectButton);
    };
    separationButton.onClick = [this]
    {
        if(spliceView){spliceEditor->selectTool(true);return;}
        if (!pianoRoll.separationToolsAvailable()) return;
        closeEnvelopeLanes();
        setSourceEditMode(false);
        pianoRoll.setTool(PianoRollComponent::Tool::noteSeparation);
        setToolButton(separationButton);
    };
    separationTypeButton.onClick = [this]
    {
        if(spliceView){spliceEditor->selectTool(false,true);return;}
        if (!pianoRoll.separationToolsAvailable()) return;
        closeEnvelopeLanes();
        setSourceEditMode(false);
        pianoRoll.setTool(PianoRollComponent::Tool::noteSeparationType);
        setToolButton(separationTypeButton);
    };
    pianoRoll.onToolChanged = [this] { expressionSlot=0;syncToolButtonsToRoll(); };
    for (auto* button : std::initializer_list<juce::TextButton*>{ &pitchParamButton, &driftParamButton, &attackParamButton,
                          &breathParamButton, &tensionParamButton,
                          &formantParamButton, &volumeParamButton })
        button->onClick = [this, button]
        {
            if (button == &volumeParamButton && isUtauAlgorithmSelected())
            {
                setEnvelopeLane(nextEnvelopeLane(envelopeLane, EnvelopeLane::amplitude));
                return;
            }
            // Any other parameter lane closes both envelope lanes with it.
            closeEnvelopeLanes();
            if(button==&attackParamButton&&timeHandleButton.isEnabled()&&!spliceView){
                const bool active=pianoRoll.currentTool()==PianoRollComponent::Tool::attackTiming;
                pianoRoll.setTool(active?PianoRollComponent::Tool::note:PianoRollComponent::Tool::attackTiming);
                if(!active)showStatusText(strings.text("timing.attackHelp"));
                return;
            }
            if(pianoRoll.currentTool()==PianoRollComponent::Tool::attackTiming||pianoRoll.currentTool()==PianoRollComponent::Tool::timeHandle)
                pianoRoll.setTool(PianoRollComponent::Tool::note);
            if (button == &formantParamButton && !isUtauAlgorithmSelected() && !pianoRoll.registrationViewActive())
                pianoRoll.setTool(PianoRollComponent::Tool::formant);
            else if (pianoRoll.currentTool() == PianoRollComponent::Tool::formant)
                pianoRoll.setTool(PianoRollComponent::Tool::note);
            setToolButton(*button);
            parameterMode = button == &driftParamButton ? ParameterMode::pitchDrift
                : button == &attackParamButton ? ParameterMode::attackSpeed
                : button == &breathParamButton ? ParameterMode::breath
                : button == &tensionParamButton ? ParameterMode::tension
                : button == &formantParamButton ? ParameterMode::formant
                : button == &volumeParamButton ? ParameterMode::volume
                : ParameterMode::pitchSmooth;
            refreshSelectedNoteParameter();
        };
    noteEditButton.setClickingTogglesState(false);
    wrenchButton.setClickingTogglesState(false);

    // ---- 198 layout: position readout, one-row edit bar, right track dock ----
    positionLabel.setComponentID("transport.position");
    positionLabel.setJustificationType(juce::Justification::centred);
    positionLabel.setColour(juce::Label::outlineColourId,Palette::border);
    addAndMakeVisible(positionLabel);
    moreActionsButton.setComponentID("editbar.more");
    moreActionsButton.onClick=[this]{showMoreActionsMenu();};
    addChildComponent(moreActionsButton);
    trackSettingsButton.setComponentID("editbar.trackSettings");
    trackSettingsButton.setClickingTogglesState(false);
    trackSettingsButton.onClick=[this]{setTrackSettingsVisible(!(trackSettingsVisible&&dockShowsTrack));};
    addAndMakeVisible(trackSettingsButton);
    addAndMakeVisible(tuneViewButton);addAndMakeVisible(spliceViewButton);
    tuneViewButton.setComponentID("view.tuning");spliceViewButton.setComponentID("view.splice");
    tuneViewButton.onClick=[this]{
        if(pianoRoll.registrationViewActive())requestRegistrationExit(true);
        else if(sourceEditActive)setSourceEditMode(false);else setSpliceView(false);
    };
    spliceViewButton.onClick=[this]{
        if(pianoRoll.registrationViewActive())requestRegistrationExit(true,[this]{setSpliceView(true);});
        else{if(sourceEditActive)setSourceEditMode(false);setSpliceView(true);}
    };
    for(auto& bank:toolBanks){addChildComponent(bank);bank.setMouseClickGrabsKeyboardFocus(false);}
    addChildComponent(toolPalette);
    tuneViewButton.getProperties().set("editorGlyph","icon.tuning");
    spliceViewButton.getProperties().set("editorGlyph","icon.splice");
    const std::array<std::pair<juce::TextButton*,const char*>,5> zoomButtons{{{&zoomOutHButton,"zoom.hOut"},{&zoomInHButton,"zoom.hIn"},
        {&zoomOutVButton,"zoom.vOut"},{&zoomInVButton,"zoom.vIn"},{&zoomFitButton,"zoom.fit"}}};
    for(auto& [button,id]:zoomButtons){button->setComponentID(id);button->setAlpha(.88f);addAndMakeVisible(*button);}
    zoomOutHButton.onClick=[this]{adjustHorizontalZoom(1.0/1.25,false);};
    zoomInHButton.onClick=[this]{adjustHorizontalZoom(1.25,false);};
    zoomOutVButton.onClick=[this]{adjustVerticalZoom(1.0/1.15,false);};
    zoomInVButton.onClick=[this]{adjustVerticalZoom(1.15,false);};
    zoomFitButton.onClick=[this]{menuItemSelected(42,0);};
    trackSettingsPanel.setComponentID("dock.trackSettings");
    trackSettingsHeading.setFont(juce::FontOptions(14.0f,juce::Font::bold));
    trackSettingsPanel.addAndMakeVisible(trackSettingsHeading);
    // Same control objects and callbacks; only their parent changes. Track-wide
    // synthesis choices no longer compete with note tools for edit-bar space.
    // The two labelled switches start hidden: refreshProjectControls shows them
    // for a track that actually has the option.
    trackSmoothOverlapsToggle.setVisible(false);
    trackMatchLevelToggle.setVisible(false);
    for(auto* c:std::initializer_list<juce::Component*>{&pitchLabel,&pitchAlgorithm,&renderOrderLabel,&renderOrder,
        &stretchLabel,&stretchAlgorithm,&nativeAudioOverlapButton,&nsfPitchTransitionsButton,&nsfNoiseProtectionButton,&nsfHnsepButton,
        &phonemizerButton,&pianoPreviewButton,&diffSingerModelButton,&diffSingerSettingsButton,
        &trackSmoothOverlapsToggle,&trackMatchLevelToggle})
    {const bool shown=c->isVisible();trackSettingsPanel.addChildComponent(c);c->setVisible(shown);}
    trackSmoothOverlapsToggle.setComponentID("track-settings.smoothOverlaps");
    trackSmoothOverlapsToggle.onClick=[this]
    {
        if(selectedTrackId.isEmpty())return;
        project.setTrackSmoothOverlaps(selectedTrackId,trackSmoothOverlapsToggle.getToggleState());
        // The model decides; a switch whose track went away must show that.
        refreshProjectControls();
    };
    trackMatchLevelToggle.setComponentID("track-settings.matchLevel");
    trackMatchLevelToggle.onClick=[this]
    {
        if(selectedTrackId.isEmpty())return;
        project.setTrackNormalizeVolume(selectedTrackId,trackMatchLevelToggle.getToggleState());
        refreshProjectControls();
    };
    addChildComponent(trackSettingsPanel);
    dockAssetsTab.setComponentID("dock.tab.assets");dockTrackTab.setComponentID("dock.tab.track");
    dockAssetsTab.setRadioGroupId(198);dockTrackTab.setRadioGroupId(198);
    dockAssetsTab.setClickingTogglesState(true);dockTrackTab.setClickingTogglesState(true);
    dockAssetsTab.onClick=[this]{dockShowsTrack=false;resized();};
    dockTrackTab.onClick=[this]{dockShowsTrack=true;resized();};
    addChildComponent(dockAssetsTab);addChildComponent(dockTrackTab);
    registrationInfoBar.setComponentID("project-material-registration-infobar");
    registrationInfoRegister.setComponentID("registration.infobar.register");
    registrationInfoLater.setComponentID("registration.infobar.later");
    registrationInfoNever.setComponentID("registration.infobar.never");
    for(auto* c:std::initializer_list<juce::Component*>{&registrationInfoText,&registrationInfoRegister,&registrationInfoLater,&registrationInfoNever})
        registrationInfoBar.addAndMakeVisible(c);
    addChildComponent(registrationInfoBar);

    project.addChangeListener(this);
    audio.addChangeListener(this);
    // Opening a project read its whole voicebank before the window could draw
    // again: 0.8 s for a thousand-sample bank, several on a cold disk.
    pianoRoll.setReadsVoicebankInBackground(true);
    // MenuBarComponent caches its labels when the model is attached. Attach
    // only after applyPreferences() restores the saved application language.
    menuBar.setModel(this);
    refreshTexts();
    refreshProjectControls();
    setSourceEditMode(false);
    syncToolButtonsToRoll();
    refreshSelectedNoteParameter();
    setSize(1280, 760);
    startTimerHz(30);
}

MainComponent::~MainComponent()
{
    for (int i = 0; i < smoothSlider.getNumChildComponents(); ++i)
        if (auto* label = dynamic_cast<juce::Label*>(smoothSlider.getChildComponent(i))) label->removeListener(this);
    closingUI = true;nativeImportCancel->store(true);
    spliceEditor.reset();
    pianoViewport.onHorizontalPan={};timelineViewport.onHorizontalPan={};
    aiSession.reset();aiChatResizer.reset();aiDock.reset();aiChat.reset();
    // The export writer touches the engine, which this destructor is about to
    // destroy. Same rule as the old synchronous write: quitting during an
    // export waits for it instead of pulling the engine out from under it.
    stopExportWriter();
    exportSession.reset();retiredExports.removeAllJobs(false,-1);
    projectOpenSerial->fetch_add(1);
    projectOpenPool.removeAllJobs(true,-1); // owned I/O worker cannot outlive Main
    if(materialPickerInventoryCache)materialPickerInventoryCache->stopping=true;
    for(const auto& [key,task]:nativeAnalysisTasks)task->cancelled=true;
    stopSourcePreview();
    dismissMaterialPronunciationInput(); // cancel picker tokens BEFORE draining its Main-owned executor
    cancelAutomaticMaterialSelection();
    cancelJapaneseAutoAnnotation();
    cancelCommunityDatasetImport();
    cancelProjectMaterialRegistration();
    tempoWindows.clear(); // Cancel and join the analysis we own before exit.
    settingsWindows.clear();voicebankWindows.clear();noteOtoWindows.clear();otoPreviews.clear();
    stopLiveMcp();
    diffSingerCancel->store(true);
    diffSingerCapabilityCancel->store(true);
    stopTimer();
    if (preferences != nullptr) audio.saveDeviceState(*preferences);
    panelSplitter.removeMouseListener(this);
    audio.removeChangeListener(this);
    project.removeChangeListener(this);
    menuBar.setModel(nullptr);
    if (&juce::LookAndFeel::getDefaultLookAndFeel() == &lookAndFeel)
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void MainComponent::applyRenderingPreference()
{
   #if JUCE_WINDOWS
    if (preferences == nullptr) return;
    if (auto* peer = getPeer())
    {
        const auto engines = peer->getAvailableRenderingEngines();
        const auto software = engines.indexOf("Software Renderer");
        const auto gpu = engines.indexOf("Direct2D");
        const auto forceSoftware = preferences->getBoolValue("ui.softwareRendering", false)
            || juce::SystemStats::getEnvironmentVariable("HACHI_SOFTWARE_RENDERING", {}) == "1";
        const auto target = !forceSoftware && gpu >= 0 ? gpu : software;
        if (target >= 0 && peer->getCurrentRenderingEngine() != target)
            peer->setCurrentRenderingEngine(target);
        const auto current = peer->getCurrentRenderingEngine();
        const auto renderer = current >= 0 && current < engines.size()
            ? engines[current] : juce::String("Unavailable");
        startupLog("UI renderer: " + renderer
                   + "; requested=" + (forceSoftware ? "software" : "gpu"));
        repaint();
    }
   #endif
}

void MainComponent::applyPreferences()
{
    if (preferences == nullptr) return;
    aiChatButton.setVisible(preferences->getBoolValue("ui.showAiButton",true));
    if(aiChatButton.getParentComponent())resized();
    // The capability warning is cached on (project revision, default UTAU output
    // engine). Settings just changed, so force one recomputation.
    capabilityWarningsRevision = -1;
    pianoRoll.setAutomaticGlideAmplitude(preferences->getDoubleValue("native.autoMaterial.glideAmplitude",1.0));
    strings.setLanguage(static_cast<I18n::Language>(juce::jlimit(1, 5,
        preferences->getIntValue("ui.language", static_cast<int>(strings.getLanguage()) + 1)) - 1));
    const auto parseColour = [](juce::String value, juce::Colour fallback)
    {
        value = value.trim().removeCharacters("#");
        if (value.length() != 6 && value.length() != 8) return fallback;
        if (value.length() == 6) value = "ff" + value;
        return juce::Colour::fromString(value);
    };
    Palette::applyTheme(preferences->getValue("ui.theme", "dark"),
        parseColour(preferences->getValue("ui.accent", "7F69CA"), juce::Colour(0xff7f69ca)),
        parseColour(preferences->getValue("ui.accentLight", "CBCBFA"), juce::Colour(0xffcbcbfa)),
        parseColour(preferences->getValue("ui.noteColour", "F4C000"), juce::Colour(0xfff4c000)));
    audio.setHifiganModelDirectory(juce::File(
        preferences->getValue("algorithm.hifiganPath")));
    audio.applyUtauOutputPreferences(*preferences);
    timeline.repaint();
    trackList.repaint();
    if(spliceEditor&&spliceView)spliceEditor->refresh();
    // The HF daemon takes 10-20 s to load its model.  Started now, that wait
    // is over by the time anything is played rather than spent on the first
    // HF note.
    if(audio.currentUtauOutputEngine()==UtauOutputEngine::resampler)
        backend::UtauRenderer::prewarmHfDaemon(audio.currentUtauResamplerFile());
    const auto tracks = project.trackListSnapshot().tracks;
    for (const auto& track : tracks)
        if (track.pitchAlgorithm == PitchAlgorithm::utau && !trackIsDiffSinger(track)
            && !track.voicebankDirectory.isDirectory())
            bindDefaultUtauVoicebank(track.id);
    const auto analysisConfig = backend::AnalysisService::configFromProperties(preferences.get());
    audio.setInferenceConfiguration(analysisConfig.inference, analysisConfig.deviceIndex);
    backend::DiffSingerRenderer::configure(backend::DiffSingerOptions::read(*preferences));
    pianoRoll.setFlagEditMode(preferences->getBoolValue("ui.continuousFlag", false)
        ? PianoRollComponent::FlagEditMode::continuous : PianoRollComponent::FlagEditMode::perNote);
    pianoRoll.setShowNoteLabels(preferences->getBoolValue("ui.showNoteLabels", false));
    pianoRoll.setNoteStyle(preferences->getValue("ui.noteStyle", "mld") == "rep" ? PianoRollComponent::NoteStyle::rep : PianoRollComponent::NoteStyle::mld);
    showWaveforms = preferences->getBoolValue("ui.showWaveforms", false);
    pianoRoll.setShowWaveforms(showWaveforms);
    pianoRoll.setDrawLengthDivision(
        preferences->getIntValue("ui.drawLengthDivision", 64));
    pianoRoll.setDrawAction(preferences->getValue("ui.drawAction", "pitch-curve") == "notes"
        ? PianoRollComponent::DrawAction::notes : PianoRollComponent::DrawAction::pitchCurve);
    pianoRoll.setPitchScope(preferences->getValue("ui.pitchScope", "clip") == "track"
        ? PianoRollComponent::PitchScope::currentTrack : PianoRollComponent::PitchScope::focusedClip);
    refreshPitchScopeTitle();
    pianoRoll.setShowOverlap(preferences->getBoolValue("ui.showOverlap", false));
    viewOptions = viewOptionsFrom(*preferences);
    applyViewOptions();
    setTracksCollapsed(preferences->getBoolValue("ui.tracksCollapsed", false));
    panelSplitManual = preferences->containsKey("ui.panelSplitRatio");
    panelSplitRatio = juce::jlimit(0.10f, 0.85f, static_cast<float>(preferences->getDoubleValue("ui.panelSplitRatio", 0.35)));
    trackSettingsVisible = preferences->getBoolValue("ui.trackSettingsVisible", false); dockShowsTrack = trackSettingsVisible;
    const auto vZoom = juce::jlimit(0.5, 2.0, preferences->getDoubleValue("ui.vZoom", 1.0));
    vZoomSlider.setValue(vZoom, juce::dontSendNotification);
    pianoRoll.setRowHeight(22.0f * static_cast<float>(vZoom));
    timelineVerticalZoom = juce::jlimit(0.5, 2.0,
        preferences->getDoubleValue("ui.timelineVZoom", vZoom));
    if (!preferences->containsKey("ui.timelineVZoom"))
        preferences->setValue("ui.timelineVZoom", timelineVerticalZoom);
    const auto row = 96.0f * static_cast<float>(timelineVerticalZoom);
    timeline.setRowHeight(row);
    trackList.setRowHeight(row);
    // Applying a new model path must invalidate and immediately reschedule
    // already imported compose clips; waiting for a later edit made the
    // settings change appear ineffective.
    syncAudio(project.snapshot());
    lookAndFeel.refreshColours();
    for (auto* editor : { &bpmEditor, &beatsEditor })
    {
        editor->setColour(juce::Label::backgroundColourId, Palette::background);
        editor->setColour(juce::Label::outlineColourId, Palette::grid);
    }
    // A theme switch changes the shared Palette; components that cached a
    // Palette colour through setColour (labels, editors) must re-apply it or
    // they keep the previous theme's colour and, in light mode, draw a pale
    // dark-theme text colour that is unreadable.  Cascade the change so each
    // one's lookAndFeelChanged() re-applies from the current Palette.
    sendLookAndFeelChange();
    // Modeless material/settings windows are independent JUCE roots, not
    // descendants of MainComponent. Refresh their cached theme state too.
    auto& desktop = juce::Desktop::getInstance();
    for (int index = 0; index < desktop.getNumComponents(); ++index)
        if (auto* root = desktop.getComponent(index); root != nullptr && root != getTopLevelComponent())
        {
            if (auto* themed = dynamic_cast<HachiLookAndFeel*>(&root->getLookAndFeel())) themed->refreshColours();
            root->sendLookAndFeelChange();
        }
    applyUiScale();
    applyRenderingPreference();
}

void MainComponent::applyUiScale()
{
    static const float systemScale = juce::Desktop::getInstance().getGlobalScaleFactor();
    const auto uiScale = static_cast<float>(juce::jlimit(0.6, 2.0,
        preferences != nullptr ? preferences->getDoubleValue("ui.uiScale", 1.0) : 1.0));
    juce::Desktop::getInstance().setGlobalScaleFactor(systemScale * uiScale);
}

void MainComponent::refreshTexts()
{
    laneTabs.refreshTexts(strings);
    aiChatButton.setButtonText(strings.text("localAi.title"));
    if(aiDock)aiDock->refreshStrings();
    timeline.setGainKnobHint(strings.text("clip.gainKnobHint"));
    timeline.setGainEnvelopeTexts(strings.text("track.envelopeHint"),
        {strings.text("track.envelopeDelete"),strings.text("track.envelopeResetPoint"),strings.text("track.envelopeReset")});
    collapseTracksButton.setTooltip(strings.text("layout.collapseTracks"));
    moreActionsButton.setButtonText(strings.text("editbar.more"));
    moreActionsButton.setTooltip(strings.text("editbar.moreTip"));
    trackSettingsHeading.setText(strings.text("trackSettings.title"),juce::dontSendNotification);
    // Same two operations the "A" and "N" squares switch, spelled out: the
    // square keeps its tooltip, this carries the name.
    trackSmoothOverlapsToggle.setButtonText(strings.text("track.smoothOverlaps"));
    trackSmoothOverlapsToggle.setTooltip(strings.text("track.tip.smooth"));
    trackMatchLevelToggle.setButtonText(strings.text("track.matchLevel"));
    trackMatchLevelToggle.setTooltip(strings.text("track.tip.normalize"));
    dockAssetsTab.setButtonText(strings.text("dock.assets"));dockTrackTab.setButtonText(strings.text("trackSettings.title"));
    zoomOutHButton.setButtonText(juce::String::fromUTF8("\xe2\x88\x92H"));zoomInHButton.setButtonText("+H");
    zoomOutVButton.setButtonText(juce::String::fromUTF8("\xe2\x88\x92V"));zoomInVButton.setButtonText("+V");
    zoomFitButton.setButtonText(strings.text("zoom.fit"));
    zoomOutHButton.setTooltip(strings.text("view.zoomOut"));zoomInHButton.setTooltip(strings.text("view.zoomIn"));
    zoomOutVButton.setTooltip(strings.text("view.vZoomOut"));zoomInVButton.setTooltip(strings.text("view.vZoomIn"));
    zoomFitButton.setTooltip(strings.text("view.zoomFit"));
    positionLabel.setTooltip(strings.text("transport.positionTip"));
    registrationInfoRegister.setButtonText(strings.text("Register copies..."));
    registrationInfoLater.setButtonText(strings.text("registration.later"));
    registrationInfoNever.setButtonText(strings.text("registration.never"));
    playButton.setButtonText({});
    playButton.setTooltip(strings.text("transport.play"));
    followButton.setButtonText(strings.text("transport.follow"));
    followButton.setTooltip(strings.text("view.followPlayback"));
    stopButton.setButtonText({});
    stopButton.setTooltip(strings.text("transport.stop"));
    noteEditButton.setButtonText({});
    // The tool tips print the key that runs the same action, from the roll's
    // editorShortcuts() table: the caption and the handler cannot disagree.
    noteEditButton.setTooltip(PianoRollComponent::shortcutTableEnabled()
        ? PianoRollComponent::shortcutLabelFor(PianoRollComponent::ShortcutAction::mainTool, strings)
        : strings.text("tool.main"));
    wrenchButton.setButtonText({});
    wrenchButton.setTooltip(strings.text("tool.wrench"));
    drawNoteButton.setTitle(strings.text("tool.drawNote"));
    drawNoteButton.setTooltip(strings.text("tool.drawNote"));
    drawButton.setButtonText({});
    drawButton.setTooltip(strings.text("tool.draw") + "\n" + strings.text(pianoRoll.drawAction() == PianoRollComponent::DrawAction::notes
        ? "draw.action.notes" : "draw.action.pitch"));
    lineButton.setButtonText({});
    lineButton.setTooltip(strings.text("tool.line"));
    pointButton.setButtonText({});
    pointButton.setTooltip(strings.text("tool.points") + utf8("；右键可选择 DS 音高还原或绘制偏移"));
    trimButton.setButtonText({});
    trimButton.setTooltip(strings.text("tool.trim"));
    timeHandleButton.setButtonText(strings.text("timing.handles"));timeHandleButton.setTooltip(strings.text("timing.help"));
    connectButton.setButtonText({});
    connectButton.setTooltip(strings.text("Source-note boundary split/join, not forced pitch portamento"));
    separationButton.setComponentID("icon.separation");
    separationButton.setButtonText({});
    separationButton.setTooltip(PianoRollComponent::shortcutTableEnabled()
        ? PianoRollComponent::shortcutLabelFor(PianoRollComponent::ShortcutAction::separationTool, strings)
        : strings.text("melodyne.noteSeparationTool") + " (F6)");
    separationTypeButton.setComponentID("icon.separationType");
    separationTypeButton.setButtonText({});
    separationTypeButton.setTooltip(PianoRollComponent::shortcutTableEnabled()
        ? PianoRollComponent::shortcutLabelFor(PianoRollComponent::ShortcutAction::separationTypeTool, strings)
        : strings.text("melodyne.separationTypeTool") + " (F6 x 2)");
    refreshPitchScopeTitle();
    smoothCaption.setText(strings.text("native.modulation.label"), juce::dontSendNotification);
    pitchParamButton.setButtonText(strings.text("param.pitch"));
    pitchParamButton.setTooltip(strings.text("native.modulation.help"));
    driftParamButton.setButtonText(strings.text("param.drift"));
    attackParamButton.setButtonText(strings.text("timing.attack"));attackParamButton.setTooltip(strings.text("timing.attackHelp"));
    configureNativeTools();
    breathParamButton.setButtonText(strings.text("param.breath"));
    tensionParamButton.setButtonText(strings.text("param.tension"));
    formantParamButton.setButtonText(strings.text("param.formant"));
    // F3 reaches this tool.  The key comes from the roll's table, so the tip
    // and the handler read the same row.  With the table switched off this
    // button has no tip, which is what it had before.
    formantParamButton.setTooltip(PianoRollComponent::shortcutTableEnabled()
        && PianoRollComponent::shortcutKeyCaptionFor(PianoRollComponent::ShortcutAction::formantTool).isNotEmpty()
        ? strings.text("param.formant") + " ("
            + PianoRollComponent::shortcutKeyCaptionFor(PianoRollComponent::ShortcutAction::formantTool) + ")"
        : juce::String{});
    volumeParamButton.setButtonText(strings.text("param.volume"));
    volumeParamButton.setTooltip(utf8("编辑音量；高级形状使用高级包络按钮"));
    advancedEnvelopeButton.setButtonText(utf8("高级包络"));
    advancedEnvelopeButton.setTooltip(utf8("打开尾段淡出窗口：调整位置、起止响度和曲线，预览后应用或试听。"));
    advancedEnvelopeButton.onClick=[this]{showAdvancedEnvelopeMenu();};
    advancedEnvelopeButton.setComponentID("native-envelope-editor");
    pianoRoll.onOpenNativeEnvelope=[this]{setEnvelopeLane(EnvelopeLane::amplitude);};
    pianoRoll.onRevealMaterial=[this](const juce::String& noteId){revealNoteMaterial(noteId);};
    volumeParamButton.onSecondaryClick = {}; // Detailed envelope has one visible entry.
    robustPitchCurveButton.setButtonText(strings.text("param.robustPitchCurveShort"));
    robustPitchCurveButton.setTooltip(strings.text("param.robustPitchCurve"));
    // A queued export must be refusable by the user: this is the only control
    // live while the window waits for the song's audio preparation.
    cancelExportButton.setButtonText(strings.text("export.cancelQueued"));
    cancelExportButton.setTooltip(strings.text("export.cancelQueuedHelp"));
    cancelExportButton.setComponentID("export-cancel-queued");
    cancelExportButton.setVisible(false);
    cancelExportButton.onClick = [this] { exportCancelRequested = true; };
    // The pre-render has no other control while it runs: without this, a long
    // whole-song preparation can only be waited out or the app closed.
    cancelRenderButton.setButtonText(strings.text("render.cancelPreparation"));
    cancelRenderButton.setTooltip(strings.text("render.cancelPreparationHelp"));
    cancelRenderButton.setComponentID("render-cancel-preparation");
    cancelRenderButton.setVisible(false);
    cancelRenderButton.onClick = [this] { cancelPrerender(); };
    bpmCaption.setText("BPM", juce::dontSendNotification);
    beatsCaption.setText(strings.text("beats.bar"), juce::dontSendNotification);
    denominatorLabel.setText("/ 4", juce::dontSendNotification);
    gridCaption.setText(strings.text("grid"), juce::dontSendNotification);
    stretchCaption.setText(strings.text("stretch.unit"), juce::dontSendNotification);
    stretchSelector.setTooltip(strings.text("stretch.unitHelp"));
    scaleCaption.setText(strings.text("base.scale"), juce::dontSendNotification);
    pitchLabel.setText(strings.text("algo.pitch"), juce::dontSendNotification);
    stretchLabel.setText(strings.text("algo.stretch"), juce::dontSendNotification);
    pitchAlgorithm.setTooltip(strings.text("algo.pitch"));
    stretchAlgorithm.setTooltip(strings.text("algo.stretch"));
    refreshStretchAlgorithmItems(stretchAlgorithm.getSelectedId());
    renderOrderLabel.setText(strings.text("algo.order"), juce::dontSendNotification);
    renderOrder.setTooltip(strings.text("algo.order"));
    {
        const auto previousOrder = renderOrder.getSelectedId();
        renderOrder.clear(juce::dontSendNotification);
        renderOrder.addItem(strings.text("algo.order.processThenSplice"), 1);
        renderOrder.addItem(strings.text("algo.order.stretchSpliceThenPitch"), 2);
        renderOrder.addItem(strings.text("algo.order.processMergeContiguous"), 3);
        renderOrder.setSelectedId(previousOrder > 0 ? previousOrder : renderOrderPickerItem(defaultRenderOrder()),
                                  juce::dontSendNotification);
    }
    statusLabel.setText(strings.text("status.ready"), juce::dontSendNotification);
    sourceEditHint.setText(strings.text("edit.source"), juce::dontSendNotification);
    sampleAliasLabel.setText(strings.text("sample.alias"), juce::dontSendNotification);
    sampleStartLabel.setText(strings.text("sample.start"), juce::dontSendNotification);
    sampleEndLabel.setText(strings.text("sample.end"), juce::dontSendNotification);
    sampleAlignmentLabel.setText(strings.text("sample.alignment"), juce::dontSendNotification);
    sampleFixedLabel.setText(strings.text("sample.fixed"), juce::dontSendNotification);
    sampleSaveButton.setButtonText(strings.text("sample.save"));
    otoImportButton.setButtonText(strings.text("sample.importOto"));
    // C-3: with one oto authority this button no longer writes anything; it
    // opens the material manager on this member, so it must not claim to export.
    otoExportButton.setButtonText(uiSingleOtoEntryEnabled()
        ? strings.text("sample.exportOtoInManager") : strings.text("sample.exportOto"));
    otoExportButton.setTooltip(uiSingleOtoEntryEnabled()
        ? strings.text("sample.exportOtoInManagerTip") : juce::String());
    // A dropdown rather than dialog settings: these are reached while tuning,
    // so they stay in the tool row where a click finds them, but folded into
    // one button because the row is the scarcest space in the window.
    nativeAudioOverlapButton.setButtonText(strings.text("native.allowOverlap"));
    nsfPitchTransitionsButton.setButtonText(strings.text("native.nsfPitchTransitions"));
    nsfPitchTransitionsButton.setTooltip(strings.text("native.nsfPitchTransitionsHelp"));
    nsfPitchTransitionsButton.onClick=[this]{project.setTrackNsfSmoothPitchTransitions(selectedTrackId,nsfPitchTransitionsButton.getToggleState());};
    nsfNoiseProtectionButton.setButtonText(strings.text("native.nsfNoiseProtection"));
    nsfNoiseProtectionButton.setTooltip(strings.text("native.nsfNoiseProtectionHelp"));
    nsfNoiseProtectionButton.onClick=[this]{project.setTrackNsfNoiseProtection(selectedTrackId,nsfNoiseProtectionButton.getToggleState());};
    nsfHnsepButton.setComponentID("native.nsfHnsep");
    nsfHnsepButton.setButtonText(strings.text("native.nsfHnsep"));
    nsfHnsepButton.setTooltip(strings.text("native.nsfHnsepHelp"));
    nsfHnsepButton.onClick=[this]{project.setTrackNsfHnsepEnabled(selectedTrackId,nsfHnsepButton.getToggleState());};
    nativeVibratoButton.setButtonText(strings.text("native.vibrato"));
    wcsToneButton.setButtonText(strings.text("wcs.tone"));
    nativeVibratoButton.setTooltip(strings.text("native.vibratoHelp"));
    nativeVibratoButton.onClick = [this] { pianoRoll.showSelectedNativeVibratoDialog(); };
    nativeAudioOverlapButton.setTooltip(strings.text("native.overlapHelp"));
    nativeAudioOverlapButton.onClick=[this]
    {
        const auto enable=nativeAudioOverlapButton.getToggleState();
        if(enable){project.setNativeAudioOverlap(selectedTrackId,true);return;}
        // Turning overlap off crops authored audio; state how much first.
        int overlaps=0;for(const auto& track:project.snapshot().tracks)if(track.id==selectedTrackId)overlaps=nativeAudioOverlapCount(track);
        if(overlaps==0){project.setNativeAudioOverlap(selectedTrackId,false);return;}
        nativeAudioOverlapButton.setToggleState(true,juce::dontSendNotification);
        const auto trackId=selectedTrackId;juce::Component::SafePointer<MainComponent> safe(this);
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,strings.text("overlap.disableTitle"),
            strings.text("overlap.disableBody").replace("{count}",juce::String(overlaps)),strings.text("overlap.disableConfirm"),strings.text("dialog.cancel"),this,
            juce::ModalCallbackFunction::create([safe,trackId](int result)
            {if(safe&&result==1&&safe->project.setNativeAudioOverlap(trackId,false))safe->statusLabel.setText(safe->strings.text("overlap.disabledUndo"),juce::dontSendNotification);
             if(safe)safe->refreshProjectControls();}));
    };
    envelopePresetMenu.clear(juce::dontSendNotification);
    envelopePresetMenu.setTextWhenNothingSelected(utf8("包络预设"));
    envelopePresetMenu.setTooltip(utf8("选择预设，应用到所选音符或单独选中的音素"));
    const auto& presets = PianoRollComponent::envelopePresets();
    for(std::size_t i=0;i<presets.size();++i)
        envelopePresetMenu.getRootMenu()->addCustomItem(static_cast<int>(i)+1,
            std::make_unique<EnvelopePresetMenuItem>(presets[i]),nullptr,I18n::uiText(presets[i].name.toRawUTF8()));
    envelopePresetMenu.onChange=[this]
    {
        const auto index=envelopePresetMenu.getSelectedId()-1;
        // This picker is an action, not a stored parameter. Clear it silently
        // so the same preset can be applied again after changing the selection.
        envelopePresetMenu.setSelectedId(0,juce::dontSendNotification);
        const auto& choices=PianoRollComponent::envelopePresets();
        if(index<0 || index>=static_cast<int>(choices.size()))return;
        const auto count=pianoRoll.applyEnvelopePreset(choices[static_cast<std::size_t>(index)]);
        if(count>0)statusLabel.setText(utf8("包络预设：")+juce::String(count)+utf8(" 个音符"),juce::dontSendNotification);
        else showError(keyedText("error.selectNotesFirst","先选中要套用预设的音符。"));
    };
    addAndMakeVisible(envelopePresetMenu);
    autoCrossfadeButton.setButtonText(utf8("自动交叉淡化"));
    addAndMakeVisible(autoCrossfadeButton);
    autoCrossfadeCurve = preferences->getBoolValue("ui.autoCrossfadeCurve", false);
    selectAutoCrossfadeMode(autoCrossfadeCurve ? 2 : 1);
    autoCrossfadeButton.onSecondaryClick = [this](juce::Point<int> at)
    {
        auto menu=autoCrossfadeModeMenu();menu.setLookAndFeel(&getLookAndFeel());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({at.x,at.y,1,1}),
            [safe=juce::Component::SafePointer<MainComponent>(this)](int chosen)
            {if(safe!=nullptr)safe->selectAutoCrossfadeMode(chosen);});
    };
    pianoRoll.onCrossfadeTimingResolved = [this](int count)
    {
        if (count > 0) setEnvelopeLane(EnvelopeLane::amplitude);
        statusLabel.setText(count > 0 ? utf8("已生成交叉淡化，可在响度包络中编辑或撤销。")
            : count < 0 ? utf8("正在读取当前音源时序，完成后自动生成交叉淡化。")
            : utf8("请选择同轨前后重叠的两个音符，或选中 UTAU 接缝的后一个音符。"), juce::dontSendNotification);
    };
    autoCrossfadeButton.onClick = [this] { pianoRoll.onCrossfadeTimingResolved(pianoRoll.crossfadeSelectedNotes(autoCrossfadeCurve)); };
    utauVoicebankHeading.setComponentID("utau-edit-voicebank");
    utauVoicebankHeading.onClick = [this]
    {
        if (projectedTrackEditable && displayedTrackType==TrackType::utau && trackInterfaceOwner==selectedTrackId
            && utauVoicebankHeading.isVisible() && utauVoicebankHeading.isEnabled())
            showVoicebankSettings();
    };
    utauVoicebankButton.setComponentID("utau-choose-voicebank");
    utauVoicebankButton.onClick = [this] { chooseUtauVoicebank(); };

    spliceButton.setButtonText(utf8("强制连接"));
    spliceButton.setComponentID("native.forceConnection");
    spliceButton.setTooltip(utf8("把选中的音符连接为一条可渲染的原生边界；"
                                  "保留每个音符和素材数据，支持跨片段连接"));
    spliceButton.onClick = [this] { spliceSelectedNotes(); };
    spliceButton.setEnabled(false);
    pianoRoll.onDiffSingerParameterLaneRequested = [this] { showDiffSingerParameterLane(); };
    flagCurveButton.onSecondaryClick = flagEnvelopeButton.onSecondaryClick =
        [this](juce::Point<int> at) { showFlagEditModeMenu(at); };
    flagCurveButton.setButtonText(utf8("线性flag"));
    flagCurveButton.setTooltip(utf8("让选中音符的 g 随时间连续变化，改由 flag 包络里的曲线决定；"
                                     "Flags 里写的 g 在开启期间不再起作用，其它 flag 照常。"
                                     "支持普通 UTAU、界•UTAU 与谋•UTAU；需使用支持曲线的 WCSNDM 引擎"));
    flagCurveButton.setClickingTogglesState(true);
    flagCurveButton.setEnabled(false);
    flagCurveButton.onClick = [this]
    {
        if (pianoRoll.diffSingerFlagContext) { showDiffSingerParameterLane(); return; }
        const auto noteIds = pianoRoll.selectedNoteIds();
        if (noteIds.empty()) return;
        const auto enable = flagCurveButton.getToggleState();
        project.setNotesUtauFlagCurveEnabled(noteIds, enable);
        statusLabel.setText((enable ? utf8("线性 flag：") : utf8("取消线性 flag："))
            + juce::String(static_cast<int>(noteIds.size())) + utf8(" 个音符"),
            juce::dontSendNotification);
        // Switching a note back to a plain flag leaves the lane with nothing
        // to draw, so it steps back to the note tool rather than sitting empty.
        if (!enable && pianoRoll.currentTool() == PianoRollComponent::Tool::flagCurve)
        {
            pianoRoll.setTool(PianoRollComponent::Tool::note);
            setToolButton(noteEditButton);
        }
        refreshSelectedNoteParameter();
    };
    flagEnvelopeButton.setButtonText(utf8("flag 包络"));
    flagEnvelopeButton.setTooltip(utf8("在底部通道里画 g 的渐变曲线；先对该音符开启线性 flag"
                                        "（普通 UTAU、界•UTAU 与谋•UTAU 模式）"));
    flagEnvelopeButton.setEnabled(false);
    flagEnvelopeButton.onClick = [this]
    {
        if (pianoRoll.diffSingerFlagContext && envelopeLane != EnvelopeLane::flagCurve)
        { showDiffSingerParameterLane(); return; }
        setEnvelopeLane(nextEnvelopeLane(envelopeLane, EnvelopeLane::flagCurve));
    };
    noteAliasLabel.setText(utf8("音符发音/别名"), juce::dontSendNotification);
    noteConsonantVelocityLabel.setText(strings.text("editor.attackSpeed"), juce::dontSendNotification);
    const auto noteVelocityHelp = strings.text("native.velocityHelp");
    noteConsonantVelocityLabel.setTooltip(noteVelocityHelp);
    noteConsonantVelocityEditor.setTooltip(noteVelocityHelp);
    noteConsonantVelocityEditor.setTextToShowWhenEmpty({}, Palette::textMuted);
    noteFlagsLabel.setText("Flags", juce::dontSendNotification);
    noteFlagsEditor.setTextToShowWhenEmpty({}, Palette::textMuted);
    refreshSelectedNoteParameter();
}

void MainComponent::refreshTrackPitchItems(const TrackData* track)
{
    const auto type=track?effectiveTrackType(*track):TrackType::hachi;
    const auto previous=pitchAlgorithm.getSelectedId();pitchAlgorithm.clear(juce::dontSendNotification);
    if(type==TrackType::hachi)
    {
        fbfq::updateChoices(pitchAlgorithm, strings);
        pitchAlgorithm.addItem("nsf-hifigan", 2);
        pitchAlgorithm.addItem("WORLD", 3);
        pitchAlgorithm.addItem("PSOLA", psolaItem);
        pitchAlgorithm.addItem(strings.text("algo.pitch.speech"), speechItem);
        for(auto& c:nativeWcsChoices)if(visibleWcs(c.algorithm))pitchAlgorithm.addItem(c.label,c.id);
    }
    else if(type==TrackType::utau)
    {pitchAlgorithm.addItem("UTAU",7);pitchAlgorithm.addItem(utf8("界•UTAU"),8);pitchAlgorithm.addItem(utf8("谋•UTAU"),9);}
    else pitchAlgorithm.addItem("DiffSinger",10);
    if(pitchAlgorithm.indexOfItemId(previous)>=0)pitchAlgorithm.setSelectedId(previous,juce::dontSendNotification);
}

void MainComponent::configureNativeTools()
{
    using T=PianoRollComponent::Tool;
    toolPalette.dismiss();
    for(int i=0;i<6;++i){auto& b=toolBanks[i];b.choices.clear();b.setComponentID("tools.f"+juce::String(i+1));
        b.open=[this,i]{toolPalette.setBounds(getLocalBounds());toolPalette.show(toolBanks[i]);};
        b.onClick=[this,i]{toolBanks[i].invoke(toolBanks[i].current);};
        b.afterSelection=[this]{if(isShowing()){if(spliceView&&spliceEditor)spliceEditor->grabKeyboardFocus();else if(pianoRoll.isShowing())pianoRoll.grabKeyboardFocus();}};
        b.dragMenu=[this,i](auto point,bool release){if(toolPalette.owner==&toolBanks[i])toolPalette.pointer(toolPalette.getLocalPoint(nullptr,point),release);};
    }
    auto add=[&](int i,const char* icon,const char* title,const char* key,std::function<void()> f,std::function<bool()> allowed={}){
        toolBanks[i].choices.push_back({juce::String("icon.")+icon,strings.text(title)+key,std::move(f),std::move(allowed)});
    };
    auto activate=[this](T t){closeEnvelopeLanes();pianoRoll.setTool(t);};
    add(0,"pointer","tool.main","  F1",[this]{noteEditButton.onClick();});
    add(0,"draw","tool.draw","",[this]{drawButton.onClick();},[this]{return pitchAlgorithm.getSelectedId()!=speechItem&&!spliceView&&drawButton.isEnabled();});
    add(0,"line","tool.line","",[this]{lineButton.onClick();},[this]{return pitchAlgorithm.getSelectedId()!=speechItem&&!spliceView&&lineButton.isEnabled();});
    add(0,"points","tool.points","",[this]{pointButton.onClick();},[this]{return pitchAlgorithm.getSelectedId()!=speechItem&&!spliceView&&pointButton.isEnabled();});
    toolBanks[0].secondary=[this](auto pos){if(!spliceView&&toolBanks[0].current==1)showDrawSettingsMenu(pos);
        else if(!spliceView&&toolBanks[0].current==3)showPitchPointModeMenu(pos);else toolBanks[0].open();};
    const auto tuning = [this]{return pitchAlgorithm.getSelectedId() != speechItem;};
    add(1,"pitch","param.pitch","  F2",[activate]{activate(T::pitchCentre);},tuning);
    add(1,"mod","native.modulation.label","  F2 × 2",[activate]{activate(T::modulation);},tuning);
    add(1,"drift","param.drift","  F2 × 3",[activate]{activate(T::drift);},tuning);
    add(2,"formant","param.formant","  F3",[activate]{activate(T::formant);},tuning);
    add(3,"amplitude","view.gainShape","  F4",[this]{setEnvelopeLane(nextEnvelopeLane(envelopeLane, EnvelopeLane::amplitude));});
    const auto parameter=[this](int index,ParameterMode mode){
        closeEnvelopeLanes();pianoRoll.setTool(T::note);expressionSlot=index;parameterMode=mode;
        refreshSelectedNoteParameter();reflectNativeTools();
    };
    add(3,"volume","param.volume","",[parameter]{parameter(1,ParameterMode::volume);});
    add(3,"breath","param.breath","",[parameter]{parameter(2,ParameterMode::breath);},tuning);
    add(3,"tension","param.tension","",[parameter]{parameter(3,ParameterMode::tension);},tuning);
    const auto timing=[this]{return !spliceView&&timeHandleButton.isEnabled();};
    add(4,"time","timing.tool","  F5",[activate]{activate(T::timing);},timing);
    add(4,"handle","timing.handles","  F5 × 2",[this,activate]{activate(T::timeHandle);showStatusText(strings.text("timing.help"));},timing);
    add(4,"attack","timing.attack","  F5 × 3",[this,activate]{activate(T::attackTiming);showStatusText(strings.text("timing.attackHelp"));},timing);
    add(4,"trim","tool.trimShort","",[this]{trimButton.onClick();},[this]{return !spliceView&&trimButton.isEnabled();});
    add(5,"separation","melodyne.noteSeparationTool","  F6",[this]{separationButton.onClick();},[this]{return separationButton.isEnabled();});
    add(5,"separationType","melodyne.separationTypeTool","  F6 × 2",[this]{separationTypeButton.onClick();},[this]{return separationTypeButton.isEnabled();});
    add(5,"connect","tool.connect","",[this]{connectButton.onClick();reflectNativeTools();},[this]{return connectButton.isEnabled();});
    for(auto& b:toolBanks)b.select(b.current);
    reflectNativeTools();
}

void MainComponent::reflectNativeTools()
{
    using T=PianoRollComponent::Tool;
    const bool setting=pianoRoll.registrationViewActive()||sourceEditActive;
    tuneViewButton.setToggleState(!spliceView&&!setting,juce::dontSendNotification);
    spliceViewButton.setToggleState(spliceView,juce::dontSendNotification);
    wrenchButton.setToggleState(setting,juce::dontSendNotification);
    if(toolBanks.front().choices.empty())return;
    const T tool=spliceView&&spliceEditor?(spliceEditor->splitting()?T::noteSeparation:spliceEditor->changingSeparation()?T::noteSeparationType:T::note):pianoRoll.currentTool();
    int active=0,slot=0;
    switch(tool){
        case T::draw:slot=1;break;case T::line:slot=2;break;case T::points:slot=3;break;
        case T::pitchCentre:active=1;break;case T::modulation:active=1;slot=1;break;case T::drift:active=1;slot=2;break;
        case T::formant:active=2;break;case T::amplitude:active=3;break;
        case T::timing:active=4;break;case T::timeHandle:active=4;slot=1;break;case T::attackTiming:active=4;slot=2;break;
        case T::trim:active=4;slot=3;break;case T::noteSeparation:active=5;break;case T::noteSeparationType:active=5;slot=1;break;
        case T::connect:active=5;slot=2;break;case T::note:if(!spliceView&&expressionSlot){active=3;slot=expressionSlot;}break;
        default:active=-1;break;
    }
    for(int i=0;i<6;++i){auto& b=toolBanks[i];
        if(i==active)b.select(slot);
        else if(!b.enabledAt(b.current)){
            b.select(0);for(int j=0;j<int(b.choices.size());++j)if(b.enabledAt(j)){b.select(j);break;}
        }
        b.setEnabled(!setting&&(spliceView?(i==0||i==5):projectedTrackEditable)&&
            std::any_of(b.choices.begin(),b.choices.end(),[](const auto& c){return !c.allowed||c.allowed();}));
        const bool openLane = i == 3 && b.current == 0 && !spliceView && pianoRoll.amplitudeLaneVisible();
        b.setToggleState((i==active || openLane) && b.isEnabled(),juce::dontSendNotification);
    }
}

void MainComponent::syncSpliceToolbar()
{
    if(!spliceView||!spliceEditor)return;
    const auto update=[&](juce::Component* c)
    {
        if(c==&trackEditingHeading||c==&tuneViewButton||c==&spliceViewButton||c==&wrenchButton||dynamic_cast<EditorToolBank*>(c))return;
        tuningToolbarEnabled.try_emplace(c,c->isEnabled());
        const bool separator=c==&separationButton||c==&separationTypeButton;
        c->setEnabled(c==&noteEditButton||(separator&&spliceEditor->canSeparate())
            ||(c==&connectButton&&spliceEditor->canConnectSelection()));
    };
    for(auto* c:placedEditBarComponents)update(c);
    for(auto* c:std::initializer_list<juce::Component*>{&noteEditButton,&drawButton,&lineButton,&pointButton,&trimButton,&connectButton,&separationButton,&separationTypeButton,&timeHandleButton})update(c);
    for(auto* c:overflowComponents)update(c);
    update(&moreActionsButton);
    setToolButton(spliceEditor->splitting()?separationButton:spliceEditor->changingSeparation()?separationTypeButton:noteEditButton);
}

void MainComponent::setSpliceView(bool enable)
{
    if(enable==spliceView)return;
    if(enable&&(sourceEditActive||pianoRoll.registrationViewActive()))
    {showStatusText(strings.text("splice.choose"));return;}
    project.dispatchPendingMessages();
    const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
    if(enable)
    {
        const auto previousSelection=pianoRoll.selectedNoteIds();
        pianoRoll.cancelPendingEditingForTrackChange();closeEnvelopeLanes();stopSourcePreview();
        if(!spliceEditor)
        {
            spliceEditor=std::make_unique<SpliceEditor>(project,audio,strings);addChildComponent(*spliceEditor);
            spliceEditor->canEdit=[this]{return !exportBlocksProjectEdits()&&!mcpExportInProgress()&&!communityDatasetImportBlocksProjectEdits();};
            spliceEditor->onStatus=[this](const auto& msg){showStatusText(msg);};
            spliceEditor->onModeChanged=[this]{syncSpliceToolbar();};
            spliceEditor->onCopyAudioNotes=pianoRoll.onCopyAudioNotes;
            spliceEditor->onCutAudioNotes=pianoRoll.onCutAudioNotes;
            spliceEditor->onPasteAudioNotes=pianoRoll.onPasteAudioNotes;
            spliceEditor->canPasteAudioNotes=pianoRoll.canPasteAudioNotes;
            spliceEditor->onSelection=[this](const auto& lane,const auto& ids){
                if(!spliceView||lane!=selectedTrackId||closingUI)return;
                // Hidden tuning view mirrors the active editor without seeking
                // the transport, refocusing a clip or starting a second edit.
                pianoRoll.setSelectedNoteIds(ids,false);
                selectedNoteId=ids.empty()?juce::String{}:ids.front();
                timeline.setNativeFocusedNote(selectedNoteId);
            };
            auto& picker=spliceEditor->envelopePicker();
            spliceEditor->readEnvelope=[this](const auto& id,auto rev,auto doc){
                if(doc!=project.documentIdentity()||rev!=pianoRoll.displayedRevision())return std::vector<AmplitudeEnvelopePoint>{};
                return pianoRoll.displayedNoteEnvelope(id);
            };
            picker.setTextWhenNothingSelected(envelopePresetMenu.getTextWhenNothingSelected());
            picker.setTooltip(envelopePresetMenu.getTooltip());
            const auto& choices=PianoRollComponent::envelopePresets();
            for(size_t i=0;i<choices.size();++i)picker.getRootMenu()->addCustomItem(int(i)+1,
                std::make_unique<EnvelopePresetMenuItem>(choices[i]),nullptr,I18n::uiText(choices[i].name.toRawUTF8()));
            spliceEditor->onPreset=[this](int index,const auto& ids,const auto& lane,auto rev,auto doc){
                const auto& items=PianoRollComponent::envelopePresets();
                if(!spliceView||selectedTrackId!=lane||index<0||size_t(index)>=items.size())return 0;
                return pianoRoll.applyEnvelopePresetToSelection(items[size_t(index)],ids,lane,rev,doc);
            };
        }
        spliceEditor->showTrack(selectedTrackId,pianoRoll.secondsForPixel(pianoViewport.getViewPositionX()+58),selectedNoteId);
        spliceEditor->selectFromTuning(previousSelection);
    }
    else if(spliceEditor)
    {
        if(projectedTrackEditable&&displayedTrackType==TrackType::hachi)pianoRoll.setSelectedNoteIds(spliceEditor->selectedNotes());
        pianoViewport.setViewPosition(std::max(0,pianoRoll.pixelForSeconds(spliceEditor->leftTime())-58),pianoViewport.getViewPositionY());
        lastPianoX=pianoViewport.getViewPositionX();lastTimelineX=timelineViewport.getViewPositionX();
    }
    spliceView=enable;
    if(enable)
    {
        const auto t=pianoRoll.currentTool();
        spliceEditor->selectTool(t==PianoRollComponent::Tool::noteSeparation,t==PianoRollComponent::Tool::noteSeparationType);
        resized();
    }
    else
    {
        for(const auto& [c,v]:tuningToolbarEnabled)c->setEnabled(v);
        tuningToolbarEnabled.clear();
        refreshProjectControls();
        if(pianoRoll.separationToolsAvailable()&&(spliceEditor->splitting()||spliceEditor->changingSeparation()))
            pianoRoll.setTool(spliceEditor->splitting()?PianoRollComponent::Tool::noteSeparation:PianoRollComponent::Tool::noteSeparationType);
        else if(pianoRoll.currentTool()==PianoRollComponent::Tool::noteSeparation||pianoRoll.currentTool()==PianoRollComponent::Tool::noteSeparationType)
            pianoRoll.setTool(PianoRollComponent::Tool::note);
        syncToolButtonsToRoll();
    }
    if(isShowing()){if(enable)spliceEditor->grabKeyboardFocus();else pianoRoll.grabKeyboardFocus();}
    repaint();
}

void MainComponent::refreshTrackEditingInterface(const TrackData* track)
{
    const auto id=track?track->id:juce::String{};const auto type=track?effectiveTrackType(*track):TrackType::hachi;
    if(trackInterfaceOwner!=id||displayedTrackType!=type)
    {
        expressionSlot=0;
        std::vector<juce::String> keep;
        if(track)
        {
            // Preserve the FOCUSED note first: pianoRoll.selectedNoteIds() is an
            // unordered_set, so taking its front as the new focus silently jumped
            // the user's selection to an arbitrary member on every track-owner
            // refresh.
            const auto stillThere=[&](const juce::String& id)
            {
                for(const auto& clip:track->clips)
                {
                    for(const auto& n:clip.notes)if(n.id==id)return true;
                    for(const auto& part:clip.parts)for(const auto& n:part.notes)if(n.id==id)return true;
                }
                return false;
            };
            if(selectedNoteId.isNotEmpty()&&stillThere(selectedNoteId))keep.push_back(selectedNoteId);
            for(const auto& selected:pianoRoll.selectedNoteIds())
                if(selected!=selectedNoteId&&stillThere(selected))keep.push_back(selected);
        }
        finishMaterialPronunciationInput(true); // discard UI query only, never a model action
        pianoRoll.cancelPendingEditingForTrackChange();
        sourceEditActive=false;pianoRoll.setSourceEditMode(false);audio.clearAuditionFile();
        closeEnvelopeLanes();pianoRoll.setShowEnvelope(false);
        noteFlagsDirty=false;noteConsonantVelocityDirty=false;
        if(track)
        {
            if(std::none_of(track->clips.begin(),track->clips.end(),[&](const auto& c){return c.id==selectedClipId;}))selectedClipId.clear();
            bool ownsNote=false;for(const auto& c:track->clips)for(const auto& n:c.notes)ownsNote|=n.id==selectedNoteId;
            if(!ownsNote)selectedNoteId.clear();
        }
        else{selectedClipId.clear();selectedNoteId.clear();}
        pianoRoll.setSelectedNoteIds(keep);trackInterfaceOwner=id;displayedTrackType=type;
        applyViewOptions();
        if(spliceView&&spliceEditor){
            const auto focus=selectedNoteId;
            spliceEditor->showTrack(id,0.,focus);spliceEditor->selectFromTuning(keep);
        }
        menuItemsChanged(); // Track semantics, not a possibly stale algorithm picker.
    }
    projectedTrackEditable = track && track->compose && !track->accompaniment && !track->scoreReferenceOnly
        && (!track->referenceOnly || trackShowsAllNativeRegions(*track));
    if (track && trackIsSpeech(*track))
    {
        if (!PianoRollComponent::allowsSpeechTool(pianoRoll.currentTool()))
            pianoRoll.setTool(PianoRollComponent::Tool::note);
        if (expressionSlot > 1) { expressionSlot=0; parameterMode=ParameterMode::volume; }
    }
    drawNoteButton.setEnabled(track && trackAllowsUtauNoteDrawing(*track));
    if (!drawNoteButton.isEnabled() && pianoRoll.currentTool() == PianoRollComponent::Tool::drawNote)
        pianoRoll.setTool(PianoRollComponent::Tool::note);
    const bool supportsFlag=track&&(trackTakesFlagCurves(*track)||type==TrackType::diffSinger);
    laneTabs.setEnabled(!sourceEditActive);
    laneTabs.setAvailable(projectedTrackEditable,projectedTrackEditable&&supportsFlag);
    if(!projectedTrackEditable||(!supportsFlag&&envelopeLane==EnvelopeLane::flagCurve)){
        closeEnvelopeLanes();
        if(!sourceEditActive&&!spliceView&&!pianoRoll.registrationViewActive()&&
            (pianoRoll.currentTool()==PianoRollComponent::Tool::flagCurve||pianoRoll.currentTool()==PianoRollComponent::Tool::amplitude))
            pianoRoll.setTool(PianoRollComponent::Tool::note);
    }
    const auto title=type==TrackType::hachi?juce::String("HachiShifter"):type==TrackType::utau?juce::String("UTAU"):juce::String("DiffSinger");
    trackEditingHeading.setText(title+(track?" | "+track->name:juce::String{}),juce::dontSendNotification);
    diffSingerContextLabel.setText(track?(strings.text("Language: "))+track->diffSingerLanguage+(strings.text("  Speaker: "))
        +(track->diffSingerSpeaker.isEmpty()?juce::String("default"):track->diffSingerSpeaker):juce::String{},juce::dontSendNotification);
    diffSingerModelButton.setButtonText(strings.text("Choose model"));diffSingerTimingButton.setButtonText(strings.text("Phoneme timing"));
    diffSingerPronunciationButton.setButtonText(strings.text("Pronunciation"));diffSingerPitchButton.setButtonText(strings.text("Generate pitch"));
    diffSingerParametersButton.setButtonText(strings.text("Variance parameters"));diffSingerSettingsButton.setButtonText(strings.text("Language / speaker"));
    const bool ds=projectedTrackEditable&&type==TrackType::diffSinger;
    for(auto* c:{static_cast<juce::Component*>(&diffSingerContextLabel),static_cast<juce::Component*>(&diffSingerModelButton),static_cast<juce::Component*>(&diffSingerTimingButton),
        static_cast<juce::Component*>(&diffSingerPronunciationButton),static_cast<juce::Component*>(&diffSingerPitchButton),static_cast<juce::Component*>(&diffSingerParametersButton),static_cast<juce::Component*>(&diffSingerSettingsButton)})c->setVisible(ds);
    refreshTrackPitchItems(track);
}

void MainComponent::refreshProjectControls(const ProjectData* reuseSnapshot)
{
    const auto tracePath = juce::SystemStats::getEnvironmentVariable("HACHI_UI_CHANGE_TRACE", {});
    const auto begin = tracePath.isNotEmpty() ? juce::Time::getMillisecondCounterHiRes() : 0.;
    juce::String controlTrace;
    const auto mark = [&](const char* phase)
    {
        if (tracePath.isNotEmpty())
            controlTrace += juce::String("Controls ") + phase + " ms="
                + juce::String(juce::Time::getMillisecondCounterHiRes() - begin, 3) + "\n";
    };
    // Which track is in hand decides whether a material track is heard, and
    // the engine only re-reads that while syncing.
    if (auditionTrackAtLastSync != selectedTrackId)
    {
        syncAudio(project.snapshot());
    }

    mark("audition sync");
    // The caller may already hold a snapshot for this same notification; taking
    // a second whole-project copy here was pure waste (the parameter existed but
    // the definition ignored it). Copy only when the caller did not supply one.
    const ProjectData ownedSnapshot = reuseSnapshot == nullptr ? project.snapshot() : ProjectData{};
    const auto& data = reuseSnapshot != nullptr ? *reuseSnapshot : ownedSnapshot;
    mark("snapshot");

    const auto overlapTrack=std::find_if(data.tracks.begin(),data.tracks.end(),[&](const auto& t){return t.id==selectedTrackId;});
    nativeAudioOverlapButton.setVisible(overlapTrack!=data.tracks.end()&&trackShowsAllNativeRegions(*overlapTrack)&&!sourceEditActive);
    nativeVibratoButton.setVisible(nativeAudioOverlapButton.isVisible() && !trackIsSpeech(*overlapTrack));
    nsfPitchTransitionsButton.setVisible(overlapTrack!=data.tracks.end()
        && trackShowsAllNativeRegions(*overlapTrack) && overlapTrack->pitchAlgorithm==PitchAlgorithm::nsfHifigan
        && !sourceEditActive);
    nsfPitchTransitionsButton.setToggleState(overlapTrack!=data.tracks.end() && overlapTrack->nsfSmoothPitchTransitions,juce::dontSendNotification);
    nsfNoiseProtectionButton.setVisible(nsfPitchTransitionsButton.isVisible());
    nsfNoiseProtectionButton.setToggleState(overlapTrack!=data.tracks.end() && overlapTrack->nsfNoiseProtection,juce::dontSendNotification);
    nsfHnsepButton.setVisible(nsfPitchTransitionsButton.isVisible());
    nsfHnsepButton.setToggleState(overlapTrack!=data.tracks.end() && overlapTrack->nsfHnsepEnabled,juce::dontSendNotification);
    // The two per-track switches the header draws as "A" and "N", with the
    // label the letters never had.  HACHI_UI_TRACK_SETTINGS_TOGGLES=0 leaves
    // them out of the dock, which leaves the header squares as the only entry.
    const auto showTrackSwitches = trackSettingsTogglesEnabled()
        && overlapTrack != data.tracks.end() && !overlapTrack->scoreReferenceOnly
        && !sourceEditActive;
    trackSmoothOverlapsToggle.setVisible(showTrackSwitches);
    trackMatchLevelToggle.setVisible(showTrackSwitches && !overlapTrack->accompaniment);
    trackSmoothOverlapsToggle.setToggleState(showTrackSwitches && overlapTrack->smoothOverlaps,
                                             juce::dontSendNotification);
    trackMatchLevelToggle.setToggleState(showTrackSwitches && !overlapTrack->accompaniment
                                             && overlapTrack->normalizeVolume,
                                         juce::dontSendNotification);
    if (trackSettingsVisible) layoutTrackSettingsPanel();
    trimButton.setEnabled(overlapTrack!=data.tracks.end()&&trackShowsAllNativeRegions(*overlapTrack)&&!sourceEditActive);
    timeHandleButton.setEnabled(trimButton.isEnabled()&&!spliceView&&!pianoRoll.registrationViewActive());
    if(!timeHandleButton.isEnabled()&&(pianoRoll.currentTool()==PianoRollComponent::Tool::timeHandle||pianoRoll.currentTool()==PianoRollComponent::Tool::timing||pianoRoll.currentTool()==PianoRollComponent::Tool::attackTiming))pianoRoll.setTool(PianoRollComponent::Tool::note);
    const bool separationEnabled = pianoRoll.separationToolsAvailable();
    separationButton.setEnabled(separationEnabled);
    separationTypeButton.setEnabled(separationEnabled);
    syncToolButtonsToRoll();

    if (!spliceView&&!trimButton.isEnabled() && pianoRoll.currentTool() == PianoRollComponent::Tool::trim)
    {
        pianoRoll.setTool(PianoRollComponent::Tool::note); setToolButton(noteEditButton);
    }
    nativeAudioOverlapButton.setToggleState(overlapTrack!=data.tracks.end()&&overlapTrack->allowNativeAudioOverlap,juce::dontSendNotification);
    bpmEditor.setText(juce::String(data.bpm, std::abs(data.bpm - std::floor(data.bpm)) < 1.0e-9 ? 0 : 2),
                      juce::dontSendNotification);
    beatsEditor.setText(juce::String(data.numerator), juce::dontSendNotification);
    gridSelector.setText(data.gridDivision, juce::dontSendNotification);
    stretchSelector.setSelectedId(juce::jlimit(2, 128, data.noteEditDivision),
                                  juce::dontSendNotification);
    scaleSelector.setText(data.baseScale, juce::dontSendNotification);
    auto selected = selectedTrackId.isNotEmpty()
        ? std::find_if(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track) { return track.id == selectedTrackId; })
        : data.tracks.end();
    if (selected == data.tracks.end())
        selected = std::find_if(data.tracks.begin(), data.tracks.end(),
                                [](const auto& track) { return track.compose; });
    refreshTrackEditingInterface(selected!=data.tracks.end()?&*selected:nullptr);
    legacyTrackKernel=selected!=data.tracks.end()&&trackShowsAllNativeRegions(*selected)&&legacyWcs(selected->pitchAlgorithm);
    pitchAlgorithm.setTextWhenNothingSelected(legacyTrackKernel?"WCSNDM":juce::String{});

    if (selected != data.tracks.end())
    {
        const auto pitchId = selected->accompaniment ? 0
            : effectiveTrackType(*selected)==TrackType::diffSinger ? 10
            : (selected->pitchAlgorithm == PitchAlgorithm::utau
                || (selected->pitchAlgorithm == PitchAlgorithm::nsfHifigan
                    && trackUsesVoicebankSynthesis(*selected)))
                ? utauModePickerItem(selected->utauMode)
            : pitchAlgorithmPickerItem(selected->pitchAlgorithm);
        const auto stretchId = selected->stretchAlgorithm == StretchAlgorithm::variableMelHop ? 2
            : selected->stretchAlgorithm == StretchAlgorithm::loop ? 3
            : selected->stretchAlgorithm == StretchAlgorithm::soundTouch ? 4
            : selected->stretchAlgorithm == StretchAlgorithm::wcsNonLoop ? 7
            : selected->stretchAlgorithm == StretchAlgorithm::hifiShifterMel ? 6
            : selected->stretchAlgorithm == StretchAlgorithm::nsfShiftThenSplice ? 5 : 1;

        pitchAlgorithm.setSelectedId(pitchAlgorithm.indexOfItemId(pitchId) >= 0 ? pitchId : 0,
                                     juce::dontSendNotification);
        // The engine can change without a track or editor-type change.
        pianoRoll.setShowPitchLine(viewOptions.pitchLine && (sourceEditActive || !trackIsSpeech(*selected)));

        const auto utauItem = trackUsesVoicebankSynthesis(*selected);
        if (pitchAlgorithm.getSelectedId() == 0 && utauAmplitudeEnvelopeActive)
        {
            closeEnvelopeLanes();
            pianoRoll.setTool(PianoRollComponent::Tool::note);
            setToolButton(noteEditButton);
        }
        else if (utauItem && volumeParamButton.getToggleState()
                 && !utauAmplitudeEnvelopeActive)
        {
            pianoRoll.setTool(PianoRollComponent::Tool::note);
            setToolButton(noteEditButton);
        }
        refreshStretchAlgorithmItems(stretchId);

        renderOrder.setSelectedId(
            renderOrderPickerItem(selected->renderOrder, selected->mergeContiguousSource),
            juce::dontSendNotification);

    }
    const auto accompaniment = selected != data.tracks.end() && selected->accompaniment;
    phonemizerButton.setVisible(selected != data.tracks.end() && selected->id == selectedTrackId
        && effectiveTrackType(*selected)==TrackType::utau && trackUsesVoicebankSynthesis(*selected) && selected->utauMode == UtauMode::classic
        && !trackIsDiffSinger(*selected) && !sourceEditActive);
    phonemizerButton.setButtonText(strings.text("phonemizer.choose") + ": "
        + strings.text(selected != data.tracks.end() && selected->chineseCvvc
            ? "phonemizer.zhCvvc" : "phonemizer.manualShort"));
    phonemizerButton.setTooltip(strings.text("phonemizer.toolbarHelp"));
    const bool utauControlsAvailable=selected!=data.tracks.end()&&selected->id==selectedTrackId&&!selected->accompaniment
        &&effectiveTrackType(*selected)==TrackType::utau&&!sourceEditActive&&!spliceView;
    const bool canEditUtau = utauControlsAvailable && canChangeEditor(*selected);
    const auto bankName = utauControlsAvailable ? selected->voicebankDirectory.getFileName() : juce::String{};
    utauVoicebankHeading.setButtonText(bankName.isEmpty() ? juce::String{} : "UTAU | "+bankName);
    utauVoicebankHeading.setEnabled(canEditUtau && bankName.isNotEmpty());
    utauVoicebankHeading.setTooltip(bankName.isEmpty() ? juce::String{}
        : strings.text(utf8("音源库设置 — ")) + selected->voicebankDirectory.getFullPathName());
    utauVoicebankButton.setButtonText(strings.text("utau.chooseVoicebank"));
    utauVoicebankButton.setEnabled(canEditUtau);
    auto bankHint = strings.text("utau.chooseVoicebankHint");
    if (utauControlsAvailable && selected->voicebankDirectory != juce::File{})
        bankHint += "\n" + selected->voicebankDirectory.getFullPathName();
    utauVoicebankButton.setTooltip(bankHint);
    pianoPreviewButton.setVisible(utauControlsAvailable);
    pianoPreviewButton.setEnabled(canEditUtau);
    pianoPreviewButton.setButtonText(strings.text("utau.pianoPreview"));
    pianoPreviewButton.setTooltip(strings.text("utau.pianoPreviewHelp"));
    pianoPreviewButton.setToggleState(utauControlsAvailable&&selected->utauPianoPreview,juce::dontSendNotification);
    const auto dsInterface=selected!=data.tracks.end()&&effectiveTrackType(*selected)==TrackType::diffSinger;
    pitchAlgorithm.setEnabled(!accompaniment&&!dsInterface);
    stretchAlgorithm.setEnabled(!accompaniment&&!dsInterface);
    renderOrder.setEnabled(!accompaniment&&!dsInterface);
    pianoRoll.setEnabled(!accompaniment);
    wrenchButton.setEnabled(!accompaniment);
    if (accompaniment)
    {
        if (sourceEditActive) setSourceEditMode(false);
        pitchAlgorithm.setText(strings.text("track.originalAudio"), juce::dontSendNotification);
        stretchAlgorithm.setSelectedId(0, juce::dontSendNotification);
        stretchAlgorithm.setText(strings.text("track.noProcessing"), juce::dontSendNotification);
    }

    mark("toolbar");
    refreshSelectedNoteParameter();
    mark("inspector");
    refreshSpliceButton();
    mark("splice");
    resized();
    mark("resize");
    if (tracePath.isNotEmpty()) juce::File(tracePath).appendText(controlTrace);
}

bool MainComponent::selectedTrackIsUtau() const
{
    // The picker and the track itself both: every UTAU mode shows in the
    // picker, and the track is what the conversion is going to change.
    if (!isUtauAlgorithmSelected()) return false;
    const auto data = project.snapshot();
    return std::any_of(data.tracks.begin(), data.tracks.end(), [this](const auto& track)
    {
        return track.id == selectedTrackId && trackUsesVoicebankSynthesis(track);
    });
}

std::optional<bool> MainComponent::diagnosticEditMenuItemEnabled(int itemId)
{
    auto menu = getMenuForIndex(1, {});
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().itemID == itemId) return item.getItem().isEnabled;
    return std::nullopt;
}

void MainComponent::diagnosticChooseMenuItem(int itemId)
{
    menuItemSelected(itemId, 1);
}

void MainComponent::diagnosticSelectTrack(const juce::String& trackId)
{
    if (trackList.onTrackSelected) trackList.onTrackSelected(trackId);
}

bool MainComponent::isUtauAlgorithmSelected() const
{
    // Every UTAU mode, not just the two that existed first: the whole UTAU
    // toolbar hangs off this, so a mode left out of it comes up wearing the
    // generic parameter set instead.
    if (utauModeForPickerItem(pitchAlgorithm.getSelectedId()).has_value()) return true;
    if (!nsfPickerItem(pitchAlgorithm.getSelectedId())) return false;
    const auto data = project.snapshot();
    return std::any_of(data.tracks.begin(), data.tracks.end(), [this](const auto& track)
    { return track.id == selectedTrackId && trackUsesVoicebankSynthesis(track); });
}

void MainComponent::refreshSelectedNoteParameter()
{

    nativeVibratoButton.setEnabled(pianoRoll.canEditSelectedNativeVibrato());

    const auto diffSinger = refreshDiffSingerFlagContext();

    NoteData selected;
    auto found = false;
    // Only the selected notes and one track fact are needed here; reading them
    // by id avoids deep-copying every note of the project on each refresh.
    const auto selectedIds = pianoRoll.selectedNoteIds();
    const auto selectionFacts = project.selectedNoteFacts(selectedIds, selectedNoteId);
    const auto& selectedNotes = selectionFacts.notes;
    wcsToneButton.setEnabled(!spliceView&&!sourceEditActive&&std::any_of(selectedNotes.begin(),selectedNotes.end(),[](const auto& n){return !n.nativeUnpitched;}));
    const auto& selectedNoteConsonantVelocities = selectionFacts.effectiveConsonantVelocities;
    // Whether every selected note is on a track that can carry a 线性flag.
    auto flagCurvesOnSelection = selectionFacts.allTracksTakeFlagCurves;
    if (selectionFacts.foundCurrent) { selected = selectionFacts.current; found = true; }

    if (!found && !selectedNotes.empty())
    {
        selected = selectedNotes.front();
        found = true;
    }
    for (int i = 0; i < smoothSlider.getNumChildComponents(); ++i)
        if (auto* label = dynamic_cast<juce::Label*>(smoothSlider.getChildComponent(i))) label->addListener(this);
    updatingSmoothSlider = true;
    double value = 0.0;
    modulationSelectionMixed = false;
    smoothSlider.setTooltip({});
    if (parameterMode == ParameterMode::pitchSmooth)
    {
        smoothCaption.setText(strings.text("native.modulation.label"), juce::dontSendNotification);
        // Mod100 keeps the take's fast expression only. The remaining modulation
        // factor is the retained amplitude of that fast component; 100% preserves
        // it, 0% removes it, and values above 100% are clamped to the take's own
        // range (never amplified beyond what the source measured).
        // 0..200% matches the model's own 0..2.0 factor clamp; a 100% ceiling made
        // imported emphasis above the take's own amplitude unreachable.
        smoothSlider.setRange(0.0, 200.0, 1.0);
        smoothSlider.setTextValueSuffix("%");
        value = static_cast<double>(selected.modulation) * 100.0;
        modulationSelectionMixed = std::any_of(selectedNotes.begin(), selectedNotes.end(),
            [&](const auto& note) { return std::abs(note.modulation - selected.modulation) > 1.0e-6f; });
        // JUCE appends the suffix outside textFromValueFunction. A mixed
        // value is an em dash, not a fabricated percentage (nor "—%").
        smoothSlider.setTextValueSuffix(modulationSelectionMixed ? "" : "%");
        smoothSlider.setTooltip(strings.text(modulationSelectionMixed
            ? "native.modulation.mixed" : "native.modulation.help"));
    }
    else if (parameterMode == ParameterMode::pitchDrift)
    {
        smoothCaption.setText(strings.text("editor.drift"), juce::dontSendNotification);
        // Melodyne stores the remaining drift factor.  Present the familiar
        // correction amount: 100% removes drift, 0% preserves it, while a
        // negative value retains imported emphasis factors above 1.0.
        smoothSlider.setRange(-100.0, 100.0, 1.0);
        smoothSlider.setTextValueSuffix("%");
        value = (1.0 - static_cast<double>(selected.drift)) * 100.0;
    }
    else if (parameterMode == ParameterMode::attackSpeed)
    {
        smoothCaption.setText(strings.text("editor.attackSpeed"), juce::dontSendNotification);
        if(timeHandleButton.isEnabled()){
            value=selectedNoteConsonantVelocities.empty()?100:selectedNoteConsonantVelocities.front();
            smoothSlider.setRange(std::min(0.,value),std::max(200.,value),1.);smoothSlider.setTextValueSuffix("");
        }else{
            smoothSlider.setRange(5.0, 2000.0, 1.0);smoothSlider.setTextValueSuffix("%");
            value = static_cast<double>(selected.attackSpeed) * 100.0;
        }
    }
    else if (parameterMode == ParameterMode::breath)
    {
        smoothCaption.setText(strings.text("param.breath"), juce::dontSendNotification);
        smoothSlider.setRange(0.0, 100.0, 1.0);
        smoothSlider.setTextValueSuffix("%");
        value = static_cast<double>(selected.breath) * 100.0;
    }
    else if (parameterMode == ParameterMode::tension)
    {
        smoothCaption.setText(strings.text("param.tension"), juce::dontSendNotification);
        smoothSlider.setRange(-100.0, 100.0, 1.0);
        smoothSlider.setTextValueSuffix("%");
        value = static_cast<double>(selected.tension) * 100.0;
    }
    else if (parameterMode == ParameterMode::formant)
    {
        smoothCaption.setText(strings.text("param.formant"), juce::dontSendNotification);
        smoothSlider.setRange(-12.0, 12.0, 0.1);
        smoothSlider.setTextValueSuffix(" st");
        value = selected.formantSemitones;
    }
    else
    {
        smoothCaption.setText(strings.text("param.volume"), juce::dontSendNotification);
        smoothSlider.setRange(-60.0, 12.0, 0.1);
        smoothSlider.setTextValueSuffix(" dB");
        value = selected.gain > 1.0e-6f ? 20.0 * std::log10(selected.gain) : -60.0;
    }
    if (!smoothSliderDragging) smoothSlider.setValue(value, juce::dontSendNotification);
    else if (smoothGestureChanged) modulationSelectionMixed = false;
    if (parameterMode == ParameterMode::pitchSmooth)
        smoothSlider.setTextValueSuffix(modulationSelectionMixed ? "" : "%");
    smoothSlider.updateText();
    updatingSmoothSlider = false;
    auto parameterEditable = found;
    if (parameterMode == ParameterMode::pitchSmooth)
    {
        juce::String reason;
        parameterEditable = project.canSetNotesModulation(selectedIds, reason);
        if (!parameterEditable)
            smoothSlider.setTooltip(strings.text("native.modulation.unavailable")
                + (reason.isEmpty() ? juce::String{} : "\n" + reason));
    }
    else if (parameterMode == ParameterMode::pitchDrift)
    {
        juce::String reason;
        parameterEditable = project.canSetNotesDrift(selectedIds, reason);
        if (!parameterEditable)
            smoothSlider.setTooltip(strings.text("native.modulation.unavailable")
                + (reason.isEmpty() ? juce::String{} : "\n" + reason));
    }
    smoothSlider.setEnabled(parameterEditable);
    // Permanent drift control mirrors the selected notes even while the mode
    // slider shows modulation; both read the same persisted factor.
    {
        updatingDriftSlider = true;
        driftCaption.setText(strings.text("param.drift"), juce::dontSendNotification);
        driftSelectionMixed = false;
        const auto driftValue = (1.0 - static_cast<double>(selected.drift)) * 100.0;
        driftSelectionMixed = std::any_of(selectedNotes.begin(), selectedNotes.end(),
            [&](const auto& note) { return std::abs(note.drift - selected.drift) > 1.0e-6f; });
        driftSlider.setTextValueSuffix(driftSelectionMixed ? "" : "%");
        if (!driftSliderDragging) driftSlider.setValue(driftValue, juce::dontSendNotification);
        driftSlider.updateText();
        updatingDriftSlider = false;
        juce::String driftReason;
        const auto driftEditable = found && project.canSetNotesDrift(selectedIds, driftReason);
        driftSlider.setEnabled(driftEditable);
        driftSlider.setScrollWheelEnabled(false);
        driftSlider.setTooltip(driftEditable ? strings.text("native.drift.help")
            : strings.text("native.modulation.unavailable")
                + (driftReason.isEmpty() ? juce::String{} : "\n" + driftReason));
        driftCaption.setEnabled(driftEditable);
    }

    // The value must be movable even while the project is playing: a pitch
    // modulation edit only rewrites one factor, it never retimes or re-renders.
    smoothSlider.setScrollWheelEnabled(false);
    const auto multipleNotes = selectedNotes.size() > 1;
    noteAliasEditor.setEnabled(found && !multipleNotes);
    noteConsonantVelocityEditor.setEnabled(!selectedNotes.empty() && !diffSinger);
    noteConsonantVelocitySlider.setEnabled(!selectedNotes.empty() && !diffSinger);
    noteConsonantVelocityEditor.setTooltip(diffSinger ? utf8("DS 使用音素时长编辑（Ctrl+G）；速度参数请使用 VELC 曲线") : juce::String{});
    noteFlagsEditor.setEnabled(!selectedNotes.empty() && !diffSinger);
    noteFlagsEditor.setTooltip(diffSinger ? utf8("点击 FLAG 编辑实参，在曲线通道切换实参 / 偏移") : juce::String{});
    // The switch follows the notes, and the lane opens only for notes that
    // have a curve to show.
    const auto anyFlagCurve = std::any_of(selectedNotes.begin(), selectedNotes.end(),
        [](const auto& note) { return note.utauFlagCurveEnabled; });
    const auto allFlagCurve = !selectedNotes.empty()
        && std::all_of(selectedNotes.begin(), selectedNotes.end(),
            [](const auto& note) { return note.utauFlagCurveEnabled; });
    // Ordinary UTAU, 界 and 谋 all use the same switch and curve lane.
    flagCurveButton.setEnabled(diffSinger || (!selectedNotes.empty() && flagCurvesOnSelection));
    flagCurveButton.setToggleState(diffSinger ? envelopeLane == EnvelopeLane::flagCurve : allFlagCurve, juce::dontSendNotification);
    flagEnvelopeButton.setEnabled(diffSinger || (anyFlagCurve && flagCurvesOnSelection));
    if (!noteAliasEditor.hasKeyboardFocus(false))
        noteAliasEditor.setText(multipleNotes ? juce::String::fromUTF8("×")
            : found ? selected.label : juce::String{}, false);
    if (!noteFlagsEditor.hasKeyboardFocus(false))
    {
        noteFlagsMixed = false;
        juce::String displayedFlags;
        if (!selectedNotes.empty())
        {
            displayedFlags = selectedNotes.front().utauFlags;
            noteFlagsMixed = std::any_of(std::next(selectedNotes.begin()), selectedNotes.end(),
                [&displayedFlags](const auto& note)
                {
                    return note.utauFlags != displayedFlags;
                });
            if (noteFlagsMixed) displayedFlags = "-";
        }
        noteFlagsDirty = false;
        noteFlagsEditor.setText(displayedFlags, false);
    }
    if (!noteConsonantVelocityEditor.hasKeyboardFocus(false))
    {
        noteConsonantVelocityMixed = false;
        juce::String displayedVelocity;
        if (!selectedNoteConsonantVelocities.empty())
        {
            const auto velocity = selectedNoteConsonantVelocities.front();
            noteConsonantVelocityMixed = std::any_of(
                std::next(selectedNoteConsonantVelocities.begin()),
                selectedNoteConsonantVelocities.end(),
                [velocity](const auto value)
                {
                    return value != velocity;
                });
            if (noteConsonantVelocityMixed)
                displayedVelocity = "-";
            else
                displayedVelocity = juce::String(velocity);
        }
        noteConsonantVelocityDirty = false;
        noteConsonantVelocityEditor.setText(displayedVelocity, false);
        updatingVelocitySlider = true;
        const double shown=displayedVelocity.getDoubleValue();
        noteConsonantVelocitySlider.setRange(timeHandleButton.isEnabled()?std::min(0.,shown):0.,timeHandleButton.isEnabled()?std::max(200.,shown):200.,1.);
        noteConsonantVelocitySlider.setValue(displayedVelocity.isEmpty() || displayedVelocity == "-"
            ? 100.0 : displayedVelocity.getDoubleValue(), juce::dontSendNotification);
        updatingVelocitySlider = false;
    }

    updatingRobustPitchCurve = true;
    robustPitchCurveButton.setToggleState(found && selected.robustPitchCurve,
                                           juce::dontSendNotification);
    updatingRobustPitchCurve = false;
    const auto showRobust = pitchAlgorithm.getSelectedId() == 1;
    const auto visibilityChanged = robustPitchCurveButton.isVisible() != showRobust;
    robustPitchCurveButton.setVisible(showRobust);
    robustPitchCurveButton.setEnabled(found && showRobust);
    if (visibilityChanged) resized();
    if(spliceView)syncSpliceToolbar();

}

void MainComponent::labelTextChanged(juce::Label* label)
{
    // Slider normally emits no value change when the user types the first
    // selected note's value into a mixed field. It is still an explicit request
    // to set ALL selected notes; merely focusing the em dash remains a no-op.
    if (!label || updatingSmoothSlider || smoothSliderDragging || !modulationSelectionMixed
        || parameterMode != ParameterMode::pitchSmooth || !smoothSlider.isEnabled()
        || label->getText().trim() == juce::String::fromUTF8("—")) return;
    const auto text = label->getText().trim();
    if (text.isEmpty() || text.retainCharacters("0123456789").isEmpty()) return;
    const auto value = smoothSlider.getValueFromText(text);
    modulationSelectionMixed = false;
    updatingSmoothSlider = true;
    smoothSlider.setValue(value, juce::dontSendNotification);
    smoothSlider.setTextValueSuffix("%");
    smoothSlider.updateText();
    updatingSmoothSlider = false;
    applySelectedNoteParameter();
}

void MainComponent::applySelectedNoteParameter()
{
    const auto value = smoothSlider.getValue();
    if (parameterMode == ParameterMode::pitchSmooth)
    {
        juce::String error;
        const auto revision = smoothGestureNoteIds.empty() ? project.revisionNumber() : smoothGestureRevision;
        const auto ids = smoothGestureNoteIds.empty() ? pianoRoll.selectedNoteIds() : smoothGestureNoteIds;
        if (!project.setNotesModulation(ids, static_cast<float>(value / 100.0), revision, error))
            showStatusText(strings.text("native.modulation.unavailable")
                + (error.isEmpty() ? juce::String{} : "\n" + error), 6000);
    }
    else if (parameterMode == ParameterMode::pitchDrift)
    {
        // Same multi-note policy and one-undo commit as modulation: a whole
        // phrase must be retimed in one gesture, and a mixed selection adjusts
        // its editable members instead of being rejected.
        juce::String error;
        const auto revision = smoothGestureNoteIds.empty() ? project.revisionNumber() : smoothGestureRevision;
        const auto ids = smoothGestureNoteIds.empty() ? pianoRoll.selectedNoteIds() : smoothGestureNoteIds;
        if (!project.setNotesDrift(ids, 1.0f - static_cast<float>(value / 100.0), revision, error))
            showStatusText(strings.text("native.modulation.unavailable")
                + (error.isEmpty() ? juce::String{} : "\n" + error), 6000);
    }
    else if(parameterMode==ParameterMode::attackSpeed&&timeHandleButton.isEnabled()){
        juce::String error;project.setNotesUtauConsonantVelocity(pianoRoll.selectedNoteIds(),juce::roundToInt(value),&error);
        if(error.isNotEmpty()){showStatusText(I18n::message(error));refreshSelectedNoteParameter();}
    }
    else if (parameterMode == ParameterMode::attackSpeed)
        project.setNoteAttackSpeed(selectedNoteId,
            static_cast<float>(value / 100.0));
    else if (parameterMode == ParameterMode::breath)
        project.setNoteBreath(selectedNoteId, static_cast<float>(value / 100.0));
    else if (parameterMode == ParameterMode::tension)
        project.setNoteTension(selectedNoteId, static_cast<float>(value / 100.0));
    else if (parameterMode == ParameterMode::formant)
        project.setNoteFormant(selectedNoteId, static_cast<float>(value));
    else if(parameterMode==ParameterMode::volume)
    {
        const auto revision=smoothGestureNoteIds.empty()?project.revisionNumber():smoothGestureRevision;
        auto ids=smoothGestureNoteIds.empty()?pianoRoll.selectedNoteIds():smoothGestureNoteIds;
        if(ids.empty()&&selectedNoteId.isNotEmpty())ids.push_back(selectedNoteId);
        if(std::find(ids.begin(),ids.end(),selectedNoteId)==ids.end())return;
        const auto level=value<=-59.9?0.f:static_cast<float>(std::pow(10.,value/20.));
        std::map<juce::String,float> levels;for(const auto& id:ids)levels.emplace(id,level);
        project.setNoteGains(levels,revision);
    }
}

void MainComponent::commitDriftSlider(bool gestureEnd)
{
    // A drag marks change and commits once at release, so a whole gesture is one
    // undo step. Without a drag, each value change commits immediately.
    if (driftSliderDragging)
    {
        if (!gestureEnd) { driftGestureChanged = true; return; }
        if (!driftGestureChanged) return;
    }
    const auto ids = driftGestureNoteIds.empty() ? pianoRoll.selectedNoteIds() : driftGestureNoteIds;
    if (ids.empty()) return;
    const auto revision = driftGestureNoteIds.empty() ? project.revisionNumber() : driftGestureRevision;
    juce::String error;
    const auto factor = 1.0f - static_cast<float>(driftSlider.getValue() / 100.0);
    if (!project.setNotesDrift(ids, factor, revision, error))
        showStatusText(strings.text("native.modulation.unavailable")
            + (error.isEmpty() ? juce::String{} : "\n" + error), 6000);
}

void MainComponent::commitNoteAlias()
{
    if (selectedNoteId.isEmpty() || !noteAliasEditor.isEnabled()) return;
    project.setNoteLabel(selectedNoteId, noteAliasEditor.getText());
    noteLabelCommitted(selectedNoteId);
    // After the track has a voicebank, or the note would have no span to take
    // its shape from.
    pianoRoll.ensureDefaultEnvelope(selectedNoteId);
}

void MainComponent::commitNoteFlags()
{
    if (!noteFlagsEditor.isEnabled()) return;
    const auto noteIds = pianoRoll.selectedNoteIds();
    if (noteIds.empty()) return;
    // Merely focusing and leaving a mixed-value field must not replace every
    // note's Flags with the visual "-" marker.
    if (noteFlagsMixed && !noteFlagsDirty) return;
    project.setNotesUtauFlags(noteIds, noteFlagsEditor.getText());
    noteFlagsMixed = false;
    noteFlagsDirty = false;
}

void MainComponent::commitNoteConsonantVelocity()
{
    if (!noteConsonantVelocityEditor.isEnabled() && !velocitySliderDragging) return;
    const auto noteIds = pianoRoll.selectedNoteIds();
    if (noteIds.empty()) return;
    // Do not treat the mixed-value marker as an edited value merely because
    // the editor received or lost keyboard focus.
    if ((timeHandleButton.isEnabled()||noteConsonantVelocityMixed) && !noteConsonantVelocityDirty) return;
    const auto text = noteConsonantVelocityEditor.getText().trim();
    // A lone minus sign is an in-progress negative number (or the mixed-value
    // marker), never a request to overwrite the selected notes with zero.
    if (text == "-") return;
    const auto velocity = velocitySliderDragging
        ? juce::roundToInt(noteConsonantVelocitySlider.getValue())
        : text.isEmpty() ? inheritedUtauConsonantVelocity : text.getIntValue();
    juce::String velocityError;
    project.setNotesUtauConsonantVelocity(noteIds, velocity, &velocityError);
    if(velocityError.isNotEmpty())
    {
        showStatusText(I18n::message(velocityError),8000);refreshSelectedNoteParameter();return;
    }
    if (velocity != inheritedUtauConsonantVelocity
        && text != juce::String(velocity))
        noteConsonantVelocityEditor.setText(juce::String(velocity), false);
    noteConsonantVelocityMixed = false;
    noteConsonantVelocityDirty = false;
}

void MainComponent::chooseUtauVoicebank()
{
    if(!preferences)return;
    const auto data = project.trackListSnapshot();
    const auto selected = std::find_if(data.tracks.begin(), data.tracks.end(),
        [this](const auto& track) { return track.id == selectedTrackId; });
    if (selected == data.tracks.end() || effectiveTrackType(*selected) != TrackType::utau
        || !canChangeEditor(*selected)) return;
    auto initial = selected->voicebankDirectory.isDirectory()
        ? selected->voicebankDirectory : juce::File{};
    if (!initial.isDirectory() && preferences != nullptr)
    {
        const juce::File defaultDirectory(
            preferences->getValue("algorithm.utauVoicebank"));
        if (defaultDirectory.isDirectory()) initial = defaultDirectory;
    }
    VoicebankFolderChooser::open(*this,chooser,*preferences,utf8("选择 UTAU / DiffSinger 音源库目录"),initial,
        [safe = juce::Component::SafePointer<MainComponent>(this), trackId = selected->id,document=project.documentIdentity()](const juce::File& directory)
        {
            if (safe && safe->project.documentIdentity()==document) safe->selectVoicebank(trackId,directory);
        });
}

bool MainComponent::selectVoicebank(const juce::String& trackId, const juce::File& directory)
{
    if (!directory.isDirectory()) return false;
    const auto data = project.trackListSnapshot();
    if (std::none_of(data.tracks.begin(), data.tracks.end(), [&](const auto& track)
        { return track.id == trackId && !track.accompaniment; })) return false;
    if (backend::DiffSingerRenderer::isVoicebank(directory))
    {
        loadDiffSingerVoicebank(trackId, directory);
        return true;
    }
    // Selecting an existing bank only binds its path. importVoicebank is an
    // inventory operation: it opens every WAV and repeatedly decodes the OTO
    // just to count aliases. None of those rows populate the renderer's index.
    // The existing asynchronous index supplies timing when notes need it.
    project.setTrackVoicebankDirectory(trackId, directory);
    // A track binding is not an implicit global-default edit.
    statusLabel.setText(utf8("UTAU 音源库：") + directory.getFileName(),
                        juce::dontSendNotification);
    return true;
}

void MainComponent::refreshSpliceButton()
{
    // One note has no boundary to splice, so the action stays out of reach
    // until at least two are selected.
    spliceButton.setEnabled(!spliceView&&pianoRoll.selectedNoteIds().size() >= 2);
}

void MainComponent::spliceSelectedNotes()
{
    // This is the pitch/portamento action, not the independent source-link
    // command. GUI and MCP commit through the same Model authority.
    const auto selected = pianoRoll.selectedNoteIds();
    if (selected.size() < 2) return;
    const auto data = project.snapshot();
    struct Placed { juce::String id, trackId; double start = 0; bool physicalNative=false; };
    std::vector<Placed> notes;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (std::find(selected.begin(), selected.end(), note.id) != selected.end())
                {
                    const ClipData* owner=clip.parts.empty()?&clip:nullptr;
                    for(const auto& part:clip.parts)if(part.id==note.clipPartId){if(owner){owner=nullptr;break;}owner=&part;}
                    const bool physical=trackShowsAllNativeRegions(track)&&owner&&owner->sourceFile.existsAsFile()
                        &&!owner->sourceFile.hasFileExtension("ust;mid;midi;mpd;hjpx;hspx");
                    notes.push_back({note.id,track.id,clip.startSeconds+note.startSeconds,physical});
                }
    std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b)
    {return a.trackId==b.trackId?a.start<b.start:a.trackId<b.trackId;});
    bool allConnected=notes.size()==selected.size();
    for(std::size_t i=1;i<notes.size();++i)
        allConnected &= notes[i-1].trackId==notes[i].trackId
            && std::any_of(data.nativeConnections.begin(),data.nativeConnections.end(),[&](const auto& edge)
                {return edge.leftNoteId==notes[i-1].id&&edge.rightNoteId==notes[i].id&&!edge.pitchCurve.empty();});
    const bool physicalNative=notes.size()==selected.size()&&std::all_of(notes.begin(),notes.end(),[](const auto& note){return note.physicalNative;});
    if(physicalNative)
    {
        allConnected=false;
        const std::set<juce::String> selection(selected.begin(),selected.end());
        for(const auto& group:data.nativeVirtualGroups)
            if(std::set<juce::String>(group.orderedNoteIds.begin(),group.orderedNoteIds.end())==selection)
                allConnected=group.enabled&&(group.automaticPitch||!group.pitchCurve.empty()||!group.hopPitchCurves.empty());
    }
    juce::String error;
    const bool changed=project.setNotesPortamento(selected,!allConnected,error);
    if(!changed)
    {
        if(error.isNotEmpty())showError(error);
        return;
    }
    statusLabel.setText(allConnected?utf8("已关闭滑音；连续素材与原有交叉淡化保持不变。")
        :utf8("已建立滑音连接；可编辑连接音高曲线，素材与包络保持不变。"),juce::dontSendNotification);
}

void MainComponent::showVoicebankSettings()
{
    const auto data = project.snapshot();
    const auto selected = std::find_if(data.tracks.begin(), data.tracks.end(),
        [this](const auto& track) { return track.id == selectedTrackId; });
    if (selected == data.tracks.end()
        || !trackUsesVoicebankSynthesis(*selected))
        return;
    if (!selected->voicebankDirectory.isDirectory())
    {
        showError(keyedText("error.noVoicebank","请先为当前轨道选择 UTAU 音源库。"));
        return;
    }

    if (backend::DiffSingerRenderer::isVoicebank(selected->voicebankDirectory))
    {
        showDiffSingerSettings(*selected);
        return;
    }
    const auto windowKey="bank|"+selected->voicebankDirectory.getFullPathName()+"|"+juce::String(static_cast<int>(selected->utauMode));
    if(voicebankWindows.showExisting(windowKey))return;
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = utf8("音源库设置 — ") + selected->voicebankDirectory.getFileName();
    options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    // Open on the entry the selected note uses, so the alias does not have to
    // be hunted down in a large voicebank.
    juce::String noteAlias;
    if (selectedNoteId.isNotEmpty())
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (note.id == selectedNoteId) noteAlias = note.label;
    auto* panel = new VoicebankSettingsComponent(
        selected->voicebankDirectory, utauModeUsesRegions(selected->utauMode),
        selected->utauMode == UtauMode::mou, noteAlias);
    juce::Component::SafePointer<MainComponent> safe(this);
    panel->configureOtoEditor = [safe](OtoWaveformEditorComponent& editor)
    { if (safe != nullptr) safe->attachOtoPlayback(editor); };
    options.content.setOwned(panel);
    if (auto* window = voicebankWindows.show(options,windowKey))
        window->setResizeLimits(780, 440, 1800, 1200);
}

void MainComponent::showRegionEditorForNote(const juce::String& noteId)
{
    // Context/keyboard access resolves into the material manager's ONE precise
    // editor; it must not create a third independent material writer.
    openSelectedMaterialEditor(false, noteId);
}

void MainComponent::showNoteOtoEditorForNote(const juce::String& noteId)
{
    if(noteOtoWindows.showExisting(noteId))return;
    const auto data = project.snapshot();
    for (const auto& track : data.tracks) if (trackIsDiffSinger(track))
        for (const auto& clip : track.clips) for (const auto& note : clip.notes)
            if (note.id == noteId) { showDiffSingerPhonemeEditor(track.id, noteId); return; }
    juce::String error;
    auto editor = OtoWaveformEditorComponent::forNote(project, noteId, error);
    if (editor == nullptr)
    {
        if (error.isNotEmpty()) showError(error);
        return;
    }
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = utf8("单独OTO编辑（只作用于此音符） — ")
        + editor->originalEntry().sourceName;
    options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    attachOtoPlayback(*editor);
    options.content.setOwned(editor.release());
    if (auto* window = noteOtoWindows.show(options,noteId))
        window->setResizeLimits(720, 400, 1800, 1100);
}

void MainComponent::attachOtoPlayback(OtoWaveformEditorComponent& editor)
{
    std::erase_if(voicePreviews,[](auto& p){return p==nullptr;});
    if(std::none_of(voicePreviews.begin(),voicePreviews.end(),[&](auto& p){return p.getComponent()==&editor;}))voicePreviews.emplace_back(&editor);
    juce::Component::SafePointer<MainComponent> safe(this);
    OtoWaveformEditorComponent::PlaybackHost host;
    host.devices=[safe]()->juce::AudioDeviceManager*{return safe?&safe->audio.devices():nullptr;};
    host.beforeStart=[safe]{
        if(!safe)return false;
        safe->stopOtoPreviews();safe->playWhenRenderReady=false;safe->pendingEditingMixTrack.clear();
        if(safe->spliceEditor)safe->spliceEditor->cancelLoop();
        safe->audio.stop();safe->flushStoppedSong();
        juce::String why;if(safe->audio.ensureOutputDevice(why))return true;
        safe->showError(safe->strings.text("settings.noAudioDevice")+"\n"+why);return false;
    };
    editor.setPlaybackHost(std::move(host));
}

void MainComponent::attachOtoPlayback(NativeMaterialWaveformEditor& editor)
{
    otoPreviews.erase(std::remove_if(otoPreviews.begin(),otoPreviews.end(),[](const auto& e){return e==nullptr;}),otoPreviews.end());
    if(std::none_of(otoPreviews.begin(),otoPreviews.end(),[&](const auto& e){return e.getComponent()==&editor;}))otoPreviews.emplace_back(&editor);
    juce::Component::SafePointer<MainComponent> safe(this);
    NativeMaterialWaveformEditor::PlaybackHost host;
    host.devices = [safe]() -> juce::AudioDeviceManager*
    {
        return safe != nullptr ? &safe->audio.devices() : nullptr;
    };
    host.beforeStart = [safe]
    {
        if (safe == nullptr) return false;
        // Hearing the recording is not hearing the song: the song stops rather
        // than playing on underneath it.
        safe->stopOtoPreviews();
        safe->playWhenRenderReady = false;
        if(safe->audio.playingProject())return false;
        if (safe->audio.isPlaying()) safe->audio.stop();
        juce::String deviceError;
        if (!safe->audio.ensureOutputDevice(deviceError))
        {
            safe->showError(safe->strings.text("settings.noAudioDevice") + "\n" + deviceError);
            return false;
        }
        return true;
    };
    juce::Component::SafePointer<NativeMaterialWaveformEditor> previewOwner(&editor);
    editor.onRequestJapaneseAutoAnnotation = [safe,previewOwner](const juce::File& source,const juce::File& manifest)
    { if (safe&&previewOwner) safe->showJapaneseAutoAnnotation(manifest.getParentDirectory(),source,previewOwner.getComponent()); };
    host.startRange=[safe,previewOwner](const juce::File& file,double start,double end)
    {return safe&&previewOwner&&safe->startSourcePreview(previewOwner.getComponent(),file,start,end);};
    host.stopRange=[safe,previewOwner]{if(safe&&previewOwner)safe->stopSourcePreview(previewOwner.getComponent());};
    host.rangePlaying=[safe,previewOwner]{return safe&&previewOwner&&safe->sourcePreviewActive&&safe->sourcePreviewOwner==previewOwner.getComponent()&&safe->audio.isPlaying();};
    host.rangePosition=[safe]{return safe?safe->audio.position():0.0;};
    editor.setPlaybackHost(std::move(host));
}

void MainComponent::refreshAfterVoicebankChange()
{
    const auto revision=SampleSettings::voicebankFilesRevision();
    if(revision==seenVoicebankFilesRevision)return;
    seenVoicebankFilesRevision=revision;
    // OTO files are external to the document. Refresh views and render requests
    // on the next message turn without creating an edit or clearing selection.
    project.sendChangeMessage();
}

bool MainComponent::startSourcePreview(juce::Component* owner,const juce::File& file,double start,double end)
{
    if(audio.playingProject())return false;
    if(closingUI||communityDatasetImportBlocksProjectEdits()||!owner||!std::isfinite(start)||!std::isfinite(end))return false;
    const auto duration=audio.probeDuration(file);
    if(!duration||start<0||start>=*duration)return false;
    if(end<0)end=*duration;
    if(end<=start||end>*duration+1.e-7)return false;
    end=std::min(end,*duration);
    stopOtoPreviews(); // restores any previous preview before capturing the next return position
    juce::String error;
    if(!sourcePreviewOfflineForTest&&!audio.ensureOutputDevice(error)){showError(strings.text("preview.unavailable")+"\n"+error);return false;}
    sourcePreviewPreviousPosition=audio.position();
    sourcePreviewPreviousAudition=sourceEditActive?sampleSettingsFile:juce::File{};
    playWhenRenderReady=false;pendingEditingMixTrack.clear();audio.stop();
    if(!audio.setAuditionFile(file))return false;
    sourcePreviewOwner=owner;sourcePreviewActive=true;
    audio.setPosition(start);audio.setPlayUntil(end);audio.play();return true;
}
void MainComponent::stopSourcePreview(juce::Component* owner)
{
    if(!sourcePreviewActive||(owner&&sourcePreviewOwner!=owner))return;
    sourcePreviewActive=false;sourcePreviewOwner=nullptr;
    audio.stop();audio.setPlayUntil(0);audio.clearAuditionFile();
    if(!closingUI&&sourceEditActive&&sourcePreviewPreviousAudition.existsAsFile())audio.setAuditionFile(sourcePreviewPreviousAudition);
    audio.setPosition(sourcePreviewPreviousPosition);sourcePreviewPreviousAudition=juce::File{};
}

void MainComponent::startPreparedPlayback()
{
    stopOtoPreviews();
    audio.play();
}

void MainComponent::stopOtoPreviews()
{
    stopSourcePreview();
    for(auto& editor:otoPreviews)if(editor!=nullptr)editor->stopPlaybackPreview();
    for(auto& editor:voicePreviews)if(editor)editor->stopPlaybackPreview();
    std::erase_if(voicePreviews,[](auto& p){return p==nullptr;});
    otoPreviews.erase(std::remove_if(otoPreviews.begin(),otoPreviews.end(),[](const auto& e){return e==nullptr;}),otoPreviews.end());
}

bool MainComponent::bindDefaultUtauVoicebank(const juce::String& trackId)
{
    if (preferences == nullptr || trackId.isEmpty()) return false;
    const juce::File directory(preferences->getValue("algorithm.utauVoicebank"));
    return selectVoicebank(trackId, directory);
}

void MainComponent::noteLabelCommitted(const juce::String& noteId)
{
    const auto data = project.snapshot();
    const TrackData* owner = nullptr;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (std::any_of(clip.notes.begin(), clip.notes.end(),
                [&noteId](const auto& note) { return note.id == noteId; }))
            {
                owner = &track;
                break;
            }
    if (owner == nullptr) return;

    selectedTrackId = owner->id;
    trackList.setSelectedTrack(owner->id);
    pianoRoll.setFocusedTrack(owner->id);
    // Editing a label is never permission to change the renderer or silently
    // bind a global voicebank. Material assignment has one explicit manager entry.
    if (trackUsesVoicebankSynthesis(*owner) && !owner->voicebankDirectory.isDirectory())
        statusLabel.setText(utf8("请在素材管理器中选择素材文件夹并用于当前轨道。"),
                            juce::dontSendNotification);
    refreshProjectControls();
}

void MainComponent::showAdvancedEnvelopeMenu()
{
    if(const auto selected=pianoRoll.selectedCvvcEnvelope())
    {
        const auto initial=backend::cvvcEnvelopeSettings(selected->points);
        auto* panel=new AdvancedEnvelopePanel({{selected->noteId,selected->label,{0,selected->to-selected->from},
            {{0,0,true},{selected->to-selected->from,0,true}}, {},{}}},1,initial.mode,initial.shape,false,
            preferences->getFile().getSiblingFile("cvvc-envelope-presets.json"),false,true);
        auto revision=std::make_shared<std::uint64_t>(project.revisionNumber());
        auto applied=std::make_shared<backend::NativeEnvelopeSettings>(initial);
        juce::Component::SafePointer<MainComponent> safe(this);
        panel->onApply=[safe,revision,applied,target=*selected](int mode,const backend::TailFadeSettings& shape,bool audition)->juce::String
        {
            if(!safe)return utf8("编辑器已关闭。");
            if(safe->project.revisionNumber()!=*revision)return utf8("工程已发生其他修改。请重新打开窗口更新音素范围。");
            backend::NativeEnvelopeSettings next;next.mode=mode;next.shape=shape;next.shape.head={};
            if(next!=*applied)
            {
                const auto curve=backend::cvvcEnvelopeFromSettings(next);
                safe->project.setCvvcEnvelope(target.noteId,target.part,{},curve,*revision);
                *revision=safe->project.revisionNumber();*applied=next;
            }
            safe->setEnvelopeLane(EnvelopeLane::amplitude);safe->syncAudio(safe->project.snapshot());
            if(audition){safe->stopEditorTransport(false);safe->togglePlayback(std::max(0.0,target.from));}
            const auto message=utf8("已应用到音素 ")+target.label+utf8("；支持撤销。");
            safe->statusLabel.setText(message,juce::dontSendNotification);return message;
        };
        juce::DialogWindow::LaunchOptions options;options.dialogTitle=utf8("高级包络 — ")+selected->label;
        options.dialogBackgroundColour=Palette::panel;options.escapeKeyTriggersCloseButton=true;
        options.useNativeTitleBar=true;options.resizable=true;options.content.setOwned(panel);
        options.componentToCentreAround=this;
        if(auto* window=windowLayout::launchDialog(options))window->setResizeLimits(740,660,1400,1000);
        return;
    }
    const auto selected=pianoRoll.selectedNoteIds();const auto data=project.snapshot();
    const auto native=std::any_of(data.tracks.begin(),data.tracks.end(),[&](const auto& t){return trackShowsAllNativeRegions(t)&&std::any_of(t.clips.begin(),t.clips.end(),[&](const auto& c){return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return std::find(selected.begin(),selected.end(),n.id)!=selected.end();});});});
    std::vector<AdvancedEnvelopePanel::PreviewNote> previews;std::vector<juce::String> ids,validIds;
    int mode=0;backend::TailFadeSettings initial;bool first=true,mixed=false;double seek=std::numeric_limits<double>::max();
    for(const auto& track:data.tracks)for(const auto& clip:track.clips)for(const auto& note:clip.notes)
        if(std::find(selected.begin(),selected.end(),note.id)!=selected.end()&&(native?trackShowsAllNativeRegions(track):track.pitchAlgorithm==PitchAlgorithm::utau&&!trackIsDiffSinger(track)))
        {
            ids.push_back(note.id);
            const auto span=native?std::optional<backend::UtauTailFadeSpan>{{0,note.durationSeconds}}:pianoRoll.tailFadeSpanFor(note.id),head=native?std::nullopt:pianoRoll.headEnvelopeSpanFor(note.id);
            if(span||head)
            {
                const auto nextMode=native?note.nativeEnvelope.mode:note.utauTailFadeMode;
                const auto nextSettings=native?note.nativeEnvelope.shape:note.utauTailFade;
                if(first){mode=nextMode;initial=nextSettings;first=false;}
                else if(mode!=nextMode||initial!=nextSettings)mixed=true;
                previews.push_back({note.id,note.label,span.value_or(backend::UtauTailFadeSpan{}),pianoRoll.tailFadeBaseEnvelope(note.id),native?std::vector<OtoRegionGuide>{}:pianoRoll.otoRegionGuidesFor(note.id),head});validIds.push_back(note.id);
                seek=std::min(seek,clip.startSeconds+note.startSeconds+std::min(0.0,previews.back().base.empty()?0.0:previews.back().base.front().timeSeconds));
            }
        }
    if(previews.empty()){showError(keyedText("error.noEnvelopeSelection","请选择原生音频片段，或具有有效 OTO 区域的 UTAU 音符。"));return;}
    auto* panel=new AdvancedEnvelopePanel(std::move(previews),(int)selected.size(),mode,initial,mixed,preferences->getFile().getSiblingFile(native?"native-envelope-presets.json":"tail-fade-presets.json"),native);
    auto revision=std::make_shared<std::uint64_t>(project.revisionNumber());juce::Component::SafePointer<MainComponent> safe(this);
    panel->onApply=[safe,revision,ids,validIds,seek,native](int next,const backend::TailFadeSettings& settings,bool audition)->juce::String
    {
        if(!safe)return utf8("编辑器已关闭。");
        if(safe->project.revisionNumber()!=*revision)return utf8("工程已发生其他修改。请关闭并重新打开此窗口，以更新预览和选区。");
        const auto& targets=next==0&&settings.head.mode==0?ids:validIds;
        if(native){backend::NativeEnvelopeSettings edited;edited.mode=next;edited.shape=settings;edited.shape.head={};safe->project.setNotesNativeEnvelope(targets,edited);}
        else safe->project.setNotesTailFade(targets,next,settings);
        *revision=safe->project.revisionNumber();
        safe->setEnvelopeLane(EnvelopeLane::amplitude);safe->syncAudio(safe->project.snapshot());
        if(audition){safe->stopEditorTransport(false);safe->togglePlayback(std::max(0.0,seek));}
        const auto message=utf8("已应用到 ")+juce::String((int)targets.size())+utf8(" 个音符；支持撤销。");
        safe->statusLabel.setText(message,juce::dontSendNotification);return message;
    };
    juce::DialogWindow::LaunchOptions options;options.dialogTitle=utf8(native?"音频包络编辑":"高级包络 — OTO 音头与音尾");options.dialogBackgroundColour=Palette::panel;
    options.escapeKeyTriggersCloseButton=true;options.useNativeTitleBar=true;options.resizable=true;options.content.setOwned(panel);
    options.componentToCentreAround=this;
    if(auto* window=windowLayout::launchDialog(options))window->setResizeLimits(740,660,1400,1000);
}

void MainComponent::closeEnvelopeLanes()
{
    // The state and both buttons, without touching the tool: the callers
    // are choosing a tool of their own and set it themselves.
    envelopeLane = EnvelopeLane::none;
    laneTabs.setActive(envelopeLane);
    advancedEnvelopeButton.setToggleState(false,juce::dontSendNotification);
    utauAmplitudeEnvelopeActive = false;
    if (pianoRoll.diffSingerFlagContext) flagCurveButton.setToggleState(false, juce::dontSendNotification);
    volumeParamButton.setToggleState(false, juce::dontSendNotification);
    flagEnvelopeButton.setToggleState(false, juce::dontSendNotification);
}

MainComponent::EnvelopeLane MainComponent::nextEnvelopeLane(EnvelopeLane open,
                                                            EnvelopeLane clicked)
{
    if (clicked == EnvelopeLane::none) return EnvelopeLane::none;
    // The button for the lane that is already open closes it; any other
    // button opens its own, which closes whatever was open before.
    return open == clicked ? EnvelopeLane::none : clicked;
}

void MainComponent::setEnvelopeLane(EnvelopeLane lane)
{
    envelopeLane = lane;
    laneTabs.setActive(lane);
    utauAmplitudeEnvelopeActive = lane == EnvelopeLane::amplitude;
    if (lane != EnvelopeLane::none) setSourceEditMode(false);
    switch (lane)
    {
        case EnvelopeLane::amplitude:
            pianoRoll.setTool(PianoRollComponent::Tool::amplitude);
            setToolButton(volumeParamButton);
            parameterMode = ParameterMode::volume;
            break;
        case EnvelopeLane::flagCurve:
            pianoRoll.setTool(PianoRollComponent::Tool::flagCurve);
            setToolButton(flagEnvelopeButton);
            break;
        case EnvelopeLane::none:
            pianoRoll.setTool(PianoRollComponent::Tool::note);
            setToolButton(noteEditButton);
            break;
    }
    // Both buttons, every time: the one that was not clicked is exactly the
    // one that used to be left showing a lane it no longer had.
    advancedEnvelopeButton.setToggleState(false,juce::dontSendNotification);
    volumeParamButton.setToggleState(isUtauAlgorithmSelected() && lane == EnvelopeLane::amplitude,
                                     juce::dontSendNotification);
    flagEnvelopeButton.setToggleState(lane == EnvelopeLane::flagCurve,
                                      juce::dontSendNotification);
    refreshSelectedNoteParameter();
}

MainComponent::WheelAction MainComponent::wheelActionFor(
    const juce::ModifierKeys& modifiers)
{
    return editorWheelActionFor(modifiers);
}

std::vector<int> MainComponent::stretchAlgorithmItemsFor(int pitchAlgorithmItemId)
{
    // NSF also offers WCSNDM-style forward LLSM parameter interpolation.
    // Loop/SoundTouch are not NSF algorithms.
    if (nsfPickerItem(pitchAlgorithmItemId)) return { 1, 2, 5, 6, 7 };
    // vslib is the Signalsmith stretcher itself, so all three of its analysis
    // clocks are real -- and the two NSF orders mean nothing to it.
    if (pitchAlgorithmItemId == 4) return { 1, 3, 4 };
    return { 1 }; // Backend-native time mapping; no NSF-only Mel choices.
}

void MainComponent::addTrackFromMenu(TrackType type)
{
    const auto id=project.addTypedTrack(type);
    if(id.isEmpty())return;
    if(type==TrackType::utau && spliceView) setSpliceView(false);
    pianoRoll.cancelPendingEditingForTrackChange();
    selectedClipId.clear();selectedNoteId.clear();selectedTrackId=id;
    trackList.setSelectedTrack(id);pianoRoll.setFocusedTrack(id);
    refreshProjectControls();menuItemsChanged();
}
void MainComponent::addTrackFromMenu(bool compose)
{
    if(compose){addTrackFromMenu(TrackType::hachi);return;}
    selectedTrackId=project.addTrack(strings.text("track.audio"),false);
    trackList.setSelectedTrack(selectedTrackId);pianoRoll.setFocusedTrack(selectedTrackId);refreshProjectControls();menuItemsChanged();
}

bool MainComponent::selectedTrackIsAccompaniment() const
{
    const auto data = project.snapshot();
    return std::any_of(data.tracks.begin(), data.tracks.end(), [this](const auto& track)
        { return track.id == selectedTrackId && track.accompaniment; });
}

void MainComponent::addAccompanimentTrackFromMenu()
{
    selectedTrackId = project.addTrack(strings.text("track.accompaniment"), false, false, true);
    trackList.setSelectedTrack(selectedTrackId);
    pianoRoll.setFocusedTrack(selectedTrackId);
    refreshProjectControls();
    menuItemsChanged();
}

void MainComponent::addReferenceTrackFromMenu()
{
    pianoRoll.cancelPendingEditingForTrackChange();
    selectedClipId.clear();
    selectedNoteId.clear();
    selectedTrackId = project.addTrack(strings.text("track.newReference"), true, true);
    trackList.setSelectedTrack(selectedTrackId);
    pianoRoll.setFocusedTrack(selectedTrackId);
    refreshProjectControls();
    menuItemsChanged();
}

juce::String MainComponent::audioInputDigest(const ProjectData& data)
{
    // Diagnostic SOURCE LAYOUT identifier only. This deliberately excludes
    // audible pitch/expression and must never be a render-invalidation key.
    // Render invalidation belongs to AudioEngine's complete per-request keys.
    juce::MemoryOutputStream bytes;
    for (const auto& track : data.tracks)
    {
        bytes.writeString(track.id);
        bytes.writeInt(static_cast<int>(track.pitchAlgorithm));
        bytes.writeInt(static_cast<int>(track.stretchAlgorithm));
        bytes.writeBool(track.compose);
        bytes.writeBool(track.muted);
        bytes.writeBool(track.solo);
        bytes.writeBool(track.accompaniment);
        for (const auto& clip : track.clips)
        {
            bytes.writeString(clip.id);
            bytes.writeString(clip.sourceFile.getFullPathName());
            bytes.writeString(clip.materialSourceFingerprint);
            bytes.writeDouble(clip.startSeconds);
            bytes.writeDouble(clip.durationSeconds);
            bytes.writeDouble(clip.sourceOffsetSeconds);
            bytes.writeDouble(clip.sourceDurationSeconds);
            bytes.writeBool(clip.muted);
            bytes.writeInt(static_cast<int>(clip.parts.size()));
            for (const auto& part : clip.parts)
            {
                bytes.writeString(part.id);
                bytes.writeString(part.sourceFile.getFullPathName());
                bytes.writeDouble(part.startSeconds);
                bytes.writeDouble(part.durationSeconds);
                bytes.writeDouble(part.sourceOffsetSeconds);
                bytes.writeDouble(part.sourceDurationSeconds);
            }
            for (const auto& point : clip.sourceTimeMap)
            {
                bytes.writeDouble(point.targetSeconds);
                bytes.writeDouble(point.sourceSeconds);
            }
            for (const auto& note : clip.notes)
            {
                bytes.writeString(note.id);
                bytes.writeString(note.clipPartId);
                bytes.writeDouble(note.startSeconds);
                bytes.writeDouble(note.durationSeconds);
                bytes.writeFloat(note.midiNote);
                bytes.writeInt(static_cast<int>(note.pronunciationKind));
                bytes.writeString(note.materialAudioId);
                bytes.writeString(note.materialRegionId);
                bytes.writeString(note.materialBoundAlias);
                bytes.writeDouble(note.nativeSourceStartSeconds);
                bytes.writeDouble(note.nativeSourceEndSeconds);
                bytes.writeDouble(note.consonantSeconds);
                bytes.writeBool(note.nativeUnpitched);
                bytes.writeBool(note.connectedToPrevious);
                bytes.writeBool(note.connectedToNext);
                bytes.writeBool(note.nativeScoreMaterialAligned);
                bytes.writeInt(static_cast<int>(note.nativeSegments.size()));
                for (const auto& segment : note.nativeSegments)
                {
                    bytes.writeDouble(segment.sourceStartSeconds);
                    bytes.writeDouble(segment.sourceEndSeconds);
                    bytes.writeInt(static_cast<int>(segment.role));
                }
            }
        }
    }
    for (const auto& group : data.nativeVirtualGroups)
    {
        bytes.writeString(group.id);
        bytes.writeBool(group.enabled);
        bytes.writeBool(group.sharedPitch);
        bytes.writeBool(group.automaticPitch);
        bytes.writeDouble(group.pitchDurationSeconds);
        for (const auto& id : group.orderedNoteIds) bytes.writeString(id);
        for (const auto& point : group.pitchCurve)
        {
            bytes.writeDouble(point.timeSeconds);
            bytes.writeFloat(point.targetMidi);
        }
        bytes.writeInt(static_cast<int>(group.hopPitchCurves.size()));
        for (const auto& hop : group.hopPitchCurves)
        {
            bytes.writeString(hop.leftNoteId);
            bytes.writeString(hop.rightNoteId);
            for (const auto& point : hop.pitchCurve)
            {
                bytes.writeDouble(point.timeSeconds);
                bytes.writeFloat(point.targetMidi);
            }
        }
    }
    for (const auto& connection : data.nativeConnections)
    {
        bytes.writeString(connection.id);
        bytes.writeString(connection.leftNoteId);
        bytes.writeString(connection.rightNoteId);
        bytes.writeString(connection.type);
        bytes.writeDouble(connection.boundarySeconds);
    }
    return juce::SHA256(bytes.getData(), bytes.getDataSize()).toHexString();
}

std::uint64_t MainComponent::syncAudio(ProjectData data)
{
    return syncAudioSnapshot(std::make_shared<const ProjectData>(std::move(data)));
}

void MainComponent::flushStoppedSong()
{
    if(!deferredSongSync||closingUI||audio.isPlaying()||exportBlocksProjectEdits()||mcpExportInProgress())return;
    if(spliceView&&spliceEditor&&spliceEditor->loopRange())return; // between loop iterations
    deferredSongSync=false;
    syncAudio(project.snapshot());
}

std::uint64_t MainComponent::syncAudioSnapshot(std::shared_ptr<const ProjectData> snapshot)
{
    const auto document=project.documentIdentity();
    if(audio.playingProject()||(spliceView&&spliceEditor&&spliceEditor->loopRange())){
        if(syncedDocument==document){
            // Leave the complete playing graph and its queued jobs untouched.
            // Re-read only the latest edit at stop, not every intermediate drag.
            deferredSongSync=true;auditionTrackAtLastSync=selectedTrackId;
            return audio.requestedPreparationGeneration();
        }
        audio.stop(); // replacing the entire document is not an edit
    }
    syncedDocument=document;deferredSongSync=false;
    const auto& data=*snapshot;
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_MATERIAL_TRACE",{});
    const auto trace=[&](const juce::String& phase){if(tracePath.isNotEmpty())juce::File(tracePath).appendText(juce::String(juce::Time::getMillisecondCounterHiRes(),3)+" [ui-sync] "+phase+"\n");};
    trace("begin");
    const auto profileStart=materialOperationsProfiling?juce::Time::getMillisecondCounterHiRes():0.0;
    audio.setAuditionTrack(selectedTrackId);
    // All sync entry points (including a project notification) publish the
    // audition track. The following control refresh must not queue it again.
    auditionTrackAtLastSync = selectedTrackId;
    // AudioEngine owns render/source invalidation. A source-layout-only digest
    // omits audible pitch/expression/late analysis and MUST NOT suppress sync.
    // Native selection-only events already avoid this entry point entirely.
    if(tracePath.isNotEmpty())trace("source-layout-only digest="+audioInputDigest(data));
    // Live-editor notifications must never publish an offline component mix.
    const auto generation=audio.queueSnapshot(std::move(snapshot),false,WavExportComponent::full,document);
    // Preparation owns its immutable snapshot and coalesces pending revisions.
    // The message thread never waits on source proofs/request construction.
    // renderProgress/playbackNeedsRender include this pending preparation, so
    // export or start-after-render cannot consume the previous document's audio.
    trace("engine sync queued");
    if(materialOperationsProfiling)
    {
        const auto elapsed=juce::Time::getMillisecondCounterHiRes()-profileStart;
        materialProfileSyncMaxMs=std::max(materialProfileSyncMaxMs,elapsed);materialProfileSyncTotalMs+=elapsed;++materialProfileSyncCalls;
    }
    // The generation this snapshot asked for: the exact completion signal a
    // queued export waits on.
    return generation;
}

juce::String MainComponent::selectionAfterRemoving(const std::vector<TrackData>& tracks,
                                                   const juce::String& removedId)
{
    for (std::size_t index = 0; index < tracks.size(); ++index)
        if (tracks[index].id == removedId)
        {
            if (index + 1 < tracks.size()) return tracks[index + 1].id;
            if (index > 0) return tracks[index - 1].id;
            return {};
        }
    return removedId;
}

void MainComponent::rememberTrackEditorView()
{
    if(closingUI||restoringTrackEditorView||pendingTrackEditorView||sourceEditActive||spliceView
        ||pianoRoll.registrationViewActive()||editorViewTrackId.isEmpty()||editorViewDocument!=project.documentIdentity()
        ||pianoViewport.getViewWidth()<=0||pianoViewport.getViewHeight()<=0)return;
    project.setTrackEditorView(editorViewTrackId,{zoomSlider.getValue(),vZoomSlider.getValue(),
        pianoRoll.viewSecondsAtPixel(pianoViewport.getViewPositionX()),
        pianoRoll.viewMidiAtPixel(pianoViewport.getViewPositionY())},editorViewDocument);
    auto ids=pianoRoll.selectedNoteIds();
    if(auto it=std::find(ids.begin(),ids.end(),selectedNoteId);it!=ids.end())std::iter_swap(it,ids.begin());
    trackSelections[editorViewTrackId]=std::move(ids);
}

void MainComponent::restoreTrackEditorView(const juce::String& trackId)
{
    if(closingUI||restoringTrackEditorView)return;
    const auto doc=project.documentIdentity();
    if(editorViewDocument==doc&&editorViewTrackId==trackId)return;
    if(editorViewDocument!=doc)trackSelections.clear();
    editorViewTrackId=trackId;editorViewDocument=doc;pendingTrackEditorView.reset();
    if(trackId.isEmpty()||sourceEditActive||spliceView||pianoRoll.registrationViewActive())return;
    pendingTrackEditorView=project.trackEditorView(trackId);
    applyPendingTrackEditorView();
}

void MainComponent::applyPendingTrackEditorView()
{
    if(!pendingTrackEditorView||restoringTrackEditorView||editorViewDocument!=project.documentIdentity()
        ||sourceEditActive||spliceView||pianoRoll.registrationViewActive()
        ||pianoViewport.getViewWidth()<=0||pianoViewport.getViewHeight()<=0)return;
    const juce::ScopedValueSetter<bool> restoring(restoringTrackEditorView,true),scroll(syncingScroll,true);
    const auto v=*pendingTrackEditorView;pendingTrackEditorView.reset();
    zoomSlider.setValue(v.horizontalZoom,juce::dontSendNotification);
    vZoomSlider.setValue(v.verticalZoom,juce::dontSendNotification);
    pianoRoll.setPixelsPerSecond(float(zoomSlider.getValue()));
    pianoRoll.setRowHeight(float(22.*vZoomSlider.getValue()));
    pianoViewport.setViewPosition(std::max(0,pianoRoll.pixelForSeconds(v.leftSeconds)),std::max(0,pianoRoll.viewPixelForMidi(v.topMidi)));
    // The arrangement keeps its own zoom. Scroll to the actual restored
    // time (including viewport clamping), not the lower editor's pixel index.
    if (!(audio.isPlaying() && viewOptions.followPlayback))
        timelineViewport.setViewPosition(std::max(0,timeline.pixelForSeconds(
            pianoRoll.viewSecondsAtPixel(pianoViewport.getViewPositionX()))),timelineViewport.getViewPositionY());
    lastPianoX=pianoViewport.getViewPositionX();lastTimelineX=timelineViewport.getViewPositionX();
    pianoInitialScrollSet=true;
}

void MainComponent::restoreTrackSelection(const juce::String& trackId)
{
    if(sourceEditActive||spliceView||pianoRoll.registrationViewActive())return;
    auto ids=pianoRoll.restoreVisibleSelection(trackSelections[trackId]);
    selectedNoteId=ids.empty()?juce::String{}:ids.front();
    timeline.setNativeFocusedNote(selectedNoteId);activeUtauSelectionCount=int(ids.size());
    audio.setUtauRenderNoteSelection(ids);refreshSpliceButton();
}

void MainComponent::duplicateTrackFromMenu(const juce::String& trackId)
{
    if(trackId.isEmpty()||communityDatasetImportBlocksProjectEdits()||exportBlocksProjectEdits()
        ||mcpExportInProgress()||pianoRoll.registrationViewActive())return;
    const auto original=trackId;
    commitPendingProjectEdits();
    rememberTrackEditorView();
    std::map<juce::String,juce::String> ids;juce::String error;
    const auto copy=project.duplicateTrack(original,&ids,&error);
    if(copy.isEmpty()){if(error.isNotEmpty())showError(error);return;}
    linkCopiedAnalysis(ids);
    if(sourceEditActive)setSourceEditMode(false);
    timeline.setSelectedClips({},false);pendingEditingMixTrack.clear();
    for(const auto& id:trackSelections[original])if(auto it=ids.find(id);it!=ids.end())trackSelections[copy].push_back(it->second);
    pianoRoll.refreshFromModel();focusImportedLane(copy,{});restoreTrackSelection(copy);
}

void MainComponent::deleteSelectedTrack()
{
    const auto trackId = selectedTrackId;
    if (trackId.isEmpty()||exportBlocksProjectEdits()||communityDatasetImportBlocksProjectEdits()) return;
    const auto revision=project.revisionNumber();
    // Counted from the live model, not written down: the track delete takes its
    // clips and notes with it, and the same one-line warning as a clip delete
    // said nothing about either.
    const auto data = project.snapshot();
    juce::String body, confirmLabel;
    if (uiDestructiveDetailEnabled())
    {
        for (const auto& track : data.tracks)
            if (track.id == trackId)
            {
                std::size_t clips = 0, notes = 0;
                for (const auto& clip : track.clips) { ++clips; notes += clip.notes.size(); }
                body = strings.text("track.deleteBody")
                    .replace("{clips}", juce::String(static_cast<juce::int64>(clips)))
                    .replace("{notes}", juce::String(static_cast<juce::int64>(notes)));
                confirmLabel = strings.text("track.deleteConfirm");
                break;
            }
    }
    confirmDestructive(strings.text("track.delete"), [this, trackId,revision]
    {
        if(selectedTrackId!=trackId||exportBlocksProjectEdits()||communityDatasetImportBlocksProjectEdits())return;
        auto rows=project.trackListSnapshot().tracks;
        std::erase_if(rows,[&](const auto& t){return t.scoreReferenceOnly&&t.id!=trackId;});
        const auto next = selectionAfterRemoving(rows, trackId);
        if(!project.removeTrack(trackId,revision))return;
        pianoRoll.cancelPendingEditingForTrackChange();timeline.setSelectedClips({},false);
        selectedClipId.clear();selectedNoteId.clear();pendingEditingMixTrack.clear();trackSelections.erase(trackId);
        selectedTrackId = next;
        trackList.setSelectedTrack(next);
        pianoRoll.setFocusedTrack(next);
        refreshProjectControls();
        menuItemsChanged();
    }, body, confirmLabel);
}

namespace
{
// The dropdown's contents, in order.  A menu id is a position in this list,
// so what is offered and what a click means come from the same place and
// cannot drift apart when an entry is added or moved.
struct ViewMenuEntry
{
    const char* text;
    bool MainComponent::ViewOptions::* flag;
    bool voicebankOnly;
    int choice; // command id minus 600; 610–613 are already assigned outside this table
};
const std::array<ViewMenuEntry, 13> viewMenuEntries {{
    { "view.followPlayback", &MainComponent::ViewOptions::followPlayback, false, 17 },
    { "view.cleanNotes", &MainComponent::ViewOptions::cleanNotes, false, 16 },
    { "native.range", &MainComponent::ViewOptions::noteRange, false, 1 },
    { "native.envelope", &MainComponent::ViewOptions::envelope, false, 2 },
    // Named for what it draws rather than kept as the button's 波形显示: the
    // View menu already offers 显示波形 for the clip's own waveform, and two
    // near identical names for two different pictures is a trap.
    { "native.renderedWave", &MainComponent::ViewOptions::utauWaveform, false, 3 },
    { "native.pitchLine", &MainComponent::ViewOptions::pitchLine, false, 4 },
    { "native.actualWave", &MainComponent::ViewOptions::nativeRenderedWaveform, false, 5 },
    { "view.showLyrics", &MainComponent::ViewOptions::lyrics, false, 6 },
    { "native.originalPitchLine", &MainComponent::ViewOptions::originalPitchLine, false, 7 },
    { "native.consonantPitchDashed", &MainComponent::ViewOptions::consonantPitchDashed, false, 8 },
    { "view.phonemeInfo", &MainComponent::ViewOptions::phonemeInfo, true, 9 },
    { "view.showIntendedNotes", &MainComponent::ViewOptions::intendedNotes, false, 14 },
    { "view.showScoreReference", &MainComponent::ViewOptions::scoreReference, false, 15 },
}};
const ViewMenuEntry* viewEntryForChoice(int choice)
{
    for (const auto& entry : viewMenuEntries) if (entry.choice == choice) return &entry;
    return nullptr;
}
}

MainComponent::ViewOptions MainComponent::viewOptionsFrom(const juce::PropertySet& properties)
{
    ViewOptions options;
    // Through 272 a click on a hidden layer forcibly saved detail mode.
    // Recover the uncluttered view once; subsequent explicit choices win.
    const bool independent=properties.containsKey("ui.tuning.independentLayers");
    options.cleanNotes=!independent||properties.getBoolValue("ui.tuning.cleanNotes",true);
    options.cleanRange=properties.getBoolValue("ui.tuning.range",false);
    options.cleanEnvelope=properties.getBoolValue("ui.tuning.envelope",false);
    options.cleanOriginal=properties.getBoolValue("ui.tuning.original",false);
    options.tuningWaves=properties.getBoolValue("ui.tuning.waves",true);
    options.followPlayback=properties.getBoolValue("ui.followPlayback",false);
    options.noteRange = properties.getBoolValue("ui.showNoteRange", true);
    options.envelope = properties.getBoolValue("ui.nativeEnvelope",properties.getBoolValue("ui.showEnvelope",true));
    options.utauWaveform = properties.getBoolValue("ui.showUtauWaveforms", false);
    options.nativeWaveform = properties.getBoolValue("ui.showNativeWaveforms", true);
    options.nativeRenderedWaveform = properties.getBoolValue("ui.showNativeRenderedWaveforms", false);
    if(!properties.containsKey("ui.tuning.waves"))options.nativeWaveform=true;
    options.pitchLine = properties.getBoolValue("ui.showPitchLine", true);
    options.originalPitchLine = properties.getBoolValue("ui.showOriginalPitchLine", true);
    options.consonantPitchDashed = properties.getBoolValue("ui.consonantPitchDashed", false);
    options.lyrics = properties.getBoolValue("ui.showLyrics", true);
    options.intendedNotes = independent&&properties.getBoolValue("ui.showIntendedNotes",false);
    options.scoreReference = properties.getBoolValue("ui.showScoreReference", true);
    options.phonemeInfo = properties.getBoolValue("ui.showPhonemeInfo", false);
    return options;
}

void MainComponent::storeViewOptions(juce::PropertySet& properties,
                                     const ViewOptions& options)
{
    properties.setValue("ui.showNoteRange", options.noteRange);
    properties.setValue("ui.tuning.cleanNotes",options.cleanNotes);
    properties.setValue("ui.tuning.independentLayers",true);
    properties.setValue("ui.tuning.range",options.cleanRange);
    properties.setValue("ui.tuning.envelope",options.cleanEnvelope);
    properties.setValue("ui.tuning.original",options.cleanOriginal);
    properties.setValue("ui.tuning.waves",options.tuningWaves);
    properties.setValue("ui.followPlayback",options.followPlayback);
    properties.setValue("ui.showEnvelope", options.envelope);
    properties.setValue("ui.nativeEnvelope", options.envelope);
    properties.setValue("ui.showUtauWaveforms", options.utauWaveform);
    properties.setValue("ui.showNativeWaveforms", options.nativeWaveform);
    properties.setValue("ui.showNativeRenderedWaveforms", options.nativeRenderedWaveform);
    properties.setValue("ui.showPitchLine", options.pitchLine);
    properties.setValue("ui.showOriginalPitchLine", options.originalPitchLine);
    properties.setValue("ui.consonantPitchDashed", options.consonantPitchDashed);
    properties.setValue("ui.showLyrics", options.lyrics);
    properties.setValue("ui.showIntendedNotes", options.intendedNotes);
    properties.setValue("ui.showScoreReference", options.scoreReference);
    properties.setValue("ui.showPhonemeInfo", options.phonemeInfo);
}

bool MainComponent::viewMenuItemEnabled(int chosen, TrackType type)
{
    const auto* entry = viewEntryForChoice(chosen);
    if (!entry) return false;
    if (chosen == 5 || chosen == 8 || chosen == 14 || chosen == 15 || chosen==16) return type == TrackType::hachi;
    // DiffSinger has its own real phoneme overlay; Hachi source labels are
    // independent material annotations, not the voicebank spelling overlay.
    return type != TrackType::hachi || !entry->voicebankOnly;
}

bool MainComponent::viewMenuItemEnabled(int chosen, bool utauEditorActive)
{
    return viewMenuItemEnabled(chosen, utauEditorActive ? TrackType::utau : TrackType::hachi);
}

MainComponent::ViewOptions MainComponent::afterViewMenuChoice(ViewOptions options,
                                                              int chosen, TrackType type)
{
    if (viewMenuItemEnabled(chosen, type))
    {
        const auto flag = chosen == 3 && type == TrackType::hachi
            ? &ViewOptions::nativeWaveform : viewEntryForChoice(chosen)->flag;
        options.*flag = !(options.*flag);
    }
    return options;
}

MainComponent::ViewOptions MainComponent::afterViewMenuChoice(ViewOptions options,
                                                              int chosen, bool utauEditorActive)
{
    return afterViewMenuChoice(options, chosen, utauEditorActive ? TrackType::utau : TrackType::hachi);
}

TrackType MainComponent::selectedEditorTrackType() const
{
    const auto data = project.snapshot();
    const auto selected = std::find_if(data.tracks.begin(), data.tracks.end(),
        [this](const auto& track) { return track.id == selectedTrackId; });
    return selected != data.tracks.end() ? effectiveTrackType(*selected) : TrackType::hachi;
}

void MainComponent::applyViewOptions()
{
    const bool clean=viewOptions.cleanNotes&&displayedTrackType==TrackType::hachi&&!sourceEditActive;
    followButton.setToggleState(viewOptions.followPlayback,juce::dontSendNotification);
    pianoRoll.setCleanNotes(clean);
    const bool native=displayedTrackType==TrackType::hachi&&!sourceEditActive;
    const bool waves=!native||viewOptions.tuningWaves;
    pianoRoll.setShowWaveforms(!native&&showWaveforms);
    pianoRoll.setShowNoteRange(clean?viewOptions.cleanRange:viewOptions.noteRange);
    pianoRoll.setShowEnvelope(clean?viewOptions.cleanEnvelope:viewOptions.envelope);
    pianoRoll.setShowUtauWaveforms(viewOptions.utauWaveform);
    pianoRoll.setShowNativeWaveforms(native?waves:viewOptions.nativeWaveform);
    pianoRoll.setShowNativeRenderedWaveforms(native&&viewOptions.nativeRenderedWaveform&&waves);
    timeline.setShowNativeRenderedWaveforms(viewOptions.nativeRenderedWaveform);
    if(!waves||!viewOptions.nativeRenderedWaveform)pianoRoll.setNativeWaveformRefreshPending(false);
    pianoRoll.setShowPitchLine(viewOptions.pitchLine && (sourceEditActive || pitchAlgorithm.getSelectedId()!=speechItem));
    pianoRoll.setShowOriginalPitchLine(clean?viewOptions.cleanOriginal:viewOptions.originalPitchLine);
    pianoRoll.setConsonantPitchDashed(native&&viewOptions.pitchLine&&viewOptions.consonantPitchDashed);
    pianoRoll.setShowIntendedNotes(native&&viewOptions.intendedNotes);
    pianoRoll.setShowScoreReferenceGhosts(native&&viewOptions.scoreReference);
    pianoRoll.setShowLyrics(viewOptions.lyrics);
    pianoRoll.setShowPhonemeInfo(displayedTrackType!=TrackType::hachi&&viewOptions.phonemeInfo);
}

void MainComponent::refreshPitchScopeTitle()
{
    const bool track = !sourceEditActive && pianoRoll.pitchScope() == PianoRollComponent::PitchScope::currentTrack;
    parameterTitle.setText(track ? (strings.text("Track pitch"))
        : strings.text("editor.parameters"), juce::dontSendNotification);
    parameterTitle.setTooltip(track
        ? strings.text("Whole-track pitch editing across all materials and clips; gaps are not connected automatically.")
        : strings.text("Clip-focused pitch editing; switch to whole-track scope in View."));
}

void MainComponent::appendEditorViewItems(juce::PopupMenu& menu)
{
    const auto type = selectedEditorTrackType();
    const bool voicebank = type != TrackType::hachi;
    juce::PopupMenu extra;
    for (const auto& entry : viewMenuEntries)
    {
        const auto chosen = entry.choice;
        if(chosen==17)continue; // permanent transport button
        if(!voicebank&&(chosen==3||chosen==9))continue; // 43 owns the source preview
        if(sourceEditActive&&(chosen==5||chosen==7||chosen==8||chosen==14||chosen==15||chosen==16))continue;
        const bool clean=!voicebank&&!sourceEditActive&&viewOptions.cleanNotes;
        const bool available=viewMenuItemEnabled(chosen,type)&&(chosen!=8||viewOptions.pitchLine)&&(chosen!=5||viewOptions.tuningWaves);
        const bool checked=clean&&chosen==1?viewOptions.cleanRange:clean&&chosen==2?viewOptions.cleanEnvelope:
            clean&&chosen==7?viewOptions.cleanOriginal:viewOptions.*(entry.flag);
        const auto key=!voicebank&&chosen==1?"view.noteOutline":!voicebank&&chosen==2?"view.gainShape":chosen==5?"view.renderFirst":entry.text;
        auto& target=!voicebank&&(chosen==1||chosen==2||chosen==5||chosen==7||chosen==8||chosen==15)?extra:menu;
        target.addItem(600+chosen,strings.text(key),available,available&&checked);
    }
    if(!voicebank&&!sourceEditActive)extra.addItem(613,strings.text("Show note overlap lines"),true,pianoRoll.showsOverlap());
    if(extra.getNumItems())menu.addSubMenu(strings.text("view.layers"),extra);
    menu.addSeparator();
    if(!sourceEditActive)menu.addItem(trackPitchScopeMenuItem, strings.text("Whole current track pitch edit"), true,
        pianoRoll.pitchScope() == PianoRollComponent::PitchScope::currentTrack);
    if(voicebank)menu.addItem(613, strings.text("Show note overlap lines"), true, pianoRoll.showsOverlap());
}

void MainComponent::applyEditorViewChoice(int chosen)
{
    if(chosen==17)
    {
        viewOptions.followPlayback=!viewOptions.followPlayback;
        followButton.setToggleState(viewOptions.followPlayback,juce::dontSendNotification);
        if(preferences)preferences->setValue("ui.followPlayback",viewOptions.followPlayback);
        updatePlaybackFollow(audio.position(),audio.isPlaying());menuItemsChanged();return;
    }
    if(chosen==13) // Existing View menu item 613; display state only.
    {
        pianoRoll.setShowOverlap(!pianoRoll.showsOverlap());
        if(preferences)preferences->setValue("ui.showOverlap",pianoRoll.showsOverlap());
        menuItemsChanged();repaint();return;
    }
    if (chosen == trackPitchScopeMenuItem - 600)
    {
        if (sourceEditActive) return;
        const bool track = pianoRoll.pitchScope() != PianoRollComponent::PitchScope::currentTrack;
        pianoRoll.setPitchScope(track ? PianoRollComponent::PitchScope::currentTrack : PianoRollComponent::PitchScope::focusedClip);
        if (preferences) preferences->setValue("ui.pitchScope", track ? "track" : "clip");
        const auto selected = pianoRoll.selectedNoteIds();
        selectedNoteId = selected.empty() ? juce::String{} : selected.front();
        refreshPitchScopeTitle(); refreshSpliceButton(); menuItemsChanged(); repaint();
        return;
    }
    const auto type = selectedEditorTrackType();
    if (!viewMenuItemEnabled(chosen, type)) return;
    if(sourceEditActive&&(chosen==5||chosen==7||chosen==8||chosen==14||chosen==15||chosen==16))return;
    if((chosen==8&&!viewOptions.pitchLine)||(chosen==5&&!viewOptions.tuningWaves))return;
    if(type==TrackType::hachi&&chosen==3){menuItemSelected(43,3);return;}
    if(type==TrackType::hachi&&!sourceEditActive&&viewOptions.cleanNotes&&(chosen==1||chosen==2||chosen==7))
    {
        auto& layer=chosen==1?viewOptions.cleanRange:chosen==2?viewOptions.cleanEnvelope:viewOptions.cleanOriginal;
        layer=!layer;
    }
    else viewOptions = afterViewMenuChoice(viewOptions, chosen, type);
    applyViewOptions();
    if (preferences != nullptr) storeViewOptions(*preferences, viewOptions);
    menuItemsChanged();
}

void MainComponent::setDrawLengthDivision(int division)
{
    pianoRoll.setDrawLengthDivision(division);
    if (preferences != nullptr)
        preferences->setValue("ui.drawLengthDivision", pianoRoll.drawLengthDivision());
}

juce::PopupMenu MainComponent::pitchPointModeMenu() const
{
    juce::PopupMenu menu;
    menu.addSectionHeader(utf8("标点编辑模式"));
    menu.addItem(1, utf8("普通标点编辑"), true, !pianoRoll.diffSingerPitchRestoreMode() && !pianoRoll.diffSingerPitchOffsetMode());
    menu.addItem(2, utf8("还原至初始音高线（DS）"), pianoRoll.diffSingerPitchRestoreAvailable(),
        pianoRoll.diffSingerPitchRestoreMode());
    menu.addItem(4, utf8("绘制偏移（DS）"), pianoRoll.diffSingerPitchOffsetAvailable(), pianoRoll.diffSingerPitchOffsetMode());
    if (!pianoRoll.diffSingerPitchRestoreAvailable())
        menu.addItem(3, utf8("需在 DS 轨道先生成 pitch，保存原始虚线参考"), false);
    return menu;
}

void MainComponent::selectPitchPointMode(int chosen)
{
    if (chosen != 1 && chosen != 2 && chosen != 4) return;
    if (chosen == 4 && !pianoRoll.diffSingerPitchOffsetAvailable()) return;
    if (chosen == 2 && !pianoRoll.diffSingerPitchRestoreAvailable()) return;
    closeEnvelopeLanes(); setSourceEditMode(false);
    pianoRoll.setTool(PianoRollComponent::Tool::points);
    viewOptions.pitchLine = true;
    applyViewOptions();
    if (preferences != nullptr) storeViewOptions(*preferences, viewOptions);
    pianoRoll.setDiffSingerPitchRestoreMode(chosen == 2);
    pianoRoll.setDiffSingerPitchOffsetMode(chosen == 4);
    setToolButton(pointButton);
}

void MainComponent::showPitchPointModeMenu(juce::Point<int> screenPosition)
{
    auto menu = pitchPointModeMenu(); menu.setLookAndFeel(&getLookAndFeel());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(
        {screenPosition.x, screenPosition.y, 1, 1}),
        [safe = juce::Component::SafePointer<MainComponent>(this)](int chosen)
        { if (safe != nullptr) safe->selectPitchPointMode(chosen); });
}

juce::PopupMenu MainComponent::flagEditModeMenu() const
{
    juce::PopupMenu menu;
    if (pianoRoll.diffSingerPitchOffsetAvailable()) {
        menu.addSectionHeader(utf8("DS 参数层"));
        menu.addItem(10,utf8("实参曲线（预测值 / 直接编辑）"));
        menu.addItem(11,utf8("FLAG 偏移 / 其他控制"));
        const bool local=!diffSingerBusy&&!pianoRoll.selectedNoteIds().empty();
        menu.addItem(12,utf8("局部重算实参（选中音符）"),local);
        menu.addItem(14,utf8("重新生成整轨实参"),!diffSingerBusy);
        menu.addItem(13,utf8("清除选中音符实参，恢复自动预测"),local);
        menu.addItem(15,utf8("清除整轨实参，恢复自动预测"),!diffSingerBusy);
        menu.addSeparator();
    }
    menu.addSectionHeader(utf8("FLAG 编辑模式"));
    menu.addItem(1, utf8("逐音符（控制点）"), true,
        pianoRoll.flagEditMode() == PianoRollComponent::FlagEditMode::perNote);
    menu.addItem(2, utf8("跨音符（连续绘制）"), true,
        pianoRoll.flagEditMode() == PianoRollComponent::FlagEditMode::continuous);
    menu.addSeparator();
    menu.addItem(3, utf8("连续绘制：当前轨道已开启 FLAG 的音符；Esc 取消本笔"), false);
    return menu;
}

juce::String MainComponent::validateDsScope(bool whole,const juce::String& noteId) const
{
    if(diffSingerBusy||sourceEditActive||importInProgress||communityDatasetImportBlocksProjectEdits()||exportBlocksProjectEdits())
        return utf8("编辑器忙，请稍后重试。");
    auto selected=pianoRoll.selectedNoteIds();
    if(noteId.isNotEmpty()&&std::find(selected.begin(),selected.end(),noteId)==selected.end())selected={noteId};
    if(!whole&&selected.empty())return utf8("请选中音符，或明确选择整轨操作。");
    const auto data=project.readSnapshot();std::set<juce::String> available;
    // A note-menu action belongs to the clicked note's track, as in the
    // generators below, even when another track still has the focus.
    const auto owns=[&](const TrackData& t){
        if(noteId.isEmpty())return t.id==selectedTrackId;
        return std::any_of(t.clips.begin(),t.clips.end(),[&](const auto& c){return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==noteId;});});
    };
    for(const auto& t:data->tracks)if(owns(t)&&trackIsDiffSinger(t)&&t.compose&&!t.accompaniment&&!t.scoreReferenceOnly&&!t.referenceOnly)
        for(const auto& c:t.clips)if(!c.muted)for(const auto& n:c.notes)if(!n.nativeUnpitched&&n.id.isNotEmpty()){
            if(!available.insert(n.id).second)return utf8("音符标识重复，请检查工程。");
        }
    if(available.empty()||(!whole&&std::any_of(selected.begin(),selected.end(),[&](const auto& id){return !available.contains(id);})))
        return utf8("所选音符不在当前 DiffSinger 轨道的可用片段内，请重新选择。");
    return {};
}

void MainComponent::requestDsGeneration(bool pitch,bool whole,const juce::String& noteId)
{
    if(const auto issue=validateDsScope(whole,noteId);issue.isNotEmpty()){showStatusText(issue,5000);return;}
    if(pitch)generateDiffSingerPitch(whole,noteId);else generateDiffSingerParameters(whole,noteId);
}

void MainComponent::selectFlagEditMode(int chosen)
{
    if (chosen>=10 && (!pianoRoll.diffSingerPitchOffsetAvailable() || diffSingerBusy)) return;
    if (chosen==14) {requestDsGeneration(false,true);return;}
    if (chosen==10) {showDiffSingerParameterLane(); return;}
    if (chosen==11) {pianoRoll.setDiffSingerParameterLayer(false);setEnvelopeLane(EnvelopeLane::flagCurve);return;}
    if (chosen==12) {requestDsGeneration(false,false);return;}
    if (chosen==13||chosen==15) {
        const auto revision=project.revisionNumber();
        if(const auto issue=validateDsScope(chosen==15);issue.isNotEmpty()){showStatusText(issue,5000);return;}
        const auto selected=pianoRoll.selectedNoteIds();
        std::map<juce::String,std::vector<FlagCurve>> empty;
        for(const auto data=project.readSnapshot();const auto& t:data->tracks) if(t.id==selectedTrackId && trackIsDiffSinger(t))
            for(const auto& c:t.clips)if(!c.muted)for(const auto& n:c.notes)
                if(!n.nativeUnpitched&&(chosen==15||std::find(selected.begin(),selected.end(),n.id)!=selected.end()))empty[n.id]={};
        project.applyDiffSingerParameters(revision,empty);return;
    }
    if (chosen != 1 && chosen != 2 && chosen != 4) return;
    if (chosen == 4 && !pianoRoll.diffSingerPitchOffsetAvailable()) return;
    pianoRoll.setFlagEditMode(chosen == 2 ? PianoRollComponent::FlagEditMode::continuous
                                         : PianoRollComponent::FlagEditMode::perNote);
    if (preferences != nullptr)
    {
        preferences->setValue("ui.continuousFlag", chosen == 2);
        preferences->saveIfNeeded();
    }
    statusLabel.setText(utf8(chosen == 2
        ? "FLAG 连续模式：拖动绘制当前轨道已开启 FLAG 的音符；Esc 取消本笔"
        : "FLAG 逐音符模式：单击加点、拖动控制点、右键编辑数值"), juce::dontSendNotification);
}

juce::PopupMenu MainComponent::autoCrossfadeModeMenu() const
{
    juce::PopupMenu menu;
    menu.addItem(1,utf8("直线"),true,!autoCrossfadeCurve);
    menu.addItem(2,utf8("曲线"),true,autoCrossfadeCurve);
    return menu;
}

void MainComponent::selectAutoCrossfadeMode(int chosen)
{
    if(chosen!=1&&chosen!=2)return;
    autoCrossfadeCurve=chosen==2;
    autoCrossfadeButton.setTooltip(utf8(autoCrossfadeCurve
        ? "自动交叉淡化：曲线。右键选择直线／曲线；左键对同轨两个音符的已有重叠区生成淡化，不移动音符。"
        : "自动交叉淡化：直线。右键选择直线／曲线；左键对同轨两个音符的已有重叠区生成淡化，不移动音符。"));
    if(preferences && preferences->getBoolValue("ui.autoCrossfadeCurve",false)!=autoCrossfadeCurve)
    {
        preferences->setValue("ui.autoCrossfadeCurve",autoCrossfadeCurve);
        preferences->saveIfNeeded();
    }
}

void MainComponent::showFlagEditModeMenu(juce::Point<int> screenPosition)
{
    auto menu = flagEditModeMenu();
    menu.setLookAndFeel(&getLookAndFeel());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(
        {screenPosition.x, screenPosition.y, 1, 1}),
        [safe=juce::Component::SafePointer<MainComponent>(this),document=project.documentIdentity(),track=selectedTrackId,selection=pianoRoll.selectedNoteIds()](int chosen)
        { if(safe&&safe->project.documentIdentity()==document&&safe->selectedTrackId==track&&safe->pianoRoll.selectedNoteIds()==selection)safe->selectFlagEditMode(chosen); });
}

void MainComponent::showDrawSettingsMenu(juce::Point<int> screenPosition)
{
    juce::PopupMenu units;
    const auto offered = PianoRollComponent::drawLengthDivisions();
    const auto current = pianoRoll.drawLengthDivision();
    for (std::size_t index = 0; index < offered.size(); ++index)
        units.addItem(static_cast<int>(index) + 1,
                      "1/" + juce::String(offered[index]) + utf8(" 小节"),
                      true, offered[index] == current);

    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    const auto notes = pianoRoll.drawAction() == PianoRollComponent::DrawAction::notes;
    menu.addItem(200, strings.text("draw.action.pitch"), true, !notes);
    menu.addItem(201, strings.text("draw.action.notes"), true, notes);
    if (notes)
    {
        menu.addSeparator();
        menu.addSubMenu(strings.text("draw.noteLength"), units);
    }
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea(
            juce::Rectangle<int>(screenPosition.x, screenPosition.y, 1, 1)),
        [safe = juce::Component::SafePointer<MainComponent>(this), offered](int chosen)
        {
            if (safe == nullptr) return;
            if (chosen == 200 || chosen == 201)
            {
                safe->pianoRoll.setDrawAction(chosen == 201 ? PianoRollComponent::DrawAction::notes
                    : PianoRollComponent::DrawAction::pitchCurve);
                if (safe->preferences) safe->preferences->setValue("ui.drawAction", chosen == 201 ? "notes" : "pitch-curve");
                safe->refreshTexts();
                return;
            }
            const auto index = static_cast<std::size_t>(chosen - 1);
            if (chosen > 0 && index < offered.size()) safe->setDrawLengthDivision(offered[index]);
        });
}

MainComponent::DeleteTarget MainComponent::deleteTargetFor(bool notesSelected,
                                                           bool clipSelected)
{
    if (notesSelected) return DeleteTarget::notes;
    if (clipSelected) return DeleteTarget::clip;
    return DeleteTarget::nothing;
}

void MainComponent::deleteSelectedClip()
{
    auto ids = timeline.selectedClipIds();
    if (ids.empty() && selectedClipId.isNotEmpty()) ids.push_back(selectedClipId);
    if (ids.empty()) return;
    const auto label = strings.text("clip.delete") + (ids.size() > 1 ? " (" + juce::String(static_cast<int>(ids.size())) + ")" : juce::String{});
    confirmDestructive(label, [this, ids] { project.removeClips(ids); });
}

void MainComponent::addOutputEngineMenu(juce::PopupMenu& menu, const juce::String& trackId)
{
    for (const auto& track : project.snapshot().tracks)
        if (track.id == trackId)
        {
            juce::PopupMenu engines;
            engines.addItem(101, strings.text("output.inherit"), true, track.outputEngine == UtauOutputEngine::inherit);
            engines.addItem(102, juce::String::fromUTF8("HiFisampler（PC-NSF-HiFiGAN）"), true, track.outputEngine == UtauOutputEngine::pcNsfHifigan);
            engines.addItem(103, strings.text("output.resampler"), true, track.outputEngine == UtauOutputEngine::resampler);
            menu.addSubMenu(strings.text("output.choose"), engines,
                trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track));
            menu.addSubMenu(strings.text("phonemizer.choose"), phonemizerMenu(track),
                trackUsesVoicebankSynthesis(track) && track.utauMode == UtauMode::classic && !trackIsDiffSinger(track));
            if(trackUsesVoicebankSynthesis(track)&&!trackIsDiffSinger(track))
                menu.addItem(108,strings.text("utau.pianoPreview"),canChangeEditor(track),track.utauPianoPreview);
            return;
        }
}

juce::PopupMenu MainComponent::phonemizerMenu(const TrackData& track)
{
    juce::PopupMenu menu;
    menu.addItem(104, strings.text("phonemizer.manual"), true, !track.chineseCvvc);
    menu.addItem(105, strings.text("phonemizer.zhCvvc"), true, track.chineseCvvc);
    juce::PopupMenu crossfade;
    crossfade.addItem(106,utf8("直线"),true,!track.cvvcCurveCrossfade);
    crossfade.addItem(107,utf8("曲线"),true,track.cvvcCurveCrossfade);
    menu.addSubMenu(utf8("默认交叉方式"),crossfade,track.chineseCvvc);
    return menu;
}

void MainComponent::showPhonemizerMenu()
{
    const auto data = project.snapshot();
    const auto track = std::find_if(data.tracks.begin(), data.tracks.end(),
        [this](const auto& t) { return t.id == selectedTrackId; });
    if (track == data.tracks.end() || !trackUsesVoicebankSynthesis(*track)
        || track->utauMode != UtauMode::classic || trackIsDiffSinger(*track)) return;
    auto menu = phonemizerMenu(*track);
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&phonemizerButton),
        [safe, trackId = track->id](int item)
        { if (safe != nullptr) safe->outputEngineItemChosen(item, trackId); });
}

bool MainComponent::outputEngineItemChosen(int result, const juce::String& trackId)
{
    if (result < 101 || result > 108) return false;
    const auto data = project.snapshot();
    const auto track = std::find_if(data.tracks.begin(), data.tracks.end(), [&](const auto& t) { return t.id == trackId; });
    if (track == data.tracks.end() || !trackUsesVoicebankSynthesis(*track) || trackIsDiffSinger(*track)) return true;
    if(result==108){if(canChangeEditor(*track))project.setTrackPianoPreview(trackId,!track->utauPianoPreview);return true;}
    if(result==106||result==107)
    {
        if(track->chineseCvvc&&track->utauMode==UtauMode::classic)project.setTrackCvvcCurveCrossfade(trackId,result==107);
        refreshProjectControls();return true;
    }
    if (result == 104 || result == 105)
    {
        if (track->utauMode != UtauMode::classic) return true;
        if (result == 105 && !track->voicebankDirectory.getChildFile("presamp.ini").existsAsFile())
        {
            showError(strings.text("phonemizer.missingPresamp"));
            return true;
        }
        project.setTrackChineseCvvc(trackId, result == 105);
        refreshProjectControls();
        return true;
    }
    if (result == 103) { showTrackResamplerSettings(trackId); return true; }
    if (result == 102 && !backend::NsfHifiganRenderer::modelAvailable(preferences != nullptr
        ? juce::File(preferences->getValue("algorithm.hifiganPath")) : juce::File{}))
    {
        showError(keyedText("error.hifisamplerModelMissing","HiFisampler（PC-NSF-HiFiGAN）模型未找到，请在设置中指定模型目录。"));
        return true;
    }
    // Retain alternate tool choices when temporarily switching to native NSF.
    project.setTrackOutputEngine(trackId, result == 101 ? UtauOutputEngine::inherit : UtauOutputEngine::pcNsfHifigan,
        result == 101 ? juce::File{} : track->outputResampler, result == 101 ? juce::File{} : track->outputWavtool);
    refreshProjectControls();
    return true;
}

bool MainComponent::canChangeEditor(const TrackData& track) const
{
    return track.compose&&!track.accompaniment&&!track.referenceOnly&&!track.scoreReferenceOnly
        &&!diffSingerBusy&&!sourceEditActive&&!pianoRoll.registrationViewActive()&&!spliceView
        &&!importInProgress&&!projectRegistrationBusy()&&!materialInputSession
        &&!communityDatasetImportBlocksProjectEdits()&&!exportBlocksProjectEdits();
}

void MainComponent::addEditorTypeMenu(juce::PopupMenu& menu,const TrackData& track)
{
    juce::PopupMenu types;
    const auto type=effectiveTrackType(track);
    if(track.compose&&!track.accompaniment&&!track.referenceOnly&&!track.scoreReferenceOnly){
        if(type==TrackType::diffSinger)
            menu.addItem(switchToUtau,strings.text("track.toUtau"),canChangeEditor(track));
        else if(type==TrackType::utau)
            menu.addItem(switchToDiffSinger,strings.text("track.toDiffSinger"),canChangeEditor(track));
    }
    types.addItem(editorTypeFirst,"HachiShifter",true,type==TrackType::hachi);
    for(int i=0;i<3;++i)types.addItem(editorTypeFirst+1+i,i==0?juce::String("UTAU"):i==1?utf8("界•UTAU"):utf8("谋•UTAU"),
        true,type==TrackType::utau&&utauModePickerItem(track.utauMode)==7+i);
    types.addItem(editorTypeLast,"DiffSinger",true,type==TrackType::diffSinger);
    menu.addSubMenu(strings.text("track.changeEditor"),types,canChangeEditor(track));
}

void MainComponent::selectTrackEditor(const juce::String& id,int item)
{
    if(item<editorTypeFirst||item>switchToDiffSinger||id.isEmpty())return;
    const auto view=project.readSnapshot();
    const auto track=std::find_if(view->tracks.begin(),view->tracks.end(),[&](const auto& t){return t.id==id;});
    if(track==view->tracks.end()||!canChangeEditor(*track)){refreshProjectControls();return;}
    const auto current=effectiveTrackType(*track);
    if((item==switchToUtau&&current!=TrackType::diffSinger)
        ||(item==switchToDiffSinger&&current!=TrackType::utau))return;
    const auto type=item==editorTypeFirst?TrackType::hachi:
        (item==editorTypeLast||item==switchToDiffSinger)?TrackType::diffSinger:TrackType::utau;
    const bool exchange=(current==TrackType::diffSinger&&type==TrackType::utau)
        ||(current==TrackType::utau&&type==TrackType::diffSinger);
    std::optional<UtauMode> mode;
    if(type==TrackType::utau&&item!=switchToUtau){
        mode=utauModeForPickerItem(7+item-editorTypeFirst-1);
        if(!mode)return;
    }
    project.setTrackEditingType(id,type,{},mode,exchange);
    project.dispatchPendingMessages();refreshProjectControls();refreshSelectedNoteParameter();resized();
}

void MainComponent::showOutputEngineMenu(const juce::String& trackId, juce::Point<int> at)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    addOutputEngineMenu(menu, trackId);
    for(const auto view=project.readSnapshot();const auto& track:view->tracks)if(track.id==trackId)addEditorTypeMenu(menu,track);
    menu.addItem(duplicateTrackMenuItem,strings.text("track.duplicate"),!communityDatasetImportBlocksProjectEdits()&&!exportBlocksProjectEdits());
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ at.x, at.y, 1, 1 }),
        [safe, trackId,document=project.documentIdentity()](int item) {
            if(!safe||safe->project.documentIdentity()!=document)return;
            if(item>=editorTypeFirst&&item<=switchToDiffSinger)safe->selectTrackEditor(trackId,item);
            else if(item==duplicateTrackMenuItem)safe->duplicateTrackFromMenu(trackId);
            else safe->outputEngineItemChosen(item,trackId);
        });
}

void MainComponent::showTrackResamplerSettings(const juce::String& trackId)
{
    for (const auto& track : project.trackListSnapshot().tracks)
        if (track.id == trackId)
        {
            auto panel = std::make_unique<UtauOutputEnginePanel>(strings, track.name,
                track.outputResampler, track.outputWavtool);
            juce::Component::SafePointer<MainComponent> safe(this);
            panel->onApply = [safe, trackId,document=project.documentIdentity()](const auto& resampler, const auto& wavtool)
            {
                if (safe && safe->project.documentIdentity()==document) {
                    if(resampler!=juce::File{}&&AudioEngine::configuredUtauResampler(resampler.getFullPathName())==juce::File{}){
                        safe->showError(safe->strings.text("output.invalidTool"));return;
                    }
                    safe->project.setTrackOutputEngine(trackId, UtauOutputEngine::resampler, resampler, wavtool);
                    safe->refreshProjectControls();
                }
            };
            juce::DialogWindow::LaunchOptions options;
            options.dialogTitle = strings.text("output.resampler");
            options.dialogBackgroundColour = Palette::panel;
            options.content.setOwned(panel.release());
            options.componentToCentreAround = this;
            options.useNativeTitleBar = true;
            options.escapeKeyTriggersCloseButton = true;
            options.resizable = true;
            windowLayout::launchDialog(options);
            return;
        }
}

juce::PopupMenu MainComponent::clipContextMenu(const juce::String& clipId, double seconds)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addItem(1, strings.text("clip.split"), project.canSplitClip(clipId, seconds));
    menu.addItem(2, strings.text("clip.merge"), timeline.isClipSelected(clipId)
        && project.canMergeClips(timeline.selectedClipIds()));
    const auto data = project.snapshot();
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId)
            {
                menu.addSeparator();
                const bool editable=!track.scoreReferenceOnly&&!exportBlocksProjectEdits()&&!communityDatasetImportBlocksProjectEdits();
                menu.addItem(7,strings.text("clip.editLength"),editable);
                menu.addItem(8,strings.text("clip.muteToggle"),editable,clip.requestedMute());
                if (track.accompaniment)
                    menu.addItem(recogniseTempoMenuItem, strings.text("tempo.recognise"), AccompanimentTempoTask::canAnalyse(clip));
                menu.addItem(3, strings.text(clip.showNoteHints ? "clip.stopNoteHints" : "clip.startNoteHints"),
                    clip.showNoteHints || (track.compose && !track.accompaniment && !clip.notes.empty()));
                if (trackShowsAllNativeRegions(track))
                {
                    const auto sources = clipSourceRegions(clip);
                    menu.addItem(5, strings.text("clip.markUnpitched"),
                        std::any_of(sources.begin(), sources.end(),
                            [](const auto* part) { return part->sourceFile.existsAsFile(); }));
                }
                addOutputEngineMenu(menu, track.id);
                if (!trackShowsAllNativeRegions(track))
                    menu.addItem(4, strings.text(clip.showNormalDisplay ? "clip.stopNormalDisplay" : "clip.startNormalDisplay"),
                        clip.showNormalDisplay || (track.compose && !track.accompaniment));
            }
    return menu;
}

void MainComponent::clipContextMenuItemChosen(int result, const juce::String& clipId, double seconds)
{
    if((result==7||result==8)&&(exportBlocksProjectEdits()||communityDatasetImportBlocksProjectEdits()))return;
    if(result==7){showClipLengthDialog(clipId);return;}
    if (result == recogniseTempoMenuItem) { showAccompanimentTempo(clipId); return; }
    if (result == 5)
    {
        project.markNativeUnpitchedRegions(clipId);
        focusClip(clipId);
        return;
    }
    if (result >= 101 && result <= 108)
    {
        for (const auto& track : project.snapshot().tracks)
            for (const auto& clip : track.clips)
                if (clip.id == clipId) { outputEngineItemChosen(result, track.id); return; }
        return;
    }
    if (result == 3 || result == 4 || result==8)
    {
        const auto data = project.snapshot();
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips)
                if (clip.id == clipId)
                {
                    if (result == 3) project.setClipNoteHints(clipId, !clip.showNoteHints);
                    else if(result==8){if(!track.scoreReferenceOnly)project.setClipMuted(clipId,!clip.requestedMute());}
                    else project.setClipNormalDisplay(clipId, !clip.showNormalDisplay);
                    return;
                }
        return;
    }
    if (result == 2 && timeline.isClipSelected(clipId))
    {
        const auto merged = project.mergeClips(timeline.selectedClipIds());
        if (merged.isNotEmpty())
        {
            timeline.setSelectedClips({merged});
            focusClip(merged);
        }
        return;
    }
    if (result != 1) return;
    const auto right = project.splitClip(clipId, seconds);
    // The original (left) piece keeps its id and the timeline highlight.
    if (right.isNotEmpty()) focusClip(clipId);
}

std::unique_ptr<juce::AlertWindow> MainComponent::makeClipLengthDialog(const juce::String& clipId)
{
    const auto revision=project.revisionNumber();
    for (const auto view = project.readSnapshot(); const auto& track : view->tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId&&!track.scoreReferenceOnly)
            {
                auto dialog=std::make_unique<ClipEditDialog>(strings,track,clip,this);
                dialog->openedRevision=revision;return dialog;
            }
    return {};
}

bool MainComponent::applyClipLengthText(const juce::String& clipId, const juce::String& text)
{
    const auto requested = clipLengthSeconds(text);
    if (!requested) return false;
    for (const auto view = project.readSnapshot(); const auto& track : view->tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId)
            {
                if (text.trim() == juce::String(clip.durationSeconds, 6)) return true;
                return project.setClipEditableLength(clipId, *requested);
            }
    return false;
}

void MainComponent::showClipLengthDialog(const juce::String& clipId)
{
    auto owned = makeClipLengthDialog(clipId);
    if (!owned) return;
    auto* dialog = owned.release();
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, dialog, clipId](int result)
    {
        juce::String error;
        const bool applied = safe == nullptr || result != 1 || safe->applyClipEditDialog(clipId, *dialog, error);
        delete dialog;
        if (safe != nullptr && !applied) safe->showError(error);
    }), false);
}

bool MainComponent::applyClipEditDialog(const juce::String& clipId, const juce::AlertWindow& window, juce::String& error)
{
    const auto* dialog = dynamic_cast<const ClipEditDialog*>(&window);
    error = strings.text("clip.lengthInvalid");
    if(!dialog||exportBlocksProjectEdits()||communityDatasetImportBlocksProjectEdits())return false;
    const auto text=dialog->getTextEditorContents("length").trim();
    const auto requested=clipLengthSeconds(text);if(!requested)return false;
    if(dialog->openedRevision!=project.revisionNumber()){error=utf8("工程已更改，请重新打开片段编辑窗口。");return false;}
    for (const auto view = project.readSnapshot(); const auto& track : view->tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId && track.id == dialog->trackId)
            {
                const bool canChoose = dialog->canChooseOutput && trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track);
                const auto engine = dialog->selectedEngine();
                const auto resampler = engine == UtauOutputEngine::inherit ? juce::File{} : dialog->resampler;
                const auto wavtool = engine == UtauOutputEngine::inherit ? juce::File{} : dialog->wavtool;
                const bool outputChanged = canChoose && (engine != track.outputEngine
                    || (engine != UtauOutputEngine::inherit && (resampler != track.outputResampler || wavtool != track.outputWavtool)));
                // Validate both drafts before changing either the range or the engine.
                if (outputChanged && engine == UtauOutputEngine::pcNsfHifigan
                    && !backend::NsfHifiganRenderer::modelAvailable(preferences != nullptr
                        ? juce::File(preferences->getValue("algorithm.hifiganPath")) : juce::File{}))
                { error = utf8("HiFisampler（PC-NSF-HiFiGAN）模型未找到，请在设置中指定模型目录。"); return false; }
                if (outputChanged && engine == UtauOutputEngine::resampler
                    && ((resampler != juce::File{} && AudioEngine::configuredUtauResampler(resampler.getFullPathName())==juce::File{}) || (wavtool != juce::File{} && !wavtool.existsAsFile())))
                { error = strings.text("output.invalidTool"); return false; }
                std::optional<ProjectModel::ClipOutputDraft> output;
                if(outputChanged)output=ProjectModel::ClipOutputDraft{engine,resampler,wavtool};
                const auto length=text==juce::String(clip.durationSeconds,6)?clip.durationSeconds:*requested;
                if(!project.setClipEditableLength(clipId,length,output,dialog->openedRevision))return false;
                refreshProjectControls(); error.clear(); return true;
            }
    return false;
}

void MainComponent::showAccompanimentTempo(const juce::String& clipId)
{
    // One model task at a time in this window. A second click raises its
    // existing result/progress window rather than starting duplicate work.
    if (tempoWindows.showExisting("accompaniment-tempo")) return;
    const auto data = project.snapshot();
    for (const auto& track : data.tracks)
        if (track.accompaniment)
            for (const auto& clip : track.clips)
                if (clip.id == clipId && AccompanimentTempoTask::canAnalyse(clip))
                {
                    juce::DialogWindow::LaunchOptions options;
                    options.dialogTitle = strings.text("tempo.recognise");
                    options.dialogBackgroundColour = Palette::panel;
                    options.content.setOwned(new AccompanimentTempoPanel(strings, clip));
                    options.componentToCentreAround = this;
                    options.useNativeTitleBar = true;
                    options.escapeKeyTriggersCloseButton = true;
                    options.resizable = false;
                    tempoWindows.show(options, "accompaniment-tempo");
                    return;
                }
}

juce::PopupMenu MainComponent::trackAreaMenu(std::optional<TimelineComponent::Anchor> anchor)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addItem(1,strings.text("New HachiShifter track"));
    menu.addItem(861,strings.text("New UTAU track"));
    menu.addItem(862,strings.text("New DiffSinger track"));
    // Somewhere to keep a reference vocal or a backing take: audible while it
    // is the track in hand, silent whenever anything else is playing.
    menu.addItem(3, strings.text("track.newReference"));
    menu.addItem(accompanimentTrackMenuItem, strings.text("track.newAccompaniment"));
    menu.addItem(importMidiTrackMenuItem, strings.text("track.importMidi"));
    if (anchor)
    {
        menu.addSeparator();
        addOutputEngineMenu(menu, anchor->trackId);
        for(const auto view=project.readSnapshot();const auto& track:view->tracks)if(track.id==anchor->trackId)addEditorTypeMenu(menu,track);
        menu.addItem(emptyTuningClipMenuItem,strings.text("clip.addEmptyTuning"),
            project.canAddEmptyTuningClip(anchor->trackId,anchor->seconds));
        menu.addSeparator();
    }
    // Named for the selected track rather than for the click, because the
    // click landed on the space between tracks and points at none of them --
    // and a right-click there deliberately leaves the selection alone.
    menu.addItem(duplicateTrackMenuItem,strings.text("track.duplicate"),(anchor||selectedTrackId.isNotEmpty())&&!communityDatasetImportBlocksProjectEdits()&&!exportBlocksProjectEdits());
    menu.addItem(2, strings.text("track.delete"), selectedTrackId.isNotEmpty());
    return menu;
}

void MainComponent::trackAreaMenuItemChosen(int chosen, std::optional<TimelineComponent::Anchor> anchor)
{
    if(chosen>=editorTypeFirst&&chosen<=switchToDiffSinger){if(anchor)selectTrackEditor(anchor->trackId,chosen);return;}
    if (anchor && outputEngineItemChosen(chosen, anchor->trackId)) return;
    if(chosen==duplicateTrackMenuItem){duplicateTrackFromMenu(anchor?anchor->trackId:selectedTrackId);return;}
    if (chosen == emptyTuningClipMenuItem)
    {
        if (!anchor) return;
        const auto clip = project.addEmptyTuningClip(anchor->trackId,anchor->seconds);
        if (clip.isEmpty()) return;
        // Refresh the lane snapshot before selecting the newly created id.
        project.dispatchPendingMessages();
        if (sourceEditActive) setSourceEditMode(false);
        pianoRoll.clearNoteSelection();selectedNoteId.clear();
        focusClip(clip);
        pianoViewport.setViewPosition(std::max(0,pianoRoll.pixelForSeconds(anchor->seconds)-58),pianoViewport.getViewPositionY());
        return;
    }
    // A melodic track, which is what the app makes by default and what
    // ProjectModel::addTrack assumes; the Track menu still offers the audio
    // kind explicitly for the times that is not what is wanted.
    if (chosen == 1) addTrackFromMenu(TrackType::hachi);
    else if(chosen==861)addTrackFromMenu(TrackType::utau);
    else if(chosen==862)addTrackFromMenu(TrackType::diffSinger);
    else if (chosen == 3) addReferenceTrackFromMenu();
    else if (chosen == accompanimentTrackMenuItem) addAccompanimentTrackFromMenu();
    else if (chosen == importMidiTrackMenuItem) importMidiTrack();
    else if (chosen == 2) deleteSelectedTrack();
}

void MainComponent::showTrackAreaMenu(juce::Point<int> screenPosition, std::optional<TimelineComponent::Anchor> anchor)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    trackAreaMenu(anchor).showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea(
            juce::Rectangle<int>(screenPosition.x, screenPosition.y, 1, 1)),
        [safe,anchor,document=project.documentIdentity()](int chosen) { if (safe&&safe->project.documentIdentity()==document) safe->trackAreaMenuItemChosen(chosen,anchor); });
}

std::vector<MainComponent::MenuItemState> MainComponent::diagnosticTrackAreaMenu()
{
    std::vector<MenuItemState> items;
    auto menu = trackAreaMenu();
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().itemID != 0)
            items.push_back({ item.getItem().itemID, item.getItem().text, item.getItem().isEnabled });
    return items;
}

void MainComponent::importMidiTrack()
{
    chooser = std::make_unique<juce::FileChooser>(strings.text("track.importMidi"), juce::File{},
                                                  "*.mid;*.midi");
    chooser->launchAsync(juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& selected)
        {
            const auto file = selected.getResult();
            if (file != juce::File{}) importMidiTrackFrom(file);
        });
}

void MainComponent::importMidiTrackFrom(const juce::File& file)
{
    juce::String error;
    const auto choices = ProjectModel::midiTrackChoices(file, error);
    if (choices.empty())
    {
        showError(strings.text("error.midi") + "\n" + error);
        return;
    }
    // One track with notes -- a type 0 file, or a type 1 file whose other
    // track only holds the tempo -- leaves nothing to ask.
    if (choices.size() == 1)
    {
        addMidiTrackFrom(file, choices.front().index);
        return;
    }
    // By the name the track gives itself; one without a name by its place in
    // the file, which counts the tempo track too, as a sequencer shows it.
    juce::StringArray labels;
    for (const auto& choice : choices)
        labels.add((choice.name.isNotEmpty()
                        ? choice.name
                        : strings.text("dialog.midiTrackLabel") + " " + juce::String(choice.index + 1))
                   + "  (" + juce::String(choice.noteCount) + " "
                   + strings.text("dialog.midiTrackNotes") + ")");
    auto* dialog = new juce::AlertWindow(strings.text("dialog.midiTrackTitle"),
        file.getFileName() + "\n" + strings.text("dialog.midiTrackMessage"),
        juce::MessageBoxIconType::QuestionIcon);
    dialog->addComboBox("track", labels, strings.text("dialog.midiTrackLabel"));
    if (auto* box = dialog->getComboBoxComponent("track")) box->setSelectedItemIndex(0);
    dialog->addButton(strings.text("dialog.import"), 1,
                      juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(strings.text("dialog.cancel"), 0,
                      juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create(
            [safe, dialog, file, choices](int result)
            {
                const auto* box = dialog->getComboBoxComponent("track");
                const auto picked = box != nullptr ? box->getSelectedItemIndex() : -1;
                if (safe != nullptr && result == 1 && picked >= 0
                    && picked < static_cast<int>(choices.size()))
                    safe->addMidiTrackFrom(file, choices[static_cast<std::size_t>(picked)].index);
                delete dialog;
            }), false);
}

void MainComponent::addMidiTrackFrom(const juce::File& file, int trackIndex)
{
    const auto document = project.documentIdentity();
    const auto revision = project.revisionNumber();
    auto previous = project.snapshot();
    const auto firstNewTrack = previous.tracks.size();
    ProjectModel staged;
    staged.resetDocument(std::move(previous));
    juce::String error;
    const bool parsed = trackIndex < 0 ? staged.addMidiFile(file, error)
        : staged.addMidiTrack(file, trackIndex, error).isNotEmpty();
    if (!parsed)
    {
        showError(strings.text("error.midi") + "\n" + error);
        return;
    }
    auto result = staged.snapshot();
    // Both MIDI parsers append only non-empty, directly editable UTAU tracks.
    // Focus the first one without creating a native reference/tuning pair.
    const auto& first = result.tracks[firstNewTrack];
    const auto firstLane = first.id;
    const auto importedName = trackIndex >= 0 ? first.name : juce::String{};
    if (!project.replaceIfCurrent(std::move(result), document, revision))
    {
        showStatusText(strings.text("status.ustImportStale"), 5000);
        return;
    }
    // Splice editing is native-only. Switch only after a successful import.
    if (spliceView) setSpliceView(false);
    focusImportedLane(firstLane, {});
    if (importedName.isNotEmpty())
        statusLabel.setText(strings.text("status.midiTrackImported") + importedName, juce::dontSendNotification);
}
void MainComponent::refreshStretchAlgorithmItems(int preferredId)
{
    const auto previous = preferredId > 0 ? preferredId : stretchAlgorithm.getSelectedId();
    const auto items = stretchAlgorithmItemsFor(pitchAlgorithm.getSelectedId());
    stretchAlgorithm.clear(juce::dontSendNotification);
    for (const auto item : items)
        stretchAlgorithm.addItem(strings.text(
            item == 2 ? "algo.stretch.nsfVariableMel"
            : item == 3 ? "algo.stretch.loop"
            : item == 4 ? "algo.stretch.soundTouch"
            : item == 7 ? "algo.stretch.wcsNonLoop"
            : item == 6 ? "algo.stretch.hifiShifterMel"
            : item == 5 ? "algo.stretch.nsfShiftThenSplice"
            : "algo.stretch.melodyneHybrid"), item);
    // Keep the current choice only if it survived into the new list.  It often
    // does not: switching backend can take away the very clock that was
    // selected, and the caller resets the track to Melodyne Hybrid when the
    // selection moves.  Melodyne Hybrid is item 1 everywhere, so a picker that
    // is about to be hidden still reports a sane, harmless id.
    const auto kept = previous > 0 && stretchAlgorithm.indexOfItemId(previous) >= 0;
    stretchAlgorithm.setSelectedId(kept ? previous : 1, juce::dontSendNotification);
    stretchAlgorithm.setTooltip(stretchAlgorithm.getSelectedId()==7
        ? strings.text("algo.stretch.wcsNonLoop") + "\n" + strings.text("algo.stretch.wcsNonLoopHelp")
        : strings.text("algo.stretch"));
}

void MainComponent::diagnosticPressTool(PianoRollComponent::Tool wanted)
{
    // Through the button's own handler, so the check follows the path a click
    // follows and not a shortcut around it.
    juce::Button* button = &noteEditButton;
    if (wanted == PianoRollComponent::Tool::points) button = &pointButton;
    else if (wanted == PianoRollComponent::Tool::draw) button = &drawButton;
    else if (wanted == PianoRollComponent::Tool::line) button = &lineButton;
    else if (wanted == PianoRollComponent::Tool::trim) button = &trimButton;
    else if (wanted == PianoRollComponent::Tool::timeHandle) button=&timeHandleButton;
    else if (wanted == PianoRollComponent::Tool::attackTiming) button=&attackParamButton;
    else if (wanted == PianoRollComponent::Tool::noteSeparation) button = &separationButton;
    else if (wanted == PianoRollComponent::Tool::noteSeparationType) button = &separationTypeButton;
    if (button->onClick) button->onClick();
}

PianoRollComponent::Tool MainComponent::diagnosticTool() const
{
    return pianoRoll.currentTool();
}

void MainComponent::diagnosticRefreshControls()
{
    refreshProjectControls();
}

MainComponent::EnvelopePresetLayout MainComponent::diagnosticEnvelopePresetLayout(juce::Image* preview)
{
    // UTAU in the picker, which is what the row keys its UTAU tools off, and
    // the row laid out again.
    pitchAlgorithm.setSelectedId(7, juce::dontSendNotification);
    resized();
    EnvelopePresetLayout layout;
    if(envelopePresetMenu.isVisible())layout.picker=envelopePresetMenu.getBounds();
    for(int i=0;i<envelopePresetMenu.getNumItems();++i)layout.items.add(envelopePresetMenu.getItemText(i));
    if(preview!=nullptr)
    {
        *preview=juce::Image(juce::Image::RGB,332,68*envelopePresetMenu.getNumItems(),true);
        juce::Graphics g(*preview);
        int y=0;
        for(juce::PopupMenu::MenuItemIterator it(*envelopePresetMenu.getRootMenu());it.next();)
            if(auto* item=it.getItem().customComponent.get())
            {
                int width=0,height=0;item->getIdealSize(width,height);
                item->setLookAndFeel(&getLookAndFeel());item->setSize(width,height);
                g.drawImageAt(item->createComponentSnapshot(item->getLocalBounds(),true,2.0f),0,y);
                item->setLookAndFeel(nullptr);y+=height*2;
            }
    }
    layout.viewMenu = {}; // Display controls now live only in the main View menu.
    layout.rightControlsStart = pianoViewport.getRight() - 4;
    return layout;
}

bool MainComponent::diagnosticHasEditorViewItems()
{
    auto menu = getMenuForIndex(3, strings.text("menu.view"));
    std::set<int> found;
    for (juce::PopupMenu::MenuItemIterator it(menu,true); it.next();)
        if (viewEntryForChoice(it.getItem().itemID - 600)) found.insert(it.getItem().itemID);
    return found.contains(601)&&found.contains(602)&&found.contains(604)&&found.contains(606)
        &&(selectedEditorTrackType()==TrackType::hachi?found.contains(614)&&found.contains(616):found.contains(603)&&found.contains(609));
}

void MainComponent::diagnosticRefreshTexts()
{
    refreshTexts();
}

bool MainComponent::diagnosticIntegratedLayout(const juce::File& directory)
{
    directory.createDirectory();
    const auto id = project.addTrack("Integrated UTAU", true);
    project.setTrackPitchAlgorithm(id, PitchAlgorithm::utau);
    const auto clip = project.addClip(id, 0.0, 4.0);
    for (int i = 0; i < 6; ++i)
    {
        const auto note = project.addNote(clip, 0.5 + i * 0.5, 0.5, 60.0f + (i % 3) * 2.0f);
        project.setNoteLabel(note, "a");
    }
    project.dispatchPendingMessages();
    pianoRoll.diagnosticRefresh();
    diagnosticSelectTrack(id);
    if (!assetManagerVisible) showAssetManager();
    auto ok = true;
    for (const auto& theme : { juce::String("dark"), juce::String("light") })
    {
        preferences->setValue("ui.theme", theme);
        applyPreferences();
        refreshTexts();
        for (const auto width : { 1280, 1600 })
        {
            setSize(width, 800);
            diagnosticSelectTrack(id);
            resized();
            const auto edge = assetManager->getX();
            // Use both UTAU rows before hiding actions behind More.
            const auto overflowed=[&](juce::Component& c){return std::find(overflowComponents.begin(),overflowComponents.end(),&c)!=overflowComponents.end();};
            ok=ok && envelopePresetMenu.isVisible() && (overflowed(envelopePresetMenu)
                || (envelopePresetMenu.getWidth()==110 && envelopePresetMenu.getRight()<=edge));
            ok = ok && diagnosticHasEditorViewItems() && editBarRows==2
                && !overflowed(flagCurveButton) && flagCurveButton.getRight()<=edge && flagCurveButton.getWidth()>0
                && flagCurveButton.getY()==tuneViewButton.getY()+36 && flagCurveButton.getBottom()<=pianoViewport.getY();
            auto file = directory.getChildFile("integrated-" + theme + "-" + juce::String(width) + ".png");
            file.deleteFile();
            if (auto stream = file.createOutputStream())
            {
                juce::PNGImageFormat png;
                ok = png.writeImageToStream(createComponentSnapshot(getLocalBounds()), *stream) && ok;
            }
            else ok = false;
        }
    }
    return ok;
}

bool MainComponent::diagnosticGui198Layout(const juce::File& directory, juce::String& report)
{
    directory.createDirectory();
    const auto id = project.addTrack("GUI198 native", true);
    project.addClip(id, 0.0, 4.0);
    project.dispatchPendingMessages();pianoRoll.diagnosticRefresh();diagnosticSelectTrack(id);
    auto ok = true;
    const auto check = [&](const juce::String& name, bool pass){ ok &= pass; report << name << "=" << (pass ? "PASS" : "FAIL") << "\n"; };
    // Physical sizes at OS 125% x app 1.25 => logical = physical / 1.5625.
    const std::vector<std::pair<int,int>> sizes{ {819,486}, {874,492}, {1229,666}, {1600,900} };
    for (const auto language : { 1, 2, 3, 4, 5 })
        for (const auto& theme : { juce::String("dark"), juce::String("light") })
            for (const bool dock : { false, true })
            {
                preferences->setValue("ui.language", language); preferences->setValue("ui.theme", theme);
                applyPreferences(); refreshTexts(); setTrackSettingsVisible(dock);
                for (const auto& [w, h] : sizes)
                {
                    setSize(w, h); diagnosticSelectTrack(id); resized();
                    // The menu bar refreshes on the (unpumped here) async updater.
                    menuBar.menuBarItemsChanged(this); updatePositionLabel();
                    const auto tag = "lang" + juce::String(language) + "-" + theme + (dock ? "-dock-" : "-") + juce::String(w) + "x" + juce::String(h);
                    check(tag + "_edit_bar_single_row", editBarRows == 1);
                    bool inside = true, disjoint = true;
                    std::vector<juce::Rectangle<int>> boxes;
                    for (auto* c : placedEditBarComponents) if (c->isVisible() && !c->getBounds().isEmpty()) boxes.push_back(c->getBounds());
                    if (trackSettingsButton.isVisible()) boxes.push_back(trackSettingsButton.getBounds());
                    if (moreActionsButton.isVisible()) boxes.push_back(moreActionsButton.getBounds());
                    for (std::size_t i = 0; i < boxes.size(); ++i)
                    {
                        inside &= boxes[i].getX() >= 0 && boxes[i].getRight() <= getWidth();
                        for (std::size_t j = i + 1; j < boxes.size(); ++j) disjoint &= !boxes[i].intersects(boxes[j]);
                    }
                    check(tag + "_edit_bar_controls_inside_and_not_overlapping", inside && disjoint);
                    check(tag + "_status_bar_visible_inside", statusLabel.isVisible() && statusLabel.getBottom() <= getHeight() && statusLabel.getHeight() >= 18);
                    check(tag + "_position_visible", positionLabel.isVisible() && positionLabel.getWidth() >= 80 && positionLabel.getRight() <= getWidth());
                    bool transportInside = true;
                    for (auto* c : std::initializer_list<juce::Component*>{ &bpmEditor,&beatsEditor,&gridSelector,&stretchSelector,&scaleSelector,&stopButton,&playButton,&followButton,&collapseTracksButton })
                        transportInside &= c->getWidth() > 0 && c->getRight() <= getWidth();
                    check(tag + "_transport_controls_on_screen", transportInside);
                    check(tag + "_piano_has_room", pianoViewport.getHeight() >= 120);
                    if (dock) check(tag + "_dock_inside", trackSettingsPanel.isVisible() && trackSettingsPanel.getRight() <= getWidth() && trackSettingsPanel.getWidth() >= 200);
                    report << tag << " overflow=" << diagnosticOverflowItems().joinIntoString("|") << "\n";
                    auto file = directory.getChildFile("gui198-" + tag + ".png"); file.deleteFile();
                    if (auto stream = file.createOutputStream()) { juce::PNGImageFormat png; ok = png.writeImageToStream(createComponentSnapshot(getLocalBounds()), *stream) && ok; }
                }
            }
    setTrackSettingsVisible(false);
    {
        // Adaptive arrangement split and splitter double-click maximize.
        setSize(1229, 666); panelSplitManual = false; tracksCollapsed = false; resized();
        const auto span = static_cast<float>(timelineViewport.getHeight() + pianoViewport.getHeight());
        const auto ratio = static_cast<float>(timelineViewport.getHeight()) / std::max(1.f, span);
        check("adaptive_split_within_20_50_percent", ratio >= 0.19f && ratio <= 0.51f);
        const auto before = pianoViewport.getHeight();
        const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), panelSplitter.getLocalBounds().getCentre().toFloat(),
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0, &panelSplitter, &panelSplitter,
            juce::Time::getCurrentTime(), panelSplitter.getLocalBounds().getCentre().toFloat(), juce::Time::getCurrentTime(), 2, false);
        mouseDoubleClick(click);
        check("splitter_double_click_maximizes_editor", tracksCollapsed && pianoViewport.getHeight() > before);
        setTracksCollapsed(false);
        check("second_toggle_restores_arrangement", !tracksCollapsed && timelineViewport.isVisible() && pianoViewport.getHeight() == before);
    }
    // B-2 / C-3: the two entries this round added or moved, driven the way a
    // user drives them. A lane needs no model pack, voicebank library or
    // decodable media for these gates -- the menu's own predicate, the
    // destructive confirmation, and which code the dispatch reaches are what is
    // under test here; the measurement itself is AnalysisService's, already
    // shared with MCP.
    {
        const auto media = directory.getChildFile("entry-gate-media.wav");
        media.replaceWithText("RIFF0000WAVEfmt ");
        const auto fixture = [media]
        {
            ProjectData data;
            TrackData track; track.id = "entry-gate-track"; track.name = "Entry gate"; track.compose = true;
            ClipData clip; clip.id = "entry-gate-clip"; clip.sourceFile = media;
            clip.durationSeconds = clip.sourceDurationSeconds = 1.0;
            NoteData note; note.id = "entry-gate-note"; note.label = "a"; note.durationSeconds = 1.0;
            note.midiNote = note.sourceMidiCenter = 60.0f; clip.notes = { note };
            track.clips = { clip };
            data.tracks = { track };
            return data;
        };
        const auto menuEntry = [this](bool& present, bool& enabled, juce::String& caption)
        {
            juce::PopupMenu menu = getMenuForIndex(2, {});
            for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
                if (item.getItem().itemID == reanalyseSourcePitchMenuItem)
                { present = true; enabled = item.getItem().isEnabled; caption = item.getItem().text; }
        };
        project.resetDocument(fixture()); project.dispatchPendingMessages();
        selectedTrackId = "entry-gate-track"; selectedClipId = "entry-gate-clip";
        {
            bool present = false, enabled = false; juce::String caption;
            menuEntry(present, enabled, caption);
            check("b2_track_menu_offers_source_pitch_reanalysis", present
                && caption == strings.text("track.reanalyseSourcePitch"));
            check("b2_reanalysis_entry_enabled_for_readable_media", enabled);
        }
        project.resetDocument(ProjectData{}); project.dispatchPendingMessages();
        selectedTrackId.clear(); selectedClipId.clear();
        {
            bool present = false, enabled = false; juce::String caption;
            menuEntry(present, enabled, caption);
            check("b2_reanalysis_entry_unavailable_without_readable_media", !present || !enabled);
        }
        project.resetDocument(fixture()); project.dispatchPendingMessages();
        selectedTrackId = "entry-gate-track"; selectedClipId = "entry-gate-clip";
        const auto armedRevision = project.revisionNumber();
        menuItemSelected(reanalyseSourcePitchMenuItem, 2);
        auto* confirmation = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        juce::StringArray confirmationButtons;
        if (confirmation != nullptr)
            for (int i = 0; i < confirmation->getNumButtons(); ++i)
                if (auto* button = confirmation->getButton(i)) confirmationButtons.add(button->getButtonText());
        check("b2_reanalysis_confirms_before_rewriting_source_f0", confirmation != nullptr
            && confirmation->getName() == strings.text("track.reanalyseSourcePitch")
            && confirmationButtons.contains(strings.text("track.reanalyseSourcePitch.confirm"))
            && confirmationButtons.contains(strings.text("dialog.cancel")));
        // The body names what would be rewritten and that it is undoable; it is
        // built from this key, so the placeholders must be consumed.
        const auto expectedBody = strings.text("track.reanalyseSourcePitch.body")
            .replace("{clips}", "1").replace("{notes}", "1");
        check("b2_reanalysis_body_resolves_its_counts", expectedBody.isNotEmpty()
            && !expectedBody.contains("{clips}") && !expectedBody.contains("{notes}"));
        if (confirmation != nullptr)
        {
            // Cancelling is the only result that a suspended message loop cannot
            // mis-report: the modal callback runs later and its action is gated
            // on result == 1, so nothing can be applied from a cancelled box.
            confirmation->exitModalState(0);
        }
        check("b2_cancelled_reanalysis_changes_nothing",
            project.revisionNumber() == armedRevision && pendingNativeAnalyses == 0);
        // Confirming (or having the confirmation preference off) must enter the
        // one analysis channel that already owns the status line and edit guard.
        const auto confirmPreference = preferences != nullptr
            && preferences->getBoolValue("operation.confirmDestructive", true);
        if (preferences != nullptr) preferences->setValue("operation.confirmDestructive", false);
        menuItemSelected(reanalyseSourcePitchMenuItem, 2);
        check("b2_reanalysis_uses_the_existing_analysis_channel",
            pendingNativeAnalyses == 1 && nativeAnalysisName == "Entry gate");
        if (preferences != nullptr) preferences->setValue("operation.confirmDestructive", confirmPreference);
        pendingNativeAnalyses = 0; // this diagnostic never waits for the worker
        // C-3: with one oto entry the sampling panel must locate the member in
        // the material manager and write nothing itself.
        check("c3_single_oto_entry_switch_default_on",
            uiSingleOtoEntryEnabled() && AssetManagerComponent::uiSingleOtoEntryEnabled());
        sampleSettingsFile = media;
        SampleRegionSetting gateRow; gateRow.name = "a"; gateRow.regionEndSeconds = 1.0;
        sampleSettingsRows = { gateRow };
        exportOto();
        check("c3_panel_export_opens_the_manager_instead_of_a_chooser",
            chooser == nullptr && assetManagerVisible);
        check("c3_panel_export_writes_nothing", !directory.getChildFile("oto.ini").existsAsFile());
        check("c3_panel_button_does_not_claim_to_export", otoExportButton.getButtonText()
            == strings.text("sample.exportOtoInManager"));
        sampleSettingsFile = juce::File{}; sampleSettingsRows.clear();
        setAssetManagerVisible(false);
    }
    return ok;
}

bool MainComponent::diagnosticRenderOrderPicker()
{
    selectedTrackId = project.addTrack("NSF order UI test", true);
    project.setTrackPitchAlgorithm(selectedTrackId, PitchAlgorithm::nsfHifigan);
    setSize(1280, 760);
    refreshProjectControls();
    const auto visible = renderOrder.isVisible() && renderOrderLabel.isVisible()
        && renderOrder.getWidth() > 0 && renderOrder.getNumItems() == 3;
    auto works = visible;
    for (const auto id : { 1, 2, 3 })
    {
        renderOrder.setSelectedId(id, juce::dontSendNotification);
        if (renderOrder.onChange) renderOrder.onChange();
        const auto data = project.snapshot();
        const auto expected = id == 2 ? RenderOrder::stretchSpliceThenPitch : RenderOrder::processThenSplice;
        works = works && data.tracks.back().renderOrder == expected
            && data.tracks.back().mergeContiguousSource == (id == 3);
        refreshProjectControls();
        works = works && renderOrder.getSelectedId() == id;
    }
    return works;
}

void MainComponent::syncToolButtonsToRoll()
{
    if(spliceView){syncSpliceToolbar();return;}
    if(!pianoRoll.registrationViewActive()){
        const auto t=pianoRoll.currentTool();
        const auto active=pianoRoll.amplitudeLaneVisible()?EnvelopeLane::amplitude:
            t==PianoRollComponent::Tool::flagCurve?EnvelopeLane::flagCurve:EnvelopeLane::none;
        if(active==EnvelopeLane::none&&envelopeLane!=active)closeEnvelopeLanes();
        else if(active!=envelopeLane){envelopeLane=active;laneTabs.setActive(active);}
    }
    if(displayedTrackType==TrackType::hachi&&!pianoRoll.registrationViewActive()){
        using T=PianoRollComponent::Tool;auto t=pianoRoll.currentTool();
        const auto mode=t==T::note&&expressionSlot?parameterMode:t==T::formant?ParameterMode::formant:t==T::amplitude?ParameterMode::volume:ParameterMode::pitchSmooth;
        if(parameterMode!=mode){parameterMode=mode;refreshSelectedNoteParameter();}
    }
    reflectNativeTools();
    if(pianoRoll.currentTool()!=PianoRollComponent::Tool::attackTiming)attackParamButton.setToggleState(false,juce::dontSendNotification);
    if(pianoRoll.currentTool()!=PianoRollComponent::Tool::timeHandle)timeHandleButton.setToggleState(false,juce::dontSendNotification);
    // Registration temporarily owns the tool row independently of the roll's
    // ordinary editing tool. Refresh must not overwrite its active button.
    if (pianoRoll.registrationViewActive())
    {
        setToolButton(wrenchButton);
        return;
    }
    switch (pianoRoll.currentTool())
    {
        case PianoRollComponent::Tool::noteSeparation: setToolButton(separationButton); break;
        case PianoRollComponent::Tool::noteSeparationType: setToolButton(separationTypeButton); break;
        case PianoRollComponent::Tool::trim: setToolButton(trimButton); break;
        case PianoRollComponent::Tool::timeHandle: setToolButton(timeHandleButton);break;
        case PianoRollComponent::Tool::timing:setToolButton(noteEditButton);break;
        case PianoRollComponent::Tool::attackTiming:setToolButton(attackParamButton);break;
        case PianoRollComponent::Tool::drawNote: setToolButton(drawNoteButton); break;
        case PianoRollComponent::Tool::draw: setToolButton(drawButton); break;
        case PianoRollComponent::Tool::line: setToolButton(lineButton); break;
        case PianoRollComponent::Tool::points: setToolButton(pointButton); break;
        case PianoRollComponent::Tool::note: setToolButton(noteEditButton); break;
        default: break;
    }
}
void MainComponent::setToolButton(juce::Button& selected)
{
    reflectNativeTools();
    const std::array<juce::Button*, 11> editTools {
        &noteEditButton, &wrenchButton, &drawNoteButton, &drawButton, &lineButton, &pointButton, &trimButton, &connectButton,
        &separationButton, &separationTypeButton,&timeHandleButton
    };
    for (auto* button : editTools)
        button->setToggleState(button == &selected, juce::dontSendNotification);
    const std::array<juce::Button*, 7> parameterTools {
        &pitchParamButton, &driftParamButton, &attackParamButton,
        &breathParamButton, &tensionParamButton,
        &formantParamButton, &volumeParamButton
    };
    for (auto* button : parameterTools)
        if (&selected == button || &selected == &pitchParamButton || &selected == &driftParamButton
            || &selected == &attackParamButton
            || &selected == &breathParamButton
            || &selected == &tensionParamButton || &selected == &formantParamButton
            || &selected == &volumeParamButton)
            button->setToggleState(button == &selected, juce::dontSendNotification);
}

std::optional<int> MainComponent::followViewPosition(
    int viewLeft, int viewWidth, int playheadX, int leftMargin,
    const std::optional<juce::Range<int>>& run)
{
    if (viewWidth <= 0) return {};
    const auto rightMargin = 56;
    // Repeating a phrase means hearing it again, and again after that.  If it
    // fits the window there is no reason to move at all once it is in view:
    // paging away at the end left the phrase behind and had to be dragged
    // back to before it could be played a second time.
    if (run && run->getLength() > 0
        && run->getLength() <= viewWidth - leftMargin - rightMargin)
    {
        if (run->getStart() >= viewLeft + leftMargin
            && run->getEnd() <= viewLeft + viewWidth - rightMargin)
            return {};
        return std::max(0, run->getStart() - leftMargin - 24);
    }
    if (playheadX < viewLeft + leftMargin
        || playheadX > viewLeft + viewWidth - rightMargin)
        return std::max(0, playheadX - viewWidth / 4);
    return {};
}

void MainComponent::refreshCollapseIcon()
{
    // The chevron points the way the arrangement is about to go.  Only this
    // knows which one that is: applyPreferences settles the state before the
    // constructor has finished naming icons, so a second place naming one
    // would put the wrong chevron back.
    collapseTracksButton.setComponentID(tracksCollapsed ? "icon.expand"
                                                        : "icon.collapse");
    collapseTracksButton.repaint();
}

void MainComponent::setTracksCollapsed(bool collapsed)
{
    tracksCollapsed = collapsed;
    refreshCollapseIcon();
    if (preferences != nullptr)
        preferences->setValue("ui.tracksCollapsed", collapsed);
    resized();
}

void MainComponent::armSelectionPlayback(std::optional<double> auditionStart)
{
    // Playing a selection should finish with it.  Left to run, the transport
    // carried on through the rest of the piece and the view followed it, which
    // is not what asking to hear the selected part means.
    audio.setPlayUntil(0.0);
    playbackRun.reset();
    if(auditionStart)audio.setPosition(*auditionStart);
    if (sourceEditActive||spliceView||pianoRoll.selectedNoteIds().empty()) return;
    audio.refreshUtauWaveforms();
    pianoRoll.setUtauNoteWaveforms(audio.utauNoteWaveforms());
    bool utau=false;
    const auto span = pianoRoll.selectedNotesTimeSpan(&utau);
    if(span&&utau&&!auditionStart)audio.setPosition(span->getStart());
    // Starting at or past the end -- a marquee drawn right to left leaves the
    // playhead there -- would stop before a sound was made.
    if (span && !span->isEmpty() && span->getEnd() > audio.position() + (utau?0.:0.01))
    {
        // This is the marquee "export the last render" means: noted as play
        // begins, so stopping halfway through leaves it whole.  Pressing space
        // with nothing selected plays the render history instead and never
        // reaches here, which is why that does not count as one.
        lastRenderedNoteIds = pianoRoll.selectedNoteIds();
        lastRenderedSpan = *span;
        audio.setPlayUntil(span->getEnd());
        // What the view should try to keep in front of you: the selection, and
        // wherever the playhead was set if that is earlier still.
        playbackRun = juce::Range<double>(
            std::min(audio.position(), span->getStart()), span->getEnd());
    }
}

void MainComponent::requestEditingMixPlayback(float mixPosition, std::optional<double> seek)
{
    if(closingUI||sourceEditActive||exportBlocksProjectEdits()||communityDatasetImportBlocksProjectEdits())return;
    const auto data=project.snapshot();
    const auto track=std::find_if(data.tracks.begin(),data.tracks.end(),[this](const auto& t){return t.id==selectedTrackId;});
    if(selectedTrackId.isEmpty()||track==data.tracks.end()||!trackShowsAllNativeRegions(*track)||track->referenceOnly)return;
    juce::String error;
    if(!editingMixOfflineForTest&&!audio.ensureOutputDevice(error)){showError(strings.text("settings.noAudioDevice")+"\n"+error);return;}
    stopOtoPreviews();
    playWhenRenderReady=false;
    pendingEditingMixTrack.clear();
    audio.stop();
    flushStoppedSong();
    audio.setPlayUntil(0.);
    playbackRun.reset();
    if(seek&&std::isfinite(*seek))audio.setPosition(std::max(0.,*seek));
    setEditingMixPosition(mixPosition);
    audio.setEditingMixTrack(track->id);
    if(audio.playEditingMix())return;
    pendingEditingMixTrack=track->id;
    pendingEditingMixDocument=project.documentIdentity();
    pendingEditingMixRevision=project.revisionNumber();
    syncAudio(data);
}

void MainComponent::setEditingMixPosition(float position)
{
    if(!std::isfinite(position))return;
    editingMixPosition=std::clamp(position,0.f,1.f);
    audio.setEditingMixPosition(editingMixPosition);
    if(editingMixFader!=nullptr)editingMixFader->setValue(editingMixPosition,juce::dontSendNotification);
}

void MainComponent::showEditingMixFader()
{
    if(closingUI||sourceEditActive||exportBlocksProjectEdits()||communityDatasetImportBlocksProjectEdits())return;
    const auto data=project.snapshot();
    const auto track=std::find_if(data.tracks.begin(),data.tracks.end(),[this](const auto& t){return t.id==selectedTrackId;});
    if(selectedTrackId.isEmpty()||track==data.tracks.end()||!trackShowsAllNativeRegions(*track)||track->referenceOnly)return;
    if(editingMixFaderPopup!=nullptr)editingMixFaderPopup->dismiss();
    struct Panel final : juce::Component
    {
        juce::Label caption,left,centre,right;
        juce::Slider fader { juce::Slider::LinearHorizontal,juce::Slider::NoTextBox };
        Panel()
        {
            for(auto* c:std::initializer_list<juce::Component*>{&caption,&left,&centre,&right,&fader})addAndMakeVisible(*c);
            caption.setJustificationType(juce::Justification::centred);
            left.setJustificationType(juce::Justification::centredLeft);
            centre.setJustificationType(juce::Justification::centred);
            right.setJustificationType(juce::Justification::centredRight);
            setSize(460,96);
        }
        void resized() override
        {
            auto area=getLocalBounds().reduced(12,4);
            caption.setBounds(area.removeFromTop(26));
            fader.setBounds(area.removeFromTop(32));
            auto labels=area.removeFromTop(24);const auto width=labels.getWidth()/3;
            left.setBounds(labels.removeFromLeft(width));centre.setBounds(labels.removeFromLeft(width));right.setBounds(labels);
        }
    };
    auto panel=std::make_unique<Panel>();
    const auto title=strings.text("track.editingMixFader");
    panel->caption.setText(title,juce::dontSendNotification);
    panel->left.setText(strings.text("track.editingMixEdit"),juce::dontSendNotification);
    panel->centre.setText(strings.text("track.editingMixReference"),juce::dontSendNotification);
    panel->right.setText(strings.text("track.editingMixAll"),juce::dontSendNotification);
    auto& fader=panel->fader;
    fader.setName(title);fader.setTitle(title);fader.setRange(0.,1.);
    fader.setDoubleClickReturnValue(true,.5);
    fader.setValue(editingMixPosition,juce::dontSendNotification);
    const auto id=track->id;const auto document=project.documentIdentity();
    fader.onValueChange=[safe=juce::Component::SafePointer<MainComponent>(this),
                         knob=juce::Component::SafePointer<juce::Slider>(&fader),id,document]
    {
        if(safe&&knob&&safe->editingMixFader==knob.getComponent()
            &&safe->selectedTrackId==id&&safe->project.documentIdentity()==document
            &&!safe->sourceEditActive&&!safe->exportBlocksProjectEdits()&&!safe->closingUI)
            safe->setEditingMixPosition(float(knob->getValue()));
    };
    editingMixFader=&fader;
    const auto anchor=pianoViewport.getBounds().withHeight(2);
    editingMixFaderPopup=&juce::CallOutBox::launchAsynchronously(std::move(panel),anchor,this);
}

void MainComponent::finishPendingEditingMixPlayback()
{
    if(pendingEditingMixTrack.isEmpty())return;
    if(pendingEditingMixTrack!=selectedTrackId||pendingEditingMixDocument!=project.documentIdentity()
        ||(pendingEditingMixRevision!=project.revisionNumber()&&!project.onlyTrackMixSince(pendingEditingMixDocument,pendingEditingMixRevision))
        ||closingUI||sourceEditActive||sourcePreviewActive
        ||exportBlocksProjectEdits()||communityDatasetImportBlocksProjectEdits())
    {pendingEditingMixTrack.clear();return;}
    if(audio.preparationPending())return;
    pendingEditingMixTrack.clear();
    if(!audio.playEditingMix())statusLabel.setText(strings.text("track.editingMixUnavailable"),juce::dontSendNotification);
}

void MainComponent::refreshMissingResampler()
{
    if(!audio.utauResamplerDisappeared())return;
    audio.setUtauResamplerFile({});
    if(preferences)preferences->setValue("algorithm.utauOutputEngine",utauOutputEngineKey(audio.currentUtauOutputEngine()));
    refreshProjectControls();
    syncAudio(project.snapshot());
}

void MainComponent::stopEditorTransport(bool rewind)
{
    cancelPendingMcpPlayback();
    if(spliceEditor)spliceEditor->cancelLoop();
    playWhenRenderReady=false;pendingEditingMixTrack.clear();
    audio.stop();audio.setPlayUntil(0.);playbackRun.reset();pendingAuditionStart.reset();
    if(rewind)audio.setPosition(0.);
    flushStoppedSong();
}

MainComponent::PlaybackRequestScope MainComponent::playbackRequestScope() const
{
    auto ids=pianoRoll.selectedNoteIds();
    std::sort(ids.begin(),ids.end()); // marquee direction is not a different request
    return {project.documentIdentity(),project.revisionNumber(),selectedTrackId,selectedClipId,std::move(ids)};
}

void MainComponent::cancelSupersededPlayback()
{
    if(!playWhenRenderReady)return;
    const auto current=playbackRequestScope();
    if(pendingPlaybackScope==current)return;
    // A fader change does not invalidate the selected region or its PCM.
    // Never rebase a request across a musical edit, selection or song change.
    if(current.document==pendingPlaybackScope.document&&current.track==pendingPlaybackScope.track
        &&current.clip==pendingPlaybackScope.clip&&current.notes==pendingPlaybackScope.notes
        &&project.onlyTrackMixSince(current.document,pendingPlaybackScope.revision)){
        pendingPlaybackScope.revision=current.revision;return;
    }
    playWhenRenderReady=false;pendingPlaybackScope={};pendingAuditionStart.reset();
    if(!audio.isPlaying()){audio.setPlayUntil(0.);playbackRun.reset();}
}

void MainComponent::togglePlayback(std::optional<double> auditionStart)
{
    cancelPendingMcpPlayback();
    pendingEditingMixTrack.clear();
    cancelSupersededPlayback();
    if (audio.isPlaying()||playWhenRenderReady)
    {
        stopEditorTransport(false);
        return;
    }
    if(!sourceEditActive)refreshMissingResampler();
    flushStoppedSong();
    stopOtoPreviews();
    if(!sourceEditActive&&pianoRoll.selectedNoteIds().empty()){
        auto score=project.readSnapshot();
        if(audio.selectAllRenderedUtauNotes(score.get()))syncAudioSnapshot(std::move(score));
    }
    juce::String deviceError;
    if (!audio.ensureOutputDevice(deviceError))
    {
        playWhenRenderReady = false;
        showError(strings.text("settings.noAudioDevice") + "\n" + deviceError);
        return;
    }
    // Wait for the current audio near the playhead, never a previous selection's
    // fallback. Unrelated pending regions can continue rendering during play.
    armSelectionPlayback(auditionStart);
    if (!sourceEditActive && ((activeUtauSelectionCount>0&&audio.preparationPending())||audio.playbackNeedsRender()))
    {
        playWhenRenderReady = true;
        pendingAuditionStart=auditionStart;
        pendingPlaybackScope=playbackRequestScope();
        return;
    }
    playWhenRenderReady = false;
    pendingAuditionStart.reset();
    startPreparedPlayback();
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(Palette::background);
    g.setColour(Palette::panel);
    g.fillRect(0, 0, getWidth(), 61);
    g.setColour(Palette::border);
    g.drawHorizontalLine(60, 0.0f, static_cast<float>(getWidth()));
    const auto splitterBounds = panelSplitter.getBounds();
    g.setColour(Palette::background);
    g.fillRect(splitterBounds);
    g.setColour(Palette::border);
    g.drawHorizontalLine(splitterBounds.getY(), static_cast<float>(splitterBounds.getX()),
                         static_cast<float>(splitterBounds.getRight()));
    g.drawHorizontalLine(splitterBounds.getBottom() - 1, static_cast<float>(splitterBounds.getX()),
                         static_cast<float>(splitterBounds.getRight()));
}

void MainComponent::updateNoteDanceKeys()
{
    if(aiDock&&aiDock->hasKeyboardFocus(true))return;
    const auto f8Down = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::F8Key);
    if (hasKeyboardFocus(true) && !isCurrentlyBlockedByAnotherModalComponent())
    {
        if (juce::KeyPress::isKeyCurrentlyDown('F') && juce::KeyPress::isKeyCurrentlyDown('Q'))
            pianoRoll.setNoteDanceEnabled(false);
        else if (f8Down && !noteDanceF8WasDown)
            pianoRoll.setNoteDanceEnabled(true);
    }
    noteDanceF8WasDown = f8Down;
}

bool MainComponent::keyStateChanged(bool)
{
    updateNoteDanceKeys();
    return false;
}

bool MainComponent::keyPressed(const juce::KeyPress& key)
{
    if(aiDock&&aiDock->hasKeyboardFocus(true))return true;
    if (communityDatasetImportBlocksProjectEdits()) return true;
    if(spliceView&&spliceEditor&&!key.getModifiers().isCommandDown())
    {
        if(key.isKeyCode(juce::KeyPress::spaceKey))togglePlayback();else spliceEditor->keyPressed(key);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::escapeKey) && pianoRoll.diffSingerPitchOffsetMode())
    { if (!pianoRoll.cancelDiffSingerPitchOffsetGesture()) pianoRoll.setDiffSingerPitchOffsetMode(false); return true; }
    if (key.isKeyCode(juce::KeyPress::escapeKey) && pianoRoll.diffSingerPitchRestoreMode())
    { pianoRoll.setDiffSingerPitchRestoreMode(false); return true; }
    if (key.getKeyCode() == juce::KeyPress::F8Key)
    {
        if (!noteDanceF8WasDown) pianoRoll.setNoteDanceEnabled(true);
        noteDanceF8WasDown = true;
        return true;
    }
    if ((key.getKeyCode() == 'F' || key.getKeyCode() == 'Q')
        && pianoRoll.isNoteDanceEnabled()
        && juce::KeyPress::isKeyCurrentlyDown('F') && juce::KeyPress::isKeyCurrentlyDown('Q'))
    {
        pianoRoll.setNoteDanceEnabled(false);
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'Z')
    {
        if (key.getModifiers().isShiftDown()) project.redo();
        else project.undo();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'Y')
    {
        project.redo();
        return true;
    }
    if(spliceView&&key.getModifiers().isCommandDown()){
        if(key.isKeyCode('C')){copySelectedNotes(false);return true;}
        if(key.isKeyCode('X')){copySelectedNotes(true);return true;}
        if(key.isKeyCode('V')){
            if(pianoRoll.canPasteAudioNotes())pasteCopiedNotes(key.getModifiers().isShiftDown()?audio.position():spliceEditor->pasteAnchor().value_or(audio.position()));
            return true;
        }
        if(key.isKeyCode('G')||key.isKeyCode('D')||key.isKeyCode(juce::KeyPress::returnKey))return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == juce::KeyPress::returnKey)
    {
        showMaterialPronunciationInput();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'G')
    {
        showRegionEditorForNote();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'A')
    {
        if(spliceView)spliceEditor->selectAllSamples();else pianoRoll.selectAllNotes();
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::deleteKey
        || key.getKeyCode() == juce::KeyPress::backspaceKey)
    {
        // Only reached when the roll did not take it, which it does whenever
        // notes are selected -- so in practice this is the clip case.
        switch (deleteTargetFor(!pianoRoll.selectedNoteIds().empty(),
                                selectedClipId.isNotEmpty()))
        {
            case DeleteTarget::notes:   pianoRoll.deleteSelectedNotes(); return true;
            case DeleteTarget::clip:    deleteSelectedClip(); return true;
            case DeleteTarget::nothing: return false;
        }
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'C')
    {
        if(timeline.hasKeyboardFocus(true)&&!timeline.selectedClipIds().empty())copySelectedClip();
        else if (!pianoRoll.selectedNoteIds().empty()) copySelectedNotes(false);
        else if (selectedClipId.isNotEmpty()) copySelectedClip();
        else return false;
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'X'
        && !pianoRoll.selectedNoteIds().empty())
    {
        copySelectedNotes(true);
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'V')
    {
        // Plain: the moment it was copied from when it is going to another
        // track, the playhead when it is going back onto its own -- there the
        // original moment would be on top of itself.  With shift: the playhead
        // either way, which is where clicking in the roll has already put it.
        if (!copiedNotes.empty())
            pasteCopiedNotes(key.getModifiers().isShiftDown()
                ? std::optional<double>(audio.position()) : std::nullopt);
        else if (copiedClipId.isNotEmpty()) pasteCopiedClip();
        else return false;
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'D'
        && selectedClipId.isNotEmpty())
    {
        duplicateSelectedClip();
        return true;
    }
    if (key == juce::KeyPress::spaceKey
        && (preferences == nullptr
            || preferences->getBoolValue("operation.spacePlayback", true)))
    {
        togglePlayback();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'N')
    {
        newProject();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'O')
    {
        openProject();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'S')
    {
        if (key.getModifiers().isShiftDown()) saveProjectAs();
        else saveProject();
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::homeKey)
    {
        audio.stop();
        audio.setPosition(0.0);
        flushStoppedSong();
        return true;
    }
    return false;
}

bool MainComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (juce::File(path).hasFileExtension("wav;flac;aif;aiff;mp3;ogg;hjpx;hspx;mpd;mid;midi;ust;ustx"))
            return true;
    return false;
}

void MainComponent::openExternalFile(const juce::File& file)
{
    if (file.hasFileExtension("mpd"))
        loadMelodyneFile(file);
    else if (file.hasFileExtension("hjpx;hspx"))
        performWithUnsavedCheck([this, file] { loadProjectFileAsync(file); });
    else if (file.hasFileExtension("ust;ustx")) loadUstFile(file);
    else if (file.hasFileExtension("mid;midi")) addMidiTrackFrom(file, -1);
    else if (const auto duration = audio.probeDuration(file))
        addAnalysedAudioFile(file, *duration);
}

std::pair<double, juce::String> MainComponent::audioDropTarget(int x, int y) const
{
    auto dropSeconds = audio.position();
    juce::String targetTrackId;
    if (timelineViewport.getBounds().contains(x, y))
    {
        dropSeconds = timeline.secondsForPixel(x - timelineViewport.getX()
                                               + timelineViewport.getViewPositionX());
        targetTrackId = timeline.trackIdForPixel(y - timelineViewport.getY()
                                                 + timelineViewport.getViewPositionY());
    }
    else if (trackViewport.getBounds().contains(x, y))
    {
        // Dropping on a material track header uses the playhead as its time.
        const auto id = timeline.trackIdForPixel(y - trackViewport.getY() + trackViewport.getViewPositionY());
        const auto data = project.readSnapshot();
        for (const auto& track : data->tracks)
            if (track.id == id && track.referenceOnly && trackAcceptsNativeAudio(track))
                targetTrackId = id;
    }
    else if(spliceView&&spliceEditor&&spliceEditor->getBounds().contains(x,y))
    {
        dropSeconds=spliceEditor->dropPosition(x-spliceEditor->getX());
        targetTrackId=selectedTrackId;
    }
    else if (pianoViewport.getBounds().contains(x, y))
    {
        dropSeconds = pianoRoll.secondsForPixel(x - pianoViewport.getX()
                                                + pianoViewport.getViewPositionX());
        targetTrackId = selectedTrackId;
    }
    return {std::max(0.0, dropSeconds), targetTrackId};
}

bool MainComponent::isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& details)
{
    if(assetManager&&details.description["type"].toString()=="hachi-collection"&&details.sourceComponent.get())
        return assetManager->isParentOf(details.sourceComponent.get());
    return assetManager != nullptr && details.sourceComponent.get() == assetManager.get()
        && details.description["type"].toString() == "hachi-material-audio";
}

void MainComponent::itemDropped(const juce::DragAndDropTarget::SourceDetails& details)
{
    if (communityDatasetImportBlocksProjectEdits()) return;
    if (!isInterestedInDragSource(details)) return;
    const auto point = details.localPosition;
    if (!timelineViewport.getBounds().contains(point) && !trackViewport.getBounds().contains(point) && !pianoViewport.getBounds().contains(point)) return;
    const auto [seconds, track] = audioDropTarget(point.x, point.y);
    if (trackViewport.getBounds().contains(point) && track.isEmpty()) return;
    if(details.description["type"].toString()=="hachi-collection")
    {placeMaterialCollection(details.description["id"].toString(),track,seconds);return;}
    if (static_cast<bool>(details.description["nativeMaterial"]))
    {
        juce::StringArray ids;
        const auto selectedIds = details.description["regionIds"];
        if (const auto* selected = selectedIds.getArray())
            for (const auto& id : *selected) ids.add(id.toString());
        importMaterialPronunciations(juce::File(details.description["file"].toString()),
            juce::File(details.description["manifest"].toString()), ids, seconds, track,{},details.description["audioVariantId"].toString(),ids.isEmpty());
        return;
    }
    importAssetAudio(juce::File(details.description["file"].toString()),
        juce::File(details.description["root"].toString()), static_cast<int>(details.description["otoKind"]),
        seconds, track, localPointToGlobal(point),details.description["audioVariantId"].toString());
}

bool MainComponent::shouldDropFilesWhenDraggedExternally(
    const juce::DragAndDropTarget::SourceDetails& details, juce::StringArray& files, bool& canMove)
{
    if (!isInterestedInDragSource(details)) return false;
    if(details.description["type"].toString()=="hachi-collection")return false;
    const juce::File file(details.description["file"].toString());
    if (!file.existsAsFile()) return false;
    files.add(assetManager->dragFileFor(file).getFullPathName());
    canMove = false;
    return true;
}

void MainComponent::filesDropped(const juce::StringArray& files, int x, int y)
{
    if (communityDatasetImportBlocksProjectEdits()) return;
    if(spliceView&&spliceEditor&&spliceEditor->getBounds().contains(x,y)&&spliceEditor->isInterestedInFileDrag(files))
    {spliceEditor->filesDropped(files,x-spliceEditor->getX(),y-spliceEditor->getY());return;}
    const auto [dropSeconds, targetTrackId] = audioDropTarget(x, y);
    const bool onRoll=pianoViewport.getBounds().contains(x,y);
    if(onRoll&&pianoRoll.registrationViewActive())
    {
        const auto document=project.documentIdentity();const juce::Component::SafePointer<MainComponent> safe(this);
        requestRegistrationExit(true,[safe,files,x,y,document,targetTrackId]{
            if(safe&&!safe->closingUI&&safe->project.documentIdentity()==document&&safe->selectedTrackId==targetTrackId
                &&!safe->pianoRoll.registrationViewActive())safe->filesDropped(files,x,y);
        });return;
    }
    auto lane=targetTrackId;
    bool materialTarget = false;
    if (lane.isNotEmpty())
    {
        const auto data = project.readSnapshot();
        for (const auto& track : data->tracks)
            if (track.id == lane)
            {
                materialTarget = track.referenceOnly && trackAcceptsNativeAudio(track);
                if (onRoll && !trackAcceptsNativeAudio(track)) lane.clear();
                break;
            }
    }
    auto nextDropSeconds = dropSeconds;
    for (const auto& path : files)
    {
        const juce::File file(path);
        if (file.hasFileExtension("wav;flac;aif;aiff;mp3;ogg"))
        {
            if (const auto duration = audio.probeDuration(file))
            {
                const auto added=addAnalysedAudioFile(file,*duration,nextDropSeconds,lane);
                if(added.isEmpty())continue;
                if (onRoll || materialTarget)
                {
                    pianoRoll.clearNoteSelection();selectedNoteId.clear();
                    focusClip(added);lane=selectedTrackId;
                }
                if (lane.isNotEmpty()) nextDropSeconds += *duration;
            }
        }
        else
            openExternalFile(file);
    }
}

juce::String MainComponent::waveformRefreshNoticeText(
    const AudioEngine::NativeWaveformRefreshStatus& refresh) const
{
    if (!uiWaveBannerEnabled()) return {};
    // Same rule as the roll: a rebuild that finishes in a few ticks must never
    // make a caption flash. The measured total is 1.1-1.5 s on the reference
    // project, so this delay is invisible in practice and skips the noise.
    if (!refresh.pending || refresh.elapsedMs < 350.0) return {};
    return strings.text("status.remeasuringWaveforms")
        .replace("{done}", juce::String(refresh.settled))
        .replace("{total}", juce::String(refresh.total));
}

void MainComponent::paintOverChildren(juce::Graphics& g)
{
    // The arrangement lane draws the very same clip waveforms the roll does, so a
    // waveform re-measurement has to be visible there too. It owns no widget of
    // its own for this (and must not be given one just for a caption), so the
    // notice is painted over the lane's top-right corner instead.
    if (!viewOptions.nativeRenderedWaveform || !timelineViewport.isVisible() || timelineViewport.getWidth() <= 0) return;
    const auto text = waveformRefreshNoticeText(audio.nativeWaveformRefreshStatus());
    if (text.isEmpty()) return;
    const auto font = juce::Font(juce::FontOptions(12.0f));
    const auto width = juce::roundToInt(font.getStringWidthFloat(text)) + 18;
    const auto bounds = timelineViewport.getBounds();
    // Clear of the vertical scroll bar, over the ruler the lane starts with.
    const auto pill = juce::Rectangle<float>(
        static_cast<float>(bounds.getRight() - 18 - width),
        static_cast<float>(bounds.getY() + 4),
        static_cast<float>(std::min(width, std::max(24, bounds.getWidth() - 24))), 18.0f);
    const auto fill = Palette::background.interpolatedWith(Palette::text, 0.10f);
    g.setColour(fill.withAlpha(0.92f));
    g.fillRoundedRectangle(pill, 6.0f);
    g.setColour(Palette::text);
    g.setFont(font);
    g.drawText(text, pill, juce::Justification::centred, false);
}

void MainComponent::resized()
{
    toolPalette.dismiss();
    auto area=getLocalBounds();auto menuRow=area.removeFromTop(27);
    if(aiChatButton.isVisible())aiChatButton.setBounds(menuRow.removeFromRight(104).reduced(4,2));
    spliceViewButton.setButtonText(strings.text("splice.title"));tuneViewButton.setButtonText(strings.text("splice.tune"));
    spliceViewButton.setTooltip(strings.text("splice.title"));tuneViewButton.setTooltip(strings.text("splice.tune"));
    menuBar.setBounds(menuRow);
    if(aiDock&&aiDock->isVisible())
    {
        const auto width=juce::jlimit(340,std::max(340,area.getWidth()-640),aiChatWidth);
        auto panel=area.removeFromRight(width);aiDock->setBounds(panel);
        aiChatResizer->setBounds(panel.getX()-3,panel.getY(),6,panel.getHeight());
    }
    auto toolbar = area.removeFromTop(34).reduced(5, 3);
    // Captions are measured, never clipped to "Gri..."; fixed widths are minima.
    const auto measured = [](juce::Component& c, int width)
    {
        if (auto* label = dynamic_cast<juce::Label*>(&c))
            return std::max(width, juce::roundToInt(label->getFont().getStringWidthFloat(label->getText())) + 10);
        return width;
    };
    // GUI198: narrow windows drop the textual captions (the fields keep their
    // tooltips) rather than pushing transport controls off-screen or clipping.
    std::vector<std::pair<juce::Component*,int>> transport{
        {&bpmCaption,30},{&bpmEditor,50},{&beatsCaption,30},{&beatsEditor,32},{&denominatorLabel,27},{&gridCaption,28},{&gridSelector,67},
        {&stretchCaption,40},{&stretchSelector,70},{&scaleCaption,40},{&scaleSelector,58},{nullptr,5},{&stopButton,28},{&playButton,28},
        {&followButton,72},{nullptr,6},{&positionLabel,164},{nullptr,6},{&collapseTracksButton,28}};
    const std::set<juce::Component*> captions{&bpmCaption,&beatsCaption,&gridCaption,&stretchCaption,&scaleCaption};
    const auto progressWidth = 100;
    int needed = progressWidth; for (auto& [c, w] : transport) needed += c ? measured(*c, w) + 3 : w;
    const bool compactTransport = needed > toolbar.getWidth();
    if(compactTransport)for(auto& [c,w]:transport)if(c==&positionLabel)w=std::clamp(toolbar.getWidth()-534,60,164);
    for (auto& [c, w] : transport)
    {
        if (c == nullptr) { toolbar.removeFromLeft(w); continue; }
        if (compactTransport && captions.count(c)) { c->setBounds({}); continue; }
        c->setBounds(toolbar.removeFromLeft(std::min(measured(*c, w), std::max(0, toolbar.getWidth() - progressWidth)))); toolbar.removeFromLeft(3);
    }
    progressBar.setBounds(toolbar.removeFromRight(std::min(progressWidth, std::max(0, toolbar.getWidth()))).reduced(4,5));
    if (registrationInfoBar.isVisible())
    {
        auto bar = area.removeFromTop(34); registrationInfoBar.setBounds(bar);
        auto inner = registrationInfoBar.getLocalBounds().reduced(8, 4);
        for (auto* button : { &registrationInfoNever, &registrationInfoLater, &registrationInfoRegister })
        {
            if(!button->isVisible())continue;
            const auto width = juce::roundToInt(button->getLookAndFeel().getTextButtonFont(*button, 26)
                .getStringWidthFloat(button->getButtonText())) + 24;
            button->setBounds(inner.removeFromRight(width)); inner.removeFromRight(6);
        }
        registrationInfoText.setBounds(inner);
    }
    auto footer = area.removeFromBottom(24);
    // How much of the footer a cancel button may take. The 100/120-pixel caps
    // were not measured against the label they hold, and the Japanese
    // "プリレンダリングを中止" is wider than 120 pixels: the caption was cut off
    // at the button's right edge. HACHI_UI_METRICS_GEOMETRY=0 restores the caps.
    const auto footerSlotWidth = [&footer](juce::TextButton& button, int oldCap, int divisor)
    {
        const auto available = std::max(0, footer.getWidth() / divisor);
        if (!ui::Metrics::geometryTokensEnabled()) return std::min(oldCap, available);
        const auto font = button.getLookAndFeel()
            .getTextButtonFont(button, std::max(1, footer.getHeight() - 6));
        const auto needed = juce::roundToInt(font.getStringWidthFloat(button.getButtonText())) + 16;
        return std::min(needed, available);
    };
    const auto footerInsetX = juce::roundToInt(ui::Metrics::compactInsetX);
    const auto footerInsetY = juce::roundToInt(ui::Metrics::compactInsetY);
    // Only reserved while an export is queued behind audio preparation, so the
    // ordinary footer keeps its exact width.
    if (cancelRenderButton.isVisible())
    {
        // Same rule as the export control: nothing is reserved when hidden, so
        // the ordinary footer is pixel-identical to the one before this existed.
        auto renderSlot = footer.removeFromRight(footerSlotWidth(cancelRenderButton, 120, 4));
        cancelRenderButton.setBounds(renderSlot.reduced(footerInsetX, footerInsetY));
    }
    else cancelRenderButton.setBounds({});
    const auto cancelSlot = footer.removeFromRight(cancelExportButton.isVisible()
        ? footerSlotWidth(cancelExportButton, 100, 3) : 0);
    cancelExportButton.setBounds(cancelSlot.reduced(footerInsetX, footerInsetY));
    selectionSummaryLabel.setBounds(footer.removeFromRight(250).reduced(8,0)); statusLabel.setBounds(footer.reduced(8,0));

    // Right dock: material manager and per-track synthesis settings share one
    // side; when both are open, two tabs choose which one is in front.
    const bool assetsOpen = assetManager != nullptr && assetManagerVisible;
    const bool trackOpen = trackSettingsVisible;
    const bool showTrack = trackOpen && (!assetsOpen || dockShowsTrack);
    dockAssetsTab.setVisible(assetsOpen && trackOpen); dockTrackTab.setVisible(assetsOpen && trackOpen);
    trackSettingsPanel.setVisible(showTrack);
    if (assetsOpen) { assetManager->setVisible(!showTrack); if (assetManagerResizer) assetManagerResizer->setVisible(!showTrack); }
    if (assetsOpen || trackOpen)
    {
        const auto width = showTrack && !assetsOpen ? juce::jlimit(240, 360, area.getWidth() / 4)
            : juce::jlimit(220, std::max(220, area.getWidth() - 320), assetManagerWidth);
        auto panel = area.removeFromRight(width);
        if (assetsOpen && trackOpen)
        {
            auto tabs = panel.removeFromTop(28).reduced(4, 2);
            dockAssetsTab.setBounds(tabs.removeFromLeft(tabs.getWidth() / 2)); dockTrackTab.setBounds(tabs);
            dockAssetsTab.setToggleState(!showTrack, juce::dontSendNotification);
            dockTrackTab.setToggleState(showTrack, juce::dontSendNotification);
        }
        if (showTrack) { trackSettingsPanel.setBounds(panel); layoutTrackSettingsPanel(); }
        else if (assetsOpen)
        {
            assetManager->setBounds(panel);
            if (assetManagerResizer) assetManagerResizer->setBounds(panel.getX()-3,panel.getY(),6,panel.getHeight());
        }
    }
    const auto utau = projectedTrackEditable&&displayedTrackType==TrackType::utau;
    const auto ds = projectedTrackEditable&&displayedTrackType==TrackType::diffSinger;
    const auto hachi = !utau&&!ds;
    if (utau) volumeParamButton.setToggleState(envelopeLane==EnvelopeLane::amplitude,juce::dontSendNotification);
    volumeParamButton.setButtonText(utau ? utf8("响度包络") : strings.text("param.volume"));
    volumeParamButton.setTooltip(utau ? utf8("显示全部 UTAU 音符的振幅包络；拖动标点编辑，双击曲线加点，右键内部标点删除")
        : strings.text("param.volume")
            + (PianoRollComponent::shortcutTableEnabled()
                && PianoRollComponent::shortcutKeyCaptionFor(PianoRollComponent::ShortcutAction::amplitudeTool).isNotEmpty()
                ? " (" + PianoRollComponent::shortcutKeyCaptionFor(PianoRollComponent::ShortcutAction::amplitudeTool) + ")"
                : juce::String{}));
    refreshPitchScopeTitle();
    // ---- Track-wide controls live in the dock; their visibility still follows
    // the track type exactly as before. ----
    pitchLabel.setVisible(!ds);pitchAlgorithm.setVisible(!ds);
    const auto showOrder=projectedTrackEditable&&trackInterfaceOwner==selectedTrackId
        &&displayedTrackType==TrackType::hachi
        &&(pitchAlgorithm.getSelectedId()==1||nsfPickerItem(pitchAlgorithm.getSelectedId())
            ||legacyTrackKernel||wcsPickerChoice(pitchAlgorithm.getSelectedId())
            ||pitchAlgorithm.getSelectedId()==pitchAlgorithmPickerItem(PitchAlgorithm::mld3)
            ||pitchAlgorithm.getSelectedId()==pitchAlgorithmPickerItem(PitchAlgorithm::mld3Smooth));
    renderOrder.setVisible(showOrder);renderOrderLabel.setVisible(showOrder);
    stretchAlgorithm.setVisible(!ds);stretchLabel.setVisible(!ds);
    diffSingerModelButton.setVisible(ds);diffSingerSettingsButton.setVisible(ds);
    // Reflow after the selected track's visibility projection; laying out the
    // dock before this point left newly visible controls with stale/empty bounds.
    if(showTrack)layoutTrackSettingsPanel();
    {
        juce::String summary; // plain text summary (user: no gear icon)
        if (ds) summary += diffSingerModelButton.getButtonText();
        else
        {
            summary += legacyTrackKernel?juce::String("WCSNDM"):pitchAlgorithm.getText();
            if (showOrder && renderOrder.getText().isNotEmpty()) summary += juce::String::fromUTF8(" \xc2\xb7 ") + renderOrder.getText();
        }
        trackSettingsButton.setButtonText(summary.trim());
        trackSettingsButton.setTooltip(strings.text("trackSettings.tip"));
        trackSettingsButton.setToggleState(showTrack, juce::dontSendNotification);
    }

    // Plan whole control groups before assigning the editor's vertical space.
    // UTAU gets a second row before actions move to More.
    struct Item { juce::Component* component; int width; };
    // priority: lower is kept first when the single row is short. required
    // groups never leave the row; optional groups simply hide (no menu entry).
    struct Group { std::vector<Item> items; bool menuable = false; int priority = 50; bool required = false; bool optional = false; };
    std::vector<Group> groups, sampleGroups;
    const auto available = std::max(1, area.getWidth() - 8);
    const auto add = [&](std::vector<Group>& target, std::initializer_list<Item> items, bool menuable = false)
    {
        Group group{ std::vector<Item>(items), menuable };
        for (auto& item : group.items)
        {
            int textWidth = 0;
            if (auto* label = dynamic_cast<juce::Label*>(item.component))
                textWidth = juce::roundToInt(label->getFont().getStringWidthFloat(label->getText())) + 8;
            else if (auto* button = dynamic_cast<juce::TextButton*>(item.component); button && !button->getButtonText().isEmpty())
                textWidth = juce::roundToInt(button->getLookAndFeel().getTextButtonFont(*button, 30).getStringWidthFloat(button->getButtonText())) + 20;
            else if (auto* combo = dynamic_cast<juce::ComboBox*>(item.component))
                textWidth = juce::roundToInt(combo->getLookAndFeel().getComboBoxFont(*combo).getStringWidthFloat(combo->getText())) + 32;
            item.width = std::min(available, std::max(item.width, textWidth));
        }
        target.push_back(std::move(group));
    };
    const bool grouped=hachi&&!sourceEditActive;
    const bool showNoteTool = utau && !spliceView && !sourceEditActive && !pianoRoll.registrationViewActive();
    drawNoteButton.setVisible(showNoteTool);
    if (!showNoteTool) drawNoteButton.setBounds({});
    for(auto& bank:toolBanks)bank.setVisible(grouped);
    for(auto* c:std::initializer_list<juce::Component*>{&noteEditButton,&drawButton,&pointButton,&lineButton})c->setVisible(!grouped);
    // Clear obsolete hit targets when switching between native and singer tracks.
    spliceButton.setVisible(hachi);
    if (!hachi) spliceButton.setBounds({});
    const bool showBankName = utau && utauVoicebankHeading.getButtonText().isNotEmpty();
    utauVoicebankHeading.setVisible(showBankName);
    if (!showBankName) utauVoicebankHeading.setBounds({});
    utauVoicebankButton.setVisible(utau);
    if (!utau) utauVoicebankButton.setBounds({});
    parameterTitle.setVisible(false);
    trackEditingHeading.setVisible(!grouped && !showBankName);
    if (!trackEditingHeading.isVisible()) trackEditingHeading.setBounds({});
    wrenchButton.setVisible(!ds);trimButton.setVisible(hachi&&!grouped);connectButton.setVisible(hachi&&!grouped);
    separationButton.setVisible(hachi&&!grouped);separationTypeButton.setVisible(hachi&&!grouped);
    timeHandleButton.setVisible(false);
    {
        Group modes;modes.items={{&tuneViewButton,34},{&spliceViewButton,34}};
        if(!ds)modes.items.push_back({&wrenchButton,34});
        modes.required=true;modes.priority=0;groups.push_back(std::move(modes));
    }
    if(grouped){Group tools;for(auto& b:toolBanks)tools.items.push_back({&b,36});
        tools.required=true;tools.priority=0;groups.push_back(std::move(tools));}
    else
    {
        Group tools;
        if (showNoteTool) tools.items.push_back({ &drawNoteButton, 27 });
        for (auto* c : std::initializer_list<juce::Component*>{ &noteEditButton,&drawButton,&pointButton,&lineButton })
            tools.items.push_back({ c, 27 });
        if (hachi) { tools.items.push_back({ &trimButton, 27 }); tools.items.push_back({ &connectButton, 27 });
            tools.items.push_back({ &separationButton, 27 }); tools.items.push_back({ &separationTypeButton, 27 });
 }
        tools.required = true; tools.priority = 0;
        groups.push_back(std::move(tools));
        if (!showBankName)
        {
            add(groups, {{&trackEditingHeading, 60}});groups.back().items.front().width=std::min(groups.back().items.front().width,220);
            groups.back().optional=true;groups.back().priority=90;
        }
    }
    for(auto* c:{static_cast<juce::Component*>(&smoothCaption),static_cast<juce::Component*>(&smoothSlider),
        static_cast<juce::Component*>(&driftCaption),static_cast<juce::Component*>(&driftSlider),
        static_cast<juce::Component*>(&pitchParamButton),static_cast<juce::Component*>(&driftParamButton),
        static_cast<juce::Component*>(&attackParamButton),static_cast<juce::Component*>(&breathParamButton),
        static_cast<juce::Component*>(&tensionParamButton),static_cast<juce::Component*>(&formantParamButton)})c->setVisible(hachi && pitchAlgorithm.getSelectedId()!=speechItem);
    attackParamButton.setVisible(timeHandleButton.isVisible());
    // Drift owns a permanent slider now; the mode button would duplicate it.
    driftParamButton.setVisible(false);
    volumeParamButton.setVisible(!ds);flagEnvelopeButton.setVisible(utau);
    if(grouped)for(auto* c:std::initializer_list<juce::Button*>{&pitchParamButton,&volumeParamButton,&breathParamButton,&tensionParamButton,&formantParamButton})c->setVisible(false);
    noteAliasLabel.setVisible(utau||ds);noteAliasEditor.setVisible(utau||ds);
    noteAliasLabel.setText(ds?(strings.text("Lyrics")):(strings.text("OTO alias")),juce::dontSendNotification);
    for(auto* c:{static_cast<juce::Component*>(&noteFlagsLabel),static_cast<juce::Component*>(&noteFlagsEditor),static_cast<juce::Component*>(&flagCurveButton)})c->setVisible(utau);
    noteConsonantVelocityLabel.setVisible(!ds);noteConsonantVelocityEditor.setVisible(!ds);noteConsonantVelocitySlider.setVisible(!ds);
    robustPitchCurveButton.setVisible(hachi&&pitchAlgorithm.getSelectedId()==1);
    const int wcsId=pitchAlgorithm.getSelectedId();
    wcsToneButton.setVisible(hachi&&!sourceEditActive&&projectedTrackEditable&&(legacyTrackKernel||wcsPickerChoice(wcsId)));
    diffSingerContextLabel.setVisible(ds);
    diffSingerTimingButton.setVisible(ds);diffSingerPronunciationButton.setVisible(ds);diffSingerPitchButton.setVisible(ds);diffSingerParametersButton.setVisible(ds);
    if (hachi)
    {
        if(!grouped){
        // Source editing retains its separate lane controls.
        int lanePriority = 10;
        for (const auto& lane : std::initializer_list<Item>{{&pitchParamButton,64},{&volumeParamButton,64},
                                                             {&breathParamButton,64},{&tensionParamButton,64},{&formantParamButton,72}})
        { add(groups, {lane}, true); groups.back().priority = lanePriority++; }
        // restore natural visual order (pitch, attack, breath, tension, formant, volume)
        {
            const std::vector<juce::Component*> natural{ &pitchParamButton,&breathParamButton,&tensionParamButton,&formantParamButton,&volumeParamButton };
            std::stable_sort(groups.end() - 5, groups.end(), [&](const Group& a, const Group& b)
            { return std::find(natural.begin(), natural.end(), a.items.front().component) < std::find(natural.begin(), natural.end(), b.items.front().component); });
        }
        }
        if(wcsToneButton.isVisible())add(groups,{{&wcsToneButton,64}},true);
        add(groups, {{&smoothCaption,42},{&smoothSlider,96}});
        groups.back().required = true; groups.back().priority = 1;
        add(groups, {{&driftCaption,42},{&driftSlider,96}});
        groups.back().required = true; groups.back().priority = 2;
        // Label + numeric field + slider belong to ONE required group: split out
        // as an optional group the slider was dropped on narrow layouts and ended
        // up with zero bounds, so the user never saw a consonant-speed slider.
        add(groups, {{&noteConsonantVelocityLabel,58},{&noteConsonantVelocityEditor,46},{&noteConsonantVelocitySlider,78}}, false);
        groups.back().priority = 20; groups.back().required = true;
    }
    else if (utau)
    {
        // The clickable purple title replaces the passive track label when a bank is bound.
        if (showBankName)
        {
            add(groups, {{&utauVoicebankHeading,72},{&utauVoicebankButton,78},{&volumeParamButton,78}}, true);
            auto& items=groups.back().items;
            const int room=available-items[1].width-items[2].width-6;
            items[0].width=std::min(utauVoicebankHeading.preferredWidth(),std::clamp(room,96,300));
        }
        else add(groups, {{&utauVoicebankButton,78},{&volumeParamButton,78}}, true);
        groups.back().priority = 3;
        add(groups, {{&flagEnvelopeButton,78}}, true); groups.back().priority = 10;
        add(groups, {{&noteAliasLabel,64},{&noteAliasEditor,100}}, true); groups.back().priority = 5;
        // Required, not menuable: the overflow menu has no Slider branch, so an
        // overflowed slider would silently vanish with zero bounds.
        add(groups, {{&noteConsonantVelocityLabel,64},{&noteConsonantVelocityEditor,52},{&noteConsonantVelocitySlider,110}});
        groups.back().priority = 20; groups.back().required = true;
        add(groups, {{&noteFlagsLabel,42},{&noteFlagsEditor,std::max(90,std::min(220,available-144))},{&flagCurveButton,92}}, true); groups.back().priority = 15;
    }
    else
    {
        add(groups, {{&noteAliasLabel,64},{&noteAliasEditor,100}}, true); groups.back().priority = 5;
        for(auto* button:{&diffSingerTimingButton,&diffSingerPronunciationButton,&diffSingerPitchButton,&diffSingerParametersButton}){
            add(groups,{{button,available<1100?68:120}},true);groups.back().priority=8;
        }
        add(groups, {{&diffSingerContextLabel,180}}, true);
        groups.back().items.front().width=std::min(240,groups.back().items.front().width);
        groups.back().priority=9; // show language/speaker before the optional duplicate heading
        diffSingerContextLabel.setTooltip(diffSingerContextLabel.getText());
    }
    // Selection actions: fully reachable from "More" when space is short.
    if (hachi) add(groups, {{&spliceButton,100}}, true);
    autoCrossfadeButton.setVisible(!ds); if (!ds) add(groups, {{&autoCrossfadeButton,94}}, true);
    advancedEnvelopeButton.setVisible(!ds&&(utau||nativeAudioOverlapButton.isVisible()));
    advancedEnvelopeButton.setButtonText(utf8("高级包络"));advancedEnvelopeButton.setToggleState(false,juce::dontSendNotification);
    advancedEnvelopeButton.setTooltip(utf8("编辑当前音符的高级响度包络"));
    if (advancedEnvelopeButton.isVisible()) add(groups, {{&advancedEnvelopeButton,90}}, true);
    if (nativeVibratoButton.isVisible()) add(groups, {{&nativeVibratoButton,64}}, true);
    envelopePresetMenu.setVisible(!ds&&!selectedTrackIsAccompaniment());
    if (envelopePresetMenu.isVisible()) add(groups, {{&envelopePresetMenu,110}}, true);
    if (robustPitchCurveButton.isVisible()) add(groups, {{&robustPitchCurveButton,104}}, true);
    for(auto* c:{static_cast<juce::Component*>(&sampleRegionSelector),static_cast<juce::Component*>(&sampleAliasEditor),
        static_cast<juce::Component*>(&sampleStartEditor),static_cast<juce::Component*>(&sampleEndEditor),
        static_cast<juce::Component*>(&sampleAlignmentEditor),static_cast<juce::Component*>(&sampleFixedEditor),
        static_cast<juce::Component*>(&sampleAliasLabel),static_cast<juce::Component*>(&sampleStartLabel),
        static_cast<juce::Component*>(&sampleEndLabel),static_cast<juce::Component*>(&sampleAlignmentLabel),
        static_cast<juce::Component*>(&sampleFixedLabel),static_cast<juce::Component*>(&sampleSaveButton),
        static_cast<juce::Component*>(&otoImportButton),static_cast<juce::Component*>(&otoExportButton)})c->setVisible(sourceEditActive);
    if(sourceEditActive)
    {
        add(sampleGroups,{{&sourceEditHint,std::min(220,available)}});add(sampleGroups,{{&sampleRegionSelector,104}});
        add(sampleGroups,{{&sampleAliasLabel,34},{&sampleAliasEditor,100}});add(sampleGroups,{{&sampleStartLabel,34},{&sampleStartEditor,64}});
        add(sampleGroups,{{&sampleEndLabel,30},{&sampleEndEditor,64}});add(sampleGroups,{{&sampleAlignmentLabel,44},{&sampleAlignmentEditor,64}});
        add(sampleGroups,{{&sampleFixedLabel,44},{&sampleFixedEditor,64}});add(sampleGroups,{{&sampleSaveButton,64}});
        add(sampleGroups,{{&otoImportButton,82}});add(sampleGroups,{{&otoExportButton,82}});
    }
    else sourceEditHint.setBounds({});

    // Plan positions first (row count drives the split), then apply.
    // The summary button truncates (full text in its tooltip) before any tool
    // is pushed to a second row on narrow windows / with the dock open.
    const bool narrowNative=hachi&&available<915;
    const auto rightWidth = std::min({ narrowNative?62:(utau && available<460?54:260), std::max(96, available / 5), juce::roundToInt(trackSettingsButton.getLookAndFeel().getTextButtonFont(trackSettingsButton, 30)
        .getStringWidthFloat(trackSettingsButton.getButtonText())) + 24 });
    const auto moreWidth = std::max(64, juce::roundToInt(moreActionsButton.getLookAndFeel().getTextButtonFont(moreActionsButton, 30)
        .getStringWidthFloat(moreActionsButton.getButtonText())) + 24);
    struct Placed { juce::Component* component; juce::Rectangle<int> bounds; };
    std::vector<Placed> placed; overflowComponents.clear(); hiddenEditBarComponents.clear();
    int rows = 1;
    {
        const int left=4, fullRight=available+left;
        int right=fullRight-rightWidth-moreWidth-12, x=left, y=3;
        const auto widthOf = [](const Group& g){ int w=0; for(const auto& i:g.items) w+=i.width; return w+3*std::max(0,static_cast<int>(g.items.size())-1); };
        // GUI198: ONE row. Keep groups by priority (required first), then lay
        // the kept groups out in their natural order. Menuable groups that do
        // not fit go to "More" (same control objects/callbacks); optional ones
        // hide. Only required controls may ever wrap (extremely narrow window).
        {
            // Too narrow even for the required groups: compact them first
            // (caption labels hide, sliders narrow) instead of wrapping.
            int requiredWidth=0;for(const auto& g:groups)if(g.required)requiredWidth+=widthOf(g)+6;
            if(utau ? available<600 : requiredWidth>right-left)
                for(auto& g:groups)if(g.required)
                    for(auto it=g.items.begin();it!=g.items.end();)
                    {
                        if(dynamic_cast<juce::Label*>(it->component)){hiddenEditBarComponents.push_back(it->component);it=g.items.erase(it);continue;}
                        if(dynamic_cast<juce::Slider*>(it->component))it->width=std::min(it->width,72);
                        ++it;
                    }
            if (utau && available<460)
            {
                // Both docks can leave as little as 320 px. Keep the tool icons
                // on row one so the non-menuable velocity slider fits row two.
                int buttons=0;
                for (const auto& g:groups) if (g.required)
                    for (const auto& item:g.items) if (dynamic_cast<juce::Button*>(item.component)) ++buttons;
                const int compact=std::max(16,(right-left-3*buttons)/std::max(1,buttons));
                for (auto& g:groups) if (g.required)
                    for (auto& item:g.items) if (dynamic_cast<juce::Button*>(item.component)) item.width=std::min(item.width,compact);
            }
            if(narrowNative)
            {
                // Keep all nine tools, even with the track dock open. Only
                // collapse the readout already duplicated by the C slider.
                for(auto& g:groups)if(g.required)for(auto it=g.items.begin();it!=g.items.end();)
                {
                    if(it->component==&noteConsonantVelocityEditor&&available<660)
                    {hiddenEditBarComponents.push_back(it->component);it=g.items.erase(it);continue;}
                    if(auto* slider=dynamic_cast<juce::Slider*>(it->component))it->width=slider==&noteConsonantVelocitySlider?40:72;
                    else if(dynamic_cast<juce::Button*>(it->component))it->width=std::clamp((right-left-238-(available>=660?49:0))/9,20,32);
                    ++it;
                }
            }
        }
        std::vector<std::size_t> order(groups.size());for(std::size_t i=0;i<order.size();++i)order[i]=i;
        std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){
            if(groups[a].required!=groups[b].required)return groups[a].required;return groups[a].priority<groups[b].priority;});
        std::vector<bool> keep(groups.size(),false);
        if (utau)
        {
            // Measure in visual order, even when admitting groups by priority.
            // Only the first row shares space with the track summary and More.
            const auto rowsNeeded=[&](int firstRight)
            {
                int cursor=left, row=1;
                for (std::size_t i=0;i<groups.size();++i) if (keep[i])
                {
                    const int w=widthOf(groups[i]);
                    if (row==1 && cursor+w>firstRight) { row=2;cursor=left; }
                    if (cursor+w>fullRight) return 3;
                    cursor+=w+6;
                }
                return row;
            };
            const int withoutMore=fullRight-rightWidth-6;
            for (std::size_t i=0;i<groups.size();++i) keep[i]=!groups[i].optional;
            const int needed=rowsNeeded(withoutMore);
            if (needed<=2)
            {
                right=withoutMore;
                // Only an informational heading may be omitted to avoid wrapping.
                for (const auto i:order) if (groups[i].optional)
                {
                    keep[i]=true;
                    if (rowsNeeded(right)>needed) keep[i]=false;
                }
            }
            else
            {
                std::fill(keep.begin(),keep.end(),false);
                for (const auto i:order)
                {
                    keep[i]=true;
                    if (!groups[i].required && rowsNeeded(right)>2) keep[i]=false;
                }
            }
        }
        else
        {
            int used=0;
            for(const auto index:order)
            {
                const auto& group=groups[index];
                const auto width=widthOf(group)+6;
                if(grouped&&group.menuable&&group.priority>=50)continue;
                if(group.required||used+width<=right-left){keep[index]=true;used+=width;}
            }
        }
        for (std::size_t index=0;index<groups.size();++index)
        {
            const auto& group=groups[index];
            if(!keep[index])
            {
                if (group.menuable) for (const auto& item : group.items) overflowComponents.push_back(item.component);
                else for (const auto& item : group.items) hiddenEditBarComponents.push_back(item.component);
                continue;
            }
            const auto width = widthOf(group);
            if (x > left && x + width > right)
            {
                x=left; y+=36; ++rows;
                if (utau) right=fullRight;
            }
            for (const auto& item : group.items) { placed.push_back({ item.component, { x, y, item.width, 30 } }); x += item.width + 3; }
            x += 3;
        }
        if (!sampleGroups.empty())
        {
            x = left; y += 36; ++rows;
            for (const auto& group : sampleGroups)
            {
                const auto width = widthOf(group);
                if (x > left && x + width > available + 4) { x = left; y += 36; ++rows; }
                for (const auto& item : group.items) { placed.push_back({ item.component, { x, y, item.width, 30 } }); x += item.width + 3; }
                x += 3;
            }
        }
    }
    const auto headerHeight = 36 * rows;
    const auto splitAvailable = std::max(1, area.getHeight() - 8 - headerHeight);
    // Arrangement follows its content (ruler + tracks) within 20-50% unless the
    // user dragged the splitter; the tuning editor keeps the rest.
    const auto desired = timeline.getRulerHeight() + std::max(1, displayedTrackCount) * timeline.getRowHeight() + 18;
    const auto ratio = panelSplitManual ? panelSplitRatio
        : juce::jlimit(0.20f, 0.50f, static_cast<float>(desired) / static_cast<float>(splitAvailable));
    const auto minimumPiano = std::min(160, splitAvailable / 2);
    const auto upperHeight = tracksCollapsed ? 0 : juce::jlimit(std::min(90, splitAvailable - minimumPiano), std::max(90, splitAvailable - minimumPiano),
        static_cast<int>(std::round(static_cast<float>(splitAvailable) * ratio)));
    for(auto* c:{static_cast<juce::Component*>(&trackViewport),static_cast<juce::Component*>(&timelineViewport),static_cast<juce::Component*>(&panelSplitter)})c->setVisible(!tracksCollapsed);
    if(!tracksCollapsed)
    {
        auto upper=area.removeFromTop(upperHeight);trackViewport.setBounds(upper.removeFromLeft(280));timelineViewport.setBounds(upper);
        panelSplitter.setBounds(area.removeFromTop(8));
    }
    const auto header = area.removeFromTop(headerHeight);
    pianoViewport.setVisible(!spliceView);
    if(spliceEditor){spliceEditor->setVisible(spliceView);if(spliceView){spliceEditor->setBounds(area);spliceEditor->toFront(false);}}
    placedEditBarComponents.clear();
    for (const auto& item : placed) { item.component->setBounds(item.bounds.translated(header.getX(), header.getY())); placedEditBarComponents.push_back(item.component); }
    for (auto* c : overflowComponents){
        c->setBounds({});
        if(ds&&(c==&diffSingerContextLabel||c==&diffSingerTimingButton||c==&diffSingerPronunciationButton
            ||c==&diffSingerPitchButton||c==&diffSingerParametersButton))c->setVisible(false);
    }
    for (auto* c : hiddenEditBarComponents) c->setBounds({});
    editBarRows = rows;
    moreActionsButton.setVisible(!spliceView&&!overflowComponents.empty());
    syncSpliceToolbar();reflectNativeTools();
    if(grouped&&spliceView)for(auto* c:placedEditBarComponents)
        if(c!=&tuneViewButton&&c!=&spliceViewButton&&c!=&wrenchButton&&!dynamic_cast<EditorToolBank*>(c))c->setBounds({});
    {
        auto right = juce::Rectangle<int>(header.getX(), header.getY() + 3, available + 4, 30);
        trackSettingsButton.setBounds(right.removeFromRight(rightWidth));
        right.removeFromRight(6);
        if (moreActionsButton.isVisible()) moreActionsButton.setBounds(right.removeFromRight(moreWidth));
    }
    pianoViewport.setBounds(area);
    const bool showTabs=!spliceView&&!pianoRoll.registrationViewActive()&&!sourceEditActive&&area.getHeight()>=144&&area.getWidth()>=410;
    laneTabs.setVisible(showTabs);laneTabs.positionAboveScrollBar();
    pianoRoll.setBottomControlHeight(showTabs?ParameterLaneTabs::stripHeight:0);
    {
        // Zoom controls in the editor's lower-right corner, above the scrollbars.
        const auto scroll = pianoViewport.getScrollBarThickness();
        auto corner = juce::Rectangle<int>(area.getRight() - scroll - 4 - (4 * 30 + 52), area.getBottom() - scroll - 4 - 22, 4 * 30 + 52, 22);
        for (auto* button : { &zoomOutHButton, &zoomInHButton, &zoomOutVButton, &zoomInVButton })
        { button->setBounds(corner.removeFromLeft(30).reduced(1, 0)); }
        zoomFitButton.setBounds(corner.reduced(1, 0));
        for (auto* button : { &zoomOutHButton, &zoomInHButton, &zoomOutVButton, &zoomInVButton, &zoomFitButton })
        { button->setVisible(!spliceView&&area.getHeight() > 80);if(!spliceView)button->toFront(false); }
    }
    if(!pianoInitialScrollSet&&pianoViewport.getHeight()>0)
    {pianoViewport.setViewPosition(0,std::max(0,(pianoRoll.getHeight()-pianoViewport.getHeight())/2));pianoInitialScrollSet=true;}
    applyPendingTrackEditorView();
}

void MainComponent::adjustHorizontalZoom(double factor, bool upperPane)
{
    if (upperPane)
    {
        const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
        const auto next = juce::jlimit(40.0, 8000.0, std::round(timelineHorizontalZoom * factor));
        if (next == timelineHorizontalZoom) return;
        const auto left = timelineViewport.getViewPositionX();
        const auto width = timelineViewport.getViewWidth();
        const auto playhead = timeline.pixelForSeconds(audio.position());
        const auto anchor = playhead >= left && playhead < left + width
            ? audio.position() : timeline.secondsForPixel(left + width / 2);
        timelineHorizontalZoom = next;
        timeline.setPixelsPerSecond(static_cast<float>(next));
        timelineViewport.setViewPosition(juce::jmax(0, timeline.pixelForSeconds(anchor) - width / 2),
                                         timelineViewport.getViewPositionY());
        lastTimelineX = timelineViewport.getViewPositionX();
        lastPianoX = pianoViewport.getViewPositionX();
        return;
    }
    const auto nextZoom = juce::jlimit(zoomSlider.getMinimum(), zoomSlider.getMaximum(),
                                      zoomSlider.getValue() * factor);
    if (std::abs(nextZoom - zoomSlider.getValue()) < 0.001) return;
    zoomSlider.setValue(nextZoom, juce::sendNotificationSync);
}

void MainComponent::adjustVerticalZoom(double factor, bool upperPane)
{
    if (upperPane)
    {
        const auto next = juce::jlimit(0.5, 2.0, std::round(timelineVerticalZoom * factor * 20.0) / 20.0);
        if (next == timelineVerticalZoom) return;
        const auto viewHeight = timelineViewport.getViewHeight();
        const auto ruler = timeline.getRulerHeight();
        const auto anchor = (timelineViewport.getViewPositionY() + viewHeight / 2.0 - ruler)
            / static_cast<double>(timeline.getRowHeight());
        timelineVerticalZoom = next;
        timeline.setRowHeight(static_cast<float>(96.0 * next));
        trackList.setRowHeight(static_cast<float>(96.0 * next));
        timelineViewport.setViewPosition(timelineViewport.getViewPositionX(), juce::jmax(0,
            juce::roundToInt(anchor * timeline.getRowHeight() + ruler - viewHeight / 2.0)));
        trackViewport.setViewPosition(0, timelineViewport.getViewPositionY());
        lastTimelineY = timelineViewport.getViewPositionY();
        lastTrackY = trackViewport.getViewPositionY();
        lastTimelineX = timelineViewport.getViewPositionX();
        lastPianoX = pianoViewport.getViewPositionX();
        if (preferences != nullptr) preferences->setValue("ui.timelineVZoom", next);
        return;
    }
    const auto oldZoom = vZoomSlider.getValue();
    const auto nextZoom = juce::jlimit(vZoomSlider.getMinimum(), vZoomSlider.getMaximum(),
                                      oldZoom * factor);
    if (std::abs(nextZoom - oldZoom) < 0.001) return;

    const auto viewHeight = pianoViewport.getViewHeight();
    const auto oldCentreY = pianoViewport.getViewPositionY() + viewHeight / 2.0;
    vZoomSlider.setValue(nextZoom, juce::sendNotificationSync);
    const auto nextViewY = std::max(0, static_cast<int>(std::round(
        oldCentreY * juce::jlimit(12.0, 48.0, 22.0 * vZoomSlider.getValue())
            / juce::jlimit(12.0, 48.0, 22.0 * oldZoom) - viewHeight / 2.0)));
    pianoViewport.setViewPosition(pianoViewport.getViewPositionX(), nextViewY);
}

void MainComponent::mouseDown(const juce::MouseEvent& event)
{
    if (event.eventComponent != &panelSplitter) return;
    draggingPanelSplitter = true;
    panelSplitterDragScreenY = event.getScreenY();
    // Start from the ACTUAL current split (it may be the automatic one).
    panelSplitterDragRatio = static_cast<float>(timelineViewport.getHeight())
        / static_cast<float>(std::max(1, timelineViewport.getHeight() + pianoViewport.getHeight()));
}

void MainComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (!draggingPanelSplitter || event.eventComponent != &panelSplitter) return;
    // The real split span is the arrangement plus the tuning editor below the
    // edit bar; a fixed header estimate drifted once the bar wrapped.
    const auto splitAvailable = std::max(1, timelineViewport.getHeight() + pianoViewport.getHeight());
    const auto startUpper = panelSplitterDragRatio * static_cast<float>(splitAvailable);
    panelSplitManual = true;
    panelSplitRatio = juce::jlimit(0.10f, 0.85f,
        (startUpper + static_cast<float>(event.getScreenY() - panelSplitterDragScreenY))
            / static_cast<float>(splitAvailable));
    resized();
    repaint();
}

void MainComponent::mouseUp(const juce::MouseEvent&)
{
    if (draggingPanelSplitter && panelSplitManual && preferences != nullptr)
        preferences->setValue("ui.panelSplitRatio", panelSplitRatio);
    draggingPanelSplitter = false;
}

void MainComponent::mouseDoubleClick(const juce::MouseEvent& event)
{
    // Double-clicking the splitter maximizes the tuning editor (and back).
    if (event.eventComponent == &panelSplitter) setTracksCollapsed(!tracksCollapsed);
}

void MainComponent::layoutTrackSettingsPanel()
{
    auto area = trackSettingsPanel.getLocalBounds().reduced(10, 8);
    trackSettingsHeading.setBounds(area.removeFromTop(26)); area.removeFromTop(6);
    const auto row = [&area](juce::Component& c, int height = 28)
    { if (!c.isVisible()) { c.setBounds({}); return; } c.setBounds(area.removeFromTop(height)); area.removeFromTop(4); };
    // The two basic per-track switches come first: they are what the header
    // letters meant, and a short window must not clip them behind the engine
    // choices.
    row(trackSmoothOverlapsToggle, 26); row(trackMatchLevelToggle, 26);
    row(pitchLabel, 20); row(pitchAlgorithm); row(renderOrderLabel, 20); row(renderOrder);
    row(stretchLabel, 20); row(stretchAlgorithm); area.removeFromTop(6);
    row(nativeAudioOverlapButton, 26); row(nsfPitchTransitionsButton, 26); row(nsfNoiseProtectionButton, 26); row(nsfHnsepButton, 26);
    if(phonemizerButton.isVisible()&&pianoPreviewButton.isVisible()){
        auto controls=area.removeFromTop(28);area.removeFromTop(4);
        pianoPreviewButton.setBounds(controls.removeFromRight(std::min(110,controls.getWidth()/2)));
        phonemizerButton.setBounds(controls);
    }else{row(phonemizerButton);row(pianoPreviewButton);}
    row(diffSingerModelButton); row(diffSingerSettingsButton);
}

void MainComponent::setTrackSettingsVisible(bool visible)
{
    trackSettingsVisible = visible;
    dockShowsTrack = visible;
    if (preferences != nullptr) preferences->setValue("ui.trackSettingsVisible", visible);
    resized(); repaint();
}

void MainComponent::showMoreActionsMenu()
{
    // Every hidden action keeps its own control object and callback; the menu
    // only forwards to it, so behaviour is identical to the visible button.
    juce::PopupMenu menu; int id = 1;
    auto actions = std::make_shared<std::vector<std::function<void()>>>();
    juce::String lastLabel;
    for (auto* c : overflowComponents)
    {
        if(c==&diffSingerContextLabel){menu.addSectionHeader(diffSingerContextLabel.getText());continue;}
        if (!c->isVisible()&&c!=&diffSingerTimingButton&&c!=&diffSingerPronunciationButton&&c!=&diffSingerPitchButton&&c!=&diffSingerParametersButton)continue;
        if (auto* editor = dynamic_cast<juce::TextEditor*>(c))
        {
            // Same editor object and commit path (onReturnKey) as the inline field.
            const auto title = lastLabel.isNotEmpty() ? lastLabel : editor->getTooltip();
            menu.addItem(id, title + ": " + editor->getText() + juce::String::fromUTF8("…"), editor->isEnabled());
            actions->push_back([this, safe = juce::Component::SafePointer<juce::TextEditor>(editor), title]
            {
                if (!safe) return;
                auto* prompt = new juce::AlertWindow(title, {}, juce::MessageBoxIconType::NoIcon, this);
                prompt->addTextEditor("value", safe->getText());
                prompt->addButton(strings.text("dialog.apply"), 1, juce::KeyPress(juce::KeyPress::returnKey));
                prompt->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
                prompt->enterModalState(true, juce::ModalCallbackFunction::create([safe, prompt](int result)
                {
                    if (result == 1 && safe)
                    {
                        safe->setText(prompt->getTextEditorContents("value"), juce::sendNotification);
                        if (safe->onReturnKey) safe->onReturnKey();
                    }
                }), true);
            }); ++id;
            lastLabel.clear();
            continue;
        }
        if (auto* label = dynamic_cast<juce::Label*>(c)) { lastLabel = label->getText(); continue; }
        if (auto* combo = dynamic_cast<juce::ComboBox*>(c))
        {
            juce::PopupMenu sub;
            for (int i = 0; i < combo->getNumItems(); ++i)
            {
                const auto itemId = combo->getItemId(i);
                sub.addItem(id, combo->getItemText(i), combo->isItemEnabled(itemId), combo->getSelectedId() == itemId);
                actions->push_back([safe = juce::Component::SafePointer<juce::ComboBox>(combo), itemId]
                    { if (safe) safe->setSelectedId(itemId, juce::sendNotificationSync); }); ++id;
            }
            menu.addSubMenu(combo->getTextWhenNothingSelected().isNotEmpty() ? combo->getTextWhenNothingSelected() : combo->getText(), sub);
        }
        else if(c==&autoCrossfadeButton)
        {
            // The compact toolbar no longer exposes the button's secondary
            // click. Keep both modes reachable without implicitly applying one.
            auto safe=juce::Component::SafePointer<MainComponent>(this);
            juce::PopupMenu sub;
            sub.addItem(id++,autoCrossfadeButton.getButtonText(),autoCrossfadeButton.isEnabled());
            actions->push_back([safe]{if(safe&&safe->autoCrossfadeButton.isEnabled())safe->autoCrossfadeButton.triggerClick();});
            sub.addSeparator();auto modes=autoCrossfadeModeMenu();
            for(juce::PopupMenu::MenuItemIterator it(modes);it.next();){const auto& item=it.getItem();
                sub.addItem(id++,item.text,item.isEnabled,item.isTicked);
                actions->push_back([safe,choice=item.itemID]{if(safe)safe->selectAutoCrossfadeMode(choice);});}
            menu.addSubMenu(autoCrossfadeButton.getButtonText(),sub);
        }
        else if (auto* button = dynamic_cast<juce::Button*>(c))
        {
            const auto text = button->getButtonText().isNotEmpty() ? button->getButtonText() : button->getTooltip();
            menu.addItem(id, text, button->isEnabled(), button->getToggleState());
            actions->push_back([safe = juce::Component::SafePointer<juce::Button>(button)] { if (safe) safe->triggerClick(); }); ++id;
        }
        else if (auto* label = dynamic_cast<juce::Label*>(c))
            menu.addSectionHeader(label->getText());
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&moreActionsButton),
        [actions](int chosen) { if (chosen > 0 && chosen <= static_cast<int>(actions->size())) (*actions)[static_cast<std::size_t>(chosen - 1)](); });
}

juce::StringArray MainComponent::diagnosticOverflowItems() const
{
    juce::StringArray items;
    for (auto* c : overflowComponents)
    {
        if (auto* button = dynamic_cast<juce::Button*>(c)) items.add(button->getButtonText().isNotEmpty() ? button->getButtonText() : button->getTooltip());
        else if (auto* combo = dynamic_cast<juce::ComboBox*>(c)) items.add(combo->getText());
        else items.add(c->getName());
    }
    return items;
}

void MainComponent::updatePositionLabel()
{
    const auto seconds = std::max(0.0, audio.position());
    const auto quarter = tempoView.quarterPositionForSeconds(seconds);
    const auto barQuarters = static_cast<double>(std::max(1, tempoView.numerator)) * 4.0
        / static_cast<double>(std::max(1, tempoView.denominator));
    const auto beatQuarters = 4.0 / static_cast<double>(std::max(1, tempoView.denominator));
    const auto bar = static_cast<int>(std::floor(quarter / barQuarters));
    const auto beat = static_cast<int>(std::floor((quarter - bar * barQuarters) / beatQuarters));
    const auto minutes = static_cast<int>(seconds / 60.0);
    const auto text = juce::String(bar + 1) + "." + juce::String(beat + 1) + "   "
        + juce::String(minutes) + ":" + juce::String(seconds - minutes * 60.0, 3).paddedLeft('0', 6);
    if (positionLabel.getText() != text) positionLabel.setText(text, juce::dontSendNotification);
}

void MainComponent::refreshWindowTitle()
{
    auto* window = findParentComponentOfClass<juce::DocumentWindow>();
    if (window == nullptr) return;
    const auto name = currentProjectFile != juce::File{} ? currentProjectFile.getFileNameWithoutExtension()
                                                          : strings.text("title.untitled");
    const auto dirty = hasUnsavedProject();
    const auto title = (dirty ? juce::String("* ") : juce::String()) + name + juce::String::fromUTF8(" \xe2\x80\x94 HachiShifter Next");
    if (title == shownWindowTitle) return;
    shownWindowTitle = title; window->setName(title);
}

void MainComponent::restoreWindowPlacement(juce::DocumentWindow& window)
{
    const auto saved = preferences != nullptr ? preferences->getValue("ui.windowPlacement") : juce::String();
    if (saved.isNotEmpty() && window.restoreWindowStateFromString(saved)) return;
    // First run: most of the work area rather than a fixed 1280x760, which
    // left the tuning editor a few semitones tall on scaled displays.
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        const auto user = display->userArea;
        window.centreWithSize(juce::jmax(900, juce::roundToInt(static_cast<float>(user.getWidth()) * .88f)),
                              juce::jmax(560, juce::roundToInt(static_cast<float>(user.getHeight()) * .88f)));
    }
}

void MainComponent::saveWindowPlacement(juce::DocumentWindow& window)
{
    if (preferences == nullptr) return;
    preferences->setValue("ui.windowPlacement", window.getWindowStateAsString());
    preferences->saveIfNeeded();
}

void MainComponent::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if(source==&audio){flushStoppedSong();return;}
    if (source == &project)
    {
        const auto document=project.documentIdentity(),revision=project.revisionNumber();
        const bool mixOnly=syncedDocument==document&&project.onlyTrackMixSince(observedDocument,observedRevision);
        observedDocument=document;observedRevision=revision;
        // A music edit may already be pinned for this run. Mixer values are
        // independent, including when both edits arrive in one notification.
        if(syncedDocument==document)audio.updateTrackMix(project.trackListSnapshot(),document);
        if(mixOnly){menuItemsChanged();return;}
        const auto changeTrace=juce::SystemStats::getEnvironmentVariable("HACHI_UI_CHANGE_TRACE",{});
        const auto changeStart=juce::Time::getMillisecondCounterHiRes();
        const auto traceChange=[&](const char* phase){if(changeTrace.isNotEmpty())juce::File(changeTrace).appendText(juce::String(phase)+" ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-changeStart,3)+"\n");};
        stopSourcePreview();
        // The inspector and preparation worker consume the same immutable
        // revision. Do not copy every note and waveform twice on release.
        const auto published=std::make_shared<const ProjectData>(project.snapshot());
        const auto& data=*published;traceChange("Main snapshot");
        tempoView.bpm = data.bpm; tempoView.tempoChanges = data.tempoChanges;
        tempoView.numerator = data.numerator; tempoView.denominator = data.denominator;
        tempoView.beatOriginSeconds = data.beatOriginSeconds;
        if (static_cast<int>(data.tracks.size()) != displayedTrackCount)
        { displayedTrackCount = static_cast<int>(data.tracks.size()); resized(); }
        // Model-side writers (analysis results, imports) publish manifests from
        // the project itself: refresh views only, never re-derive bindings here.
        checkExternalManifestChanges(false);
        setAssetManagerVisible(data.assetManagerVisible);
        if (assetManager != nullptr)
            assetManager->setProjectVoicebanks(data);
        const auto trackExists = std::any_of(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track) { return track.id == selectedTrackId; });
        if (!trackExists) selectedTrackId=data.lastActiveTrackId;
        if(!trackExists&&std::none_of(data.tracks.begin(),data.tracks.end(),[this](const auto& t){return t.id==selectedTrackId;}))selectedTrackId.clear();
        if (selectedTrackId.isEmpty())
        {
            const auto firstCompose = std::find_if(data.tracks.begin(), data.tracks.end(),
                [](const auto& track) { return track.compose; });
            if (firstCompose != data.tracks.end()) selectedTrackId = firstCompose->id;
        }
        // A region retains its identity when transferred to another lane.
        // Rebind the lower editor to its new owner, including after undo/redo.
        for (const auto& track : data.tracks)
            if (std::any_of(track.clips.begin(), track.clips.end(),
                [this](const auto& clip) { return clip.id == selectedClipId; })) {
                selectedTrackId = track.id; break;
            }
        traceChange("Main views before audio");
        syncAudioSnapshot(published);traceChange("Main audio queued");
        scheduleNativeTrimSourceAnalysis(data);traceChange("Main analysis scheduled");
        trackList.setSelectedTrack(selectedTrackId);traceChange("Main track selected");
        // The roll handles project changes in its own model listener. Calling
        // its focus setter again for the same lane rebuilds note-hit geometry.
        if (!pianoRoll.hasFocusedTrack(selectedTrackId)) pianoRoll.setFocusedTrack(selectedTrackId);
        if(editorViewDocument!=project.documentIdentity())restoreTrackEditorView(selectedTrackId);
        traceChange("Main roll focused");
        const auto clipExists = selectedClipId.isNotEmpty() && std::any_of(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track) { return std::any_of(track.clips.begin(), track.clips.end(),
                [this](const auto& clip) { return clip.id == selectedClipId; }); });
        if (!clipExists)
        {
            selectedClipId.clear();
            if (!pianoRoll.hasFocusedClip({})) pianoRoll.setFocusedClip({});
        }
        auto noteExists = false;
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips)
                noteExists = noteExists || std::any_of(clip.notes.begin(), clip.notes.end(),
                    [this](const auto& note) { return note.id == selectedNoteId; });
        if (!noteExists) selectedNoteId.clear();
        traceChange("Main selection validated");
        // Control refresh already updates the inspector after selection validation.
        refreshProjectControls(&data);traceChange("Main controls refreshed");
        refreshRegistrationFromProject();
        menuItemsChanged();traceChange("Main notification complete");
    }
}

void MainComponent::refreshSelectionSummary()
{
    const auto ids=pianoRoll.selectedNoteIds();
    const auto revision=project.revisionNumber();
    if(ids==selectionSummaryIds && revision==selectionSummaryRevision)return;
    selectionSummaryIds=ids;selectionSummaryRevision=revision;
    if(ids.empty()){selectionSummaryLabel.setText({},juce::dontSendNotification);return;}
    const auto [notes,regions]=project.selectionCounts(ids);
    selectionSummaryLabel.setText(notes ? strings.text("status.selectionSummary").replace("{notes}",juce::String(notes))
        .replace("{regions}",juce::String(regions)) : juce::String{},juce::dontSendNotification);
}

void MainComponent::timerCallback()
{
    const auto tickStartMs = juce::Time::getMillisecondCounterHiRes();
    if(!closingUI&&tickStartMs>=nextOutputCheckMs){
        nextOutputCheckMs=tickStartMs+1500.;
        if(auto* window=settingsWindows.findVisible<SettingsComponent>())
            static_cast<SettingsComponent*>(window->getContentComponent())->updateUtauResampler();
        if(!audio.isPlaying()&&!exportBlocksProjectEdits()&&!sourceEditActive)refreshMissingResampler();
    }
    double utauWaveformMs = 0.0, nativeWaveformMs = 0.0;
    struct FinishTickTrace
    {
        const juce::String& path;
        double start;
        const double& utau;
        const double& native;
        ~FinishTickTrace()
        {
            if (path.isEmpty()) return;
            juce::File(path).appendText("tick at=" + juce::String(start, 2)
                + " ms=" + juce::String(juce::Time::getMillisecondCounterHiRes() - start, 3)
                + " utau=" + juce::String(utau, 3) + " native=" + juce::String(native, 3) + "\n");
        }
    } tickTrace{uiTickTracePath, tickStartMs, utauWaveformMs, nativeWaveformMs};
    if(!sourcePreviewOfflineForTest&&!editingMixOfflineForTest){
        const auto state=audio.pollPlaybackOutput();
        if(state==AudioEngine::OutputState::failed){
            stopEditorTransport(false);showError(strings.text("status.outputDisconnected"));
        }else if(state==AudioEngine::OutputState::reconnecting)
            holdStatusText(strings.text("status.reconnectingOutput"),250.);
    }
    if(sourcePreviewActive)
    {
        if(!sourcePreviewOwner||!audio.isPlaying())stopSourcePreview();
        return; // source seconds must never move the song playhead/follow view
    }

    flushStoppedSong();
    if(!audio.preparationPending()&&displayedLevelRevision!=nativeLevelRevision()){
        displayedLevelRevision=nativeLevelRevision();pianoRoll.repaint();
    }
    refreshAfterVoicebankChange();
    pollLiveMcp();
    // CallOutBox/peerless picker timers are not reliable while the popup is
    // modal or embedded. The Alt-wheel path already polls independently, but
    // the visible replacement picker must also advance its worker watchdog,
    // status text and completion callback from Main's guaranteed 30 Hz timer.
    if(materialInputSession&&materialInputSession->active&&(!materialInputSession->ready||materialInputSession->resolving))
        pollMaterialPronunciationInput(materialInputSession);
    refreshSelectionSummary();
    updateNoteDanceKeys();
    pianoRoll.advanceNoteDance();
    static juce::String previousModalState;
    auto* modal = juce::Component::getCurrentlyModalComponent();
    const auto modalState = modal == nullptr ? juce::String("none")
        : modal->getName() + "; visible=" + juce::String(modal->isShowing() ? 1 : 0)
            + "; bounds=" + modal->getScreenBounds().toString();
    if (modalState != previousModalState)
    {
        startupLog("UI modal: " + modalState);
        previousModalState = modalState;
    }
    const auto expectedPlayIcon = audio.isPlaying() ? juce::String("icon.pause")
                                                     : juce::String("icon.play");
    if (playButton.getComponentID() != expectedPlayIcon)
    {
        playButton.setComponentID(expectedPlayIcon);
        playButton.setTooltip(strings.text(audio.isPlaying() ? "transport.pause" : "transport.play"));
        playButton.repaint();
    }
    // Read one transport instant before the rest of the tick can change it.
    const auto playbackPosition=audio.position();
    pianoRoll.setPlayheadSeconds(playbackPosition);
    timeline.setPlayheadSeconds(playbackPosition);
    updatePlaybackFollow(playbackPosition,audio.isPlaying());
    updatePositionLabel();
    refreshWindowTitle();
    {
        // Returning to the window is when a hand/other-app edit of otto.ini
        // becomes relevant; poll only on that edge, never every frame.
        const auto active = juce::Process::isForegroundProcess();
        if (active && !windowWasActive) checkExternalManifestChanges();
        windowWasActive = active;
    }
    // Which UTAU notes have audio to show.  The roll compares each against the
    // note still under it, so a render finishing here is what makes a waveform
    // appear and an edit is what makes it go.
    {
        // Storing the prediction of the render just finished is not an edit by
        // the user: it must not cancel the playback waiting for that render.
        cancelSupersededPlayback();
        const auto before=project.revisionNumber();
        const bool waiting=playWhenRenderReady&&pendingPlaybackScope.revision==before;
        rememberDiffSingerParameters();
        if(const auto after=project.revisionNumber();waiting&&playWhenRenderReady&&after==before+1)pendingPlaybackScope.revision=after;
    }
    {
        const auto utauStartMs = juce::Time::getMillisecondCounterHiRes();
        pianoRoll.setUtauNoteWaveforms(audio.utauNoteWaveforms());
        utauWaveformMs = juce::Time::getMillisecondCounterHiRes() - utauStartMs;
    }
    if(viewOptions.nativeRenderedWaveform)
    {
        // Where the editor is looking: a rebuild measures those clips first.
        // The ordering never changes what is measured, only when.
        const auto visible = pianoRoll.visibleTimeRange();
        audio.prioritiseNativeWaveformRefresh(visible.first, visible.second);
        const auto nativeStartMs = juce::Time::getMillisecondCounterHiRes();
        // Bounded slice of any pending waveform rebuild, then a shared_ptr swap
        // below. This tick never walks a clip's samples.
        audio.refreshNativeWaveforms();
        nativeWaveformMs = juce::Time::getMillisecondCounterHiRes() - nativeStartMs;
    }
    if(viewOptions.nativeRenderedWaveform)
    {
        const auto nativeWaveforms=audio.nativeClipWaveforms();
        pianoRoll.setNativeClipWaveforms(nativeWaveforms);
        timeline.setNativeClipWaveforms(nativeWaveforms);
    // A waveform is being RE-MEASURED, which is not a render. The banner and the
    // arrangement-lane notice both say so with their own key and the real counts.
        const auto refresh = audio.nativeWaveformRefreshStatus();
        pianoRoll.setNativeWaveformRefreshState(refresh.pending&&pianoRoll.showsRenderedWave(), refresh.settled,
            refresh.total, refresh.elapsedMs, uiWaveBannerEnabled());
    }
    if(projectRecovery&&projectRecovery->captureDue(tickStartMs))rememberTrackEditorView();
    if (projectRecovery)
        if (const auto result=projectRecovery->tick(project,currentProjectFile,
            hasUnsavedProject(),juce::Time::getMillisecondCounterHiRes()))
        {
            if (result->isNotEmpty() && *result!=lastRecoveryError)
                showError(strings.text("recovery.failed")+"\n"+*result);
            lastRecoveryError=*result;
        }
    trackList.refreshMeters();
    // An export that arrives while the song's audio is still being prepared is
    // QUEUED, not refused. The request waits for the preparation generation it
    // asked for -- inside AudioEngine::exportWav on the owned writer, on the
    // completion signal, never on this thread and never on the preparation
    // lane -- and this tick only reports the wait with elapsed seconds, keeping
    // the cancel control live. Nothing here blocks, so the window keeps
    // repainting at its 30 Hz heartbeat for the whole wait.
    {
        // One control for both phases. The export waits for preparation in two
        // different threads -- this tick (before the writer starts) and the owned
        // writer (once it owns the pass) -- and that wait is the same user-visible
        // operation. Hiding the button when the writer took over left the status
        // saying "waiting (12.3 s)" with nothing to press.
        const auto cancelLive = exportWaitingForRender
            && (uiExportWriterCancelEnabled() || !exportWriting);
        if (cancelExportButton.isVisible() != cancelLive)
        {
            cancelExportButton.setVisible(cancelLive);
            resized(); // the footer only reserves the button while it is shown
        }
    }
    if (exportWaitingForRender && exportCancelRequested)
    {
        if (!exportWriting) { cancelQueuedExport(); return; }
        if (!uiExportWriterCancelEnabled())
            exportCancelRequested = false; // old path: the writer owns the pass
        else if (exportWriteJob && !exportWriteCancelForwarded)
        {
            // Hand the click to the owned writer instead of swallowing it. Only
            // that thread can leave the wait it is sitting in; it reports back
            // through finishAsyncExport(cancelled), which owns the teardown.
            exportWriteCancelForwarded = true;
            requestExportWriteCancel();
            statusLabel.setText(strings.text("status.exportCancelling"), juce::dontSendNotification);
            repaint();
        }
    }
    if (exportWaitingForRender && exportSession && exportSession->preparationPending())
    {
        // A forwarded cancel is being honoured; "waiting" would contradict it.
        if (exportWriteCancelForwarded) return;
        const auto tenths = exportWaitElapsedTenths();
        if (tenths != exportWaitShownTenths)
        {
            exportWaitShownTenths = tenths;
            statusLabel.setText(strings.text("status.exportWaitingPreparation")
                    .replace("{seconds}", juce::String(tenths / 10.0, 1)),
                juce::dontSendNotification);
            repaint();
        }
        return; // a queued export never blocks a tick
    }
    // An export asked for the whole song to be rendered and is waiting for it.
    // Once the render is finished the write itself goes to the owned writer, so
    // this tick returns instead of mixing the song here -- the window keeps
    // repainting and the status keeps moving while the files are written.
    if (exportWaitingForRender && exportSession && !exportSession->renderProgress())
    {
        if (exportWriting)
        {
            statusLabel.setText(strings.text("status.exporting") + "  "
                + juce::String(exportWriteDone->load(std::memory_order_acquire))
                + "/" + juce::String(int(pendingExport.size())),
                juce::dontSendNotification);
        }
        else if (uiSingleExportPath() || uiExportWorkerEnabled())
        {
            beginAsyncExport();
            if (exportWriting) return; // keep this tick short; the writer reports back
        }
        else
        {
            finishExport();
            return;
        }
    }
    if (exportWaitingForRender && exportSession){
        if(const auto render=exportSession->renderProgress()){
            showingRenderProgress=true;progress=*render;
            statusLabel.setText(strings.text("status.exportRendering")+"  "+juce::String(*render*100.,0)+"%",juce::dontSendNotification);
        }
        return;
    }
    // --- stopping a whole-song pre-render ----------------------------------
    // The status bar has always reported this pass with a percentage and offered
    // nothing to do about it. The control appears only after the pass has lasted
    // long enough to be worth stopping, so a short re-render cannot make a button
    // flash in the footer.
    {
        const auto nowMs = juce::Time::getMillisecondCounterHiRes();
        const auto preparing = audio.preparationPending() || audio.renderProgress().has_value();
        if (!preparing) renderProgressSinceMs = 0.0;
        else if (renderProgressSinceMs == 0.0) renderProgressSinceMs = nowMs;
        const auto live = uiRenderCancelEnabled() && preparing && !exportBlocksProjectEdits()
            && !importInProgress && !renderCancelPending && renderProgressSinceMs != 0.0
            && nowMs - renderProgressSinceMs >= 400.0;
        if (cancelRenderButton.isVisible() != live)
        {
            cancelRenderButton.setVisible(live);
            resized();
        }
        if (renderCancelPending && !audio.preparationPending()
            && !audio.renderProgress().has_value())
        {
            // The engine settles every clip the abandoned pass left unfinished
            // before it clears "preparing", so reaching here means nothing is in
            // flight any more: the state ends with a message the user can read.
            renderCancelPending = false;
            showStatusText(strings.text("status.renderCancelled"), 4000.0);
            repaint();
        }
    }
    // Diagnostic bench (HACHI_UI_BENCH_EXPORT=<wav>, needs HACHI_UI_TICK_TRACE):
    // drives one real export through startExport so the message-thread
    // heartbeat can be measured across the write. Unset in normal runs.
    if (uiTickTracePath.isNotEmpty() && uiExportBenchTarget.isNotEmpty()
        && !uiExportBenchDone && !exportBlocksProjectEdits() && !importInProgress)
    {
        const auto benchNow = juce::Time::getMillisecondCounterHiRes();
        if (uiBenchOpenedMs == 0.0 && currentProjectFile.getFullPathName().isNotEmpty())
        {
            uiBenchOpenedMs = benchNow;
            juce::File(uiTickTracePath).appendText("bench_opened at=" + juce::String(benchNow, 2) + "\n");
        }
        if (uiBenchOpenedMs != 0.0 && benchNow - uiBenchOpenedMs > 6000.0 && audio.renderProgress())
        {
            // Why the bench cannot start: the song has not pre-rendered.
            static double lastWaitLog = 0.0;
            if (benchNow - lastWaitLog > 5000.0)
            {
                lastWaitLog = benchNow;
                const auto data = project.snapshot();
                juce::File(uiTickTracePath).appendText("bench_wait at=" + juce::String(benchNow, 2)
                    + " render=" + juce::String(*audio.renderProgress(), 3)
                    + " tracks=" + juce::String(int(data.tracks.size()))
                    + " rate=" + juce::String(audio.playbackSampleRate(), 1)
                    + " warnings=" + audio.activeRenderWarnings().substring(0, 120) + "\n");
            }
        }
        if (uiBenchOpenedMs != 0.0 && benchNow - uiBenchOpenedMs > 6000.0 && !audio.renderProgress())
        {
            const auto data = project.snapshot();
            auto benchTrack = juce::String{};
            for (const auto& track : data.tracks)
                if (!track.referenceOnly && !track.muted && !track.clips.empty())
                {
                    // A composed track is the interesting case; a backing track
                    // still mixes the whole song and needs no pre-render.
                    if (track.compose) { benchTrack = track.id; break; }
                    if (benchTrack.isEmpty()) benchTrack = track.id;
                }
            if (benchTrack.isNotEmpty())
            {
                uiExportBenchDone = true;
                juce::File(uiTickTracePath).appendText("bench_export_started track="
                    + benchTrack + "\n");
                startExport({{{}, {}, juce::File(uiExportBenchTarget)}},
                            {}, {}, {48000, 2, 24});
            }
            else
            {
                static double lastNoTrackLog = 0.0;
                if (benchNow - lastNoTrackLog > 5000.0)
                {
                    lastNoTrackLog = benchNow;
                    juce::File(uiTickTracePath).appendText("bench_no_track tracks="
                        + juce::String(int(data.tracks.size()))
                        + " warnings=" + audio.activeRenderWarnings().substring(0, 120) + "\n");
                }
            }
        }
    }
    const auto keepDiffSingerStatus = diffSingerBusy
        || juce::Time::getMillisecondCounterHiRes() < diffSingerStatusUntil;
    if (!importInProgress)
    {
        if (const auto render = audio.renderProgress())
        {
            showingRenderProgress = true;
            progress = *render;
            const auto percent = juce::String(static_cast<int>(
                std::round(*render * 100.0))) + "%";
            if (!keepDiffSingerStatus) statusLabel.setText(activeUtauSelectionCount > 0
                    ? strings.text("status.utauSelectionRendering").replace("{count}",juce::String(activeUtauSelectionCount)).replace("{percent}",percent)
                    : strings.text("status.rendering") + "  " + percent,
                juce::dontSendNotification);
        }
        else
        {
            if (showingRenderProgress)
            {
                showingRenderProgress = false;
                progress = 0.0;
            }
            if (pendingNativeAnalyses > 0)
            {
                if (!keepDiffSingerStatus)
                    statusLabel.setText(strings.text("status.analyzing") + "  "
                        + nativeAnalysisName + "  "
                        + juce::String(static_cast<int>(std::round(nativeAnalysisProgress * 100.0)))
                        + "%", juce::dontSendNotification);
            }
            else
            {
                const auto backend = fbfq::statusText(audio.activeRenderBackends(), strings);
                const auto renderWarning = fbfq::warningText(audio.activeRenderWarnings());
                // Edits the chosen backend cannot honour: editing never hides a
                // feature, so this is the one place the difference is stated.
                const auto capabilityEngine = audio.currentUtauOutputEngine();
                if (capabilityWarningsRevision != project.revisionNumber()
                    || capabilityWarningsEngine != int(capabilityEngine))
                {
                    capabilityWarningsRevision = project.revisionNumber();
                    capabilityWarningsEngine = int(capabilityEngine);
                    capabilityWarningsCache = AudioEngine::renderCapabilityWarnings(
                        project.snapshot(), capabilityEngine).joinIntoString("；");
                }
                const auto& capability = capabilityWarningsCache;
                const auto readyText = (deferredSongSync?strings.text("transport.pinned"):audio.isPlaying() ? strings.text("transport.play")
                                                : strings.text("status.ready"))
                                        + "  " + juce::String(audio.position(), 2) + " s"
                                        + (backend.isNotEmpty() ? utf8("  ·  ") + backend : juce::String())
                                        + (renderWarning.isNotEmpty()
                                            ? utf8("  ·  UTAU: ") + renderWarning : juce::String())
                                        + (capability.isNotEmpty()
                                            ? utf8("  ·  ⚠ ") + capability : juce::String());
                if (!keepDiffSingerStatus)
                    statusLabel.setText(juce::Time::getMillisecondCounterHiRes() < statusHoldUntilMs
                                            ? statusHoldText : readyText,
                                        juce::dontSendNotification);
            }
        }
        finishPendingEditingMixPlayback();
        cancelSupersededPlayback();
        if (playWhenRenderReady && !audio.preparationPending() && !audio.playbackNeedsRender())
        {
            playWhenRenderReady = false;
            pendingPlaybackScope={};
            const auto start=std::exchange(pendingAuditionStart,std::nullopt);
            juce::String deviceError;
            if (!audio.hasCurrentRenderedAudio() && !audio.renderProgress())
            {
                statusLabel.setText(utf8("UTAU 当前选区没有生成可播放音频"),
                                    juce::dontSendNotification);
            }
            else if (audio.ensureOutputDevice(deviceError))
            {
                armSelectionPlayback(start);
                startPreparedPlayback();
            }
            else showError(strings.text("settings.noAudioDevice") + "\n" + deviceError);
        }
    }

    if (!syncingScroll)
    {
        const bool playing=audio.isPlaying();
        const bool manual=!spliceView&&!(playing&&viewOptions.followPlayback)&&!sourceEditActive;
        const auto timelineX = timelineViewport.getViewPositionX();
        const auto pianoX = pianoViewport.getViewPositionX();
        syncingScroll = true;
        // Scrolling one moves the other to the same instant, not to the same
        // pixel: they measure from different origins and may be at different
        // scales, so a raw pixel is not a place they both understand.  Only
        // for a scroll the user made: while playing the follow owns both, and
        // this cannot tell the two apart.
        if (manual && timelineX != lastTimelineX)
            pianoViewport.setViewPosition(
                std::max(0, pianoRoll.pixelForSeconds(
                    timeline.secondsForPixel(timelineX))),
                pianoViewport.getViewPositionY());
        else if (manual && pianoX != lastPianoX)
            timelineViewport.setViewPosition(
                std::max(0, timeline.pixelForSeconds(
                    pianoRoll.secondsForPixel(pianoX))),
                timelineViewport.getViewPositionY());
        lastTimelineX = timelineViewport.getViewPositionX();
        lastPianoX = pianoViewport.getViewPositionX();
        const auto timelineY = timelineViewport.getViewPositionY();
        const auto trackY = trackViewport.getViewPositionY();
        if (timelineY != lastTimelineY)
            trackViewport.setViewPosition(0, timelineY);
        else if (trackY != lastTrackY)
            timelineViewport.setViewPosition(timelineViewport.getViewPositionX(), trackY);
        lastTimelineY = timelineViewport.getViewPositionY();
        lastTrackY = trackViewport.getViewPositionY();
        syncingScroll = false;
    }
}

void MainComponent::updatePlaybackFollow(double seconds,bool playing)
{
    if(!playing||!viewOptions.followPlayback||sourceEditActive||sourcePreviewActive||syncingScroll
        ||pianoRoll.registrationViewActive()||timelineViewport.isMouseButtonDown(true)||!std::isfinite(seconds))return;
    const juce::ScopedValueSetter<bool> guard(syncingScroll,true);
    if(spliceView&&spliceEditor)
    {
        if(spliceEditor->followingBlocked())return;
        spliceEditor->followPlayback(seconds);
    }
    else
    {
        if(pianoRoll.blocksPlaybackFollow()||pianoViewport.isMouseButtonDown(true))return;
        const auto run=playbackRun&&playbackRun->contains(seconds)?std::optional<juce::Range<int>>(
            juce::Range<int>(pianoRoll.pixelForSeconds(playbackRun->getStart()),pianoRoll.pixelForSeconds(playbackRun->getEnd()))):std::nullopt;
        if(const auto x=followViewPosition(pianoViewport.getViewPositionX(),pianoViewport.getViewWidth(),pianoRoll.pixelForSeconds(seconds),58,run))
            pianoViewport.setViewPosition(*x,pianoViewport.getViewPositionY());
    }
    // The arrangement and active editor have independent zoom. Never make a
    // hidden editor, or a narrower ruler, page the visible editor backwards.
    if(timelineViewport.isVisible())
    {
        const auto phrase=spliceView&&spliceEditor?spliceEditor->loopRange():playbackRun;
        const auto span=phrase&&phrase->contains(seconds)?std::optional<juce::Range<int>>(
            juce::Range<int>(timeline.pixelForSeconds(phrase->getStart()),timeline.pixelForSeconds(phrase->getEnd()))):std::nullopt;
        if(const auto x=followViewPosition(timelineViewport.getViewPositionX(),timelineViewport.getViewWidth(),timeline.pixelForSeconds(seconds),0,span))
            timelineViewport.setViewPosition(*x,timelineViewport.getViewPositionY());
    }
    lastPianoX=pianoViewport.getViewPositionX();lastTimelineX=timelineViewport.getViewPositionX();
}

std::optional<double> MainComponent::viewSecondsLeavingSourceEdit(
    bool wasEnabled, bool nowEnabled, double timelineSeconds)
{
    if (nowEnabled || !wasEnabled) return {};
    return std::max(0.0, timelineSeconds);
}

void MainComponent::setSourceEditMode(bool enabled)
{
    if (pianoRoll.registrationViewActive()) requestRegistrationExit(false);
    if(enabled)dismissMaterialPronunciationInput();
    stopSourcePreview();
    playWhenRenderReady = false;
    const auto wasEnabled = sourceEditActive;
    sourceEditActive = enabled;
    laneTabs.setEnabled(!enabled);
    if(wasEnabled!=enabled)applyViewOptions();
    if (enabled && selectedClipId.isEmpty())
    {
        const auto data = project.snapshot();
        for (const auto& track : data.tracks)
            if (!track.clips.empty())
            {
                selectedClipId = track.clips.front().id;
                break;
            }
    }
    pianoRoll.setSourceEditMode(enabled);
    pianoRoll.setFocusedClip(selectedClipId);
    if (enabled)
    {
        const auto data = project.snapshot();
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips)
                if (clip.id == selectedClipId)
                {
                    audio.setAuditionFile(clip.sourceFile);
                    pianoViewport.setViewPosition(std::max(0, pianoRoll.pixelForSeconds(clip.sourceOffsetSeconds)
                                                              - pianoViewport.getViewWidth() / 4),
                                                  pianoViewport.getViewPositionY());
                }
        loadSampleSettings();
    }
    else
    {
        audio.clearAuditionFile();
        // Coming back from source edit, the roll goes to whatever moment the
        // timeline is showing.  This used to copy the timeline's pixel column
        // straight across, and the two run at different pixels per second, so
        // it landed somewhere else -- and it ran even when source edit had not
        // been on, which both the loudness lane and the point tool ask for on
        // every click.  That is the view sliding for no reason.
        if (const auto seconds = viewSecondsLeavingSourceEdit(
                wasEnabled, enabled,
                timeline.secondsForPixel(timelineViewport.getViewPositionX())))
            pianoViewport.setViewPosition(
                std::max(0, pianoRoll.pixelForSeconds(*seconds)),
                pianoViewport.getViewPositionY());
    }
    noteEditButton.setToggleState(!enabled, juce::dontSendNotification);
    wrenchButton.setToggleState(enabled, juce::dontSendNotification);
    sourceEditHint.setVisible(enabled);
    resized();
}

void MainComponent::focusClip(const juce::String& clipId,const ProjectData* current)
{
    // Focusing may refresh interfaces that re-enter clip selection. A nested
    // request for the clip already being focused must not rebuild again, and the
    // outer frame must keep its own track/clip identity.
    if (focusingClip && clipId == focusingClipId) return;
    const auto previousFocusingClip = focusingClip;
    const auto previousFocusingClipId = focusingClipId;
    focusingClip = true; focusingClipId = clipId;
    const auto releaseClipFocus = [&] { focusingClip = previousFocusingClip; focusingClipId = previousFocusingClipId; };
    stopSourcePreview();
    if (clipId.isNotEmpty() && !timeline.isClipSelected(clipId))
        timeline.setSelectedClips({clipId}, false);
    selectedClipId = clipId;
    if(!pianoRoll.hasFocusedClip(clipId))pianoRoll.setFocusedClip(clipId);
    const auto owned=current?ProjectData{}:project.snapshot();
    const auto& data=current?*current:owned;
    const ClipData* selectedClip = nullptr;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId)
            {
                selectedClip = &clip;
                const bool laneChanged=selectedTrackId!=track.id;
                selectedTrackId = track.id;
                trackList.setSelectedTrack(track.id);
                if(!pianoRoll.hasFocusedTrack(track.id))pianoRoll.setFocusedTrack(track.id);
                if(laneChanged||!current||sourceEditActive)refreshProjectControls(&data);
                break;
            }

    if (!sourceEditActive) { releaseClipFocus(); return; }
    if (selectedClip == nullptr)
    {
        audio.clearAuditionFile();
        releaseClipFocus();
        return;
    }
    audio.setAuditionFile(selectedClip->sourceFile);
    pianoViewport.setViewPosition(std::max(0,
        pianoRoll.pixelForSeconds(selectedClip->sourceOffsetSeconds)
            - pianoViewport.getViewWidth() / 4), pianoViewport.getViewPositionY());
    loadSampleSettings();
    releaseClipFocus();
}

void MainComponent::focusNote(const juce::String& noteId)
{
    selectedNoteId = noteId;
    if(pianoRoll.registrationViewActive()&&noteId.isNotEmpty())selectRegistrationNotes({noteId});
    // Defence in depth: focusing may refresh interfaces that re-enter selection
    // notification. A nested focus for the SAME note must not rebuild again.
    if (focusingNote && noteId == focusingNoteId) return;
    const auto previousFocusing = focusingNote;
    const auto previousFocusingId = focusingNoteId;
    focusingNote = true; focusingNoteId = noteId;
    const auto releaseFocus = [&] { focusingNote = previousFocusing; focusingNoteId = previousFocusingId; };
    if (noteId.isNotEmpty())
    {
        const auto data = project.snapshot();
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips)
                if (std::any_of(clip.notes.begin(), clip.notes.end(),
                    [&noteId](const auto& note) { return note.id == noteId; }))
                {
                    // Editing an extra visible region must not replace the active
                    // region and hide its notes or prune a cross-region selection.
                    const auto keepRegion = !sourceEditActive && clip.showNormalDisplay
                        && track.compose && !track.accompaniment && track.id == selectedTrackId
                        && std::any_of(track.clips.begin(), track.clips.end(),
                            [&](const auto& current) { return current.id == selectedClipId; });
                    if (!keepRegion) focusClip(clip.id,&data);
                    refreshSelectedNoteParameter();
                    releaseFocus();
                    return;
                }
    }
    refreshSelectedNoteParameter();
    releaseFocus();
}

void MainComponent::updateUtauRenderSelection()
{
    cancelSupersededPlayback();
    const auto noteIds = pianoRoll.selectedNoteIds();
    activeUtauSelectionCount = static_cast<int>(noteIds.size());
    audio.setUtauRenderNoteSelection(noteIds);
    // mouseDown clears the visual selection before a new marquee is finished.
    // Do not rebuild an all-history phrase at that transient point; Space with
    // no selection explicitly requests history playback in togglePlayback().
    if (noteIds.empty()) return;
    const auto data = project.snapshot();
    // A selection change while playing does NOT change project content, so it must
    // not rebuild the whole audio graph. Only a voicebank track derives its loaded
    // phrase from the selection; native tracks read content only. The render-note
    // selection above already covers the audible side of a plain selection.
    const auto voicebankScopePlaying = std::any_of(data.tracks.begin(), data.tracks.end(),
        [](const auto& track) { return trackUsesVoicebankSynthesis(track); });
    if (audio.isPlaying()) { if (voicebankScopePlaying) syncAudio(data); return; }
    // A voicebank phrase is selection-driven, so a new selection must rebuild it.
    // For purely native tracks the loaded clips depend on project CONTENT only
    // (rebuildLoadedClips reads no selection), so re-syncing the whole project on
    // every note click would repeat identical work and stall the UI.
    const auto voicebankScope = std::any_of(data.tracks.begin(), data.tracks.end(),
        [](const auto& track) { return trackUsesVoicebankSynthesis(track); });

    std::unordered_set<std::string> validNoteIds;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                validNoteIds.insert(note.id.toStdString());
    accumulatedUtauNoteIds.clear();
    for (const auto& id : noteIds)
        if (validNoteIds.contains(id.toStdString()))
            accumulatedUtauNoteIds.insert(id.toStdString());
    std::optional<double> firstSelectedSeconds;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (accumulatedUtauNoteIds.contains(note.id.toStdString()))
                {
                    const auto start = clip.startSeconds + note.startSeconds;
                    firstSelectedSeconds = firstSelectedSeconds
                        ? std::min(*firstSelectedSeconds, start) : start;
                }
    if (firstSelectedSeconds)
        audio.setPosition(std::max(0.0, *firstSelectedSeconds - 0.05));
    // Establish the audition start before releasing the new render batch.
    if (voicebankScope) syncAudio(data);
    else audio.setAuditionTrack(selectedTrackId);
}

void MainComponent::loadSampleSettings()
{
    sampleSettingsFile = juce::File{};
    const auto data = project.snapshot();
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == selectedClipId)
                sampleSettingsFile = clip.sourceFile;
    sampleSettingsRows = sampleSettingsFile.existsAsFile()
        ? SampleSettings::loadOrDerive(sampleSettingsFile, data)
        : std::vector<SampleRegionSetting>{};
    activeSampleSetting = 0;
    sampleRegionSelector.clear(juce::dontSendNotification);
    for (std::size_t index = 0; index < sampleSettingsRows.size(); ++index)
        sampleRegionSelector.addItem(juce::String(index + 1) + utf8(" · ")
                                     + sampleSettingsRows[index].name,
                                     static_cast<int>(index + 1));
    if (!sampleSettingsRows.empty())
        sampleRegionSelector.setSelectedId(1, juce::dontSendNotification);
    pianoRoll.setSampleRegions(sampleSettingsRows, activeSampleSetting);
    refreshSampleEditors();
}

void MainComponent::refreshSampleEditors()
{
    const auto enabled = activeSampleSetting >= 0
        && activeSampleSetting < static_cast<int>(sampleSettingsRows.size());
    for (auto* editor : { &sampleAliasEditor, &sampleStartEditor, &sampleEndEditor,
                          &sampleAlignmentEditor, &sampleFixedEditor }) editor->setEnabled(enabled);
    if (!enabled)
    {
        for (auto* editor : { &sampleAliasEditor, &sampleStartEditor, &sampleEndEditor,
                              &sampleAlignmentEditor, &sampleFixedEditor }) editor->clear();
        return;
    }
    const auto& row = sampleSettingsRows[static_cast<std::size_t>(activeSampleSetting)];
    sampleAliasEditor.setText(row.name, false);
    sampleStartEditor.setText(juce::String(row.regionStartSeconds, 4), false);
    sampleEndEditor.setText(juce::String(row.regionEndSeconds, 4), false);
    const auto hasP=row.pronunciationKind!=PronunciationKind::transition;
    sampleAlignmentEditor.setEnabled(hasP);sampleAlignmentEditor.setText(hasP?juce::String(row.alignmentSeconds,4):juce::String{},false);
    sampleFixedEditor.setText(juce::String(row.fixedDurationSeconds, 4), false);
    pianoRoll.setSampleRegions(sampleSettingsRows, activeSampleSetting);
}

void MainComponent::commitSampleEditors()
{
    if (activeSampleSetting < 0
        || activeSampleSetting >= static_cast<int>(sampleSettingsRows.size())) return;
    auto& row = sampleSettingsRows[static_cast<std::size_t>(activeSampleSetting)];
    row.name = sampleAliasEditor.getText().trim();
    row.regionStartSeconds = std::max(0.0, sampleStartEditor.getText().getDoubleValue());
    row.regionEndSeconds = std::max(row.regionStartSeconds + 0.001,
                                    sampleEndEditor.getText().getDoubleValue());
    if(row.pronunciationKind!=PronunciationKind::transition)row.alignmentSeconds = juce::jlimit(row.regionStartSeconds, row.regionEndSeconds,
                                        sampleAlignmentEditor.getText().getDoubleValue());
    row.fixedDurationSeconds = juce::jlimit(0.0, row.regionEndSeconds - row.regionStartSeconds,
                                            sampleFixedEditor.getText().getDoubleValue());
    sampleRegionSelector.changeItemText(activeSampleSetting + 1,
        juce::String(activeSampleSetting + 1) + " · " + row.name);
    pianoRoll.setSampleRegions(sampleSettingsRows, activeSampleSetting);
}

void MainComponent::saveSampleSettings()
{
    // Legacy keyboard/test handoff: never publish through the retired inline
    // single-row form. Quick edits share the same guarded multi-row session.
    openSelectedMaterialEditor(true);
}

void MainComponent::importOto()
{
    chooser = std::make_unique<juce::FileChooser>(strings.text("sample.importOto"),
                                                   sampleSettingsFile.getParentDirectory(),
                                                   "oto.ini;*.ini");
    chooser->launchAsync(juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& selected)
        {
            const auto file = selected.getResult();
            if (file == juce::File{}) return;
            juce::String error;
            const auto duration = audio.probeDuration(sampleSettingsFile).value_or(0.0);
            if (!SampleSettings::importOto(file, sampleSettingsFile, duration,
                                           sampleSettingsRows, error))
            {
                showError(error);
                return;
            }
            activeSampleSetting = 0;
            sampleRegionSelector.clear(juce::dontSendNotification);
            for (std::size_t index = 0; index < sampleSettingsRows.size(); ++index)
                sampleRegionSelector.addItem(juce::String(index + 1) + utf8(" · ")
                    + sampleSettingsRows[index].name, static_cast<int>(index + 1));
            sampleRegionSelector.setSelectedId(1, juce::dontSendNotification);
            pianoRoll.setSampleRegions(sampleSettingsRows, activeSampleSetting);
            refreshSampleEditors();
        });
}

bool MainComponent::uiSingleOtoEntryEnabled()
{
    // Same switch the manager reads. On (default) the sampling panel has no oto
    // writer of its own; it opens the one authority on this member instead.
    return AssetManagerComponent::uiSingleOtoEntryEnabled();
}

bool MainComponent::revealOtoMemberInAssetManager(const juce::File& member)
{
    if (member == juce::File{} || !member.existsAsFile()) return false;
    setAssetManagerVisible(true);
    if (assetManager == nullptr) return false;
    if (assetManager->revealMaterialMember(member)) return true;
    // Not inside a folder this manager shows. Say so rather than registering a
    // root (registration would migrate the folder) or writing from here.
    holdStatusText(strings.text("sample.otoManagerHint").replace("{folder}",
        member.getParentDirectory().getFullPathName()), 8000.0);
    return false;
}

void MainComponent::exportOto()
{
    commitSampleEditors();
    if (!sampleSettingsFile.existsAsFile() || sampleSettingsRows.empty()) return;
    if (uiSingleOtoEntryEnabled())
    {
        // C-3: one authority writes a standard oto.ini. The panel's own chooser
        // wrote the same file by a second route with its own wording and no
        // confirmation, so it only locates the member now.
        // HACHI_UI_SINGLE_OTO_ENTRY=0 restores the chooser below.
        revealOtoMemberInAssetManager(sampleSettingsFile);
        return;
    }
    chooser = std::make_unique<juce::FileChooser>(strings.text("sample.exportOto"),
        sampleSettingsFile.getParentDirectory().getChildFile("oto.ini"), "*.ini");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& selected)
        {
            auto file = selected.getResult();
            if (file == juce::File{}) return;
            if (!file.hasFileExtension("ini")) file = file.withFileExtension("ini");
            const auto duration = audio.probeDuration(sampleSettingsFile).value_or(0.0);
            juce::String error;
            if (!SampleSettings::exportOto(file, sampleSettingsFile, sampleSettingsRows,
                                           duration, error)) showError(error);
        });
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { strings.text("menu.file"), strings.text("menu.edit"), strings.text("menu.track"),
             strings.text("menu.view"), strings.text("menu.help") };
}

juce::PopupMenu MainComponent::getMenuForIndex(int index, const juce::String&)
{
    juce::PopupMenu menu;
    if (index == 0)
    {
        menu.addItem(1, strings.text("file.new"));
        menu.addItem(2, strings.text("file.open"));
        menu.addItem(3, strings.text("file.save"));
        menu.addItem(11, strings.text("file.saveAs"));
        menu.addItem(63, strings.text("file.recovery"));
        juce::PopupMenu recent;
        for (int recentIndex = 0; recentIndex < recentProjectPaths.size(); ++recentIndex)
        {
            const juce::File file(recentProjectPaths[recentIndex]);
            recent.addItem(1'000 + recentIndex,
                file.getFileNameWithoutExtension() + "  —  "
                    + file.getParentDirectory().getFullPathName(),
                file.existsAsFile());
        }
        if (recentProjectPaths.isEmpty())
            recent.addItem(999, strings.text("file.recentEmpty"), false);
        menu.addSubMenu(strings.text("file.recent"), recent);
        menu.addItem(8, strings.text("file.export"));
        menu.addItem(12, strings.text("file.exportLastRender"),
                     !lastRenderedNoteIds.empty());
        menu.addItem(14, strings.text("file.exportMidi"));
        menu.addItem(64, utf8("导出当前轨道 UST…"), selectedTrackId.isNotEmpty());
        menu.addSeparator();
        menu.addItem(4, strings.text("file.audio"));
        menu.addItem(5, strings.text("file.melodyne"));
        menu.addItem(6, strings.text("file.midi"));
        menu.addItem(13, strings.text("file.ust"));
        menu.addItem(865,strings.text("autoMaterial.promptAfterImport"),true,
            preferences&&preferences->getBoolValue("import.autoMaterialPrompt",false));
        menu.addSeparator();
        menu.addItem(9, strings.text("file.settings"));
        menu.addItem(10, strings.text("file.assets"));
        menu.addItem(850, strings.text("material.pronunciationInput"));
        menu.addItem(851, strings.text("autoMaterial.command"), automaticMaterialSelectionAvailable());
        menu.addItem(863,strings.text("Register project source materials..."),!projectRegistrationBusy());
        menu.addItem(864,strings.text("Retry material folder registration"),!projectRegistrationRetryRoots.empty());
        menu.addSeparator();
        menu.addItem(7, strings.text("file.exit"));
    }
    else if (index == 1)
    {
        menu.addItem(20, strings.text("edit.undo"), project.canUndo());
        menu.addItem(21, strings.text("edit.redo"), project.canRedo());
        menu.addSeparator();
        menu.addItem(22, strings.text("edit.selectAll"));
        menu.addItem(26, strings.text("edit.deselect"));
        menu.addItem(851, strings.text("autoMaterial.command"), automaticMaterialSelectionAvailable());
        menu.addSeparator();
        const auto hasNotes = !spliceView&&!pianoRoll.selectedNoteIds().empty();
        menu.addItem(16, strings.text(spliceView?"edit.copyAudioNotes":"edit.copyNotes"),spliceView?spliceEditor->selectedId().isNotEmpty():hasNotes);
        menu.addItem(17, strings.text("edit.cutNotes"), spliceView?spliceEditor->selectedId().isNotEmpty():hasNotes);
        const auto canPaste=spliceView?pianoRoll.canPasteAudioNotes():!copiedNotes.empty();
        menu.addItem(51, strings.text("edit.pasteNotesAtOrigin"), canPaste);
        menu.addItem(18, strings.text("edit.pasteNotes"), canPaste);
        menu.addSeparator();
        menu.addItem(58, utf8("HAMOOD 自动和声…"), !diffSingerBusy);
        const bool canPitchEdit = hasNotes && pitchAlgorithm.getSelectedId()!=speechItem;
        menu.addItem(27, strings.text("edit.transposeCents"), canPitchEdit);
        menu.addItem(28, strings.text("edit.setPitch"), canPitchEdit);
        menu.addItem(29, strings.text("edit.averagePitch"), canPitchEdit);
        menu.addItem(19, strings.text("edit.quantizePitch"), canPitchEdit);
        menu.addSeparator();
        // Text pronunciation tools do not choose or change a synthesis backend.
        menu.addItem(hanziToPinyinMenuItem, strings.text("edit.hanziToPinyin"),
                     selectedTrackId.isNotEmpty());
        menu.addItem(866, strings.text("jp.pronunciation.kanaCommand"), japanesePronunciationAvailable());
        menu.addItem(867, strings.text("jp.pronunciation.readingCommand"), japanesePronunciationAvailable());
        // Melodyne-style workflow: a reference performance and a tuned track, plus
        // aligning dropped-in material without cutting it into pieces first.
        menu.addSeparator();
        menu.addItem(868, strings.text("melodyne.pairReference"),
                     selectedTrackId.isNotEmpty() && !pianoRoll.selectedNoteIds().empty()
                         ? true : selectedTrackId.isNotEmpty());
        menu.addItem(869, strings.text("melodyne.alignToPlayhead"),hasNotes);
        const bool separationAvailable = spliceView?spliceEditor->canSeparate():pianoRoll.separationToolsAvailable();
        const auto activeTool=!spliceView?pianoRoll.currentTool():spliceEditor->splitting()?PianoRollComponent::Tool::noteSeparation:
            spliceEditor->changingSeparation()?PianoRollComponent::Tool::noteSeparationType:PianoRollComponent::Tool::note;
        if (PianoRollComponent::shortcutTableEnabled())
        {
            // The menu rows, their captions and their key suffixes are the
            // roll's editorShortcuts() table, the same one the handler reads.
            for (const auto& shortcut : PianoRollComponent::editorShortcuts())
            {
                if (shortcut.menuCaptionKey == nullptr || shortcut.menuId == 0) continue;
                const bool enabled=shortcut.condition==PianoRollComponent::ShortcutCondition::separationTools?separationAvailable:!spliceView&&timeHandleButton.isEnabled();
                menu.addItem(shortcut.menuId,
                             PianoRollComponent::shortcutLabel(shortcut, strings),
                             enabled,
                             enabled
                                  && activeTool == shortcut.menuTool);
            }
        }
        else
        {
            menu.addItem(875, strings.text("melodyne.noteSeparationTool") + " (F6)", separationAvailable,
                         separationAvailable && activeTool == PianoRollComponent::Tool::noteSeparation);
            menu.addItem(876, strings.text("melodyne.separationTypeTool") + " (F6 × 2)", separationAvailable,
                         separationAvailable && activeTool == PianoRollComponent::Tool::noteSeparationType);
        }
        const auto dsData = project.snapshot();
        const auto dsTrack = std::find_if(dsData.tracks.begin(), dsData.tracks.end(),
            [this](const auto& t) { return t.id == selectedTrackId; });
        const auto canGenerate = dsTrack != dsData.tracks.end() && trackIsDiffSinger(*dsTrack);
        if (canGenerate)
        {
            menu.addSectionHeader(utf8("谋•UTAU / DiffSinger"));
            const auto selected = !pianoRoll.selectedNoteIds().empty();
            menu.addItem(53,utf8("DS 重生成选中音符 pitch（保留其他音高）"),selected&&!diffSingerBusy);
            menu.addItem(57,utf8("DS 重新生成整轨 pitch"),!diffSingerBusy);
            menu.addItem(56, utf8("DS 发音转换 / 读音覆盖…"), !diffSingerBusy);
            menu.addItem(55, utf8("DS 音素时长…"), !diffSingerBusy);
        }
        menu.addItem(54, utf8("取消 DiffSinger 任务"), diffSingerBusy);
        menu.addSeparator();
        menu.addItem(23, strings.text("edit.copyClip"), selectedClipId.isNotEmpty());
        menu.addItem(24, strings.text("edit.pasteClip"), copiedClipId.isNotEmpty());
        menu.addItem(25, strings.text("edit.duplicateClip"), selectedClipId.isNotEmpty());
    }
    else if (index == 2)
    {
        menu.addItem(36,strings.text("New HachiShifter track"));
        menu.addItem(861,strings.text("New UTAU track"));
        menu.addItem(862,strings.text("New DiffSinger track"));
        menu.addItem(37, strings.text("track.addAudio"));
        menu.addItem(accompanimentTrackMenuItem, strings.text("track.newAccompaniment"));
        menu.addSeparator();
        const auto data = selectedTrackId.isNotEmpty() || selectedClipId.isNotEmpty()
            ? project.snapshot() : ProjectData{};
        const auto selected = std::find_if(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track) { return track.id == selectedTrackId; });
        const auto hasSelectedTrack = selectedTrackId.isNotEmpty() && selected != data.tracks.end();
        const auto gridAvailable = hasSelectedTrack && trackAllowsMld5NativeGridChoice(*selected);
        menu.addItem(38, strings.text("track.rename"), selectedTrackId.isNotEmpty());
        if(hasSelectedTrack)addEditorTypeMenu(menu,*selected);
        menu.addItem(duplicateTrackMenuItem,strings.text("track.duplicate"),hasSelectedTrack&&!selected->scoreReferenceOnly&&!communityDatasetImportBlocksProjectEdits()&&!exportBlocksProjectEdits());
        menu.addItem(31, strings.text("track.toggleCompose"), selectedTrackId.isNotEmpty()
            && (!hasSelectedTrack || !selected->accompaniment));
        menu.addItem(mld5NativeGridMenuItem, strings.text("track.mld5NativeGrid"),
            gridAvailable && !communityDatasetImportBlocksProjectEdits(), gridAvailable && selected->mld5UseNativeGrid);
        juce::PopupMenu editingMix;
        editingMix.addItem(editingMixFirstMenuItem, strings.text("track.editingMixEdit"));
        editingMix.addItem(editingMixFirstMenuItem+1, strings.text("track.editingMixReference"));
        editingMix.addItem(editingMixLastMenuItem, strings.text("track.editingMixAll"));
        editingMix.addSeparator();
        editingMix.addItem(editingMixFaderMenuItem, strings.text("track.editingMixFader"));
        menu.addSubMenu(strings.text("track.editingMix"),editingMix,
            hasSelectedTrack&&trackShowsAllNativeRegions(*selected)&&!selected->referenceOnly
            &&!sourceEditActive&&!exportBlocksProjectEdits()&&!communityDatasetImportBlocksProjectEdits());
        menu.addSeparator();
        // Measuring a lane's source F0 again is a project edit, so it follows
        // exactly the gates an edit does; a lane whose media cannot be read is
        // not offered at all. HACHI_UI_REANALYSE_SOURCE_PITCH=0 removes it.
        if (uiReanalyseSourcePitchEnabled())
            menu.addItem(reanalyseSourcePitchMenuItem,
                         strings.text("track.reanalyseSourcePitch"),
                         hasSelectedTrack && !selected->accompaniment && (!selected->referenceOnly || trackShowsAllNativeRegions(*selected))
                             && !selected->scoreReferenceOnly && pendingNativeAnalyses == 0
                             && !exportBlocksProjectEdits()
                             && !communityDatasetImportBlocksProjectEdits()
                             && std::any_of(selected->clips.begin(), selected->clips.end(),
                                 [](const auto& clip)
                                 {
                                     const auto regions = clipSourceRegions(clip);
                                     return std::any_of(regions.begin(), regions.end(),
                                         [](const ClipData* source)
                                         {
                                             return source->sourceFile.existsAsFile()
                                                 && !source->notes.empty();
                                         });
                                 }));
        auto selectedClipMuted = false;
        if (selectedClipId.isNotEmpty())
        {
            for (const auto& track : data.tracks)
                for (const auto& clip : track.clips)
                    if (clip.id == selectedClipId) selectedClipMuted = clip.requestedMute();
        }
        menu.addItem(34, strings.text(selectedClipMuted ? "clip.unmute" : "clip.mute"),
                     selectedClipId.isNotEmpty());
        menu.addItem(35, strings.text("clip.gain"), selectedClipId.isNotEmpty());
        menu.addSeparator();
        menu.addItem(32, strings.text("track.delete"), selectedTrackId.isNotEmpty());
        menu.addItem(33, strings.text("clip.delete"), selectedClipId.isNotEmpty());
    }
    else if (index == 3)
    {
        juce::PopupMenu zoom;
        zoom.addItem(40, strings.text("view.zoomIn"));
        zoom.addItem(41, strings.text("view.zoomOut"));
        zoom.addItem(42, strings.text("view.zoomFit"));
        zoom.addItem(44, strings.text("view.vZoomIn"));
        zoom.addItem(45, strings.text("view.vZoomOut"));
        menu.addSubMenu(strings.text("view.zoomGroup"),zoom);
        menu.addSeparator();
        menu.addItem(43, strings.text("view.showWaveforms"), true, displayedTrackType==TrackType::hachi&&!sourceEditActive?viewOptions.tuningWaves:showWaveforms);
        appendEditorViewItems(menu);
        menu.addSeparator();
        menu.addItem(46, strings.text("trackSettings.title"), true, trackSettingsVisible&&dockShowsTrack);
        menu.addItem(895,strings.text("localAi.title"),true,aiDock&&aiDock->isVisible());
        menu.addItem(896,strings.text("analysisCache.title"));
    }
    else
        menu.addItem(50, strings.text("help.about"));
    return menu;
}

void MainComponent::menuItemSelected(int id, int)
{
    if(id==895){toggleAiChat();return;}
    if(id==896){
        juce::Component::SafePointer<MainComponent> safe(this);
        ownedAnnotationExecutor()([safe]{
            const auto info=acache::inspect();
            juce::MessageManager::callAsync([safe,info]{
                if(!safe||safe->closingUI)return;
                const auto& text=safe->strings;
                const auto number=[](std::uint64_t n){return juce::String(juce::int64(n));};
                const auto size=[](std::uint64_t bytes){return juce::String(double(bytes)/1048576.,1)+" MiB";};
                const juce::File folder(juce::String(info.path));
                const auto body=info.path.empty()?text.text("analysisCache.disabled"):text.text("analysisCache.storage")
                    .replace("{ram}",size(info.memoryBytes)).replace("{size}",size(info.diskBytes)).replace("{count}",number(info.files))
                    +"\n\n"+text.text("analysisCache.session").replace("{ramHits}",number(info.total.memory)).replace("{diskHits}",number(info.total.disk))
                    .replace("{saved}",number(info.total.writes)).replace("{invalid}",number(info.total.invalid))+"\n\n"+folder.getFullPathName();
                auto* dialog=new juce::AlertWindow(text.text("analysisCache.title"),body,juce::MessageBoxIconType::InfoIcon,safe.getComponent());
                if(folder.isDirectory())dialog->addButton(text.text("analysisCache.folder"),1);
                dialog->addButton(text.text("analysisCache.close"),0,juce::KeyPress(juce::KeyPress::escapeKey));
                dialog->enterModalState(true,juce::ModalCallbackFunction::create([folder](int choice){if(choice==1&&folder.isDirectory())folder.revealToUser();}),true);
            });
        });return;
    }
    if (communityDatasetImportBlocksProjectEdits()) return;
    if (viewEntryForChoice(id - 600) || id == trackPitchScopeMenuItem || id == 613) { applyEditorViewChoice(id - 600); return; }
    if (id == 1) newProject();
    else if (id == 2) openProject();
    else if (id == 3) saveProject();
    else if (id == 11) saveProjectAs();
    else if (id == 63) showRecoveryDialog();
    else if (id == 8) exportMixdown();
    else if (id == 12) exportLastRender();
    else if (id == 14) exportMidi();
    else if (id == 64) exportUst();
    else if (id == 4 || id == 30) importAudio();
    else if (id == 5) importMelodyne();
    else if (id == 6) importMidi();
    else if (id == 13) importUst();
    else if (id == 9) showSettings();
    else if (id == 10) showAssetManager();
    else if (id == 850) showMaterialPronunciationInput();
    else if (id == 851) showAutomaticMaterialSelection();
    else if(id==865&&preferences)
    {preferences->setValue("import.autoMaterialPrompt",!preferences->getBoolValue("import.autoMaterialPrompt",false));menuItemsChanged();}
    else if(id==863)offerMaterialFolderForImport(project.snapshot(),true);
    else if(id==864)retryProjectMaterialRootRegistration();
    else if (id == 7) requestClose([] { juce::JUCEApplication::getInstance()->quit(); });
    else if (id >= 1'000 && id < 1'000 + recentProjectPaths.size())
    {
        const juce::File file(recentProjectPaths[id - 1'000]);
        performWithUnsavedCheck([this, file] { loadProjectFileAsync(file); });
    }
    else if (id == 20) project.undo();
    else if (id == 21) project.redo();
    else if (id == 22){if(spliceView)spliceEditor->selectAllSamples();else pianoRoll.selectAllNotes();}
    else if (id == 26){if(spliceView)spliceEditor->clearSelection();else pianoRoll.clearNoteSelection();}
    else if (id == 16) copySelectedNotes(false);
    else if (id == 17) copySelectedNotes(true);
    else if (id == 18) pasteCopiedNotes(audio.position());
    else if (id == 58) showHamood();
    else if (id == 27) showTransposeNotesDialog();
    else if (id == 28) showSetNotesPitchDialog();
    else if (id == 29) project.averageNotesMidi(pianoRoll.selectedNoteIds());
    else if (id == 19) project.quantizeNotesMidi(pianoRoll.selectedNoteIds());
    else if (id == hanziToPinyinMenuItem && selectedTrackId.isNotEmpty())
        project.convertTrackLyricsToPinyin(selectedTrackId);
    else if (id == 866 || id == 867) showJapanesePronunciation(id == 867);
    else if (id == 868) pairReferenceTrackForTuning();
    else if (id == 869) alignSelectedNotesToPlayhead();
    else if(id>=886&&id<=888){
        if(!spliceView&&timeHandleButton.isEnabled())for(const auto& row:PianoRollComponent::editorShortcuts())if(row.menuId==id){
            closeEnvelopeLanes();pianoRoll.setTool(row.menuTool);
            if(pianoRoll.isShowing())pianoRoll.grabKeyboardFocus();menuItemsChanged();break;}
        return;}
    else if (id == 875 || id == 876)
    {
        if(spliceView){spliceEditor->selectTool(id==875,id==876);menuItemsChanged();return;}
        if (!pianoRoll.separationToolsAvailable()) return;
        pianoRoll.setTool(id == 875 ? PianoRollComponent::Tool::noteSeparation
                                   : PianoRollComponent::Tool::noteSeparationType);
        if (pianoRoll.isShowing()) pianoRoll.grabKeyboardFocus();
        menuItemsChanged();
    }
    else if (id == 51) pasteCopiedNotes(copiedOriginSeconds);
    else if (id == 53) requestDsGeneration(true,false);
    else if (id == 57) requestDsGeneration(true,true);
    else if (id == 56) showDiffSingerPronunciationEditor();
    else if (id == 55) showDiffSingerPhonemeEditor();
    else if (id == 54) diffSingerCancel->store(true);
    else if (id == 23) copySelectedClip();
    else if (id == 24) pasteCopiedClip();
    else if (id == 25) duplicateSelectedClip();
    else if(id==36)addTrackFromMenu(TrackType::hachi);
    else if(id==861)addTrackFromMenu(TrackType::utau);
    else if(id==862)addTrackFromMenu(TrackType::diffSinger);
    else if(id>=editorTypeFirst&&id<=switchToDiffSinger)selectTrackEditor(selectedTrackId,id);
    else if(id==37)addTrackFromMenu(false);
    else if (id == accompanimentTrackMenuItem) addAccompanimentTrackFromMenu();
    else if (id == 38) showRenameTrackDialog();
    else if(id==duplicateTrackMenuItem)duplicateTrackFromMenu(selectedTrackId);
    else if (id == 31)
    {
        const auto data = project.snapshot();
        const auto found = std::find_if(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track) { return track.id == selectedTrackId; });
        if (found != data.tracks.end()) project.setTrackCompose(found->id, !found->compose);
    }
    else if (id == editingMixFaderMenuItem)
        showEditingMixFader();
    else if (id >= editingMixFirstMenuItem && id <= editingMixLastMenuItem)
        requestEditingMixPlayback(float(id-editingMixFirstMenuItem)*.5f);
    else if (id == mld5NativeGridMenuItem)
    {
        if (selectedTrackId.isEmpty()) return;
        const auto data = project.snapshot();
        const auto selected = std::find_if(data.tracks.begin(), data.tracks.end(),
            [this](const auto& track) { return track.id == selectedTrackId; });
        // Recheck the current track at dispatch; a disabled/stale menu command
        // must never affect an unrelated engine or fall back to all tracks.
        if (selected != data.tracks.end() && trackAllowsMld5NativeGridChoice(*selected))
            project.setTrackMld5UseNativeGrid(selected->id, !selected->mld5UseNativeGrid);
    }
    else if (id == 32) deleteSelectedTrack();
    else if (id == reanalyseSourcePitchMenuItem) reanalyseSelectedTrackSourcePitch();
    else if (id == 33) deleteSelectedClip();
    else if (id == 34)
    {
        const auto data = project.snapshot();
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips)
                if (clip.id == selectedClipId)
                {
                    project.setClipMuted(clip.id, !clip.requestedMute());
                    return;
                }
    }
    else if (id == 35) showClipGainDialog();
    else if (id == 40) zoomSlider.setValue(zoomSlider.getValue() * 1.25);
    else if (id == 41) zoomSlider.setValue(zoomSlider.getValue() / 1.25);
    else if (id == 42)
    {
        const auto available = std::max(200, timelineViewport.getWidth());
        zoomSlider.setValue(static_cast<double>(available) / std::max(1.0, project.snapshot().durationSeconds()));
    }
    else if (id == 43)
    {
        if(displayedTrackType==TrackType::hachi&&!sourceEditActive){
            viewOptions.tuningWaves=!viewOptions.tuningWaves;
            if(viewOptions.tuningWaves&&!viewOptions.nativeWaveform&&!viewOptions.nativeRenderedWaveform)viewOptions.nativeWaveform=true;
            if(preferences)storeViewOptions(*preferences,viewOptions);
        }else{
            showWaveforms=!showWaveforms;
            if(preferences)preferences->setValue("ui.showWaveforms",showWaveforms);
        }
        applyViewOptions();
        menuItemsChanged();
    }
    else if (id == 44) vZoomSlider.setValue(vZoomSlider.getValue() * 1.2);
    else if (id == 45) vZoomSlider.setValue(vZoomSlider.getValue() / 1.2);
    else if (id == 46) setTrackSettingsVisible(!(trackSettingsVisible && dockShowsTrack));
    else if (id == 50)
    {
        if(settingsWindows.showExisting("about"))return;
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle=strings.text("help.about");options.content.setOwned(new AboutPanel(strings));
        options.componentToCentreAround=this;options.resizable=false;options.escapeKeyTriggersCloseButton=true;
        if(auto* window=settingsWindows.show(options,"about"))window->setLookAndFeel(&lookAndFeel);
    }
}

void MainComponent::showSettings(int page)
{
    if (preferences == nullptr) return;
    if (auto* existing = settingsWindows.findVisible<SettingsComponent>())
    {
        existing->setLookAndFeel(&lookAndFeel);existing->sendLookAndFeelChange();
        static_cast<SettingsComponent*>(existing->getContentComponent())->selectPage(page);
        existing->toFront(true);
        return;
    }
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = strings.text("settings.title");
    options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    juce::Component::SafePointer<MainComponent> safe(this);
    options.content.setOwned(new SettingsComponent(strings, audio.devices(), *preferences,
        [safe]
        {
            if (safe == nullptr || safe->closingUI) return;
            if (safe->preferences != nullptr)
                safe->audio.saveDeviceState(*safe->preferences);
            safe->applyPreferences();
            safe->refreshTexts();
            safe->menuItemsChanged();
            safe->repaint();
            safe->trackList.repaint();
            safe->timeline.repaint();
            safe->pianoRoll.repaint();
        }));
    auto* settings=static_cast<SettingsComponent*>(options.content.get());
    settings->onPitchDetectorChanged=[safe]{if(safe&&!safe->closingUI)safe->pitchDetectorChanged();};
    settings->selectPage(page);
    if(auto* window=settingsWindows.show(options,"settings"))
    {window->setLookAndFeel(&lookAndFeel);window->sendLookAndFeelChange();}
}

void MainComponent::showAssetManager()
{
    setAssetManagerVisible(!assetManagerVisible);
    project.setAssetManagerVisible(assetManagerVisible);
}

void MainComponent::ensureAssetManager()
{
    if (preferences == nullptr || assetManager != nullptr) return;
    // Docked in the main window, not a separate window: it stays operable
    // alongside the piano roll, and toggles off when its menu item is chosen
    // again.  Created lazily the first time it is shown, or when an explicit
    // registration has to go through this single asset authority.
    {
        assetManager = std::make_unique<AssetManagerComponent>(strings, *preferences);
        assetManager->onRequestFlatPitch=flatpitch::makeAction(project,[this] {
            return flatpitch::Focus{selectedTrackId,pianoRoll.selectedNoteIds(),
                closingUI || projectSavePending || unsavedCheckPending || diffSingerBusy};
        },[this] {
            if(!closingUI)juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                strings.text("flatPitch.menu"),strings.text("flatPitch.startError"));
        });
        assetManager->getTtsMaterialFolder=[this](const juce::String& owner)->juce::File{
            if(closingUI||projectSavePending||unsavedCheckPending||owner==closedTtsSession
                ||owner!=project.trackListSnapshot().materialBrowserSessionId)return {};
            if(currentProjectFile==juce::File{})return pendingTtsMaterials();
            return currentProjectFile.getSiblingFile(juce::String::fromUTF8("无中生有"));
        };
        assetManager->onBrowserStateChanged=[this](const auto& state,const auto& session){
            return !closingUI&&project.setMaterialBrowserState(state,session);
        };
        assetManager->onCollectionRefresh=[this]{refreshMaterialCollections();};
        assetManager->onCollectRecording=[this](AssetManagerComponent::MaterialSelection selected,bool managed){
            if(closingUI||!preferences)return;
            const juce::Component::SafePointer<MainComponent> safe(this);
            ownedAnnotationExecutor()([safe,selected,managed,library=tuningFragmentLibraryFile()]{
                ProjectData phrase;juce::String error;TuningFragment saved;
                const bool raw=selected.regionIds.isEmpty();
                try{
                    if(raw)
                    {
                        inbox::Excerpt source;
                        if(inbox::inspect(selected.audio,source.source,error))
                        {
                            source.end=source.source.duration;
                            auto* row=new juce::DynamicObject();row->setProperty("start",0.);row->setProperty("end",source.end);
                            if(!collection::fromRecording(source,juce::Array<juce::var>{juce::var(row)},phrase,error)&&error.isEmpty())error="Invalid recording";
                        }
                    }
                    else
                    {
                        const auto manifest=selected.root.getChildFile("otto.ini");std::vector<SampleRegionSetting> rows;
                        if(OttoMaterialIO::loadAudio(manifest,selected.audio,rows,error,nullptr,selected.audioVariantId))
                        {
                            ProjectModel model;const auto lane=model.addTypedTrack(TrackType::hachi,"Material");
                            const std::vector<juce::String> ids(selected.regionIds.begin(),selected.regionIds.end());
                            if(model.addMaterialPronunciations(selected.audio,rows,ids,0.,lane,error,{}).isNotEmpty())phrase=model.snapshot();
                        }
                    }
                    if(error.isEmpty())
                    {
                        const auto name=raw?selected.audio.getFileNameWithoutExtension().substring(0,44)+" · "+juce::Uuid().toString().substring(0,6):juce::String{};
                        collection::store(library,std::move(phrase),name,raw?"raw":"segmented",managed,{},saved,error);
                    }
                }catch(...){error="Cannot save this recording";}
                juce::MessageManager::callAsync([safe,error,name=saved.name]{
                    if(!safe||safe->closingUI)return;
                    if(error.isNotEmpty())safe->showStatusText(error,8000);
                    else{safe->refreshMaterialCollections();safe->showStatusText(I18n::pairText("已收藏：","Saved: ",safe->strings.getLanguage())+name,5000);}
                });
            });
        };
        assetManager->onPreviewCollection=[this](juce::String id){
            if(collectionPreviewCancel){collectionPreviewCancel->store(true);collectionPreviewCancel.reset();return;}
            if(sourcePreviewActive&&sourcePreviewOwner==assetManager.get()){stopSourcePreview(assetManager.get());return;}
            if(id.isEmpty()||closingUI)return;
            auto cancel=collectionPreviewCancel=std::make_shared<std::atomic_bool>(false);
            const auto serial=project.documentIdentity();const juce::Component::SafePointer<MainComponent> safe(this);
            showStatusText(I18n::pairText("正在准备收藏试听…","Preparing preview…",strings.getLanguage()),4000);
            ownedAnnotationExecutor()([safe,id,cancel,serial,library=tuningFragmentLibraryFile()]{
                juce::File wav;juce::String error;
                try{collection::audition(library,id,wav,error,[cancel]{return cancel->load();});}
                catch(...){error="Collection preview failed";}
                juce::MessageManager::callAsync([safe,cancel,serial,wav,error]{
                    if(!safe||safe->closingUI||safe->collectionPreviewCancel!=cancel)return;
                    safe->collectionPreviewCancel.reset();
                    if(cancel->load()||safe->project.documentIdentity()!=serial||!safe->assetManager||!safe->assetManager->isVisible())return;
                    if(error.isNotEmpty())safe->showStatusText(error,7000);else safe->startSourcePreview(safe->assetManager.get(),wav,0.,-1.);
                });
            });
        };
        assetManager->onCollectSelection=[this]{const auto ids=pianoRoll.selectedNoteIds();if(ids.empty())showStatusText(I18n::pairText("请先选中要收藏的音符","Select notes first",strings.getLanguage()),4000);else promptCaptureTuningFragment(ids);};
        assetManager->onPlaceCollection=[this](const auto& id){placeMaterialCollection(id,selectedTrackId,audio.position());};
        assetManager->onImportLooseRecordings=[this](const juce::StringArray& paths)
        {
            if(paths.isEmpty()||closingUI)return;
            const auto root=preferences->getFile().getSiblingFile("MaterialInbox");
            const juce::Component::SafePointer<MainComponent> safe(this);
            showStatusText(I18n::pairText("正在后台收录素材…","Adding recordings in background…",strings.getLanguage()),60000);
            ownedAnnotationExecutor()([safe,root,paths,cancel=nativeImportCancel,config=makeRegisteredAnalysisBatch()->config]{
                juce::StringArray errors;juce::File last;int imported=0;
                std::map<juce::String,inbox::Source> unique;
                for(const auto& path:paths)
                {
                    if(cancel->load())return;
                    inbox::Source src,managed;juce::String error;const juce::File file(path);
                    if(!inbox::inspect(file,src,error)||!inbox::adopt(root,src,managed,error))
                    {errors.add(file.getFileName()+": "+error);continue;}
                    last=managed.file;if(unique.emplace(managed.sha,managed).second)++imported;
                }
                juce::MessageManager::callAsync([safe,root,last,imported,errors]()mutable{
                    if(!safe||safe->closingUI||!safe->assetManager)return;
                    juce::String error;
                    if(imported&&safe->assetManager->registerMaterialRoot(root,error))safe->assetManager->revealMaterialMember(last);
                    safe->showStatusText(I18n::pairText("已收录素材：","Recordings added: ",safe->strings.getLanguage())+juce::String(imported)
                        +"  "+error+"  "+errors.joinIntoString("; ").substring(0,300),10000);
                });
                if(unique.empty()||cancel->load())return;
                juce::String issue;const auto signature=MaterialSourceAnalysisCache::signature(config,issue);
                int reused=0,analysed=0;
                if(signature.isNotEmpty())for(const auto& item:unique)
                {
                    if(cancel->load())return;
                    juce::String why;bool hit=false;
                    if(inbox::warm(root,item.second,config,signature,[cancel]{return cancel->load();},hit,why))
                    {if(hit)++reused;else ++analysed;}
                    else if(why.isNotEmpty())issue=why;
                }
                juce::MessageManager::callAsync([safe,root,analysed,reused,issue]{
                    if(!safe||safe->closingUI||!safe->assetManager)return;
                    if(analysed)safe->assetManager->refreshMaterialFolder(root);
                    safe->showStatusText(I18n::pairText("新分析 / 复用：","Analysed / reused: ",safe->strings.getLanguage())+juce::String(analysed)+" / "+juce::String(reused)+"  "+issue.substring(0,180),7000);
                });
            });
        };
        assetManager->onRequestJapaneseAutoAnnotation = [this](const juce::File& root)
        { showJapaneseAutoAnnotation(root); };
        assetManager->onJapaneseMaterialLanguage=[this](const auto& root,const auto& file,const auto& id)
        {registerJapaneseMaterialLanguage(root,file,id);};
        assetManager->onRequestCommunityDatasetImport = [this](const juce::File& root)
        { showCommunityDatasetImport(root); };
        assetManager->onMaterialPreflight = [this](const juce::File& source, const auto& rows, juce::String& error, const juce::String& audioId)
        { return preflightMaterialPublication(source, rows, error, audioId); };
        assetManager->onMaterialSaved = [this](const juce::File& source, const auto& rows, const juce::String& audioId)
        { materialPublicationCompleted(source, rows, audioId); };
        assetManager->onConfigureMaterialEditor = [this](NativeMaterialWaveformEditor& editor)
        { attachOtoPlayback(editor); };
        assetManager->onUseMaterialFolder = [this](const juce::File& folder)
        { selectVoicebank(selectedTrackId, folder); };
        assetManager->onLoadMaterialSelection = [this](const AssetManagerComponent::MaterialSelection& selection)
        {
            if(selection.audioVariantId.isNotEmpty()||!selection.regionIds.isEmpty())
                importMaterialPronunciations(selection.audio,selection.root.getChildFile("otto.ini"),selection.regionIds,audio.position(),selectedTrackId,{},selection.audioVariantId,selection.regionIds.isEmpty());
            else importAssetAudio(selection.audio,selection.root,assetManager->otoImportKind(selection.audio),audio.position(),selectedTrackId,juce::Desktop::getMousePosition());
        };
        assetManager->onLoadPronunciations = [this](const juce::File& file, const juce::StringArray& ids)
        {
            importMaterialPronunciations(file, assetManager->rootForAudio(file).getChildFile("otto.ini"),
                ids, audio.position(), selectedTrackId);
        };
        assetManager->onMaterialSelectionChanged=[this](const juce::File& file,const juce::String& audioId,const juce::StringArray& regions)
        {highlightMaterialUses(file,audioId,regions);};
        assetManager->onPreviewSource=[this](const juce::File& file,double start,double end)
        {startSourcePreview(assetManager.get(),file,start,end);};
        assetManager->onLoadAudio = [this](const juce::File& file)
        {
            importAssetAudio(file, assetManager->rootForAudio(file), assetManager->otoImportKind(file),
                             audio.position(), selectedTrackId, juce::Desktop::getMousePosition());
        };
        addChildComponent(assetManager.get());
        assetManagerWidth = juce::jlimit(220, 640,
            preferences->getIntValue("ui.assetManagerWidth", 320));
        // A drag handle on the panel's left edge resizes its width.  The
        // constrainer bounds it; resized() re-lays everything from the width.
        assetManagerConstrainer.setMinimumWidth(220);
        assetManagerConstrainer.setMaximumWidth(640);
        assetManagerConstrainer.onWidth = [this](int width)
        {
            assetManagerWidth = juce::jlimit(220, 640, width);
            if (preferences != nullptr)
                preferences->setValue("ui.assetManagerWidth", assetManagerWidth);
            resized();
        };
        assetManagerResizer = std::make_unique<juce::ResizableEdgeComponent>(
            assetManager.get(), &assetManagerConstrainer,
            juce::ResizableEdgeComponent::leftEdge);
        addChildComponent(assetManagerResizer.get());
    }
}

void MainComponent::diagnosticPrintRegisteredMaterialRoots() const
{
    juce::StringArray roots;
    if(assetManager)roots=assetManager->registeredMaterialRoots();
    else if(preferences)for(const auto& line:juce::StringArray::fromLines(preferences->getValue("assets.materialFolders")))
    {const auto tab=line.indexOfChar('\t');const auto path=(tab>=0?line.substring(0,tab):line).trim();if(path.isNotEmpty())roots.addIfNotAlreadyThere(path);}
    std::cout<<"registered_material_roots="<<roots.size()<<std::endl;
    for(const auto& root:roots)std::cout<<"root="<<root<<std::endl;
}

void MainComponent::setAssetManagerVisible(bool visible)
{
    if (preferences == nullptr) return;
    ensureAssetManager();
    if (assetManager == nullptr || assetManagerVisible == visible) return;
    assetManagerVisible = visible;
    if (assetManagerVisible) dockShowsTrack = false; // opening the manager brings it to the front of the dock
    if (assetManagerVisible)
        assetManager->setProjectVoicebanks(project.snapshot());
    assetManager->setVisible(assetManagerVisible);
    assetManagerResizer->setVisible(assetManagerVisible);
    if (assetManagerVisible)
    {
        assetManager->toFront(false);
        assetManagerResizer->toFront(false);
        statusLabel.setText(strings.text("asset.browseHint"), juce::dontSendNotification);
    }
    resized();
}

void MainComponent::showTrackMixDialog(const juce::String& id,bool pan)
{
    const auto document=project.documentIdentity();
    const auto revision=project.revisionNumber();const auto data=project.trackListSnapshot();
    const auto track=std::find_if(data.tracks.begin(),data.tracks.end(),[&](const auto& t){return t.id==id;});
    if(track==data.tracks.end()||track->scoreReferenceOnly||id.isEmpty())return;
    const auto title=strings.text(pan?"track.pan":"track.volume")+" — "+track->name;
    const auto launch=[this,id,revision,document,pan](auto* dialog){
        dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe=juce::Component::SafePointer<MainComponent>(this),dialog,id,revision,document,pan](int result){
            if(!safe||result!=1||safe->project.revisionNumber()!=revision||safe->project.documentIdentity()!=document)return;
            if(const auto value=dialog->value()){
                if(pan)safe->project.setTrackPan(id,*value);else safe->project.setTrackVolume(id,*value);
                safe->project.dispatchPendingMessages();
            }
        }),true);
    };
    if(pan)launch(new PanValueDialog(strings,title,track->pan,this));
    else launch(new DecibelGainDialog(strings,title,track->volume,2.f,this));
}

void MainComponent::showClipGainDialog()
{
    if (selectedClipId.isEmpty()) return;
    const auto revision=project.revisionNumber();
    auto gain = 1.0f;
    auto found = false;
    const auto data = project.snapshot();
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == selectedClipId)
            {
                if(found||track.scoreReferenceOnly)return;
                gain = clip.gain;
                found = true;
            }
    if (!found) return;

    auto* dialog=new DecibelGainDialog(strings,strings.text("clip.gain"),gain,4.f,this);
    const auto clipId = selectedClipId;
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create([safe, dialog, clipId,revision](int result)
        {
            if(safe&&result==1&&safe->selectedClipId==clipId&&safe->project.revisionNumber()==revision)
                if(const auto value=dialog->value())safe->project.setClipGain(clipId,*value);
            delete dialog;
        }), false);
}

void MainComponent::showRenameTrackDialog()
{
    if (selectedTrackId.isEmpty()) return;
    auto currentName = juce::String{};
    for (const auto& track : project.snapshot().tracks)
        if (track.id == selectedTrackId)
        {
            currentName = track.name;
            break;
        }
    if (currentName.isEmpty()) return;
    auto* dialog = new juce::AlertWindow(strings.text("track.rename"), juce::String{},
                                          juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("name", currentName, strings.text("track.name"));
    dialog->addButton(strings.text("dialog.apply"), 1);
    dialog->addButton(strings.text("dialog.cancel"), 0,
                      juce::KeyPress(juce::KeyPress::escapeKey));
    const auto trackId = selectedTrackId;
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create([safe, dialog, trackId](int result)
        {
            if (safe != nullptr && result == 1)
                safe->project.setTrackName(trackId,
                    dialog->getTextEditorContents("name"));
            delete dialog;
        }), false);
}

void MainComponent::showTransposeNotesDialog()
{
    const auto noteIds = pianoRoll.selectedNoteIds();
    if (noteIds.empty()) return;
    auto* dialog = new juce::AlertWindow(strings.text("edit.transposeCents"), juce::String{},
                                          juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("cents", "0", strings.text("edit.cents"));
    dialog->addButton(strings.text("dialog.apply"), 1);
    dialog->addButton(strings.text("dialog.cancel"), 0,
                      juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create([safe, dialog, noteIds](int result)
        {
            if (safe != nullptr && result == 1)
            {
                const auto cents = juce::jlimit(-4'800.0, 4'800.0,
                    dialog->getTextEditorContents("cents").getDoubleValue());
                safe->project.transposeNotes(noteIds, static_cast<float>(cents / 100.0));
            }
            delete dialog;
        }), false);
}

void MainComponent::showSetNotesPitchDialog()
{
    const auto noteIds = pianoRoll.selectedNoteIds();
    if (noteIds.empty()) return;
    auto initial = 60.0f;
    auto found = false;
    for (const auto& track : project.snapshot().tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end())
                {
                    initial = note.midiNote;
                    found = true;
                    break;
                }
    if (!found) return;
    auto* dialog = new juce::AlertWindow(strings.text("edit.setPitch"), juce::String{},
                                          juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("midi", juce::String(initial, 2), strings.text("edit.midiNote"));
    dialog->addButton(strings.text("dialog.apply"), 1);
    dialog->addButton(strings.text("dialog.cancel"), 0,
                      juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create([safe, dialog, noteIds](int result)
        {
            if (safe != nullptr && result == 1)
                safe->project.setNotesMidi(noteIds, static_cast<float>(
                    dialog->getTextEditorContents("midi").getDoubleValue()));
            delete dialog;
        }), false);
}

void MainComponent::copySelectedNotes(bool cut)
{
    if(spliceView&&(!spliceEditor||!spliceEditor->canSeparate()))return;
    if(cut&&(sourceEditActive||exportBlocksProjectEdits()||mcpExportInProgress()||communityDatasetImportBlocksProjectEdits()))return;
    const auto document=project.documentIdentity(),revision=project.revisionNumber();
    const auto ids = spliceView?spliceEditor->selectedNotes():pianoRoll.selectedNoteIds();
    if (ids.empty()) return;
    const auto data = project.snapshot();
    std::vector<std::pair<double, NoteData>> notes;
    bool expectsAudio=spliceView;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (std::find(ids.begin(), ids.end(), note.id) != ids.end()){
                    notes.emplace_back(clip.startSeconds + note.startSeconds, note);
                    if(trackShowsAllNativeRegions(track)&&(!clip.parts.empty()||clip.sourceFile.hasFileExtension("wav;aif;aiff;flac;mp3;ogg")))expectsAudio=true;
                }
    if (notes.empty()) return;
    std::stable_sort(notes.begin(), notes.end(), [](const auto& left, const auto& right)
    {
        return left.first < right.first;
    });
    auto native = copyNativeAudioNotes(data, ids);
    size_t copiedCount=0;for(const auto& c:native.clips)copiedCount+=c.notes.size();
    if(notes.size()!=ids.size()||((expectsAudio||copiedCount!=0)&&copiedCount!=ids.size())){
        showStatusText(strings.text("splice.blocked"));return;
    }
    if(cut&&copiedCount&&!project.cutNativeAudioNotes(ids,document,revision)){
        showStatusText(strings.text("splice.blocked"));return;
    }
    const auto origin = notes.front().first;
    copiedOriginSeconds = origin;
    copiedTrackId.clear();
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (std::find(ids.begin(), ids.end(), note.id) != ids.end())
                    copiedTrackId = track.id;
    copiedClipId.clear();
    copiedNotes.clear(); copiedNativeClips.clear(); copiedNativeConnections.clear();
    copiedNotes.reserve(notes.size());
    copiedNativeGroups=std::move(native.groups);
    copiedNativeTransitions=std::move(native.transitions);
    for (auto& [absolute, note] : notes)
    {
        note.startSeconds = absolute - origin;
        copiedNotes.push_back(std::move(note));
    }
    if (!native.clips.empty())
    {
        copiedOriginSeconds = native.originSeconds;
        copiedNativeClips = std::move(native.clips);
        copiedNativeConnections = std::move(native.connections);
    }
    if (cut)
    {
        if(!copiedCount)project.removeNotes(ids);
        if(spliceView)spliceEditor->clearSelection();
        pianoRoll.clearNoteSelection();
    }
    statusLabel.setText(strings.text(cut ? "status.notesCut" : "status.notesCopied"),
                        juce::dontSendNotification);
    menuItemsChanged();
}

double MainComponent::pasteTargetSeconds(bool sameTrack, double playheadSeconds,
                                         double originSeconds,
                                         std::optional<double> selectionStartSeconds,
                                         std::optional<double> askedFor,
                                         std::optional<double> pointerSeconds)
{
    if (askedFor) return std::max(0.0, *askedFor);
    // Wherever the pointer is, on either track: pointing at a place is the
    // plainest way of naming one, and it is what a paste is aimed at.
    if (pointerSeconds) return std::max(0.0, *pointerSeconds);
    if (!sameTrack) return std::max(0.0, originSeconds);
    // On its own track a paste goes in front of what is selected, which is
    // what having selected it means; with nothing selected, the playhead.
    return std::max(0.0, selectionStartSeconds.value_or(playheadSeconds));
}

juce::String MainComponent::pasteTargetTrack() const
{
    // The track in front, since that is the one being pasted onto.
    const auto data = project.snapshot();
    for (const auto& track : data.tracks)
        if (track.id == selectedTrackId) return track.id;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == selectedClipId) return track.id;
    return data.tracks.empty() ? juce::String() : data.tracks.front().id;
}

MainComponent::PasteClipPlan MainComponent::pasteClipPlanFor(
    const ProjectData& data, const juce::String& trackId, double atSeconds)
{
    PasteClipPlan plan;
    plan.clipId = pasteTargetClipIn(data, trackId, atSeconds);
    if (plan.clipId.isNotEmpty()) return plan;

    // Only a melodic track can be given one: an audio track has nothing for
    // notes to sound through.
    for (const auto& track : data.tracks)
        if (track.id == trackId && track.compose && track.clips.empty())
        {
            const auto beat = 60.0 / juce::jlimit(20.0, 400.0, data.bpm);
            const auto bar = beat * static_cast<double>(data.numerator) * 4.0
                / static_cast<double>(std::max(1, data.denominator));
            plan.makeOne = true;
            plan.startSeconds = 0.0;
            plan.seedSeconds = std::max(0.05, bar);
        }
    return plan;
}

juce::String MainComponent::pasteTargetClipIn(const ProjectData& data,
                                              const juce::String& trackId,
                                              double atSeconds)
{
    for (const auto& track : data.tracks)
    {
        if (track.id != trackId || track.clips.empty()) continue;
        for (const auto& clip : track.clips)
            if (atSeconds >= clip.startSeconds - 1.0e-9
                && atSeconds < clip.startSeconds + clip.durationSeconds)
                return clip.id;
        return track.clips.front().id;
    }
    return {};
}

void MainComponent::pasteCopiedNotesInto(const juce::String& clipId, double atSeconds,
                                         const std::vector<juce::String>& replacing)
{
    // Replaced notes go first, then the pasted ones land at exactly the times
    // they were given.  Nothing else in the clip is touched: overwriting is
    // meant to swap a stretch out, not to renumber the piece around it.
    if (!replacing.empty()) project.removeNotes(replacing);
    const auto inserted = project.insertNotes(clipId, copiedNotes, atSeconds);
    if (inserted.empty())
    {
        // Silence here read as a broken paste.  It happens where the clip is a
        // recording and the target is past the end of it: there is no audio
        // out there for a note to sound through.
        statusLabel.setText(utf8("这里放不下：录音素材到此为止，音符只能落在它的范围内。"),
                            juce::dontSendNotification);
        return;
    }
    pianoRoll.setSelectedNoteIds(inserted);
    focusNote(inserted.front());
    statusLabel.setText(strings.text("status.notesPasted"),
                        juce::dontSendNotification);
    menuItemsChanged();
}

void MainComponent::pasteCopiedNotes(std::optional<double> atSeconds)
{
    if (copiedNotes.empty()||exportBlocksProjectEdits()||mcpExportInProgress()||communityDatasetImportBlocksProjectEdits()
        ||(spliceView&&!pianoRoll.canPasteAudioNotes())) return;
    const auto data = project.snapshot();
    const auto trackId = pasteTargetTrack();
    const auto sameTrack = trackId.isNotEmpty() && trackId == copiedTrackId;
    // Where the selection begins, if anything is selected.
    std::optional<double> selectionStart;
    {
        const auto ids = pianoRoll.selectedNoteIds();
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (std::find(ids.begin(), ids.end(), note.id) != ids.end())
                    {
                        const auto start = clip.startSeconds + note.startSeconds;
                        selectionStart = selectionStart
                            ? std::min(*selectionStart, start) : start;
                    }
    }
    const auto target = pasteTargetSeconds(sameTrack, audio.position(),
                                           copiedOriginSeconds, selectionStart,
                                           atSeconds, spliceView?spliceEditor->pasteAnchor():pianoRoll.pasteAnchorSeconds());
    if (!copiedNativeClips.empty())
    {
        const auto inserted = project.insertNativeAudioClips(trackId,copiedNativeClips,copiedNativeConnections,target,
            copiedNativeGroups,copiedNativeTransitions);
        if (inserted.empty())
        {
            statusLabel.setText(utf8("原生音频片段需粘贴到非 UTAU 旋律轨道，且原素材文件须可读取。"),juce::dontSendNotification);
            return;
        }
        // The model broadcasts changes asynchronously. Bring the roll up to
        // date before focus/selection pruning can discard the newly pasted IDs.
        pianoRoll.refreshFromModel();
        const auto updated = project.snapshot();
        for (const auto& track : updated.tracks)
            for (const auto& clip : track.clips)
                if (std::any_of(clip.notes.begin(), clip.notes.end(),
                    [&](const auto& note) { return note.id == inserted.front(); }))
                    focusClip(clip.id);
        if(spliceView&&spliceEditor){
            project.dispatchPendingMessages();
            spliceEditor->showTrack(trackId,spliceEditor->leftTime(),inserted.front());
            spliceEditor->selectFromTuning(inserted);
        }else pianoRoll.setSelectedNoteIds(inserted);
        statusLabel.setText(strings.text("status.notesPasted"),juce::dontSendNotification);
        menuItemsChanged();return;
    }
    const auto plan = pasteClipPlanFor(data, trackId, target);
    auto clipId = plan.clipId;
    if (plan.makeOne)
        clipId = project.addClip(trackId, plan.startSeconds, plan.seedSeconds);
    if (clipId.isEmpty())
    {
        // Nowhere to put them: an audio track has nothing for notes to sound
        // through, and going quiet read as a broken paste.
        statusLabel.setText(utf8("这条轨道放不下音符：请选择一条旋律轨道。"),
                            juce::dontSendNotification);
        return;
    }

    // On its own track a paste goes in, not over: what it lands on and
    // everything after it move along by the length of what was pasted, and the
    // piece gets that much longer.  Inserting already knows how to do that;
    // clearing the way first is what stopped it, since there was then nothing
    // left for it to push.  Carrying a phrase to another track is the case
    // where replacing is meant, and that still asks first.
    if (sameTrack)
    {
        pasteCopiedNotesInto(clipId, target, {});
        return;
    }

    // How far the pasted block reaches, so what it lands on can be found.
    auto extent = 0.0;
    for (const auto& note : copiedNotes)
        extent = std::max(extent, note.startSeconds + note.durationSeconds);
    const auto replacing = project.notesOverlapping(clipId, target, target + extent);
    if (replacing.empty())
    {
        pasteCopiedNotesInto(clipId, target, {});
        return;
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon,
        utf8("粘贴音符"),
        utf8("这一段和轨道上已有的 ") + juce::String(static_cast<int>(replacing.size()))
            + utf8(" 个音符重叠。\n\n继续将删除这些音符并粘贴覆盖；"
                   "其余音符的位置不受影响。"),
        keyedText("dialog.overwritePaste","覆盖粘贴"), keyedText("dialog.cancel","取消"), this,
        juce::ModalCallbackFunction::create(
            [safe, clipId, target, replacing](int result)
            {
                if (safe == nullptr || result == 0) return;
                safe->pasteCopiedNotesInto(clipId, target, replacing);
            }));
}

void MainComponent::copySelectedClip()
{
    if (selectedClipId.isEmpty()) return;
    const auto data = project.snapshot();
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == selectedClipId)
            {
                copiedNotes.clear(); copiedNativeClips.clear(); copiedNativeConnections.clear();
                copiedClipId = clip.id;
                copiedBlock=timeline.isClipSelected(clip.id)?timeline.selectedClipIds():std::vector<juce::String>{clip.id};
                copiedBlockDocument=project.documentIdentity();
                selectedTrackId = track.id;
                statusLabel.setText(strings.text("status.clipCopied"),
                                    juce::dontSendNotification);
                menuItemsChanged();
                return;
            }
}

MainComponent::ClipPasteTarget MainComponent::clipPasteTargetFor(
    const juce::String& pointerTrackId, std::optional<double> pointerSeconds,
    const juce::String& trackInHand, double playheadSeconds,
    double sourceStartSeconds, double sourceDurationSeconds)
{
    if (pointerTrackId.isNotEmpty() && pointerSeconds)
        return { pointerTrackId, std::max(0.0, *pointerSeconds) };
    auto seconds = std::max(0.0, playheadSeconds);
    // Not past the original yet: land right after it, so pressing paste again
    // and again lays copies end to end instead of on top of one another.
    if (seconds <= sourceStartSeconds + 1.0e-6)
        seconds = sourceStartSeconds + sourceDurationSeconds;
    return { trackInHand, std::max(0.0, seconds) };
}

bool MainComponent::placeClipBlock(const std::vector<juce::String>& block,double at,const juce::String& target)
{
    std::map<juce::String,juce::String> mapping;
    const auto inserted=project.duplicateClips(block,at,target,mapping);
    if(inserted.empty())return false;
    linkCopiedAnalysis(mapping);project.dispatchPendingMessages();
    timeline.setSelectedClips(inserted);focusClip(inserted.front());
    statusLabel.setText(strings.text("status.clipPasted"),juce::dontSendNotification);menuItemsChanged();return true;
}

void MainComponent::pasteCopiedClip()
{
    if (copiedClipId.isEmpty()) return;
    if(copiedBlockDocument!=project.documentIdentity()){copiedClipId.clear();copiedBlock.clear();menuItemsChanged();return;}
    const auto data = project.snapshot();
    if(copiedBlock.size()>1){
        double first=std::numeric_limits<double>::max(),end=0.;juce::String top;
        for(const auto& track:data.tracks)for(const auto& c:track.clips)
            if(std::find(copiedBlock.begin(),copiedBlock.end(),c.id)!=copiedBlock.end()){
                if(top.isEmpty())top=track.id;
                first=std::min(first,c.startSeconds);end=std::max(end,c.startSeconds+c.durationSeconds);
            }
        if(top.isEmpty())return;
        const auto anchor=timeline.pointerAnchor();
        const auto target=clipPasteTargetFor(anchor?anchor->trackId:juce::String{},anchor?std::optional<double>(anchor->seconds):std::nullopt,
            timeline.isClipSelected(copiedClipId)?top:selectedTrackId,audio.position(),first,end-first);
        placeClipBlock(copiedBlock,target.seconds,target.trackId);return;
    }
    auto sourceStart = 0.0;
    auto sourceDuration = 0.0;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == copiedClipId)
            {
                sourceStart = clip.startSeconds;
                sourceDuration = clip.durationSeconds;
            }
    const auto anchor = timeline.pointerAnchor();
    const auto target = clipPasteTargetFor(
        anchor ? anchor->trackId : juce::String{},
        anchor ? std::optional<double>(anchor->seconds) : std::nullopt,
        selectedTrackId, audio.position(), sourceStart, sourceDuration);
    std::map<juce::String,juce::String> ids;
    const auto inserted = project.duplicateClip(copiedClipId, target.seconds,target.trackId,&ids);
    if (inserted.isNotEmpty())
    {
        linkCopiedAnalysis(ids);
        focusClip(inserted);
        statusLabel.setText(strings.text("status.clipPasted"),
                            juce::dontSendNotification);
    }
    else
    {
        copiedClipId.clear();
        menuItemsChanged();
    }
}

void MainComponent::duplicateSelectedClip()
{
    if (selectedClipId.isEmpty()) return;
    if(timeline.isClipSelected(selectedClipId)&&timeline.selectedClipIds().size()>1){
        const auto block=timeline.selectedClipIds();const auto primary=selectedClipId;
        if(placeClipBlock(block,-1.,{})){
            copiedBlock=block;copiedClipId=primary;copiedBlockDocument=project.documentIdentity();
            copiedNotes.clear();copiedNativeClips.clear();copiedNativeConnections.clear();
        }
        return;
    }
    std::map<juce::String,juce::String> ids;
    const auto inserted = project.duplicateClip(selectedClipId,-1.,selectedTrackId,&ids);
    if (inserted.isNotEmpty())
    {
        linkCopiedAnalysis(ids);
        copiedClipId = selectedClipId;
        copiedBlock={copiedClipId};copiedBlockDocument=project.documentIdentity();
        focusClip(inserted);
        statusLabel.setText(strings.text("status.clipPasted"),
                            juce::dontSendNotification);
        menuItemsChanged();
    }
}

bool MainComponent::uiDestructiveDetailEnabled()
{
    // HACHI_UI_DESTRUCTIVE_DETAIL=0 restores the single generic warning: one
    // body text and one Delete button for operations whose blast radius is not
    // comparable.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable(
            "HACHI_UI_DESTRUCTIVE_DETAIL", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

void MainComponent::confirmDestructive(const juce::String& title,
                                       std::function<void()> action,
                                       const juce::String& body,
                                       const juce::String& confirmLabel)
{
    if (preferences == nullptr
        || !preferences->getBoolValue("operation.confirmDestructive", true))
    {
        if (action) action();
        return;
    }
    // The caller knows what this operation would destroy and can say how much;
    // the generic sentence is the fallback, not the only thing there is.
    const auto detailed = uiDestructiveDetailEnabled();
    const auto message = detailed && body.isNotEmpty()
        ? body : strings.text("dialog.destructiveMessage");
    const auto confirmCaption = detailed && confirmLabel.isNotEmpty()
        ? confirmLabel : strings.text("dialog.delete");
    auto* dialog = new juce::AlertWindow(title, message,
                                          juce::MessageBoxIconType::WarningIcon);
    dialog->addButton(confirmCaption, 1);
    dialog->addButton(strings.text("dialog.cancel"), 0,
                      juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create(
            [safe, dialog, action = std::move(action)](int result) mutable
            {
                if (safe != nullptr && result == 1 && action) action();
                delete dialog;
            }), false);
}

void MainComponent::holdStatusText(const juce::String& text, double milliseconds)
{
    if (text.isEmpty()) return;
    statusHoldText = text;
    statusHoldUntilMs = juce::Time::getMillisecondCounterHiRes() + milliseconds;
    statusLabel.setText(text, juce::dontSendNotification);
}

bool MainComponent::uiReanalyseSourcePitchEnabled()
{
    // HACHI_UI_REANALYSE_SOURCE_PITCH=0 takes the Track menu entry away again:
    // the capability itself stays in AnalysisService (MCP keeps its
    // source_pitch=reanalyze argument), the editor just offers no button.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable(
            "HACHI_UI_REANALYSE_SOURCE_PITCH", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

void MainComponent::pitchDetectorChanged()
{
    project.clearSourceMeasurements();nativeAnalysisFailures.clear();
    const auto config=backend::AnalysisService::configFromProperties(preferences.get());
    const auto doc=project.documentIdentity();
    bool available=false;
    for(const auto data=project.readSnapshot();const auto& track:data->tracks)
        if(trackShowsAllNativeRegions(track)&&!track.referenceOnly&&!track.accompaniment&&!track.scoreReferenceOnly)
            for(const auto& c:track.clips)if(!isRawSpliceClip(track,c)&&!c.notes.empty())
                for(const auto* o:clipSourceRegions(c))available|=o->sourceFile.existsAsFile()&&!o->sourceFile.hasFileExtension("mid;midi;ust;ustx;mpd;hjpx");
    if(!available)return;
    const juce::Component::SafePointer<MainComponent> safe(this);
    auto* prompt=new juce::AlertWindow(strings.text("settings.f0"),strings.text("settings.f0Ask").replace("{model}",config.useAstra?"AstraF0":"FCPE"),juce::MessageBoxIconType::QuestionIcon);
    prompt->setComponentID("reanalyse-f0");
    prompt->addButton(strings.text("track.reanalyseSourcePitch.confirm"),1,juce::KeyPress(juce::KeyPress::returnKey));
    prompt->addButton(strings.text("settings.f0Later"),0,juce::KeyPress(juce::KeyPress::escapeKey));
    prompt->enterModalState(true,
        juce::ModalCallbackFunction::create([safe,doc,config](int answer)mutable{
            if(!answer||!safe||safe->closingUI||doc!=safe->project.documentIdentity())return;
            if(safe->pendingNativeAnalyses||safe->exportBlocksProjectEdits()||safe->communityDatasetImportBlocksProjectEdits()||safe->projectRegistrationBusy()||safe->importInProgress){safe->showError(safe->strings.text("track.reanalyseSourcePitch.busy"));return;}
            const auto revision=safe->project.revisionNumber();auto data=safe->project.snapshot();
            auto request=config;request.preserveTarget=true;
            ++safe->pendingNativeAnalyses;safe->nativeAnalysisName=request.useAstra?"AstraF0":"FCPE";safe->nativeAnalysisProgress=0.;
            safe->ownedAnnotationExecutor()([safe,doc,revision,request,data=std::move(data)]()mutable{
                juce::String error;backend::AnalysisStatus status;bool ok=false;
                try{const acache::Refresh fresh;ok=backend::AnalysisService::reanalyseProjectSourcePitch(data,request,error,[safe](double value){
                    juce::MessageManager::callAsync([safe,value]{if(safe&&!safe->closingUI)safe->nativeAnalysisProgress=value;});},&status);}
                catch(const std::exception& ex){error=juce::String::fromUTF8(ex.what());}
                juce::MessageManager::callAsync([safe,doc,revision,request,ok,error,status,data=std::move(data)]()mutable{
                    if(!safe||safe->closingUI)return;
                    --safe->pendingNativeAnalyses;
                    if(!ok){safe->showError(safe->strings.text("track.reanalyseSourcePitch.failed").replace("{error}",error));return;}
                    if(request.useAstra!=backend::AnalysisService::configFromProperties(safe->preferences.get()).useAstra||!safe->project.replaceIfCurrent(std::move(data),doc,revision))
                    {safe->holdStatusText(safe->strings.text("track.reanalyseSourcePitch.stale"),6000.);return;}
                    safe->lastNativeAnalysisBackend=status.activeBackend;
                    safe->holdStatusText(status.activeBackend+" · "+safe->strings.text("settings.f0Done"),5000.);
                });
            });
        }),true);
}

void MainComponent::reanalyseSelectedTrackSourcePitch()
{
    // One authority already owns the analysis channel: its worker, its status
    // line and the "cannot edit while analysing" gate. Do not race it.
    if (!uiReanalyseSourcePitchEnabled()) return;
    if (communityDatasetImportBlocksProjectEdits() || exportBlocksProjectEdits()) return;
    const auto trackId = selectedTrackId;
    if (trackId.isEmpty()) return;
    if (pendingNativeAnalyses > 0 || !nativeAnalysisTasks.empty())
    {
        holdStatusText(strings.text("track.reanalyseSourcePitch.busy"), 4000.0);
        return;
    }
    const auto snapshot = project.snapshot();
    const auto selected = std::find_if(snapshot.tracks.begin(), snapshot.tracks.end(),
        [&trackId](const auto& candidate) { return candidate.id == trackId; });
    if (selected == snapshot.tracks.end()) return;
    if (selected->accompaniment || selected->scoreReferenceOnly
        || (selected->referenceOnly && !trackShowsAllNativeRegions(*selected))) return;
    std::size_t measuredClips = 0, measuredNotes = 0;
    for (const auto& clip : selected->clips)
        for (const auto* source : clipSourceRegions(clip))
            if (source->sourceFile.existsAsFile() && !source->notes.empty())
            {
                ++measuredClips;
                measuredNotes += source->notes.size();
                break; // one owner per parent clip is enough for the count
            }
    // Nothing readable: say nothing, exactly as an unmeasurable lane deserves.
    if (measuredClips == 0 || measuredNotes == 0) return;
    const auto body = strings.text("track.reanalyseSourcePitch.body")
        .replace("{clips}", juce::String(static_cast<juce::int64>(measuredClips)))
        .replace("{notes}", juce::String(static_cast<juce::int64>(measuredNotes)));
    const auto confirmLabel = strings.text("track.reanalyseSourcePitch.confirm");
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto trackName = selected->name;
    const auto document = project.documentIdentity();
    const auto revision = project.revisionNumber();
    confirmDestructive(strings.text("track.reanalyseSourcePitch"),
        [safe, trackId, trackName, document, revision]
        {
            if (safe == nullptr || safe->closingUI) return;
            if (safe->project.documentIdentity() != document) return;
            auto staged = safe->project.snapshot();
            const auto found = std::find_if(staged.tracks.begin(), staged.tracks.end(),
                [&trackId](const auto& candidate) { return candidate.id == trackId; });
            if (found == staged.tracks.end()) return;
            // The service walks project.tracks, so hand it exactly the lane the
            // user asked about: no other track's measured F0 may be rewritten.
            auto only = *found;
            staged.tracks.clear();
            staged.tracks.push_back(std::move(only));
            auto config = backend::AnalysisService::configFromProperties(safe->preferences.get());
            config.preserveTarget=true;
            // Reuse the existing analysis channel: its counter drives the
            // status line and the edit guard, and the callback below clears it.
            ++safe->pendingNativeAnalyses;
            safe->nativeAnalysisProgress = 0.0;
            safe->nativeAnalysisName = trackName;
            safe->statusLabel.setText(safe->strings.text("status.analyzing") + "  " + trackName
                + "  0%", juce::dontSendNotification);
            startupLog("SourcePitch: reanalysis requested track=" + trackId);
            safe->ownedAnnotationExecutor()(
                [safe, staged = std::move(staged), config, trackId, trackName, document, revision]() mutable
                {
                    juce::String error;
                    backend::AnalysisStatus status;
                    const acache::Refresh refreshSourceAnalysis;
                    const auto ok = backend::AnalysisService::reanalyseProjectSourcePitch(
                        staged, config, error, [safe](double value)
                        {
                            juce::MessageManager::callAsync([safe, value]
                            {
                                if (safe != nullptr && !safe->closingUI && safe->pendingNativeAnalyses > 0)
                                    safe->nativeAnalysisProgress = value;
                            });
                        }, &status);
                    juce::MessageManager::callAsync(
                        [safe, staged = std::move(staged), ok, error, status, trackId,
                         document, revision]() mutable
                        {
                            if (safe == nullptr || safe->closingUI) return;
                            safe->pendingNativeAnalyses = std::max(0, safe->pendingNativeAnalyses - 1);
                            safe->nativeAnalysisProgress = ok ? 1.0 : 0.0;
                            if (safe->project.documentIdentity() != document)
                            {
                                startupLog("SourcePitch: abandoned, document changed");
                                safe->holdStatusText(safe->strings.text("track.reanalyseSourcePitch.stale"), 6000.0);
                                return;
                            }
                            if (!ok || staged.tracks.empty())
                            {
                                startupLog("SourcePitch: failed track=" + trackId + " error=" + error);
                                if (error.isNotEmpty())
                                    safe->showError(safe->strings.text("track.reanalyseSourcePitch.failed")
                                        .replace("{error}", error));
                                else
                                    safe->holdStatusText(safe->strings.text("status.analysisSkipped"), 6000.0);
                                return;
                            }
                            // Publish against the revision the confirmation was
                            // taken at: an edit during analysis must not be
                            // overwritten by a stale measurement.
                            auto merged = safe->project.snapshot();
                            const auto target = std::find_if(merged.tracks.begin(), merged.tracks.end(),
                                [&trackId](const auto& candidate) { return candidate.id == trackId; });
                            if (target == merged.tracks.end())
                            {
                                safe->holdStatusText(safe->strings.text("track.reanalyseSourcePitch.stale"), 6000.0);
                                return;
                            }
                            auto measured = staged.tracks.front();
                            int updated = 0;
                            for (const auto& clip : measured.clips)
                                for (const auto& note : clip.notes)
                                    updated += note.sourcePitchMeasured ? 1 : 0;
                            *target = std::move(measured);
                            if (!safe->project.replaceIfCurrent(std::move(merged), document, revision))
                            {
                                startupLog("SourcePitch: discarded, project changed during analysis");
                                safe->holdStatusText(safe->strings.text("track.reanalyseSourcePitch.stale"), 6000.0);
                                return;
                            }
                            safe->lastNativeAnalysisBackend = backend::AnalysisService::backendText(status);
                            safe->lastNativeAnalysisTrace = "source_pitch_reanalysis track=" + trackId
                                + "\nactive=" + status.activeBackend + "\nnotes=" + juce::String(updated);
                            startupLog("SourcePitch: applied track=" + trackId
                                + " notes=" + juce::String(updated) + " backend=" + status.activeBackend);
                            safe->holdStatusText(safe->strings.text("track.reanalyseSourcePitch.done")
                                .replace("{notes}", juce::String(updated))
                                + utf8(" · ") + safe->lastNativeAnalysisBackend, 6000.0);
                        });
                });
        }, body, confirmLabel);
}

void MainComponent::newProject()
{
    performWithUnsavedCheck([this]
    {
        audio.stop();
        audio.setPosition(0.0);
        backend::DiffSingerRenderer::openProjectCache();
        cancelProjectMaterialRegistration();
        project.clear();
        setAssetManagerVisible(false);
        discardProjectRecovery();
        liveMcpDocumentChanged();
        currentProjectFile = juce::File{};
        markCurrentSaved();
        selectedTrackId.clear();
        selectedClipId.clear();
        selectedNoteId.clear();
        copiedClipId.clear();
        copiedNotes.clear(); copiedNativeClips.clear(); copiedNativeConnections.clear();
        pianoRoll.clearNoteSelection();
        pianoRoll.setFocusedClip({});
        statusLabel.setText(strings.text("status.ready"), juce::dontSendNotification);
    });
}

void MainComponent::openProject()
{
    chooser = std::make_unique<juce::FileChooser>(strings.text("file.open"), juce::File{}, "*.hjpx;*.hspx");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& selected)
        {
            const auto file = selected.getResult();
            if (file == juce::File{}) return;
            performWithUnsavedCheck([this, file] { loadProjectFileAsync(file); });
        });
}

void MainComponent::replaceImportedProject(ProjectData replacement)
{
    cancelProjectMaterialRegistration();
    audio.stop();
    audio.setPosition(0.0);
    audio.setUtauRenderNoteSelection({});
    activeUtauSelectionCount=0;
    project.resetDocument(std::move(replacement));
    setAssetManagerVisible(project.snapshot().assetManagerVisible);
    discardProjectRecovery();
    liveMcpDocumentChanged();
    backend::DiffSingerRenderer::openProjectCache();
    currentProjectFile=juce::File{};
    savedProjectRevision=project.revisionNumber()-1;
    savedPoint={};
    selectedTrackId.clear(); selectedClipId.clear(); selectedNoteId.clear();
    copiedClipId.clear(); copiedNotes.clear(); copiedNativeClips.clear(); copiedNativeConnections.clear();
    pianoRoll.clearNoteSelection();
    pianoRoll.setFocusedTrack({}); pianoRoll.setFocusedClip({});
}

void MainComponent::loadProjectFileAsync(const juce::File& file)
{
    cancelProjectMaterialRegistration();audio.stop();
    const auto serial=projectOpenSerial;
    const auto token=serial->fetch_add(1)+1;
    const auto revision=project.revisionNumber(),document=project.documentIdentity();
    const auto safe=juce::Component::SafePointer<MainComponent>(this);
    projectOpenPool.addJob([safe,file,serial,token,revision,document]
    {
        if(serial->load()!=token)return;
        auto loaded=std::make_shared<ProjectModel>();juce::String warning;
        const auto ok=loaded->load(file,warning);
        if(serial->load()!=token)return;
        auto data=ok?std::make_shared<ProjectData>(loaded->snapshot()):nullptr;
        juce::MessageManager::callAsync([safe,file,serial,token,revision,document,data,warning]
        {
            if(!safe||safe->closingUI||serial->load()!=token)return;
            // An edit or another document opened while I/O was running wins.
            // Never replace newer live work with an older open request.
            if(safe->project.documentIdentity()!=document||safe->project.revisionNumber()!=revision)return;
            if(!data){safe->showError(warning);return;}
            safe->project.resetDocument(std::move(*data));
            safe->finishProjectLoad(file,false,true,warning);
        });
    });
}

bool MainComponent::loadProjectFile(const juce::File& file, bool recovering,bool offerRegistration)
{
    cancelProjectMaterialRegistration();
    juce::String error;
    // A project replacement invalidates every selection and any phrase render
    // derived from the previous document.  Stop transport before parsing and
    // clear those UI references immediately after a successful replacement,
    // before the asynchronous ChangeBroadcaster callbacks rebuild the views.
    audio.stop();
    projectOpenSerial->fetch_add(1); // invalidate pending UI opens; sync diagnostic/recovery remains exact
    if (!project.load(file, error))
    {
        showError(error);
        return false;
    }
    return finishProjectLoad(file,recovering,offerRegistration,error);
}

bool MainComponent::finishProjectLoad(const juce::File& file,bool recovering,bool offerRegistration,const juce::String& error)
{
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_UI_CHANGE_TRACE",{});const auto traceStart=juce::Time::getMillisecondCounterHiRes();
    const auto trace=[&](const char* phase){if(tracePath.isNotEmpty())juce::File(tracePath).appendText(juce::String("Open ")+phase+" ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-traceStart,3)+"\n");};
    // ProjectRecovery::restore has already retired the previous document
    // and holds a lease on the new recovery until explicit save/discard.
    if(!recovering)discardProjectRecovery();
    trace("recovery ownership updated");
    backend::DiffSingerRenderer::openProjectCache(recovering ? juce::File{} : file);trace("project cache ready");
    liveMcpDocumentChanged();
    audio.setPosition(0.0);
    audio.setUtauRenderNoteSelection({});
    activeUtauSelectionCount = 0;
    selectedTrackId.clear();
    selectedClipId.clear();
    selectedNoteId.clear();
    pianoRoll.clearNoteSelection();
    pianoRoll.setFocusedTrack({});
    pianoRoll.setFocusedClip({});
    currentProjectFile = recovering ? juce::File{} : file;
    savedProjectRevision = project.revisionNumber() - (recovering ? 1 : 0);
    savedPoint=recovering?ProjectModel::SavePoint{}:project.savePoint();
    if (!recovering) addRecentProject(file);
    auto openedMessage = recovering ? strings.text("recovery.restored")
        : strings.text("status.projectOpened") + "  " + file.getFileName();
    const auto loadedData = project.snapshot();
    if(loadedData.lastActiveTrackId.isNotEmpty()){
        timeline.prepareViewExtent(loadedData.durationSeconds());
        selectedTrackId=loadedData.lastActiveTrackId;
        pianoRoll.refreshFromModel();pianoRoll.setFocusedTrack(selectedTrackId);
        trackList.setSelectedTrack(selectedTrackId);
    }
    setAssetManagerVisible(loadedData.assetManagerVisible);trace("asset manager ready");
    // Do not queue a background manifest warm-up here. The picker and the
    // import/annotation owner intentionally share one worker; prewarming on
    // project-open used to occupy that worker and leave a real replacement
    // picker stuck forever at "queued ... 0". The picker performs its own
    // read-only warm-up after the user requests replacement, while the shared
    // Otto document cache still accelerates subsequent opens.
    auto hasSavedPitchReference = false;
    for (const auto& track : loadedData.tracks) for (const auto& clip : track.clips) for (const auto& note : clip.notes)
        hasSavedPitchReference = hasSavedPitchReference || note.diffSingerPitchReferenceFromSavedPitch;
    if (hasSavedPitchReference)
        openedMessage += utf8("；旧工程的虚线参考来自载入时音高，随工程保存");
    statusLabel.setText(openedMessage, juce::dontSendNotification);
    if (error.isNotEmpty())
        showError(strings.text("warning.missingMedia") + "\n" + error);
    if(offerRegistration&&!recovering&&file.hasFileExtension("hjpx;hspx"))offerMaterialFolderForImport(loadedData);
    trace("finish complete");return true;
}

void MainComponent::saveProject(std::function<void(bool)> completion)
{
    if (currentProjectFile != juce::File{})
    {
        saveProjectAsync(currentProjectFile,std::move(completion));
        return;
    }
    saveProjectAs(std::move(completion));
}

void MainComponent::saveProjectAs(std::function<void(bool)> completion)
{
    const auto initial = currentProjectFile != juce::File{} ? currentProjectFile
        : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
            .getChildFile(project.snapshot().name + ".hjpx");
    chooser = std::make_unique<juce::FileChooser>(strings.text("file.saveAs"),
                                                   initial,
                                                   "*.hjpx");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe=juce::Component::SafePointer<MainComponent>(this),document=project.documentIdentity(), completion = std::move(completion)](const juce::FileChooser& selected) mutable
        {
            if(!safe)return;
            if(safe->project.documentIdentity()!=document){if(completion)completion(false);return;}
            auto file = selected.getResult();
            if (file == juce::File{})
            {
                if (completion) completion(false);
                return;
            }
            if (!file.hasFileExtension("hjpx")) file = file.withFileExtension("hjpx");
            safe->saveProjectAsync(file,std::move(completion));
        });
}

void MainComponent::saveProjectAsync(juce::File file,std::function<void(bool)> completion)
{
    if(projectSavePending){if(completion)completion(false);return;}
    commitPendingProjectEdits();
    rememberDiffSingerParameters();pianoRoll.setUtauNoteWaveforms(audio.utauNoteWaveforms());
    rememberTrackEditorView();
    ProjectModel::SavePoint point;std::uint64_t revision;
    auto captured=std::make_shared<ProjectData>(project.persistenceSnapshot(point,revision));
    const auto pending=currentProjectFile==juce::File{}&&preferences?TtsMaterialMove::pendingFolder(preferences->getFile(),captured->ttsStagingId()):juce::File{};
    projectSavePending=true;
    juce::Component::SafePointer<MainComponent> safe(this);
    projectOpenPool.addJob([safe,file,captured,pending,point,revision,completion=std::move(completion)]{
        std::shared_ptr<TtsMaterialMove> published;
        juce::String error;const bool ok=ProjectModel::saveWithPendingTts(*captured,file,pending,published,error);
        juce::MessageManager::callAsync([safe,file,point,revision,completion,ok,error,published]()mutable{
            if(!safe)return;
            safe->projectSavePending=false;
            const bool same=ok&&safe->project.documentIdentity()==point.document&&(!published||safe->project.adoptTtsSave(*published,point,revision));
            if(!ok)safe->showError(error);
            else if(same){
                if(published)for(auto& clip:safe->copiedNativeClips)published->updateReferences(clip);
                safe->finishProjectSave(file,revision,point);
            }
            // An unsaved-close continuation may discard ONLY the saved revision.
            if(completion)completion(ok&&same&&safe->project.revisionNumber()==revision);
        });
    });
}

bool MainComponent::saveProjectTo(const juce::File& file)
{
    juce::String error;bool cacheSaved=false;
    if(saveProjectWithMaterials(file,cacheSaved,error))return true;
    if(error.isNotEmpty())showError(error);
    return false;
}

bool MainComponent::saveProjectWithMaterials(const juce::File& file,bool& cacheSaved,juce::String& error)
{
    cacheSaved=false;error.clear();
    if(projectSavePending){error="A project save is in progress";return false;}
    commitPendingProjectEdits();
    rememberDiffSingerParameters();
    pianoRoll.setUtauNoteWaveforms(audio.utauNoteWaveforms());
    rememberTrackEditorView();
    ProjectModel::SavePoint point;std::uint64_t revision;
    auto captured=project.persistenceSnapshot(point,revision);
    const auto pending=currentProjectFile==juce::File{}&&preferences?TtsMaterialMove::pendingFolder(preferences->getFile(),captured.ttsStagingId()):juce::File{};
    std::shared_ptr<TtsMaterialMove> published;
    if(!ProjectModel::saveWithPendingTts(captured,file,pending,published,error))return false;
    if(project.documentIdentity()!=point.document||(published&&!project.adoptTtsSave(*published,point,revision))){
        error="DOCUMENT_CHANGED: snapshot saved but not adopted by the active project";return false;
    }
    if(published)for(auto& clip:copiedNativeClips)published->updateReferences(clip);
    cacheSaved=finishProjectSave(file,revision,point);
    return true;
}

bool MainComponent::finishProjectSave(const juce::File& file,std::uint64_t revision,ProjectModel::SavePoint point)
{
    const auto cacheSaved=backend::DiffSingerRenderer::saveProjectCache(file);
    savedPoint=point;
    if(!hasUnsavedProject())discardProjectRecovery();
    currentProjectFile = file;
    savedProjectRevision = revision;
    addRecentProject(file);
    statusLabel.setText(strings.text("status.projectSaved") + "  " + file.getFileName()
         + (cacheSaved ? juce::String{} : utf8("；DS 缓存未能迁移，工程已保存")),
                        juce::dontSendNotification);
    return cacheSaved;
}

void MainComponent::commitPendingProjectEdits()
{
    pianoRoll.commitPendingAliasEdit();
    if(auto* focused=juce::Component::getCurrentlyFocusedComponent();focused&&isParentOf(focused))
        juce::Component::unfocusAllComponents();
}

juce::File MainComponent::pendingTtsMaterials() const
{
    if(!preferences||currentProjectFile!=juce::File{})return {};
    return TtsMaterialMove::pendingFolder(preferences->getFile(),project.trackListSnapshot().ttsStagingId());
}

void MainComponent::askToKeepTtsMaterials(std::function<void()> proceed)
{
    const auto pending=pendingTtsMaterials();
    if(!hasPendingTtsMaterials(pending)){unsavedCheckPending=false;if(proceed)proceed();return;}
    unsavedCheckPending=true;
    auto* dialog=new juce::AlertWindow(strings.text("tts.keepTitle"),strings.text("tts.keepPrompt"),juce::MessageBoxIconType::QuestionIcon,this);
    unsavedProjectDialog=dialog;
    dialog->addButton(strings.text("tts.keepChoose"),1);dialog->addButton(strings.text("tts.keepDiscard"),2);
    dialog->addButton(strings.text("dialog.cancel"),0,juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto point=project.savePoint();
    dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,point,pending,proceed=std::move(proceed)](int choice){
        if(!safe)return;
        safe->unsavedProjectDialog=nullptr;
        const bool current=!safe->closingUI&&safe->project.savePoint()==point&&safe->pendingTtsMaterials()==pending;
        if(choice!=1||!current){safe->unsavedCheckPending=false;if(choice==2&&current&&proceed)proceed();return;}
        safe->chooser=std::make_unique<juce::FileChooser>(safe->strings.text("tts.keepFolder"),juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),juce::String{},true,false,safe.getComponent());
        safe->chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,[safe,point,pending,proceed](const auto& selection){
            if(!safe)return;
            safe->finishTtsMaterialChoice(selection.getResult(),pending,point,proceed,[safe](juce::String error){
                if(safe&&error.isNotEmpty())safe->showError(safe->strings.text("tts.keepFailed")+"\n"+error);
            });
        });
    }),true);
}

void MainComponent::finishTtsMaterialChoice(juce::File target,juce::File pending,ProjectModel::SavePoint point,
                                             std::function<void()> proceed,std::function<void(juce::String)> stopped)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto current=[safe,point,pending]{return safe&&!safe->closingUI&&safe->unsavedCheckPending
        &&safe->project.savePoint()==point&&safe->pendingTtsMaterials()==pending;};
    if(target==juce::File{}||!current()){
        unsavedCheckPending=false;if(stopped)stopped({});return;
    }
    projectOpenPool.addJob([safe,current,pending,target,proceed,stopped]{
        juce::String error;juce::File saved;
        try { saved=exportPendingTtsMaterials(pending,target,error); }
        catch(const std::exception& e){error=juce::String::fromUTF8(e.what());}
        catch(...){error="Material export failed";}
        juce::MessageManager::callAsync([safe,current,saved,error,proceed,stopped]{
            if(!safe)return;
            const bool valid=current();safe->unsavedCheckPending=false;
            if(!valid||saved==juce::File{}){if(stopped)stopped(valid?error:juce::String{});return;}
            if(proceed)proceed();
        });
    });
}

void MainComponent::performWithUnsavedCheck(std::function<void()> action)
{
    if(unsavedCheckPending){if(unsavedProjectDialog)unsavedProjectDialog->toFront(true);return;}
    if(projectSavePending)return;
    if (communityDatasetImportBlocksProjectEdits()) return;
    stopSourcePreview();
    commitPendingProjectEdits();
    rememberDiffSingerParameters();
    if (!hasUnsavedProject())
    {
        askToKeepTtsMaterials(std::move(action));
        return;
    }
    // Keep the unsaved-document prompt owned by the main window.  A bare
    // AlertWindow can create an unowned native peer on Windows; with the GDI
    // peer that peer may end up behind the editor while still remaining modal,
    // which makes every editor control appear dead.
    const auto documentName=currentProjectFile==juce::File{}?project.trackListSnapshot().name:currentProjectFile.getFileName();
    auto* dialog = new juce::AlertWindow(strings.text("dialog.unsavedTitle"),
        documentName+"\n\n"+strings.text("dialog.unsavedMessage"), juce::MessageBoxIconType::WarningIcon, this);
    unsavedProjectDialog=dialog;unsavedCheckPending=true;
    dialog->addButton(strings.text("dialog.save"), 1);
    dialog->addButton(strings.text("dialog.discard"), 2);
    dialog->addButton(strings.text("dialog.cancel"), 0,
                      juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->centreAroundComponent(getTopLevelComponent(), dialog->getWidth(), dialog->getHeight());
    dialog->setAlwaysOnTop(true);
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create(
            [safe, dialog, point=project.savePoint(),action = std::move(action)](int result) mutable
            {
                delete dialog;
                if(!safe)return;
                safe->unsavedProjectDialog=nullptr;
                if(point!=safe->project.savePoint()){safe->unsavedCheckPending=false;return;}
                if (result == 1)
                    safe->saveProject([safe, action = std::move(action)](bool saved) mutable
                    {
                        if(safe)safe->unsavedCheckPending=false;
                        if (safe != nullptr && saved && action) action();
                    });
                else if(result==2)safe->askToKeepTtsMaterials(std::move(action));
                else safe->unsavedCheckPending=false;
            }), false);
}

void MainComponent::requestClose(std::function<void()> approved)
{
    if (communityDatasetImportBlocksProjectEdits())
    { statusLabel.setText(strings.text("csv.wait"), juce::dontSendNotification); return; }
    performWithUnsavedCheck([this, approved=std::move(approved)]
    {
        closedTtsSession=project.trackListSnapshot().materialBrowserSessionId;
        discardProjectRecovery();
        if (approved) approved();
    });
}

void MainComponent::discardProjectRecovery()
{
    if (projectRecovery) projectRecovery->discard();
    lastRecoveryError.clear();
}

void MainComponent::startProjectRecovery()
{
    if (projectRecovery) return;
    const auto base = preferences ? preferences->getFile().getParentDirectory()
        : juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("HachiShifterNext");
    projectRecovery=std::make_unique<ProjectRecovery>(base.getChildFile("Recovery"));
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::MessageManager::callAsync([safe] { if (safe) safe->showRecoveryDialog(true); });
}

bool MainComponent::restoreProjectRecovery(const ProjectRecovery::Entry& entry)
{
    if (!projectRecovery || entry.file.getParentDirectory()!=projectRecovery->directory()) return false;
    juce::String error;
    if(!projectRecovery->restore(entry,project,error)){
        showError(error.isNotEmpty()?error:strings.text("recovery.busy"));return false;
    }
    cancelProjectMaterialRegistration();audio.stop();projectOpenSerial->fetch_add(1);
    return finishProjectLoad(entry.file,true,true,error);
}

void MainComponent::showRecoveryDialog(bool automatic)
{
    if (!projectRecovery) { startProjectRecovery(); return; }
    const auto entries=projectRecovery->entries();
    if (entries.empty())
    {
        if (!automatic) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
            strings.text("file.recovery"),strings.text("recovery.none"),{},this);
        return;
    }
    juce::StringArray choices;
    for (const auto& entry:entries)
        choices.add(entry.name+" — "+juce::Time::fromISO8601(entry.savedAt).formatted("%Y-%m-%d %H:%M:%S")
            +(entry.original==juce::File{} ? juce::String{} : " — "+entry.original.getFileName()));
    auto* dialog=new juce::AlertWindow(strings.text("recovery.title"),strings.text("recovery.message"),
        juce::MessageBoxIconType::QuestionIcon,this);
    dialog->addComboBox("recovery",choices);
    dialog->getComboBoxComponent("recovery")->setSelectedItemIndex(0);
    dialog->addButton(strings.text("recovery.restore"),1);
    dialog->addButton(strings.text("recovery.later"),0,juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->addButton(strings.text("recovery.openFolder"),2);
    dialog->centreAroundComponent(getTopLevelComponent(),dialog->getWidth(),dialog->getHeight());
    dialog->setAlwaysOnTop(true);
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,dialog,entries](int result)
    {
        const auto index=dialog->getComboBoxComponent("recovery")->getSelectedItemIndex();
        delete dialog;
        if (!safe) return;
        if (result==2) { safe->projectRecovery->directory().revealToUser(); return; }
        if (result!=1 || index<0 || index>=static_cast<int>(entries.size())) return;
        const auto entry=entries[static_cast<std::size_t>(index)];
        safe->performWithUnsavedCheck([safe,entry] { if (safe) safe->restoreProjectRecovery(entry); });
    }),false);
}

void MainComponent::rememberExportDirectory(const juce::File& directory)
{
    if (!directory.isDirectory() || directory == lastExportDirectory) return;
    lastExportDirectory = directory;
    if (preferences == nullptr) return;
    preferences->setValue("files.lastExportDirectory", directory.getFullPathName());
    preferences->saveIfNeeded();
}

void MainComponent::restoreRecentProjects()
{
    recentProjectPaths.clear();
    if (preferences == nullptr) return;
    // Read here rather than in applyPreferences(): this runs once, at startup,
    // which is when the folder an export should open in is wanted.  A folder
    // that has since been moved or removed is dropped, and the chooser falls
    // back to Documents.
    const juce::File exported(preferences->getValue("files.lastExportDirectory"));
    if (exported.isDirectory()) lastExportDirectory = exported;
    juce::StringArray stored;
    stored.addLines(preferences->getValue("files.recentProjects"));
    for (const auto& path : stored)
    {
        const juce::File file(path);
        if (file.existsAsFile() && !recentProjectPaths.contains(file.getFullPathName()))
            recentProjectPaths.add(file.getFullPathName());
        if (recentProjectPaths.size() >= 8) break;
    }
}

void MainComponent::addRecentProject(const juce::File& file)
{
    if (file == juce::File{}) return;
    const auto path = file.getFullPathName();
    recentProjectPaths.removeString(path, true);
    recentProjectPaths.insert(0, path);
    while (recentProjectPaths.size() > 8) recentProjectPaths.remove(8);
    if (preferences != nullptr)
    {
        preferences->setValue("files.recentProjects", recentProjectPaths.joinIntoString("\n"));
        preferences->saveIfNeeded();
    }
    menuItemsChanged();
}

juce::File MainComponent::exportStartFile(const juce::File& remembered,
                                          const juce::String& suggestedName)
{
    const auto folder = remembered.isDirectory()
        ? remembered
        : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    return folder.getChildFile(juce::File::createLegalFileName(suggestedName) + ".wav");
}

std::vector<MainComponent::ExportTarget> MainComponent::exportTargets(
    const ProjectData& project, const juce::File& destination,
    const juce::String& onlyTrackId, const juce::String& untitledName,const juce::String& auditionTrackId)
{
    std::vector<ExportTarget> targets;
    const auto anySolo = std::any_of(project.tracks.begin(), project.tracks.end(),
                                     [](const auto& track) { return !track.scoreReferenceOnly&&track.solo; });
    const auto stem = destination.getFileNameWithoutExtension();
    const auto folder = destination.getParentDirectory();
    juce::StringArray reserved;
    for (const auto& track : project.tracks)
    {
        if (onlyTrackId.isNotEmpty() && track.id != onlyTrackId) continue;
        if (track.scoreReferenceOnly||!AudioEngine::trackIsAudible(track.muted,track.solo,anySolo,track.referenceOnly,track.id==auditionTrackId))continue;
        if(std::none_of(track.clips.begin(),track.clips.end(),[](auto& c){return !c.muted;}))continue;
        auto name = track.name.trim();
        if (name.isEmpty()) name = untitledName;
        // One track was asked for by name, so it goes to the file that was
        // named.  A whole song needs one file each, and they are told apart by
        // the track they came from.
        auto file=destination;
        if(onlyTrackId.isEmpty()){
            const auto base=juce::File::createLegalFileName(stem+" - "+name).trimCharactersAtEnd(" .");
            for(int i=1;;++i){
                const auto suffix=i==1?juce::String{}:" ("+juce::String(i)+")";
                const auto leaf=base.substring(0,240-suffix.length())+suffix+".wav";
                if(reserved.contains(leaf,true))continue;
                file=folder.getChildFile(leaf);if(file.exists())continue;
                reserved.add(leaf);break;
            }
        }
        targets.push_back({ track.id, name, file });
    }
    return targets;
}

void MainComponent::exportMixdown()
{
    const auto data = project.snapshot();
    juce::PopupMenu menu;
    menu.addItem(1, strings.text("export.allTracks"), !data.tracks.empty());
    juce::PopupMenu tracks;
    auto id = 2;
    for (const auto& track : data.tracks)
    {
        auto name = track.name.trim();
        if (name.isEmpty()) name = strings.text("export.untitledTrack");
        if(!track.scoreReferenceOnly)tracks.addItem(id,name,!track.clips.empty());
        ++id;
    }
    menu.addSubMenu(strings.text("export.oneTrack"), tracks, !data.tracks.empty());
    // Where the File menu item was just clicked, rather than the corner of the
    // window.  The menu bar has closed by the time this runs, so the pointer is
    // the only record of where the choice was made; from a keyboard shortcut it
    // may be anywhere, and then the menu bar itself is the sensible anchor.
    const auto pointer = juce::Desktop::getInstance().getMainMouseSource()
                             .getScreenPosition().roundToInt();
    const auto overWindow = getScreenBounds().contains(pointer);
    const auto anchor = overWindow
        ? juce::Rectangle<int>(pointer.x, pointer.y, 1, 1)
        : menuBar.getScreenBounds().removeFromBottom(1);
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(anchor),
        [safe, data](int chosen)
        {
            if (safe == nullptr || chosen <= 0) return;
            if (chosen == 1) { safe->requestTrackExport({}); return; }
            const auto index = static_cast<std::size_t>(chosen - 2);
            if (index >= data.tracks.size()) return;
            safe->requestTrackExport(data.tracks[index].id);
        });
}

void MainComponent::requestTrackExport(const juce::String& trackId)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    showWavExportOptions([safe, trackId](WavExportOptions options)
    {
        if (safe != nullptr) safe->chooseExportDestination(trackId, options);
    }, trackId);
}

void MainComponent::chooseExportDestination(const juce::String& trackId, WavExportOptions options,
                                          const std::vector<juce::String>& scopeNoteIds,
                                          juce::Range<double> range)
{
    if (exportBlocksProjectEdits()) return;
    const bool lastRender = !scopeNoteIds.empty();
    const auto data = project.snapshot();
    auto suggested = data.name;
    if (lastRender)
        suggested += " - " + strings.text("export.lastRenderSuffix");
    else if (trackId.isNotEmpty())
        for (const auto& track : data.tracks)
            if (track.id == trackId && track.name.trim().isNotEmpty())
                suggested = data.name + " - " + track.name.trim();
    chooser = std::make_unique<juce::FileChooser>(strings.text(lastRender ? "file.exportLastRender" : "file.export"),
        exportStartFile(lastExportDirectory, suggested), "*.wav");
    juce::Component::SafePointer<MainComponent> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, trackId, options, scopeNoteIds, range, lastRender,document=project.documentIdentity()](const juce::FileChooser& selected)
        {
            if (safe == nullptr||safe->project.documentIdentity()!=document) return;
            auto file = selected.getResult();
            if (file == juce::File{}) return;
            if (!file.hasFileExtension("wav")) file = file.withFileExtension("wav");
            // Remember where it went, not whether it worked: coming back to the
            // same folder is what saves the walk down from the drive root, and
            // a failed write is the likeliest reason to come straight back.
            safe->rememberExportDirectory(file.getParentDirectory());
            if (lastRender)
            {
                safe->startExport({ ExportTarget { {}, {}, file } }, scopeNoteIds, range, options);
                return;
            }
            auto targets = exportTargets(safe->project.snapshot(), file, trackId,
                                         safe->strings.text("export.untitledTrack"),safe->selectedTrackId);
            if (targets.empty())
            {
                safe->showError(safe->strings.text(trackId.isNotEmpty() ? "error.exportSilent"
                                                            : "error.exportEmpty"));
                return;
            }
            safe->startExport(std::move(targets), {}, {}, options);
        });
}

void MainComponent::exportLastRender()
{
    if (lastRenderedNoteIds.empty() || lastRenderedSpan.getLength() <= 1.0e-6)
    {
        showError(strings.text("error.exportNoRender"));
        return;
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    showWavExportOptions([safe, scopeNoteIds = lastRenderedNoteIds, range = lastRenderedSpan](WavExportOptions options)
    {
        if (safe != nullptr) safe->chooseExportDestination({}, options, scopeNoteIds, range);
    }, {}, lastRenderedNoteIds, lastRenderedSpan);
}

void MainComponent::showWavExportOptions(std::function<void(WavExportOptions)> confirmed,
                                       const juce::String& trackId,
                                       const std::vector<juce::String>& scopeNoteIds,
                                       juce::Range<double> range)
{
    if (exportBlocksProjectEdits()) return;
    WavExportOptions options;
    if (preferences != nullptr)
    {
        options.sampleRate = preferences->getIntValue("export.wav.sampleRate", 0);
        options.channels = preferences->getIntValue("export.wav.channels", 2);
        options.bitDepth = preferences->getIntValue("export.wav.bitDepth", 24);
        if (!options.isValid()) options = {};
    }
    auto* dialog = new juce::AlertWindow(strings.text("export.wavSettings"),
        strings.text("export.wavHelp"), juce::MessageBoxIconType::NoIcon, this);
    dialog->setComponentID("wav-export-settings");
    dialog->addComboBox("channels", { strings.text("export.mono"), strings.text("export.stereo") }, strings.text("export.channels"));
    dialog->getComboBoxComponent("channels")->setSelectedId(options.channels, juce::dontSendNotification);
    dialog->addComboBox("depth", { "16 bit PCM", "24 bit PCM", strings.text("export.float32") }, strings.text("export.bitDepth"));
    dialog->getComboBoxComponent("depth")->setSelectedId(options.bitDepth == 16 ? 1 : options.bitDepth == 24 ? 2 : 3, juce::dontSendNotification);
    dialog->addComboBox("rate", {}, strings.text("export.sampleRate"));
    auto* rates = dialog->getComboBoxComponent("rate");
    rates->addItem(strings.text("export.followDevice"), 1);
    for (const auto rate : { 8000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000, 176400, 192000 })
        rates->addItem(juce::String(rate) + " Hz", rate);
    rates->setSelectedId(options.sampleRate > 0 ? options.sampleRate : 1, juce::dontSendNotification);
    if (rates->getSelectedId() == 0) rates->setSelectedId(1, juce::dontSendNotification);
    auto advanced = std::make_shared<WavExportAdvanced>(strings,
        AudioEngine::componentExportIssue(project.snapshot(), audio.currentUtauResamplerFile(),
            trackId, scopeNoteIds, range, selectedTrackId, audio.currentUtauOutputEngine()));
    dialog->addCustomComponent(advanced.get());
    advanced->onExpand = [dialog, panel = advanced.get()]
    {
        const auto centre = dialog->getBounds().getCentre();
        dialog->removeCustomComponent(0);
        panel->setSize(430, panel->preferredHeight());
        dialog->addCustomComponent(panel);
        dialog->setCentrePosition(centre);
    };
    dialog->addButton(strings.text("export.chooseDestination"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->centreAroundComponent(getTopLevelComponent(), dialog->getWidth(), dialog->getHeight());
    dialog->setAlwaysOnTop(true);
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe, dialog, advanced, confirmed = std::move(confirmed)](int result) mutable
        {
            WavExportOptions selected;
            selected.component = advanced->selected();
            selected.channels = dialog->getComboBoxComponent("channels")->getSelectedId();
            const auto depth = dialog->getComboBoxComponent("depth")->getSelectedId();
            selected.bitDepth = depth == 1 ? 16 : depth == 2 ? 24 : 32;
            const auto rate = dialog->getComboBoxComponent("rate")->getSelectedId();
            selected.sampleRate = rate == 1 ? 0 : rate;
            delete dialog;
            if (safe == nullptr || result != 1 || !selected.isValid()) return;
            if (safe->preferences != nullptr)
            {
                safe->preferences->setValue("export.wav.sampleRate", selected.sampleRate);
                safe->preferences->setValue("export.wav.channels", selected.channels);
                safe->preferences->setValue("export.wav.bitDepth", selected.bitDepth);
                safe->preferences->saveIfNeeded();
            }
            // Resolve the device rate now, so pre-rendering cannot change this export's settings.
            if (selected.sampleRate == 0)
                selected.sampleRate = juce::jlimit(8000, 192000, static_cast<int>(std::lround(safe->audio.playbackSampleRate())));
            if (confirmed) confirmed(selected);
        }), false);
}

ProjectData MainComponent::projectForExport(const ProjectData& data,
    const std::vector<ExportTarget>& targets, juce::Range<double> range) const
{
    auto scoped = data;
    const auto anySolo = std::any_of(data.tracks.begin(), data.tracks.end(), [](const auto& t) { return !t.scoreReferenceOnly&&t.solo; });
    const auto all = std::any_of(targets.begin(), targets.end(), [](const auto& t) { return t.trackId.isEmpty(); });
    std::erase_if(scoped.tracks, [&](const auto& t)
    {
        return t.scoreReferenceOnly||!AudioEngine::trackIsAudible(t.muted, t.solo, anySolo, t.referenceOnly, t.id == selectedTrackId)
        || (!all && std::none_of(targets.begin(), targets.end(), [&](const auto& target) { return target.trackId == t.id; }));
    });
    if (range.getLength() > 0)
        for (auto& track : scoped.tracks)
        std::erase_if(track.clips, [&](const auto& clip)
        { return clip.startSeconds >= range.getEnd()
            || clip.startSeconds + clip.durationSeconds <= range.getStart(); });
    return scoped;
}

void MainComponent::startExport(std::vector<ExportTarget> targets,
                               const std::vector<juce::String>& scopeNoteIds,
                               juce::Range<double> range, WavExportOptions options)
{
    if (targets.empty() || exportBlocksProjectEdits() || !options.isValid()) return;
    refreshMissingResampler();
    auto data = project.snapshot();
    if (options.component != WavExportComponent::full)
    {
        data=projectForExport(data,targets,range);
        const auto issue = AudioEngine::componentExportIssue(data,
            audio.currentUtauResamplerFile(), {}, scopeNoteIds, range, selectedTrackId, audio.currentUtauOutputEngine());
        if (issue.isNotEmpty()) { showError(issue); return; }
    }
    pendingExport = std::move(targets);
    pendingExportRange = range;
    pendingExportOptions = options;
    exportSession=audio.createExportSession();
    exportSession->setAuditionTrack(selectedTrackId);
    if(scopeNoteIds.empty())(void)exportSession->selectEveryUtauNote(data);
    else exportSession->setUtauRenderNoteSelection(scopeNoteIds);
    exportWaitingForRender = true;
    exportCancelRequested = false;
    exportWaitShownTenths = -1;
    exportWaitStartedMs = juce::Time::getMillisecondCounterHiRes();
    // The export owns the footer now and has its own cancel (which also stops
    // this pass), so the pre-render control steps aside instead of lingering.
    if (cancelRenderButton.isVisible()) { cancelRenderButton.setVisible(false); resized(); }
    renderProgressSinceMs = 0.0;
    // The precise generation this export needs. It is a queue token: the write
    // waits for this preparation to complete instead of asking whether one is
    // running, so a selection change queued by the very same startExport (which
    // is what made the first export race) cannot turn into a refusal.
    pendingExportGeneration = exportSession->syncProjectAsync(std::move(data),true,options.component);
    statusLabel.setText(strings.text("status.exportRendering"), juce::dontSendNotification);
    repaint();
}

bool MainComponent::exportBlocksProjectEdits() const
{
    // The single authority (ExportWaitAuthority.h). With the switch off, this is
    // the raw flag read every gate used to spell out inline, so an old path can
    // be reproduced exactly.
    if (!hachi::exportWaitAuthorityEnabled()) return exportWaitingForRender;
    return hachi::exportHoldsProject(exportWaitingForRender, exportWriting);
}

bool MainComponent::uiSingleExportPath()
{
    // HACHI_UI_EXPORT_SINGLE_PATH=0 restores the old dispatch, including the
    // message-thread inline loop that cannot be cancelled.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable(
            "HACHI_UI_EXPORT_SINGLE_PATH", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

bool MainComponent::uiExportWorkerEnabled()
{
    // Which entry the OLD dispatch would pick: HACHI_UI_EXPORT_WORKER=0 mixed the
    // whole song inside the 30 Hz timer tick. It only has an effect together with
    // HACHI_UI_EXPORT_SINGLE_PATH=0; by default the writer is the only entry, so
    // no single switch can route the GUI onto the uncancellable loop.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable("HACHI_UI_EXPORT_WORKER", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

bool MainComponent::uiExportWriterCancelEnabled()
{
    // HACHI_UI_EXPORT_CANCEL_WRITER=0 restores the old contradictory state
    // machine exactly: the control disappears when the writer owns the pass and
    // a click in that window is silently dropped.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable(
            "HACHI_UI_EXPORT_CANCEL_WRITER", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

bool MainComponent::uiWaveBannerEnabled()
{
    // HACHI_UI_WAVE_BANNER=0 restores the banner that borrowed the render key,
    // showed no counts and had no counterpart on the arrangement lane.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable("HACHI_UI_WAVE_BANNER", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

bool MainComponent::uiRenderCancelEnabled()
{
    // HACHI_UI_RENDER_CANCEL=0 restores "a whole-song pre-render cannot be
    // stopped": no control and no use of the engine's cancel entry point.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable("HACHI_UI_RENDER_CANCEL", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

void MainComponent::cancelPrerender()
{
    if (!uiRenderCancelEnabled() || renderCancelPending) return;
    // An export that is waiting on this same pass has to be released first, or
    // its writer would sit in the queue for a generation that will never publish.
    if (exportWaitingForRender) exportCancelRequested = true;
    if (!audio.cancelPreparationAsync())
    {
        // Nothing was in flight (a stale click): refresh the control rather than
        // claim a cancel that did not happen.
        cancelRenderButton.setVisible(false);
        resized();
        return;
    }
    renderCancelPending = true;
    renderCancelRequestedMs = juce::Time::getMillisecondCounterHiRes();
    // The request is in; the control has nothing left to do until the engine
    // settles, so it goes away immediately rather than inviting a second click.
    if (cancelRenderButton.isVisible()) { cancelRenderButton.setVisible(false); resized(); }
    statusLabel.setText(strings.text("status.renderCancelling"), juce::dontSendNotification);
    if (uiTickTracePath.isNotEmpty())
        juce::File(uiTickTracePath).appendText("render_cancel_requested at="
            + juce::String(renderCancelRequestedMs, 2) + "\n");
    repaint();
}

// ONE write loop for the one export operation.
//
// Both entries run this: the owned writer thread, and the inline fallback kept
// behind HACHI_UI_EXPORT_SINGLE_PATH=0. They had drifted: only the writer passed
// an ExportWait, so only the writer could be cancelled, only the writer tied the
// engine to the generation the export was asked for, and only the writer removed
// the files it had already written when the run was abandoned. A diagnostic
// entry that behaves like a different export is exactly what "one action, one
// implementation" forbids, so the loop lives here once and each entry supplies
// only what it is allowed to do.
struct ExportWritePass
{
    struct Item { juce::File file; juce::String trackId, trackName; };
    struct Result
    {
        bool ok = true;
        bool cancelled = false;
        juce::String error;
        int written = 0;
        std::vector<juce::File> writtenFiles;
    };
    // The one conversion from a queued export target to a write item, so both
    // entries hand the loop the same list in the same order.
    static std::vector<Item> itemsFrom(const std::vector<MainComponent::ExportTarget>& targets)
    {
        std::vector<Item> items;
        items.reserve(targets.size());
        for (const auto& target : targets)
            items.push_back({ target.file, target.trackId, target.trackName });
        return items;
    }
    // `shouldExit`   : the caller's thread asked to stop (writer shutdown).
    // `userCancelled`: the user pressed cancel. Only this one counts as a cancel.
    // Both may be null; a null pair leaves the ExportWait exactly as empty as the
    // old six-argument call passed it (no cancellation, generation "current").
    static Result run(AudioEngine& engine, const std::vector<Item>& items, juce::Range<double> range,
                      const WavExportOptions& options, std::uint64_t generation,
                      const std::function<bool()>& shouldExit,
                      const std::function<bool()>& userCancelled,
                      bool cancelDuringWrite, const std::shared_ptr<std::atomic<int>>& progress)
    {
        Result result;
        for (const auto& item : items)
        {
            if (shouldExit && shouldExit()) { result.ok = false; result.error = "Export cancelled"; break; }
            if (userCancelled && userCancelled())
            {
                result.ok = false;
                result.cancelled = true;
                result.error = "Export cancelled";
                break;
            }
            juce::String why;
            // A preparation that is still running is waited for, not reported as
            // a failure. Only a thread that may block does this; the inline entry
            // is on the message thread and gets here only when nothing is in
            // flight (its own defer guard), so it passes no cancellation hooks.
            ExportWait wait;
            if (shouldExit || userCancelled)
                wait.cancelled = [&shouldExit, &userCancelled]
                { return (shouldExit && shouldExit()) || (userCancelled && userCancelled()); };
            wait.cancelDuringWrite = cancelDuringWrite;
            wait.generation = generation;
            if (!engine.exportWav(item.file, why, item.trackId,
                                  range.getStart(), range.getEnd(), options, std::move(wait)))
            {
                result.ok = false;
                // Only the user's own cancel is reported as a cancel; a stopped
                // thread keeps the historic failure path exactly.
                result.cancelled = userCancelled && userCancelled();
                result.error = (item.trackName.isNotEmpty() ? item.trackName + "\n" : juce::String{})
                    + why;
                break;
            }
            // The file landed. It is only kept as "written by this run" so a
            // cancel can remove the whole set instead of leaving half of it.
            result.writtenFiles.push_back(item.file);
            ++result.written;
            if (progress) progress->store(result.written, std::memory_order_release);
        }
        if (result.cancelled)
            for (const auto& file : result.writtenFiles) file.deleteFile();
        return result;
    }
};

// One owned, single-threaded writer. It touches the engine and nothing else;
// the outcome is delivered to the message thread, which owns every widget and
// every piece of MainComponent state. exportWav keeps preparationMutex held for
// its whole pass, so a concurrent preparation still cannot run.
struct MainComponent::ExportWriteJob final : juce::Thread
{
    using Item = ExportWritePass::Item;
    AudioEngine& engine;
    std::vector<Item> items;
    juce::Range<double> range;
    WavExportOptions options;
    std::shared_ptr<std::atomic<int>> written;
    // The preparation generation this export was asked for. The engine queues
    // on exactly this one instead of re-reading "the current generation".
    std::uint64_t generation = 0;
    // Set by the message thread when the user presses the cancel control while
    // this writer owns the pass. It is an atomic because it is the only way to
    // reach a thread that is blocked inside exportWav's preparation wait.
    std::atomic<bool> cancelRequested { false };
    // Whether a cancel also abandons a write that has already started (the new
    // path) or only leaves the preparation wait (the old one).
    bool cancelDuringWrite = true;
    std::function<void(bool, juce::String, int, bool)> completed;

    ExportWriteJob(AudioEngine& e, std::vector<Item> list, juce::Range<double> r,
                   WavExportOptions o, std::shared_ptr<std::atomic<int>> counter,
                   std::uint64_t wantedGeneration)
        : juce::Thread("hachi-export-write"), engine(e), items(std::move(list)),
          range(r), options(o), written(std::move(counter)), generation(wantedGeneration) {}

    [[nodiscard]] bool userCancelled() const
    { return cancelRequested.load(std::memory_order_acquire); }

    void run() override
    {
        auto pass = ExportWritePass::run(engine, items, range, options, generation,
            [this] { return threadShouldExit(); },
            [this] { return userCancelled(); },
            cancelDuringWrite, written);
        auto callback = std::move(completed);
        juce::MessageManager::callAsync([callback, pass = std::move(pass)]
        {
            if (callback) callback(pass.ok, pass.error, pass.written, pass.cancelled);
        });
    }
};

void MainComponent::releaseExportSession()
{
    if(!exportSession)return;
    // Joining an in-flight preparation may wait for decoders. Do this off the
    // message thread, after the writer has released its non-owning reference.
    std::shared_ptr<AudioEngine> retired=std::move(exportSession);
    retiredExports.addJob([retired=std::move(retired)]()mutable{retired.reset();});
}

void MainComponent::stopExportWriter()
{
    if (!exportWriteJob) return;
    exportWriteJob->signalThreadShouldExit();
    exportWriteJob->stopThread(-1);
    exportWriteJob.reset();
    exportWriting = false;
}

void MainComponent::requestExportWriteCancel()
{
    if (!exportWriteJob) return;
    // Never called on the writer itself: the message thread owns this pointer,
    // and the flag is the only thing the two threads share.
    exportWriteJob->cancelRequested.store(true, std::memory_order_release);
}

void MainComponent::beginAsyncExport()
{
    if (exportWriting || exportWriteJob || !exportSession) return;
    auto items = ExportWritePass::itemsFrom(pendingExport);
    if (items.empty()) return;
    exportWriting = true;
    exportWriteStartedMs = juce::Time::getMillisecondCounterHiRes();
    exportWriteCancelForwarded = false;
    exportWriteDone->store(0, std::memory_order_release);
    statusLabel.setText(strings.text("status.exporting"), juce::dontSendNotification);
    repaint();
    exportWriteJob = std::make_unique<ExportWriteJob>(
        *exportSession, items, pendingExportRange, pendingExportOptions, exportWriteDone,
        pendingExportGeneration);
    exportWriteJob->cancelDuringWrite = uiExportWriterCancelEnabled();
    exportWriteJob->completed =
        [safe = juce::Component::SafePointer<MainComponent>(this)]
        (bool ok, juce::String error, int written, bool cancelled)
        {
            if (safe == nullptr) return;
            safe->finishAsyncExport(ok, error, written, cancelled);
        };
    exportWriteJob->startThread(juce::Thread::Priority::normal);
}

void MainComponent::finishAsyncExport(bool ok, const juce::String& error, int written,
                                      bool cancelled)
{
    if (exportWriteJob)
    {
        exportWriteJob->stopThread(10000); // run() has already returned
        exportWriteJob.reset();
    }
    finishExportOutcome(ok, error, written, cancelled, exportWriteStartedMs, "export_written");
}

// The one teardown of a finished export, for either entry. Everything a caller
// could observe afterwards -- the state machine, the status text, the error
// dialog, the audition scope, the trace line -- is decided here once, so the
// inline path cannot end an export differently from the writer.
void MainComponent::finishExportOutcome(bool ok, const juce::String& error, int written,
                                        bool cancelled, double startedMs, const char* traceTag)
{
    exportWriting = false;
    exportWaitingForRender = false;
    exportCancelRequested = false;
    exportWriteCancelForwarded = false;
    if (cancelExportButton.isVisible()) { cancelExportButton.setVisible(false); resized(); }
    pendingExportGeneration = 0;
    exportWaitStartedMs = 0.0;
    exportWaitShownTenths = -1;
    const auto targets = std::exchange(pendingExport, {});
    auto onFinished=std::exchange(exportMcpCompletion,{});
    pendingExportRange = juce::Range<double>();
    if (cancelled)
    {
        // Not a failure: the writer deleted the files it wrote and the engine
        // never replaced the one it was mixing, so nothing half-written exists.
        // The text is held (showStatusText) because the 30 Hz status would
        // otherwise replace "cancelled" with "ready" 33 ms later.
        showStatusText(strings.text("status.exportCancelled"), 4000.0);
    }
    else
    {
        if (!ok&&!onFinished) showError(strings.text("error.export") + "\n" + error);
        statusLabel.setText(written > 0
                ? strings.text("status.exportDone") + " " + juce::String(written) + " "
                      + strings.text("status.exportFiles")
                : strings.text("status.ready"),
            juce::dontSendNotification);
    }
    releaseExportSession();
    pendingExportOptions.component = WavExportComponent::full;
    if(onFinished)onFinished(ok,error,cancelled);
    repaint();
    juce::ignoreUnused(targets);
    if (uiTickTracePath.isNotEmpty())
        juce::File(uiTickTracePath).appendText(juce::String(traceTag) + " ok=" + juce::String(int(ok))
            + " files=" + juce::String(written)
            + " ms=" + juce::String(juce::Time::getMillisecondCounterHiRes() - startedMs, 1)
            + " worker=" + juce::String(int(uiExportWorkerEnabled())) + "\n");
}

int MainComponent::exportWaitElapsedTenths() const
{
    if (exportWaitStartedMs <= 0.0) return 0;
    return static_cast<int>((juce::Time::getMillisecondCounterHiRes() - exportWaitStartedMs) / 100.0);
}

void MainComponent::cancelQueuedExport()
{
    // Only the queued phase is cancellable here: once the writer owns the pass
    // the files are already being written and stopExportWriter owns that.
    if (!exportWaitingForRender || exportWriting) return;
    exportCancelRequested = false;
    exportWaitingForRender = false;
    pendingExport.clear();
    auto done=std::exchange(exportMcpCompletion,{});
    pendingExportRange = juce::Range<double>();
    pendingExportGeneration = 0;
    exportWaitStartedMs = 0.0;
    exportWaitShownTenths = -1;
    if (cancelExportButton.isVisible()) { cancelExportButton.setVisible(false); resized(); }
    if(exportSession){(void)exportSession->cancelPreparationAsync();releaseExportSession();}
    pendingExportOptions.component = WavExportComponent::full;
    // Held, so the user actually sees that the cancel landed.
    showStatusText(strings.text("status.exportCancelled"), 4000.0);
    if (uiTickTracePath.isNotEmpty())
        juce::File(uiTickTracePath).appendText("export_queue_cancelled at="
            + juce::String(juce::Time::getMillisecondCounterHiRes(), 2) + "\n");
    repaint();
    if(done)done(false,"Export cancelled",true);
}

void MainComponent::finishExport()
{
    // The inline entry. It is the OLD path, kept only behind
    // HACHI_UI_EXPORT_SINGLE_PATH=0 (and used by the smoke tests that drive a
    // write and assert its file synchronously): it mixes on the message thread
    // and therefore cannot offer a cancel. With the switch at its default this
    // function is not reachable from the tick at all -- beginAsyncExport() is
    // the only export entry.
    if(!exportSession||exportWriting)return;
    if (exportSession->preparationPending()||exportSession->renderProgress())
    {
        // Queued, not failed: if preparation restarted between the tick's check
        // and here, keep the request and let the next tick try again. Waiting
        // here would block the message thread, which is the one thing this path
        // must never do.
        if (uiTickTracePath.isNotEmpty())
            juce::File(uiTickTracePath).appendText("export_deferred_for_preparation at="
                + juce::String(juce::Time::getMillisecondCounterHiRes(), 2) + "\n");
        return;
    }
    const auto syncStartMs = juce::Time::getMillisecondCounterHiRes();
    exportWriting = false;
    exportWaitingForRender = false;
    exportCancelRequested = false;
    pendingExportGeneration = 0;
    exportWaitStartedMs = 0.0;
    exportWaitShownTenths = -1;
    const auto targets = std::exchange(pendingExport, {});
    const auto range = std::exchange(pendingExportRange, juce::Range<double>());
    statusLabel.setText(strings.text("status.exporting"), juce::dontSendNotification);
    repaint();
    // The same loop the writer runs. No cancellation hook and no generation: an
    // ExportWait with a null `cancelled` and generation 0 is exactly the empty
    // ExportWait the old six-argument call passed, so the inline behaviour is
    // unchanged -- it just cannot be a second, differently-behaved export.
    const auto pass = ExportWritePass::run(*exportSession, ExportWritePass::itemsFrom(targets), range,
                                           pendingExportOptions, 0, {}, {}, false, nullptr);
    finishExportOutcome(pass.ok, pass.error, pass.written, pass.cancelled, syncStartMs, "export_sync");
}

void MainComponent::importAudio()
{
    const auto importTrack = selectedTrackIsAccompaniment() ? selectedTrackId : juce::String{};
    chooser = std::make_unique<juce::FileChooser>(strings.text("file.audio"), juce::File{},
                                                   "*.wav;*.flac;*.aif;*.aiff;*.mp3;*.ogg");
    chooser->launchAsync(juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::canSelectMultipleItems,
        [this, importTrack](const juce::FileChooser& selected)
        {
            const auto files = selected.getResults();
            auto startSeconds = audio.position();
            for (const auto& file : files)
                if (const auto duration = audio.probeDuration(file))
                {
                    addAnalysedAudioFile(file, *duration, startSeconds, importTrack);
                    if (importTrack.isNotEmpty()) startSeconds += *duration;
                }
                else
                    showError(strings.text("error.audio") + "\n" + file.getFullPathName());
        });
}

bool MainComponent::preflightMaterialPublication(const juce::File& source,
    const std::vector<SampleRegionSetting>& rows, juce::String& error, const juce::String& audioVariantScope)
{
    if (communityDatasetImportBlocksProjectEdits()) { error = strings.text("csv.wait"); return false; }
    const auto report = project.applySourceSettingsWithReport(source, rows, false, audioVariantScope);
    if (report.rejected) { error = report.diagnostics.joinIntoString("\n"); return false; }
    return true;
}

void MainComponent::materialPublicationCompleted(const juce::File& source,
    const std::vector<SampleRegionSetting>& rows, const juce::String& audioVariantScope)
{
    backend::UtauRenderer::invalidateVoicebankCache();
    const auto report = project.applySourceSettingsWithReport(source, rows, true, audioVariantScope);
    if (report.rejected || report.unresolvedNotes > 0) showError(report.diagnostics.joinIntoString("\n"));
    if (sourceEditActive && sampleSettingsFile == source) loadSampleSettings();
    // The publishing editor is still inside its save callback. Reload views
    // on the next message-loop turn, after its dirty/baseline state settles;
    // replacing that editor's session on this stack risks stale references.
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::MessageManager::callAsync([safe,source]
    {if(safe&&!safe->closingUI)safe->materialSourcesChanged({source.getFullPathName()},false);});
}

void MainComponent::materialSourcesChanged(const juce::StringArray& sourcesOrRoots, bool rebindProject)
{
    backend::UtauRenderer::invalidateVoicebankCache();
    for (const auto& path : sourcesOrRoots)
    {
        const juce::File changed(path);
        if (assetManager != nullptr) assetManager->notifyExternalMaterialChange(changed);
        reloadRegistrationAfterPublication(changed);
        noteOtoWindows.forEachVisible<NativeMaterialWaveformEditor>([&](NativeMaterialWaveformEditor& editor)
        { if (editor.materialSourceAudio() == changed || (changed.isDirectory() && editor.materialSourceAudio().isAChildOf(changed))) editor.notifyExternalSourceChange(); });
        if (!rebindProject) continue;
        // External/other-writer publication: rebind every project owner of this
        // physical source through the single existing authority, per variant.
        const auto data = project.snapshot();
        std::set<std::pair<juce::String, juce::String>> sources; // file, audioId
        for (const auto& track : data.tracks) for (const auto& clip : track.clips)
        {
            const auto visit = [&](const ClipData& owner, const juce::String& part)
            {
                if (!(owner.sourceFile == changed || (changed.isDirectory() && owner.sourceFile.isAChildOf(changed)))) return;
                for (const auto& note : clip.notes) if (note.clipPartId == part && note.materialAudioId.isNotEmpty())
                    sources.insert({ owner.sourceFile.getFullPathName(), note.materialAudioId });
            };
            if (clip.parts.empty()) visit(clip, {}); else for (const auto& part : clip.parts) visit(part, part.id);
        }
        for (const auto& [file, audioId] : sources)
        {
            juce::String error; const juce::File audioFile(file);
            const auto rows = SampleSettings::loadOrDerive(audioFile, data, &error, false, audioId);
            if (error.isNotEmpty() || rows.empty()) continue;
            const auto report = project.applySourceSettingsWithReport(audioFile, rows, true, audioId);
            if (report.rejected) statusLabel.setText(report.diagnostics.joinIntoString("  |  "), juce::dontSendNotification);
        }
    }
    // GUI198 phase3: an open material picker re-indexes after the change (same
    // action/notes/query), so it never offers stale or deleted pronunciations.
    if (materialInputSession && materialInputSession->active.load())
    {
        auto session = materialInputSession; juce::Component::SafePointer<MainComponent> safe(this);
        juce::MessageManager::callAsync([safe, session]
        {
            if (!safe || safe->closingUI || safe->materialInputSession != session || !session->active.load()) return;
            if(!safe->materialViewCurrent(session)){safe->finishMaterialPronunciationInput(false);return;}
            if(session->wheelMode){safe->finishMaterialPronunciationInput(false);return;} // Invalidate silently; the next Alt-wheel rebuilds, never pops up or changes source here.
            const auto query=session->nextNote>0?session->lyrics[0]
                :session->picker?session->picker->queryEditor().getText():session->query;
            safe->showMaterialPronunciationInput(session->action, session->noteId, query,
                session->noteIds.size() > 1 ? session->noteIds : std::vector<juce::String>{},0,
                session->action==MaterialInputAction::replace);
            ++safe->materialPickerRefreshCount;
        });
    }
    pianoRoll.repaint(); timeline.repaint();
}

void MainComponent::revealNoteMaterial(const juce::String& noteId)
{
    const auto data = project.snapshot();
    for (const auto& track : data.tracks) for (const auto& clip : track.clips) for (const auto& note : clip.notes)
    {
        if (note.id != noteId || note.materialAudioId.isEmpty()) continue;
        const ClipData* owner = clip.parts.empty() ? &clip : nullptr;
        for (const auto& part : clip.parts) if (part.id == note.clipPartId) owner = &part;
        if (owner == nullptr || !owner->sourceFile.existsAsFile()) { showError(strings.text("material.revealMissing")); return; }
        if (!assetManagerVisible) setAssetManagerVisible(true);
        dockShowsTrack = false; resized();
        if (assetManager == nullptr || !assetManager->selectMaterialRegistration(owner->sourceFile, note.materialAudioId))
        { showError(strings.text("material.revealNotRegistered") + "\n" + owner->sourceFile.getFullPathName()); return; }
        assetManager->selectPronunciationForReveal(owner->sourceFile, note.materialAudioId, note.materialRegionId);
        highlightMaterialUses(owner->sourceFile, note.materialAudioId, { note.materialRegionId });
        return;
    }
}

void MainComponent::highlightMaterialUses(const juce::File& audio, const juce::String& audioId, const juce::StringArray& regionIds)
{
    std::vector<juce::String> uses;
    const auto data = project.snapshot();
    for (const auto& track : data.tracks) for (const auto& clip : track.clips)
    {
        const auto visit = [&](const ClipData& owner, const juce::String& part)
        {
            if (owner.sourceFile != audio) return;
            for (const auto& note : clip.notes)
                if (note.clipPartId == part && (audioId.isEmpty() || note.materialAudioId == audioId)
                    && (regionIds.isEmpty() || regionIds.contains(note.materialRegionId)))
                    uses.push_back(note.id);
        };
        if (clip.parts.empty()) visit(clip, {}); else for (const auto& part : clip.parts) visit(part, part.id);
    }
    pianoRoll.setMaterialUseHighlight(uses);
    showStatusText(strings.text("material.uses").replace("{count}", juce::String(static_cast<int>(uses.size())))
        + "  " + audio.getFileName(), 8000.0); // held, not overwritten by the render timer
}

void MainComponent::checkExternalManifestChanges(bool rebindProject)
{
    // Cheap stat of registered roots' otto.ini; content is only reread when the
    // timestamp actually moved (another app or a hand edit).
    juce::StringArray changed;
    for (const auto& path : SampleSettings::materialRoots())
    {
        const auto manifest = juce::File(path).getChildFile("otto.ini");
        const auto stamp = manifest.existsAsFile() ? manifest.getLastModificationTime() : juce::Time();
        const auto found = manifestStamps.find(path);
        if (found == manifestStamps.end()) { manifestStamps[path] = stamp; continue; }
        if (found->second != stamp) { found->second = stamp; changed.add(path); }
    }
    if (!changed.isEmpty()) materialSourcesChanged(changed, rebindProject);
}

void MainComponent::openMaterialEditor(const juce::File& source, const juce::File& manifest,
    bool quick, const juce::String& pronunciationId,const juce::String& audioVariantId,juce::Range<double> range)
{
    if (!checkMaterialIdentity(source, manifest, pronunciationId, audioVariantId)) return;
    if (!quick)
    {
        if (!assetManagerVisible) setAssetManagerVisible(true);
        if (assetManager != nullptr) assetManager->editMaterial(source,pronunciationId,audioVariantId,{},MaterialAnnotationSession::EditScope::source,range);
        return;
    }
    const auto key = "material-quick|" + source.getFullPathName()+(audioVariantId.isEmpty()?juce::String{}:"|"+audioVariantId);
    const auto focus=[&](NativeMaterialWaveformEditor& editor){
        if(pronunciationId.isNotEmpty())editor.selectMaterialPronunciation(pronunciationId,false);
        else if(!range.isEmpty())editor.focusMaterialSourceRange(range);
    };
    if(auto* window=noteOtoWindows.findVisible<NativeMaterialWaveformEditor>(key)){
        auto* editor=dynamic_cast<NativeMaterialWaveformEditor*>(window->getContentComponent());
        if(editor&&!editor->hasUnpublishedMaterialEdits())focus(*editor);
        noteOtoWindows.showExisting(key);return;
    }
    juce::String error;const auto scope=std::make_shared<juce::String>(audioVariantId);
    auto editor = NativeMaterialWaveformEditor::forMaterial(source, manifest, strings,
        [safe = juce::Component::SafePointer<MainComponent>(this), source, scope](const auto& rows)
        {
            if (safe != nullptr) safe->materialPublicationCompleted(source, rows, *scope);
            if (safe != nullptr && safe->assetManager) safe->assetManager->refreshMaterialAnnotations(source);
        }, true, &error,audioVariantId);
    if (!editor) { showError(error); return; }
    *scope=editor->materialAudioVariantId(); // authoritative even after delete-all
    editor->setPublicationValidator([safe = juce::Component::SafePointer<MainComponent>(this), source, scope](const auto& rows, juce::String& problem)
    {
        if (safe == nullptr) { problem = "Project window was closed"; return false; }
        return safe->preflightMaterialPublication(source, rows, problem, *scope);
    });
    focus(*editor);
    attachOtoPlayback(*editor);
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = utf8("快速素材标注 — ") + source.getFileName();
    options.dialogBackgroundColour = Palette::panel; options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true; options.resizable = true; options.content.setOwned(editor.release());
    if (auto* window = noteOtoWindows.show(options,key)) window->setResizeLimits(900,700,1800,1200);
}

bool MainComponent::checkMaterialIdentity(const juce::File& source, const juce::File& manifest,
    const juce::String& pronunciationId, const juce::String& audioVariantId)
{
    // Resolve explicit IDs before opening/reusing any editor. Never fall back
    // to a sibling registration just because its physical WAV is the same.
    if(audioVariantId.isEmpty())return true;
    std::vector<SampleRegionSetting> rows;juce::String error;
    if(!OttoMaterialMigration::readAudioAnnotations(source,manifest.getParentDirectory(),UtauMode::classic,rows,error,audioVariantId))
    {showError(error);return false;}
    if(pronunciationId.isNotEmpty()&&std::none_of(rows.begin(),rows.end(),[&](const auto& row){return row.materialRegionId==pronunciationId;}))
    {showError("The requested pronunciation no longer belongs to this annotation variant.");return false;}
    return true;
}

void MainComponent::openSelectedMaterialEditor(bool quick, const juce::String& requestedNote)
{
    resolveSelectedMaterial(requestedNote, [this, quick](const juce::File& source, const juce::File& manifest,
        const juce::String& pronunciationId, const juce::String& audioVariantId,juce::Range<double> range)
    { openMaterialEditor(source, manifest, quick, pronunciationId, audioVariantId,range); });
}

void MainComponent::resolveSelectedMaterial(const juce::String& requestedNote,
    std::function<void(const juce::File&, const juce::File&, const juce::String&, const juce::String&,juce::Range<double>)> then)
{
    const auto wanted = requestedNote.isNotEmpty() ? requestedNote : selectedNoteId;
    const auto serial=++materialSourceOpenSerial,document=project.documentIdentity(),revision=project.revisionNumber();
    const auto data = project.snapshot();
    if(document!=project.documentIdentity()||revision!=project.revisionNumber())return;
    if(wanted.isNotEmpty()){
        int matches=0;
        for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==wanted)++matches;
        if(matches!=1){showError(strings.text("material.selectionStale"));return;}
    }
    for (const auto& track : data.tracks) for (const auto& clip : track.clips)
    {
        const auto found = std::find_if(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.id==wanted;});
        if (found == clip.notes.end() && !(wanted.isEmpty() && clip.id==selectedClipId)) continue;
        if (trackIsDiffSinger(track))
        { showError(keyedText("error.annotationDiffSinger","神经音源没有可标注的源录音；请在素材管理器选择音频。")); return; }
        if (!trackUsesVoicebankSynthesis(track))
        {
            const auto* owner=exactMaterialOwner(clip,found==clip.notes.end()?nullptr:&*found);
            if (!owner || !owner->sourceFile.existsAsFile())
            { showError(keyedText("error.annotationNoSource","请选择一个有明确源录音的音符。")); return; }
            juce::Range<double> range;
            if(found!=clip.notes.end()){
                auto local=*found;
                if(owner!=&clip)local.startSeconds-=owner->startSeconds;
                const auto timing=nativeNoteSourceTiming(local,*owner,nativeClipClock(*owner));
                const auto a=timing.regionStartSeconds,b=timing.regionEndSeconds;
                if(std::isfinite(a)&&std::isfinite(b)&&a>=0&&b>a)range={a,b};
                else if(found->materialRegionId.isEmpty()){showError(strings.text("material.selectionStale"));return;}
            }
            const auto bindingKey="registration.path."+juce::String::toHexString(owner->sourceFile.getFullPathName().hashCode64());
            if(preferences&&trackShowsAllNativeRegions(track)&&(found==clip.notes.end()||(found->materialAudioId.isEmpty()&&found->materialRegionId.isEmpty()))
                &&preferences->containsKey(bindingKey))
            {
                const auto sha=juce::SHA256(owner->sourceFile).toHexString();
                const auto binding=preferences->getValue(bindingKey);
                const auto saved=binding.fromFirstOccurrenceOf(":",false,false);
                if(binding.startsWith(sha+":")&&saved.isNotEmpty())
                {
                    const auto root=preferences->getFile().getSiblingFile("MaterialInbox");
                    const auto copy=root.getChildFile("Audio").getChildFile(sha+owner->sourceFile.getFileExtension().toLowerCase());
                    if(copy.existsAsFile()&&juce::SHA256(copy).toHexString()==sha)
                    {then(copy,root.getChildFile("otto.ini"),{},saved,range);return;}
                }
            }
            then(owner->sourceFile, SampleSettings::annotationFor(owner->sourceFile),
                found != clip.notes.end() ? found->materialRegionId : juce::String(),
                found != clip.notes.end() ? found->materialAudioId : juce::String(),range);
            return;
        }
        if (found == clip.notes.end()) { showError(keyedText("error.annotationNoNote","请选择要编辑素材的音符。")); return; }
        const auto note = *found;
        const auto root = track.voicebankDirectory;
        const auto regions = utauModeUsesRegions(track.utauMode), classes = track.utauMode==UtauMode::mou;
        // Resolve the actual recording in the existing bank service off the UI
        // thread. Never substitute the alphabetically nearest alias.
        ownedAnnotationExecutor()([safe = juce::Component::SafePointer<MainComponent>(this), root, note, regions, classes,mode=track.utauMode,document,revision,serial]
        {
            const auto sample = backend::UtauRenderer::resolveVoiceSample(root,note.label,note.midiNote,100,regions,classes);
            juce::MessageManager::callAsync([safe,root,sample,mode,document,revision,serial]
            {
                if(!safe||safe->closingUI||safe->materialSourceOpenSerial!=serial||safe->project.documentIdentity()!=document
                    ||safe->project.revisionNumber()!=revision)return;
                if (!sample.found) { safe->showError(keyedText("error.annotationSampleMissing","没有找到此发音的源录音。")); return; }
                const auto key="utau-source|"+root.getFullPathName()+"|"+juce::String(int(mode))+"|"+sample.file.getFullPathName()+"|"+sample.resolvedAlias;
                if(safe->noteOtoWindows.showExisting(key))return;
                juce::String error;
                auto editor=OtoWaveformEditorComponent::forVoicebankSample(root,mode,sample,[safe]{if(safe)safe->refreshAfterVoicebankChange();},error);
                if(!editor){safe->showError(error);return;}
                safe->attachOtoPlayback(*editor);
                juce::DialogWindow::LaunchOptions options;
                options.dialogTitle=(mode==UtauMode::mou?utf8("谋•OTO 分区编辑器 — "):mode==UtauMode::jie?utf8("界•OTO 四区编辑器 — "):utf8("OTO 时序编辑器 — "))+sample.file.getFileName()+" · "+sample.resolvedAlias;
                options.dialogBackgroundColour=Palette::panel;options.escapeKeyTriggersCloseButton=true;
                options.useNativeTitleBar=true;options.resizable=true;options.content.setOwned(editor.release());
                if(auto* window=safe->noteOtoWindows.show(options,key))window->setResizeLimits(720,400,1800,1100);
            });
        });
        return;
    }
    showError(keyedText("error.annotationNothingSelected","请先选择需要标注的音频或音符。"));
}

int MainComponent::diagnosticMaterialInventoryBuilds() const
{return materialPickerInventoryCache?materialPickerInventoryCache->builds.load():0;}
std::uint64_t MainComponent::diagnosticMaterialInventoryToken() const
{return materialInputSession?materialInputSession->diagnosticInventoryToken.load():0;}
juce::String MainComponent::diagnosticMaterialPickerQuery() const
{return materialInputSession?materialInputSession->query:juce::String{};}
bool MainComponent::diagnosticMaterialWheelActive() const
{return materialInputSession&&materialInputSession->active.load()&&materialInputSession->wheelMode;}
juce::String MainComponent::diagnosticMaterialCycleSnapshot() const
{
    juce::String text="revision="+juce::String(project.revisionNumber())+" undo="+juce::String(project.canUndo()?1:0)+" redo="+juce::String(project.canRedo()?1:0);
    const auto s=materialInputSession;if(!s)return text+" session=none last={"+materialLastPickerDiagnostic+"}";
    const auto phase=s->diagnosticPhase.load();const auto now=juce::Time::getMillisecondCounterHiRes();
    const auto begin=s->diagnosticIndexStartMs.load(),end=s->diagnosticIndexEndMs.load();
    static const char* phases[]{"created","queued","projecting","indexing","scoping","callback-queued","ready"};
    text+=" serial="+juce::String(s->serial)+" note="+s->noteId+" active="+juce::String(s->active.load()?1:0)
        +" phase="+juce::String(phases[std::clamp(phase,0,6)])+" elapsed_ms="+juce::String(now-s->diagnosticCreatedMs,2)
        +" index_ms="+juce::String(begin>0?(end>0?end:now)-begin:0,2)+" catalog="+juce::String(s->diagnosticCatalogEntries.load())+" candidates="+juce::String(s->diagnosticCandidates.load())+" inventoryToken="+juce::String(juce::int64(s->diagnosticInventoryToken.load()))
        +" inventoryBuilds="+juce::String(diagnosticMaterialInventoryBuilds())+" retargeted="+juce::String(s->diagnosticRetargeted.load()?1:0)
        +" inventory_prepare_ms="+juce::String(s->diagnosticInventoryPrepareMs.load(),3)+" retarget_ms="+juce::String(s->diagnosticRetargetMs.load(),3)
        +" inventory_reuses="+juce::String(materialPickerInventoryCache?materialPickerInventoryCache->reuses.load():0);
    text+=" ready="+juce::String(s->ready?1:0)+" resolving="+juce::String(s->resolving?1:0)+" pendingSteps="+juce::String(s->wheelSteps)+" expectedRevision="+juce::String(s->expectedRevision);
    text+=" popup="+juce::String(materialPronunciationPopup?1:0)+" popupVisible="+juce::String(materialPronunciationPopup&&materialPronunciationPopup->isVisible()?1:0)+" finishReason="+s->diagnosticFinishReason;
    for(const auto& [path,stamp]:s->rootStamps)text+="\nroot="+path+" bytes="+juce::String(stamp.first)+" mtime="+juce::String(stamp.second);
    text+=" rankTotal="+juce::String(juce::int64(s->recommendations.size()));
    for(std::size_t i=0;i<std::min<std::size_t>(s->recommendations.size(),16);++i){const auto& c=s->recommendations[i];text+="\nrank="+juce::String(c.recommendationOrder)+" source="+c.audio.getFileName()+" alias="+c.alias+" audioId="+c.audioId+" rowId="+c.regionId;
        if(c.sourceElasticSeconds&&c.targetElasticSeconds)text+=" V="+juce::String(*c.sourceElasticSeconds,9)+" -> "+juce::String(*c.targetElasticSeconds,9);}
    return text;
}

bool MainComponent::materialViewCurrent(const std::shared_ptr<MaterialInputSession>& s) const
{
    if(!s||closingUI||sourceEditActive||materialInputSession!=s||s->openedDocument!=project.documentIdentity()
        ||selectedTrackId!=s->openedTrack||selectedClipId!=s->openedClip||selectedNoteId!=s->openedNote)return false;
    const auto selected=pianoRoll.selectedNoteIds();
    return std::is_permutation(selected.begin(),selected.end(),s->openedSelection.begin(),s->openedSelection.end());
}

void MainComponent::cycleMaterialSource(const juce::String& id,int steps)
{
    if(closingUI||sourceEditActive)return;
    if(communityDatasetImportBlocksProjectEdits()||projectRegistrationBusy()||importInProgress)
    {showStatusText(strings.text("autoMaterial.busy"),5000);return;}
    const auto revision=project.revisionNumber();const auto data=project.snapshot();if(project.revisionNumber()!=revision)return;
    auto session=materialInputSession;
    const auto fresh=[&]
    {
        if(!materialViewCurrent(session)||!session->wheelMode||session->noteId!=id||!session->active)return false;
        if(session->cycleContextKey!=materialCycleContextKey(data,id)||materialBindingKey(data,id)!=session->bindingKey)return false;
        for(const auto& [path,stamp]:session->rootStamps){const juce::File file(path);if(file.getSize()!=stamp.first||file.getLastModificationTime().toMilliseconds()!=stamp.second)return false;}
        return true;
    };
    if(!fresh())
    {
        // A pending gesture survives DERIVED evidence/cache invalidation, but
        // never an authored revision or a changed exact source binding. Source
        // analysis of another member can finish while Index is working; dropping
        // the queued notches here made a real Alt-wheel appear inert.
        const bool sameIntent=materialViewCurrent(session)&&session->wheelMode&&session->noteId==id&&session->active
            &&session->expectedRevision==revision&&materialBindingKey(data,id)==session->bindingKey;
        const auto pending=std::clamp(steps+(sameIntent?session->wheelSteps:0),-1024,1024);
        if(!pending){finishMaterialPronunciationInput(false,session&&session->wheelMode&&session->wheelSteps?strings.text("autoMaterial.stale"):juce::String{});return;}
        showMaterialPronunciationInput(MaterialInputAction::replace,id,{}, {id},pending);return;
    }
    session->wheelSteps=std::clamp(session->wheelSteps+steps,-1024,1024);
    if(!session->ready||session->resolving||!session->wheelSteps)return;
    if(session->recommendations.empty())
    {
        const auto reason=materialPickerStatusText(session);
        finishMaterialPronunciationInput(false,reason.isNotEmpty()?reason:strings.text("material.noWheelCandidates"));return;
    }
    const NoteData* note=nullptr;juce::File source;
    for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
    {note=&n;source=c.sourceFile;for(const auto& p:c.parts)if(p.id==n.clipPartId)source=p.sourceFile;}
    if(!note){finishMaterialPronunciationInput(false);return;}
    int current=-1;for(std::size_t i=0;i<session->recommendations.size();++i)
    {const auto& c=session->recommendations[i];if(c.audio==source&&c.audioId==note->materialAudioId&&c.regionId==note->materialRegionId){current=int(i);break;}}
    const auto count=int(session->recommendations.size()),delta=std::exchange(session->wheelSteps,0);
    int next=current<0?(delta>0?delta-1:delta):current+delta;next=((next%count)+count)%count;
    const auto candidate=session->recommendations[std::size_t(next)];
    if(current==next)
    {showStatusText(strings.text("Replace material...")+"  "+candidate.alias+"  "+juce::String(next+1)+"/"+juce::String(count),5000);return;}
    session->expectedRevision=revision;session->chosenEntries.clear();session->nextNote=0;
    statusLabel.setText(strings.text("Replace material...")+"  "+candidate.alias+"  "+juce::String(next+1)+"/"+juce::String(count),juce::dontSendNotification);
    chooseMaterialPronunciation(session,candidate);
}

void MainComponent::finishMaterialPronunciationInput(bool accepted,const juce::String& error,MaterialInputCompletion completion)
{
    if(materialInputSession&&materialInputSession->serial==livePickerSerial)
    {
        if(materialInputSession->liveQuery)stopSourcePreview(this);
        livePickerResult=error.isNotEmpty()?"failed":completion==MaterialInputCompletion::sourceCommitted?"committed":"closed";
        livePickerError=error.isNotEmpty()?error:materialInputSession->diagnosticFinishReason;
    }
    // accepted also means merely dismiss/resume the alias UI (e.g. a track
    // interface refresh). Only a changed Model transaction can acknowledge a
    // wheel source operation, retain its cache, and consume an undo step.
    if(materialInputSession&&materialInputSession->wheelMode&&accepted&&error.isEmpty()
        &&completion==MaterialInputCompletion::sourceCommitted&&materialInputSession->ready&&materialInputSession->resolving)
    {
        ++materialCycleCommitCount;
        auto session=materialInputSession;const auto data=project.snapshot();session->expectedRevision=project.revisionNumber();
        session->bindingKey=materialBindingKey(data,session->noteId);session->bindingKeys[session->noteId]=session->bindingKey;
        session->cycleContextKey=materialCycleContextKey(data,session->noteId);session->chosenEntries.clear();session->nextNote=0;session->resolving=false;
        if(materialViewCurrent(session)){
            if(session->wheelSteps){juce::Component::SafePointer<MainComponent> safe(this);juce::MessageManager::callAsync([safe,weak=std::weak_ptr(session)]{
                if(auto current=weak.lock();safe&&current&&current->active&&safe->materialViewCurrent(current))safe->cycleMaterialSource(current->noteId,0);
            });}
            return;
        }
        session->wheelSteps=0;
    }
    const bool quietWheel=materialInputSession&&materialInputSession->wheelMode;
    if(quietWheel&&error.isNotEmpty())showStatusText(I18n::message(error),8000);
    if(materialInputSession)materialLastPickerDiagnostic=diagnosticMaterialCycleSnapshot()+"\nfinished accepted="+juce::String(accepted?1:0)+" error="+error;
    const bool staleView=materialInputSession&&!materialViewCurrent(materialInputSession);
    const auto session=std::exchange(materialInputSession,{});
    if(session){
        session->active=false;++session->previewSerial;
        if(session->picker)stopSourcePreview(session->picker.getComponent());
        if(session->aliasSuspended&&session->openedDocument==project.documentIdentity()){
            if(staleView)pianoRoll.resumeInlineAliasInput(session->aliasNoteId,true);
            else materialAliasResumes.insert(session->aliasNoteId);
        }
    }
    if(materialPronunciationObserved){materialPronunciationObserved->removeComponentListener(this);materialPronunciationObserved=nullptr;}
    if(auto* popup=materialPronunciationPopup.getComponent()){materialPronunciationPopup=nullptr;popup->setVisible(false);popup->dismiss();}
    materialPronunciationPopup=nullptr;
    const auto serial=materialInputSerial;juce::Component::SafePointer<MainComponent> safe(this);
    const auto resume=[safe,serial,accepted,document=project.documentIdentity(),track=selectedTrackId,clip=selectedClipId,note=selectedNoteId,selection=pianoRoll.selectedNoteIds()]
    {
        if(!safe||safe->closingUI||safe->materialInputSerial!=serial||safe->materialInputSession)return;
        auto ids=std::exchange(safe->materialAliasResumes,{});
        if(safe->project.documentIdentity()!=document)return;
        const bool discard=accepted||safe->sourceEditActive||safe->selectedTrackId!=track||safe->selectedClipId!=clip
            ||safe->selectedNoteId!=note||safe->pianoRoll.selectedNoteIds()!=selection;
        for(const auto& id:ids)safe->pianoRoll.resumeInlineAliasInput(id,discard);
    };
    if(error.isNotEmpty()&&!closingUI&&!quietWheel&&!(session&&session->liveQuery))
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,strings.text("app.title"),error,{},this,
            juce::ModalCallbackFunction::create([resume](int){resume();}));
    else if(!closingUI)juce::MessageManager::callAsync(resume); // after callout's modal-dismiss message
}
void MainComponent::dismissMaterialPronunciationInput(){finishMaterialPronunciationInput(false);}
void MainComponent::componentVisibilityChanged(juce::Component& component)
{if(&component==materialPronunciationObserved&&!component.isVisible()){if(materialInputSession)materialInputSession->diagnosticFinishReason="popup-hidden";finishMaterialPronunciationInput(false);}}
void MainComponent::componentBeingDeleted(juce::Component& component)
{if(&component==materialPronunciationObserved){if(materialInputSession)materialInputSession->diagnosticFinishReason="popup-deleted";materialPronunciationObserved=nullptr;materialPronunciationPopup=nullptr;finishMaterialPronunciationInput(false);}}

#include "MainMaterialSourcePicker.inc"

void MainComponent::importMaterialPronunciations(const juce::File& file, const juce::File& manifest,
    const juce::StringArray& regionIds, double startSeconds, const juce::String& trackId,
    const juce::String& chosenAlias,const juce::String& audioVariantId,bool allowUnannotatedAudio)
{
    if(closingUI||communityDatasetImportBlocksProjectEdits())return;
    const auto expectedRevision=project.revisionNumber();
    const auto expectedDocument=project.documentIdentity();
    statusLabel.setText(strings.text("status.loading") + "  " + file.getFileName(), juce::dontSendNotification);
    // Reading a folder's annotations parses the whole manifest. On the message
    // thread that stalls the UI for seconds on a large library, so the read runs
    // on the owned worker and the Model commit happens back on the message thread.
    const auto root = manifest.getParentDirectory();
    const auto wanted = regionIds;
    const auto alias = chosenAlias;
    const auto variant = audioVariantId;
    const auto start = startSeconds;
    const auto targetTrack = trackId;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto executor = ownedAnnotationExecutor();
    executor([safe,file,root,wanted,alias,variant,start,targetTrack,expectedRevision,expectedDocument,allowUnannotatedAudio,
              model=&project,cancel=nativeImportCancel]
    {
        if(cancel->load()||model->documentIdentity()!=expectedDocument||model->revisionNumber()!=expectedRevision)return;
        std::vector<SampleRegionSetting> rows;juce::String error;std::optional<double> duration;
        const bool read=OttoMaterialMigration::readAudioAnnotations(file,root,UtauMode::classic,rows,error,variant);
        if(!read&&error.isEmpty())error="Material annotations cannot be read";
        if(read&&variant.isNotEmpty()&&std::any_of(rows.begin(),rows.end(),[&](const auto& row){return row.materialAudioId!=variant;}))
            error="The requested annotation variant no longer matches this recording.";
        std::vector<juce::String> selected;
        if(wanted.isEmpty())for(const auto& row:rows)selected.push_back(row.materialRegionId);
        else for(const auto& id:wanted)selected.push_back(id);
        if(read&&rows.empty()&&allowUnannotatedAudio&&wanted.isEmpty()&&error.isEmpty())
        {
            juce::AudioFormatManager formats;formats.registerBasicFormats();
            if(auto reader=std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(file)))
                if(reader->sampleRate>0)duration=double(reader->lengthInSamples)/reader->sampleRate;
            if(!duration)error="Cannot read audio: "+file.getFullPathName();
        }
        else if(read&&selected.empty()&&error.isEmpty())error="This recording has no annotated pronunciations";
        if(cancel->load())return;
        // Worker never dereferences Main/SafePointer, including failure paths.
        juce::MessageManager::callAsync([safe,file,rows=std::move(rows),selected=std::move(selected),
                                         start,targetTrack,alias,error,duration,expectedRevision,expectedDocument]
        {
            if(!safe||safe->closingUI||safe->communityDatasetImportBlocksProjectEdits())return;
            if(safe->project.documentIdentity()!=expectedDocument||safe->project.revisionNumber()!=expectedRevision)return;
            if(error.isNotEmpty()){safe->showError(error);return;}
            if(duration)
            {
                juce::String target;
                for(const auto& t:safe->project.snapshot().tracks)if(t.id==targetTrack&&trackAcceptsNativeAudio(t))target=t.id;
                const auto added=safe->addAnalysedAudioFile(file,*duration,start,target);
                if(added.isNotEmpty()){safe->pianoRoll.clearNoteSelection();safe->selectedNoteId.clear();safe->focusClip(added);}return;
            }
            juce::String commitError;
            const auto clipId = safe->project.addMaterialPronunciations(file, rows, selected, start,
                                                                      targetTrack, commitError, alias);
            if (clipId.isEmpty()) { safe->showError(commitError); return; }
            safe->scheduleAnalysis(file, clipId);
            safe->pianoRoll.clearNoteSelection();safe->selectedNoteId.clear();
            safe->focusClip(clipId);
        });
    });
}

void MainComponent::importAssetAudio(const juce::File& file, const juce::File& root, int otoKind,
                                    double startSeconds, const juce::String& trackId,
                                    juce::Point<int> menuScreenPosition,const juce::String& audioVariantId)
{
    juce::ignoreUnused(otoKind, menuScreenPosition); // No GUI read/not-read policy remains.
    // One annotation read, including legacy OTO, and raw header probing on the
    // same owned executor. The UI does not parse first and then parse again.
    importMaterialPronunciations(file,root.getChildFile("otto.ini"),{},startSeconds,trackId,{},audioVariantId,true);
}

juce::String MainComponent::addAnalysedAudioFile(const juce::File& file, double durationSeconds,
                                         double startSeconds,
                                         const juce::String& targetTrackId,
                                         const VoicebankOtoEntry* oto, UtauMode otoMode)
{
    // File/Open and ordinary external audio drops are raw recordings. Explicit
    // asset/pronunciation/OTO actions above remain the opt-in annotation path.
    const auto clipId = project.addAudioFile(file, durationSeconds, startSeconds, targetTrackId, oto, otoMode,oto!=nullptr);
    if (clipId.isEmpty()) return {};
    const auto data = project.snapshot();
    for (const auto& track : data.tracks)
        if (track.accompaniment && std::any_of(track.clips.begin(), track.clips.end(),
            [&](const auto& clip) { return clip.id == clipId; }))
        {
            focusClip(clipId);
            return clipId;
        }
    scheduleAnalysis(file, clipId);
    return clipId;
}

bool MainComponent::originalSourceAnalysisPending(const juce::String& clipId,const juce::File& file) const
{
    for(const auto& [key,task]:nativeAnalysisTasks)if(task->file==file&&!task->cancelled&&task->document==project.documentIdentity())
        for(const auto& recipient:task->recipients)if(recipient.clipId==clipId&&!recipient.ticket)return true;
    return false;
}
void MainComponent::linkCopiedAnalysis(const std::map<juce::String,juce::String>& ids)
{
    if(nativeAnalysisTasks.empty()||ids.empty())return;
    const auto document=project.documentIdentity();
    for(const auto& [key,task]:nativeAnalysisTasks){
        if(task->cancelled||task->document!=document)continue;
        const juce::ScopedLock guard(task->recipientLock);
        const auto count=task->recipients.size();
        for(size_t i=0;i<count;++i){
            const auto& r=task->recipients[i];const auto mapped=ids.find(r.clipId);
            if(r.ticket||r.clipId.isEmpty()||mapped==ids.end())continue;
            if(std::any_of(task->recipients.begin(),task->recipients.end(),[&](const auto& x){return x.clipId==mapped->second;}))continue;
            auto extra=r;extra.clipId=mapped->second;extra.importedClip.id=extra.clipId;
            std::erase_if(extra.importedClip.notes,[&](auto& n){
                const auto it=ids.find(n.id);if(it==ids.end())return true;n.id=it->second;return false;
            });
            if(!r.importedClip.notes.empty()&&extra.importedClip.notes.empty())continue;
            task->recipients.push_back(std::move(extra));
        }
    }
}

void MainComponent::deliverCopiedAnalysis(const std::shared_ptr<NativeAnalysisTask>& task,size_t processed,
    std::shared_ptr<const std::vector<NoteData>> notes,std::function<void(bool,bool)> done,bool applied)
{
    // Only the message thread appends recipients. Freeze a batch before handing
    // it off; leave the task registered until an acknowledgement finds no tail.
    const auto active=nativeAnalysisTasks.find(task->key);
    if(active==nativeAnalysisTasks.end()||active->second!=task)return;
    const bool current=!closingUI&&!task->cancelled&&project.documentIdentity()==task->document;
    const auto end=task->recipients.size();
    if(!current||!notes||processed>=end){
        nativeAnalysisTasks.erase(active);pendingNativeAnalyses=std::max(0,pendingNativeAnalyses-1);
        done(current&&bool(notes),applied);return;
    }
    std::vector<NativeAnalysisTask::Recipient> batch(task->recipients.begin()+processed,task->recipients.end());
    auto* target=&project;juce::Component::SafePointer<MainComponent> safe(this);
    ownedAnnotationExecutor()([safe,target,task,end,batch=std::move(batch),notes,done=std::move(done),applied]()mutable{
        const auto valid=[&]{return !task->cancelled&&target->documentIdentity()==task->document;};
        const bool unchanged=valid()&&task->file.existsAsFile()&&juce::SHA256(task->file).toHexString()==task->fingerprint;
        if(unchanged)for(const auto& r:batch){
            if(!valid())break;
            if(!r.ticket&&r.clipId.isNotEmpty())applied|=target->setClipAudioAnalysis(r.clipId,*notes,r.importedClip,task->document);
        }
        juce::MessageManager::callAsync([safe,task,end,notes,unchanged,done=std::move(done),applied]()mutable{
            if(safe)safe->deliverCopiedAnalysis(task,end,unchanged?notes:nullptr,std::move(done),applied);
        });
    });
}

void MainComponent::scheduleNativeTrimSourceAnalysis(const ProjectData& data)
{
    if(closingUI)return;
    if(materialInputSession&&materialInputSession->action==MaterialInputAction::replace&&!materialInputSession->resolving
        &&materialBindingKey(data,materialInputSession->noteId)!=materialInputSession->bindingKey)
        finishMaterialPronunciationInput(false);
    // The owned manual writer posts a change before its UI acknowledgement.
    // It supplies selected-only cached facts/tickets; do not race its cache hit
    // with an automatic NN request or cancel its successful source binding.
    if(materialInputSession&&materialInputSession->resolving&&materialInputSession->recommendationIndex&&materialInputSession->recommendationIndex->pitchDurationOnly)return;
    std::map<juce::String,ProjectModel::MaterialSourceBindingTicket> pending;
    std::set<juce::String> live;const auto document=project.documentIdentity();
    for(const auto& ticket:project.pendingMaterialSourceAnalyses())
    {
        const auto key=nativeAnalysisEpisodeKey(ticket.sourceFile,document,ticket.sourceFingerprint);live.insert(key);pending.emplace(key,ticket);
    }
    const auto registeredBatch=makeRegisteredAnalysisBatch(); // cheap config snapshot; model SHA is worker-once
    for(const auto& [key,ticket]:pending)
    {
        scheduleAnalysis(ticket.sourceFile,{},ticket,false,registeredBatch);
    }
    std::map<juce::String,juce::File> files;
    for(const auto& track:data.tracks)if(trackShowsAllNativeRegions(track))
        for(const auto& clip:track.clips)
        {
            // A split changes placement IDs, not the full-file detector job.
            // Rediscover surviving placements on edits, undo/redo and reopen.
            if(clip.needsNativeSegmentation() && clip.sourceFile.existsAsFile())
            {
                live.insert(nativeAnalysisEpisodeKey(clip.sourceFile,document));
                scheduleAnalysis(clip.sourceFile,clip.id,std::nullopt,false,registeredBatch,true);
                continue;
            }
            for(const auto* source:clipSourceRegions(clip))
                if((source->nativeSourcePitchPending||splicePitchMissing(*source))&&!source->materialSourceAnalysisPending&&source->sourceFile.existsAsFile())
                    files[source->sourceFile.getFullPathName()]=source->sourceFile;
        }
    for(const auto& [path,file]:files)
    {
        live.insert(nativeAnalysisEpisodeKey(file,document));scheduleAnalysis(file,{},std::nullopt,false,registeredBatch);
    }
    // Undo removes the pending episode. A later redo may retry or use the model
    // hash cache; there is never a permanent path+mtime attempted blacklist.
    std::erase_if(nativeAnalysisFailures,[&](const auto& p){return !live.count(p.first)
        &&std::none_of(nativeAnalysisTasks.begin(),nativeAnalysisTasks.end(),[&](const auto& t){return t.second->failureKey==p.first;});});
}

void MainComponent::scheduleAnalysis(const juce::File& file,const juce::String& clipId,
    std::optional<ProjectModel::MaterialSourceBindingTicket> ticket,bool explicitRetry,
    std::shared_ptr<RegisteredAnalysisBatch> registeredBatch,bool resumeSegmentation)
{
    if(closingUI)return;
    const auto document=project.documentIdentity();
    const auto episode=nativeAnalysisEpisodeKey(file,document,ticket?ticket->sourceFingerprint:juce::String{});
    NativeAnalysisTask::Recipient recipient;recipient.clipId=clipId;recipient.ticket=ticket;
    // Exact tickets already identify the owner. Do not deep-copy the whole
    // project per ticket merely to capture a clip snapshot that is never used.
    if(resumeSegmentation)
    {
        // The caller already inspected this snapshot. The model validates the
        // live owner and maps the result with its current clock under the lock.
        recipient.importedClip.id=clipId;
        recipient.importedClip.sourceFile=file;
        recipient.importedClip.nativeSegmentationPending=true;
    }
    else if(clipId.isNotEmpty()&&!ticket)
    {
        bool found=false;const auto data=project.snapshot();
        for(const auto& t:data.tracks)for(const auto& c:t.clips)if(c.id==clipId)
        {if(t.accompaniment)return;recipient.importedClip=c;found=true;}
        if(!found)return;
    }
    if(explicitRetry){nativeAnalysisFailures.erase(episode);nativeAnalysisRetryScheduled.erase(episode);}
    for(const auto& [key,existing]:nativeAnalysisTasks)
    {
        if(existing->file!=file||existing->document!=document||existing->failureKey!=episode||existing->cancelled)continue;
        const juce::ScopedLock guard(existing->recipientLock);
        // A raw job retains its notes until deliverCopiedAnalysis drains
        // the last batch. A pitch-cache-only job has no segmentation to give.
        if(!existing->accepting && !(resumeSegmentation && std::any_of(existing->recipients.begin(),existing->recipients.end(),
            [](const auto& r){return r.importedClip.nativeSegmentationPending;})))continue;
        const bool duplicate=std::any_of(existing->recipients.begin(),existing->recipients.end(),[&](const auto& r)
        {return r.clipId==clipId&&bool(r.ticket)==bool(ticket)&&(!ticket||r.ticket->sourcePartId==ticket->sourcePartId);});
        if(!duplicate)existing->recipients.push_back(std::move(recipient));return;
    }
    if(nativeAnalysisRetryScheduled.count(episode)||nativeAnalysisFailures[episode]>=3)return;
    auto task=std::make_shared<NativeAnalysisTask>();task->file=file;task->document=document;task->failureKey=episode;
    task->key=episode+"#"+juce::String(static_cast<juce::int64>(++nativeAnalysisSerial));
    task->recipients.push_back(std::move(recipient));nativeAnalysisTasks[task->key]=task;
    juce::Component::SafePointer<MainComponent> safe(this);auto* model=&project;
    if(!registeredBatch)registeredBatch=makeRegisteredAnalysisBatch();
    const auto config=registeredBatch->config;
    ++pendingNativeAnalyses;nativeAnalysisProgress=0;nativeAnalysisName=file.getFileName();
    statusLabel.setText(strings.text("status.analyzing")+"  "+file.getFileName(),juce::dontSendNotification);
    const auto executor=ownedAnnotationExecutor();
    // Main drains this SAME executor before destroying ProjectModel. No worker
    // dereferences Main/SafePointer or mutable UI state; Model owns each CAS.
    executor([safe,task,config,registeredBatch,model,firstTicket=ticket,trimOnly=!ticket&&clipId.isEmpty()]
    {
        const auto started=juce::Time::getMillisecondCounterHiRes();
        const auto cancelled=[&]{return task->cancelled.load()||model->documentIdentity()!=task->document;};
        juce::String error,attachError,registeredCacheError;backend::AnalysisResult result;
        bool applied=false,cached=false,unchanged=false,registeredCacheHit=false,registeredCachePresent=false;
        std::uint64_t cacheRevision=0;unsigned analysisCalls=0;
        if(!cancelled()&&task->file.existsAsFile())task->fingerprint=juce::SHA256(task->file).toHexString();
        if(task->fingerprint.isEmpty()||(firstTicket&&task->fingerprint!=firstTicket->sourceFingerprint))
            error="Source changed before acoustic analysis started";
        else if(!cancelled())
        {
            const auto manifest=OttoMaterialIO::findManifest(task->file);
            if(manifest.existsAsFile())
            {
                juce::String lookupError;const auto document=OttoMaterialIO::sharedDocument(manifest,lookupError);
                if(document)
                {
                    for(const auto& audio:document->audio)
                        if(manifest.getParentDirectory().getChildFile(audio.relativePath)==task->file&&!audio.analysisCache.isEmpty())registeredCachePresent=true;
                    if(registeredCachePresent)
                    {
                        std::call_once(registeredBatch->signatureOnce,[&]
                        {
                            const auto status=backend::AnalysisService::status(config);
                            registeredBatch->currentModelsAvailable=status.gameModelReady&&status.fcpeModelReady&&status.onnxRuntimeReady;
                            if(registeredBatch->currentModelsAvailable)
                                registeredBatch->signature=MaterialSourceAnalysisCache::signature(config,registeredBatch->signatureError);
                        });
                        if(!registeredBatch->currentModelsAvailable||registeredBatch->signature.isNotEmpty())
                        {
                            const juce::ScopedLock guard(registeredBatch->lookupLock);
                            auto& lookup=registeredBatch->lookups[manifest.getFullPathName()];
                            if(lookup.document!=document)
                            {lookup.document=document;lookup.session=std::make_unique<MaterialSourceAnalysisCache::LookupSession>(*document);}
                            registeredCacheHit=lookup.session->lookup(manifest,task->file,task->fingerprint,
                                registeredBatch->signature,result,registeredCacheError);
                        }
                        else registeredCacheError=registeredBatch->signatureError;
                        if(registeredCacheHit&&result.status.gameModel!=config.gameModel)
                        {registeredCacheHit=false;result={};registeredCacheError="Registered analysis belongs to another GAME variant";}
                        cached=registeredCacheHit;
                    }
                }
                else{registeredCachePresent=true;registeredCacheError=lookupError;}
            }
            // A registered model/epoch mismatch must NOT be bypassed by the old
            // content-only in-memory cache. Legacy unregistered sources keep it.
            if(!cancelled()&&!registeredCachePresent&&firstTicket)
            {
                cacheRevision=model->revisionNumber();
                applied=model->completeMaterialSourceAnalysis(*firstTicket,{},attachError,task->document);
                cached=attachError.isEmpty();
            }
            else if(!registeredCachePresent&&trimOnly&&!cancelled()){
                cacheRevision=model->revisionNumber();
                cached=applied=model->restorePendingTrimAnalysis(task->file,task->fingerprint,task->document);
            }
        }
        bool needsNotes=false;
        {const juce::ScopedLock guard(task->recipientLock);for(const auto& r:task->recipients)needsNotes|=!r.ticket&&r.clipId.isNotEmpty();
            if(cached&&!needsNotes)task->accepting=false;} // raw recipients arriving later get their own semantic analysis
        if(error.isEmpty()&&!cancelled()&&!registeredCacheHit&&(!cached||needsNotes))
        {
            ++analysisCalls;
            result=backend::AnalysisService::analyse(task->file,config,error,[safe,task](double value)
            {
                juce::MessageManager::callAsync([safe,task,value]
                {
                    if(!safe||safe->closingUI||task->cancelled||safe->importInProgress||safe->project.documentIdentity()!=task->document)return;
                    const auto live=safe->nativeAnalysisTasks.find(task->key);
                    if(live==safe->nativeAnalysisTasks.end()||live->second!=task)return;
                    safe->nativeAnalysisName=task->file.getFileName();safe->nativeAnalysisProgress=value;
                });
            });
        }
        std::vector<NativeAnalysisTask::Recipient> recipients;
        {const juce::ScopedLock guard(task->recipientLock);task->accepting=false;recipients=task->recipients;}
        if(!cancelled()&&error.isEmpty())
            unchanged=task->file.existsAsFile()&&juce::SHA256(task->file).toHexString()==task->fingerprint;
        if(!unchanged&&!cancelled()){error="Source changed during acoustic analysis";result.notes.clear();result.sourcePitchNotes.clear();}
        const bool factsReady=!result.notes.empty()||!result.sourcePitchNotes.empty();
        if(unchanged&&!cancelled()&&cached&&!factsReady&&(!applied||model->revisionNumber()!=cacheRevision))
        {
            if(trimOnly)applied|=model->restorePendingTrimAnalysis(task->file,task->fingerprint,task->document);
            for(const auto& r:recipients)if(!cancelled()&&r.ticket&&r.ticket->sourceFingerprint==task->fingerprint)
            {applied|=model->completeMaterialSourceAnalysis(*r.ticket,{},attachError,task->document);break;}
        }
        if(unchanged&&!cancelled()&&factsReady)
        {
            // completeMaterialSourceAnalysis attaches matching CURRENT owners
            // for the whole file. One exact ticket is sufficient, not N hashes
            // and N identical whole-project mappings for N score notes.
            bool exactDone=false;
            for(const auto& r:recipients)
            {
                if(cancelled())break;
                if(r.ticket&&!exactDone&&r.ticket->sourceFingerprint==task->fingerprint)
                {applied|=model->completeMaterialSourceAnalysis(*r.ticket,result.sourcePitchNotes.empty()?result.notes:result.sourcePitchNotes,attachError,task->document);exactDone=true;}
                else if(!r.ticket&&r.clipId.isNotEmpty()&&!result.notes.empty())
                    applied|=model->setClipAudioAnalysis(r.clipId,result.notes,r.importedClip,task->document);
            }
            // Exact completion already maps ordinary trims of this file too;
            // do not emit a second identical full audio/view sync afterwards.
            if(!cancelled()&&!exactDone)applied|=model->setNativeTrimSourceAnalysis(task->file,result.sourcePitchNotes.empty()?result.notes:result.sourcePitchNotes,task->fingerprint,task->document);
        }
        const auto elapsed=juce::Time::getMillisecondCounterHiRes()-started;
        juce::MessageManager::callAsync([safe,task,result=std::move(result),processed=recipients.size(),error,attachError,applied,cached,registeredCacheHit,registeredCacheError,unchanged,elapsed,analysisCalls]()mutable
        {
            if(!safe||safe->closingUI)return;
            const auto active=safe->nativeAnalysisTasks.find(task->key);
            if(active==safe->nativeAnalysisTasks.end()||active->second!=task)return;
            const auto detectedCount=result.notes.size();
            const auto notes=unchanged&&detectedCount?std::make_shared<const std::vector<NoteData>>(std::move(result.notes)):nullptr;
            safe->deliverCopiedAnalysis(task,processed,notes,[safe,task,result=std::move(result),detectedCount,error,attachError,applied,cached,registeredCacheHit,registeredCacheError,unchanged,elapsed,analysisCalls](bool delivered,bool extra)mutable{
            if(!safe||safe->closingUI||task->cancelled||safe->project.documentIdentity()!=task->document)return;
            if(unchanged&&detectedCount&&!delivered){unchanged=false;error="Source changed during copied clip delivery";}
            applied|=extra;
            safe->lastNativeAnalysisTrace="file="+task->file.getFullPathName()+"\nsha="+task->fingerprint
                +"\nactive="+result.status.activeBackend+"\nrequested="+result.status.requestedBackend
                +"\ngame="+result.status.gameModelDirectory.getFullPathName()+"\nfcpe="+result.status.fcpeModelPath.getFullPathName()
                +"\ninference="+(analysisCalls?result.status.activeInference:juce::String("not-run"))
                +"\nanalysis_calls="+juce::String(analysisCalls)+"\nwarning="+result.warning+"\nerror="+error
                +"\nnotes="+juce::String(static_cast<int>(detectedCount))+"\nfull_file_source_notes="+juce::String(static_cast<int>(result.sourcePitchNotes.size()))
                +"\nfull_file_voiced_points="+juce::String(static_cast<juce::int64>(result.sourcePitchVoicedPoints))+"\nsource_unchanged="+juce::String(unchanged?1:0)
                +"\ncache_hit="+juce::String(cached?1:0)+"\nregistered_analysis_cache_hit="+juce::String(registeredCacheHit?1:0)
                +"\nregistered_analysis_cache_error="+registeredCacheError+"\nowned_worker_ms="+juce::String(elapsed,3);
            const bool needsSegments=std::any_of(task->recipients.begin(),task->recipients.end(),
                [](const auto& r){return r.importedClip.nativeSegmentationPending;});
            if(unchanged&&(detectedCount||(!needsSegments&&(!result.sourcePitchNotes.empty()||cached))))
                safe->nativeAnalysisFailures.erase(task->failureKey);
            else
            {
                const auto attempt=++safe->nativeAnalysisFailures[task->failureKey];
                if(attempt<3&&safe->nativeAnalysisRetryScheduled.insert(task->failureKey).second)
                    juce::Timer::callAfterDelay(2000*attempt,[safe,key=task->failureKey,document=task->document]
                    {if(safe&&!safe->closingUI)
                        {safe->nativeAnalysisRetryScheduled.erase(key);if(safe->project.documentIdentity()==document)safe->scheduleNativeTrimSourceAnalysis(safe->project.snapshot());}});
            }
            // Record the backend that ACTUALLY ran, independently of whether this
            // particular completion changed the score. Reporting it only on the
            // applied path left the field empty after a real GAME+FCPE pass that
            // arrived while the binding was already measured.
            if(analysisCalls>0&&result.status.activeBackend.isNotEmpty())
            {
                safe->lastNativeAnalysisBackend=backend::AnalysisService::backendText(result.status);
                safe->nativeAnalysisProgress=1;
            }
            if(applied&&unchanged)
            {
                if(safe->lastNativeAnalysisBackend.isEmpty())
                    safe->lastNativeAnalysisBackend=cached&&!detectedCount?juce::String("source-pitch-cache"):backend::AnalysisService::backendText(result.status);
                safe->nativeAnalysisProgress=1;
                safe->statusLabel.setText(safe->strings.text("status.analysisComplete")+utf8(" · ")+safe->lastNativeAnalysisBackend,juce::dontSendNotification);
                safe->refreshUntouchedRegistration(task->file);
            }
            else if(error.isNotEmpty()||attachError.isNotEmpty())safe->statusLabel.setText(safe->strings.text("status.analysisSkipped"),juce::dontSendNotification);
            });
        });
    });
}
void MainComponent::importMelodyne()
{
    if (!backend::MelodyneProvider::nativeImportAvailable()
        && !backend::MelodyneProvider::experimentalSelfImportEnabled())
    {
        showError(backend::MelodyneProvider::statusText()
            + "\n当前 Melodyne 导入路径尚未启用。请使用受支持的 Melodyne 宿主接口。 ");
        return;
    }
    chooser = std::make_unique<juce::FileChooser>(strings.text("file.melodyne"), juce::File{}, "*.mpd");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& selected)
        {
            const auto file = selected.getResult();
            if (file == juce::File{}) return;
            loadMelodyneFile(file);
        });
}

void MainComponent::exportUst()
{
    const auto trackId=selectedTrackId;const auto data=project.snapshot();juce::String name;
    for(const auto& track:data.tracks)if(track.id==trackId&&track.compose)name=track.name;
    if(name.isEmpty()){showError(keyedText("error.noTrackToExportUst","请选择一个音符轨道导出 UST。"));return;}
    auto* dialog=new juce::AlertWindow(utf8("导出当前轨道 UST"),name+utf8("\n保持原编码时，未修改的导入字段按原文写回。"),juce::MessageBoxIconType::NoIcon);
    dialog->addComboBox("encoding",{utf8("保持原编码（新轨道为 UTF-8）"),"UTF-8","Shift-JIS","GBK","Big5","GB18030"},utf8("文件编码"));
    dialog->addButton(utf8("选择保存位置"),1);dialog->addButton(strings.text("dialog.cancel"),0);
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,dialog,trackId,name](int result)
    {
        const int pages[]{0,65001,932,936,950,54936};const auto cp=pages[juce::jlimit(0,5,dialog->getComboBoxComponent("encoding")->getSelectedItemIndex())];delete dialog;
        if(result!=1||safe==nullptr)return;
        safe->chooser=std::make_unique<juce::FileChooser>(utf8("导出 UST"),exportStartFile(safe->lastExportDirectory,name).withFileExtension("ust"),"*.ust");
        safe->chooser->launchAsync(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::warnAboutOverwriting,[safe,trackId,cp](const juce::FileChooser& selected)
        {
            if(safe==nullptr)return;auto file=selected.getResult();if(file==juce::File{})return;file=file.withFileExtension("ust");
            juce::String error;juce::StringArray warnings;if(!safe->project.exportUst(file,trackId,error,warnings,cp)){safe->showError(error);return;}
            safe->rememberExportDirectory(file.getParentDirectory());safe->statusLabel.setText(utf8("已导出 UST：")+file.getFileName(),juce::dontSendNotification);
            if(!warnings.isEmpty())juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,utf8("UST 导出说明"),warnings.joinIntoString("\n"));
        });
    }),false);
}

void MainComponent::exportMidi()
{
    // Freeze the score and selected identity before either asynchronous dialog.
    // Changing documents while choosing a filename cannot export another song.
    const auto data = std::make_shared<const ProjectData>(project.snapshot());
    juce::String currentTrack, currentName;
    for (const auto& track : data->tracks)
        if (track.id == selectedTrackId) { currentTrack = track.id; currentName = track.name; break; }
    const auto text = [this](const char*, const char* en) { return strings.text(en); };
    auto* dialog = new juce::AlertWindow(strings.text("file.exportMidi"),
        currentTrack.isEmpty() ? text("未选择轨道，默认导出整个工程。", "No current track; export defaults to the whole project.")
                               : currentName,
        juce::MessageBoxIconType::NoIcon);
    auto dialogLook = std::make_shared<HachiLookAndFeel>();
    dialog->setLookAndFeel(dialogLook.get());
    dialog->addComboBox("scope", { text("当前轨道", "Current track"), text("整个工程", "Whole project") },
                        text("导出范围", "Export scope"));
    auto* scope = dialog->getComboBoxComponent("scope");
    scope->setItemEnabled(1, currentTrack.isNotEmpty());
    scope->setSelectedId(currentTrack.isEmpty() ? 2 : 1, juce::dontSendNotification);
    // AlertWindow does not own custom components. The modal callback holds this
    // checkbox until the dialog has been deleted, including cancellation.
    auto includeMuted = std::make_shared<juce::ToggleButton>(text("包含静音轨道和片段", "Include muted tracks and clips"));
    includeMuted->setName({}); // AlertWindow otherwise repeats the checkbox text as an extra label.
    includeMuted->setSize(330, 25);
    dialog->addCustomComponent(includeMuted.get());
    dialog->addButton(text("选择保存位置", "Choose save location"), 1);
    dialog->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe, dialog, dialogLook, includeMuted, data, currentTrack, currentName](int result)
        {
            const bool currentOnly = dialog->getComboBoxComponent("scope")->getSelectedId() == 1;
            const bool muted = includeMuted->getToggleState();
            delete dialog;
            if (result != 1 || safe == nullptr) return;
            const auto trackId = currentOnly ? currentTrack : juce::String{};
            if (currentOnly && trackId.isEmpty()) return;
            const auto name = currentOnly && currentName.isNotEmpty() ? currentName : data->name;
            safe->chooser = std::make_unique<juce::FileChooser>(safe->strings.text("file.exportMidi"),
                exportStartFile(safe->lastExportDirectory, name), "*.mid");
            safe->chooser->launchAsync(juce::FileBrowserComponent::saveMode
                                          | juce::FileBrowserComponent::warnAboutOverwriting,
                [safe, data, trackId, muted](const juce::FileChooser& selected)
                {
                    if (safe == nullptr) return;
                    auto file = selected.getResult();
                    if (file == juce::File{}) return;
                    if (!file.hasFileExtension("mid;midi")) file = file.withFileExtension("mid");
                    juce::String error;
                    if (!ProjectModel::writeMidiFile(*data, file, error, trackId, muted))
                    {
                        safe->showError(safe->strings.text("error.exportMidi") + "\n" + error);
                        return;
                    }
                    safe->rememberExportDirectory(file.getParentDirectory());
                    safe->statusLabel.setText(safe->strings.text("status.midiExported") + "  " + file.getFileName(),
                                              juce::dontSendNotification);
                });
        }), false);
}

void MainComponent::importMidi()
{
    chooser = std::make_unique<juce::FileChooser>(strings.text("file.midi"), juce::File{}, "*.mid;*.midi");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& selected)
        {
            const auto file = selected.getResult();
            if (file == juce::File{}) return;
            addMidiTrackFrom(file, -1);
        });
}

void MainComponent::importUst()
{
    chooser = std::make_unique<juce::FileChooser>(strings.text("file.ust"),
                                                  juce::File{}, "*.ust;*.ustx");
    chooser->launchAsync(juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& selected)
        {
            const auto file = selected.getResult();
            if (file == juce::File{}) return;
            loadUstFile(file);
        });
}

void MainComponent::loadUstFile(const juce::File& file)
{
    const bool choice=ustImportNeedsChoice(project.snapshot());
    auto* dialog = new juce::AlertWindow(strings.text("dialog.ustImportTitle"),
        choice?strings.text("dialog.ustImportMessage"):utf8("选择 UST 读取编码；乱码时可指定原文件编码后重新导入。"),juce::MessageBoxIconType::QuestionIcon);
    dialog->addComboBox("trackType",{"HachiShifter","UTAU","DiffSinger"},utf8("导入目标编辑界面"));
    dialog->getComboBoxComponent("trackType")->setSelectedId(1,juce::dontSendNotification);
    dialog->addComboBox("encoding",{utf8("自动识别"),"UTF-8","Shift-JIS","GBK","Big5","GB18030"},utf8("UST 编码（USTX 固定 UTF-8）"));
    dialog->getComboBoxComponent("encoding")->setEnabled(!file.hasFileExtension("ustx"));
    dialog->addButton(choice?strings.text("dialog.ustReplace"):keyedText("dialog.import","导入"),1);
    if(choice)dialog->addButton(strings.text("dialog.ustAddTrack"),2);
    dialog->addButton(strings.text("dialog.cancel"),0,juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,dialog,file,choice](int result)
    {
        const int pages[]{0,65001,932,936,950,54936};const int cp=file.hasFileExtension("ustx")?0:pages[juce::jlimit(0,5,dialog->getComboBoxComponent("encoding")->getSelectedItemIndex())];
        const TrackType destinations[]{TrackType::hachi,TrackType::utau,TrackType::diffSinger};
        const auto destination=destinations[juce::jlimit(0,2,dialog->getComboBoxComponent("trackType")->getSelectedItemIndex())];
        if(safe!=nullptr&&result==1)
        {
            const auto apply=[safe,file,cp,destination]{if(safe!=nullptr)safe->importUstFileAsync(file,ProjectModel::UstImportMode::replaceProject,cp,destination);};
            if(choice)safe->performWithUnsavedCheck(apply);else apply();
        }
        else if(safe!=nullptr&&result==2)safe->importUstFileAsync(file,ProjectModel::UstImportMode::addTrack,cp,destination);
        delete dialog;
    }),false);
}

namespace
{
bool hasScoreNotes(const TrackData& track)
{
    return std::any_of(track.clips.begin(), track.clips.end(),
        [](const auto& clip) { return !clip.notes.empty(); });
}
}

void MainComponent::importUstFileAsync(const juce::File& file, ProjectModel::UstImportMode mode,
                                      int encoding, TrackType type)
{
    const auto serial = projectOpenSerial;
    const auto token = serial->fetch_add(1) + 1;
    const auto document = project.documentIdentity(), revision = project.revisionNumber();
    const bool replacing = mode == ProjectModel::UstImportMode::replaceProject;
    std::shared_ptr<ProjectData> prior;
    if (!replacing) prior = std::make_shared<ProjectData>(project.snapshot());
    juce::Component::SafePointer<MainComponent> safe(this);
    statusLabel.setText(strings.text("status.ustImporting") + "  " + file.getFileName(), juce::dontSendNotification);
    projectOpenPool.addJob([safe, serial, token, document, revision, file, mode, encoding, type, replacing, prior]
    {
        if (serial->load() != token) return;
        ProjectModel staged;
        std::vector<juce::String> previousTracks;
        if (prior)
        {
            for (const auto& track : prior->tracks) previousTracks.push_back(track.id);
            staged.resetDocument(std::move(*prior));
        }
        juce::String error, imported;
        juce::StringArray warnings;
        bool ok = staged.addUstFile(file, error, warnings, mode, &imported, encoding, type);
        juce::String firstLane, promptLane;
        if (ok && type == TrackType::hachi)
            ok = layerImportedScore(staged, previousTracks, firstLane, promptLane, error);
        if (serial->load() != token) return;
        auto result = ok ? std::make_shared<ProjectData>(staged.snapshot()) : nullptr;
        juce::MessageManager::callAsync([safe, serial, token, document, revision, replacing,
                                         result, imported, error, warnings, firstLane, promptLane]
        {
            if (!safe || safe->closingUI || serial->load() != token) return;
            const auto stale = [&] { safe->showStatusText(safe->strings.text("status.ustImportStale"), 5000); };
            if (safe->project.documentIdentity() != document || safe->project.revisionNumber() != revision)
            { stale(); return; }
            if (!result)
            {
                safe->statusLabel.setText(safe->strings.text("status.ready"), juce::dontSendNotification);
                safe->showError(safe->strings.text("error.ust") + "\n" + error);
                return;
            }
            if (!safe->project.replaceIfCurrent(std::move(*result), document, revision)) { stale(); return; }
            if (replacing) safe->audio.stop();
            safe->finishUstImport(replacing, imported, warnings, firstLane, promptLane);
        });
    });
}

void MainComponent::importUstFile(const juce::File& file,
                                  ProjectModel::UstImportMode mode, int encoding, TrackType destinationType)
{
    const bool replacing = mode == ProjectModel::UstImportMode::replaceProject;
    const auto document = project.documentIdentity();
    const auto revision = project.revisionNumber();
    ProjectModel staged;
    std::vector<juce::String> previousIds;
    if (!replacing)
    {
        auto previous = project.snapshot();
        for (const auto& track : previous.tracks) previousIds.push_back(track.id);
        staged.resetDocument(std::move(previous));
    }
    juce::String error, importedTrack, firstLane, promptLane;
    juce::StringArray warnings;
    if (!staged.addUstFile(file, error, warnings, mode, &importedTrack, encoding, destinationType)
        || (destinationType == TrackType::hachi
            && !layerImportedScore(staged, previousIds, firstLane, promptLane, error)))
    {
        showError(strings.text("error.ust") + "\n" + error);
        return;
    }
    if (!project.replaceIfCurrent(staged.snapshot(), document, revision))
    {
        showStatusText(strings.text("status.ustImportStale"), 5000);
        return;
    }
    if (replacing) audio.stop();
    finishUstImport(replacing, importedTrack, warnings, firstLane, promptLane);
}
void MainComponent::finishUstImport(bool replacing, const juce::String& importedTrack,
                                    const juce::StringArray& warnings, const juce::String& firstLane,
                                    const juce::String& promptLane)
{
    if (replacing)
    {
        audio.setPosition(0.0);
        audio.setUtauRenderNoteSelection({});
        activeUtauSelectionCount = 0;
        copiedClipId.clear();
        copiedNotes.clear(); copiedNativeClips.clear(); copiedNativeConnections.clear();
        discardProjectRecovery();
        liveMcpDocumentChanged();
        // The open .hjpx is not this song: saving now must ask where to put
        // it, or the previous project would be overwritten by this one.
        currentProjectFile = juce::File{};
        savedPoint={};
    }
    selectedNoteId.clear();
    pianoRoll.clearNoteSelection();
    // Show what was just imported.  Keeping the old focus is how a second
    // import came to look like nothing had happened.
    if (firstLane.isNotEmpty()) focusImportedLane(firstLane, promptLane);
    else
    {
        const auto data = project.snapshot();
        for (const auto& track : data.tracks)
            if (track.id == importedTrack && !track.clips.empty())
            {
                focusClip(track.clips.front().id);
                break;
            }
        refreshProjectControls();
    }
    // A UST names a voicebank this application cannot resolve, and carries an
    // amplitude envelope it does not read.  Both are worth saying once, in the
    // status line, rather than leaving them to be discovered as a wrong sound.
    statusLabel.setText(warnings.isEmpty()
        ? strings.text("status.ustLoaded")
        : strings.text("status.ustLoaded") + "  |  " + warnings.joinIntoString("  |  "),
        juce::dontSendNotification);
}

bool MainComponent::layerImportedScore(ProjectModel& staged, const std::vector<juce::String>& previousIds,
                                       juce::String& firstLane, juce::String& promptLane, juce::String& error)
{
    juce::String firstPopulatedLane;
    std::vector<juce::String> tuningIds;
    if (!staged.layerImportedScore(previousIds, tuningIds, error)) return false;
    const auto imported = staged.snapshot();
    for (const auto& tuning : tuningIds)
    {
        const auto* reference = staged.scoreReferenceFor(imported, tuning);
        if (reference == nullptr) { error = "Imported tuning track has no score reference"; return false; }
        if (firstLane.isEmpty()) firstLane = tuning;
        if (firstPopulatedLane.isEmpty() && hasScoreNotes(*reference)) firstPopulatedLane = tuning;
        if (promptLane.isEmpty() && trackHasImportableScore(*reference)) promptLane = tuning;
    }
    if (firstPopulatedLane.isNotEmpty()) firstLane = firstPopulatedLane;
    return true;
}
void MainComponent::focusImportedLane(const juce::String& firstLane, const juce::String& promptLane)
{
    if(firstLane.isNotEmpty())
    {selectedTrackId=firstLane;selectedClipId.clear();selectedNoteId.clear();
        pianoRoll.setFocusedTrack(firstLane);pianoRoll.setFocusedClip({});pianoRoll.clearNoteSelection();}
    refreshProjectControls();menuItemsChanged();
    // On by default: the working lane now always has notes and a selection, so
    // the material selector has something to act on. Preview/cancel still never
    // writes live notes -- it queues the selector, it does not submit.
    if(!spliceView&&promptLane.isNotEmpty()&&(!preferences||preferences->getBoolValue("import.autoMaterialPrompt",true)))
    {
        juce::Component::SafePointer<MainComponent> safe(this);const auto document=project.documentIdentity();
        juce::MessageManager::callAsync([safe,document,promptLane]{
            if(!safe||safe->closingUI||safe->spliceView||safe->project.documentIdentity()!=document)return;
            safe->selectedTrackId=promptLane;safe->pianoRoll.setFocusedTrack(promptLane);
            safe->pianoRoll.clearNoteSelection();safe->showAutomaticMaterialSelection({},true);
        });
    }
}

bool MainComponent::trackHasImportableScore(const TrackData& track)
{
    // Only an import that carries lyrics is worth offering the selector for:
    // a pure MIDI import with no lyric text has nothing to pronounce.
    for(const auto& clip:track.clips)
    {
        if (clip.sourceFile.hasFileExtension("ust;ustx") && !clip.notes.empty()) return true;
        if(clip.sourceFile.hasFileExtension("mid;midi"))
            for(const auto& note:clip.notes)
                if(note.label.trim().isNotEmpty()&&note.label.trim()!="-")return true;
    }
    return false;
}
void MainComponent::loadMelodyneFile(const juce::File& file)
{
    cancelProjectMaterialRegistration();
    startupLog("Import: MPD started " + file.getFullPathName());
    importInProgress = true;
    progress = 0.01;
    statusLabel.setText(strings.text("status.loading"), juce::dontSendNotification);
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto recursiveMediaSearch = preferences == nullptr
        || preferences->getBoolValue("import.recursiveMedia", true);
    const auto preserveProjectEdits = preferences == nullptr
        || preferences->getBoolValue("import.preserveEdits", true);
    const auto reanalyseSourcePitch = preferences != nullptr
        && preferences->getIntValue("import.melodynePitchSource", 1) == 2;
    const auto analysisConfig = backend::AnalysisService::configFromProperties(preferences.get());
    juce::Thread::launch([safe, file, recursiveMediaSearch, preserveProjectEdits,
                          reanalyseSourcePitch, analysisConfig]
    {
        juce::String error;
        backend::MelodyneImportOptions options;
        options.recursiveMediaSearch = recursiveMediaSearch;
        options.preserveProjectEdits = preserveProjectEdits;
        auto imported = backend::MelodyneImporter::importProject(file, error,
            [safe, reanalyseSourcePitch](double value, const juce::String& stage)
            {
                const auto scaled = reanalyseSourcePitch ? value * 0.75 : value;
                juce::MessageManager::callAsync([safe, scaled, stage]
                {
                    if (safe == nullptr) return;
                    safe->progress = scaled;
                    safe->statusLabel.setText(safe->strings.text("status.loading") + "  "
                                                + safe->strings.text(juce::String("mpd.stage.") + stage),
                                              juce::dontSendNotification);
                });
            }, options);
        auto pitchReanalysed = false;
        backend::AnalysisStatus analysisStatus;
        if (imported && reanalyseSourcePitch)
        {
            juce::String pitchError;
            pitchReanalysed = backend::AnalysisService::reanalyseProjectSourcePitch(
                imported->project, analysisConfig, pitchError, [safe](double value)
                {
                    juce::MessageManager::callAsync([safe, value]
                    {
                        if (safe == nullptr) return;
                        safe->progress = 0.75 + value * 0.25;
                        safe->statusLabel.setText(
                            safe->strings.text("status.analyzing") + "  "
                                + safe->strings.text("mpd.stage.reanalyse_pitch"),
                            juce::dontSendNotification);
                    });
                }, &analysisStatus);
        }
        juce::MessageManager::callAsync([safe, imported = std::move(imported), error,
                                         reanalyseSourcePitch, pitchReanalysed,
                                         analysisStatus]() mutable
        {
            if (safe == nullptr) return;
            safe->importInProgress = false;
            startupLog("Import: parser returned; success=" + juce::String(imported.has_value() ? 1 : 0));
            safe->progress = 0.0;
            if (!imported)
            {
                safe->showError(safe->strings.text("error.mpd") + "\n" + error);
                return;
            }
            if (reanalyseSourcePitch)
            {
                safe->statusLabel.setText(safe->strings.text(
                    pitchReanalysed ? "status.analysisComplete" : "status.analysisSkipped"),
                    juce::dontSendNotification);
                safe->statusLabel.setText(safe->statusLabel.getText() + utf8(" · ")
                    + backend::AnalysisService::backendText(analysisStatus),
                    juce::dontSendNotification);
            }
            safe->presentMelodyneComposeSelection(std::move(*imported));
        });
    });
}

void MainComponent::optimiseImportedVirtualConnections(ProjectData& imported,const std::vector<NativeSplitTransitionEvidence>& sourceJoins,
                                                       const MelodyneImportOptimizationOptions* selectedOptions)
{
    // Explicit dialog choices survive both modal and unsaved-project callbacks.
    // Keep the preference fallback for existing callers without a selector.
    MelodyneImportOptimizationOptions options;
    if (selectedOptions != nullptr) options = *selectedOptions;
    else
    {
        options.virtualConnections=preferences&&preferences->getBoolValue("import.autoVirtualConnections",false);
        options.virtualPitch=preferences&&preferences->getBoolValue("import.autoVirtualPitch",false);
        options.registerTransitions=!preferences||preferences->getBoolValue("import.autoRegisterTransitions",true);
        options.mergeConsonants=preferences&&preferences->getBoolValue("import.autoMergeConsonants",false);
    }
    // Preparation must see original imported P before conversion, but neither
    // stage runs until the user has confirmed the same import's choices.
    startupLog("Import: converting HJM");
    const auto mergeReport=prepareMelodyneImportOptimization(imported,sourceJoins,options);
    startupLog("Import: consonants merged="+juce::String(mergeReport.merged));
    juce::StringArray annotationWarnings=mergeReport.skipped;
    SampleSettings::convertMelodyneProject(imported,annotationWarnings,options.registerTransitions,false);
    startupLog("Import: HJM complete; warnings="+juce::String(annotationWarnings.size()));
    for (const auto& warning : annotationWarnings)
        DBG("Could not convert Melodyne annotation: " + warning);
    const auto report=finishMelodyneImportOptimization(imported,sourceJoins,options);
    startupLog("Import: virtual route actions applied="+juce::String(report.created)+"; skipped="+juce::String(report.skipped.size()));
    if(!report.skipped.isEmpty())juce::Logger::writeToLog(report.skipped.joinIntoString("\n"));
}

void MainComponent::presentMelodyneComposeSelection(backend::MelodyneImportResult imported)
{
    MelodyneImportOptimizationOptions initialOptions;
    initialOptions.registerTransitions=!preferences||preferences->getBoolValue("import.autoRegisterTransitions",true);
    initialOptions.virtualConnections=preferences&&preferences->getBoolValue("import.autoVirtualConnections",false);
    initialOptions.virtualPitch=preferences&&preferences->getBoolValue("import.autoVirtualPitch",false);
    initialOptions.mergeConsonants=preferences&&preferences->getBoolValue("import.autoMergeConsonants",false);

    const auto importedPitch = defaultImportedPitchAlgorithm(preferences.get());
    const auto stretchAlgorithmId = preferences != nullptr
        ? preferences->getIntValue("import.stretchAlgorithm", 1) : 1;
    auto importedStretch = stretchAlgorithmId == 2 ? StretchAlgorithm::variableMelHop
        : stretchAlgorithmId == 3 ? StretchAlgorithm::loop
        : stretchAlgorithmId == 4 ? StretchAlgorithm::soundTouch
        : stretchAlgorithmId == 7 ? StretchAlgorithm::wcsNonLoop
        : stretchAlgorithmId == 6 ? StretchAlgorithm::hifiShifterMel
        : stretchAlgorithmId == 5 ? StretchAlgorithm::nsfShiftThenSplice
        : StretchAlgorithm::melodyneHybrid;
    // The two NSF variable-mel-hop orders are the NSF-HiFiGAN-specific
    // duration paths.  Keep an imported project immediately renderable when
    // another pitch backend is selected in Settings, matching the toolbar's
    // available choices.
    if (importedPitch != PitchAlgorithm::nsfHifigan
        && (importedStretch == StretchAlgorithm::variableMelHop
            || importedStretch == StretchAlgorithm::nsfShiftThenSplice
            || importedStretch == StretchAlgorithm::hifiShifterMel
            || importedStretch == StretchAlgorithm::wcsNonLoop))
        importedStretch = StretchAlgorithm::melodyneHybrid;
    for (auto& track : imported.project.tracks)
    {
        track.pitchAlgorithm = importedPitch;
        track.nativeNsfAudio = importedPitch == PitchAlgorithm::nsfHifigan;
        track.trackType = TrackType::hachi;
        track.stretchAlgorithm = importedStretch;
        track.renderOrder = defaultRenderOrder();
        initialiseMld5RenderPolicy(track);
    }

    const auto storedComposeMode = preferences != nullptr
        ? preferences->getIntValue("import.melodyneCompose", 1) : 1;
    const auto composeMode = storedComposeMode >= 1 && storedComposeMode <= 4
        ? storedComposeMode : 1;
    startupLog("Import: track choice mode=" + juce::String(composeMode)
        + "; stored=" + juce::String(storedComposeMode));
    if (composeMode != 1)
    {
        for (auto& track : imported.project.tracks)
        {
            if (composeMode == 3) track.compose = true;
            else if (composeMode == 4) track.compose = false;
            // Mode 2 retains the melodic classification stored by Melodyne.
        }
        // Retain the stored track-classification policy as the initial checks,
        // but always expose this import's options before doing any optimization.
    }
    auto state = std::make_shared<backend::MelodyneImportResult>(std::move(imported));
    auto* selector = new MelodyneTrackSelector(state->project.tracks, strings, initialOptions);
    auto* dialog = new juce::AlertWindow(strings.text("mpd.compose.title"),
                                          strings.text("mpd.compose.description"),
                                          juce::MessageBoxIconType::QuestionIcon, this);
    dialog->addCustomComponent(selector);
    dialog->addButton(strings.text("dialog.import"), 1);
    dialog->addButton(strings.text("dialog.cancel"), 0,
                       juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->centreAroundComponent(getTopLevelComponent(), dialog->getWidth(), dialog->getHeight());
    startupLog("Import: showing track selector");
    juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true,
        juce::ModalCallbackFunction::create([safe, dialog, selector, state](int result)
        {
            startupLog("Import: track selector result=" + juce::String(result));
            if (safe != nullptr && result == 1)
            {
                for (std::size_t index = 0; index < state->project.tracks.size(); ++index)
                    state->project.tracks[index].compose = selector->isCompose(index);
                const auto selectedOptions = selector->getOptions();
                safe->performWithUnsavedCheck([safe,state,selectedOptions]
                {
                    if (!safe) return;
                    safe->optimiseImportedVirtualConnections(state->project,state->continuousSourceJoins,&selectedOptions);
                    const auto importedForFolders = state->project;
                    safe->replaceImportedProject(std::move(state->project));
                    safe->refreshProjectControls();
                    safe->menuItemsChanged();
                    safe->repaint();
                    safe->offerMaterialFolderForImport(importedForFolders);
                });
            }
            dialog->removeCustomComponent(0);
            delete selector;
            delete dialog;
            if (safe != nullptr && result == 1 && !state->missingFiles.isEmpty())
                safe->showError(safe->strings.text("warning.missingMedia") + "\n"
                    + state->missingFiles.joinIntoString("\n"));
        }), false);
}

void MainComponent::showError(const juce::String& message)
{
    startupLog("UI warning: " + message);
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                            strings.text("app.title"), I18n::message(message), {}, this);
}
}

#include "tests/SourcePreviewUiSmoke.h"
#include "tests/ClipLengthSmoke.h"
#include "tests/MaterialOwnerSmoke.h"
#include "tests/EditingMixMenuSmoke.h"
#include "tests/EngineViewCapabilitiesSmoke.h"

#include "tests/NativeMaterialOverlapSmoke.h"
#include "tests/MainNativeScoreReplacementUiSmoke.h"
#include "tests/MainNativeForceConnectionUiSmoke.h"
#include "tests/MainFileOnlyTranslationUiSmoke.h"
#include "tests/MainRealMultiBridgeWindowSmoke.h"
#include "tests/Mld5RenderOrderUiSmoke.h"
#include "tests/MainNativeModulationInspectorSmoke.h"
#include "tests/MainInteractionProfile.h"
#include "MainTuningFragments.inc"
#include "MainRegistrationView.inc"
#include "tests/MainTuningFragmentUiSmoke.h"
#include "tests/MainDeliverableWindowSmoke.h"
