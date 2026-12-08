#pragma once

#include "editsequence.h"
#include <QByteArray>
#include <QStringList>

namespace sceneforge::project {

// 历史快照不引用可变草稿；分支保留，撤销栈只决定下一次重做的去向。
struct SequenceHistoryEntry {
    QString id, parentId, createdAt, summary;
    EditSequenceDraft sequence;
};
struct SequenceEditHistory {
    QString versionId, currentId;
    QList<SequenceHistoryEntry> entries;
    QStringList redoIds;
};
struct SequenceHistoryMove {
    QString versionId, expectedCurrentId, targetId;
    bool redo = false;
};

bool sameSequenceContent(EditSequenceDraft left, EditSequenceDraft right);
const SequenceHistoryEntry* sequenceHistoryEntry(const SequenceEditHistory& history, const QString& id);
bool validateSequenceHistory(const SequenceEditHistory& history, const EditSequenceDraft& current, QString* error);
bool appendSequenceHistory(SequenceEditHistory* history, const EditSequenceDraft& sequence, const QString& summary, QString* error);
bool moveSequenceHistory(SequenceEditHistory* history, const SequenceHistoryMove& move, const EditSequenceDraft& candidate, QString* error);
bool encodeSequenceHistory(const SequenceEditHistory& history, const EditSequenceDraft& current, QByteArray* bytes, QString* error);
bool decodeSequenceHistory(const QByteArray& bytes, const EditSequenceDraft& current, SequenceEditHistory* history, QString* error);

} // 命名空间 sceneforge::project
