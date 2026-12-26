#include "sshmonitorpanel.h"
#include "dialogfixture.h"

#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableView>
#include <QToolButton>
#include <cmath>

int main(int argc, char **argv)
{
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 1;
    DialogFixture::isolate(scratch);
    QApplication app(argc, argv);
    DialogFixture::setStyle(app, 11, qEnvironmentVariableIntValue("FLPYLINK_TEST_MONITOR_DARK"));
    SshPerformancePanel perf;
    SshProcessPanel processes;
    perf.resize(248, 600);
    processes.resize(790, 240);
    perf.show();
    processes.show();
    perf.setConnected(true);
    processes.setConnected(true);

    int refresh = 0, collapse = 0;
    QObject::connect(&perf, &SshPerformancePanel::refreshRequested, [&] { ++refresh; });
    QObject::connect(&perf, &SshPerformancePanel::collapseRequested, [&] { ++collapse; });
    QObject::connect(&processes, &SshProcessPanel::refreshRequested, [&] { ++refresh; });
    QObject::connect(&processes, &SshProcessPanel::collapseRequested, [&] { ++collapse; });
    for (QWidget *panel : QList<QWidget *>{&perf, &processes}) {
        for (auto *button : panel->findChildren<QToolButton *>()) {
            if (button->objectName().endsWith("Refresh") || button->objectName().endsWith("Collapse"))
                button->click();
        }
    }
    if (refresh != 2 || collapse != 2) return 2;

    constexpr qint64 mib = 1024*1024;
    QJsonObject data{{"memUsed", 6144*mib}, {"memTotal", 16384*mib}, {"diskUsed", 31*1024*mib},
        {"diskTotal", 100*1024*mib}, {"load1", 1.27}, {"load5", 0.81}, {"load15", 0.75}, {"uptime", 934500.7}};
    perf.setSnapshot(data);
    app.processEvents();
    bool uptime = false;
    for (auto *l : perf.findChildren<QLabel *>()) {
        if (l->text().startsWith("已运行")) uptime = true;
    }
    if (!uptime) return 19;
    for (int i = 0; i < 50; ++i) {
        data.insert("cpu", 35 + 17 * std::sin(i*.46) + 10 * std::sin(i*.87));
        data.insert("rxRate", mib * (22 + 10 * std::sin(i*.5) + 8 * std::sin(i)));
        data.insert("txRate", mib * (6 + 4 * std::sin(i*.4) + std::cos(i*.9)));
        perf.setSnapshot(data);
    }
    auto bars = perf.findChildren<QProgressBar *>();
    if (bars.size() != 2 || bars[0]->value() != 375 || bars[1]->value() != 310) return 3;
    auto row = [](const char *name, int pid, int cpu, int size) {
        return QJsonObject{{"name", name}, {"pid", pid}, {"startTicks", 4000+pid},
            {"cpu", cpu}, {"user", pid == 1 ? "root" : "worker"}, {"mem", size*mib}, {"state", "S"}};
    };
    QJsonArray rows{row("nginx", 324, 12, 72), row("systemd", 1, 0, 3), row("postgres", 2361, 101, 240),
                    row("node", 4537, 42, 84), row("sshd", 511, 2, 5), row("redis-server", 643, 8, 92)};
    processes.setSnapshot({{"processes", rows}});
    auto *table = processes.findChild<QTableView *>("processTable");
    auto *filter = processes.findChild<QLineEdit *>("processSearch");
    auto *end = processes.findChild<QPushButton *>("processTerminate");
    auto *force = processes.findChild<QPushButton *>("processKill");
    if (!end || !force || !filter || !table || end->isEnabled()) return 4;
    if (table->model()->index(0, 0).data() != "postgres") return 5;
    table->selectRow(0);
    app.processEvents();
    const auto prefix = qEnvironmentVariable("FLPYLINK_TEST_MONITOR_SHOT_PREFIX");
    if (!prefix.isEmpty() && (!perf.grab().save(prefix + "-performance.png") ||
                              !processes.grab().save(prefix + "-processes.png"))) return 6;
    perf.resize(190, 300);
    app.processEvents();
    auto *scroll = perf.findChild<QScrollArea *>();
    if (!scroll) return 7;
    const auto fits = [scroll] {
        if (scroll->verticalScrollBar()->maximum() > 0 &&
            scroll->horizontalScrollBar()->maximum() == 0) return true;
        qWarning() << "Unexpected performance panel layout. Viewport" << scroll->viewport()->size()
                   << "content" << scroll->widget()->size();
        return false;
    };
    if (!fits()) return 7;
    if (!prefix.isEmpty() && !perf.grab().save(prefix + "-narrow.png")) return 8;
    // Force a wider title even on desktops whose default font fits on one line.
    auto *title = perf.findChild<QLabel *>("performanceLoadTitle");
    if (!title) return 21;
    auto wide = title->font();
    wide.setPointSize(16);
    title->setFont(wide);
    app.processEvents();
    if (!fits() || title->height() <= title->fontMetrics().height()) return 22;
    table->sortByColumn(1, Qt::AscendingOrder);
    table->selectRow(0);
    if (force->isEnabled() || end->isEnabled()) return 9;
    filter->setText("NGINX");
    if (table->model()->rowCount() != 1) return 10;
    table->selectRow(0);
    int sent = 0;
    QObject::connect(&processes, &SshProcessPanel::signalRequested,
        [&](qint64 pid, quint64 ticks, bool hard) { sent += pid == 324 && ticks == 4324 && hard ? 1 : 100; });
    end->click();
    auto *box = processes.findChild<QMessageBox *>();
    if (!box || box->defaultButton() != box->button(QMessageBox::Cancel) ||
        box->textFormat() != Qt::PlainText || !box->text().contains("nginx") ||
        !box->text().contains("324") || sent) return 11;
    box->button(QMessageBox::Cancel)->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    if (sent) return 12;
    force->click();
    box = processes.findChild<QMessageBox *>();
    if (!box) return 13;
    processes.setSnapshot({{"processes", rows}});
    box->button(QMessageBox::Yes)->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    if (sent != 1 || force->isEnabled()) return 14;
    processes.setProcessResult(true, "OK");
    force->click();
    box = processes.findChild<QMessageBox *>();
    if (!box) return 15;
    auto reused = rows.at(0).toObject();
    reused.insert("startTicks", 8000);
    rows[0] = reused;
    processes.setSnapshot({{"processes", rows}});
    box->button(QMessageBox::Yes)->click();
    if (sent != 1 || force->isEnabled()) return 16;
    processes.setSnapshot({});
    auto *status = processes.findChild<QLabel *>("processStatus");
    if (!status || !status->text().contains("procps") || table->model()->rowCount()) return 20;
    perf.setError("<b>offline</b>");
    processes.setError("<b>offline</b>");
    if (bars[0]->isVisible() || table->model()->rowCount() || end->isEnabled()) return 17;
    perf.setConnected(false);
    processes.setConnected(false);
    processes.setSnapshot({{"processes", rows}});
    if (table->model()->rowCount()) return 18;
    return 0;
}
