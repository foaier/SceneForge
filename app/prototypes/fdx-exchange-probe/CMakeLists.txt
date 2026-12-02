cmake_minimum_required(VERSION 3.21)
project(SceneForgeFdxExchangeProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 REQUIRED COMPONENTS Core)
add_executable(FdxExchangeProbe fdxexchangetests.cpp
    ../../src/documents/exportdocument.cpp
    ../../src/documents/readers/fdxreader.cpp
    ../../src/documents/writers/fdxwriter.cpp)
target_link_libraries(FdxExchangeProbe PRIVATE Qt6::Core)
include(CTest)
add_test(NAME FdxExchangeProbe COMMAND FdxExchangeProbe
    "${CMAKE_CURRENT_SOURCE_DIR}/../document-format-probe/fixtures/fdx/extended.fdx"
    "${CMAKE_CURRENT_BINARY_DIR}/samples")
set_tests_properties(FdxExchangeProbe PROPERTIES TIMEOUT 30
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
