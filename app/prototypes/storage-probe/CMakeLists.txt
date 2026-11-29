cmake_minimum_required(VERSION 3.21)

project(SceneForgeStorageProbe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Core Sql)

qt_add_executable(SceneForgeStorageProbe
    main.cpp
)

target_link_libraries(SceneForgeStorageProbe
    PRIVATE
        Qt6::Core
        Qt6::Sql
)
