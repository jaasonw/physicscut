#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QUrl>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(PhysicscutPlugin)

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  QGuiApplication::setOrganizationName("physicscut");
  QGuiApplication::setApplicationName("physicscut");

  QQmlApplicationEngine engine;
  const QStringList args = QGuiApplication::arguments();
  engine.setInitialProperties(
      {{"initialFile",
        args.size() > 1 ? QUrl::fromLocalFile(args.at(1)) : QUrl()}});
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
      [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("Physicscut", "Main");
  return QGuiApplication::exec();
}
