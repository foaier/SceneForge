cmake_minimum_required(VERSION 3.21)
project(SceneForgeFountainExchangeProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 REQUIRED COMPONENTS Core)
add_executable(FountainExchangeProbe
    fountainexchangetests.cpp
    ../../src/documents/exportdocument.cpp
    ../../src/documents/readers/fountainreader.cpp
    ../../src/documents/writers/fountainwriter.cpp
)
target_link_libraries(FountainExchangeProbe PRIVATE Qt6::Core)
include(CTest)
add_test(NAME FountainExchangeProbe COMMAND FountainExchangeProbe
    "${CMAKE_CURRENT_SOURCE_DIR}/../document-format-probe/fixtures/fountain/representative.fountain"
    "${CMAKE_CURRENT_BINARY_DIR}/samples")
set_tests_properties(FountainExchangeProbe PROPERTIES TIMEOUT 30
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
