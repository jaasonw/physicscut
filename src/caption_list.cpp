#include "caption_list.h"

int CaptionList::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : count();
}

QVariant CaptionList::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= count()) return {};
  const physicscut::Caption& c =
      items_.at(static_cast<std::size_t>(index.row()));
  switch (role) {
    case kStart:
      return QVariant::fromValue(c.start);
    case kEnd:
      return QVariant::fromValue(c.end);
    case kSpeaker:
      return c.speaker;
    case kText:
    case Qt::DisplayRole:
      return QString::fromStdString(c.text);
    default:
      return {};
  }
}

bool CaptionList::setData(const QModelIndex& index, const QVariant& value,
                          int role) {
  if (!index.isValid() || role != kText) return false;
  setText(index.row(), value.toString());
  return true;
}

QHash<int, QByteArray> CaptionList::roleNames() const {
  return {
      {kStart, "start"}, {kEnd, "end"}, {kText, "text"}, {kSpeaker, "speaker"}};
}

void CaptionList::Reset(std::vector<physicscut::Caption> items, int speakers) {
  State next{.items = std::move(items), .names = {}};
  for (int i = 1; i <= speakers; ++i) {
    next.names.append(QString("Speaker %1").arg(i));
  }
  Record(Snapshot());
  Restore(std::move(next));
}

void CaptionList::clear() {
  history_.Clear();
  Restore({});
}

bool CaptionList::Undo() {
  auto state = history_.Undo(Snapshot());
  if (!state) return false;
  Restore(std::move(*state));
  return true;
}

bool CaptionList::Redo() {
  auto state = history_.Redo(Snapshot());
  if (!state) return false;
  Restore(std::move(*state));
  return true;
}

void CaptionList::Record(State before) {
  history_.Record(std::move(before));
  emit recorded();
}

void CaptionList::Restore(State state) {
  beginResetModel();
  items_ = std::move(state.items);
  names_ = std::move(state.names);
  endResetModel();
  Bump();
}

std::vector<std::string> CaptionList::speakerNames() const {
  std::vector<std::string> out;
  for (const QString& n : names_) out.push_back(n.toStdString());
  return out;
}

int CaptionList::speakerAt(qint64 ms) const {
  const int i = indexAt(ms);
  return i < 0 ? 0 : items_.at(static_cast<std::size_t>(i)).speaker;
}

void CaptionList::renameSpeaker(int speaker, const QString& name) {
  if (speaker < 1 || speaker > names_.size()) return;
  const QString next = name.trimmed();
  if (names_.at(speaker - 1) == next) return;
  Record(Snapshot());
  names_[speaker - 1] = next;
  Bump();
}

void CaptionList::cycleSpeaker(int row) {
  if (row < 0 || row >= count() || names_.isEmpty()) return;
  Record(Snapshot());
  int& s = items_.at(static_cast<std::size_t>(row)).speaker;
  s = s >= names_.size() ? 1 : s + 1;
  emit dataChanged(index(row), index(row), {kSpeaker});
  Bump();
}

bool CaptionList::retime(int row, qint64 start, qint64 end, qint64 limit,
                         bool record) {
  if (row < 0) return false;
  State before = record ? Snapshot() : State{};
  if (!physicscut::RetimeCaption(items_, static_cast<std::size_t>(row), start,
                                 end, limit)) {
    return false;
  }
  if (record) Record(std::move(before));
  TimesChanged(row);
  return true;
}

bool CaptionList::shift(int row, qint64 start, qint64 limit, bool record) {
  if (row < 0) return false;
  State before = record ? Snapshot() : State{};
  if (!physicscut::MoveCaption(items_, static_cast<std::size_t>(row), start,
                               limit)) {
    return false;
  }
  if (record) Record(std::move(before));
  TimesChanged(row);
  return true;
}

int CaptionList::insertAt(qint64 ms, qint64 limit) {
  // Model rows must be announced before they change, so place it on a copy.
  auto next = items_;
  const auto at = physicscut::InsertCaption(next, ms, limit);
  if (!at) return -1;
  const int row = static_cast<int>(*at);
  Record(Snapshot());
  beginInsertRows({}, row, row);
  items_ = std::move(next);
  endInsertRows();
  Bump();
  emit inserted(row);
  return row;
}

bool CaptionList::split(int row, qint64 atMs, int textPos) {
  if (row < 0 || row >= count()) return false;
  int byte_pos = -1;
  if (textPos > 0) {
    const QString qtext =
        QString::fromStdString(items_.at(static_cast<std::size_t>(row)).text);
    if (textPos < qtext.size()) {
      byte_pos = static_cast<int>(qtext.left(textPos).toUtf8().size());
    }
  }
  auto next = items_;
  if (!physicscut::SplitCaption(next, static_cast<std::size_t>(row), atMs,
                                byte_pos)) {
    return false;
  }
  Record(Snapshot());
  beginInsertRows({}, row + 1, row + 1);
  items_ = std::move(next);
  endInsertRows();
  emit dataChanged(index(row), index(row), {kEnd, kText});
  Bump();
  return true;
}

void CaptionList::TimesChanged(int row) {
  emit dataChanged(index(row), index(row), {kStart, kEnd});
  Bump();
}

int CaptionList::indexAt(qint64 ms) const {
  return physicscut::CaptionAt(items_, ms);
}

QString CaptionList::textAt(qint64 ms) const {
  const int i = indexAt(ms);
  return i < 0 ? QString()
               : QString::fromStdString(
                     items_.at(static_cast<std::size_t>(i)).text);
}

void CaptionList::setText(int row, const QString& text) {
  if (row < 0 || row >= count()) return;
  std::string& cur = items_.at(static_cast<std::size_t>(row)).text;
  std::string next = text.trimmed().toStdString();
  if (cur == next) return;
  Record(Snapshot());
  cur = std::move(next);
  emit dataChanged(index(row), index(row), {kText});
  Bump();
}

void CaptionList::remove(int row) {
  if (row < 0 || row >= count()) return;
  Record(Snapshot());
  beginRemoveRows({}, row, row);
  items_.erase(items_.begin() + row);
  endRemoveRows();
  Bump();
}

void CaptionList::Bump() {
  ++revision_;
  emit edited();
}
