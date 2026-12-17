#pragma once

#include <QDialog>
#include <QStringList>

#include "profiledocument.h"

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QScrollArea;
class QTabWidget;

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
    void buildSshTab();
    void buildRdpTab();
    void loadFields();
    void loadAdvancedFields();
    bool usesPrivateKey() const;
    bool usesPassword() const;
    void showFieldError(QWidget *field, const QString &message);
    bool updateSecret(const QString &path, const QString &key,
                      const QString &value, bool remove, QString *error);

    ProfileDocument m_document;
    QString m_originalPath;
    QString m_savedPath;

    QTabWidget *m_tabs = nullptr;
    int m_sshTabIndex = -1;
    int m_rdpTabIndex = -1;
    QFormLayout *m_form = nullptr;
    QFormLayout *m_sshOptions = nullptr;
    QScrollArea *m_basicScroll = nullptr;
    QLabel *m_protocolHint = nullptr;
    QLabel *m_fieldError = nullptr;
    QLineEdit *m_name = nullptr;
    QComboBox *m_group = nullptr;
    QLineEdit *m_labels = nullptr;
    QComboBox *m_protocol = nullptr;
    QComboBox *m_proxyMode = nullptr;
    QLineEdit *m_proxyAddress = nullptr;
    QLineEdit *m_server = nullptr;
    QLineEdit *m_username = nullptr;
    QLineEdit *m_password = nullptr;
    QLineEdit *m_domain = nullptr;
    QComboBox *m_sshAuth = nullptr;
    QLineEdit *m_privateKey = nullptr;

    QLineEdit *m_sshCert = nullptr;
    QLineEdit *m_runLine = nullptr;
    QLineEdit *m_sshExec = nullptr;
    QLineEdit *m_proxyCommand = nullptr;
    QLineEdit *m_keyPassphrase = nullptr;
    QCheckBox *m_rememberKeyPassphrase = nullptr;
    bool m_initiallyRememberedKey = false;
    QCheckBox *m_sshCompression = nullptr;
    QCheckBox *m_strictHostKey = nullptr;
    QCheckBox *m_x11Forward = nullptr;
    QCheckBox *m_copyOnSelect = nullptr;
    QCheckBox *m_allowSshRsa = nullptr;
    QCheckBox *m_sshForgetPassword = nullptr;

    QLineEdit *m_rdpDrive = nullptr;
    QLineEdit *m_rdpResolution = nullptr;
    QLineEdit *m_monitorIds = nullptr;
    QLineEdit *m_gatewayServer = nullptr;
    QLineEdit *m_gatewayUsername = nullptr;
    QLineEdit *m_gatewayDomain = nullptr;
    QLineEdit *m_clientName = nullptr;
    QLineEdit *m_rdpExec = nullptr;
    QLineEdit *m_rdpExecPath = nullptr;
    QCheckBox *m_multimon = nullptr;
    QCheckBox *m_forceMultimon = nullptr;
    QCheckBox *m_span = nullptr;
    QCheckBox *m_sharePrinter = nullptr;
    QCheckBox *m_shareSmartcard = nullptr;
    QCheckBox *m_disableClipboard = nullptr;
    QCheckBox *m_ignoreCertificate = nullptr;
    QCheckBox *m_autoReconnect = nullptr;
    QCheckBox *m_multitransport = nullptr;
    QCheckBox *m_websockets = nullptr;
    QCheckBox *m_allowEmptyPassword = nullptr;
    QCheckBox *m_rdpForgetPassword = nullptr;
};