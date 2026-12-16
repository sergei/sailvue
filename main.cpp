#include <iostream>

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QLoggingCategory>

int main(int argc, char** argv) {

    QCoreApplication::setOrganizationName("Santa Cruz Instruments");
    QCoreApplication::setOrganizationDomain("www.santacruzinstruments.com");
    QCoreApplication::setApplicationName("sailvue");

    QGuiApplication app(argc, argv);

    QQmlApplicationEngine engine;
    QLoggingCategory::setFilterRules(QStringLiteral("qt.qml.binding.removal.info=true"));
    engine.load(QUrl(QStringLiteral("qrc:/gui/main.qml")));

    if (engine.rootObjects().isEmpty())
        return -1;


    return QGuiApplication::exec();
}
