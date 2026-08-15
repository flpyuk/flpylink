#include "mainwindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QItemSelectionModel>
#include <QListView>
#include <QListWidget>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;

    qputenv("XDG_DATA_HOME", temp.path().toUtf8());
    const QString profileDir = QDir(temp.path()).filePath("remmina");
    if (!QDir().mkpath(profileDir))
        return 2;

    QFile profile(QDir(profileDir).filePath("test.remmina"));
    if (!profile.open(QIODevice::WriteOnly | QIODevice::Text))
        return 3;
    profile.write("[remmina]\nname=Regression\nserver=example.invalid\nprotocol=SSH\n");
    profile.close();

    QApplication app(argc, argv);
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
    return 0;
}
