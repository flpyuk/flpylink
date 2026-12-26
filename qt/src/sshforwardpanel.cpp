#include "sshforwardpanel.h"
#include "dialogchrome.h"
#include "profiletypes.h"

#include <QCryptographicHash>
#include <QDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
QString hostName(QString text, bool addressOnly)
{
    text = text.trimmed();
    if (text.startsWith('[') && text.endsWith(']')) text = text.mid(1, text.size() - 2);
    if (text.isEmpty() || text.size() > 253 || text.contains('%')) return {};
    QHostAddress ip;
    if (ip.setAddress(text)) return ip.toString();
    if (addressOnly) return {};
    // SSH's forwarding grammar also accepts Unix-domain socket paths.
    // Accept only canonical IP literals and DNS names in these TCP fields.
    const auto dns = QUrl::toAce(text);
    if (dns.isEmpty() || dns.startsWith('-')) return {};
    for (const char c : dns)
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '.' &&
            c != '-' && c != '_')
            return {};
    return QString::fromLatin1(dns);
}

QString endpoint(const QString &host, int port)
{
    return (host.contains(':') ? '[' + host + ']' : host) + ':' + QString::number(port);
}

QString settingsKey(const RemminaProfile &profile)
{
    if (profile.filePath.isEmpty()) return {};
    // Do not auto-start rules after a profile is redirected to a different
    // host, user or route. Store only a digest of the connection identity.
    const auto identity = QJsonDocument(QJsonArray{profile.filePath, profile.server, profile.username,
                                                   profile.proxy, profile.sshProxyCommand})
                              .toJson(QJsonDocument::Compact);
    return "ssh/forwards/" +
           QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}

using Glyph = WorkspaceIcons::Glyph;
}

struct SshForwardPanel::Rule {
    QString kind = "L";
    QString bind = "127.0.0.1";
    int port = 8080;
    QString target = "127.0.0.1";
    int destination = 8080;
    bool automatic = false;
    bool running = false;
    QProcess *pending = nullptr;
    QString error;

    bool valid() const
    {
        return !bind.isEmpty() && port > 0 && port <= 65535 &&
               (kind == "D" || ((kind == "L" || kind == "R") && !target.isEmpty() && destination > 0 &&
                                destination <= 65535));
    }
    QString listen() const { return endpoint(bind, port); }
    QString spec() const { return kind == "D" ? listen() : listen() + ':' + endpoint(target, destination); }
    QJsonObject toJson() const
    {
        return {{"kind", kind},
                {"bind", bind},
                {"port", port},
                {"target", target},
                {"destination", destination},
                {"automatic", automatic}};
    }
};

