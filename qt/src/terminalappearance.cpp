#include "terminalappearance.h"
#include "dialogchrome.h"

#include <qtermwidget.h>

#include <QComboBox>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {
constexpr int minPoints = 8;
constexpr int maxPoints = 24;
const QString setting = QStringLiteral("terminal/appearance");

QStringList schemes()
{
    // QTermWidget also accepts full paths. Only use installed *names*.
    const QRegularExpression id(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9 _-]{0,63}\\z"));
    QStringList names;
    for (const auto &name : QTermWidget::availableColorSchemes())
        if (id.match(name).hasMatch() && !names.contains(name)) names << name;
    names.sort(Qt::CaseInsensitive);
    const auto standard = TerminalAppearance{}.scheme;
    names.removeAll(standard);
    names.prepend(standard);
    return names;
}

QFont fixedFont(const QString &family, int size)
{
    QFont font(family, size);
    font.setStyleHint(QFont::Monospace);
    font.setFixedPitch(true);
    return font;
}

bool fixed(const QString &name)
{
    if (name.isEmpty() || !QFontDatabase::isFixedPitch(name)) return false;
    const QFontMetricsF metrics(fixedFont(name, 12));
    const auto width = metrics.horizontalAdvance(QLatin1Char('0'));
    return width > 0 && qAbs(width - metrics.horizontalAdvance(QLatin1Char('i'))) < .1
           && qAbs(width - metrics.horizontalAdvance(QLatin1Char('W'))) < .1;
}

QString automaticFont()
{
    // Keep the old face when available, but don't ask Qt to silently map a
    // missing "Hack" to a proportional sans-serif. Minimal CI may have no face.
    const auto installed = QFontDatabase::families();
    const QStringList defaults{QStringLiteral("Hack"),
        QFontDatabase::systemFont(QFontDatabase::FixedFont).family(),
        QStringLiteral("Noto Sans Mono"), QStringLiteral("DejaVu Sans Mono"),
        QStringLiteral("Menlo"), QStringLiteral("Liberation Mono")};
    for (const auto &name : defaults)
        if (installed.contains(name) && fixed(name)) return name;
    for (const auto &name : installed)
        if (fixed(name)) return name;
    return QStringLiteral("monospace");
}
} // namespace

TerminalAppearance TerminalAppearance::load()
{
    const auto stored = QSettings().value(setting).toMap();
    TerminalAppearance look;
    const auto size = stored.value(QStringLiteral("size")).toInt();
    if (size >= minPoints && size <= maxPoints) look.points = size;
    const auto scheme = stored.value(QStringLiteral("scheme")).toString();
    if (!scheme.isEmpty() && schemes().contains(scheme)) look.scheme = scheme;
    const auto family = stored.value(QStringLiteral("family")).toString();
    if (!family.isEmpty() && QFontDatabase::families().contains(family) && fixed(family))
        look.family = family;
    look.blink = stored.value(QStringLiteral("blink"), true).toBool();
    return look;
}

void TerminalAppearance::save() const
{
    QSettings().setValue(setting, QVariantMap{
        {QStringLiteral("scheme"), scheme}, {QStringLiteral("family"), family},
        {QStringLiteral("size"), points}, {QStringLiteral("blink"), blink}});
}

QFont TerminalAppearance::font() const
{
    return fixedFont(family.isEmpty() ? automaticFont() : family, points);
}

void TerminalAppearance::apply(QTermWidget *terminal) const
{
    terminal->setTerminalFont(font());
    terminal->setColorScheme(scheme);
    terminal->setBlinkingCursor(blink);
}

