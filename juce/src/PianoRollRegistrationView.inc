// Piano-roll registration (wrench) mode. Included at the end of
// PianoRollComponent.cpp. Melodyne's Note Assignment Mode works in the main
// Note Editor itself; this does the same: the roll shows ONE source recording's
// registered pronunciations as blobs at source time and measured pitch, and
// every edit goes to the shared MaterialAnnotationSession (the same draft model
// and OTTO manifest the UTAU-style manager edits). No PCM is cut, no analysis
// runs, project notes are untouched; the host decides save and exit.
namespace hachi
{
namespace
{
enum RegistrationAction { regSave = 1, regClassic, regBack, regRename, regSplit, regMerge, regDelete, regSetP, regAudition };
constexpr float registrationEdgeGrip = 5.f;
}

bool PianoRollComponent::registrationViewActive() const { return registration != nullptr; }
std::shared_ptr<MaterialAnnotationSession> PianoRollComponent::registrationSession() const
{ return registration ? registration->session : nullptr; }
std::vector<juce::String> PianoRollComponent::registrationSelection() const
{ return registration ? std::vector<juce::String>(registration->selected.begin(), registration->selected.end()) : std::vector<juce::String>{}; }

void PianoRollComponent::enterRegistrationView(std::shared_ptr<MaterialAnnotationSession> session, const juce::String& focusRegionId,
    std::map<juce::String, float> noteMidi)
{
    if (!session) return;
    finishRegistrationInput(false);
    const bool resume = registration != nullptr;
    juce::Point<int> saved; bool haveSaved = false;
    if (resume) { saved = registration->savedView; haveSaved = registration->haveSavedView; }
    else if (const auto* viewport = findParentComponentOfClass<juce::Viewport>())
    { saved = viewport->getViewPosition(); haveSaved = true; }
    // Every pending note gesture is dropped: nothing in the project is edited here.
    cancelPointDrag(); clearPointSelection(); expressionDrag.reset(); finishInlineAliasEdit(false);
    draggedNote.clear(); dragMode = DragMode::none;
    registration = std::make_unique<PianoRollRegistrationState>();
    registration->session = std::move(session);
    registration->noteMidi = std::move(noteMidi);
    if (const auto at = registration->noteMidi.find(focusRegionId); at != registration->noteMidi.end()) registration->fallbackMidi = at->second;
    else if (!registration->noteMidi.empty()) registration->fallbackMidi = registration->noteMidi.begin()->second;
    registration->savedView = saved; registration->haveSavedView = haveSaved;
    juce::Component::SafePointer<PianoRollComponent> safe(this);
    registration->waveform.setOnChanged([safe] { if (safe) safe->repaint(); });
    if (focusRegionId.isNotEmpty()) registration->selected.insert(focusRegionId);
    requestRegistrationPitch();
    updateCanvasSize();
    // Bring the focused pronunciation into view (source time, its pitch row).
    if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
    {
        const auto& rows = registration->session->rows();
        const auto focus = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.materialRegionId == focusRegionId; });
        const auto start = focus != rows.end() ? focus->regionStartSeconds : 0.0;
        viewport->setViewPosition(std::max(0, int(timeToX(start)) - viewport->getViewWidth() / 4),
            std::max(0, int(midiToY(registration->fallbackMidi)) - viewport->getViewHeight() / 2));
    }
    grabKeyboardFocus();
    repaint();
}

void PianoRollComponent::setRegistrationSelection(const std::vector<juce::String>& regionIds)
{
    if (!registration) return;
    const auto& rows = registration->session->rows();
    std::set<juce::String> next;
    for (const auto& id : regionIds)
        if (std::any_of(rows.begin(), rows.end(), [&](const auto& r) { return r.materialRegionId == id; })) next.insert(id);
    if (next == registration->selected) return;
    registration->selected = std::move(next);
    repaint();
}

void PianoRollComponent::setRegistrationParents(std::vector<PianoRollRegistrationParent> parents, bool live)
{
    if (!registration) return;
    registration->parents = std::move(parents); registration->live = live;
    repaint();
}

std::vector<PianoRollRegistrationParent> PianoRollComponent::registrationParents() const
{ return registration ? registration->parents : std::vector<PianoRollRegistrationParent>{}; }

juce::Rectangle<float> PianoRollComponent::registrationParentBounds(const PianoRollRegistrationParent& parent) const
{
    // Directly above the highest piece it contains, clear of the piece labels.
    auto top = registration ? midiToY(registration->fallbackMidi) : 0.f; bool found = false;
    const auto x0 = timeToX(parent.startSeconds), x1 = timeToX(parent.endSeconds);
    for (const auto& blob : registrationLayout())
        if (blob.bounds.getCentreX() > x0 && blob.bounds.getCentreX() < x1)
        { top = found ? std::min(top, blob.bounds.getY()) : blob.bounds.getY(); found = true; }
    return {x0, top - 38.f - 18.f * float(parent.level), std::max(24.f, x1 - x0), 16.f};
}

