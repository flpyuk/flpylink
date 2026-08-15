#include <qtermwidget.h>

#include <QApplication>
#include <QColor>
#include <QImage>
#include <QPixmap>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTermWidget::addCustomColorSchemeDir(
        QCoreApplication::applicationDirPath() + QStringLiteral("/color-schemes"));
    QTermWidget terminal(0);
    terminal.resize(640, 360);
    terminal.setColorScheme(QStringLiteral("BreezeModified"));
    terminal.show();
    QApplication::processEvents();

    const QImage image = terminal.grab().toImage();
    if (image.isNull()) return 1;
    const QColor center = image.pixelColor(image.width() / 2, image.height() / 2);
    if (!center.isValid()) return 2;
    qInfo("available schemes: %s", qPrintable(terminal.getAvailableColorSchemes().join(',')));
    qInfo("center rgb=%d,%d,%d lightness=%d", center.red(), center.green(), center.blue(), center.lightness());
    return center.lightness() < 100 ? 0 : 3;
}
