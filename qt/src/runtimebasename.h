#pragma once

#include <QFileInfo>

// Arch installs the GUI and its private helpers under their branded names.
// Source builds and older layouts keep the original sibling names.
inline QString runtimeBaseName(const QString &executable)
{
    const auto name = QFileInfo(executable).fileName();
    return name == QStringLiteral("flpylink") || name == QStringLiteral("flpylink-mcp")
        ? QStringLiteral("flpylink") : QStringLiteral("remmina-qt");
}
