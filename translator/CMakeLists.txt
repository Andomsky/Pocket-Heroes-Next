cmake_minimum_required(VERSION 3.16)
project(pocket_heroes_translator CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.cache/deps" CACHE PATH "Pinned dependencies (translator/deps.sh)")

# Boost headers from deps.sh, also for the host build, so every build uses the same version.
set(Boost_INCLUDE_DIR "${DEPS}/boost/include" CACHE PATH "" FORCE)
set(Boost_NO_SYSTEM_PATHS ON CACHE BOOL "" FORCE)
set(DYNARMIC_USE_BUNDLED_EXTERNALS ON CACHE BOOL "" FORCE)
set(DYNARMIC_TESTS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_FRONTENDS "A32" CACHE STRING "" FORCE)
set(DYNARMIC_USE_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
add_subdirectory("${DEPS}/dynarmic" dynarmic EXCLUDE_FROM_ALL)

file(GLOB PHX_SOURCES CONFIGURE_DEPENDS src/*.cpp src/hle/*.cpp)
list(REMOVE_ITEM PHX_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/android_main.cpp")
# OBJECT, not STATIC: HLE files register themselves through static objects nothing else references,
# and a static library would let the linker drop them.
add_library(phx OBJECT ${PHX_SOURCES})
target_include_directories(phx PUBLIC src)
target_link_libraries(phx PUBLIC dynarmic)
target_compile_options(phx PRIVATE -Wall -Wextra -Wno-unused-parameter)
set(PHX_BUILD_ID "dev" CACHE STRING "Build id written into crash reports (set by tools/build.sh)")
set_source_files_properties(src/log.cpp PROPERTIES COMPILE_DEFINITIONS "PHX_BUILD_ID=\"${PHX_BUILD_ID}\"")
if (NOT CMAKE_CROSSCOMPILING OR ANDROID)
    target_link_libraries(phx PUBLIC EGL GLESv2)
endif()
if (ANDROID)
    target_link_libraries(phx PUBLIC log)
elseif (CMAKE_CROSSCOMPILING)
    # Smoke test of the arm64 JIT backend under qemu-aarch64: load and run the constructors only. There is
    # no arm64 JVM or GL here, so jni.h comes from the build machine's JDK and GL stays unresolved.
    set(PHX_JNI_INCLUDE "" CACHE STRING "jni.h directories for cross builds")
    target_include_directories(phx PUBLIC ${PHX_JNI_INCLUDE})
    add_executable(phx_host test/host_main.cpp)
    target_link_libraries(phx_host PRIVATE phx)
    target_link_options(phx_host PRIVATE -Wl,--unresolved-symbols=ignore-all)
else()
    # The Linux test host runs the game's natives inside a real JVM.
    find_package(JNI REQUIRED)
    target_include_directories(phx PUBLIC ${JNI_INCLUDE_DIRS})
    add_executable(phx_host test/host_main.cpp)
    target_compile_definitions(phx_host PRIVATE PHX_WITH_JVM)
    target_link_libraries(phx_host PRIVATE phx ${JNI_LIBRARIES})
    get_filename_component(PHX_JVM_DIR "${JAVA_JVM_LIBRARY}" DIRECTORY)
    set_target_properties(phx_host PROPERTIES BUILD_RPATH "${PHX_JVM_DIR}")
endif()

# libphx.so: what the game's Java code loads; also built on Linux, where a JVM can load it for testing.
add_library(phx_shared SHARED src/android_main.cpp)
set_target_properties(phx_shared PROPERTIES OUTPUT_NAME phx CXX_VISIBILITY_PRESET hidden)
target_link_libraries(phx_shared PRIVATE phx)
target_link_options(phx_shared PRIVATE -Wl,--exclude-libs,ALL -Wl,-z,max-page-size=16384)
