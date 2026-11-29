cmake_minimum_required(VERSION 3.20)

project(nybler VERSION 0.1.0 LANGUAGES C CXX)

# The public header is the single source of truth for compile-time version
# macros. Fail early if any of the five macros drift from project().
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/include/nybler/nybler.h" NYBLER_PUBLIC_HEADER)
string(REGEX MATCH "#define NYBLER_VERSION_MAJOR ([0-9]+)"
  NYBLER_HEADER_MAJOR_MATCH "${NYBLER_PUBLIC_HEADER}")
string(REGEX MATCH "#define NYBLER_VERSION_MINOR ([0-9]+)"
  NYBLER_HEADER_MINOR_MATCH "${NYBLER_PUBLIC_HEADER}")
string(REGEX MATCH "#define NYBLER_VERSION_PATCH ([0-9]+)"
  NYBLER_HEADER_PATCH_MATCH "${NYBLER_PUBLIC_HEADER}")
string(REGEX MATCH "#define NYBLER_VERSION_STRING \"([^\"]+)\""
  NYBLER_HEADER_STRING_MATCH "${NYBLER_PUBLIC_HEADER}")
string(REGEX MATCH "#define NYBLER_VERSION_NUMBER ([0-9A-Fa-fxXuU]+)"
  NYBLER_HEADER_NUMBER_MATCH "${NYBLER_PUBLIC_HEADER}")
if(NOT NYBLER_HEADER_MAJOR_MATCH OR NOT NYBLER_HEADER_MINOR_MATCH
    OR NOT NYBLER_HEADER_PATCH_MATCH OR NOT NYBLER_HEADER_STRING_MATCH
    OR NOT NYBLER_HEADER_NUMBER_MATCH)
  message(FATAL_ERROR "Could not read all version macros from nybler.h")
endif()
string(REGEX REPLACE ".*#define NYBLER_VERSION_MAJOR ([0-9]+).*" "\\1"
  NYBLER_HEADER_VERSION_MAJOR "${NYBLER_HEADER_MAJOR_MATCH}")
string(REGEX REPLACE ".*#define NYBLER_VERSION_MINOR ([0-9]+).*" "\\1"
  NYBLER_HEADER_VERSION_MINOR "${NYBLER_HEADER_MINOR_MATCH}")
string(REGEX REPLACE ".*#define NYBLER_VERSION_PATCH ([0-9]+).*" "\\1"
  NYBLER_HEADER_VERSION_PATCH "${NYBLER_HEADER_PATCH_MATCH}")
string(REGEX REPLACE ".*#define NYBLER_VERSION_STRING \"([^\"]+)\".*" "\\1"
  NYBLER_HEADER_VERSION_STRING "${NYBLER_HEADER_STRING_MATCH}")
string(REGEX REPLACE ".*#define NYBLER_VERSION_NUMBER ([0-9A-Fa-fxXuU]+).*" "\\1"
  NYBLER_HEADER_VERSION_NUMBER "${NYBLER_HEADER_NUMBER_MATCH}")
string(REGEX REPLACE "[uU]$" "" NYBLER_HEADER_VERSION_NUMBER "${NYBLER_HEADER_VERSION_NUMBER}")
math(EXPR NYBLER_HEADER_VERSION_NUMBER_VALUE "${NYBLER_HEADER_VERSION_NUMBER}"
  OUTPUT_FORMAT DECIMAL)
math(EXPR NYBLER_EXPECTED_VERSION_NUMBER
  "(${PROJECT_VERSION_MAJOR} << 24) | (${PROJECT_VERSION_MINOR} << 16) | ${PROJECT_VERSION_PATCH}"
  OUTPUT_FORMAT DECIMAL)
if(NOT NYBLER_HEADER_VERSION_MAJOR EQUAL PROJECT_VERSION_MAJOR
    OR NOT NYBLER_HEADER_VERSION_MINOR EQUAL PROJECT_VERSION_MINOR
    OR NOT NYBLER_HEADER_VERSION_PATCH EQUAL PROJECT_VERSION_PATCH
    OR NOT NYBLER_HEADER_VERSION_STRING STREQUAL PROJECT_VERSION
    OR NOT NYBLER_HEADER_VERSION_NUMBER_VALUE EQUAL NYBLER_EXPECTED_VERSION_NUMBER)
  message(FATAL_ERROR
    "nybler.h version ${NYBLER_HEADER_VERSION_STRING} "
    "(${NYBLER_HEADER_VERSION_NUMBER}) does not match CMake project version "
    "${PROJECT_VERSION}")
