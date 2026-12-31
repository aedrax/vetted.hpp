# Checks which files the install of a project has, if the project uses the library with
# FetchContent or add_subdirectory. ctest runs it with BINARY_DIR, GENERATOR and COMPILER.
cmake_minimum_required(VERSION 3.16)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}" DIRECTORY)

function(run)
    execute_process(COMMAND ${CMAKE_COMMAND} ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${output}")
    endif()
endfunction()

# Visual Studio finds its own compiler.
if(NOT GENERATOR MATCHES "Visual Studio")
    set(compiler "-DCMAKE_CXX_COMPILER=${COMPILER}")
endif()

function(expect_installed name expected)
    set(build "${BINARY_DIR}/${name}")
    file(REMOVE_RECURSE "${build}")
    run(-S "${root}/tests/install" -B "${build}" -G "${GENERATOR}" "-DVETTED_SOURCE=${root}" ${compiler} ${ARGN})
    run(--install "${build}" --prefix "${build}/out" --config Release)
    file(GLOB_RECURSE files RELATIVE "${build}/out" "${build}/out/*")
    list(SORT files)
    if(NOT files STREQUAL expected)
        message(SEND_ERROR "${name}: the install has ${files}, expected ${expected}")
    endif()
endfunction()

set(own share/shop/CMakeLists.txt)
set(vetted include/vetted.hpp lib/cmake/vetted/vettedConfig.cmake lib/cmake/vetted/vettedConfigVersion.cmake)
expect_installed(default "${vetted};${own}")
expect_installed(on "${vetted};${own}" -DWANT_INSTALL=ON)
expect_installed(off "${own}" -DWANT_INSTALL=OFF)
