cmake_minimum_required(VERSION 3.20)

project(thymewm VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(THYMEWM_WERROR "Treat compiler warnings as errors in thymewm sources" OFF)

set(THYMEWM_LVGL_VERSION "v9.6.1" CACHE STRING "LVGL git tag/commit fetched when THYMEWM_LVGL_DIR is empty")
set(THYMEWM_LVGL_URL "https://github.com/lvgl/lvgl/archive/refs/tags/v9.6.1.tar.gz" CACHE STRING "LVGL source archive")
set(THYMEWM_LVGL_SHA256 "5ceff62b9d773b9c7b6e4f5ff062433c38283a5cc902ebff31dcc8ff19d9d7b8" CACHE STRING "SHA-256 of THYMEWM_LVGL_URL")
set(THYMEWM_LVGL_DIR "" CACHE PATH "Use an existing LVGL checkout/install instead of fetching one")

option(THYMEWM_GL_A130 "Build the OpenGL ES 1.1 carousel renderer with the static Adreno 130 EGL/OSMesa stack" OFF)
set(THYMEWM_MESA_A130_DIR "/run/media/brewmasters/codestuff/htcdreamfulldriverdecomp/adreno130-mesa" CACHE PATH
    "adreno130-mesa tree used when THYMEWM_GL_A130 is ON")

find_package(PkgConfig REQUIRED)
pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11)
pkg_check_modules(XEXT REQUIRED IMPORTED_TARGET xext)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
pkg_check_modules(XCB_XTEST REQUIRED IMPORTED_TARGET xcb-xtest)