void PianoRollComponent::setRegistrationNotePitches(std::map<juce::String, float> midi)
{ if (registration) { registration->noteMidi = std::move(midi); repaint(); } }

void PianoRollComponent::registrationRowsReplaced()
{
    if (!registration) return;
    const auto& rows = registration->session->rows();
    std::erase_if(registration->selected, [&](const auto& id)
    { return std::none_of(rows.begin(), rows.end(), [&](const auto& r) { return r.materialRegionId == id; }); });
    if (registration->dragRegion.isNotEmpty() && std::none_of(rows.begin(), rows.end(), [&](const auto& r) { return r.materialRegionId == registration->dragRegion; }))
        registration->drag = PianoRollRegistrationState::Drag::none;
    updateCanvasSize(); repaint();
}

void PianoRollComponent::exitRegistrationView()
{
    if (!registration) return;
    finishRegistrationInput(false);
    const auto view = registration->savedView;
    const bool haveView = registration->haveSavedView;
    ++(*registration->pitchGeneration); // a late pitch load must not touch a closed view
    registration.reset();
    setTooltip({});
    setMouseCursor(juce::MouseCursor::NormalCursor);
    updateCanvasSize();
    if (haveView) if (auto* viewport = findParentComponentOfClass<juce::Viewport>()) viewport->setViewPosition(view);
    repaint();
}

void PianoRollComponent::requestRegistrationPitch()
{
    if (!registration) return;
    const auto audio = registration->session->sourceAudio();
    const auto manifest = registration->session->manifestFile();
    const auto token = registration->pitchGeneration;
    const auto generation = ++(*token);
    registration->pitchPending = true;
    juce::Component::SafePointer<PianoRollComponent> safe(this);
    std::thread([safe, audio, manifest, token, generation]
    {
        auto points = loadRegisteredMeasuredPitch(audio, manifest); // file I/O: never on the message thread
        juce::MessageManager::callAsync([safe, points, token, generation]
        {
            if (!safe || !safe->registration || safe->registration->pitchGeneration != token
                || token->load() != generation) return;
            auto& state = *safe->registration;
            state.pitch = points; state.pitchPending = false;
            if (points)
            {
                const auto median = medianMeasuredPitch(*points, 0.0, 1.0e9);
                if (median) state.fallbackMidi = *median;
            }
            safe->repaint();
        });
    }).detach();
}

std::vector<PianoRollComponent::RegistrationBlob> PianoRollComponent::registrationLayout() const
{
    std::vector<RegistrationBlob> blobs;
    if (!registration) return blobs;
    const auto& rows = registration->session->rows();
    std::vector<std::optional<float>> pitch(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (const auto at = registration->noteMidi.find(rows[i].materialRegionId); at != registration->noteMidi.end()) pitch[i] = at->second;
        else if (registration->pitch) pitch[i] = medianMeasuredPitch(*registration->pitch, rows[i].regionStartSeconds, rows[i].regionEndSeconds);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[i];
        if (!(row.regionEndSeconds > row.regionStartSeconds)) continue;
        // Unmeasured rows (breath, SP, unvoiced) sit beside the nearest measured
        // neighbour so they stay on the melody; they are drawn dashed and never
        // given an invented pitch value.
        auto midi = pitch[i];
        bool measured = midi.has_value();
        if (!midi)
            for (std::size_t d = 1; d < rows.size() && !midi; ++d)
            {
                if (i >= d && pitch[i - d]) midi = pitch[i - d];
                else if (i + d < rows.size() && pitch[i + d]) midi = pitch[i + d];
            }
        const auto centre = midi.value_or(registration->fallbackMidi);
        const auto x0 = timeToX(row.regionStartSeconds), x1 = timeToX(row.regionEndSeconds);
        const auto y = midiToY(centre);
        blobs.push_back({i, row.materialRegionId, {x0, y, std::max(3.f, x1 - x0), rowHeight}, measured});
    }
    return blobs;
}

