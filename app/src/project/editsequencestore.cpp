#include "editsequencestore.h"
#include "editsequencecodec.h"
#include "editsequencehistorystore.h"
#include "subtitletrackstore.h"
#include "soundcuestore.h"
#include "projectdraft.h"
#include <QHash>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
constexpr qint64 maximumStoredBytes = 64LL * 1024 * 1024;
bool fail(QString* error, const QString& message)
{ if (error) *error = message; return false; }
bool sqlFailed(const QSqlQuery& query, QString* error)
{ return fail(error, QStringLiteral("剪辑版本存取失败：") + query.lastError().text()); }
bool encodeAll(const QList<EditSequenceDraft>& sequences, QList<QByteArray>* encoded, QString* error)
{
    if (error) error->clear();
    if (sequences.size() > 200) return fail(error, QStringLiteral("当前作品最多保存 200 份剪辑版本。"));
    QHash<QString, QString> owners;
    QHash<QString, const EditSequenceDraft*> byVersion;
    QSet<QString> versions, revisions;
    qint64 bytes = 0;
    for (const auto& sequence : sequences) {
        QByteArray data;
        if (!encodeEditSequence(sequence, &data, error)) return false;
        if (versions.contains(sequence.versionId) || revisions.contains(sequence.revisionId)
            || (owners.contains(sequence.sequenceId) && owners.value(sequence.sequenceId) != sequence.episodeId))
            return fail(error, QStringLiteral("剪辑版本/修订重复或同一序列属于不同剧集。"));
        owners.insert(sequence.sequenceId, sequence.episodeId);
        byVersion.insert(sequence.versionId, &sequence);
        versions.insert(sequence.versionId); revisions.insert(sequence.revisionId);
        bytes += data.size();
        if (bytes > maximumStoredBytes) return fail(error, QStringLiteral("作品剪辑数据超过 64 MiB。"));
        encoded->append(std::move(data));
    }
    for (const auto& sequence : sequences) {
        if (versions.contains(sequence.sequenceId) || revisions.contains(sequence.sequenceId)
            || revisions.contains(sequence.versionId))
            return fail(error, QStringLiteral("序列、版本与修订的全局身份冲突。"));
        // 已删除的父版本可保留来源身份；现存父版本必须属于同一序列且无循环。
        QSet<QString> visited{sequence.versionId};
        auto parentId = sequence.parentVersionId;
        if (owners.contains(parentId) || revisions.contains(parentId))
            return fail(error, QStringLiteral("父版本引用了序列或修订身份，不能当作版本来源。"));
        while (byVersion.contains(parentId)) {
            const auto* parent = byVersion.value(parentId);
            if (parent->sequenceId != sequence.sequenceId || visited.contains(parentId))
                return fail(error, QStringLiteral("剪辑版本的父版本属于其他序列或形成循环。"));
            visited.insert(parentId); parentId = parent->parentVersionId;
        }
    }
    return true;
}
}

bool validateProjectEditSequences(const ProjectDraft& project, QString* error)
{
    QSet<QString> episodes;
    for (const auto& episode : project.episodes) episodes.insert(episode.id);
    for (const auto& sequence : project.editSequences)
        if (!episodes.contains(sequence.episodeId)) return fail(error, QStringLiteral("剪辑版本所属剧集不存在，原数据已保留。"));
    QList<QByteArray> encoded;
    return encodeAll(project.editSequences, &encoded, error);
}

bool createEditSequenceTable(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    return query.exec(QStringLiteral("CREATE TABLE edit_sequence_versions(version_id TEXT PRIMARY KEY, sequence_id TEXT NOT NULL, "
        "revision_id TEXT NOT NULL UNIQUE, episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
        "data_json TEXT NOT NULL)")) || sqlFailed(query, error);
}

