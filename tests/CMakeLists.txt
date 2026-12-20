find_package(GTest 1.12 CONFIG QUIET)
if(NOT GTest_FOUND)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)
file(GLOB suites CONFIGURE_DEPENDS unit/*.cpp e2e/*.cpp)
if(NOT ENABLE_ARM64_TESTS)
    list(FILTER suites EXCLUDE REGEX "/arm64[.]cpp$")
endif()

add_executable(interpreter_tests ${suites} ${INTERPRETER_SOURCES})
target_link_libraries(interpreter_tests PRIVATE
    interpreter_ir nlohmann_json::nlohmann_json GTest::gtest_main)
target_compile_definitions(interpreter_tests PRIVATE
    TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/e2e/data"
    TEST_INTERPRETER="$<TARGET_FILE:interpreter>"
    TEST_COMPILER="${CMAKE_CXX_COMPILER}")
add_dependencies(interpreter_tests interpreter)
gtest_discover_tests(interpreter_tests DISCOVERY_MODE PRE_TEST NO_PRETTY_VALUES
    PROPERTIES TIMEOUT 20)