void PianoRollComponent::paintRegistrationView(juce::Graphics& g, juce::Rectangle<float> visible, int keyboardX)
{
    auto& state = *registration;
    const auto& rows = state.session->rows();
    const auto duration = state.session->durationSeconds();
    // Time grid in seconds (this is source time, not the project's bars).
    const double steps[] { .05, .1, .25, .5, 1., 2., 5., 10. };
    double step = 10.;
    for (const auto s : steps) if (s * pixelsPerSecond >= 48.f) { step = s; break; }
    const auto first = std::max(0.0, std::floor(double(visible.getX() - 58.f) / pixelsPerSecond / step) * step);
    for (double t = first; ; t += step)
    {
        const auto x = timeToX(t);
        if (x > visible.getRight() || t > duration + step) break;
        const bool major = std::abs(t / (step * 4) - std::round(t / (step * 4))) < 1.e-6;
        g.setColour(Palette::beatGrid.withAlpha(major ? .55f : .25f));
        g.drawVerticalLine(int(x), visible.getY(), visible.getBottom());
    }
    // Outside the recording.
    const auto end = timeToX(duration);
    if (end < visible.getRight())
    { g.setColour(juce::Colours::black.withAlpha(.25f)); g.fillRect(juce::Rectangle<float>(end, visible.getY(), visible.getRight() - end, visible.getHeight())); }
    // The whole recording's registered F0, faint, so gaps and unregistered
    // stretches are visible too. Broken at unvoiced frames.
    if (state.pitch)
    {
        juce::Path curve; bool open = false;
        const auto [firstSample, lastSample] = measuredPitchRange(*state.pitch,
            double(visible.getX() - 62.f) / pixelsPerSecond, double(visible.getRight() - 54.f) / pixelsPerSecond);
        for (auto sample = firstSample; sample != lastSample; ++sample)
        {
            const auto& p = *sample;
            const auto x = timeToX(p.seconds);
            if (!p.voiced) { open = false; continue; }
            const juce::Point<float> at(x, midiToY(p.midi) + rowHeight * .5f);
            if (!open) { curve.startNewSubPath(at); open = true; } else curve.lineTo(at);
        }
        g.setColour(Palette::pitchLine.withAlpha(.28f));
        g.strokePath(curve, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved));
    }
    const auto blobs = registrationLayout();
    for (const auto& blob : blobs)
    {
        if (!blob.bounds.intersects(visible.expanded(40.f, 40.f))) continue;
        const auto& row = rows[blob.row];
        const bool selected = state.selected.count(row.materialRegionId) != 0;
        const bool transition = row.pronunciationKind == PronunciationKind::transition;
        auto box = blob.bounds;
        // Same phase colours as native notes: pre-P (preutterance) and body.
        const auto pre = transition?row.regionStartSeconds:juce::jlimit(row.regionStartSeconds, row.regionEndSeconds, row.alignmentSeconds);
        const auto preX = timeToX(pre);
        const auto alpha = blob.measured ? .9f : .45f;
        if (preX > box.getX() + .5f)
        {
            g.setColour(nativeNotePhaseColour(true, transition, selected).withMultipliedAlpha(alpha));
            g.fillRect(box.withRight(std::min(preX, box.getRight())));
        }
        g.setColour(nativeNotePhaseColour(false, transition, selected).withMultipliedAlpha(alpha));
        g.fillRect(box.withLeft(std::min(std::max(preX, box.getX()), box.getRight())));
        // Waveform of exactly this pronunciation's source window.
        state.waveform.draw(g, state.session->sourceAudio(), row.regionStartSeconds, row.regionEndSeconds,
            box.reduced(0.f, 1.f), Palette::noteLight.withAlpha(.85f));
        // Registered F0 within the pronunciation, solid.
        if (state.pitch && blob.measured)
        {
            juce::Path curve; bool open = false;
            const auto [firstSample, lastSample] = measuredPitchRange(*state.pitch,
                row.regionStartSeconds, row.regionEndSeconds);
            for (auto sample = firstSample; sample != lastSample; ++sample)
            {
                const auto& p = *sample;
                if (!p.voiced) { open = false; continue; }
                const juce::Point<float> at(timeToX(p.seconds), midiToY(p.midi) + rowHeight * .5f);
                if (!open) { curve.startNewSubPath(at); open = true; } else curve.lineTo(at);
            }
            g.setColour(Palette::pitchLine.withAlpha(selected ? 1.f : .85f));
            g.strokePath(curve, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved));
        }
        // Outline: selected solid bright, unmeasured dashed.
        g.setColour(selected ? Palette::selection.brighter(.4f) : Palette::noteEdge);
        if (blob.measured || selected) g.drawRect(box, selected ? 2.f : 1.f);
        else
        {
            juce::Path outline; outline.addRectangle(box);
            juce::Path dashed; const float dash[] { 4.f, 3.f };
            juce::PathStrokeType(1.f).createDashedStroke(dashed, outline, dash, 2); g.fillPath(dashed);
        }
        // P marker (registered alignment).
        if (!transition && row.alignmentSeconds > row.regionStartSeconds && row.alignmentSeconds < row.regionEndSeconds)
        {
            g.setColour(Palette::noteLight);
            g.drawVerticalLine(int(preX), box.getY() - 3.f, box.getBottom() + 3.f);
        }
        // Alias label above the blob, like a lyric.
        const auto label = (row.nativeUnpitched ? strings.text("note.unpitched") : row.name.isNotEmpty() ? row.name : juce::String("-"))
            + (blob.measured ? juce::String() : juce::String::fromUTF8(" · ") + strings.text("registration.unmeasured"));
        g.setFont(juce::jlimit(9.f, 12.f, rowHeight - 6.f));
        const juce::Rectangle<float> tag(box.getX(), box.getY() - 16.f, std::max(28.f, g.getCurrentFont().getStringWidthFloat(label) + 8.f), 14.f);
        g.setColour(Palette::panelRaised.withAlpha(.92f)); g.fillRoundedRectangle(tag, 3.f);
        g.setColour(selected ? Palette::text : Palette::textMuted.brighter(.3f));
        g.drawText(label, tag.reduced(4.f, 0.f), juce::Justification::centredLeft, false);
    }
    for (const auto& parent : state.parents)
    {
        const auto bar = registrationParentBounds(parent);
        if (!bar.intersects(visible)) continue;
        bool all = false;
        for (const auto& row : rows)
        {
            const auto middle = (row.regionStartSeconds + row.regionEndSeconds) * .5;
            if (middle <= parent.startSeconds || middle >= parent.endSeconds) continue;
            all = state.selected.count(row.materialRegionId) != 0;
            if (!all) break;
        }
        g.setColour((all ? Palette::selection : Palette::panelRaised).withAlpha(all ? .55f : .92f)); g.fillRoundedRectangle(bar, 3.f);
        g.setColour(Palette::selection.withAlpha(.9f)); g.drawRoundedRectangle(bar, 3.f, 1.f);
        g.setColour(Palette::text); g.setFont(11.f);
        g.drawText(parent.name.isEmpty() ? juce::String("-") : parent.name, bar.reduced(5.f, 0.f), juce::Justification::centredLeft, true);
    }
    // Live drag guide with the source time it will commit.
    if (state.drag != PianoRollRegistrationState::Drag::none && state.dragMoved)
    {
        const auto x = timeToX(state.dragSeconds);
        if (state.drag == PianoRollRegistrationState::Drag::createRange)
        {
            const auto anchor = timeToX(state.dragStartSeconds);
            g.setColour(Palette::selection.withAlpha(.18f));
            g.fillRect(juce::Rectangle<float>(std::min(anchor, x), visible.getY(), std::abs(x - anchor), visible.getHeight()));
        }
        g.setColour(Palette::selection);
        g.drawVerticalLine(int(x), visible.getY(), visible.getBottom());
        g.setFont(11.f);
        g.drawText(juce::String(state.dragSeconds * 1000.0, 1) + " ms", int(x) + 4, int(visible.getY()) + 44, 90, 14, juce::Justification::left);
    }
    // Sticky banner: what is being edited, its state, and the mode's commands.
    state.headerButtons.clear();
    const auto file = state.session->sourceAudio().getFileName();
    juce::String title = strings.text("registration.title") + " · " + file + " · "
        + juce::String(int(rows.size())) + " " + strings.text("registration.count");
    if (state.session->dirty()) title += juce::String::fromUTF8(" · ") + strings.text("registration.unsaved");
    if (state.pitchPending) title += juce::String::fromUTF8(" · ") + strings.text("registration.pitchPending");
    else if (!state.pitch && state.noteMidi.empty()) title += juce::String::fromUTF8(" · ") + strings.text("registration.pitchMissing");
    juce::Rectangle<float> banner(float(keyboardX + 64), visible.getY() + 6.f, std::min(980.f, visible.getWidth() - 76.f), 34.f);
    g.setColour(Palette::panelRaised.withAlpha(.95f)); g.fillRoundedRectangle(banner, 5.f);
    g.setColour(Palette::selection.withAlpha(.8f)); g.drawRoundedRectangle(banner, 5.f, 1.2f);
    auto content = banner.reduced(8.f, 3.f);
    const std::pair<int, juce::String> buttons[] {
        {regBack, strings.text("registration.back")}, {regClassic, strings.text("registration.classic")},
        {regSave, strings.text(state.live||(state.session->provisional()&&!state.session->hasPublishedAudioVariant())?"registration.keepLibrary":"registration.save")},
        {regAudition,strings.text("registration.listenDraft")} };
    g.setFont(12.f);
    for (const auto& [action, text] : buttons)
    {
        if(action==regAudition&&!onRegistrationAudition)continue;
        const auto width = g.getCurrentFont().getStringWidthFloat(text) + 18.f;
        const auto box = content.removeFromRight(width).reduced(2.f, 3.f);
        content.removeFromRight(4.f);
        const bool enabled = action != regSave || state.session->dirty() || state.session->provisional() || state.session->placementPending;
        g.setColour(enabled ? Palette::selection.withAlpha(.35f) : Palette::panel);
        g.fillRoundedRectangle(box, 4.f);
        g.setColour(enabled ? Palette::text : Palette::textMuted);
        g.drawText(text, box, juce::Justification::centred, false);
        state.headerButtons.push_back({box, action});
    }
    g.setColour(Palette::text); g.setFont(12.f);
    g.drawText(title, content.removeFromTop(15.f), juce::Justification::centredLeft, true);
    g.setColour(Palette::textMuted); g.setFont(10.5f);
    g.drawText(strings.text(state.live?"registration.liveHint":state.session->provisional()?"registration.basicHint":"registration.hint"), content, juce::Justification::centredLeft, true);
}

