#include "caption_list.h"

int CaptionList::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : count();
}

QVariant CaptionList::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= count()) return {};
  const pbsub::Caption& c = items_.at(static_cast<std::size_t>(index.row()));
  switch (role) {
    case kStart:
      return QVariant::fromValue(c.start);
    case kEnd:
      return QVariant::fromValue(c.end);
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
  return {{kStart, "start"}, {kEnd, "end"}, {kText, "text"}};
}

void CaptionList::Reset(std::vector<pbsub::Caption> items) {
  beginResetModel();
  items_ = std::move(items);
  endResetModel();
  Bump();
}

int CaptionList::indexAt(qint64 ms) const {
  return pbsub::CaptionAt(items_, ms);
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
  cur = std::move(next);
  emit dataChanged(index(row), index(row), {kText});
  Bump();
}

void CaptionList::remove(int row) {
  if (row < 0 || row >= count()) return;
  beginRemoveRows({}, row, row);
  items_.erase(items_.begin() + row);
  endRemoveRows();
  Bump();
}

void CaptionList::Bump() {
  ++revision_;
  emit edited();
}
