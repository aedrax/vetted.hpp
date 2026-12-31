# A project that uses the library as a part of its own build, as with FetchContent.
# check_install.cmake builds it with VETTED_INSTALL on and off.
cmake_minimum_required(VERSION 3.16)
project(shop LANGUAGES CXX)

if(DEFINED WANT_INSTALL)
    set(VETTED_INSTALL ${WANT_INSTALL})
endif()
add_subdirectory(${VETTED_SOURCE} vetted)

install(FILES CMakeLists.txt DESTINATION share/shop)
