cmake_minimum_required(VERSION 3.20)

project(nybler VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

get_filename_component(NYBLER_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

set(NYBLER_SOURCES
  src/backend_dispatch.c
  src/backend_loader.c
  src/document.c
  src/glfw_window.c
  src/layout.c
  src/instance.c
  src/mesa_backend.c
  src/paint.c
  src/resources.c
  src/shader_bridge.cpp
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
    file(GLOB TINT_LIBRARIES "${TINT_ROOT}/lib/tint*.lib")
    file(GLOB SPIRV_TOOLS_LIBRARIES "${TINT_ROOT}/lib/SPIRV-Tools*.lib")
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
    file(GLOB TREX_LIBRARIES "${TREX_ROOT}/lib/trex.lib"
      "${TREX_ROOT}/lib/freetype.lib" "${TREX_ROOT}/lib/harfbuzz.lib")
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

target_compile_features(nybler PUBLIC c_std_11 cxx_std_20)
set_target_properties(nybler PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
)

target_compile_definitions(nybler PRIVATE
  NYBLER_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
  NYBLER_VERSION_MINOR=${PROJECT_VERSION_MINOR}
  NYBLER_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)

install(TARGETS nybler ARCHIVE DESTINATION lib)
install(DIRECTORY include/nybler DESTINATION include)
