# -----------------------------------------------------------------------------
# X-HiBer-Module-TextLib
#
# SPDX-License-Identifier: LicenseRef-OIHS-1.3
#
# 字库 + UTF-8 + TTY/ANSI 转义 + 字符栅格 + 流式双位平面渲染（C++17）。
# 默认 OBJECT 对象库；需要归档时 -DXH_TEXTLIB_LIB_TYPE=STATIC。
# 默认只构建轻量后端 LightTerminal（无 iostream 依赖）；需要真实 std::ostream 后端
# StdTerminal 时开启 -DXH_TEXTLIB_ENABLE_STD_STREAM=ON（会拉入 libstdc++ iostream）。
#
# 依赖：X-HiBer-OS 的 xh_def.h（状态码）；不依赖任何硬件外设，轻量路径无动态分配。
# 用法：
#   add_subdirectory(submodules/X-HiBer-Module-TextLib)
#   target_link_libraries(app PRIVATE xhiber_textlib)
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.20)

project(X-HiBer-Module-TextLib VERSION 0.5.0 LANGUAGES CXX)

set(XH_TEXTLIB_LIB_TYPE "OBJECT" CACHE STRING "X-HiBer-Module-TextLib library type: OBJECT or STATIC")
set_property(CACHE XH_TEXTLIB_LIB_TYPE PROPERTY STRINGS OBJECT STATIC)
option(XH_TEXTLIB_BUILD_TESTS "Build host unit tests" OFF)
option(XH_TEXTLIB_ENABLE_STD_STREAM "Build optional real std::ostream backend (StdTerminal; pulls in libstdc++ iostream)" OFF)
set(XH_OS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../X-HiBer-OS" CACHE PATH "X-HiBer-OS source root")

if(NOT XH_TEXTLIB_LIB_TYPE MATCHES "^(OBJECT|STATIC)$")
    message(FATAL_ERROR "X-HiBer-Module-TextLib: XH_TEXTLIB_LIB_TYPE must be OBJECT or STATIC")
endif()

set(XH_TEXTLIB_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/xh_textlib.cpp
)
if(XH_TEXTLIB_ENABLE_STD_STREAM)
    list(APPEND XH_TEXTLIB_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/xh_textlib_std.cpp
    )
endif()

add_library(xhiber_textlib ${XH_TEXTLIB_LIB_TYPE}
    ${XH_TEXTLIB_SOURCES}
)
add_library(XH::textlib ALIAS xhiber_textlib)

target_include_directories(xhiber_textlib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

set_target_properties(xhiber_textlib PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE OFF
)

target_compile_definitions(xhiber_textlib PUBLIC
    XH_TEXTLIB_VERSION_STRING="${PROJECT_VERSION}"
)
if(XH_TEXTLIB_ENABLE_STD_STREAM)
    target_compile_definitions(xhiber_textlib PUBLIC XH_TEXTLIB_ENABLE_STD_STREAM=1)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(xhiber_textlib PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TARGET xhiber_os)
    target_link_libraries(xhiber_textlib PUBLIC xhiber_os)
elseif(EXISTS "${XH_OS_ROOT}/Interface/include/xh_def.h")
    target_include_directories(xhiber_textlib PUBLIC "${XH_OS_ROOT}/Interface/include")
endif()

# -----------------------------------------------------------------------------
# Native XH Mono fonts: one archive member per size + separate dispatcher.
# Linking Font::BuiltinMono24() extracts only xh_font_mono24.cpp.obj from this
# static archive; the generic Font::BuiltinMono(size) dispatcher references all
# factories and therefore pulls all enabled sizes. This must stay STATIC even
# when the core library is OBJECT, otherwise every font object would be forced
# into the final link.
# -----------------------------------------------------------------------------
set(XH_TEXTLIB_FONT_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fonts/xh_font_mono12.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fonts/xh_font_mono16.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fonts/xh_font_mono20.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fonts/xh_font_mono24.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fonts/xh_font_mono32.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/xh_font_mono_dispatch.cpp
)
add_library(xhiber_textlib_fonts STATIC ${XH_TEXTLIB_FONT_SOURCES})
add_library(XH::textlib_fonts ALIAS xhiber_textlib_fonts)
target_include_directories(xhiber_textlib_fonts PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_definitions(xhiber_textlib_fonts PUBLIC
    XH_TEXTLIB_VERSION_STRING="${PROJECT_VERSION}"
)
set_target_properties(xhiber_textlib_fonts PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE OFF
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(xhiber_textlib_fonts PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(TARGET xhiber_os)
    target_link_libraries(xhiber_textlib_fonts PRIVATE xhiber_os)
elseif(EXISTS "${XH_OS_ROOT}/Interface/include/xh_def.h")
    target_include_directories(xhiber_textlib_fonts PRIVATE "${XH_OS_ROOT}/Interface/include")
endif()
target_link_libraries(xhiber_textlib PUBLIC xhiber_textlib_fonts)

if(XH_TEXTLIB_BUILD_TESTS)
    if(CMAKE_CROSSCOMPILING)
        message(WARNING "X-HiBer-Module-TextLib: host tests skipped while cross-compiling")
    else()
        enable_testing()
        add_executable(test_textlib ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_textlib.cpp)
        target_link_libraries(test_textlib PRIVATE xhiber_textlib)
        set_target_properties(test_textlib PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(test_textlib PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME test_textlib COMMAND test_textlib)
        if(XH_TEXTLIB_ENABLE_STD_STREAM)
            add_executable(test_textlib_std ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_textlib_std.cpp)
            target_link_libraries(test_textlib_std PRIVATE xhiber_textlib)
            set_target_properties(test_textlib_std PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(test_textlib_std PRIVATE -Wall -Wextra -Wpedantic)
            endif()
            add_test(NAME test_textlib_std COMMAND test_textlib_std)
        endif()
    endif()
endif()

message(STATUS "X-HiBer-Module-TextLib: type=${XH_TEXTLIB_LIB_TYPE} std_stream=${XH_TEXTLIB_ENABLE_STD_STREAM} fonts=selective-static")
