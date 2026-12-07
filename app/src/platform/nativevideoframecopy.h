#pragma once
#include <QImage>
#include <QString>
#ifdef Q_OS_WIN
#include <mfidl.h>
namespace sceneforge::platform {
bool copyNativeVideoFrame(IMFSample* sample, IMFMediaType* type, QImage* image, QString* error);
bool validateNativePreviewType(IMFMediaType* type, QString* error);
}
#endif
