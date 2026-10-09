#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QAbstractListModel>
#include <QStringList>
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
  // Display names, index = speaker - 1. Empty when speakers weren't detected.
  Q_PROPERTY(QStringList speakers READ speakers NOTIFY edited)

 public:
  static constexpr int kStart = Qt::UserRole + 1;
  static constexpr int kEnd = Qt::UserRole + 2;
  static constexpr int kText = Qt::UserRole + 3;
  static constexpr int kSpeaker = Qt::UserRole + 4;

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
  [[nodiscard]] QStringList speakers() const { return names_; }
  [[nodiscard]] std::vector<std::string> speakerNames() const;
  // speakers: how many distinct speakers the captions use.
  void Reset(std::vector<pbsub::Caption> items, int speakers = 0);

  Q_INVOKABLE [[nodiscard]] int indexAt(qint64 ms) const;
  Q_INVOKABLE [[nodiscard]] QString textAt(qint64 ms) const;
  Q_INVOKABLE void setText(int row, const QString& text);
  Q_INVOKABLE void remove(int row);
  Q_INVOKABLE void clear() { Reset({}); }
  // 1-based speaker of the caption showing at ms, or 0.
  Q_INVOKABLE [[nodiscard]] int speakerAt(qint64 ms) const;
  Q_INVOKABLE void renameSpeaker(int speaker, const QString& name);
  // Moves a caption to the next speaker, wrapping back to the first.
  Q_INVOKABLE void cycleSpeaker(int row);
  // Timing edits from the timeline; limit is the media length in ms. Each
  // clamps against the neighbours and returns whether anything changed.
  Q_INVOKABLE bool retime(int row, qint64 start, qint64 end, qint64 limit);
  Q_INVOKABLE bool shift(int row, qint64 start, qint64 limit);
  // New empty caption at ms; its row, or -1 when there's no room there.
  Q_INVOKABLE int insertAt(qint64 ms, qint64 limit);

 signals:
  void edited();
  // A caption was added at row, ready for its text.
  void inserted(int row);

 private:
  void Bump();
  void TimesChanged(int row);

  std::vector<pbsub::Caption> items_;
  QStringList names_;
  int revision_ = 0;
};