endif()

include(CMakePackageConfigHelpers)

set(NYBLER_INSTALL_LIBDIR lib)
set(NYBLER_INSTALL_INCLUDEDIR include)
set(NYBLER_INSTALL_CMAKEDIR lib/cmake/nybler)

if(APPLE)
  enable_language(OBJCXX)
endif()

get_filename_component(NYBLER_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

set(NYBLER_SOURCES
  src/backend_dispatch.c
  src/backend_loader.c
  src/debug_overlay.c
  src/document.c
  src/frame_capture.c
  src/glfw_window.c
  src/layout.c
  src/instance.c
  src/mesa_backend.c
  src/paint.c
  src/resources.c
  src/shader_bridge.cpp
  src/shader_reload.c
  src/surface.c
  src/text.cpp
  src/vulkan_backend.c
  src/version.c
)

if(APPLE)
  list(APPEND NYBLER_SOURCES src/metal_backend.mm)
else()
  list(APPEND NYBLER_SOURCES src/metal_backend_stub.c)
endif()

add_library(nybler STATIC ${NYBLER_SOURCES})
add_library(nybler::nybler ALIAS nybler)

target_include_directories(nybler
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${NYBLER_ROOT_DIR}/third_party/glfw/deps/glad"
    "${NYBLER_ROOT_DIR}/third_party/tint/third_party/vulkan-deps/spirv-tools/src/include"
    "${NYBLER_ROOT_DIR}/third_party/tint/third_party/vulkan-deps/spirv-headers/src/include"
)

if(LEXBOR_ROOT)
  target_include_directories(nybler PRIVATE "${LEXBOR_ROOT}/include")
  target_compile_definitions(nybler PRIVATE LEXBOR_STATIC)
endif()

if(NOT TINT_ROOT AND CMAKE_PREFIX_PATH)
  list(GET CMAKE_PREFIX_PATH 0 TINT_ROOT)
endif()
if(TINT_ROOT)
  set(TINT_INCLUDE_DIR "${TINT_ROOT}/include/src/tint")
  if(WIN32)
    # MSVC builds emit tint*.lib; Zig/MinGW emits GNU-style libtint*.a.
    file(GLOB TINT_LIBRARIES
      "${TINT_ROOT}/lib/tint*.lib"
      "${TINT_ROOT}/lib/libtint*.a")
    file(GLOB SPIRV_TOOLS_LIBRARIES
      "${TINT_ROOT}/lib/SPIRV-Tools*.lib"
      "${TINT_ROOT}/lib/libSPIRV-Tools*.a")
  else()
    file(GLOB TINT_LIBRARIES "${TINT_ROOT}/lib/libtint*.a")
    file(GLOB SPIRV_TOOLS_LIBRARIES "${TINT_ROOT}/lib/libSPIRV-Tools*.a")
  endif()
  if(NOT EXISTS "${TINT_INCLUDE_DIR}")
    message(FATAL_ERROR "Tint headers are missing from ${TINT_INCLUDE_DIR}")
  endif()
  if(NOT TINT_LIBRARIES)
    message(FATAL_ERROR "Tint libraries are missing from ${TINT_ROOT}/lib")
  endif()
  if(NOT SPIRV_TOOLS_LIBRARIES)
    message(FATAL_ERROR "SPIRV-Tools libraries are missing from ${TINT_ROOT}/lib")
  endif()

  target_include_directories(nybler PRIVATE "${TINT_INCLUDE_DIR}")
  if(APPLE)
    target_link_libraries(nybler PUBLIC
      ${TINT_LIBRARIES} ${SPIRV_TOOLS_LIBRARIES}
      ${TINT_LIBRARIES} ${SPIRV_TOOLS_LIBRARIES})
  else()
    target_link_libraries(nybler PUBLIC
      "-Wl,--start-group" ${TINT_LIBRARIES} ${SPIRV_TOOLS_LIBRARIES}
      "-Wl,--end-group")
  endif()
endif()

if(TREX_ROOT)
  set(TREX_INCLUDE_DIR "${TREX_ROOT}/include/trex")
  if(WIN32)
    # Accept both the MSVC and Zig/MinGW archive names.
    file(GLOB TREX_LIBRARIES
      "${TREX_ROOT}/lib/trex.lib" "${TREX_ROOT}/lib/freetype.lib"
      "${TREX_ROOT}/lib/harfbuzz.lib"
      "${TREX_ROOT}/lib/libtrex.a" "${TREX_ROOT}/lib/libfreetype.a"
      "${TREX_ROOT}/lib/libharfbuzz.a")
  else()
    file(GLOB TREX_LIBRARIES "${TREX_ROOT}/lib/libtrex.a"
      "${TREX_ROOT}/lib/libfreetype.a" "${TREX_ROOT}/lib/libharfbuzz.a")
  endif()
  if(NOT EXISTS "${TREX_INCLUDE_DIR}/Trex/Atlas.hpp")
    message(FATAL_ERROR "Trex headers are missing from ${TREX_INCLUDE_DIR}")
  endif()
  if(NOT TREX_LIBRARIES)
    message(FATAL_ERROR "Trex libraries are missing from ${TREX_ROOT}/lib")
  endif()
  target_include_directories(nybler PRIVATE "${TREX_INCLUDE_DIR}")
  target_link_libraries(nybler PUBLIC ${TREX_LIBRARIES})
endif()

if(APPLE)
  find_library(COCOA_FRAMEWORK Cocoa)
  find_library(METAL_FRAMEWORK Metal)
  find_library(QUARTZCORE_FRAMEWORK QuartzCore)
  if(NOT COCOA_FRAMEWORK OR NOT METAL_FRAMEWORK OR NOT QUARTZCORE_FRAMEWORK)
    message(FATAL_ERROR "Apple Metal frameworks are required for the Metal backend")
  endif()
  target_link_libraries(nybler PUBLIC
    ${COCOA_FRAMEWORK} ${METAL_FRAMEWORK} ${QUARTZCORE_FRAMEWORK})
endif()

if(UNIX)
  target_link_libraries(nybler PUBLIC ${CMAKE_DL_LIBS})
endif()

# The public headers only need C11/C++17; C++20 is an implementation detail.
target_compile_features(nybler PUBLIC c_std_11 cxx_std_17)
target_compile_features(nybler PRIVATE cxx_std_20)
set_target_properties(nybler PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
)

# Discover the locally installed static dependencies so generated package
# metadata can describe a complete link line without exporting build-tree
# paths. The Makefile installs these libraries into the same prefix.
set(NYBLER_DEPENDENCY_NAMES)
if(WIN32)
  # Include both MSVC and Zig/MinGW archive names so generated metadata works
  # with either toolchain.
  file(GLOB NYBLER_DEPENDENCY_PATHS
    "${CMAKE_INSTALL_PREFIX}/lib/*lexbor*.lib"
    "${CMAKE_INSTALL_PREFIX}/lib/tint*.lib"
    "${CMAKE_INSTALL_PREFIX}/lib/SPIRV-Tools*.lib"
    "${CMAKE_INSTALL_PREFIX}/lib/absl*.lib"
    "${CMAKE_INSTALL_PREFIX}/lib/trex*.lib"
    "${CMAKE_INSTALL_PREFIX}/lib/freetype*.lib"
    "${CMAKE_INSTALL_PREFIX}/lib/harfbuzz*.lib"
    "${CMAKE_INSTALL_PREFIX}/lib/lib*lexbor*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libtint*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libSPIRV-Tools*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libabsl*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libtrex*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libfreetype*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libharfbuzz*.a")
else()
  file(GLOB NYBLER_DEPENDENCY_PATHS
    "${CMAKE_INSTALL_PREFIX}/lib/lib*lexbor*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libtint*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libSPIRV-Tools*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libabsl*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libtrex*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libfreetype*.a"
    "${CMAKE_INSTALL_PREFIX}/lib/libharfbuzz*.a")
endif()
foreach(NYBLER_DEPENDENCY_PATH IN LISTS NYBLER_DEPENDENCY_PATHS)
  get_filename_component(NYBLER_DEPENDENCY_NAME "${NYBLER_DEPENDENCY_PATH}" NAME_WE)
  string(REGEX REPLACE "^lib" "" NYBLER_DEPENDENCY_NAME "${NYBLER_DEPENDENCY_NAME}")
  list(APPEND NYBLER_DEPENDENCY_NAMES "${NYBLER_DEPENDENCY_NAME}")
endforeach()
list(REMOVE_DUPLICATES NYBLER_DEPENDENCY_NAMES)
if(NOT NYBLER_DEPENDENCY_NAMES)
  message(WARNING
    "No local NybleR dependencies were found under ${CMAKE_INSTALL_PREFIX}/lib; "
    "generated package metadata may have an incomplete link line. Build the "
    "dependencies with 'make -C NybleR deps' before configuring.")
endif()

# pkg-config records -l names under the install prefix. The CMake package
# template reconstructs absolute, relocatable paths from the same names so it
# also works with linkers that do not understand -l flags (notably MSVC).
set(NYBLER_PC_PRIVATE_LIBS)
foreach(NYBLER_DEPENDENCY_NAME IN LISTS NYBLER_DEPENDENCY_NAMES)
  list(APPEND NYBLER_PC_PRIVATE_LIBS "-l${NYBLER_DEPENDENCY_NAME}")
endforeach()
set(NYBLER_APPLE_FRAMEWORKS)
if(APPLE)
  set(NYBLER_APPLE_FRAMEWORKS
    ${COCOA_FRAMEWORK} ${METAL_FRAMEWORK} ${QUARTZCORE_FRAMEWORK})
  foreach(NYBLER_FRAMEWORK_NAME Cocoa Metal QuartzCore)
    list(APPEND NYBLER_PC_PRIVATE_LIBS "-framework ${NYBLER_FRAMEWORK_NAME}")
  endforeach()
elseif(UNIX)
  # The static C++ sources and Tint need a C++ runtime even when the consumer
  # source is C. pkg-config users must link with a C++ driver.
  list(APPEND NYBLER_PC_PRIVATE_LIBS "-lstdc++" "-ldl")
  if(NOT APPLE)
    list(APPEND NYBLER_PC_PRIVATE_LIBS "-lm" "-lpthread")
  endif()
elseif(MINGW)
  list(APPEND NYBLER_PC_PRIVATE_LIBS "-lstdc++")
endif()
if(UNIX AND NOT APPLE)
  # Abseil has circular dependencies; ELF link groups match the Makefile.
  string(JOIN " " NYBLER_PC_LIBS_PRIVATE
    "-Wl,--start-group" ${NYBLER_PC_PRIVATE_LIBS} ${NYBLER_PC_PRIVATE_LIBS}
    "-Wl,--end-group")
  set(NYBLER_LINK_GROUP ON)
  set(NYBLER_LINK_GROUP_START "-Wl,--start-group")
  set(NYBLER_LINK_GROUP_END "-Wl,--end-group")
else()
  string(JOIN " " NYBLER_PC_LIBS_PRIVATE ${NYBLER_PC_PRIVATE_LIBS})
  set(NYBLER_LINK_GROUP OFF)
  set(NYBLER_LINK_GROUP_START "")
  set(NYBLER_LINK_GROUP_END "")
endif()

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nybler-config.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/nybler-config.cmake"
  INSTALL_DESTINATION "${NYBLER_INSTALL_CMAKEDIR}"
  PATH_VARS NYBLER_INSTALL_LIBDIR NYBLER_INSTALL_INCLUDEDIR)
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/nybler-config-version.cmake"
  VERSION "${PROJECT_VERSION}"
  COMPATIBILITY SameMajorVersion)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nybler.pc.in"
  "${CMAKE_CURRENT_BINARY_DIR}/nybler.pc"
  @ONLY)

install(TARGETS nybler ARCHIVE DESTINATION "${NYBLER_INSTALL_LIBDIR}")
install(DIRECTORY include/nybler DESTINATION "${NYBLER_INSTALL_INCLUDEDIR}")
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/nybler-config.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/nybler-config-version.cmake"
  DESTINATION "${NYBLER_INSTALL_CMAKEDIR}")
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/nybler.pc"
  DESTINATION "${NYBLER_INSTALL_LIBDIR}/pkgconfig")
