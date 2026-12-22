#pragma once
#include <juce_core/juce_core.h>
#include <memory>
#include <span>

namespace hachi
{
class AudioEngine;
namespace backend { class RenderService; }

namespace cli
{
// JUCE shuts down after an asynchronous command returns. The application
// owns these two services until then, never a temporary command handler.
struct Session
{
    std::unique_ptr<AudioEngine> audio;
    std::unique_ptr<backend::RenderService> renderer;
};

struct Command
{
    const char* name;
    int minArgs;  // Operands only, excluding the command itself.
    void (*run)(const juce::StringArray&, Session&);
    bool exact = false;
};

bool dispatch(const juce::StringArray&, Session&);
void completeCommand(int exitCode);
void setCommandExitCode(int exitCode);
void scheduleCommandQuit();

std::span<const Command> applicationCommands();
std::span<const Command> libraryCommands();
std::span<const Command> editorCommands();
std::span<const Command> synthesisCommands();
std::span<const Command> nativeCommands();
std::span<const Command> otoCommands();
std::span<const Command> envelopeCommands();
std::span<const Command> noteCommands();
std::span<const Command> audioCommands();
std::span<const Command> pitchCommands();
std::span<const Command> voicebankCommands();
std::span<const Command> interchangeCommands();
std::span<const Command> timelineCommands();
}
}
