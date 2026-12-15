#pragma once

#include <QUrl>

#include <optional>

// Terminal output, including OSC 7, is untrusted. A report may only select an
// already-known in-memory preview. Never pass it to a URL opener, job or PTY.
class SshDirectoryReport final {
public:
    explicit SshDirectoryReport(const QString &host)
    {
        QUrl endpoint;
        endpoint.setHost(host);
        m_host = endpoint.authority(QUrl::FullyEncoded);
    }

    // No report vs. an invalid report (clear any previous preview). Consume
    // chunks incrementally, including a split ESC \ terminator, with a bound.
    std::optional<QString> feed(const QString &text)
    {
        std::optional<QString> last;
        for (const QChar ch : text) {
            switch (m_state) {
            case Plain:
                if (ch == u'\033') m_state = Escape;
                break;
            case Escape:
                if (ch == u']') m_state = Command;
                else if (ch == u'P' || ch == u'_' || ch == u'^' || ch == u'X') m_state = Ignore;
                else m_state = ch == u'\033' ? Escape : Plain;
                break;
            case Command:
                m_state = ch == u'7' ? Seven : skip(ch);
                break;
            case Seven:
                m_state = ch == u';' ? Payload : skip(ch);
                break;
            case Payload:
                if (ch == u'\007') {
                    last = finish();
                } else if (ch == u'\033') {
                    m_state = End;
                } else if (m_payload.size() >= 12352 || ch.category() == QChar::Other_Control) {
                    last = QString();
                    m_payload.clear();
                    m_state = Ignore;
                } else {
                    m_payload += ch;
                }
                break;
            case End:
                if (ch == u'\\') {
                    last = finish();
                } else {
                    last = QString();
                    m_payload.clear();
                    m_state = skip(ch);
                }
                break;
            case Ignore:
                m_state = skip(ch);
                break;
            case IgnoreEnd:
                m_state = ch == u'\\' ? Plain : skip(ch);
                break;
            }
        }
        return last;
    }

    static bool validPath(const QString &path)
    {
        if (!path.startsWith(u'/') || path.contains(QStringLiteral("//")) ||
            path.contains(u'\\') || path.contains(QChar::ReplacementCharacter) ||
            !path.isValidUtf16() || path.toUtf8().size() > 4096)
            return false;
        for (const auto code : path.toUcs4()) {
            const auto type = QChar::category(code);
            if (type == QChar::Other_Control || type == QChar::Other_Format ||
                type == QChar::Separator_Line || type == QChar::Separator_Paragraph)
                return false;
        }
        const auto parts = path.split(u'/');
        return !parts.contains(QStringLiteral(".")) && !parts.contains(QStringLiteral(".."));
    }

private:
    enum State { Plain, Escape, Command, Seven, Payload, End, Ignore, IgnoreEnd };
    static State skip(QChar ch)
    {
        return ch == u'\007' ? Plain : ch == u'\033' ? IgnoreEnd : Ignore;
    }
    QString finish()
    {
        m_state = Plain;
        QString uri;
        uri.swap(m_payload);
        if (m_host.isEmpty() || !uri.startsWith(QStringLiteral("file://")) ||
            uri.mid(7, uri.indexOf(u'/', 7) - 7).compare(m_host, Qt::CaseInsensitive) != 0 ||
            uri.contains(QStringLiteral("%2f"), Qt::CaseInsensitive))
            return {};
        const auto url = QUrl(uri, QUrl::StrictMode);
        if (!url.isValid() || url.hasQuery() || url.hasFragment() ||
            url.authority(QUrl::FullyEncoded) != m_host || !validPath(url.path()))
            return {};
        return url.adjusted(QUrl::StripTrailingSlash).path();
    }
    State m_state = Plain;
    QString m_host;
    QString m_payload;
};
