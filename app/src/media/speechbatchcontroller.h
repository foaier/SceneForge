#pragma once
#include "speechgenerationcontroller.h"
#include <vector>

namespace sceneforge::media {
// 每句复用已验证的生成/试听/保留流程；批次只负责顺序与独立结果生命周期。
class SpeechBatchController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit SpeechBatchController(project::ProjectController* projects, SpeechGenerationController* catalogue, QObject* parent = nullptr);
    ~SpeechBatchController() override;
    bool busy() const;
    QVariantList rows() const;
    QString message() const { return m_message; }
    Q_INVOKABLE bool prepare(const QString& speakerKind, const QString& characterId, const QString& language, int first = 0, int count = 20);
    Q_INVOKABLE bool generate(const QString& voiceId, int rate, bool limitationsAcknowledged);
    Q_INVOKABLE bool retry(int index, const QString& voiceId, int rate, bool limitationsAcknowledged);
    Q_INVOKABLE bool preview(int index);
    Q_INVOKABLE bool retain(int index, const QString& title);
    Q_INVOKABLE void discardRow(int index);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void discard();
signals:
    void changed();
private:
    struct Row {
        std::unique_ptr<SpeechGenerationController> controller;
        QVariantMap input;
        bool queued = false;
        bool attempted = false;
        bool completed = false;
    };
    bool schedule(const QList<int>& indices, const QString& voiceId, int rate, bool confirmed);
    void next();
    void advance();
    Row* row(int index);
    project::ProjectController* m_projects;
    SpeechGenerationController* m_catalogue;
    std::vector<Row> m_rows;
    QString m_message;
    platform::NativeSpeechVoice m_voice;
    int m_rate = 0;
    int m_active = -1;
    bool m_running = false;
    bool m_refreshing = false;
    bool m_discarding = false;
};
}
