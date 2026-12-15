#include "mainwindow.h"

#include <QAbstractItemDelegate>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QListView>
#include <QListWidget>
#include <QLineEdit>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;

    qputenv("HOME", temp.path().toUtf8());
    qputenv("XDG_DATA_HOME", temp.path().toUtf8());
    const QString profileDir = QDir(temp.path()).filePath("remmina");
    if (!QDir().mkpath(profileDir))
        return 2;

    QApplication app(argc, argv);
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
    const auto *empty = window.findChild<QLabel *>(QStringLiteral("connectionEmptyMessage"));
    auto *clearFilters = window.findChild<QPushButton *>(QStringLiteral("connectionEmptyAction"));
    search->setText(QStringLiteral("missing-profile-unique"));
    QCoreApplication::processEvents();
    if (!empty || !clearFilters || !empty->isVisible() || connections->isVisible() ||
        clearFilters->text() != QStringLiteral("清除筛选")) return 11;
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
    search->clear();
    QApplication::processEvents();

    bool tagListed = false;
    for (QListWidget *list : window.findChildren<QListWidget *>()) {
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->text() == QStringLiteral("ARM")) {
                tagListed = true;
                list->setCurrentRow(row);
                QApplication::processEvents();
                break;
            }
        }
        if (tagListed) break;
    }
    if (!tagListed) return 9;
    bool filteredRegression = false;
    for (int row = 0; row < connections->model()->rowCount(); ++row) {
        if (connections->model()->index(row, 0).data().toString() == QStringLiteral("Regression")) {
            filteredRegression = true;
            break;
        }
    }
    if (!filteredRegression) return 10;

    // Compare the delegate against itself, not a platform-specific golden image.
    // At 480px the old split view painted a badge and an icon but lost the name.
    window.resize(480, 600);
    QCoreApplication::processEvents();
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
    if (normalCard == render(false)) return 19;
    const auto *delegate = connections->itemDelegate();
    const auto normalSize = delegate->sizeHint(option, first);
    option.font.setPointSize(qMax(20, option.font.pointSize() + 8));
    option.fontMetrics = QFontMetrics(option.font);
    if (delegate->sizeHint(option, first).height() <= normalSize.height()) return 20;

    if (!screenshot.isEmpty()) {
        for (auto *filter : window.findChildren<QListWidget *>())
            filter->setCurrentRow(0);
        bool hasWidth = false;
        const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_WIDTH", &hasWidth);
        window.resize(hasWidth ? width : 900, 600);
        window.setWindowTitle(QStringLiteral("FlpyLink — UI fixture"));
        connections->setCurrentIndex(connections->model()->index(0, 0));
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_CONNECTION_UNFOCUSED"))
            search->setFocus();
        else
            connections->setFocus();
        QCoreApplication::processEvents();
        if (!window.grab().save(screenshot)) return 14;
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
    QFile preferences(QDir(profileDir).filePath("remmina.pref"));
    if (!preferences.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 21;
    preferences.write("[remmina_pref]\nhide_searchbar=true\n");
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
    return 0;
}