# --- LVGL -----------------------------------------------------------------
# LVGL's own build system is CMake. Keep its demo/example/ThorVG/install
# options off so the Dream build only compiles the library we need.
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/config/lv_conf.h" CACHE PATH "" FORCE)
set(LV_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LV_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

if(THYMEWM_LVGL_DIR)
    get_filename_component(THYMEWM_LVGL_DIR "${THYMEWM_LVGL_DIR}" ABSOLUTE)
    if(NOT EXISTS "${THYMEWM_LVGL_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "THYMEWM_LVGL_DIR does not look like an LVGL tree: ${THYMEWM_LVGL_DIR}")
    endif()
    add_subdirectory("${THYMEWM_LVGL_DIR}" "${CMAKE_BINARY_DIR}/lvgl" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(lvgl
        URL "${THYMEWM_LVGL_URL}"
        URL_HASH "SHA256=${THYMEWM_LVGL_SHA256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(lvgl)
endif()

# --- thymewm --------------------------------------------------------------
set(THYMEWM_SOURCES
    src/main.c
    src/apps.c
    src/carousel3d.c
    src/carousel3d_gl.c
    src/fbdev.c
    src/keymap.c
    src/launcher.c
    src/orient.c
    src/sysui.c
    src/theme.c
    src/ui.c
    src/widgets.c
    src/wm.c
    src/xhandoff.c
)

add_executable(thymewm ${THYMEWM_SOURCES})
target_include_directories(thymewm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(thymewm PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    $<$<BOOL:${THYMEWM_WERROR}>:-Werror>
    -fdata-sections
    -ffunction-sections
)
target_link_options(thymewm PRIVATE -Wl,--gc-sections)
target_link_libraries(thymewm PRIVATE
    lvgl::lvgl
    PkgConfig::X11
    PkgConfig::XEXT
    PkgConfig::XCB
    PkgConfig::XCB_XTEST
    m
)

if(THYMEWM_GL_A130)
    set(THYMEWM_GL_OSMESA "${THYMEWM_MESA_A130_DIR}/mesa-src/build-arm/src/gallium/targets/osmesa/libOSMesa.a")
    if(NOT EXISTS "${THYMEWM_MESA_A130_DIR}/egl/egl-a130.c" OR NOT EXISTS "${THYMEWM_GL_OSMESA}")
        message(FATAL_ERROR "THYMEWM_GL_A130 requires THYMEWM_MESA_A130_DIR to point at an adreno130-mesa tree with built libOSMesa.a")
    endif()
    find_package(Threads REQUIRED)
    enable_language(CXX)
    add_library(thymewm_a130egl STATIC
        "${THYMEWM_MESA_A130_DIR}/egl/egl-a130.c"
    )
    target_compile_definitions(thymewm_a130egl PRIVATE _GNU_SOURCE)
    target_compile_options(thymewm_a130egl PRIVATE -march=armv6 -mfloat-abi=soft -marm -O2 -w)
    target_include_directories(thymewm_a130egl PUBLIC
        "${THYMEWM_MESA_A130_DIR}/mesa-src/work/include"
    )
    add_library(thymewm_a130compat OBJECT
        "${THYMEWM_MESA_A130_DIR}/tools/mesa-compat-armv6.c"
    )
    target_compile_options(thymewm_a130compat PRIVATE -march=armv6 -mfloat-abi=soft -marm -O2 -w)
    target_sources(thymewm PRIVATE $<TARGET_OBJECTS:thymewm_a130compat>)
    target_link_libraries(thymewm_a130egl PUBLIC
        "${THYMEWM_GL_OSMESA}"
        Threads::Threads
        m
    )
    target_compile_definitions(thymewm PRIVATE THYMEWM_HAVE_CAROUSEL_GL=1)
    target_include_directories(thymewm PRIVATE
        "${THYMEWM_MESA_A130_DIR}/mesa-src/work/include"
    )
    target_link_libraries(thymewm PRIVATE thymewm_a130egl)
    set_target_properties(thymewm PROPERTIES LINKER_LANGUAGE CXX)
endif()

include(GNUInstallDirs)
install(TARGETS thymewm RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY themes/crazyhome-lite DESTINATION "${CMAKE_INSTALL_DATADIR}/thymewm/themes")
install(DIRECTORY widgets/system-monitor DESTINATION "${CMAKE_INSTALL_DATADIR}/thymewm/widgets")
install(FILES config/apps.json DESTINATION "${CMAKE_INSTALL_DATADIR}/thymewm")

# --- tests ----------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    add_executable(test_theme tests/test_theme.c src/theme.c)
    target_include_directories(test_theme PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(test_theme PRIVATE
        THYMEWM_CRAZYHOME_THEME_DIR="${CMAKE_CURRENT_SOURCE_DIR}/themes/crazyhome-lite")
    target_compile_options(test_theme PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(test_theme PRIVATE m)
    add_test(NAME theme COMMAND test_theme)

    add_executable(test_apps tests/test_apps.c src/apps.c src/theme.c)
    target_include_directories(test_apps PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(test_apps PRIVATE
        THYMEWM_DEFAULT_APPS_FILE="${CMAKE_CURRENT_SOURCE_DIR}/config/apps.json")
    target_compile_options(test_apps PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME apps COMMAND test_apps)

    add_executable(test_keymap tests/test_keymap.c src/keymap.c)
    target_include_directories(test_keymap PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(test_keymap PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(test_keymap PRIVATE PkgConfig::X11)
    add_test(NAME keymap COMMAND test_keymap)

    add_executable(test_launcher tests/test_launcher.c src/launcher.c src/keymap.c)
    target_include_directories(test_launcher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(test_launcher PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(test_launcher PRIVATE PkgConfig::X11)
    add_test(NAME launcher COMMAND test_launcher)

    add_executable(test_widgets tests/test_widgets.c src/widgets.c src/theme.c)
    target_include_directories(test_widgets PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(test_widgets PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(test_widgets PRIVATE m)
    add_test(NAME widgets COMMAND test_widgets)

    add_executable(test_orient tests/test_orient.c src/orient.c)
    target_include_directories(test_orient PRIVATE src)
    add_test(NAME orient COMMAND test_orient)

    add_executable(test_carousel3d tests/test_carousel3d.c src/carousel3d.c)
    target_include_directories(test_carousel3d PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(test_carousel3d PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(test_carousel3d PRIVATE m)
    add_test(NAME carousel3d COMMAND test_carousel3d)

    add_executable(test_fbdev tests/test_fbdev.c)
    target_include_directories(test_fbdev PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(test_fbdev PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(test_fbdev PRIVATE PkgConfig::X11)
    add_test(NAME fbdev COMMAND test_fbdev)

    add_executable(test_xhandoff tests/test_xhandoff.c src/xhandoff.c)
    target_include_directories(test_xhandoff PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(test_xhandoff PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(test_xhandoff PRIVATE
        PkgConfig::X11 PkgConfig::XCB PkgConfig::XCB_XTEST)
    add_test(NAME xhandoff COMMAND test_xhandoff)
    set_tests_properties(xhandoff PROPERTIES SKIP_RETURN_CODE 77)
endif()
