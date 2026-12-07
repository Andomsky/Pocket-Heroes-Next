cmake_minimum_required(VERSION 3.16)
project(pocket_heroes_translator CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.cache/deps" CACHE PATH "Pinned dependencies (translator/deps.sh)")

set(DYNARMIC_USE_BUNDLED_EXTERNALS ON CACHE BOOL "" FORCE)
set(DYNARMIC_TESTS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_FRONTENDS "A32" CACHE STRING "" FORCE)
set(DYNARMIC_USE_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
add_subdirectory("${DEPS}/dynarmic" dynarmic EXCLUDE_FROM_ALL)

file(GLOB PHX_SOURCES CONFIGURE_DEPENDS src/*.cpp src/hle/*.cpp)
# OBJECT, not STATIC: HLE files register themselves through static objects nothing else references,
# and a static library would let the linker drop them.
add_library(phx OBJECT ${PHX_SOURCES})
target_include_directories(phx PUBLIC src)
target_link_libraries(phx PUBLIC dynarmic)
target_compile_options(phx PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(phx PUBLIC EGL GLESv2)
if (ANDROID)
    target_link_libraries(phx PUBLIC log)
else()
    # The Linux test host runs the game's natives inside a real JVM.
    find_package(JNI REQUIRED)
    target_include_directories(phx PUBLIC ${JNI_INCLUDE_DIRS})
    add_executable(phx_host test/host_main.cpp)
    target_link_libraries(phx_host PRIVATE phx ${JNI_LIBRARIES})
    get_filename_component(PHX_JVM_DIR "${JAVA_JVM_LIBRARY}" DIRECTORY)
    set_target_properties(phx_host PROPERTIES BUILD_RPATH "${PHX_JVM_DIR}")
endif()
