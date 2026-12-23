#include "mainwindow.h"
#include "preferencesdocument.h"
#include <QStandardPaths>

#include <QAction>
#include <QAbstractItemDelegate>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QDebug>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QListView>
#include <QListWidget>
#include <QLineEdit>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QSettings>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QToolBar>
#include <QToolButton>

int main(int argc, char **argv)
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;

    qputenv("HOME", temp.path().toUtf8());
    qputenv("XDG_DATA_HOME", temp.path().toUtf8());
#if defined(Q_OS_MACOS)
    qputenv("CFFIXED_USER_HOME", temp.path().toUtf8());
#endif
    QStandardPaths::setTestModeEnabled(true);
    // The production fallback is cross-platform; macOS GenericDataLocation
    // uses Application Support and does not consult XDG_DATA_HOME.
    const QString profileDir = QDir(temp.path()).filePath(".local/share/remmina");
    if (!QDir().mkpath(profileDir))
        return 2;

    QApplication app(argc, argv);
    // Offscreen Qt on a minimal distribution may have no font at all.
    // Never let that turn a pixel-level regression into an unexplained exit 19.
    if (QFontDatabase::families().isEmpty() || !QFontMetrics(app.font()).inFont(QLatin1Char('R'))) {
        qCritical("The connection-card test needs a font with Latin glyphs. "
                  "Install noto-fonts-cjk (Arch) or fonts-noto-cjk (Debian).");
        return 39;
    }
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, temp.path());
    app.setWindowIcon(QIcon(QStringLiteral(":/flpylink/flpylink.png")));
    bool hasWidth = false;
    const int fixtureWidth = qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_WIDTH", &hasWidth);
    const auto capture = [=](QWidget &widget, const QString &path) {
        if (path.isEmpty()) return true;
        widget.resize(hasWidth ? fixtureWidth : 900, 600);
        QCoreApplication::processEvents();
        return widget.grab().save(path);
    };
    const QString screenshot = qEnvironmentVariable("FLPYLINK_TEST_CONNECTION_SCREENSHOT");
    if (!screenshot.isEmpty()) {
        const int fontSize = qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_FONT_PT");
        if (fontSize > 0) {
            QFont font = app.font();
            font.setPointSize(fontSize);
            app.setFont(font);
        }
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_DARK")) {
            // Exercise a dark palette even on a headless, light-only test host.
            QPalette dark(QColor(48, 51, 56));
            dark.setColor(QPalette::Base, QColor(35, 38, 42));
            dark.setColor(QPalette::AlternateBase, QColor(56, 61, 68));
            dark.setColor(QPalette::Highlight, QColor(82, 166, 218));
            dark.setColor(QPalette::HighlightedText, Qt::black);
            app.setPalette(dark);
        }
    }
    {
        MainWindow emptyWindow(QStringLiteral("/bin/true"));
        emptyWindow.show();
        auto *action = emptyWindow.findChild<QPushButton *>(QStringLiteral("connectionEmptyAction"));
        if (!action || !action->isVisible() || action->text() != QStringLiteral("新建连接…")) return 13;
        if (!capture(emptyWindow, qEnvironmentVariable("FLPYLINK_TEST_CONNECTION_EMPTY_SCREENSHOT"))) return 29;
    }
    QFile profile(QDir(profileDir).filePath("test.remmina"));
    if (!profile.open(QIODevice::WriteOnly | QIODevice::Text))
        return 3;
    profile.write("[remmina]\nname=Regression\ngroup=Lab\nlabels=生产,ARM\nserver=example.invalid\nprotocol=SSH\n");
    profile.close();
    if (!screenshot.isEmpty() && qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_MULTI")) {
        QFile longProfile(QDir(profileDir).filePath("long.remmina"));
        QFile simpleProfile(QDir(profileDir).filePath("simple.remmina"));
        if (!longProfile.open(QIODevice::WriteOnly) || !simpleProfile.open(QIODevice::WriteOnly))
            return 15;
        longProfile.write("[remmina]\nname=静态资源同步 · 上海研发中心 / 预发布环境 · 长名称连接测试\n"
                          "group=Web\nlabels=非常长的标签用于验证窄窗口省略显示与可访问性,验证,美术,素材,归档\n"
                          "server=assets-stage.example.invalid\nprotocol=SFTP\n");
        simpleProfile.write("[remmina]\nname=Workstation\nserver=workstation.invalid\nprotocol=RDP\n");
    }

    MainWindow window(QStringLiteral("/bin/true"));
    QListView *connections = nullptr;
    for (QListView *view : window.findChildren<QListView *>()) {
        if (!qobject_cast<QListWidget *>(view) && view->model() && view->model()->columnCount() >= 2) {
            connections = view;
            break;
        }
    }
    if (!connections || connections->model()->rowCount() < 1)
        return 4;

    QLineEdit *search = nullptr;
    for (QLineEdit *edit : window.findChildren<QLineEdit *>()) {
        if (edit->placeholderText().contains(QStringLiteral("标签"))) {
            search = edit;
            break;
        }
    }
    if (!search || search->accessibleName().isEmpty() || connections->accessibleName().isEmpty()) return 7;
    window.show();
    auto *protocol = window.findChild<QComboBox *>(QStringLiteral("connectionProtocol"));
    auto *options = window.findChild<QToolButton *>(QStringLiteral("connectionViewOptions"));
    auto *mcp = window.findChild<QToolButton *>(QStringLiteral("mcpSettingsButton"));
    if (!protocol || !protocol->isVisible() || protocol->accessibleName().isEmpty() ||
        !options || !options->menu() || !mcp || !mcp->isVisible() ||
        !mcp->toolTip().contains(QStringLiteral("FTP/SFTP"))) return 60;
    const auto *empty = window.findChild<QLabel *>(QStringLiteral("connectionEmptyMessage"));
    auto *clearFilters = window.findChild<QPushButton *>(QStringLiteral("connectionEmptyAction"));
    search->setText(QStringLiteral("missing-profile-unique"));
    QCoreApplication::processEvents();
    if (!empty || !clearFilters || !empty->isVisible() || connections->isVisible() ||
        clearFilters->text() != QStringLiteral("清除筛选")) return 11;
    if (!capture(window, qEnvironmentVariable("FLPYLINK_TEST_CONNECTION_FILTERED_SCREENSHOT"))) return 30;
    clearFilters->click();
    QCoreApplication::processEvents();
    if (empty->isVisible() || !connections->isVisible() || !search->text().isEmpty()) return 12;
    search->setText(QStringLiteral("ARM"));
    QApplication::processEvents();
    bool foundRegression = false;
    for (int row = 0; row < connections->model()->rowCount(); ++row) {
        if (connections->model()->index(row, 0).data().toString() == QStringLiteral("Regression")) {
            foundRegression = true;
            break;
        }
    }
    if (!foundRegression) return 8;
    search->setText(QStringLiteral("  lab   SSH  ARM regression "));
    QApplication::processEvents();
    if (connections->model()->rowCount() != 1) return 40;
    search->setText(QStringLiteral("lab SFTP ARM"));
    QApplication::processEvents();
    if (connections->model()->rowCount() != 0) return 41;
    search->clear();
    QApplication::processEvents();

    QListWidget *labels = nullptr;
    for (QListWidget *list : window.findChildren<QListWidget *>()) {
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->text() == QStringLiteral("ARM")) {
                labels = list;
                list->setCurrentRow(row);
                QApplication::processEvents();
                break;
            }
        }
        if (labels) break;
    }
    if (!labels) return 9;
    bool filteredRegression = false;
    for (int row = 0; row < connections->model()->rowCount(); ++row) {
        if (connections->model()->index(row, 0).data().toString() == QStringLiteral("Regression")) {
            filteredRegression = true;
            break;
        }
    }
    if (!filteredRegression) return 10;

    // "FTP" in a name, or in the protocol SFTP, must not match an FTP filter.
    // Refresh should keep the selected path and filters even if the order changes.
    {
        QFile ftp(QDir(profileDir).filePath("ftp.remmina"));
        QFile sftp(QDir(profileDir).filePath("sftp.remmina"));
        if (!ftp.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            !sftp.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 61;
        ftp.write("[remmina]\nname=FTP Lab\ngroup=Lab\nlabels=ARM,arm\nserver=files.invalid\nprotocol=ftp\n");
        sftp.write("[remmina]\nname=FTP Archive\ngroup=Lab\nlabels=ARM\nserver=archive.invalid\nprotocol=SFTP\n");
        ftp.close();
        sftp.close();
        QMetaObject::invokeMethod(&window, "reloadProfiles");
        const auto *model = connections->model();
        const auto arm = labels->findItems(QStringLiteral("ARM"), Qt::MatchFixedString);
        if (arm.size() != 1 || labels->currentItem() != arm.first() ||
            !arm.first()->data(Qt::AccessibleDescriptionRole).toString().contains('3')) return 74;
        protocol->setCurrentIndex(protocol->findData(QStringLiteral("FTP")));
        search->setText(QStringLiteral("lab ARM"));
        if (model->rowCount() != 1 || model->index(0, 0).data().toString() != "FTP Lab") return 62;
        connections->setCurrentIndex(model->index(0, 0));
        QMetaObject::invokeMethod(&window, "reloadProfiles");
        if (protocol->currentData().toString() != "FTP" || search->text() != "lab ARM" ||
            connections->currentIndex().data(Qt::UserRole).toString() != ftp.fileName() ||
            !connections->selectionModel()->hasSelection()) return 63;
        search->setText(QStringLiteral("archive"));
        if (model->rowCount() != 0 || !clearFilters->isVisible()) return 64;
        clearFilters->click();
        if (protocol->currentIndex() != 0 || !search->text().isEmpty() ||
            labels->currentRow() != 0 || model->rowCount() < 3) return 65;
        protocol->setCurrentIndex(protocol->findData(QStringLiteral("FTP")));
        if (!ftp.remove() || !sftp.remove()) return 66;
        QMetaObject::invokeMethod(&window, "reloadProfiles");
        if (protocol->currentIndex() != 0 || connections->selectionModel()->hasSelection()) return 67;
    }

    // Compare the delegate against itself, not a platform-specific golden image.
    // At 480px the old split view painted a badge and an icon but lost the name.
    window.resize(480, 600);
    QCoreApplication::processEvents();
    const auto *heading = window.findChild<QLabel *>(QStringLiteral("connectionHeading"));
    if (!heading || heading->contentsRect().width() < heading->fontMetrics().horizontalAdvance(heading->text()))
        return 36;
    const auto *brand = window.findChild<QLabel *>(QStringLiteral("flpyLinkWordmark"));
    if (!brand || brand->contentsRect().width() < brand->fontMetrics().horizontalAdvance(brand->text()))
        return 38;
    const auto first = connections->model()->index(0, 0);
    if (!first.data(Qt::ToolTipRole).toString().contains(QStringLiteral("Regression"))
        || !first.data(Qt::AccessibleDescriptionRole).toString().contains(QStringLiteral("ARM")))
        return 16;
    QStandardItemModel sample(1, connections->model()->columnCount());
    for (int i = 0; i < sample.columnCount(); ++i)
        sample.setData(sample.index(0, i), first.siblingAtColumn(i).data());
    QStyleOptionViewItem option;
    option.initFrom(connections);
    option.rect = QRect(QPoint(), connections->visualRect(first).size());
    if (option.rect.isEmpty()) return 17;
    auto render = [&](bool focused) {
        option.state = QStyle::State_Enabled | QStyle::State_Selected;
        if (focused) option.state |= QStyle::State_HasFocus;
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        connections->itemDelegate()->paint(&painter, option, sample.index(0, 0));
        painter.end();
        return image;
    };
    const QImage normalCard = render(false);
    if (normalCard == render(true)) return 18;
    sample.setData(sample.index(0, 0), QStringLiteral("Workstation"));
    if (normalCard == render(false)) {
        qCritical() << "Changing the profile name did not affect the rendered card"
                    << "card" << normalCard.size() << "font" << option.font.toString();
        return 19;
    }
    const auto *delegate = connections->itemDelegate();
    const auto normalSize = delegate->sizeHint(option, first);
    option.font.setPointSize(qMax(20, option.font.pointSize() + 8));
    option.fontMetrics = QFontMetrics(option.font);
    if (delegate->sizeHint(option, first).height() <= normalSize.height()) return 20;

    // Favorites are local presentation state only. Use two profiles with
    // different names so that a pin must actually change the order.
    {
        QFile extra(QDir(profileDir).filePath("favorite.remmina"));
        if (!extra.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 42;
        extra.write("[remmina]\nname=ZZ-Last\ngroup=My Favorites\nserver=pin.invalid\nprotocol=SFTP\n");
        extra.close();
        QMetaObject::invokeMethod(&window, "reloadProfiles");
        for (auto *filter : window.findChildren<QListWidget *>()) filter->setCurrentRow(0);
        auto *favorite = window.findChild<QAction *>(QStringLiteral("pinProfileAction"));
        auto *compact = window.findChild<QAction *>(QStringLiteral("compactProfilesAction"));
        auto *recent = window.findChild<QAction *>(QStringLiteral("recentProfilesAction"));
        if (!favorite || !compact || !recent) return 43;
        if (!options->menu()->actions().contains(compact) || !options->menu()->actions().contains(recent))
            return 68;
        const auto model = connections->model();
        // CJK names in the multi-profile fixture may sort after ZZ-Last.
        const auto match = model->match(model->index(0, 0), Qt::DisplayRole,
                                        QStringLiteral("ZZ-Last"), 1, Qt::MatchExactly);
        if (match.isEmpty()) return 44;
        connections->setCurrentIndex(match.first());
        if (!favorite->isEnabled() || connections->currentIndex().data().toString() != "ZZ-Last") return 44;
        favorite->trigger();
        auto *starred = window.findChild<QListWidget *>()->item(1);
        if (!starred->data(Qt::AccessibleDescriptionRole).toString().contains('1')) return 69;
        if (model->index(0, 0).data().toString() != "ZZ-Last" ||
            !model->index(0, 0).data(Qt::AccessibleDescriptionRole).toString().contains(QStringLiteral("已收藏"))) return 45;
        const auto stored = QSettings().value(QStringLiteral("frontend/pinnedProfiles")).toStringList();
        if (stored.size() != 1 || stored.first().size() != 64 || stored.first().contains("favorite")) return 46;
        compact->trigger();
        recent->trigger();
        {
            MainWindow restored(QStringLiteral("/bin/true"));
            auto *groups = restored.findChild<QListWidget *>();
            QListView *view = nullptr;
            for (auto *candidate : restored.findChildren<QListView *>())
                if (candidate->model() && candidate->model()->columnCount() >= 2) view = candidate;
            if (!groups || !view || view->model()->index(0, 0).data().toString() != "ZZ-Last" ||
                !restored.findChild<QAction *>("compactProfilesAction")->isChecked() ||
                !restored.findChild<QAction *>("recentProfilesAction")->isChecked()) return 47;
            groups->setCurrentRow(1);
            QMetaObject::invokeMethod(&restored, "reloadProfiles");
            if (groups->currentRow() != 1 || view->model()->rowCount() != 1) return 48;
        }
        auto *groups = window.findChild<QListWidget *>();
        groups->setCurrentRow(1);
        connections->setCurrentIndex(model->index(0, 0));
        favorite->trigger();
        if (!starred->data(Qt::AccessibleDescriptionRole).toString().contains('0')) return 70;
        if (model->rowCount() || !QSettings().value(QStringLiteral("frontend/pinnedProfiles")).toStringList().isEmpty())
            return 49;
        compact->trigger();
        recent->trigger();
        groups->setCurrentRow(0);
        if (!extra.remove()) return 50;
        QMetaObject::invokeMethod(&window, "reloadProfiles");
    }

    if (!screenshot.isEmpty()) {
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_DEMO")) {
            // Presentation data is deliberately synthetic. Keep the long-name
            // stress fixture above intact for regressions and comparisons.
            const auto writeSample = [&profileDir](const QString &file, const QByteArray &fields) {
                QFile output(QDir(profileDir).filePath(file));
                const QByteArray data = "[remmina]\n" + fields;
                return output.open(QIODevice::WriteOnly | QIODevice::Truncate)
                    && output.write(data) == data.size();
            };
            if (!writeSample(QStringLiteral("test.remmina"),
                       "name=DevBox\ngroup=开发\nlabels=Linux,开发环境\nserver=dev.example.invalid\nprotocol=SSH\n")
                || !writeSample(QStringLiteral("simple.remmina"),
                       "name=Studio 工作站\ngroup=工作室\nlabels=Windows,渲染\nserver=studio.example.invalid\nprotocol=RDP\n")
                || !writeSample(QStringLiteral("long.remmina"),
                       "name=静态站点发布\ngroup=开发\nlabels=预发布,网页\nserver=assets.example.invalid\nprotocol=SFTP\n"))
                return 37;
            QMetaObject::invokeMethod(&window, "reloadProfiles");
        }
        for (auto *filter : window.findChildren<QListWidget *>())
            filter->setCurrentRow(0);

        connections->setCurrentIndex(connections->model()->index(0, 0));
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_UNFOCUSED"))
            search->setFocus();
        else
            connections->setFocus();
        QCoreApplication::processEvents();
        auto *favorite = window.findChild<QAction *>("pinProfileAction");
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_DEMO")) favorite->trigger();
        if (!capture(window, screenshot)) return 14;
        auto *compact = window.findChild<QAction *>("compactProfilesAction");
        compact->trigger();
        if (!capture(window, qEnvironmentVariable("FLPYLINK_TEST_CONNECTION_COMPACT_SCREENSHOT"))) return 51;
        compact->trigger();
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_DEMO")) favorite->trigger();
    }

    QItemSelectionModel *selection = connections->selectionModel();
    if (!selection)
        return 5;

    // Reproduces the crash: hasSelection() is true while selectedRows(0) is empty.
    const QModelIndex nonZeroColumn = connections->model()->index(0, 1);
    selection->select(nonZeroColumn, QItemSelectionModel::ClearAndSelect);
    if (!selection->hasSelection() || !selection->selectedRows().isEmpty())
        return 6;

    selection->clearSelection();
    const QModelIndex normal = connections->model()->index(0, 0);
    connections->setCurrentIndex(normal);
    selection->select(normal, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    selection->clearSelection();

    // Exercise the real key routing with a hidden-by-default search field.
    window.hide();
    qputenv("XDG_CONFIG_HOME", temp.path().toUtf8());
    const QString prefPath = PreferencesDocument::defaultPath();
    const QString relative = QDir(temp.path()).relativeFilePath(prefPath);
    if (relative.startsWith(QStringLiteral("../")) || QDir::isAbsolutePath(relative) ||
        !QDir().mkpath(QFileInfo(prefPath).absolutePath())) return 21;
    QFile preferences(prefPath);
    if (!preferences.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 21;
    preferences.write("[remmina_pref]\nhide_searchbar=true\nhide_toolbar=true\n");
    preferences.close();

    MainWindow hidden(QStringLiteral("/bin/true"));
    hidden.show();
    hidden.activateWindow();
    QCoreApplication::processEvents();
    auto *field = hidden.findChild<QLineEdit *>();
    auto *reset = hidden.findChild<QPushButton *>(QStringLiteral("connectionEmptyAction"));
    auto *filters = hidden.findChild<QListWidget *>();
    if (!field || field->isVisible() || !reset || !filters) return 22;
    const auto press = [](Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QKeyEvent down(QEvent::KeyPress, key, modifiers);
        QKeyEvent up(QEvent::KeyRelease, key, modifiers);
        if (auto *target = QApplication::focusWidget()) QApplication::sendEvent(target, &down);
        if (auto *target = QApplication::focusWidget()) QApplication::sendEvent(target, &up);
        QCoreApplication::processEvents();
    };
    auto *toolbar = hidden.findChild<QToolBar *>(QStringLiteral("mainToolbar"));
    auto *more = hidden.findChild<QToolButton *>(QStringLiteral("applicationMenuButton"));
    auto *create = hidden.findChild<QToolButton *>(QStringLiteral("newConnectionButton"));
    if (!toolbar || toolbar->isVisible() || !more || !more->isVisible() || !more->menu() ||
        !create || !create->isVisible() || create->accessibleName().isEmpty()) return 31;
    filters->setFocus();
    press(Qt::Key_F10);
    if (!more->menu()->isVisible()) return 32;
    more->menu()->close();
    if (!hidden.menuBar()->isNativeMenuBar() && !hidden.menuBar()->isVisible()) {
        for (auto key : {Qt::Key_F, Qt::Key_C, Qt::Key_V, Qt::Key_H}) {
            filters->setFocus();
            press(key, Qt::AltModifier);
            auto *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!popup || QKeySequence::mnemonic(popup->title()) != QKeySequence(Qt::ALT | key)) return 33;
            popup->close();
        }
        filters->setFocus();
        press(Qt::Key_M, Qt::ControlModifier);
        if (!hidden.menuBar()->isVisible()) return 34;
        press(Qt::Key_M, Qt::ControlModifier);
        if (hidden.menuBar()->isVisible()) return 35;
    }
    filters->setFocus();
    press(Qt::Key_F, Qt::ControlModifier);
    if (!field->isVisible() || !field->hasFocus()) return 23;
    field->setText(QStringLiteral("Regression"));
    press(Qt::Key_F, Qt::ControlModifier);
    if (field->selectedText() != field->text()) return 24;
    press(Qt::Key_Escape);
    if (field->isVisible() || !field->text().isEmpty()) return 25;
    auto *list = qobject_cast<QListView *>(QApplication::focusWidget());
    if (!list || qobject_cast<QListWidget *>(list) || !list->isVisible()) return 26;
    // Enter in the search field only moves focus. A second Enter on the list
    // invokes the shared action. Disconnect its real handler before testing.
    auto *connectAction = list->actions().first();
    if (!QObject::disconnect(connectAction, &QAction::triggered, &hidden, nullptr)) return 75;
    int triggers = 0;
    QObject::connect(connectAction, &QAction::triggered, [&] { ++triggers; });
    for (auto key : {Qt::Key_Up, Qt::Key_Down, Qt::Key_Return}) {
        press(Qt::Key_K, Qt::ControlModifier);
        if (!field->hasFocus()) return 71;
        press(key);
        const int row = key == Qt::Key_Up ? list->model()->rowCount() - 1 : 0;
        if (!list->hasFocus() || list->currentIndex().row() != row || triggers) return 72;
    }
    press(Qt::Key_Return);
    if (triggers != 1) return 73;
    auto *unmatched = new QListWidgetItem(QStringLiteral("Missing"), filters);
    unmatched->setData(Qt::UserRole, QStringLiteral("Missing"));
    filters->setCurrentItem(unmatched);
    filters->setFocus();
    press(Qt::Key_F, Qt::ControlModifier);
    press(Qt::Key_Escape);
    if (!reset->isVisible() || !reset->hasFocus()) return 27;
    reset->click();
    QCoreApplication::processEvents();
    if (!list->hasFocus() || !list->isVisible() || field->isVisible()) return 28;

    // A sixth group used to scroll even with an empty rail below the tags.
    // Exercise the real model reload, then shrink and expand the same window.
    for (int i = 0; i < 4; ++i) {
        QFile extra(QDir(profileDir).filePath(QStringLiteral("rail-%1.remmina").arg(i)));
        if (!extra.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 52;
        extra.write(QStringLiteral("[remmina]\nname=Rail %1\ngroup=Group %1\nlabels=Tag %1\n"
                                   "server=rail.invalid\nprotocol=SSH\n").arg(i).toUtf8());
    }
    QMetaObject::invokeMethod(&hidden, "reloadProfiles");
    QListWidget *tags = nullptr;
    for (auto *view : hidden.findChildren<QListWidget *>())
        if (view != filters) tags = view;
    if (!tags || filters->count() <= 5 || tags->count() <= 5) return 53;
    const auto layoutRail = [&](int height) {
        hidden.resize(900, height);
        QCoreApplication::processEvents();
        for (auto *view : {filters, tags}) view->doItemsLayout();
        QCoreApplication::processEvents();
    };
    const int tall = 320 + filters->sizeHintForRow(0) * (filters->count() + tags->count());
    layoutRail(tall);
    for (auto *view : {filters, tags}) {
        if (view->verticalScrollBar()->maximum() != 0 ||
            !view->viewport()->rect().contains(view->visualItemRect(view->item(view->count() - 1))))
            return 54;
    }
    layoutRail(390);
    for (auto *view : {filters, tags}) {
        auto *bar = view->verticalScrollBar();
        if (!bar->isVisible() || bar->maximum() <= 0 || view->accessibleName().isEmpty()) return 55;
        // The narrow edge outside the thumb must blend with the rest of the
        // rail, not the white/black Base used by the separate connection pane.
        const QString style = app.style()->name().toLower();
        if (style == QStringLiteral("breeze") || style == QStringLiteral("fusion")) {
            auto *rail = view->parentWidget();
            const auto image = rail->grab().toImage();
            const QPoint edge = bar->mapTo(rail, QPoint(bar->width() - 2, bar->height() / 2));
            const qreal scale = image.devicePixelRatio();
            if (image.pixelColor(edge * scale) != image.pixelColor(QPoint(3, edge.y()) * scale))
                return 59;
        }
        view->setFocus();
        press(Qt::Key_End);
        if (view->currentRow() != view->count() - 1 || bar->value() == 0) return 56;
        press(Qt::Key_Home);
        if (view->currentRow() != 0 || bar->value() != 0) return 57;
    }
    layoutRail(tall);
    if (filters->verticalScrollBar()->isVisible() || tags->verticalScrollBar()->isVisible()) return 58;
    return 0;
}
