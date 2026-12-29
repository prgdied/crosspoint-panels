include(FetchContent)
# ArduinoJson 7.4.2 as pinned in platformio.ini, headers only.
FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)
add_executable(PanelPackTest PanelPackTest.cpp)
target_include_directories(PanelPackTest PRIVATE ${REPO_ROOT} ${arduinojson_SOURCE_DIR}/src)
target_link_libraries(PanelPackTest PRIVATE GTest::gtest_main)
gtest_discover_tests(PanelPackTest)
