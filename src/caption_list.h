#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QAbstractListModel>
#include <QStringList>
#include <vector>

#include "captions.h"
#include "undo.h"

// Editable caption list for QML, across every loaded video. Times are
// milliseconds in the caption's own video (its `source` index).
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
  static constexpr int kSource = Qt::UserRole + 5;

  using QAbstractListModel::QAbstractListModel;

  [[nodiscard]] int rowCount(const QModelIndex& parent) const override;
  [[nodiscard]] QVariant data(const QModelIndex& index,
                              int role) const override;
  bool setData(const QModelIndex& index, const QVariant& value,
               int role) override;
  [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

  [[nodiscard]] int count() const { return static_cast<int>(items_.size()); }
  [[nodiscard]] int revision() const { return revision_; }
  [[nodiscard]] const std::vector<physicscut::Caption>& items() const {
    return items_;
  }
  [[nodiscard]] QStringList speakers() const { return names_; }
  [[nodiscard]] std::vector<std::string> speakerNames() const;
  // Replaces video `source`'s captions (a new transcript) as one undo step.
  // speakers: how many distinct speakers the captions use.
  void Reset(std::vector<physicscut::Caption> items, int speakers = 0,
             int source = 0);
  [[nodiscard]] bool canUndo() const { return history_.CanUndo(); }
  [[nodiscard]] bool canRedo() const { return history_.CanRedo(); }
  bool Undo();
  bool Redo();
  void DropRedo() { history_.ClearRedo(); }

  Q_INVOKABLE [[nodiscard]] int indexAt(qint64 ms, int source = 0) const;
  Q_INVOKABLE [[nodiscard]] QString textAt(qint64 ms, int source = 0) const;
  Q_INVOKABLE void setText(int row, const QString& text);
  Q_INVOKABLE void remove(int row);
  // Empties the list and its history (a new file).
  Q_INVOKABLE void clear();
  // 1-based speaker of the caption showing at ms, or 0.
  Q_INVOKABLE [[nodiscard]] int speakerAt(qint64 ms, int source = 0) const;
  Q_INVOKABLE void renameSpeaker(int speaker, const QString& name);
  // Moves a caption to the next speaker, wrapping back to the first.
  Q_INVOKABLE void cycleSpeaker(int row);
  // Timing edits from the timeline; limit is the media length in ms. Each
  // clamps against the neighbours and returns whether anything changed.
  // record=false lets a drag share one undo step.
  Q_INVOKABLE bool retime(int row, qint64 start, qint64 end, qint64 limit,
                          bool record = true);
  Q_INVOKABLE bool shift(int row, qint64 start, qint64 limit,
                         bool record = true);
  // New empty caption at ms; its row, or -1 when there's no room there.
  Q_INVOKABLE int insertAt(qint64 ms, qint64 limit, int source = 0);
  // Splits row into two touching captions. textPos is a UTF-16 offset (-1
  // auto).
  Q_INVOKABLE bool split(int row, qint64 atMs = -1, int textPos = -1);

 signals:
  void edited();
  // A caption was added at row, ready for its text.
  void inserted(int row);
  // An edit left an undo step (see History).
  void recorded();

 private:
  struct State {
    std::vector<physicscut::Caption> items;
    QStringList names;
  };

  void Bump();
  void TimesChanged(int row);
  void Record(State before);
  [[nodiscard]] State Snapshot() const {
    return {.items = items_, .names = names_};
  }
  void Restore(State state);

  std::vector<physicscut::Caption> items_;
  QStringList names_;
  physicscut::UndoStack<State> history_;
  int revision_ = 0;
};
