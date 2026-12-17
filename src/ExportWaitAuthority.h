#pragma once

#include <juce_core/juce_core.h>

namespace hachi
{
// One authority for "an export currently holds this project".
//
// The export is one operation with two phases: the queued wait for the song's
// audio to be prepared, and the write itself. `startExport` raises the state
// before either phase can start, and only the code that ends the export lowers
// it -- a queued cancel, or a finished write. So one predicate answers for both
// phases, which is what every gate needs: "may a project edit start now?".
//
// The condition used to be hand-written at each site, which meant a phase added
// to the export had to be remembered at every one of them; a missed site is
// either "the export can be edited out from under itself" or "the click did
// nothing". Sites ask this instead, and keep their own extra conditions
// (sourceEditActive, importInProgress, a dialogs gate, ...) inline, because
// those differ per action and are none of the export's business.
//
// HACHI_UI_EXPORT_WAIT_AUTHORITY=0 restores the inline per-site read.
[[nodiscard]] inline bool exportWaitAuthorityEnabled()
{
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable(
            "HACHI_UI_EXPORT_WAIT_AUTHORITY", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

// `exportWriting` belongs to the state: the writer owns the pass from
// `startExport` until the finished write clears the wait, so the two terms are
// true together (`startExport` raises the wait before the writer can start,
// `finishAsyncExport` clears the wait after the writer has ended). Keeping both
// in the predicate makes that ownership explicit instead of assumed.
[[nodiscard]] inline bool exportHoldsProject(bool exportWaitingForRender,
                                            bool exportWriting) noexcept
{
    return exportWaitingForRender || exportWriting;
}
}
