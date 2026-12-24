#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>
#include <cmath>

namespace hachi::windowLayout
{
using Bounds = juce::Rectangle<int>;

// JUCE already reports userArea in logical coordinates, excluding the taskbar.
// The native frame follows the OS scale, independently of the editor's UI zoom.
inline Bounds clientArea(Bounds work, juce::BorderSize<int> frame, float zoom)
{
    if(work.isEmpty())return work;
    if(!std::isfinite(zoom)||zoom<=0.f)zoom=1.f;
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
    if(!std::isfinite(requested)||requested<=0.f)requested=1.f;
    if (content.isEmpty() || available.isEmpty()) return requested;
    return std::min({requested, float(available.getWidth()) / content.getWidth(),
                     float(available.getHeight()) / content.getHeight()});
}

// Transform the two edges separately, rounding towards the work area. Rounding
// a width independently of a negative origin can push a nested dialog offscreen.
inline Bounds dialogBounds(Bounds content,Bounds available,float scale,juce::Point<int> centre)
{
    if(available.isEmpty()||!std::isfinite(scale)||scale<=0.f)return content;
    const auto left=int(std::ceil(available.getX()/double(scale)));
    const auto top=int(std::ceil(available.getY()/double(scale)));
    const auto right=int(std::floor(available.getRight()/double(scale)));
    const auto bottom=int(std::floor(available.getBottom()/double(scale)));
    const Bounds area(left,top,std::max(1,right-left),std::max(1,bottom-top));
    return fit(content.withCentre(centre/scale),area,false);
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

// An existing modeless editor can outlive the display it was opened on.
// Leave reachable windows alone, including intentionally straddled ones.
inline void revealTitleBar(juce::DialogWindow& window)
{
    if(window.isFullScreen()||window.isMinimised())return;
    auto& desktop=juce::Desktop::getInstance();
    const auto& screens=desktop.getDisplays();
    const auto rect=window.getScreenBounds();
    const auto* display=screens.getDisplayForRect(rect);
    if(!display||display->userArea.isEmpty()||rect.isEmpty())return;
    const auto frame=nativeFrame(window);
    const int height=std::max(1,frame.getTop());
    const Bounds title(rect.getX(),rect.getY()-height,rect.getWidth(),height);
    for(const auto& screen:screens.displays){
        const auto visible=screen.userArea.getIntersection(title);
        if(visible.getWidth()>=std::min(100,title.getWidth())&&visible.getHeight()>=std::min(12,height))return;
    }
    const auto area=clientArea(display->userArea,frame,desktop.getGlobalScaleFactor());
    const auto scale=juce::Component::getApproximateScaleFactorForComponent(&window);
    const auto next=dialogBounds(window.getLocalBounds(),area,scale,area.getCentre());
    window.setTopLeftPosition(next.getPosition());
}

inline juce::DialogWindow* createDialog(juce::DialogWindow::LaunchOptions& options)
{
    auto* anchor = options.componentToCentreAround;
    if (anchor == nullptr) anchor = juce::TopLevelWindow::getActiveTopLevelWindow();
    auto& desktop = juce::Desktop::getInstance();
    const auto& displays = desktop.getDisplays();
    const auto* display = anchor ? displays.getDisplayForRect(anchor->getScreenBounds()) : displays.getPrimaryDisplay();
    if (!display || display->userArea.isEmpty() || !options.useNativeTitleBar) return options.create();

    const auto zoom = desktop.getGlobalScaleFactor();
    const auto work = display->userArea;
    const auto available = clientArea(work, anchor?nativeFrame(*anchor):juce::BorderSize<int>(32,8,8,8), zoom);
    const auto requested = options.componentToCentreAround
        ? juce::Component::getApproximateScaleFactorForComponent(options.componentToCentreAround) : 1.0f;
    const auto content = options.content->getLocalBounds();
    const auto scale = dialogScale(content, available.reduced(1), requested);
    auto* dialog = scale < requested ? new FittedDialog(options, scale) : options.create();
    const auto area = clientArea(work, nativeFrame(*dialog), zoom);
    const auto centre = anchor ? anchor->getScreenBounds().getCentre() : area.getCentre();
    dialog->setBounds(dialogBounds(content,area,scale,centre));
    return dialog;
}

inline juce::DialogWindow* launchDialog(juce::DialogWindow::LaunchOptions& options)
{
    auto* dialog = createDialog(options);
    dialog->enterModalState(true, nullptr, true);
    return dialog;
}
}
