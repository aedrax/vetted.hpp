# Checks that every file gives the version of project() in CMakeLists.txt. ctest
# runs it. Before you make a tag, check the tag too:
#     cmake -DTAG=v1.2.3 -P tests/check_version.cmake
cmake_minimum_required(VERSION 3.16)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}" DIRECTORY)

# Reads the first match of `regex` in `file`. The regex has one group.
function(read_first out file regex)
    file(READ "${root}/${file}" text)
    if(NOT text MATCHES "${regex}")
        message(FATAL_ERROR "${file}: no match for ${regex}")
    endif()
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

function(expect what actual expected)
    if(NOT actual STREQUAL expected)
        message(SEND_ERROR "${what} is ${actual}, expected ${expected}")
    endif()
endfunction()

read_first(version CMakeLists.txt "project\\(vetted VERSION ([0-9.]+)")
string(REGEX MATCH "^[0-9]+\\.[0-9]+" minor_version "${version}")

read_first(major include/vetted.hpp "VETTED_VERSION_MAJOR ([0-9]+)")
read_first(minor include/vetted.hpp "VETTED_VERSION_MINOR ([0-9]+)")
read_first(patch include/vetted.hpp "VETTED_VERSION_PATCH ([0-9]+)")
expect("VETTED_VERSION in include/vetted.hpp" "${major}.${minor}.${patch}" "${version}")
read_first(namespace include/vetted.hpp "\ninline namespace ([a-z0-9_]+) {")
expect("The inline namespace in include/vetted.hpp" "${namespace}" "v${major}_${minor}_${patch}")

read_first(git_tag README.md "GIT_TAG ([^)]+)\\)")
expect("GIT_TAG in README.md" "${git_tag}" "v${version}")
read_first(package README.md "find_package\\(vetted ([0-9.]+)")
expect("find_package in README.md" "${package}" "${minor_version}")

read_first(port packaging/vcpkg/vetted-hpp/vcpkg.json "\"version\": \"([^\"]+)\"")
expect("The version in vcpkg.json" "${port}" "${version}")

read_first(release CHANGELOG.md "\n## ([0-9][^ \n]*)")
expect("The newest release in CHANGELOG.md" "${release}" "${version}")

if(DEFINED TAG)
    expect("The tag" "${TAG}" "v${version}")
    read_first(newest CHANGELOG.md "\n## ([^ \n]+)")
    expect("The first section of CHANGELOG.md" "${newest}" "${version}")
endif()