SshForwardPanel::SshForwardPanel(const RemminaProfile &profile, QWidget *parent)
    : QWidget(parent), m_settingsKey(settingsKey(profile))
{
    setObjectName("sshForwardPanel");
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setForegroundRole(QPalette::Text);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 5, 6, 4);
    layout->setSpacing(4);
    auto *bar = new QHBoxLayout;
    bar->setSpacing(4);
    auto *title = new QLabel(tr("端口转发"), this);
    auto bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    bar->addWidget(title);
    bar->addStretch();
    auto tool = [this, bar](const char *name, const QString &text, Glyph glyph) {
        auto *button = new QToolButton(this);
        button->setObjectName(name);
        button->setText(text);
        button->setToolTip(text);
        button->setAccessibleName(text);
        button->setIcon(WorkspaceIcons::icon(glyph));
        button->setIconSize({16, 16});
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        button->setStyleSheet(
            QStringLiteral("QToolButton { border: 1px solid transparent; padding: 4px; border-radius: 6px; }"
                           "QToolButton:hover, QToolButton:focus { background: palette(alternate-base);"
                           " border-color: palette(midlight); }"));
        bar->addWidget(button);
        return button;
    };
    auto *add = tool("forwardAdd", tr("新建"), Glyph::Document);
    m_toggle = tool("forwardToggle", tr("启动"), Glyph::Connect);
    m_edit = tool("forwardEdit", tr("编辑"), Glyph::Edit);
    m_delete = tool("forwardDelete", tr("删除"), Glyph::Close);
    auto *collapse = tool("forwardCollapse", tr("折叠端口转发"), Glyph::Up);
    collapse->setToolButtonStyle(Qt::ToolButtonIconOnly);
    collapse->setArrowType(Qt::DownArrow);
    layout->addLayout(bar);

    m_table = new QTableWidget(0, 5, this);
    m_table->setObjectName("forwardRules");
    m_table->setAccessibleName(tr("当前 SSH 会话的端口转发规则"));
    m_table->setHorizontalHeaderLabels({tr("类型"), tr("监听地址"), tr("目标"), tr("自动"), tr("状态")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setFrameShape(QFrame::NoFrame);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(true);
    m_table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(qMax(29, fontMetrics().height() + 10));
    auto *header = m_table->horizontalHeader();
    header->setHighlightSections(false);
    header->setStyleSheet(QStringLiteral(
        "QHeaderView::section { border: none; background: palette(alternate-base); padding: 4px; }"));
    header->setMinimumSectionSize(58);
    header->setSectionResizeMode(QHeaderView::ResizeToContents);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    header->setSectionResizeMode(2, QHeaderView::Stretch);
    WorkspaceChrome::scrollBar(m_table->verticalScrollBar());
    WorkspaceChrome::scrollBar(m_table->horizontalScrollBar());
    layout->addWidget(m_table, 1);
    m_empty = new QLabel(tr("点击「新建」添加本地转发、远程转发或动态 SOCKS 代理。"), this);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    layout->addWidget(m_empty, 1);
    m_hint = new QLabel(this);
    m_hint->setObjectName("forwardHint");
    m_hint->setWordWrap(true);
    m_hint->setTextFormat(Qt::PlainText);
    layout->addWidget(m_hint);

    connect(add, &QToolButton::clicked, this, [this] { editRule(-1); });
    connect(m_edit, &QToolButton::clicked, this, [this] { editRule(m_table->currentRow()); });
    connect(m_delete, &QToolButton::clicked, this, &SshForwardPanel::removeSelected);
    connect(m_toggle, &QToolButton::clicked, this, [this] { request(m_table->currentRow()); });
    connect(collapse, &QToolButton::clicked, this, &SshForwardPanel::collapseRequested);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { editRule(row); });
    connect(m_table, &QTableWidget::currentCellChanged, this, [this] { refresh(); });
    loadRules();
    refresh();
}

SshForwardPanel::~SshForwardPanel()
{
    blockSignals(true);
    stopAll();
}

void SshForwardPanel::loadRules()
{
    if (m_settingsKey.isEmpty()) return;
    m_saved = QSettings().value(m_settingsKey).toByteArray();
    const auto rules = QJsonDocument::fromJson(m_saved).array();
    for (const auto &value : rules) {
        const auto json = value.toObject();
        Rule rule;
        rule.kind = json.value("kind").toString();
        rule.bind = hostName(json.value("bind").toString(), true);
        rule.port = json.value("port").toInt();
        rule.target = hostName(json.value("target").toString(), false);
        rule.destination = json.value("destination").toInt();
        rule.automatic = json.value("automatic").toBool();
        if (rule.valid()) m_rules.append(rule);
    }
}

bool SshForwardPanel::saveRules()
{
    if (m_settingsKey.isEmpty()) return true;
    QSettings settings;
    if (settings.value(m_settingsKey).toByteArray() != m_saved) {
        m_hint->setText(tr("其他会话已修改此配置的转发规则。请重新打开连接后再编辑。"));
        return false;
    }
    QJsonArray rows;
    for (const auto &rule : std::as_const(m_rules)) rows.append(rule.toJson());
    const auto json = QJsonDocument(rows).toJson(QJsonDocument::Compact);
    settings.setValue(m_settingsKey, json);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        m_hint->setText(tr("无法保存转发规则。请检查本机设置文件的写入权限。"));
        return false;
    }
    m_saved = json;
    return true;
}