bool PianoRollComponent::registrationMouseDown(const juce::MouseEvent& event)
{
    if(!finishRegistrationInput(true))return true;
    auto& state = *registration;
    state.drag = PianoRollRegistrationState::Drag::none; state.dragMoved = false;
    for (const auto& button : state.headerButtons)
        if (button.bounds.contains(event.position))
        {
            if (button.action == regSave && onRegistrationSaveRequested) onRegistrationSaveRequested();
            if (button.action == regAudition && onRegistrationAudition)onRegistrationAudition();
            if (button.action == regClassic && onRegistrationOpenClassic) onRegistrationOpenClassic();
            if (button.action == regBack && onRegistrationExitRequested) onRegistrationExitRequested();
            return true;
        }
    const auto seconds = std::clamp(double(event.position.x - 58.f) / pixelsPerSecond, 0.0, state.session->durationSeconds());
    if (event.mods.isPopupMenu()) { showRegistrationMenu(event.position, seconds); return true; }
    const auto blobs = registrationLayout();
    const auto& rows = state.session->rows();
    // Edge and P grips first: they are thin and sit on top of the body.
    for (auto it = blobs.rbegin(); it != blobs.rend(); ++it)
    {
        const auto& box = it->bounds;
        if (event.position.y < box.getY() - 4.f || event.position.y > box.getBottom() + 4.f) continue;
        const auto& row = rows[it->row];
        const auto preX = timeToX(row.alignmentSeconds);
        using Drag = PianoRollRegistrationState::Drag;
        auto kind = Drag::none;
        if (std::abs(event.position.x - box.getRight()) <= registrationEdgeGrip)
            kind = row.connectedNextRegionId.isNotEmpty() ? Drag::boundary : Drag::end;
        else if (std::abs(event.position.x - box.getX()) <= registrationEdgeGrip)
        {
            // The left edge of a linked successor is its predecessor's boundary.
            const auto previous = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.connectedNextRegionId == row.materialRegionId; });
            if (previous != rows.end()) { state.drag = Drag::boundary; state.dragRegion = previous->materialRegionId; }
            else kind = Drag::start;
        }
        else if (row.pronunciationKind!=PronunciationKind::transition && row.alignmentSeconds > row.regionStartSeconds && row.alignmentSeconds < row.regionEndSeconds
            && std::abs(event.position.x - preX) <= 4.f && box.contains(event.position.x, box.getCentreY()))
            kind = Drag::alignment;
        if (kind != Drag::none) { state.drag = kind; state.dragRegion = row.materialRegionId; }
        if (state.drag != Drag::none)
        {
            state.dragSeconds = seconds; state.dragMoved = false;
            if (!event.mods.isCtrlDown() && !event.mods.isShiftDown()) state.selected = {row.materialRegionId};
            repaint(); return true;
        }
    }
    for (auto it = blobs.rbegin(); it != blobs.rend(); ++it)
        if (it->bounds.contains(event.position))
        {
            if (event.mods.isCtrlDown() || event.mods.isCommandDown())
            { if (!state.selected.erase(it->id)) state.selected.insert(it->id); }
            else if (event.mods.isShiftDown()) state.selected.insert(it->id);
            else state.selected = {it->id};
            repaint(); return true;
        }
    for (const auto& parent : state.parents)
        if (registrationParentBounds(parent).contains(event.position))
        {
            if (!event.mods.isShiftDown() && !event.mods.isCtrlDown() && !event.mods.isCommandDown()) state.selected.clear();
            for (const auto& row : rows)
                if (const auto middle = (row.regionStartSeconds + row.regionEndSeconds) * .5; middle > parent.startSeconds && middle < parent.endSeconds)
                    state.selected.insert(row.materialRegionId);
            repaint(); return true;
        }
    state.selected.clear();
    if (event.mods.isLeftButtonDown() && event.position.x >= timeToX(0.0)
        && event.position.x < timeToX(state.session->durationSeconds()))
    {
        state.drag = PianoRollRegistrationState::Drag::createRange;
        state.dragStartSeconds = state.dragSeconds = seconds;
    }
    repaint();
    return true;
}

