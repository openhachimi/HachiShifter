#pragma once
#include "ProjectModel.h"

namespace hachi
{
// Audio-backed imports must retain their sounding lanes, unlike score-only
// MIDI/UST imports. Freeze just the score before the import optimisers run.
void attachImportedScoreReferences(ProjectData&);
}
