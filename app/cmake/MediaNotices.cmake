# Keep the actual SDK license texts beside the product, including incremental
# builds where no media worker needs relinking. This is not release approval.
if(NOT SCENEFORGE_FFMPEG_PREFIX)
    return()
endif()
if(NOT EXISTS "${SCENEFORGE_FFMPEG_PREFIX}/LICENSE.txt")
    message(FATAL_ERROR "The configured FFmpeg SDK is missing its license text")
endif()
add_custom_target(SceneForgeMediaNotices ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:SceneForge>/licenses/media"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SCENEFORGE_FFMPEG_PREFIX}/LICENSE.txt"
        "$<TARGET_FILE_DIR:SceneForge>/licenses/media/FFmpeg-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/licenses/media/README.md"
        "$<TARGET_FILE_DIR:SceneForge>/licenses/media/README.md"
    VERBATIM)
if(SCENEFORGE_MLT_SOURCE)
    if(NOT EXISTS "${SCENEFORGE_MLT_SOURCE}/COPYING")
        message(FATAL_ERROR "The configured MLT source is missing its license text")
    endif()
    add_custom_command(TARGET SceneForgeMediaNotices POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SCENEFORGE_MLT_SOURCE}/COPYING"
            "$<TARGET_FILE_DIR:SceneForge>/licenses/media/MLT-COPYING.txt"
        VERBATIM)
endif()
add_dependencies(SceneForge SceneForgeMediaNotices)
