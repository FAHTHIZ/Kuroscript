cmake_minimum_required(VERSION 3.16)
project(KuroScript VERSION 0.1.0 LANGUAGES CXX)

option(KURO_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

add_executable(kuro src/kuro.cpp)
target_compile_features(kuro PRIVATE cxx_std_17)
set_target_properties(kuro PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
    target_compile_options(kuro PRIVATE /W4 /permissive-)
    if(KURO_WARNINGS_AS_ERRORS)
        target_compile_options(kuro PRIVATE /WX)
    endif()
else()
    target_compile_options(kuro PRIVATE -Wall -Wextra -Wpedantic)
    if(KURO_WARNINGS_AS_ERRORS)
        target_compile_options(kuro PRIVATE -Werror)
    endif()
endif()

include(GNUInstallDirs)
install(TARGETS kuro RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(BUILD_TESTING AND Python3_Interpreter_FOUND)
    add_test(
        NAME kuroscript_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.py $<TARGET_FILE:kuro>
    )
endif()