void SshForwardPanel::editRule(int row)
{
    if (row >= m_rules.size() || (row >= 0 && (m_rules[row].running || m_rules[row].pending))) return;
    const auto old = row < 0 ? Rule{} : m_rules.at(row);
    auto *dialog = new QDialog(this);
    dialog->setObjectName("forwardDialog");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(row < 0 ? tr("新建端口转发") : tr("编辑端口转发"));
    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(12);
    auto *form = new QFormLayout;
    form->setVerticalSpacing(10);
    auto *kind = new DialogChrome::Combo(dialog);
    kind->setObjectName("forwardKind");
    kind->addItem(tr("本地转发"), "L");
    kind->addItem(tr("远程转发"), "R");
    kind->addItem(tr("动态代理 · SOCKS"), "D");
    kind->setCurrentIndex(kind->findData(old.kind));
    form->addRow(tr("类型"), kind);
    auto *address = new DialogChrome::Combo(dialog);
    address->setObjectName("forwardBind");
    address->setEditable(true);
    address->addItems({"127.0.0.1", "::1", "0.0.0.0", "::"});
    address->setCurrentText(old.bind);
    form->addRow(tr("监听 IP"), address);
    auto portField = [dialog](const char *name, int value) {
        auto *spin = new QSpinBox(dialog);
        spin->setObjectName(name);
        spin->setRange(1, 65535);
        spin->setValue(value);
        spin->setMinimumHeight(32);
        return spin;
    };
    auto *port = portField("forwardPort", old.port);
    form->addRow(tr("监听端口"), port);
    auto *target = new QLineEdit(old.target, dialog);
    target->setObjectName("forwardTarget");
    target->setMaxLength(253);
    form->addRow(tr("目标主机"), target);
    auto *destination = portField("forwardDestination", old.destination);
    form->addRow(tr("目标端口"), destination);
    layout->addLayout(form);
    auto *automatic = new DialogChrome::Check(tr("手动打开此 SSH 连接时自动启动"), dialog);
    automatic->setObjectName("forwardAuto");
    automatic->setChecked(old.automatic);
    automatic->setVisible(!m_settingsKey.isEmpty());
    layout->addWidget(automatic);
    auto *status = new QLabel(dialog);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setObjectName("forwardValidation");
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
    buttons->button(QDialogButtonBox::Save)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    layout->addWidget(buttons);
    DialogChrome::finish(buttons);
    DialogChrome::fields(dialog);
    const auto update = [=, this] {
        const auto mode = kind->currentData().toString();
        form->setRowVisible(target, mode != "D");
        form->setRowVisible(destination, mode != "D");
        QString message = mode == "D"   ? tr("在本地监听 SOCKS 代理，通过 SSH 服务器访问目标。")
                          : mode == "L" ? tr("在本地监听，由 SSH 服务器访问目标主机。")
                                        : tr("在远端监听，由本机访问目标主机。监听范围受服务器设置影响。");
        const auto bind = hostName(address->currentText(), true);
        if (!bind.isEmpty() && !QHostAddress(bind).isLoopback())
            message += tr(" 非回环地址可能允许其他设备访问此端口。");
        status->setText(message);
    };
    connect(kind, &QComboBox::currentIndexChanged, dialog, update);
    connect(address, &QComboBox::currentTextChanged, dialog, update);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [=, this] {
        Rule rule;
        rule.kind = kind->currentData().toString();
        rule.bind = hostName(address->currentText(), true);
        rule.port = port->value();
        rule.target = rule.kind == "D" ? QString{} : hostName(target->text(), false);
        rule.destination = rule.kind == "D" ? 0 : destination->value();
        rule.automatic = automatic->isChecked();
        if (!rule.valid()) {
            status->setText(tr("请输入有效的监听 IP 和目标主机名或 IP，不要填写网址、路径或账号。"));
            return;
        }
        for (int i = 0; i < m_rules.size(); ++i) {
            const auto &prior = m_rules[i];
            if (i != row && prior.listen() == rule.listen() && (prior.kind == "R") == (rule.kind == "R")) {
                status->setText(tr("此监听地址和端口已有规则，请更换端口。"));
                return;
            }
        }
        if (row >= 0 && (m_rules[row].running || m_rules[row].pending)) return;
        if (row < 0) m_rules.append(rule);
        else m_rules[row] = rule;
        if (!saveRules()) {
            if (row < 0) m_rules.removeLast();
            else m_rules[row] = old;
            status->setText(m_hint->text());
            return;
        }
        dialog->accept();
        refresh();
        m_table->selectRow(row < 0 ? int(m_rules.size()) - 1 : row);
    });
    update();
    dialog->resize(416, dialog->sizeHint().height());
    dialog->open();
}

