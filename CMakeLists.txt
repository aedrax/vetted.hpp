cmake_minimum_required(VERSION 3.16)

# The header, README.md and CHANGELOG.md give this version too. The test
# check_version compares them.
project(vetted VERSION 0.8.0 LANGUAGES CXX)

# ---------------------------------------------------------------------------
# The library: one header, nothing to compile.
# Consumers write:  target_link_libraries(app PRIVATE vetted::vetted)
# ---------------------------------------------------------------------------
add_library(vetted INTERFACE)
add_library(vetted::vetted ALIAS vetted)
target_include_directories(vetted INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(vetted INTERFACE cxx_std_20)

# On by default, also as a part of another project: one that exports a target with this
# library in it must install both.
option(VETTED_INSTALL "Install vetted.hpp and the files for find_package" ON)

if(VETTED_INSTALL)
    install(FILES include/vetted.hpp DESTINATION include)
    install(TARGETS vetted EXPORT vettedTargets)
    install(EXPORT vettedTargets
        NAMESPACE vetted::
        FILE vettedConfig.cmake
        DESTINATION lib/cmake/vetted)

    # The version file, so `find_package(vetted 0.8)` can check the version. A 0.x
    # release can break the API in each minor version, so only the same minor matches.
    include(CMakePackageConfigHelpers)
    write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/vettedConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion
        ARCH_INDEPENDENT)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/vettedConfigVersion.cmake DESTINATION lib/cmake/vetted)
endif()

# ---------------------------------------------------------------------------
# The example. Built by default when this is the top-level project.
# ---------------------------------------------------------------------------
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(VETTED_BUILD_EXAMPLES_DEFAULT ON)
else()
    set(VETTED_BUILD_EXAMPLES_DEFAULT OFF)
endif()
option(VETTED_BUILD_EXAMPLES "Build the vetted example program" ${VETTED_BUILD_EXAMPLES_DEFAULT})