void PianoRollComponent::registrationMouseDrag(const juce::MouseEvent& event)
{
    auto& state = *registration;
    if (state.drag == PianoRollRegistrationState::Drag::none) return;
    state.dragSeconds = std::clamp(double(event.position.x - 58.f) / pixelsPerSecond, 0.0, state.session->durationSeconds());
    state.dragMoved = state.dragMoved || event.getDistanceFromDragStartX() != 0;
    repaint();
}

void PianoRollComponent::registrationMouseUp(const juce::MouseEvent&)
{
    auto& state = *registration;
    using Drag = PianoRollRegistrationState::Drag;
    const auto drag = state.drag; const auto id = state.dragRegion; const auto t = state.dragSeconds;
    const auto moved = state.dragMoved;
    state.drag = Drag::none; state.dragMoved = false;
    if (drag == Drag::none || !moved) { repaint(); return; }
    if (drag == Drag::createRange)
    {
        const auto begin = std::min(state.dragStartSeconds, t);
        const auto end = std::max(state.dragStartSeconds, t);
        repaint();
        if (end - begin < .005) return;
        const auto session = state.session;
        auto* window = new juce::AlertWindow(strings.text("registration.title"), strings.text("registration.renamePrompt"),
            juce::MessageBoxIconType::NoIcon, this);
        window->setComponentID("registration.createRange");
        window->addTextEditor("alias", {});
        window->addButton(strings.text("registration.create"), 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<PianoRollComponent> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, session, begin, end](int result)
        {
            if (result != 1 || !safe || safe->registrationSession() != session) return;
            juce::String error;
            const bool ok = session->createPronunciation(begin, end, window->getTextEditorContents("alias"), error);
            safe->registrationEdited(ok, error);
        }), true);
        return;
    }
    juce::String error; bool ok = false;
    if (drag == Drag::boundary) ok = state.session->moveBoundary(id, t, error);
    else
    {
        const auto& rows = state.session->rows();
        const auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.materialRegionId == id; });
        if (found == rows.end()) error = "Pronunciation no longer exists";
        else
        {
            auto row = *found;
            if (drag == Drag::start) row.regionStartSeconds = t;
            if (drag == Drag::end) row.regionEndSeconds = t;
            if (drag == Drag::alignment) row.alignmentSeconds = t;
            if (!(row.regionEndSeconds - row.regionStartSeconds > .005)) error = "A pronunciation must stay at least 5 ms long";
            else
            {
                row.alignmentSeconds = std::clamp(row.alignmentSeconds, row.regionStartSeconds, row.regionEndSeconds);
                ok = state.session->setRow(id, row, error);
            }
        }
    }
    registrationEdited(ok, error);
}