void SshForwardPanel::removeSelected()
{
    const int row = m_table->currentRow();
    if (row < 0 || m_rules[row].running || m_rules[row].pending) return;
    auto *box = new QMessageBox(QMessageBox::Question, tr("删除转发规则"),
                                tr("删除监听 %1 的规则？").arg(m_rules[row].listen()),
                                QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setDefaultButton(QMessageBox::Cancel);
    connect(box, &QMessageBox::finished, this, [this, row](int answer) {
        if (answer != QMessageBox::Yes || row >= m_rules.size() || m_rules[row].running ||
            m_rules[row].pending)
            return;
        const auto old = m_rules.takeAt(row);
        if (!saveRules()) m_rules.insert(row, old);
        else refresh();
    });
    box->open();
}

void SshForwardPanel::setControlPath(const QString &path)
{
    if (path == m_controlPath) return;
    stopAll();
    m_controlPath = path;
}

void SshForwardPanel::setConnected(bool connected, bool allowAutoStart)
{
    if (!connected) {
        stopAll();
        return;
    }
    if (m_connected) return;
    m_connected = true;
    refresh();
    // A second tab may have disabled auto-start since this tab was created.
    if (!allowAutoStart || m_settingsKey.isEmpty() ||
        QSettings().value(m_settingsKey).toByteArray() != m_saved)
        return;
    for (int i = 0; i < m_rules.size(); ++i)
        if (m_rules.at(i).automatic) request(i);
}

void SshForwardPanel::stopAll()
{
    m_connected = false;
    for (auto &rule : m_rules) {
        if (rule.pending) {
            rule.pending->disconnect(this);
            rule.pending->kill();
            rule.pending->deleteLater();
            rule.pending = nullptr;
        }
        rule.running = false;
        rule.error.clear();
    }
    refresh();
}

void SshForwardPanel::request(int row)
{
    if (!m_connected || row < 0 || row >= m_rules.size()) return;
    auto &rule = m_rules[row];
    if (rule.pending || !rule.valid()) return;
    if (m_controlPath.isEmpty() || !QFileInfo::exists(m_controlPath)) {
        rule.error = tr("SSH 连接尚未就绪，请在登录后重试。");
        refresh();
        return;
    }

    // Only operate on this tab's private control socket. -O cannot fall
    // back to a second SSH login. -F also excludes inherited forwards.
    const auto operation = rule.running ? QStringLiteral("cancel") : QStringLiteral("forward");
    const QStringList args{"-F", "/dev/null", "-S", m_controlPath, "-O", operation,
                           "-o", "ExitOnForwardFailure=yes", "-" + rule.kind, rule.spec(),
                           "flpylink-session"};
    auto *proc = new QProcess(this);
    rule.pending = proc;
    rule.error.clear();
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("REMMINA_ASKPASS_NO_PROMPT", "1");
    env.insert("SSH_ASKPASS_REQUIRE", "never");
    env.insert("LC_ALL", "C");
    proc->setProcessEnvironment(env);
    proc->setStandardInputFile(QProcess::nullDevice());
    proc->setStandardOutputFile(QProcess::nullDevice());
    const auto finish = [this, proc](bool success, QString error) {
        proc->disconnect(this);
        proc->deleteLater();
        for (auto &current : m_rules) {
            if (current.pending != proc) continue;
            current.pending = nullptr;
            if (success) current.running = !current.running;
            current.error = error;
            break;
        }
        refresh();
    };
    connect(proc, &QProcess::readyReadStandardError, this, [proc] {
        // Never display raw stderr, paths, or arbitrary server text.
        const auto text = proc->readAllStandardError().toLower();
        if (text.contains("remote port forwarding failed"))
            proc->setProperty("remoteFailed", true);
        else if (text.contains("already in use") || text.contains("cannot listen"))
            proc->setProperty("bindFailed", true);
    });
    connect(proc, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false, tr("找不到可执行的 OpenSSH 客户端。"));
    });
    connect(proc, &QProcess::finished, this, [=](int code, QProcess::ExitStatus exit) {
        if (proc->property("timeout").toBool())
            finish(false, tr("转发请求超时，状态未确认。重新连接可释放该会话的端口。"));
        else if (exit == QProcess::NormalExit && code == 0) finish(true, {});
        else if (operation == "cancel")
            finish(false, tr("停止失败，请检查连接。断开 SSH 会释放该会话的端口。"));
        else if (proc->property("remoteFailed").toBool())
            finish(false, tr("服务器拒绝了转发请求。请检查远端端口占用及服务器转发权限。"));
        else if (proc->property("bindFailed").toBool())
            finish(false, tr("无法监听。请检查 IP、端口占用和监听权限。"));
        else finish(false, tr("转发失败。请检查端口占用、SSH 连接及服务器转发权限。"));
    });
    QTimer::singleShot(15000, proc, [proc] {
        if (proc->state() != QProcess::NotRunning) {
            proc->setProperty("timeout", true);
            proc->kill();
        }
    });
    refresh();
    const auto executable = qEnvironmentVariable("REMMINA_QT_SSH").trimmed();
    proc->start(executable.isEmpty() ? QStringLiteral("ssh") : executable, args);
}

