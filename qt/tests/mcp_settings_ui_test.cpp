#include "preferencesdialog.h"
#include <QApplication>
#include <QClipboard>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    PreferencesDialog dialog;
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *config = dialog.findChild<QPlainTextEdit *>(QStringLiteral("remminaMcpConfig"));
    auto *copy = dialog.findChild<QPushButton *>(QStringLiteral("copyMcpConfiguration"));
    if (!tabs || !config || !copy || !copy->isEnabled() || !config->isReadOnly()) return 1;
    bool found = false;
    for (int i = 0; i < tabs->count(); ++i)
        if (tabs->tabText(i).contains(QStringLiteral("MCP"))) found = true;
    if (!found) return 2;
    const QJsonDocument settings = QJsonDocument::fromJson(config->toPlainText().toUtf8());
    const QJsonObject entry = settings.object().value(QStringLiteral("mcpServers")).toObject()
        .value(QStringLiteral("flpylink")).toObject();
    if (entry.value(QStringLiteral("command")).toString().isEmpty() ||
        entry.value(QStringLiteral("args")).toArray() != QJsonArray{QStringLiteral("mcp")}) return 3;
    copy->click();
    if (app.clipboard()->text() != config->toPlainText()) return 4;
    return 0;
}
