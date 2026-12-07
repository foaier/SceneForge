# 仅收集真实 PE 导入与本任务所需模块；不复制开发环境的其他插件。
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${OBJDUMP}")
set(modules "${MLT_BUILD}/out/lib/mlt/libmltcore.dll")
set(search_dirs "${QT_BIN}" "${TOOLCHAIN_BIN}" "${MLT_BUILD}/out")
if(WITH_VIDEO)
    list(APPEND modules "${MLT_BUILD}/out/lib/mlt/libmltavformat.dll")
    list(APPEND search_dirs "${FFMPEG_BIN}")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${WORKER}"
    LIBRARIES ${modules}
    DIRECTORIES ${search_dirs}
    PRE_EXCLUDE_REGEXES "^[aA][pP][iI]-[mM][sS]-" "^[eE][xX][tT]-[mM][sS]-"
    POST_EXCLUDE_REGEXES ".*[/\\\\][wW][iI][nN][dD][oO][wW][sS][/\\\\].*"
    RESOLVED_DEPENDENCIES_VAR dependencies UNRESOLVED_DEPENDENCIES_VAR missing
    CONFLICTING_DEPENDENCIES_PREFIX conflict)
if(missing)
    message(FATAL_ERROR "Unresolved sequence worker dependencies: ${missing}")
endif()
# 增量构建时目标目录已有相同运行库；仅接受逐字节一致的重复解析。
foreach(name IN LISTS conflict_FILENAMES)
    set(expected_hash "")
    foreach(path IN LISTS conflict_${name})
        file(SHA256 "${path}" actual_hash)
        if(expected_hash AND NOT expected_hash STREQUAL actual_hash)
            message(FATAL_ERROR "Conflicting sequence runtime contents: ${name}")
        endif()
        set(expected_hash "${actual_hash}")
    endforeach()
    list(GET conflict_${name} 0 selected)
    list(APPEND dependencies "${selected}")
endforeach()
get_filename_component(destination "${WORKER}" DIRECTORY)
foreach(dependency IN LISTS dependencies)
    get_filename_component(name "${dependency}" NAME)
    file(COPY_FILE "${dependency}" "${destination}/${name}" ONLY_IF_DIFFERENT)
endforeach()
file(MAKE_DIRECTORY "${destination}/modules" "${destination}/data")
foreach(module IN LISTS modules)
    get_filename_component(name "${module}" NAME)
    file(COPY_FILE "${module}" "${destination}/modules/${name}" ONLY_IF_DIFFERENT)
endforeach()
file(COPY "${MLT_BUILD}/out/share/mlt/core" "${MLT_BUILD}/out/share/mlt/profiles" DESTINATION "${destination}/data")
if(WITH_VIDEO)
    file(COPY "${MLT_BUILD}/out/share/mlt/avformat" DESTINATION "${destination}/data")
endif()
