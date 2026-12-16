# Resolve imports for a private worker, including Qt and compiler runtimes.
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${OBJDUMP}")
get_filename_component(destination "${WORKER}" DIRECTORY)
file(GET_RUNTIME_DEPENDENCIES EXECUTABLES "${WORKER}"
    DIRECTORIES "${destination}" "${QT_BIN}" "${TOOLCHAIN_BIN}" "${FFMPEG_BIN}"
    PRE_EXCLUDE_REGEXES "^[aA][pP][iI]-[mM][sS]-" "^[eE][xX][tT]-[mM][sS]-"
    POST_EXCLUDE_REGEXES ".*[/\\\\][wW][iI][nN][dD][oO][wW][sS][/\\\\].*"
    RESOLVED_DEPENDENCIES_VAR dependencies UNRESOLVED_DEPENDENCIES_VAR missing
    CONFLICTING_DEPENDENCIES_PREFIX conflict)
if(missing)
    message(FATAL_ERROR "Unresolved private worker dependencies: ${missing}")
endif()
foreach(name IN LISTS conflict_FILENAMES)
    set(expected "")
    foreach(path IN LISTS conflict_${name})
        file(SHA256 "${path}" sha)
        if(expected AND NOT expected STREQUAL sha)
            message(FATAL_ERROR "Conflicting worker runtime: ${name}")
        endif()
        set(expected "${sha}")
    endforeach()
    list(GET conflict_${name} 0 selected)
    list(APPEND dependencies "${selected}")
endforeach()
foreach(path IN LISTS dependencies)
    get_filename_component(name "${path}" NAME)
    file(COPY_FILE "${path}" "${destination}/${name}" ONLY_IF_DIFFERENT)
endforeach()
file(WRITE "${destination}/qt.conf" "[Paths]\nPrefix=.\nPlugins=.\n")