TerminalAppearanceDialog::TerminalAppearanceDialog(TerminalAppearance current, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("terminalAppearanceDialog"));
    setWindowTitle(tr("终端外观"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(10);
    auto *intro = new QHBoxLayout;
    auto *title = new QLabel(tr("终端预览"), this);
    auto titleFont = title->font();
    titleFont.setPointSize(qMax(13, titleFont.pointSize() + 2));
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    intro->addWidget(title, 1);
    auto *reset = new QPushButton(tr("还原初始值"), this);
    reset->setAutoDefault(false);
    reset->setObjectName(QStringLiteral("resetTerminalLook"));
    DialogChrome::button(reset);
    intro->addWidget(reset);
    root->addLayout(intro);

    // Independent, display-only emulator. 0 means no shell. No connection to
    // SSH, the user's PTY, profile, clipboard, history or session manager.
    m_sample = new QTermWidget(0, this);
    m_sample->setObjectName(QStringLiteral("terminalSample"));
    m_sample->setAccessibleName(tr("本地示例，不执行命令"));
    m_sample->setKeyBindings(QStringLiteral("default"));
    m_sample->setScrollBarPosition(QTermWidgetInterface::NoScrollBar);
    m_sample->setTerminalSizeHint(false);
    m_sample->setMargin(12);
    m_sample->setMinimumHeight(132);
    m_sample->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_sample->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_sample->setFocusPolicy(Qt::NoFocus);
    for (auto *child : m_sample->findChildren<QWidget *>())
        child->setFocusPolicy(Qt::NoFocus);
    root->addWidget(m_sample, 1);

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(9);
    const auto combo = [this](const char *key) {
        auto *choice = new DialogChrome::Combo(this);
        choice->setObjectName(QString::fromLatin1(key));
        choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        choice->setMinimumContentsLength(8);
        return choice;
    };
    m_scheme = combo("terminalScheme");
    for (const auto &name : schemes()) m_scheme->addItem(name, name);
    form->addRow(tr("配色"), m_scheme);
    m_family = combo("terminalFamily");
    m_family->addItem(tr("自动 · %1").arg(automaticFont()), QString());
    for (const auto &name : QFontDatabase::families())
        if (fixed(name)) m_family->addItem(name, name);
    form->addRow(tr("等宽字体"), m_family);
    m_size = combo("terminalPoints");
    for (int n = minPoints; n <= maxPoints; ++n)
        m_size->addItem(tr("%1 pt").arg(n), n);
    form->addRow(tr("字号"), m_size);
    root->addLayout(form);
    m_blink = new DialogChrome::Check(tr("光标闪烁"), this);
    m_blink->setObjectName(QStringLiteral("terminalBlink"));
    root->addWidget(m_blink);
    m_default = new DialogChrome::Check(tr("同时设为新终端的默认外观"), this);
    m_default->setObjectName(QStringLiteral("terminalDefault"));
    root->addWidget(m_default);
    auto *bottom = new QHBoxLayout;
    auto *hint = new QLabel(tr("只应用到当前终端，其他已打开的标签页不变。"), this);
    hint->setWordWrap(true);
    bottom->addWidget(hint, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(tr("应用"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    DialogChrome::fields(this);
    DialogChrome::finish(buttons);
    bottom->addWidget(buttons);
    root->addLayout(bottom);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(reset, &QPushButton::clicked, this, [this] { select({}); });
    connect(m_default, &QCheckBox::toggled, this, [this, hint](bool enabled) {
        hint->setText(enabled ? tr("应用到当前和新开的终端，其他标签页不变。")
                              : tr("只应用到当前终端，其他已打开的标签页不变。"));
    });
    for (auto *choice : {m_scheme, m_family, m_size})
        connect(choice, &QComboBox::currentIndexChanged, this, &TerminalAppearanceDialog::updateSample);
    connect(m_blink, &QCheckBox::toggled, this, &TerminalAppearanceDialog::updateSample);
    select(current);
    resize(550, 510);
    m_scheme->setFocus();
    QTimer::singleShot(0, this, [this] {
        updateSample();
#ifdef Q_OS_UNIX
        m_sample->startTerminalTeletype();
        const int display = m_sample->getPtySlaveFd();
        // One small constant sample goes only to our private emulator. Never
        // ask the terminal to start a shell or send keystrokes to any page.
        constexpr char sample[] =
            "\033[36mflpy\033[0m  \033[34m~/site\033[0m\r\n"
            "\033[32mready\033[0m  index.html  \033[33m12 KB\033[0m\r\n"
            "\033[35massets\033[0m  8 files\r\n"
            "$ ";
        if (display > 2 && ::isatty(display) && m_sample->getShellPID() <= 0) {
            const auto sent = ::write(display, sample, sizeof(sample) - 1);
            if (sent == sizeof(sample) - 1) return;
        }
#endif
        m_sample->hide();
        layout()->addWidget(new QLabel(tr("本地预览不可用。仍可更改终端外观。"), this));
    });
}

TerminalAppearance TerminalAppearanceDialog::selection() const
{
    return {m_scheme->currentData().toString(), m_family->currentData().toString(),
            m_size->currentData().toInt(), m_blink->isChecked()};
}

bool TerminalAppearanceDialog::useAsDefault() const
{
    return m_default->isChecked();
}

void TerminalAppearanceDialog::select(const TerminalAppearance &look)
{
    const QSignalBlocker a(m_scheme), b(m_family), c(m_size), d(m_blink);
    m_scheme->setCurrentIndex(qMax(0, m_scheme->findData(look.scheme)));
    m_family->setCurrentIndex(qMax(0, m_family->findData(look.family)));
    m_size->setCurrentIndex(m_size->findData(look.points));
    m_blink->setChecked(look.blink);
    updateSample();
}

void TerminalAppearanceDialog::updateSample()
{
    selection().apply(m_sample);
}
