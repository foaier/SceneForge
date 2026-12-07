#include "audioformatmigration.h"
#include "dialoguelinestore.h"
#include "soundcuestore.h"
#include "projectdraft.h"
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
bool validateLegacyAudioFormats(const QSqlDatabase& database, QString* error, bool requireLegacySamples)
{
    const auto fail = [&] {
        if (error) *error = QStringLiteral("旧版声音记录损坏或包含不属于该版本的采样格式，原记录已保留。");
        return false;
    };
    ProjectDraft draft;
    if (!loadDialogueLines(database, &draft.dialogueLines, error) || !loadSoundCues(database, &draft.soundCues, error)) return false;
    const auto legacy = [](const AudioClipDraft& clip) {
        const auto& f = clip.format;
        return (f.bitsPerSample == 8 || f.bitsPerSample == 16) && !f.floatingPoint && !f.validBitsPerSample;
    };
    for (const auto& line : draft.dialogueLines) for (const auto& clip : line.audioCandidates)
        if (!clip.generation.isEmpty() || (requireLegacySamples && !legacy(clip))) return fail();
    for (const auto& cue : draft.soundCues) for (const auto& clip : cue.candidates) if (requireLegacySamples && !legacy(clip)) return fail();
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT episode_id FROM episodes"))) return fail();
    while (query.next()) { EpisodeDraft episode; episode.id = query.value(0).toString(); draft.episodes.append(episode); }
    if (query.lastError().isValid()) return fail();
    query.finish();
    if (!query.exec(QStringLiteral("SELECT asset_id,media_type,format,file_size FROM media_assets"))) return fail();
    while (query.next()) {
        MediaAssetDraft asset;
        asset.id = query.value(0).toString(); asset.mediaType = query.value(1).toString();
        asset.format = query.value(2).toString(); asset.fileSize = query.value(3).toLongLong(); draft.mediaAssets.append(asset);
    }
    if (query.lastError().isValid()) return fail();
    return validateDialogueAudio(draft, error) && validateSoundCues(draft, error);
}
} // 命名空间 sceneforge::project
