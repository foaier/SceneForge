# Media runtime notices and release review

The adjacent FFmpeg and MLT license texts are copied from the SDK and source
directories configured for this build. OpenCV notices accompany the motion
worker under `sequence-motion/licenses/opencv`. Document reader notices are
under `licenses/documents`.

Upstream projects:

- FFmpeg: https://ffmpeg.org/ and https://ffmpeg.org/legal.html
- The reviewed FFmpeg shared SDK: https://github.com/FFmpeg-Builds/FFmpeg-Builds
- MLT: https://www.mltframework.org/ and https://github.com/mltframework/mlt
- Qt: https://www.qt.io/licensing/
- OpenCV: https://opencv.org/license/
- MinGW-w64: https://www.mingw-w64.org/ and https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html

These texts are part of the review materials, not a complete third-party notice
or permission to distribute the build. A release still needs the exact binary
and source inventory, build options, notices for embedded dependencies, any
required corresponding sources and replacement/relinking materials, and review
of codec distribution conditions. Qt's module SBOMs and the compiler runtime
licenses must be checked against the modules actually shipped. Do not infer
license clearance merely from an SDK filename containing `lgpl` or from a
successful local test. The outstanding release checks are tracked in
`specs/006-editing-effects/external-acceptance.md` in the source repository.
