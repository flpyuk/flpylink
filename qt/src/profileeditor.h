#pragma once

#include <QDialog>
#include <QStringList>

#include "profiledocument.h"

class QComboBox;
class QFormLayout;
class QLineEdit;

class ProfileEditor final : public QDialog {
    Q_OBJECT

public:
    explicit ProfileEditor(const QString &filePath,
                           const QStringList &groups,
                           QWidget *parent = nullptr);
    QString savedPath() const { return m_savedPath; }

private slots:
    void saveProfile();
    void updateProtocolUi();
    void choosePrivateKey();

private:
    void buildUi(const QStringList &groups);
    void loadFields();

    ProfileDocument m_document;
    QString m_originalPath;
    QString m_savedPath;    QFormLayout *m_form = nullptr;
    QLineEdit *m_name = nullptr;
    QComboBox *m_group = nullptr;
    QComboBox *m_protocol = nullptr;
    QLineEdit *m_server = nullptr;
    QLineEdit *m_username = nullptr;
    QLineEdit *m_domain = nullptr;
    QComboBox *m_sshAuth = nullptr;
    QLineEdit *m_privateKey = nullptr;
};