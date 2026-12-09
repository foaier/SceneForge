#pragma once

#include "../project/editsequence.h"
#include "frametime.h"
#include <QSize>
#include <QVariantMap>

namespace sceneforge::media {

struct SequenceExportOptions {
    int maximumDimension = 1920;
    FrameRate frameRate{25, 1};
    int audioChannels = 2;
    int videoBitrate = 8000000;
    bool operator==(const SequenceExportOptions&) const = default;
};

struct SequenceExportPlan {
    QSize renderSize;
    QSize encodedSize;
    FrameRate frameRate;
    qint64 sourceFrameCount = 0;
    qint64 outputFrameCount = 0;
    qint64 audioSampleCount = 0;
    qint64 audioBytes = 0;
    int sourceAudioChannels = 0;
    int outputAudioChannels = 0;
    int videoBitrate = 0;
    QStringList notices;
    bool operator==(const SequenceExportPlan&) const = default;
};

constexpr qint64 maximumSequenceExportAudioBytes = 2LL * 1024 * 1024 * 1024;
constexpr qint64 maximumSequenceExportFileBytes = 8LL * 1024 * 1024 * 1024;

QList<FrameRate> sequenceExportFrameRateChoices(FrameRate sourceRate);
bool makeSequenceExportPlan(const project::EditSequenceDraft& sequence,
    const SequenceExportOptions& options, SequenceExportPlan* output, QString* error);
qint64 sequenceExportSourceFrame(const SequenceExportPlan& plan, FrameRate sourceRate, qint64 outputFrame);
QVariantMap sequenceExportPlanView(const SequenceExportPlan& plan, FrameRate sourceRate);

} // namespace sceneforge::media
