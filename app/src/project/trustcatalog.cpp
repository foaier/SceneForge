#include "trustcatalog.h"
#include "editsequencecodec.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace sceneforge::project {
QString trustDigest(const QVariant& value)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument::fromVariant(QVariantMap{{"value", value}}).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}

QString trustContentDigest(const QVariantMap& asset)
{
    const auto observed = asset.value("observed").toMap();
    QVariantMap content;
    for (const auto& field : {"sha256", "text", "description", "contentDigest", "fontFamily"})
        if (observed.contains(field)) content.insert(field, observed.value(field));
    return trustDigest(content);
}

QVariantMap trustAssetCatalog(const ProjectInfo& info, const ProjectDraft& draft, const QVariantMap& provenance)
{
    QVariantMap catalog;
    const auto add = [&](const QString& kind, const QString& id, const QString& title,
                         const QVariantMap& observed = QVariantMap{}) {
        const auto key = kind + ":" + id;
        catalog.insert(key, QVariantMap{{"key", key}, {"kind", kind}, {"objectId", id},
            {"title", title}, {"observed", observed}, {"locations", QVariantList{}}, {"sourceKeys", QStringList{}}});
        return key;
    };
    const auto link = [&](const QString& child, const QString& source, const QVariantMap& location = QVariantMap{}) {
        if (!catalog.contains(source) || !catalog.contains(child) || source == child) return;
        auto target = catalog.value(child).toMap(); auto sources = target.value("sourceKeys").toStringList();
        if (!sources.contains(source)) sources.append(source);
        target.insert("sourceKeys", sources); catalog.insert(child, target);
        auto parent = catalog.value(source).toMap(); auto locations = parent.value("locations").toList();
        auto actual = location; actual.insert("key", child); actual.insert("title", target.value("title"));
        if (!locations.contains(actual)) locations.append(actual);
        parent.insert("locations", locations); catalog.insert(source, parent);
    };
    add("project", info.id, info.name, {{"text", draft.brief.storySynopsis}, {"description", draft.brief.description}});
    for (const auto& asset : draft.mediaAssets)
        add("media", asset.id, asset.sourceName, {{"mediaType", asset.mediaType}, {"path", asset.relativePath},
            {"sha256", asset.sha256}, {"sourceType", asset.sourceType}, {"legacyRightsStatus", asset.rightsStatus},
            {"createdAt", asset.createdAt}, {"origin", asset.sourceType == "generated" ? "ai_generated" : "unknown"}});
    for (const auto& asset : draft.mediaAssets) {
        auto item = catalog.value("media:" + asset.id).toMap(); auto observed = item.value("observed").toMap();
        auto warnings = voiceAuthorizationWarnings(draft, asset.id, {});
        for (const auto& line : draft.dialogueLines) for (const auto& audio : line.audioCandidates) if (audio.assetId == asset.id)
            warnings.append(voiceAuthorizationWarnings(draft, asset.id, line.speakerKind == "narration" ? "narration" : "dialogue"));
        for (const auto& cue : draft.soundCues) for (const auto& audio : cue.candidates) if (audio.assetId == asset.id)
            warnings.append(voiceAuthorizationWarnings(draft, asset.id, cue.category == "music" ? "music" : "effect"));
        if (!warnings.isEmpty()) { observed.insert("voiceWarnings", warnings); item.insert("observed", observed); catalog.insert("media:" + asset.id, item); }
    }
    for (const auto& record : draft.documentImports)
        add("document", record.id, record.sourceName, {{"path", record.relativePath}, {"sha256", record.sha256}, {"createdAt", record.createdAt}});
    for (const auto& record : draft.voiceAuthorizations)
        add("voice_authorization", record.id, record.terms.value("name").toString(),
            {{"authorization", evaluateVoiceAuthorization(record, {}, false)}, {"terms", record.terms},
                {"confirmedDigest", record.confirmedDigest}, {"confirmedAt", record.confirmedAt},
                {"revokedAt", record.revokedAt}, {"revocationReason", record.revocationReason}, {"assetLinks", record.assetLinks}});
    for (const auto& episode : draft.episodes) {
        add("episode", episode.id, episode.title, {{"text", episode.scriptText}});
        for (const auto& block : episode.scriptBlocks)
            add("text", block.id, block.text.left(80), {{"text", block.text}, {"episodeId", episode.id}});
        for (const auto& version : episode.scriptVersions) {
            QStringList text;
            for (const auto& block : version.blocks) text.append(block.text);
            add("script_version", version.id, version.language + " · " + version.versionType,
                {{"text", text.join('\n')}, {"episodeId", episode.id}, {"language", version.language}});
        }
        for (const auto& shot : episode.shots)
            add("shot", shot.id, shot.title, {{"episodeId", episode.id}, {"description", shot.description}});
        for (const auto& reference : episode.visualReferences) for (const auto& value : reference.assets) {
            const auto asset = value.toMap();
            auto observed = asset; observed.insert("referenceId", reference.id); observed.insert("episodeId", episode.id);
            if (!asset.value("generationTaskId").toString().isEmpty()) observed.insert("origin", "ai_generated");
            add("image", asset.value("id").toString(), reference.title, observed);
        }
    }
    for (const auto& line : draft.dialogueLines)
        add("dialogue", line.id, line.text.left(80), {{"text", line.text}, {"episodeId", line.episodeId}, {"language", line.language}});
    for (const auto& track : draft.subtitleTracks) {
        QStringList text; for (const auto& segment : track.segments) text.append(segment.text);
        add("subtitle", track.id, QStringLiteral("字幕 · ") + track.language, {{"text", text.join('\n')}, {"episodeId", track.episodeId}, {"language", track.language}});
    }
    for (const auto& sequence : draft.editSequences) {
        QByteArray encoded; encodeEditSequence(sequence, &encoded, nullptr);
        add("sequence", sequence.versionId, sequence.name, {{"revisionId", sequence.revisionId},
            {"episodeId", sequence.episodeId}, {"language", sequence.language}, {"contentDigest", trustDigest(encoded)}});
        for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips)
            if (clip.kind == "text" && !clip.fontFamily.isEmpty())
                add("font", trustDigest(clip.fontFamily), clip.fontFamily, {{"fontFamily", clip.fontFamily}});
        for (const auto& binding : sequence.subtitleBindings) {
            const auto family = binding.style.value_or(defaultSequenceSubtitleStyle(0)).fontFamily;
            add("font", trustDigest(family), family.isEmpty() ? QStringLiteral("系统默认字幕字体（实际字体待核实）") : family, {{"fontFamily", family}});
        }
    }
    for (const auto& episode : draft.episodes) {
        for (const auto& block : episode.scriptBlocks) link("episode:" + episode.id, "text:" + block.id);
        for (const auto& version : episode.scriptVersions)
            if (!version.sourceVersionId.isEmpty()) link("script_version:" + version.id, "script_version:" + version.sourceVersionId);
        for (const auto& record : draft.documentImports)
            if (record.episodeId == episode.id) link("episode:" + episode.id, "document:" + record.id);
        for (const auto& shot : episode.shots) {
            for (const auto& asset : shot.mediaAssets) link("shot:" + shot.id, "media:" + asset.assetId, {{"episodeId", episode.id}});
            for (const auto& block : shot.scriptBlockIds) link("shot:" + shot.id, "text:" + block, {{"episodeId", episode.id}});
            for (const auto& reference : episode.visualReferences) if (reference.shotIds.contains(shot.id))
                for (const auto& image : reference.assets) link("shot:" + shot.id, "image:" + image.toMap().value("id").toString(), {{"episodeId", episode.id}});
            link("episode:" + episode.id, "shot:" + shot.id);
        }
        link("project:" + info.id, "episode:" + episode.id);
    }
    for (const auto& line : draft.dialogueLines) {
        link("dialogue:" + line.id, "text:" + line.sourceBlockId);
        link("dialogue:" + line.id, "script_version:" + line.sourceVersionId);
        link("dialogue:" + line.id, "dialogue:" + line.originalLineId);
        for (const auto& audio : line.audioCandidates) {
            const auto key = "media:" + audio.assetId;
            if (!audio.generation.isEmpty() && catalog.contains(key)) {
                auto item = catalog.value(key).toMap(); auto observed = item.value("observed").toMap();
                observed.insert("generation", audio.generation); observed.insert("origin", "ai_generated");
                observed.insert("service", audio.generation.value("backend"));
                observed.insert("generatedAt", audio.generation.value("generatedAt"));
                item.insert("observed", observed); catalog.insert(key, item);
                link(key, "dialogue:" + line.id);
            }
        }
    }
    for (const auto& record : draft.voiceAuthorizations) for (const auto& value : record.assetLinks)
        link("media:" + value.toMap().value("assetId").toString(), "voice_authorization:" + record.id);
    for (const auto& track : draft.subtitleTracks) for (const auto& segment : track.segments)
        link("subtitle:" + track.id, "dialogue:" + segment.dialogueId, {{"segmentId", segment.id}, {"episodeId", track.episodeId}});
    for (const auto& sequence : draft.editSequences) {
        const auto key = "sequence:" + sequence.versionId;
        for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
            link(key, "media:" + clip.source.assetId, {{"clipId", clip.id}, {"firstFrame", clip.startFrame}, {"episodeId", sequence.episodeId}});
        for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips)
            link(key, "media:" + clip.source.assetId, {{"clipId", clip.id}, {"firstFrame", media::FrameTime(sequence.frameRate).frameAtSample(clip.startSample, sequence.sampleRate)}, {"episodeId", sequence.episodeId}});
        for (const auto& binding : sequence.subtitleBindings) {
            link(key, "subtitle:" + binding.trackId, {{"episodeId", sequence.episodeId}, {"clipId", binding.id},
                {"firstFrame", media::FrameTime(sequence.frameRate).frameAtSample(binding.startSample, sequence.sampleRate)}});
            link(key, "font:" + trustDigest(binding.style.value_or(defaultSequenceSubtitleStyle(0)).fontFamily), {{"episodeId", sequence.episodeId}, {"clipId", binding.id}});
        }
        for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips) {
            if (clip.image) link(key, "image:" + clip.image->assetId, {{"clipId", clip.id}, {"episodeId", sequence.episodeId}});
            if (clip.kind == "text" && !clip.fontFamily.isEmpty()) link(key, "font:" + trustDigest(clip.fontFamily), {{"clipId", clip.id}, {"episodeId", sequence.episodeId}});
        }
        link("project:" + info.id, key);
    }
    for (auto it = provenance.begin(); it != provenance.end(); ++it) {
        if (!catalog.contains(it.key())) continue;
        auto asset = catalog.value(it.key()).toMap(); auto observed = asset.value("observed").toMap();
        const auto generation = it.value().toMap().value("data").toMap();
        const bool changed = generation.value("contentDigest").toString() != trustContentDigest(asset);
        observed.insert("generation", generation); observed.insert("service", generation.value("service"));
        observed.insert("generatedAt", generation.value("generatedAt"));
        const auto recordedOrigin = generation.value("origin", "unknown").toString();
        observed.insert("origin", changed && (recordedOrigin == "ai_generated" || recordedOrigin == "ai_assisted") ? "ai_assisted" : recordedOrigin);
        observed.insert("modifiedSinceGeneration", changed); asset.insert("observed", observed); catalog.insert(it.key(), asset);
        for (const auto& key : generation.value("sourceKeys").toStringList()) link(it.key(), key);
    }
    return catalog;
}
}