bool loadEditSequences(const QSqlDatabase& database, QList<EditSequenceDraft>* sequences, QString* error)
{
    if (!sequences) return fail(error, QStringLiteral("缺少剪辑版本接收对象。"));
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT version_id,sequence_id,revision_id,episode_id,data_json "
                                   "FROM edit_sequence_versions ORDER BY rowid"))) return sqlFailed(query, error);
    QList<EditSequenceDraft> result;
    qint64 bytes = 0;
    while (query.next()) {
        const auto data = query.value(4).toString().toUtf8();
        bytes += data.size();
        if (result.size() >= 200 || bytes > maximumStoredBytes) return fail(error, QStringLiteral("剪辑版本数量或存储数据超过上限。"));
        EditSequenceDraft sequence;
        if (!decodeEditSequence(data, &sequence, error)) return false;
        if (sequence.versionId != query.value(0).toString() || sequence.sequenceId != query.value(1).toString()
            || sequence.revisionId != query.value(2).toString() || sequence.episodeId != query.value(3).toString())
            return fail(error, QStringLiteral("剪辑版本数据库键与内部身份不一致，原数据已保留。"));
        result.append(std::move(sequence));
    }
    if (query.lastError().isValid()) return sqlFailed(query, error);
    QList<QByteArray> encoded;
    if (!encodeAll(result, &encoded, error)) return false;
    *sequences = std::move(result);
    return true;
}

bool saveEditSequences(const QSqlDatabase& database, const QList<EditSequenceDraft>& sequences, QString* error)
{
    QList<QByteArray> encoded;
    if (!encodeAll(sequences, &encoded, error)) return false;
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("DELETE FROM edit_sequence_versions"))) return sqlFailed(query, error);
    for (qsizetype index = 0; index < sequences.size(); ++index) {
        const auto& s = sequences[index];
        query.prepare(QStringLiteral("INSERT INTO edit_sequence_versions(version_id,sequence_id,revision_id,episode_id,data_json) VALUES(?,?,?,?,?)"));
        query.addBindValue(s.versionId); query.addBindValue(s.sequenceId); query.addBindValue(s.revisionId); query.addBindValue(s.episodeId);
        query.addBindValue(QString::fromUtf8(encoded[index]));
        if (!query.exec()) return sqlFailed(query, error);
    }
    return true;
}

