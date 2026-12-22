#include "MainComponent.h"

namespace hachi
{
void MainComponent::rememberTrackEditorView()
{
    if(restoringTrackEditorView || pendingTrackEditorView || sourceEditActive || editorViewTrackId.isEmpty()
        || pianoViewport.getViewWidth()<=0 || pianoViewport.getViewHeight()<=0) return;
    project.setTrackEditorView(editorViewTrackId,{zoomSlider.getValue(),vZoomSlider.getValue(),
        pianoRoll.viewSecondsAtPixel(pianoViewport.getViewPositionX()),
        pianoRoll.viewMidiAtPixel(pianoViewport.getViewPositionY())},editorViewSessionId);
}

void MainComponent::restoreTrackEditorView(const juce::String& trackId)
{
    if(restoringTrackEditorView || editorViewTrackId==trackId) return;
    const auto dataSnapshot = project.readSnapshot();
    const auto& data = *dataSnapshot;
    editorViewTrackId=trackId;editorViewSessionId=data.materialBrowserSessionId;
    pendingTrackEditorView.reset();
    if(sourceEditActive) return;
    if(const auto it=data.trackEditorViews.find(trackId);it!=data.trackEditorViews.end())
    {
        // A document can change before the timeline receives its change callback.
        // Size for this arrangement so the viewport can reach the saved time.
        timeline.setPixelsPerSecond(static_cast<float>(timelineHorizontalZoom));
        timeline.updateCanvasSize(data);
        pendingTrackEditorView=it->second;
        applyPendingTrackEditorView();
    }
}

void MainComponent::applyPendingTrackEditorView()
{
    if(restoringTrackEditorView || !pendingTrackEditorView
        || pianoViewport.getViewWidth()<=0 || pianoViewport.getViewHeight()<=0) return;
    const juce::ScopedValueSetter<bool> restoring(restoringTrackEditorView,true);
    const auto view=*pendingTrackEditorView;pendingTrackEditorView.reset();
    // Read the new document before sizing its canvas; old message callbacks may
    // still be queued while loadProjectFile restores the remembered track.
    pianoRoll.refreshFromModel();
    zoomSlider.setValue(view.horizontalZoom,juce::dontSendNotification);
    vZoomSlider.setValue(view.verticalZoom,juce::dontSendNotification);
    pianoRoll.setPixelsPerSecond(static_cast<float>(zoomSlider.getValue()));
    pianoRoll.setRowHeight(22.0f*static_cast<float>(vZoomSlider.getValue()));
    pianoViewport.setViewPosition(std::max(0,pianoRoll.pixelForSeconds(view.leftSeconds)),
        std::max(0,pianoRoll.viewPixelForMidi(view.topMidi)));
    // Keep the two time rulers aligned, retaining the upper pane's own zoom.
    if(view.leftSeconds<=0) timelineViewport.setViewPosition(0,timelineViewport.getViewPositionY());
    else timelineViewport.setViewPosition(std::max(0,timeline.pixelForSeconds(view.leftSeconds)),timelineViewport.getViewPositionY());
    lastPianoX=pianoViewport.getViewPositionX();lastTimelineX=timelineViewport.getViewPositionX();
    lastTimelineY=timelineViewport.getViewPositionY();lastTrackY=trackViewport.getViewPositionY();
    pianoInitialScrollSet=true;
}
}
