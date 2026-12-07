add_executable(SceneForgeCompressedAudioProbe compressedaudiodecode.cpp compressedaudiodecode.h
    compressedaudiomain.cpp rationalwaveproducer.cpp rationalwaveproducer.h framesampleclock.cpp
    ../../src/media/waveaudio.cpp ../../src/media/pcmsample.cpp)
target_include_directories(SceneForgeCompressedAudioProbe SYSTEM PRIVATE "${MLT_SOURCE}/src"
    "${MLT_SOURCE}/src/mlt++" "${MLT_BUILD}/src/framework" "${FFMPEG_PREFIX}/include")
target_link_libraries(SceneForgeCompressedAudioProbe PRIVATE probe_mlt++ probe_mlt Qt6::Core
    "${FFMPEG_PREFIX}/lib/libavcodec.dll.a" "${FFMPEG_PREFIX}/lib/libavformat.dll.a"
    "${FFMPEG_PREFIX}/lib/libavutil.dll.a" "${FFMPEG_PREFIX}/lib/libswresample.dll.a")
target_compile_options(SceneForgeCompressedAudioProbe PRIVATE -Wall -Wextra -Wpedantic -Werror)
foreach(scenario mp3 m4a adts)
    add_test(NAME MediaCompressedAudio_${scenario} COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-compressed-audio.py" --probe "$<TARGET_FILE:SceneForgeCompressedAudioProbe>"
        --ffmpeg "${FFMPEG_PREFIX}/bin/ffmpeg.exe" --build "${CMAKE_CURRENT_BINARY_DIR}" --kind ${scenario})
    set_tests_properties(MediaCompressedAudio_${scenario} PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;MLT_REPOSITORY=${MLT_BUILD}/out/lib/mlt;MLT_DATA=${MLT_BUILD}/out/share/mlt;MLT_PROFILES_PATH=${MLT_BUILD}/out/share/mlt/profiles"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${MLT_BUILD}/out;PATH=path_list_prepend:${FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endforeach()
