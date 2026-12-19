#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QString>

namespace physicscut {

// Prefers a portable binary next to the executable, falling back to PATH.
inline QString FindTool(const char* name) {
  const QString n = QString::fromLatin1(name);
  if (const QString local = QStandardPaths::findExecutable(
          n, {QCoreApplication::applicationDirPath()});
      !local.isEmpty()) {
    return local;
  }
  return QStandardPaths::findExecutable(n);
}

// Portable INI config stored directly beside the executable.
inline QString ConfigPath() {
  return QDir(QCoreApplication::applicationDirPath())
      .filePath("physicscut.ini");
}

// A "models" folder beside the exe or in a parent (dev builds sit in
// build/<preset>).
inline QString DefaultModelsDir() {
  QDir d(QCoreApplication::applicationDirPath());
  for (int i = 0; i < 4; ++i) {
    if (d.exists("models")) return d.filePath("models");
    if (!d.cdUp()) break;
  }
  return QDir(QCoreApplication::applicationDirPath()).filePath("models");
}

}  // namespace physicscut
