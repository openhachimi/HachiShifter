#pragma once
#include "../cli/CommandLine.h"
#include "../MainComponent.h"
#include <type_traits>

namespace hachi::cli
{
// Synchronous file-based checks use one path conversion and exit convention.
// A case that needs the message loop supplies its own callback instead.
template <auto Check, int FailureCode, typename... Files>
void finishCheck(const Files&... files)
{
    if constexpr (std::is_member_function_pointer_v<decltype(Check)>)
    {
        MainComponent editor;
        completeCommand((editor.*Check)(files...) ? 0 : FailureCode);
    }
    else completeCommand(Check(files...) ? 0 : FailureCode);
}

template <auto Check, int FailureCode = 4>
void fileCheck(const juce::StringArray& arguments, Session&)
{
    finishCheck<Check, FailureCode>(juce::File(arguments[1].unquoted()));
}

template <auto Check, int FailureCode = 4>
void twoFileCheck(const juce::StringArray& arguments, Session&)
{
    finishCheck<Check, FailureCode>(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()));
}
}
