#include <QApplication>
#include <QStyleFactory>
#include <QPalette>
#include <QSettings>
#include <QIcon>
#include <QMetaType>
#include <QTranslator>
#include <QLocale>
#include "duplicategroup.h"
#include "mainwindow.h"

static void applyDarkTheme(QApplication &app)
{
    QPalette darkPalette;
    darkPalette.setColor(QPalette::Window, QColor(45, 45, 48));
    darkPalette.setColor(QPalette::WindowText, Qt::white);
    darkPalette.setColor(QPalette::Base, QColor(30, 30, 30));
    darkPalette.setColor(QPalette::AlternateBase, QColor(45, 45, 48));
    darkPalette.setColor(QPalette::ToolTipBase, Qt::white);
    darkPalette.setColor(QPalette::ToolTipText, Qt::white);
    darkPalette.setColor(QPalette::Text, Qt::white);
    darkPalette.setColor(QPalette::Button, QColor(51, 51, 55));
    darkPalette.setColor(QPalette::ButtonText, Qt::white);
    darkPalette.setColor(QPalette::BrightText, Qt::red);
    darkPalette.setColor(QPalette::Link, QColor(42, 130, 218));
    darkPalette.setColor(QPalette::Highlight, QColor(42, 130, 218));
    darkPalette.setColor(QPalette::HighlightedText, Qt::black);

    darkPalette.setColor(QPalette::Disabled, QPalette::Text, QColor(127, 127, 127));
    darkPalette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(127, 127, 127));

    app.setPalette(darkPalette);
}

static void applyLightTheme(QApplication &app)
{
    app.setPalette(QPalette());
}

int main(int argc, char *argv[])
{
    qRegisterMetaType<QList<DuplicateGroup>>("QList<DuplicateGroup>");

    QApplication app(argc, argv);
    app.setApplicationName("DuplicateFinder");
    app.setOrganizationName("DuplicateFinder");
    app.setStyle(QStyleFactory::create("Fusion"));

    QString iconPath = QCoreApplication::applicationDirPath() + "/d.ico";
    app.setWindowIcon(QIcon(iconPath));

    QSettings settings(QCoreApplication::applicationDirPath() + "/settings.ini", QSettings::IniFormat);
    QString theme = settings.value("theme/mode", "dark").toString();
    if (theme == "dark")
        applyDarkTheme(app);
    else
        applyLightTheme(app);

    QTranslator translator;
    QString lang = settings.value("locale/language", "en").toString();
    QString qmPath = QCoreApplication::applicationDirPath() + "/lang_" + lang + ".qm";
    if (translator.load(qmPath)) {
        app.installTranslator(&translator);
    }

    MainWindow w;
    w.setWindowIcon(QIcon(iconPath));
    w.show();

    return app.exec();
}