void PianoRollComponent::registrationMouseDoubleClick(const juce::MouseEvent& event)
{
    auto& state = *registration;
    const auto seconds = std::clamp(double(event.position.x - 58.f) / pixelsPerSecond, 0.0, state.session->durationSeconds());
    const auto blobs = registrationLayout();
    const auto& rows = state.session->rows();
    juce::String error;
    // Melodyne separation semantics: double-click a separation removes it
    // (merge); double-click inside a blob creates one (split).
    for (const auto& blob : blobs)
    {
        const auto& row = rows[blob.row];
        if (row.connectedNextRegionId.isEmpty()) continue;
        if (std::abs(event.position.x - blob.bounds.getRight()) <= registrationEdgeGrip
            && event.position.y >= blob.bounds.getY() - 4.f && event.position.y <= blob.bounds.getBottom() + 4.f)
        {
            const bool ok = state.session->merge({row.materialRegionId, row.connectedNextRegionId}, error);
            if (ok) state.selected = {row.materialRegionId};
            registrationEdited(ok, error); return;
        }
    }
    for (auto it = blobs.rbegin(); it != blobs.rend(); ++it)
        if (it->bounds.contains(event.position))
        { registrationEdited(state.session->split({seconds}, error), error); return; }
}

void PianoRollComponent::registrationMouseMove(const juce::MouseEvent& event)
{
    auto& state = *registration;
    for (const auto& button : state.headerButtons)
        if (button.bounds.contains(event.position)) { setMouseCursor(juce::MouseCursor::PointingHandCursor); return; }
    const auto blobs = registrationLayout();
    const auto& rows = state.session->rows();
    for (auto it = blobs.rbegin(); it != blobs.rend(); ++it)
    {
        const auto& box = it->bounds;
        if (event.position.y < box.getY() - 4.f || event.position.y > box.getBottom() + 4.f) continue;
        const auto& row = rows[it->row];
        if (std::abs(event.position.x - box.getRight()) <= registrationEdgeGrip || std::abs(event.position.x - box.getX()) <= registrationEdgeGrip
            || (row.pronunciationKind!=PronunciationKind::transition && row.alignmentSeconds > row.regionStartSeconds && row.alignmentSeconds < row.regionEndSeconds
                && std::abs(event.position.x - timeToX(row.alignmentSeconds)) <= 4.f))
        { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); return; }
    }
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