void SshForwardPanel::refresh()
{
    QSignalBlocker block(m_table);
    m_table->setRowCount(int(m_rules.size()));
    const bool any = !m_rules.isEmpty();
    m_table->setVisible(any);
    m_empty->setVisible(!any);
    int running = 0;
    for (int i = 0; i < m_rules.size(); ++i) {
        const auto &rule = m_rules.at(i);
        if (rule.running) ++running;
        QString status = rule.running ? tr("运行中") : tr("已停止");
        if (rule.pending) status = rule.running ? tr("停止中") : tr("启动中");
        else if (!rule.error.isEmpty()) status = rule.running ? tr("停止失败") : tr("启动失败");
        const auto kind = rule.kind == "D" ? tr("动态") : rule.kind == "L" ? tr("本地") : tr("远程");
        const auto target = rule.kind == "D" ? tr("SOCKS 代理") : endpoint(rule.target, rule.destination);
        const QStringList values{kind, rule.listen(), target, rule.automatic ? tr("是") : tr("否"), status};
        for (int c = 0; c < values.size(); ++c) {
            auto *item = m_table->item(i, c);
            if (!item) {
                item = new QTableWidgetItem;
                m_table->setItem(i, c, item);
            }
            item->setText(values[c]);
            item->setToolTip(c == 4 && !rule.error.isEmpty() ? rule.error : values[c]);
            if (c == 4) {
                auto font = this->font();
                font.setBold(rule.running || !rule.error.isEmpty());
                item->setFont(font);
                item->setForeground(rule.running && rule.error.isEmpty() ? palette().highlight()
                                                                         : palette().text());
            }
        }
    }
    if (any && m_table->currentRow() < 0) m_table->selectRow(0);
    const int row = m_table->currentRow();
    const auto *selected = row >= 0 && row < m_rules.size() ? &m_rules.at(row) : nullptr;
    const bool idle = selected && !selected->pending;
    const bool active = selected && selected->running;
    const auto toggle = active ? tr("停止") : tr("启动");
    m_toggle->setText(toggle);
    m_toggle->setToolTip(toggle);
    m_toggle->setAccessibleName(toggle);
    m_toggle->setIcon(WorkspaceIcons::icon(active ? Glyph::Close : Glyph::Connect));
    m_toggle->setEnabled(m_connected && idle);
    m_edit->setEnabled(idle && !active);
    m_delete->setEnabled(idle && !active);
    m_hint->setText(selected && !selected->error.isEmpty() ? selected->error
                    : !m_connected ? tr("SSH 尚未连接。可先编辑规则，连接成功后再启动。")
                    : m_settingsKey.isEmpty()
                        ? tr("临时连接的规则仅在当前标签页有效。")
                        : tr("已运行 %1 条 · 折叠面板后继续运行，断开 SSH 时停止。").arg(running));
    if (m_count != running) {
        m_count = running;
        emit runningCountChanged(m_count);
    }
}
