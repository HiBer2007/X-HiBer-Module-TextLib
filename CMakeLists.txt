# -----------------------------------------------------------------------------
# X-HiBer-Module-TextLib
#
# 字库 + UTF-8 + TTY/ANSI 转义 + 字符栅格 + 流式双位平面渲染（C++17）。
# 默认 OBJECT 对象库；需要归档时 -DXH_TEXTLIB_LIB_TYPE=STATIC。
#
# 依赖：X-HiBer-OS 的 xh_def.h（状态码）；不依赖任何硬件外设，无动态分配。
# 用法：
#   add_subdirectory(submodules/X-HiBer-Module-TextLib)
#   target_link_libraries(app PRIVATE xhiber_textlib)
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.20)

project(X-HiBer-Module-TextLib VERSION 0.1.0 LANGUAGES CXX)

set(XH_TEXTLIB_LIB_TYPE "OBJECT" CACHE STRING "X-HiBer-Module-TextLib library type: OBJECT or STATIC")
set_property(CACHE XH_TEXTLIB_LIB_TYPE PROPERTY STRINGS OBJECT STATIC)
option(XH_TEXTLIB_BUILD_TESTS "Build host unit tests" OFF)
set(XH_OS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../X-HiBer-OS" CACHE PATH "X-HiBer-OS source root")

if(NOT XH_TEXTLIB_LIB_TYPE MATCHES "^(OBJECT|STATIC)$")
    message(FATAL_ERROR "X-HiBer-Module-TextLib: XH_TEXTLIB_LIB_TYPE must be OBJECT or STATIC")
endif()

add_library(xhiber_textlib ${XH_TEXTLIB_LIB_TYPE}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/xh_textlib.cpp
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

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(xhiber_textlib PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TARGET xhiber_os)
    target_link_libraries(xhiber_textlib PUBLIC xhiber_os)
elseif(EXISTS "${XH_OS_ROOT}/Interface/include/xh_def.h")
    target_include_directories(xhiber_textlib PUBLIC "${XH_OS_ROOT}/Interface/include")
endif()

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
    endif()
endif()

message(STATUS "X-HiBer-Module-TextLib: type=${XH_TEXTLIB_LIB_TYPE}")
