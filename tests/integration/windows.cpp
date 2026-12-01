#include <QApplication>
#include <QWidget>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QWidget normal, minimized;
    normal.setWindowTitle(QStringLiteral("Swipe Normal"));
    minimized.setWindowTitle(QStringLiteral("Swipe Minimized"));
    normal.resize(320, 200);
    minimized.resize(320, 200);
    normal.show();
    minimized.show();
    return app.exec();
}
