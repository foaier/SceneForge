# 官方 Windows 工具经固定摘要校验后复制到私有运行目录，不从 PATH 启动未知工具。
set(SCENEFORGE_C2PATOOL "" CACHE FILEPATH "c2patool 0.29.1 verified Windows executable")
if(SCENEFORGE_C2PATOOL)
    file(SHA256 "${SCENEFORGE_C2PATOOL}" _sceneforge_c2pa_sha)
    if(NOT _sceneforge_c2pa_sha STREQUAL "83977351b9fb8c2ff662efca60e316bf7e69ffd547a721103c0c252cd69a6b51")
        message(FATAL_ERROR "c2patool 0.29.1 SHA256 mismatch")
    endif()
    add_custom_target(sceneforge_c2pa_runtime
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/content-credentials"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SCENEFORGE_C2PATOOL}" "${CMAKE_CURRENT_BINARY_DIR}/content-credentials/c2patool.exe"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/licenses/c2patool" "${CMAKE_CURRENT_BINARY_DIR}/content-credentials/licenses"
        VERBATIM)
    add_dependencies(sceneforge_core sceneforge_c2pa_runtime)
    install(PROGRAMS "${SCENEFORGE_C2PATOOL}" DESTINATION content-credentials RENAME c2patool.exe)
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/licenses/c2patool/" DESTINATION content-credentials/licenses)
endif()
