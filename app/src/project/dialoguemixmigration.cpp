#include "dialoguemixmigration.h"
#include "dialoguelinestore.h"
#include "projectdraft.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
bool validateNoPrematureDialogueMix(const QSqlDatabase& database, QString* error)
{
    const auto fail = [&] {
        if (error) *error = QStringLiteral("旧版对白记录损坏或提前包含混音设置，原记录已保留。");
        return false;
    };
    QSqlQuery query(database);
    if (!query.exec("SELECT data_json FROM dialogue_lines")) return fail();
    while (query.next()) {
        const auto document = QJsonDocument::fromJson(query.value(0).toString().toUtf8());
        if (!document.isObject()) return fail();
        const auto line = document.object();
        // 直接核对字段是否出现，避免显式默认值在解码后被当作旧版合法数据。
        for (const auto& audio : line.value("audioCandidates").toArray())
            if (audio.toObject().contains("mixSettings")) return fail();
    }
    if (query.lastError().isValid()) return fail();
    return true;
}
bool validatePreDialogueMix(const QSqlDatabase& database, QString* error)
{
    return validateNoPrematureDialogueMix(database, error) && validateStoredDialogueAudio(database, error);
}
bool validateStoredDialogueAudio(const QSqlDatabase& database, QString* error)
{
    ProjectDraft draft;
    if (!loadDialogueLines(database, &draft.dialogueLines, error)) return false;
    const auto fail = [&] {
        if (error) *error = QStringLiteral("无法核验旧版对白的音频登记，原记录已保留。");
        return false;
    };
    QSqlQuery query(database);
    if (!query.exec("SELECT asset_id,media_type,format,file_size,source_type FROM media_assets")) return fail();
    while (query.next()) {
        MediaAssetDraft asset;
        asset.id = query.value(0).toString(); asset.mediaType = query.value(1).toString(); asset.format = query.value(2).toString();
        asset.fileSize = query.value(3).toLongLong(); asset.sourceType = query.value(4).toString(); draft.mediaAssets.append(asset);
    }
    if (query.lastError().isValid()) return fail();
    return validateDialogueAudio(draft, error);
}
}
