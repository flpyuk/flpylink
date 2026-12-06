#pragma once
#include <QHash>
#include <QPointer>
#include <QString>
#include <QList>

class SessionWindow;
class SshSessionPage;

// The desktop process owns every interactive SSH session. Both the main-window
// manager and the D-Bus/MCP surface consult this single registry.
class SessionManager final {
public:
    struct Entry {
        QPointer<SessionWindow> window;
        QPointer<SshSessionPage> page;
    };
    static SessionManager &instance() { static SessionManager manager; return manager; }
    void add(const QString &id, SessionWindow *window, SshSessionPage *page)
    { entries.insert(id, Entry{window, page}); }
    void remove(const QString &id) { entries.remove(id); }
    Entry find(const QString &id) const { return entries.value(id); }
    QList<Entry> all() const { return entries.values(); }
private:
    QHash<QString, Entry> entries;
};
