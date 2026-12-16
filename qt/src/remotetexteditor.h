#pragma once

#include <QDialog>
#include <QTemporaryDir>

class QAction;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QToolButton;

// This widget only handles UTF-8 bytes and a private, non-executable draft.
// It has no transport, credentials, HTML renderer or external program hooks.
class RemoteTextEditor final : public QDialog {
    Q_OBJECT
public:
    static constexpr int MaxBytes = 1024 * 1024;
    explicit RemoteTextEditor(QWidget *parent = nullptr);
    bool load(const QString &name, const QString &destination, const QByteArray &bytes, QString *error);
    QString draftPath() const;
    bool confirmedBytes(QByteArray *out) const;
    // Callee ends the pending upload on review, cancellation or invalid data.
    // On true the transport must revalidate the shown bytes before writing.
    bool confirmChangedFile(const QString &name, const QByteArray &bytes);
    QByteArray remoteHash() const { return m_remoteHash; }
    bool pending() const;
    bool busy() const { return m_busy; }
    void finishUpload(bool success, const QString &reason = {});

signals:
    void uploadRequested();

protected:
    void done(int result) override;

private:
    bool writeDraft(const QByteArray &bytes);
    bool saveDraft();
    void requestUpload();
    void updateState();
    void findText(bool backwards);
    QString currentText() const;
    void replaceText(bool all);
    void goToLine();
    static bool decodeText(const QByteArray &bytes, QString &text, bool &bom, bool &crlf, QString *error);
    static QString textFormat(const QString &text, bool bom, bool crlf);
    void compareDraft();
    void compareAgainst(const QString &before, const QString &remoteFormat = {});
    void showFind();
    void hideFind();

    QTemporaryDir m_directory;
    QPlainTextEdit *m_text = nullptr;
    QWidget *m_findBar = nullptr;
    QLineEdit *m_search = nullptr;
    QToolButton *m_case = nullptr;
    QWidget *m_replaceBar = nullptr;
    QLineEdit *m_replacement = nullptr;
    QAction *m_compare = nullptr;
    QString m_syncedText;
    QLabel *m_match = nullptr;
    QLabel *m_state = nullptr;
    QLabel *m_position = nullptr;
    QAction *m_save = nullptr;
    QAction *m_upload = nullptr;
    QString m_destination;
    QByteArray m_remoteHash;
    QByteArray m_draftHash;
    bool m_bom = false;
    bool m_crlf = false;
    bool m_busy = false;
    bool m_closing = false;
};
