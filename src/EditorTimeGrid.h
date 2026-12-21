#pragma once
#include "ProjectModel.h"

namespace hachi::editorGrid
{
inline double quarters(const ProjectData& project)
{
    auto text=project.gridDivision.trim().toLowerCase();
    const auto dotted=text.endsWithChar('.'),triplet=text.endsWithChar('t');
    if(dotted||triplet)text=text.dropLastCharacters(1);
    const auto slash=text.indexOfChar('/');
    const auto denominator=slash>=0?text.substring(slash+1).getIntValue():16;
    return std::max(1./256.,4./std::max(1,denominator)*(dotted?1.5:triplet?2./3.:1.));
}
inline double quantum(const ProjectData& project)
{
    return double(std::max(1,project.numerator))/std::max(1,project.denominator)/std::clamp(project.noteEditDivision,2,128);
}
inline double snap(const ProjectData& project,double t,double step)
{
    return std::max(0.,project.secondsForQuarterPosition(std::round(project.quarterPositionForSeconds(t)/step)*step));
}
inline double edgeDelta(const ProjectData& project,double start,double travel)
{
    const auto step=quantum(project),q=project.quarterPositionForSeconds(start);
    const auto dq=project.quarterPositionForSeconds(start+travel)-q;
    return project.secondsForQuarterPosition(q+std::round(dq/step)*step)-start;
}
}
