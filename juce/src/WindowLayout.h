#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>

namespace hachi::windowLayout
{
using Bounds = juce::Rectangle<int>;

// JUCE already reports userArea in logical coordinates, excluding the taskbar.
// The native frame follows the OS scale, independently of the editor's UI zoom.
inline Bounds clientArea(Bounds work, juce::BorderSize<int> frame, float zoom)
{
    const auto area = frame.multipliedBy(1.0 / zoom).subtractedFrom(work.reduced(8));
    return area.isEmpty() ? work : area;
}

inline juce::BorderSize<int> nativeFrame(const juce::Component& window)
{
    if (auto* peer = window.getPeer())
        if (const auto frame = peer->getFrameSizeIfPresent())
            return *frame;
    return {32, 8, 8, 8};
}

inline Bounds fit(Bounds wanted, Bounds area, bool centre)
{
    if (area.isEmpty()) return wanted;
    wanted.setSize(std::min(wanted.getWidth(), area.getWidth()),
                   std::min(wanted.getHeight(), area.getHeight()));
    if (centre) wanted.setCentre(area.getCentre());
    return wanted.constrainedWithin(area);
}

inline float dialogScale(Bounds content, Bounds available, float requested)
{
    if (content.isEmpty() || available.isEmpty()) return requested;
    return std::min({requested, float(available.getWidth()) / content.getWidth(),
                     float(available.getHeight()) / content.getHeight()});
}

// Keep the original panel (including fixed-height controls and the action row)
// as the window's direct content. JUCE scales painting and mouse input together.
class FittedDialog final : public juce::DialogWindow
{
public:
    FittedDialog(LaunchOptions& options, float scale)
        : DialogWindow(options.dialogTitle, options.dialogBackgroundColour,
                       options.escapeKeyTriggersCloseButton, true, scale)
    {
        setUsingNativeTitleBar(options.useNativeTitleBar);
        setResizable(options.resizable, options.useBottomRightCornerResizer);
        if (options.content.willDeleteObject())
            setContentOwned(options.content.release(), true);
        else
            setContentNonOwned(options.content.release(), true);
        setAlwaysOnTop(juce::WindowUtils::areThereAnyAlwaysOnTopWindows());
    }

    void closeButtonPressed() override { setVisible(false); }
};

inline juce::DialogWindow* createDialog(juce::DialogWindow::LaunchOptions& options)
{
    auto* anchor = options.componentToCentreAround;
    if (anchor == nullptr) anchor = juce::TopLevelWindow::getActiveTopLevelWindow();
    auto& desktop = juce::Desktop::getInstance();
    const auto& displays = desktop.getDisplays();
    const auto* display = anchor ? displays.getDisplayForRect(anchor->getScreenBounds()) : displays.getPrimaryDisplay();
    if (!display || !options.useNativeTitleBar) return options.create();

    const auto zoom = desktop.getGlobalScaleFactor();
    const auto work = display->userArea;
    const auto available = clientArea(work, {32, 8, 8, 8}, zoom);
    const auto requested = options.componentToCentreAround
        ? juce::Component::getApproximateScaleFactorForComponent(options.componentToCentreAround) : 1.0f;
    const auto content = options.content->getLocalBounds();
    const auto scale = dialogScale(content, available, requested);
    auto* dialog = scale < requested ? new FittedDialog(options, scale) : options.create();
    const auto area = clientArea(work, nativeFrame(*dialog), zoom) / scale;
    const auto centre = anchor ? anchor->getScreenBounds().getCentre() / scale : area.getCentre();
    dialog->setBounds(fit(content.withCentre(centre), area, false));
    return dialog;
}

inline juce::DialogWindow* launchDialog(juce::DialogWindow::LaunchOptions& options)
{
    auto* dialog = createDialog(options);
    dialog->enterModalState(true, nullptr, true);
    return dialog;
}
}
