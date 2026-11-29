#include "scriptcandidatecodec.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace sceneforge::project {
namespace {

constexpr int kMaximumCandidates = 3;
constexpr qsizetype kMaximumEncodedSize = 2000000;
constexpr auto kFormat = "sceneforge.script-candidates.v1";

} // namespace

bool encodeScriptCandidates(const QStringList& candidates,
                            int selectedIndex,
                            QString* encoded,
                            QString* errorMessage,
                            const QString& acceptedText)
{
    if (encoded == nullptr || candidates.isEmpty() || candidates.size() > kMaximumCandidates
        || selectedIndex < 0 || selectedIndex >= candidates.size()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("剧本候选数量或选中项无效。");
        }
        return false;
    }

    QJsonArray items;
    for (const QString& candidate : candidates) {
        if (candidate.trimmed().isEmpty()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("剧本候选不能为空。");
            }
            return false;
        }
        items.append(candidate);
    }
    const QJsonObject root{
        {QStringLiteral("format"), QString::fromLatin1(kFormat)},
        {QStringLiteral("selectedIndex"), selectedIndex},
        {QStringLiteral("items"), items}
    };
    QJsonObject result = root;
    if (!acceptedText.isEmpty()) {
        if (acceptedText.trimmed().isEmpty()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("合并后的剧本候选不能为空。");
            }
            return false;
        }
        result.insert(QStringLiteral("acceptedText"), acceptedText);
    }
    const QByteArray json = QJsonDocument(result).toJson(QJsonDocument::Compact);
    if (json.size() > kMaximumEncodedSize) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("剧本候选总长度超出保存限制。");
        }
        return false;
    }
    *encoded = QString::fromUtf8(json);
    return true;
}

bool decodeScriptCandidates(const QString& encoded,
                            QStringList* candidates,
                            int* selectedIndex,
                            QString* errorMessage,
                            QString* acceptedText)
{
    if (candidates == nullptr || selectedIndex == nullptr
        || encoded.toUtf8().size() > kMaximumEncodedSize) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("剧本候选数据超出限制或接收目标不可用。");
        }
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(encoded.toUtf8());
    const QJsonObject root = document.object();
    const QJsonArray items = root.value(QStringLiteral("items")).toArray();
    const int index = root.value(QStringLiteral("selectedIndex")).toInt(-1);
    if (!document.isObject()
        || root.value(QStringLiteral("format")).toString() != QString::fromLatin1(kFormat)
        || items.isEmpty() || items.size() > kMaximumCandidates
        || index < 0 || index >= items.size()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("剧本候选数据格式无效。");
        }
        return false;
    }

    QStringList decoded;
    for (const QJsonValue& value : items) {
        if (!value.isString() || value.toString().trimmed().isEmpty()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("剧本候选数据包含空内容或非文本项。");
            }
            return false;
        }
        decoded.append(value.toString());
    }
    const QJsonValue accepted = root.value(QStringLiteral("acceptedText"));
    if (!accepted.isUndefined()
        && (!accepted.isString() || accepted.toString().trimmed().isEmpty())) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("合并后的剧本候选格式无效。");
        }
        return false;
    }
    *candidates = decoded;
    *selectedIndex = index;
    if (acceptedText != nullptr) {
        *acceptedText = accepted.toString();
    }
    return true;
}

} // namespace sceneforge::project
