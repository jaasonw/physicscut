#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QUrl>
#include <QtQml/QQmlExtensionPlugin>

#include "thumbs.h"
#include "tool_path.h"

Q_IMPORT_QML_PLUGIN(PhysicscutPlugin)

namespace {

// Clicking outside any focused text input clears focus so hotkeys resume.
class OutsideClickUnfocus final : public QObject {
 public:
  using QObject::QObject;

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() == QEvent::MouseButtonPress) {
      if (auto* win = qobject_cast<QQuickWindow*>(watched)) {
        if (QQuickItem* focused = win->activeFocusItem();
            focused != nullptr && (focused->inherits("QQuickTextInput") ||
                                   focused->inherits("QQuickTextEdit"))) {
          if (const auto* mouse = dynamic_cast<QMouseEvent*>(event);
              mouse != nullptr && !focused->contains(focused->mapFromScene(
                                      mouse->scenePosition()))) {
            focused->setFocus(false);
          }
        }
      }
    }
    return QObject::eventFilter(watched, event);
  }
};

}  // namespace

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  QGuiApplication::setOrganizationName("physicscut");
  QGuiApplication::setApplicationName("physicscut");
  // Ensure portable physicscut.ini exists beside the executable on first run.
  if (QFile cfg(physicscut::ConfigPath());
      !cfg.exists() && cfg.open(QIODevice::WriteOnly)) {
    cfg.write("; physicscut portable configuration\n");
  }
  OutsideClickUnfocus unfocus(&app);
  app.installEventFilter(&unfocus);

  QQmlApplicationEngine engine;
  engine.addImageProvider("thumbs", new ThumbProvider);
  const QStringList args = QGuiApplication::arguments();
  QList<QUrl> files;
  for (const QString& a : args.mid(1)) files.append(QUrl::fromLocalFile(a));
  engine.setInitialProperties({{"initialFiles", QVariant::fromValue(files)}});
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
      [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("Physicscut", "Main");
  return QGuiApplication::exec();
}
