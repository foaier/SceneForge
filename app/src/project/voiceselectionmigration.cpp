#include "voiceselectionmigration.h"
#include "voiceprofilestore.h"
#include "dialoguelinestore.h"
#include "projectdraft.h"
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
bool validateLegacySpeechState(const QSqlDatabase& database, bool allowSelection, QString* error)
{
    const auto fail = [&] { if (error) *error = QStringLiteral("旧角色声音或对白记录损坏，或包含后续版本的声音选择/朗读控制字段，原记录已保留。"); return false; };
    ProjectDraft draft;
    if (!loadVoiceProfiles(database, &draft.voiceProfiles, error) || !loadDialogueLines(database, &draft.dialogueLines, error)) return false;
    for (const auto& profile : draft.voiceProfiles) if (!allowSelection && !profile.speechSelection.isEmpty()) return fail();
    for (const auto& line : draft.dialogueLines) {
        if (!line.speechPlan.isEmpty()) return fail();
        for (const auto& audio : line.audioCandidates)
            if ((!allowSelection && audio.inputSnapshot.contains("speechSelection")) || audio.inputSnapshot.contains("speechPlan") || audio.generation.contains("speechPlan")) return fail();
    }
    QSqlQuery query(database);
    if (!query.exec("SELECT item_id,item_type FROM bible_items")) return fail();
    while (query.next()) { BibleItemDraft item; item.id = query.value(0).toString(); item.itemType = query.value(1).toString(); draft.bibleItems.append(item); }
    if (query.lastError().isValid()) return fail(); query.finish();
    if (!query.exec("SELECT episode_id FROM episodes")) return fail();
    while (query.next()) { EpisodeDraft item; item.id = query.value(0).toString(); draft.episodes.append(item); }
    if (query.lastError().isValid()) return fail(); query.finish();
    if (!query.exec("SELECT asset_id,media_type,format,file_size,source_type FROM media_assets")) return fail();
    while (query.next()) {
        MediaAssetDraft item; item.id = query.value(0).toString(); item.mediaType = query.value(1).toString();
        item.format = query.value(2).toString(); item.fileSize = query.value(3).toLongLong(); item.sourceType = query.value(4).toString(); draft.mediaAssets.append(item);
    }
    if (query.lastError().isValid()) return fail();
    return validateVoiceProfiles(draft, error) && validateDialogueLines(draft, error) && validateDialogueAudio(draft, error);
}
}
bool validatePreVoiceSelection(const QSqlDatabase& database, QString* error) { return validateLegacySpeechState(database, false, error); }
bool validatePreSpeechPlan(const QSqlDatabase& database, QString* error) { return validateLegacySpeechState(database, true, error); }
}