bool PianoRollComponent::registrationKeyPressed(const juce::KeyPress& key)
{
    auto& state = *registration;
    juce::String error;
    const auto mods = key.getModifiers();
    const bool command = mods.isCtrlDown() || mods.isCommandDown();
    if(key.isKeyCode(juce::KeyPress::spaceKey)&&onRegistrationAudition){onRegistrationAudition();return true;}
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        if (state.drag != PianoRollRegistrationState::Drag::none) { state.drag = PianoRollRegistrationState::Drag::none; repaint(); return true; }
        if (onRegistrationExitRequested) onRegistrationExitRequested();
        return true;
    }
    if (command && key.getKeyCode() == 'S') { if (onRegistrationSaveRequested) onRegistrationSaveRequested(); return true; }
    if (command && (key.getKeyCode() == 'Y' || (key.getKeyCode() == 'Z' && mods.isShiftDown())))
    {
        if (!state.session->canRedo() && state.live && onRegistrationUndo) { onRegistrationUndo(true); return true; }
        const bool ok = state.session->redo(); registrationEdited(ok, {}); return true;
    }
    if (command && key.getKeyCode() == 'Z' && !state.session->canUndo() && state.live && onRegistrationUndo) { onRegistrationUndo(false); return true; }
    if (command && key.getKeyCode() == 'Z') { const bool ok = state.session->undo(); registrationEdited(ok, {}); return true; }
    if (key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey))
    {
        if (state.selected.empty()) return true;
        const bool ok = state.session->erase({state.selected.begin(), state.selected.end()}, error);
        if (ok) state.selected.clear();
        registrationEdited(ok, error); return true;
    }
    if (key.isKeyCode(juce::KeyPress::F2Key) || key.isKeyCode(juce::KeyPress::returnKey)) { registrationRename(); return true; }
    return true; // project shortcuts never act on hidden notes while registering
}

void PianoRollComponent::registrationEdited(bool ok, const juce::String& error)
{
    if (!registration) return;
    if (!ok && error.isNotEmpty() && onEditRejected) onEditRejected(error);
    // Drop selections whose pronunciation no longer exists.
    const auto& rows = registration->session->rows();
    for (auto it = registration->selected.begin(); it != registration->selected.end();)
        it = std::none_of(rows.begin(), rows.end(), [&](const auto& r) { return r.materialRegionId == *it; })
            ? registration->selected.erase(it) : std::next(it);
    if (ok && onRegistrationChanged) onRegistrationChanged();
    if (!registration) return;
    if (onRegistrationSelectionChanged) onRegistrationSelectionChanged();
    updateCanvasSize();
    repaint();
}

bool PianoRollComponent::registrationInputActive()const
{return !registrationInputIds.empty();}

bool PianoRollComponent::finishRegistrationInput(bool accept,int direction)
{
    if(!registrationInputActive())return true;
    const auto ids=registrationInputIds;
    if(accept&&registration)
    {
        juce::String error;const auto value=registrationInput.getText().trim();
        if(!value.isEmpty()&&!registration->session->nameSelection(ids,value,error))
        {
            registrationInputHint.setText(error,juce::dontSendNotification);
            registrationInputHint.setColour(juce::Label::textColourId,Palette::accentLight);
            registrationInput.grabKeyboardFocus();return false;
        }
    }
    registrationInputIds.clear();registrationInput.setVisible(false);registrationInputHint.setVisible(false);
    if(!registration||!accept)return true;
    registrationEdited(true,{});
    if(direction!=0)
    {
        auto rows=registration->session->rows();
        std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.regionStartSeconds<b.regionStartSeconds;});
        int at=direction>0?-1:int(rows.size());
        for(int i=0;i<int(rows.size());++i)if(registration->selected.count(rows[size_t(i)].materialRegionId))
            at=direction>0?std::max(i,at):std::min(i,at);
        at+=direction;
        if(at>=0&&at<int(rows.size())){registration->selected={rows[size_t(at)].materialRegionId};if(onRegistrationSelectionChanged)onRegistrationSelectionChanged();registrationRename();return true;}
    }
    grabKeyboardFocus();return true;
}

void PianoRollComponent::registrationRename()
{
    if (!registration || registration->selected.empty()) return;
    const auto ids=registrationSelection();const auto id=ids.front();
    const auto& rows = registration->session->rows();
    const auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.materialRegionId == id; });
    if (found == rows.end()) return;
    if(registrationInputActive()){registrationInput.grabKeyboardFocus();return;}
    registrationInputIds=ids;addAndMakeVisible(registrationInput);addAndMakeVisible(registrationInputHint);
    registrationInput.setComponentID("registration.inline");registrationInput.setMultiLine(false);
    registrationInput.setText(ids.size()>1||found->name=="-"?juce::String{}:found->name,false);
    registrationInput.onReturnKey=[this]{finishRegistrationInput(true);};
    registrationInput.onEscapeKey=[this]{finishRegistrationInput(false);grabKeyboardFocus();};
    registrationInput.advance=[this](int direction){finishRegistrationInput(true,direction);};
    registrationInputHint.setColour(juce::Label::backgroundColourId,Palette::panelRaised);
    registrationInputHint.setColour(juce::Label::textColourId,Palette::text);
    registrationInputHint.setText(ids.size()>1?strings.text("registration.batchPrompt").replace("{count}",juce::String(int(ids.size()))):strings.text("registration.inlineHint"),juce::dontSendNotification);
    auto area=getLocalBounds();
    if(auto* viewport=findParentComponentOfClass<juce::Viewport>())
    {
        const int x=int(timeToX(found->regionStartSeconds));area=viewport->getViewArea();
        if(x<area.getX()+58||x>area.getRight()-80)viewport->setViewPosition(std::max(0,x-100),area.getY());
        area=viewport->getViewArea();
    }
    area=area.withTrimmedLeft(62).reduced(6,0);const int w=std::min(area.getWidth(),ids.size()>1?540:310);
    const int x=std::clamp(int(timeToX(found->regionStartSeconds)),area.getX(),area.getRight()-w);
    registrationInput.setBounds(x,area.getY()+46,w,28);registrationInputHint.setBounds(x,area.getY()+74,w,ids.size()>1?44:26);
    registrationInput.toFront(true);registrationInput.grabKeyboardFocus();registrationInput.selectAll();repaint();
}