if(VETTED_BUILD_EXAMPLES)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

    add_executable(vetted_example examples/main.cc examples/domain.hpp)
    target_link_libraries(vetted_example PRIVATE vetted::vetted)
    set_target_properties(vetted_example PROPERTIES CXX_EXTENSIONS OFF)

    # Strict warnings: -Wconversion in particular catches a raw int sneaking
    # into a place that should hold a validated type.
    if(MSVC)
        target_compile_options(vetted_example PRIVATE /W4 /utf-8)
    else()
        target_compile_options(vetted_example PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
    endif()

    # Turn this on to watch the compiler reject an invalid constexpr value:
    #     cmake -S . -B build -DDEMO_COMPILE_ERROR=ON && cmake --build build
    option(DEMO_COMPILE_ERROR
           "Compile a deliberately invalid constexpr Quantity to see the build fail"
           OFF)
    if(DEMO_COMPILE_ERROR)
        target_compile_definitions(vetted_example PRIVATE DEMO_COMPILE_ERROR)
    endif()
endif()

# ---------------------------------------------------------------------------
# The tests. Built by default when this is the top-level project.
#     cmake -S . -B build && cmake --build build && ctest --test-dir build
# Add -DCMAKE_CXX_STANDARD=23 to test the C++23 forms.
# ---------------------------------------------------------------------------
option(VETTED_BUILD_TESTS "Build the vetted tests" ${VETTED_BUILD_EXAMPLES_DEFAULT})

if(VETTED_BUILD_TESTS)
    enable_testing()
    # The warnings that a strict consumer uses. The header must give none.
    if(MSVC)
        set(VETTED_STRICT_FLAGS /W4 /WX /utf-8 /Zc:__cplusplus)
        set(VETTED_NO_EXCEPTIONS_FLAGS /EHs-c- /D_HAS_EXCEPTIONS=0)
        set(VETTED_FAST_MATH_FLAGS /fp:fast)
    else()
        set(VETTED_STRICT_FLAGS -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
            -Wdouble-promotion -Wold-style-cast -Wshadow -Wextra-semi -Werror)
        set(VETTED_NO_EXCEPTIONS_FLAGS -fno-exceptions)
        set(VETTED_FAST_MATH_FLAGS -O2 -ffast-math)
    endif()

    foreach(test vetted_test vetted_feature_test vetted_regression_test vetted_no_exceptions_test vetted_windows_test)
        add_executable(${test} tests/${test}.cc)
        target_link_libraries(${test} PRIVATE vetted::vetted)
        set_target_properties(${test} PROPERTIES CXX_EXTENSIONS OFF)
        target_compile_options(${test} PRIVATE ${VETTED_STRICT_FLAGS})
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
    # try_from and most rules need nothing from the C++ runtime library. (GCC 12 has no -nostdlib++.)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 13)
        add_executable(vetted_no_runtime_test tests/vetted_no_runtime_test.cc)
        target_link_libraries(vetted_no_runtime_test PRIVATE vetted::vetted)
        target_compile_options(vetted_no_runtime_test PRIVATE ${VETTED_STRICT_FLAGS} -O0 -fno-exceptions -fno-rtti)
        target_compile_definitions(vetted_no_runtime_test PRIVATE _GLIBCXX_NO_ASSERTIONS)
        target_link_options(vetted_no_runtime_test PRIVATE -nostdlib++)
        add_test(NAME vetted_no_runtime_test COMMAND vetted_no_runtime_test)
    endif()
    # Two files that share the types of the example.
    add_executable(vetted_link_test tests/link/main.cc tests/link/other.cc)
    target_link_libraries(vetted_link_test PRIVATE vetted::vetted)
    set_target_properties(vetted_link_test PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(vetted_link_test PRIVATE ${VETTED_STRICT_FLAGS})
    add_test(NAME vetted_link_test COMMAND vetted_link_test)

    # The rule Finite must stop the build with fast math. The rest must not.
    add_library(vetted_fast_math OBJECT tests/vetted_fast_math_test.cc)
    target_link_libraries(vetted_fast_math PRIVATE vetted::vetted)
    target_compile_options(vetted_fast_math PRIVATE ${VETTED_FAST_MATH_FLAGS})
    foreach(use USE_FINITE USE_FINITE_IN_A_LIST)
        set(target vetted_fast_math_${use}_error)
        add_library(${target} OBJECT EXCLUDE_FROM_ALL tests/vetted_fast_math_test.cc)
        target_link_libraries(${target} PRIVATE vetted::vetted)
        target_compile_options(${target} PRIVATE ${VETTED_FAST_MATH_FLAGS})
        target_compile_definitions(${target} PRIVATE ${use})
        add_test(NAME ${target}
            COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG> --target ${target})
        set_tests_properties(${target} PROPERTIES
            PASS_REGULAR_EXPRESSION "removes the rule Finite" RESOURCE_LOCK build)
    endforeach()
    if(NOT MSVC)
        # The flag that the message asks for gives the check back.
        add_executable(vetted_fast_math_test tests/vetted_fast_math_test.cc)
        target_link_libraries(vetted_fast_math_test PRIVATE vetted::vetted)
        target_compile_definitions(vetted_fast_math_test PRIVATE USE_FINITE USE_FINITE_IN_A_LIST)
        target_compile_options(vetted_fast_math_test PRIVATE ${VETTED_FAST_MATH_FLAGS} -fno-finite-math-only)
        add_test(NAME vetted_fast_math_test COMMAND vetted_fast_math_test)
    endif()

    # Limits in the wrong order must stop the build.
    add_executable(vetted_reversed_limits_test tests/vetted_reversed_limits_test.cc)
    target_link_libraries(vetted_reversed_limits_test PRIVATE vetted::vetted)
    add_test(NAME vetted_reversed_limits_test COMMAND vetted_reversed_limits_test)
    foreach(limits BETWEEN SIZE_BETWEEN CHARACTERS_BETWEEN)
        set(target vetted_reversed_${limits}_error)
        add_library(${target} OBJECT EXCLUDE_FROM_ALL tests/vetted_reversed_limits_test.cc)
        target_link_libraries(${target} PRIVATE vetted::vetted)
        target_compile_definitions(${target} PRIVATE REVERSED_${limits})
        add_test(NAME ${target}
            COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG> --target ${target})
        set_tests_properties(${target} PROPERTIES
            PASS_REGULAR_EXPRESSION "is more than the second" RESOURCE_LOCK build)
    endforeach()

    # Without C++20, the first error must say so.
    add_library(vetted_cxx17_error OBJECT EXCLUDE_FROM_ALL tests/vetted_reversed_limits_test.cc)
    target_include_directories(vetted_cxx17_error PRIVATE include)
    set_target_properties(vetted_cxx17_error PROPERTIES CXX_STANDARD 17)
    add_test(NAME vetted_cxx17_error
        COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG> --target vetted_cxx17_error)
    set_tests_properties(vetted_cxx17_error PROPERTIES
        PASS_REGULAR_EXPRESSION "needs C..20" RESOURCE_LOCK build)

    # A list of double does not compile with a rule that takes an int. Neither does a
    # double with such a rule inside another one, if the rule comes later in the file. And
    # neither does a Satisfies with a member that does not fit the type, or with a function
    # that does not give a bool, or a FitsInBitsVar with a bool or a character.
    add_executable(vetted_cut_element_test tests/vetted_cut_element_test.cc)
    target_link_libraries(vetted_cut_element_test PRIVATE vetted::vetted)
    add_test(NAME vetted_cut_element_test COMMAND vetted_cut_element_test)
    foreach(cut ELEMENT NOT NAMED ALL_OF ANY_OF CONST CLASS OPTIONAL ARRAY POINTER POINTER_RESULT RESULT BOOL CHARACTER)
        set(target vetted_cut_${cut}_error)
        add_library(${target} OBJECT EXCLUDE_FROM_ALL tests/vetted_cut_element_test.cc)
        target_link_libraries(${target} PRIVATE vetted::vetted)
        target_compile_definitions(${target} PRIVATE CUT_${cut})
        add_test(NAME ${target}
            COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG> --target ${target})
        set_tests_properties(${target} PROPERTIES
            PASS_REGULAR_EXPRESSION "is too small for the value|The (member|function) in Satisfies|The variable of FitsInBitsVar" RESOURCE_LOCK build)
    endforeach()

    # Clang 20 and later must warn about a view of a temporary string or list.
    add_executable(vetted_dangling_test tests/vetted_dangling_test.cc)
    target_link_libraries(vetted_dangling_test PRIVATE vetted::vetted)
    target_compile_options(vetted_dangling_test PRIVATE ${VETTED_STRICT_FLAGS})
    add_test(NAME vetted_dangling_test COMMAND vetted_dangling_test)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 20)
        foreach(view CONSTRUCTOR TRY_FROM CHECK NAME SPAN)
            set(target vetted_dangling_${view}_warning)
            add_library(${target} OBJECT EXCLUDE_FROM_ALL tests/vetted_dangling_test.cc)
            target_link_libraries(${target} PRIVATE vetted::vetted)
            target_compile_definitions(${target} PRIVATE DANGLING_${view})
            add_test(NAME ${target}
                COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG> --target ${target})
            set_tests_properties(${target} PROPERTIES
                PASS_REGULAR_EXPRESSION "will be destroyed at the end of the full-expression" RESOURCE_LOCK build)
        endforeach()
    endif()

    add_test(NAME check_install COMMAND ${CMAKE_COMMAND} "-DBINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/check_install"
        "-DGENERATOR=${CMAKE_GENERATOR}" "-DCOMPILER=${CMAKE_CXX_COMPILER}"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_install.cmake)
    add_test(NAME check_version COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_version.cmake)
    # The test checks that the version macros in the header match project().
    target_compile_definitions(vetted_test PRIVATE
        VETTED_PROJECT_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        VETTED_PROJECT_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        VETTED_PROJECT_VERSION_PATCH=${PROJECT_VERSION_PATCH})
    # The non-throwing functions must compile without exceptions.
    target_compile_options(vetted_no_exceptions_test PRIVATE ${VETTED_NO_EXCEPTIONS_FLAGS})
endif()
