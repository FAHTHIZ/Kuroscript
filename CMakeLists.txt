cmake_minimum_required(VERSION 3.16)
project(Kuro VERSION 0.2.0 LANGUAGES CXX)

option(KURO_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(KURO_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

function(kuro_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        # std::getenv is used read-only on the main thread; C4996 only suggests _dupenv_s.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        if(KURO_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(KURO_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
        if(KURO_SANITIZE)
            target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
endfunction()

# Compiler library: front end, semantic analysis, bytecode backend and VM (shared by the driver, LSP and tests).
# The prelude (src/prelude/*.kuro) is compiled with every program, so it is embedded in the core library.
set(KURO_PRELUDE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/prelude/prelude.kuro ${CMAKE_CURRENT_SOURCE_DIR}/src/prelude/arrays.kuro ${CMAKE_CURRENT_SOURCE_DIR}/src/prelude/strings.kuro ${CMAKE_CURRENT_SOURCE_DIR}/src/prelude/ops.kuro)
set(KURO_PRELUDE_EMBEDDED ${CMAKE_CURRENT_BINARY_DIR}/embedded_prelude.cpp)
add_custom_command(
    OUTPUT ${KURO_PRELUDE_EMBEDDED}
    COMMAND ${CMAKE_COMMAND} -DOUT=${KURO_PRELUDE_EMBEDDED} "-DINPUTS=${KURO_PRELUDE_SOURCES}" -DNS=prelude_files -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${KURO_PRELUDE_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Embedding the prelude"
    VERBATIM)

add_library(kuro_core STATIC
    src/support/diag.cpp
    src/frontend/ast_clone.cpp
    src/frontend/lexer.cpp
    src/frontend/parser.cpp
    src/sema/types.cpp
    src/sema/checker.cpp
    src/backend/bytecode.cpp
    src/backend/codegen.cpp
    src/backend/cpp_emit.cpp
    src/tools/format.cpp
    src/tools/lsp.cpp
    src/tools/docgen.cpp
    src/tools/repl.cpp
    src/driver/project.cpp
    src/support/json.cpp
    src/runtime/vm.cpp
    src/driver/pipeline.cpp
    ${KURO_PRELUDE_EMBEDDED}
)
target_include_directories(kuro_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
kuro_warnings(kuro_core)

# The native runtime headers are embedded in the driver so `kuro build` is self-contained.
set(KURO_RUNTIME_HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/kuro_core.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/kuro_rt.hpp)
set(KURO_EMBEDDED ${CMAKE_CURRENT_BINARY_DIR}/embedded_runtime.cpp)
add_custom_command(
    OUTPUT ${KURO_EMBEDDED}
    COMMAND ${CMAKE_COMMAND} -DOUT=${KURO_EMBEDDED} "-DINPUTS=${KURO_RUNTIME_HEADERS}" -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${KURO_RUNTIME_HEADERS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Embedding the native runtime"
    VERBATIM)

add_executable(kuro src/driver/main.cpp src/driver/native.cpp src/driver/doctor.cpp ${KURO_EMBEDDED})
target_link_libraries(kuro PRIVATE kuro_core)
target_compile_definitions(kuro PRIVATE KURO_VERSION="${PROJECT_VERSION}-dev")
kuro_warnings(kuro)

include(GNUInstallDirs)
install(TARGETS kuro RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
    add_executable(kuro_frontend_tests tests/unit/frontend_tests.cpp)
    target_link_libraries(kuro_frontend_tests PRIVATE kuro_core)
    kuro_warnings(kuro_frontend_tests)
    add_test(NAME frontend_unit COMMAND kuro_frontend_tests)

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(
            NAME kuro_integration
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.py $<TARGET_FILE:kuro>
        )
        add_test(
            NAME language_server
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_lsp.py $<TARGET_FILE:kuro>
        )
        add_test(
            NAME fuzz_smoke
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz_smoke.py $<TARGET_FILE:kuro>
        )
        set_tests_properties(fuzz_smoke PROPERTIES TIMEOUT 90)
        add_test(
            NAME doc_examples
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_docs.py $<TARGET_FILE:kuro>
        )
        # VM and native backends must produce identical, golden output.
        add_test(
            NAME backend_conformance
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_conformance.py $<TARGET_FILE:kuro>
        )
    endif()
endif()
