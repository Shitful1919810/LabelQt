#pragma once

#include <QPointF>
#include <QSizeF>

#include <algorithm>

namespace labelqt::core {

// For automatic navigation only. Center a fitting axis; otherwise stop at the image edge.
inline QPointF boundedImageCenter(QPointF target, QSizeF displayed, QSizeF viewport)
{
    if (displayed.isEmpty() || viewport.isEmpty())
        return target;
    const auto constrain = [](double position, double visibleFraction) {
        const double half = 0.5 * std::min(1.0, visibleFraction);
        return std::clamp(position, half, 1.0 - half);
    };
    return {constrain(target.x(), viewport.width() / displayed.width()),
            constrain(target.y(), viewport.height() / displayed.height())};
}

} // namespace labelqt::core
