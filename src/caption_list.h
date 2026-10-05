#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QAbstractListModel>
#include <vector>

#include "captions.h"

// Editable caption list for QML. Times are source milliseconds.
class CaptionList : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Owned by Transcriber")
  Q_PROPERTY(int count READ count NOTIFY edited)
  // Bumps on every change so bindings like textAt() re-evaluate.
  Q_PROPERTY(int revision READ revision NOTIFY edited)

 public:
  static constexpr int kStart = Qt::UserRole + 1;
  static constexpr int kEnd = Qt::UserRole + 2;
  static constexpr int kText = Qt::UserRole + 3;

  using QAbstractListModel::QAbstractListModel;

  [[nodiscard]] int rowCount(const QModelIndex& parent) const override;
  [[nodiscard]] QVariant data(const QModelIndex& index,
                              int role) const override;
  bool setData(const QModelIndex& index, const QVariant& value,
               int role) override;
  [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

  [[nodiscard]] int count() const { return static_cast<int>(items_.size()); }
  [[nodiscard]] int revision() const { return revision_; }
  [[nodiscard]] const std::vector<pbsub::Caption>& items() const {
    return items_;
  }
  void Reset(std::vector<pbsub::Caption> items);

  Q_INVOKABLE [[nodiscard]] int indexAt(qint64 ms) const;
  Q_INVOKABLE [[nodiscard]] QString textAt(qint64 ms) const;
  Q_INVOKABLE void setText(int row, const QString& text);
  Q_INVOKABLE void remove(int row);
  Q_INVOKABLE void clear() { Reset({}); }

 signals:
  void edited();

 private:
  void Bump();

  std::vector<pbsub::Caption> items_;
  int revision_ = 0;
};
