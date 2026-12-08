#include "sequenceeffectrender.h"
#include "colorgradeframe.h"
#include "maskframe.h"
#include "chromakeyframe.h"
#include "sequencefilterrender.h"
#include "motionframe.h"
#include "../project/sequencemotiongeometry.h"
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace sceneforge::media {
bool renderSequenceVideoEffects(const QImage& input, QSize canvas, QRect contentArea,
    qint64 sourceFrame, const QList<project::SequenceVideoEffect>& effects, SequenceEffectLayer* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64 || canvas.isEmpty() || contentArea.isEmpty()
        || !input.rect().contains(contentArea) || sourceFrame < 0)
        return fail(QStringLiteral("画面效果输入、画布或原素材位置无效。"));
    SequenceEffectLayer result{input, "normal"}; bool initialized = false;
    for (const auto& effect : effects) {
        if (!effect.enabled || sourceFrame < effect.firstFrame || sourceFrame >= effect.endFrame) continue;
        if (!initialized) {
            // 仅去除由适配生成的边框，不按颜色取透明，素材内真实黑色必须保留。
            QImage unpadded(input.size(), QImage::Format_RGBA64); unpadded.fill(Qt::transparent);
            QPainter painter(&unpadded);
            if (!painter.isActive()) return fail(QStringLiteral("无法分配画面效果工作帧。"));
            painter.setCompositionMode(QPainter::CompositionMode_Source); painter.setClipRect(contentArea);
            painter.drawImage(0, 0, input); painter.end(); result.image = std::move(unpadded); initialized = true;
        }
        const auto parameter = [&](const char* key) { return project::sequenceEffectValue(effect.parameters.value(QLatin1String(key)), sourceFrame); };
        if (effect.kind == "stabilize") {
            if (!effect.motion) return fail(QStringLiteral("稳定效果尚未分析相机运动。"));
            project::StabilizationSettings settings;
            settings.mode = effect.mode; settings.radius = int(std::lround(parameter("radius"))); settings.strength = parameter("strength");
            settings.zoom = parameter("zoom"); settings.offsetX = parameter("offsetX"); settings.offsetY = parameter("offsetY"); settings.rotation = parameter("rotation");
            project::MotionMatrix matrix; QImage stabilized;
            if (!project::sequenceStabilizationMatrix(*effect.motion,sourceFrame,settings,&matrix,error)
                || !warpMotionFrame(result.image,matrix,&stabilized,error)) return false;
            result.image = std::move(stabilized); continue;
        }
        if (project::isSequenceImageFilter(effect.kind)) {
            QImage filtered;
            if (!renderSequenceImageFilter(result.image, effect, sourceFrame, &filtered, error)) return false;
            result.image = std::move(filtered); continue;
        }
        if (effect.kind == "chromaKey") {
            ChromaKeySettings settings;
            settings.color = {parameter("keyRed"), parameter("keyGreen"), parameter("keyBlue")};
            settings.similarity = parameter("similarity"); settings.softness = parameter("softness");
            settings.spill = parameter("spill"); settings.strength = parameter("strength");
            settings.edgeRadius = int(std::lround(parameter("edge") * std::min(input.width(), input.height())));
            settings.featherRadius = int(std::lround(parameter("feather") * std::min(input.width(), input.height())));
            QImage keyed;
            if (!keyDisplayFrame(result.image, settings, &keyed, error)) return false;
            result.image = std::move(keyed); continue;
        }
        if (effect.kind == "mask" || effect.kind == "trackedMask") {
            if (!effect.mask) return fail(QStringLiteral("遮罩缺少轮廓数据。"));
            FrameMaskSettings settings; settings.contours = project::sequenceVideoMaskContours(*effect.mask, sourceFrame);
            if (effect.kind == "trackedMask") {
                if (!effect.motion) return fail(QStringLiteral("跟踪遮罩尚未分析对象运动。"));
                QList<QPolygonF> tracked;
                if (!project::sequenceTrackedContours(*effect.motion,sourceFrame,settings.contours,
                    {parameter("offsetX"),parameter("offsetY")},{parameter("scaleX"),parameter("scaleY")},&tracked,error)) return false;
                settings.contours = std::move(tracked);
            }
            settings.inverted = effect.mask->inverted; settings.opacity = parameter("opacity"); settings.strength = parameter("strength");
            settings.featherRadius = int(std::lround(parameter("feather") * std::min(input.width(), input.height())));
            QImage masked;
            if (!applyFrameMask(result.image, settings, &masked, error)) return false;
            result.image = std::move(masked); continue;
        }
        if (effect.kind == "colorGrade") {
            ColorGradeSettings settings;
            settings.exposure = parameter("exposure"); settings.temperature = parameter("temperature"); settings.tint = parameter("tint");
            settings.contrast = parameter("contrast"); settings.saturation = parameter("saturation"); settings.strength = parameter("strength");
            settings.balance = {parameter("red"), parameter("green"), parameter("blue")};
            settings.curve = {parameter("curve25"), parameter("curve50"), parameter("curve75")};
            QImage graded;
            if (!gradeDisplayFrame(result.image, settings, &graded, error)) return false;
            result.image = std::move(graded); continue;
        }
        if (effect.kind == "composite") {
            // QPainter 的全局 opacity 使用较粗的内部量化；参数动画直接更新 16 位 alpha。
            auto next = result.image.copy();
            if (next.isNull()) return fail(QStringLiteral("无法分配透明度效果工作帧。"));
            const double opacity = parameter("opacity");
            for (int y = 0; y < next.height(); ++y) {
                auto* row = reinterpret_cast<QRgba64*>(next.scanLine(y));
                for (int x = 0; x < next.width(); ++x) row[x].setAlpha(quint16(std::lround(row[x].alpha() * opacity)));
            }
            result.image = std::move(next); result.blend = effect.mode; continue;
        }
        QImage next(input.size(), QImage::Format_RGBA64); next.fill(Qt::transparent);
        QPainter painter(&next);
        if (!painter.isActive()) return fail(QStringLiteral("无法分配下一项画面效果工作帧。"));
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.scale(double(input.width()) / canvas.width(), double(input.height()) / canvas.height());
        const QRectF full(QPointF{}, QSizeF(canvas));
        if (effect.kind == "transform") {
            double sx = 1, sy = 1;
            if (effect.mode == "cover" || effect.mode == "stretch") {
                sx = double(input.width()) / contentArea.width(); sy = double(input.height()) / contentArea.height();
                if (effect.mode == "cover") sx = sy = std::max(sx, sy);
            }
            painter.translate(canvas.width() * (.5 + parameter("x")), canvas.height() * (.5 + parameter("y")));
            painter.rotate(parameter("rotation")); painter.scale(sx * parameter("scaleX"), sy * parameter("scaleY"));
            painter.translate(-canvas.width() * .5, -canvas.height() * .5);
        } else if (effect.kind == "crop") {
            const auto width = std::max(0.0, 1 - parameter("left") - parameter("right"));
            const auto height = std::max(0.0, 1 - parameter("top") - parameter("bottom"));
            painter.setClipRect(QRectF(parameter("left") * canvas.width(), parameter("top") * canvas.height(),
                width * canvas.width(), height * canvas.height()));
        } else return fail(QStringLiteral("画面效果类型尚不支持。"));
        // 整像素翻转、直角旋转和位移无需插值，避免平滑采样把不透明边缘降低一两个码值。
        const auto matrix = painter.combinedTransform();
        const auto integral = [](double value) { return std::abs(value - std::round(value)) < 1e-10; };
        if (integral(matrix.m11()) && integral(matrix.m12()) && integral(matrix.m21()) && integral(matrix.m22())
            && integral(matrix.dx()) && integral(matrix.dy())
            && std::abs(matrix.m11() * matrix.m11() + matrix.m12() * matrix.m12() - 1) < 1e-10
            && std::abs(matrix.m21() * matrix.m21() + matrix.m22() * matrix.m22() - 1) < 1e-10)
            painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter.drawImage(full, result.image); painter.end(); result.image = std::move(next);
    }
    *output = std::move(result); return true;
}
bool compositeSequenceEffectLayer(QImage* canvas, const SequenceEffectLayer& layer, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!canvas || canvas->isNull() || canvas->format() != QImage::Format_RGBA64 || layer.image.size() != canvas->size()
        || layer.image.format() != QImage::Format_RGBA64 || !QStringList{"normal", "multiply", "screen"}.contains(layer.blend))
        return fail(QStringLiteral("图层与合成画布的尺寸、格式或混合方式不一致。"));
    auto result = canvas->copy(); QPainter painter(&result);
    if (!painter.isActive()) return fail(QStringLiteral("无法建立实际图层合成画布。"));
    painter.setCompositionMode(layer.blend == "multiply" ? QPainter::CompositionMode_Multiply
        : layer.blend == "screen" ? QPainter::CompositionMode_Screen : QPainter::CompositionMode_SourceOver);
    painter.drawImage(0, 0, layer.image); painter.end(); *canvas = std::move(result); return true;
}
} // 命名空间 sceneforge::media