void PianoRollComponent::showRegistrationMenu(juce::Point<float> at, double seconds)
{
    auto& state = *registration;
    const auto blobs = registrationLayout();
    const auto& rows = state.session->rows();
    juce::String under;
    for (auto it = blobs.rbegin(); it != blobs.rend(); ++it) if (it->bounds.contains(at)) { under = it->id; break; }
    if (under.isNotEmpty() && !state.selected.count(under)) state.selected = {under};
    repaint();
    juce::PopupMenu menu;
    menu.addItem(regRename, strings.text("registration.rename") + " (F2)", !state.selected.empty());
    menu.addItem(regSplit, strings.text("registration.split"), under.isNotEmpty());
    if(std::none_of(rows.begin(),rows.end(),[&](const auto& row){return row.materialRegionId==under&&row.pronunciationKind==PronunciationKind::transition;}))
        menu.addItem(regSetP, strings.text("registration.setP"), under.isNotEmpty());
    menu.addItem(regMerge, strings.text("registration.merge"), state.selected.size() >= 2);
    menu.addItem(regDelete, strings.text("registration.delete") + " (Del)", !state.selected.empty());
    menu.addSeparator();
    menu.addItem(regSave, strings.text("registration.save") + " (Ctrl+S)", state.session->dirty()||state.session->provisional()||state.session->placementPending);
    menu.addItem(regClassic, strings.text("registration.classic"));
    menu.addItem(regBack, strings.text("registration.back") + " (Esc)");
    juce::Component::SafePointer<PianoRollComponent> safe(this);
    const auto session = state.session;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this)
            .withTargetScreenArea(juce::Rectangle<int>(localPointToGlobal(at.toInt()), localPointToGlobal(at.toInt())).withSize(1, 1)),
        [safe, session, under, seconds](int result)
        {
            if (!safe || !safe->registration || safe->registration->session != session || result == 0) return;
            auto& s = *safe->registration;
            juce::String error;
            switch (result)
            {
                case regRename: safe->registrationRename(); break;
                case regSplit: safe->registrationEdited(session->split({seconds}, error), error); break;
                case regMerge:
                {
                    const std::vector<juce::String> ids(s.selected.begin(), s.selected.end());
                    const bool ok = session->merge(ids, error);
                    if (ok) s.selected.clear();
                    safe->registrationEdited(ok, error); break;
                }
                case regDelete:
                {
                    const bool ok = session->erase({s.selected.begin(), s.selected.end()}, error);
                    if (ok) s.selected.clear();
                    safe->registrationEdited(ok, error); break;
                }
                case regSetP:
                {
                    const auto& current = session->rows();
                    const auto row = std::find_if(current.begin(), current.end(), [&](const auto& r) { return r.materialRegionId == under; });
                    if (row == current.end()||row->pronunciationKind==PronunciationKind::transition) break;
                    auto edited = *row; edited.alignmentSeconds = std::clamp(seconds, edited.regionStartSeconds, edited.regionEndSeconds);
                    safe->registrationEdited(session->setRow(under, edited, error), error); break;
                }
                case regSave: if (safe->onRegistrationSaveRequested) safe->onRegistrationSaveRequested(); break;
                case regClassic: if (safe->onRegistrationOpenClassic) safe->onRegistrationOpenClassic(); break;
                case regBack: if (safe->onRegistrationExitRequested) safe->onRegistrationExitRequested(); break;
                default: break;
            }
        });
}

int PianoRollComponent::diagnosticRegistrationBlobCount() const { return int(registrationLayout().size()); }
bool PianoRollComponent::diagnosticRegistrationMeasured() const { return registration && !registration->pitchPending && registration->pitch; }
std::optional<juce::Rectangle<float>> PianoRollComponent::diagnosticRegistrationBlob(const juce::String& regionId) const
{
    for (const auto& blob : registrationLayout()) if (blob.id == regionId) return blob.bounds;
    return std::nullopt;
}
std::optional<float> PianoRollComponent::diagnosticRegistrationPMarkerX(const juce::String& regionId) const
{
    if (!registration) return std::nullopt;
    for (const auto& row : registration->session->rows())
        if (row.materialRegionId == regionId && row.pronunciationKind!=PronunciationKind::transition && row.alignmentSeconds > row.regionStartSeconds && row.alignmentSeconds < row.regionEndSeconds)
            return timeToX(row.alignmentSeconds);
    return std::nullopt;
}
}
