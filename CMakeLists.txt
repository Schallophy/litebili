cmake_minimum_required(VERSION 3.24)
project(litebili VERSION 0.1.1 LANGUAGES CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")

if(NOT APPLE)
    message(FATAL_ERROR "litebili targets macOS. The window and renderer use Cocoa + Metal.")
endif()

find_package(Threads REQUIRED)
find_package(CURL REQUIRED)
find_package(Freetype REQUIRED)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
set(QRCODEGEN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/qrcodegen)
set(JSON_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/json)

# -----------------------------------------------------------------------------
# Core library: batch state machine, Bilibili API, storage, image loading.
# Kept UI-free so tests run without creating a window.
# -----------------------------------------------------------------------------

add_library(litebili_core STATIC
    src/batch_feed.cpp
    src/format.cpp
    src/http.cpp
    src/bilibili.cpp
    src/storage.cpp
    src/control.cpp
    src/appearance_prefs.cpp
    src/accessibility.cpp
    src/font_catalog.cpp
    src/font_prefs.cpp
    src/image_loader.cpp
    src/image_decode_mac.mm
)
target_include_directories(litebili_core PUBLIC src)
target_include_directories(litebili_core PRIVATE ${JSON_DIR})
target_compile_options(litebili_core PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter)
target_link_libraries(litebili_core PUBLIC CURL::libcurl Threads::Threads Freetype::Freetype)
target_link_libraries(litebili_core PUBLIC
    "-framework Foundation"
    "-framework ImageIO"
    "-framework CoreGraphics"
    "-framework CoreFoundation"
)
set_source_files_properties(src/image_decode_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# -----------------------------------------------------------------------------
# Dear ImGui: native AppKit platform backend + Metal renderer
# -----------------------------------------------------------------------------

add_library(litebili_imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_osx.mm
    ${IMGUI_DIR}/backends/imgui_impl_metal.mm
    ${IMGUI_DIR}/misc/freetype/imgui_freetype.cpp
)
target_include_directories(litebili_imgui PUBLIC
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${IMGUI_DIR}/misc/freetype
)
target_compile_definitions(litebili_imgui PUBLIC IMGUI_ENABLE_FREETYPE)
target_compile_options(litebili_imgui PRIVATE -Wno-deprecated-declarations -Wno-arc-bridge-casts-disallowed-in-nonarc)
set_source_files_properties(${IMGUI_DIR}/backends/imgui_impl_osx.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(litebili_imgui PUBLIC Freetype::Freetype "-framework Cocoa" "-framework Metal" "-framework MetalKit" "-framework QuartzCore" "-framework GameController")

# -----------------------------------------------------------------------------
# litebili_ui: reusable design system (tokens + components), no app controller.
# -----------------------------------------------------------------------------

add_library(litebili_ui STATIC
    src/ui_kit.cpp
    src/ui_kit_components.cpp
    src/theme.cpp
    src/tooltip.cpp
)
target_include_directories(litebili_ui PUBLIC src)
target_compile_options(litebili_ui PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(litebili_ui PUBLIC litebili_imgui litebili_core)

# -----------------------------------------------------------------------------
# App
# -----------------------------------------------------------------------------

# Debug overlays (hit regions etc.) are opt-in at runtime via --debug and are never
# compiled into Release / MinSizeRel builds.
if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
    set(LITEBILI_DEBUG_UI_ENABLED OFF)
else()
    option(LITEBILI_ENABLE_DEBUG_UI "Compile runtime --debug overlays into non-release builds" ON)
    set(LITEBILI_DEBUG_UI_ENABLED ${LITEBILI_ENABLE_DEBUG_UI})
endif()

configure_file(cmake/Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)

add_executable(litebili MACOSX_BUNDLE
    src/main.mm
    src/headless.mm
    src/app.cpp
    src/app_feed.cpp
    src/app_auth.cpp
    src/app_fonts.cpp
    src/app_playback.cpp
    src/app_ui_chrome.cpp
    src/app_ui_home.cpp
    src/app_ui_playback.cpp
    src/app_ui_login.cpp
    src/app_ui_fonts.cpp
    src/app_ui_settings.cpp
    src/media_player.mm
    src/texture_cache.mm
    src/platform_mac.mm
    ${QRCODEGEN_DIR}/qrcodegen.cpp
)
target_include_directories(litebili PRIVATE
    src
    ${QRCODEGEN_DIR}
    ${JSON_DIR}
)
target_compile_options(litebili PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(litebili PRIVATE
    litebili_ui
    litebili_core
    litebili_imgui
    "-framework Cocoa"
    "-framework Metal"
    "-framework MetalKit"
    "-framework QuartzCore"
    "-framework CoreText"
    "-framework UniformTypeIdentifiers"
    "-framework AVFoundation"
    "-framework CoreMedia"
)
foreach(source IN ITEMS src/main.mm src/headless.mm src/media_player.mm src/texture_cache.mm src/platform_mac.mm)
    set_source_files_properties(${source} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endforeach()

if(LITEBILI_DEBUG_UI_ENABLED)
    target_sources(litebili PRIVATE src/debug_overlay.cpp)
    target_compile_definitions(litebili PRIVATE LITEBILI_DEBUG_MODE=1)
    message(STATUS "LiteBili debug overlays: enabled (runtime --debug)")
else()
    message(STATUS "LiteBili debug overlays: excluded from this build")
endif()

set_target_properties(litebili PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist
    MACOSX_BUNDLE_BUNDLE_NAME "LiteBili"
    MACOSX_BUNDLE_GUI_IDENTIFIER "dev.litebili.mac"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""
)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/AppIcon.icns)
    set_source_files_properties(assets/AppIcon.icns PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
    target_sources(litebili PRIVATE assets/AppIcon.icns)
endif()

# macOS 26+ 的 Icon Composer 资源；旧系统继续使用 AppIcon.icns。
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/Assets.car)
    set_source_files_properties(assets/Assets.car PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
    target_sources(litebili PRIVATE assets/Assets.car)
endif()

# 侧栏透明品牌图形随应用包分发。
set(BRAND_MARK_RESOURCES
    assets/BrandMark.png
    assets/BrandMark-OnLight.png
)
set_source_files_properties(${BRAND_MARK_RESOURCES} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
target_sources(litebili PRIVATE ${BRAND_MARK_RESOURCES})

# Lucide 图标字体随应用包分发；许可证一并放入 Resources。
set(LUCIDE_FONT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/lucide)
set(LUCIDE_RESOURCES
    ${LUCIDE_FONT_DIR}/lucide.woff2
    ${LUCIDE_FONT_DIR}/LICENSE
)
set_source_files_properties(${LUCIDE_RESOURCES} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
target_sources(litebili PRIVATE ${LUCIDE_RESOURCES})

# -----------------------------------------------------------------------------
# Tests
# -----------------------------------------------------------------------------

include(CTest)
if(BUILD_TESTING)
    add_executable(litebili_tests tests/test_core.cpp)
    target_link_libraries(litebili_tests PRIVATE litebili_core)
    target_compile_options(litebili_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME litebili_core_tests COMMAND litebili_tests)
endif()
