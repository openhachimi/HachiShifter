#include "MainComponent.h"
#include "StartupLog.h"
#include "WindowLayout.h"
#include "backend/DiffSingerRenderer.h"
#include "backend/NsfHifiganRenderer.h"
#include "backend/UtauRenderer.h"
#include "cli/CommandLine.h"
#include <iostream>

namespace hachi
{
class HachiShifterApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "HachiShifter Next"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& commandLine) override
    {
        startupLog("Application: initialise " + getApplicationVersion());
        auto arguments = juce::StringArray::fromTokens(commandLine, true);
        if (cli::dispatch(arguments, commands)) return;
        mainWindow = std::make_unique<MainWindow>(getApplicationName());
        if (!arguments.isEmpty())
            // Unquoted like every other path taken from the command line:
            // a quoted argument keeps its quotes here, and the file simply
            // was not found.
            mainWindow->openFile(juce::File(arguments[0].unquoted()));
        mainWindow->startProjectRecovery();
    }

    void shutdown() override
    {
        mainWindow.reset();
        commands.renderer.reset();
        commands.audio.reset();
        backend::DiffSingerRenderer::shutdown();
        backend::NsfHifiganRenderer::shutdown();
        backend::UtauRenderer::shutdownHfDaemon();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr)
        {
            mainWindow->requestClose([this] { quit(); });
            return;
        }
        quit();
    }

private:
    class MainWindow final : public juce::DocumentWindow, private juce::AsyncUpdater
    {
    public:
        explicit MainWindow(const juce::String& name)
            : DocumentWindow(name, Palette::background, DocumentWindow::allButtons, false)
        {
            setUsingNativeTitleBar(true);
            startupLog("MainWindow: constructed, creating editor");
            std::cerr << "startup: creating editor" << std::endl;
            auto content = std::make_unique<MainComponent>();
            const auto preferred = content->getLocalBounds();
            const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            const auto work = display ? display->userArea : preferred;
            setBounds(windowLayout::fit(preferred, work, true));
            setContentOwned(content.release(), false);
            startupLog("MainWindow: editor created");
            std::cerr << "startup: editor created" << std::endl;
            startupLog("MainWindow: setResizable begin");
            setResizable(true, false);
            startupLog("MainWindow: addToDesktop begin");
            addToDesktop(getDesktopWindowStyleFlags());
            startupLog("MainWindow: native peer created");
            fitToDisplay(work, preferred, true);
            if (auto* editor = dynamic_cast<MainComponent*>(getContentComponent()))
                editor->applyRenderingPreference();
            setVisible(true);
            if (auto* editor = dynamic_cast<MainComponent*>(getContentComponent())) editor->startLiveMcp();
            startupLog("MainWindow: visible");
            juce::MessageManager::callAsync([] { startupLog("Application: message loop responsive"); });
            std::cerr << "startup: window visible" << std::endl;
        }

        ~MainWindow() override { cancelPendingUpdate(); }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

        void openFile(const juce::File& file)
        {
            if (auto* component = dynamic_cast<MainComponent*>(getContentComponent()))
                component->openExternalFile(file);
        }



        void startProjectRecovery()
        {
            if (auto* component=dynamic_cast<MainComponent*>(getContentComponent())) component->startProjectRecovery();
        }

        void requestClose(std::function<void()> approved)
        {
            if (auto* component = dynamic_cast<MainComponent*>(getContentComponent()))
                component->requestClose(std::move(approved));
            else if (approved)
                approved();
        }

    private:
        void fitToDisplay(windowLayout::Bounds work, windowLayout::Bounds wanted, bool centre)
        {
            if (work.isEmpty()) return;
            lastWorkArea = work;
            const auto area = windowLayout::clientArea(work, windowLayout::nativeFrame(*this), getDesktopScaleFactor());
            setResizeLimits(std::min(900, area.getWidth()), std::min(560, area.getHeight()), 8192, 8192);
            setBounds(windowLayout::fit(wanted, area, centre));
        }

        void parentSizeChanged() override
        {
            DocumentWindow::parentSizeChanged();
            if (isVisible()) triggerAsyncUpdate();
        }

        void moved() override
        {
            DocumentWindow::moved();
            // A monitor change may also change the native frame. Let the OS finish
            // moving the window before adjusting it, and leave ordinary drags alone.
            if (isVisible() && !isMinimised() && getParentMonitorArea() != lastWorkArea)
                triggerAsyncUpdate();
        }

        void handleAsyncUpdate() override
        {
            if (isVisible() && !isFullScreen() && !isMinimised())
                fitToDisplay(getParentMonitorArea(), getBounds(), false);
        }

        windowLayout::Bounds lastWorkArea;
    };

    std::unique_ptr<MainWindow> mainWindow;
    cli::Session commands;
};
}

START_JUCE_APPLICATION(hachi::HachiShifterApplication)
