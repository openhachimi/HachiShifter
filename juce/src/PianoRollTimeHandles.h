#pragma once
#include "NativeSourceTimeMap.h"

namespace hachi
{
void PianoRollComponent::setTimeHandleMode(bool active)
{
    if (timeHandleMode == active) return;
    if (active)
    {
        setTool(Tool::note);
        setNativeLoudnessMode(false);
        closeNativeOverlapSelector();
        cancelPointDrag();
        clearPointSelection();
        pointGroupGesture.reset();
        nativeFadeDrag.reset();
        nativeTrimDrag = false;
        timePreview.reset();
        stopTimer();
    }
    timeGesture.reset();
    timeHandleMode = active;
    rebuildNoteHits();
    setMouseCursor(active ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    setTooltip({});
    repaint();
}

void PianoRollComponent::paintTimeHandles(juce::Graphics& g)
{
    const auto exposed = g.getClipBounds().toFloat().expanded(7.f);
    const auto pin = [&](float x, juce::Rectangle<float> bounds, bool moving)
    {
        const auto y = bounds.getCentreY();
        g.setColour(juce::Colour(0xff122031));
        g.drawVerticalLine(juce::roundToInt(x), bounds.getY() - 6.f, bounds.getBottom() + 6.f);
        g.fillEllipse(x - 6.f, y - 6.f, 12.f, 12.f);
        g.setColour(juce::Colour(moving ? 0xff5ffff2 : 0xffcdfff8));
        g.fillEllipse(x - 4.f, y - 4.f, 8.f, 8.f);
    };

    // Keep generated source-map knots invisible, including released pins.
    for (const auto& point : timePins)
    {
        const auto& hit = noteHits[point.hit];
        if (!exposed.intersects(hit.nominalBounds)) continue;
        if (timeGesture && timeGesture->id == hit.id && std::abs(point.seconds - timeGesture->from) < 1.e-7) continue;
        pin(timeToX(hit.clipStartSeconds + hit.startSeconds + point.seconds), hit.nominalBounds, false);
    }
    if (!timeGesture) return;
    const auto& d = *timeGesture;
    for (const auto& hit : noteHits)
    {
        if (hit.id != d.id) continue;
        const auto x = timeToX(hit.clipStartSeconds + hit.startSeconds + d.to);
        pin(x, hit.nominalBounds, true);
        auto visible = getLocalBounds().toFloat();
        if (const auto* viewport = findParentComponentOfClass<juce::Viewport>())
            visible = viewport->getViewArea().toFloat();
        visible.removeFromLeft(58.f);
        visible.removeFromTop(20.f);
        const auto y = hit.nominalBounds.getY() - 30.f;
        const auto label = juce::Rectangle<float>(x - 64.f,
            y < visible.getY() ? hit.nominalBounds.getBottom() + 8.f : y, 128.f, 22.f).constrainedWithin(visible);
        g.setColour(juce::Colour(0xef112432));
        g.fillRoundedRectangle(label, 5.f);
        g.setColour(juce::Colour(0xff8fffea));
        g.setFont(13.f);
        g.drawText(juce::String(d.to * 1000., 0) + " ms  (" + (d.to > d.from ? "+" : "")
                    + juce::String((d.to - d.from) * 1000., 0) + ")",
                   label, juce::Justification::centred);
        break;
    }
}

void PianoRollComponent::commitTimeHandle(const TimeGesture& d, bool release)
{
    juce::String error;
    if (model.editTimeHandle(d.id, d.from, d.to, release, d.revision, error))
        refreshFromModel();
    else if (error.isNotEmpty() && onEditRejected)
        onEditRejected(strings.text(error));
    repaint();
}

bool PianoRollComponent::timeMouseDown(const juce::MouseEvent& event)
{
    if (!timeHandleMode || sourceEditMode) return false;
    timeGesture.reset();
    const auto* viewport = findParentComponentOfClass<juce::Viewport>();
    if (event.x < (viewport ? viewport->getViewPositionX() : 0) + 58) return false;
    if (!event.mods.isLeftButtonDown() && !event.mods.isPopupMenu()) return true;
    grabKeyboardFocus();
    rebuildNoteHits();
    for (auto it = noteHits.rbegin(); it != noteHits.rend(); ++it)
    {
        if (!it->nominalBounds.contains(event.position)) continue;
        // Part clips can share a parent ID. Resolve the actual source by note.
        for (const auto& track : snapshot.tracks)
        {
            if (!trackShowsAllNativeRegions(track) || track.referenceOnly) continue;
            for (const auto& clip : track.clips)
            {
                if (clip.id != it->clipId) continue;
                const auto note = std::find_if(clip.notes.begin(), clip.notes.end(),
                    [&](const auto& n) { return n.id == it->id; });
                if (note == clip.notes.end()) continue;
                const auto local = static_cast<double>(event.position.x - it->nominalBounds.getX()) / pixelsPerSecond;
                double from = local, best = 8.;
                for (const auto& p : clip.sourceTimeMap)
                {
                    if (!p.userHandle) continue;
                    const auto t = p.targetSeconds - note->startSeconds;
                    const auto distance = std::abs(t - local) * pixelsPerSecond;
                    if (t > 0. && t < note->durationSeconds && distance < best) { from = t; best = distance; }
                }
                TimeGesture d { note->id, from, from, 0., 0., event.position.x, model.revisionNumber() };
                if (event.mods.isPopupMenu())
                {
                    if (best < 8.) commitTimeHandle(d, true);
                    return true;
                }
                const auto limits = nativeTimeHandleRange(clip, *note, from);
                d.low = limits.getStart() + .001;
                d.high = limits.getEnd() - .001;
                if (d.low > d.high || from < d.low - 1.e-7 || from > d.high + 1.e-7)
                {
                    if (onEditRejected) onEditRejected(strings.text("tool.timeHandleOutside"));
                    return true;
                }
                timeGesture = d;
                repaint();
                return true;
            }
        }
    }
    return true;
}
}
