#include "CommandLine.h"
#include <juce_events/juce_events.h>
#include <iostream>
#include <set>
#include <string_view>

namespace hachi::cli
{
void setCommandExitCode(int exitCode)
{
    juce::JUCEApplicationBase::getInstance()->setApplicationReturnValue(exitCode);
}

void scheduleCommandQuit()
{
    juce::MessageManager::callAsync([] { juce::JUCEApplicationBase::quit(); });
}

void completeCommand(int exitCode)
{
    setCommandExitCode(exitCode);
    scheduleCommandQuit();
}

bool dispatch(const juce::StringArray& arguments, Session& session)
{
    if (arguments.isEmpty() || !arguments[0].startsWith("--")) return false;
    const std::span<const Command> groups[] {
        applicationCommands(),
        libraryCommands(),
        editorCommands(),
        synthesisCommands(),
        nativeCommands(),
        otoCommands(),
        envelopeCommands(),
        noteCommands(),
        audioCommands(),
        pitchCommands(),
        voicebankCommands(),
        interchangeCommands(),
        timelineCommands()
    };
    const auto& name = arguments[0];
    if (name == "--list-commands")
    {
        // Discover commands from the same tables as the dispatcher, so
        // regression tools do not have to parse C++ control flow.
        juce::Array<juce::var> result;
        std::set<std::string_view> seen;
        for (auto group : groups)
            for (const auto& command : group)
            {
                if (!seen.insert(command.name).second)
                {
                    std::cerr << "Duplicate command " << command.name << std::endl;
                    completeCommand(2);
                    return true;
                }
                auto* row = new juce::DynamicObject();
                row->setProperty("name", command.name);
                row->setProperty("min_args", command.minArgs);
                row->setProperty("exact", command.exact);
                result.add(juce::var(row));
            }
        std::cout << juce::JSON::toString(juce::var(result), true) << std::endl;
        completeCommand(0);
        return true;
    }

    for (auto group : groups)
        for (const auto& command : group)
            if (name == command.name)
            {
                const auto count = arguments.size() - 1;
                if (count < command.minArgs || (command.exact && count != command.minArgs))
                {
                    std::cerr << command.name << " expects "
                              << (command.exact ? "exactly " : "at least ")
                              << command.minArgs << " argument(s)" << std::endl;
                    completeCommand(2);
                }
                else command.run(arguments, session);
                return true;
            }
    return false; // Preserve normal file opening, including paths with dashes.
}
}
