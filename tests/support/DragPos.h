#pragma once

// Where a test's drag event happens, in the type the running Qt's drag
// event constructors want: Qt 6.12 added ones taking QPointF and deprecated
// those taking QPoint, which are all an older Qt has. Header-only.

#include <QPoint>
#include <QPointF>
#include <QtGlobal>

namespace testdrag {

#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
inline QPointF pos(QPoint p) { return QPointF(p); }
#else
inline QPoint pos(QPoint p) { return p; }
#endif

} // namespace testdrag