bool sanitizeEditSequencesForPackage(const QSqlDatabase& database, bool story, bool storyboard, bool versions, QString* error, bool visualReferences,
    bool restrictLanguages, const QStringList& languages)
{
    if (!database.tables().contains(QStringLiteral("edit_sequence_versions"))) return true;
    QList<EditSequenceDraft> sequences;
    if (!loadEditSequences(database, &sequences, error)) return false;
    bool excludedImages = false;
    if (!visualReferences) {
        // 图片也可能只登记为替代素材或只存在于历史；排除图片范围时一并排除其来源记录。
        const QString imageCondition = "((j.key='image' AND j.type='object') OR (j.key='kind' AND j.value='visual'))";
        QStringList checks{QString("SELECT EXISTS(SELECT 1 FROM edit_sequence_versions v,json_tree(v.data_json) j WHERE %1)").arg(imageCondition),
            QString("SELECT EXISTS(SELECT 1 FROM content_history h,json_tree(h.snapshot_json,'$.editSequences') j WHERE %1)").arg(imageCondition)};
        if (database.tables().contains(QStringLiteral("edit_sequence_history")))
            checks.append(QString("SELECT EXISTS(SELECT 1 FROM edit_sequence_history h,json_tree(h.data_json) j WHERE %1)").arg(imageCondition));
        for (const auto& sql : checks) {
            QSqlQuery query(database);
            if (!query.exec(sql) || !query.next()) return sqlFailed(query, error);
            excludedImages = excludedImages || query.value(0).toBool();
        }
    }
    if (restrictLanguages) {
        QSet<QString> allowedLanguages;
        for (const auto& language : languages) allowedLanguages.insert(language.trimmed().toCaseFolded());
        const auto selectedLanguage = [&allowedLanguages](const QString& language) {
            return !language.trimmed().isEmpty()
                && allowedLanguages.contains(language.trimmed().toCaseFolded());
        };
        QSet<QString> dialogueIds;
        QSqlQuery dialogue(database);
        if (database.tables().contains(QStringLiteral("dialogue_lines"))) {
            if (!dialogue.exec(QStringLiteral("SELECT line_id,data_json FROM dialogue_lines")))
                return sqlFailed(dialogue, error);
            while (dialogue.next()) {
                const auto document = QJsonDocument::fromJson(dialogue.value(1).toString().toUtf8());
                if (!document.isObject()) return fail(error, QStringLiteral("对白语言记录损坏，无法筛选剪辑版本。"));
                if (selectedLanguage(document.object().value(QStringLiteral("language")).toString()))
                    dialogueIds.insert(dialogue.value(0).toString());
            }
            if (dialogue.lastError().isValid()) return sqlFailed(dialogue, error);
        }
        QSet<QString> soundCueIds;
        if (database.tables().contains(QStringLiteral("sound_cues"))) {
            QSqlQuery cues(database);
            if (!cues.exec(QStringLiteral("SELECT cue_id,data_json FROM sound_cues"))) return sqlFailed(cues, error);
            while (cues.next()) {
                const auto document = QJsonDocument::fromJson(cues.value(1).toString().toUtf8());
                if (!document.isObject()) return fail(error, QStringLiteral("声音语言记录损坏，无法筛选剪辑版本。"));
                const auto language = document.object().value(QStringLiteral("language")).toString();
                if (language.trimmed().isEmpty() || selectedLanguage(language))
                    soundCueIds.insert(cues.value(0).toString());
            }
            if (cues.lastError().isValid()) return sqlFailed(cues, error);
        }
        QSet<QString> subtitleTrackIds;
        if (database.tables().contains(QStringLiteral("subtitle_tracks"))) {
            QList<SubtitleTrackDraft> tracks;
            if (!loadSubtitleTracks(database, &tracks, error)) return false;
            for (const auto& track : tracks)
                if (selectedLanguage(track.language)) subtitleTrackIds.insert(track.id);
        }
        for (auto& sequence : sequences) {
            if (!selectedLanguage(sequence.language)) continue;
            for (auto& track : sequence.audioTracks) {
                track.name = QStringLiteral("声音");
                track.clips.removeIf([&](const auto& clip) {
                    return (!clip.dialogueId.isEmpty() && !dialogueIds.contains(clip.dialogueId))
                        || (!clip.soundCueId.isEmpty() && !soundCueIds.contains(clip.soundCueId));
                });
            }
            for (auto& track : sequence.videoTracks) track.name = QStringLiteral("画面");
            sequence.subtitleBindings.removeIf([&](const auto& binding) {
                if (!subtitleTrackIds.contains(binding.trackId)) return true;
                return binding.origin && !selectedLanguage(binding.origin->language);
            });
            // 这些自由文字项没有语言标签；移除它们可避免混合语言注释、图卡和历史进入单语言包。
            sequence.annotations.clear();
            sequence.groups.clear();
            sequence.graphicTracks.clear();
            sequence.productionRecords.clear();
            sequence.multicamGroups.clear();
            sequence.syncGroups.clear();
            sequence.lockedIds.clear();
        }
    }
    // 现有资料包没有单独剪辑范围；归入版本，且其镜头/对白/图片关联依赖所选内容。
    // 排除任一依赖时整体排除，避免留下看似完整的序列或泄漏旧身份/版本名称。
    if (!story || !storyboard || !versions || excludedImages) {
        QSqlQuery query(database);
        if (database.tables().contains(QStringLiteral("edit_sequence_history"))
            && !query.exec(QStringLiteral("DELETE FROM edit_sequence_history"))) return sqlFailed(query, error);
        if (!query.exec(QStringLiteral("DELETE FROM edit_sequence_versions"))
            || !query.exec(QStringLiteral("UPDATE content_history SET snapshot_json=json_remove(snapshot_json,'$.editSequences') "
                                          "WHERE scope_type='project'"))) return sqlFailed(query, error);
    } else if (restrictLanguages) {
        QSet<QString> allowedLanguages;
        for (const auto& language : languages) allowedLanguages.insert(language.trimmed().toCaseFolded());
        QSet<QString> existingVersions;
        QSet<QString> retainedVersions;
        for (const auto& sequence : sequences) existingVersions.insert(sequence.versionId);
        sequences.removeIf([&](const auto& sequence) {
            return !allowedLanguages.contains(sequence.language.trimmed().toCaseFolded());
        });
        for (const auto& sequence : sequences) retainedVersions.insert(sequence.versionId);
        for (auto& sequence : sequences)
            if (existingVersions.contains(sequence.parentVersionId)
                && !retainedVersions.contains(sequence.parentVersionId)) sequence.parentVersionId.clear();
        if (!saveEditSequences(database, sequences, error)
            || !resetSequenceHistoriesForPackage(database, sequences, error)) return false;
    }
    return true;
}

} // 命名空间 sceneforge::project
