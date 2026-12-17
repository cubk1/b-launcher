cmake_minimum_required(VERSION 3.25)
project(b-launcher VERSION 0.7.0 LANGUAGES C CXX)
if (APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    set(CMAKE_OBJCXX_EXTENSIONS OFF)
endif ()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(BLB_WIN_ARM64 OFF)
set(BLB_WIN_X64 OFF)
if (WIN32)
    set(BLB_WIN_ARCH "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
    if (NOT BLB_WIN_ARCH)
        set(BLB_WIN_ARCH "${CMAKE_GENERATOR_PLATFORM}")
    endif ()
    if (NOT BLB_WIN_ARCH)
        set(BLB_WIN_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
    endif ()
    if (BLB_WIN_ARCH MATCHES "^(ARM64|arm64|aarch64)$")
        set(BLB_WIN_ARM64 ON)
    elseif (BLB_WIN_ARCH MATCHES "^(x64|AMD64|x86_64)$")
        set(BLB_WIN_X64 ON)
    endif ()
endif ()
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif ()

option(BLB_LTO "Enable link-time optimization (/GL + /LTCG on MSVC, -flto on Linux)" ON)

if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    string(REGEX REPLACE "(^| )/GR($| )" " " CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    if (BLB_LTO)
        set(BLB_MSVC_GL " /GL")
        set(BLB_MSVC_LTCG " /LTCG")
    else ()
        set(BLB_MSVC_GL "")
        set(BLB_MSVC_LTCG "")
    endif ()
    set(CMAKE_C_FLAGS_RELEASE "/O1 /Ob1 /Gy /Gw${BLB_MSVC_GL} /DNDEBUG")
    set(CMAKE_C_FLAGS_MINSIZEREL "/O1 /Ob1 /Gy /Gw${BLB_MSVC_GL} /DNDEBUG")
    set(CMAKE_CXX_FLAGS_RELEASE "/O1 /Ob1 /Gy /Gw${BLB_MSVC_GL} /Zc:inline /Zc:throwingNew /DNDEBUG")
    set(CMAKE_CXX_FLAGS_MINSIZEREL "/O1 /Ob1 /Gy /Gw${BLB_MSVC_GL} /Zc:inline /Zc:throwingNew /DNDEBUG")
    foreach (kind EXE SHARED MODULE)
        set(CMAKE_${kind}_LINKER_FLAGS_RELEASE "/INCREMENTAL:NO${BLB_MSVC_LTCG} /OPT:REF /OPT:ICF=10")
        set(CMAKE_${kind}_LINKER_FLAGS_MINSIZEREL "/INCREMENTAL:NO${BLB_MSVC_LTCG} /OPT:REF /OPT:ICF=10")
    endforeach ()
    if (BLB_LTO)
        set(CMAKE_STATIC_LINKER_FLAGS_RELEASE "/LTCG")
        set(CMAKE_STATIC_LINKER_FLAGS_MINSIZEREL "/LTCG")
    else ()
        set(CMAKE_STATIC_LINKER_FLAGS_RELEASE "")
        set(CMAKE_STATIC_LINKER_FLAGS_MINSIZEREL "")
    endif ()
else ()
    if (APPLE)
        set(BLB_SIZE_FLAGS "-Os -ffunction-sections -fdata-sections -DNDEBUG")
        set(BLB_DEAD_STRIP "-Wl,-dead_strip -s")
    else ()
        set(BLB_SIZE_FLAGS "-Os -ffunction-sections -fdata-sections -DNDEBUG")
        set(BLB_DEAD_STRIP "-Wl,--gc-sections -s")
        if (BLB_LTO)
            set(BLB_SIZE_FLAGS "${BLB_SIZE_FLAGS} -flto")
            set(BLB_DEAD_STRIP "-flto ${BLB_DEAD_STRIP}")
            # ar without the GCC LTO plugin (as in Nix binutils) writes no symbol index for LTO objects.
            if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_AR AND CMAKE_CXX_COMPILER_RANLIB)
                set(CMAKE_AR ${CMAKE_CXX_COMPILER_AR})
                set(CMAKE_RANLIB ${CMAKE_CXX_COMPILER_RANLIB})
                string(REPLACE "-flto" "-flto=auto" BLB_DEAD_STRIP ${BLB_DEAD_STRIP})
            endif ()
        endif ()
    endif ()
    foreach (language C CXX OBJC OBJCXX)
        set(CMAKE_${language}_FLAGS_RELEASE ${BLB_SIZE_FLAGS})
        set(CMAKE_${language}_FLAGS_MINSIZEREL ${BLB_SIZE_FLAGS})
    endforeach ()
    foreach (kind EXE SHARED MODULE)
        set(CMAKE_${kind}_LINKER_FLAGS_RELEASE ${BLB_DEAD_STRIP})
        set(CMAKE_${kind}_LINKER_FLAGS_MINSIZEREL ${BLB_DEAD_STRIP})
    endforeach ()
endif ()

function(blb_disable_rtti target)
    if (MSVC)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/GR->)
        target_compile_definitions(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:_HAS_STATIC_RTTI=0>)
    else ()
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-fno-rtti>)
    endif ()
endfunction()

# Distribution packages (e.g. nixpkgs) turn this on to link the shared libraries of the system.
# The Nix dev shell sets the BLB_SYSTEM_LIBS environment variable to ON.
if (DEFINED ENV{BLB_SYSTEM_LIBS})
    set(BLB_SYSTEM_LIBS_DEFAULT $ENV{BLB_SYSTEM_LIBS})
else ()
    set(BLB_SYSTEM_LIBS_DEFAULT OFF)
endif ()
option(BLB_SYSTEM_LIBS "Use system zlib, curl, minizip-ng, reproc, nlohmann_json, SDL3, FreeType and fontconfig"
        ${BLB_SYSTEM_LIBS_DEFAULT})
# Package managers update the launcher themselves, so they turn this off.
option(BLB_UPDATE_CHECK "Check for new launcher versions" ON)
# The 关于 page shows the short git hash. A build without .git (e.g. Nix) gives it here.
set(BLB_GIT_COMMIT "" CACHE STRING "Short git hash for the 关于 page, when the source has no .git")
set(BLB_DISCORD_CLIENT_ID "" CACHE STRING "Override the default Discord application ID for Rich Presence")
if (NOT BLB_DISCORD_CLIENT_ID STREQUAL "")
    set(BLB_DISCORD_DEFINITION B_LAUNCHER_DISCORD_CLIENT_ID="${BLB_DISCORD_CLIENT_ID}")
endif ()
include(cmake/dependencies.cmake)
include(cmake/embed.cmake)

if (WIN32 AND NOT BLB_WIN_ARM64)
    find_program(UPX_EXECUTABLE upx)
endif ()
# Skip pre-compressing embedded fonts/sounds/locales with GZip when Windows MinSizeRel will
# pack the whole executable with UPX LZMA (avoids double-compression overhead).
set(BLB_COMPRESS_EMBEDDED ON)
if (WIN32 AND UPX_EXECUTABLE)
    if (CMAKE_BUILD_TYPE STREQUAL "MinSizeRel" OR CMAKE_CONFIGURATION_TYPES STREQUAL "MinSizeRel")
        set(BLB_COMPRESS_EMBEDDED OFF)
    endif ()
endif ()
if (BLB_COMPRESS_EMBEDDED)
    set(BLB_EMBED_COMPRESS_ARG COMPRESS)
    set(BLB_FONT_COMPRESS_ARG "")
else ()
    set(BLB_EMBED_COMPRESS_ARG "")
    set(BLB_FONT_COMPRESS_ARG "--no-compress")
endif ()

find_program(PYTHON_ON_PATH NAMES python python3)
find_package(Python3 COMPONENTS Interpreter QUIET)
set(LOCALE_PYTHON "")
set(FONT_PYTHON "")
foreach (candidate IN ITEMS "${PYTHON_ON_PATH}" "${Python3_EXECUTABLE}")
    if (candidate AND NOT LOCALE_PYTHON)
        execute_process(COMMAND ${candidate} -c "import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)"
                RESULT_VARIABLE PYTHON_VERSION_BAD OUTPUT_QUIET ERROR_QUIET)
        if (PYTHON_VERSION_BAD EQUAL 0)
            set(LOCALE_PYTHON ${candidate})
        endif ()
    endif ()
    if (candidate AND NOT FONT_PYTHON)
        execute_process(COMMAND ${candidate} -c "import fontTools" RESULT_VARIABLE FONTTOOLS_MISSING OUTPUT_QUIET ERROR_QUIET)
        if (FONTTOOLS_MISSING EQUAL 0)
            set(FONT_PYTHON ${candidate})
        endif ()
    endif ()
endforeach ()

set(GENERATED_LOCALES ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedLocales.cpp)
set(CORE_GENERATED_LOCALES ${GENERATED_LOCALES})
if (LOCALE_PYTHON)
    set(GENERATED_LOCALES_STAMP ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedLocales.stamp)
    file(GLOB LOCALE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/locales/*.json)
    add_custom_command(OUTPUT ${GENERATED_LOCALES_STAMP}
            BYPRODUCTS ${GENERATED_LOCALES}
            COMMAND ${LOCALE_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_locales.py
                    ${GENERATED_LOCALES} ${GENERATED_LOCALES_STAMP} ${BLB_FONT_COMPRESS_ARG}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_locales.py ${LOCALE_SOURCES}
            COMMENT "Packing embedded locale catalogs"
            VERBATIM)
    list(APPEND CORE_GENERATED_LOCALES ${GENERATED_LOCALES_STAMP})
else ()
    embed_tree(${BLB_EMBED_COMPRESS_ARG} OUTPUT ${GENERATED_LOCALES}
            HEADER core/base/EmbeddedLocales.h NAMESPACE EmbeddedLocales ROOT assets/locales)
endif ()

file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp)
if (WIN32)
    list(FILTER CORE_SOURCES EXCLUDE REGEX "/src/core/base/fs_posix\\.cpp$")
else ()
    list(FILTER CORE_SOURCES EXCLUDE REGEX "/src/core/base/fs_win\\.cpp$")
endif ()
add_library(core STATIC ${CORE_SOURCES} ${CORE_GENERATED_LOCALES})
if (LOCALE_PYTHON)
    target_compile_definitions(core PRIVATE BLB_PACKED_LOCALES=1)
endif ()
blb_disable_rtti(core)
target_include_directories(core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(core PUBLIC ${BLB_CURL_TARGET} ${BLB_MINIZIP_TARGET} ZLIB::ZLIB reproc nlohmann_json::nlohmann_json)
if (WIN32)
    target_compile_definitions(core PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00)
    target_link_libraries(core PUBLIC ws2_32 dnsapi)
else ()
    target_link_libraries(core PUBLIC resolv)
    if (APPLE)
        target_link_libraries(core PUBLIC "-framework CoreFoundation")
    endif ()
endif ()
if (MSVC)
    target_compile_options(core PRIVATE /W4 /utf-8 /permissive- /Zc:__cplusplus $<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
    set_source_files_properties(
            src/core/base/hash.cpp
            src/core/base/sha1_x86.cpp
            PROPERTIES COMPILE_OPTIONS $<$<CONFIG:Release>:/O2>)
else ()
    target_compile_options(core PRIVATE -Wall -Wextra)
    set_source_files_properties(
            src/core/base/hash.cpp
            src/core/base/sha1_x86.cpp
            PROPERTIES COMPILE_OPTIONS $<$<CONFIG:Release>:-O2>)
endif ()
if (MSVC)
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus $<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif ()

if (BLB_SYSTEM_LIBS)
    find_package(Freetype REQUIRED)
    set(BLB_FREETYPE_TARGET Freetype::Freetype)
else ()
    set(FREETYPE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype)
    if (WIN32)
        set(FREETYPE_SYSTEM_SOURCES ${FREETYPE_DIR}/builds/windows/ftsystem.c ${FREETYPE_DIR}/builds/windows/ftdebug.c)
    else ()
        set(FREETYPE_SYSTEM_SOURCES ${FREETYPE_DIR}/src/base/ftsystem.c ${FREETYPE_DIR}/src/base/ftdebug.c
                ${FREETYPE_DIR}/src/cff/cff.c ${FREETYPE_DIR}/src/psaux/psaux.c ${FREETYPE_DIR}/src/pshinter/pshinter.c
                ${FREETYPE_DIR}/src/psnames/psnames.c)
    endif ()
    add_library(freetype STATIC
            ${FREETYPE_DIR}/src/base/ftbase.c
            ${FREETYPE_DIR}/src/base/ftbbox.c
            ${FREETYPE_DIR}/src/base/ftbitmap.c
            ${FREETYPE_DIR}/src/base/ftinit.c
            ${FREETYPE_DIR}/src/base/ftmm.c
            ${FREETYPE_DIR}/src/base/ftsynth.c
            ${FREETYPE_SYSTEM_SOURCES}
            ${FREETYPE_DIR}/src/autofit/autofit.c
            ${FREETYPE_DIR}/src/sfnt/sfnt.c
            ${FREETYPE_DIR}/src/smooth/smooth.c
            ${FREETYPE_DIR}/src/truetype/truetype.c)
    target_include_directories(freetype SYSTEM PUBLIC ${FREETYPE_DIR}/include)
    target_include_directories(freetype PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype-config)
    target_compile_definitions(freetype PUBLIC "FT_CONFIG_OPTIONS_H=<b-launcher-ftoption.h>")
    target_compile_definitions(freetype PRIVATE FT2_BUILD_LIBRARY FT_CONFIG_OPTION_SUBPIXEL_RENDERING
            "FT_CONFIG_MODULES_H=<b-launcher-ftmodule.h>" _CRT_NONSTDC_NO_WARNINGS)
    if (MSVC)
        target_compile_options(freetype PRIVATE /w)
    else ()
        target_compile_options(freetype PRIVATE -w)
    endif ()
    set(BLB_FREETYPE_TARGET freetype)
endif ()

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
set(IMGUI_RENDERER_SOURCES ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
if (WIN32)
    set(IMGUI_PLATFORM_SOURCES ${IMGUI_DIR}/backends/imgui_impl_win32.cpp)
    list(APPEND IMGUI_RENDERER_SOURCES ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
            ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp)
else ()
    set(IMGUI_PLATFORM_SOURCES ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp)
    if (APPLE)
        list(APPEND IMGUI_RENDERER_SOURCES ${IMGUI_DIR}/backends/imgui_impl_metal.mm)
        set_source_files_properties(${IMGUI_DIR}/backends/imgui_impl_metal.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    else ()
        list(APPEND IMGUI_RENDERER_SOURCES ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp)
    endif ()
endif ()
add_library(imgui STATIC
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/misc/freetype/imgui_freetype.cpp
        ${IMGUI_PLATFORM_SOURCES}
        ${IMGUI_RENDERER_SOURCES})
blb_disable_rtti(imgui)
target_include_directories(imgui SYSTEM PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
if (NOT APPLE)
    target_include_directories(imgui SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/vulkan/include)
    target_compile_definitions(imgui PUBLIC IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
endif ()
target_include_directories(imgui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS IMGUI_DISABLE_DEFAULT_FONT
        IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_FILE_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
        IMGUI_ENABLE_FREETYPE)
if (MSVC)
    target_compile_options(imgui PRIVATE /w)
else ()
    target_compile_options(imgui PRIVATE -w)
endif ()
target_link_libraries(imgui PUBLIC ${BLB_FREETYPE_TARGET})
if (NOT WIN32)
    target_link_libraries(imgui PUBLIC ${BLB_SDL3_TARGET})
endif ()

file(GLOB_RECURSE UI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/*.cpp)
list(FILTER UI_SOURCES EXCLUDE REGEX "/src/ui/imgui/screens/")
if (NOT WIN32)
    list(FILTER UI_SOURCES EXCLUDE REGEX "/src/ui/imgui/gfx/dx11/")
endif ()
if (APPLE)
    list(FILTER UI_SOURCES EXCLUDE REGEX "/src/ui/imgui/gfx/vk/")
    list(APPEND UI_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/gfx/metal/MetalBackend.mm)
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/gfx/metal/MetalBackend.mm
            PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif ()
set(GENERATED_FONTS ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedFonts.cpp)
if (FONT_PYTHON)
    set(GENERATED_FONTS_STAMP ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedFonts.stamp)
    file(GLOB_RECURSE ICON_SOURCES CONFIGURE_DEPENDS
            ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.h
            ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/*.h)
    add_custom_command(OUTPUT ${GENERATED_FONTS_STAMP}
            BYPRODUCTS ${GENERATED_FONTS}
            COMMAND ${FONT_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.py ${GENERATED_FONTS} ${GENERATED_FONTS_STAMP} ${BLB_FONT_COMPRESS_ARG}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.py ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/SSTRg.TTF
                    ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/fa-solid-900.ttf ${ICON_SOURCES}
            COMMENT "Cutting the built-in fonts down to what is used"
            VERBATIM)
    list(APPEND UI_SOURCES ${GENERATED_FONTS} ${GENERATED_FONTS_STAMP})
else ()
    if (BLB_COMPRESS_EMBEDDED)
        message(STATUS "No Python with fontTools (pip install fonttools): the built-in fonts are gzip-compressed without subsetting")
    else ()
        message(STATUS "No Python with fontTools (pip install fonttools): the built-in fonts are compiled in whole")
    endif ()
    embed_files(${BLB_EMBED_COMPRESS_ARG} OUTPUT ${GENERATED_FONTS} HEADER EmbeddedFonts.h NAMESPACE EmbeddedFonts FILES
            textFont assets/fonts/SSTRg.TTF
            iconFont assets/fonts/fa-solid-900.ttf)
    list(APPEND UI_SOURCES ${GENERATED_FONTS})
endif ()
add_library(ui STATIC ${UI_SOURCES})
blb_disable_rtti(ui)
target_include_directories(ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/fonts)
target_include_directories(ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(ui SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
target_link_libraries(ui PUBLIC imgui)
target_link_libraries(ui PRIVATE core ZLIB::ZLIB)
if (MSVC)
    target_compile_options(ui PRIVATE /W4)
else ()
    target_compile_options(ui PRIVATE -Wall -Wextra)
endif ()
if (WIN32)
    target_compile_definitions(ui PRIVATE BLB_HAS_D3D11 BLB_HAS_VULKAN)
    target_link_libraries(ui PUBLIC opengl32 shell32 ole32)
else ()
    target_link_libraries(ui PUBLIC ${BLB_SDL3_TARGET})
    if (NOT APPLE)
        target_compile_definitions(ui PRIVATE BLB_HAS_VULKAN)
    endif ()
    if (BLB_SYSTEM_LIBS AND NOT APPLE)
        # Other builds open fontconfig with dlopen in UiFont.cpp.
        find_package(Fontconfig REQUIRED)
        target_link_libraries(ui PUBLIC Fontconfig::Fontconfig)
        target_compile_definitions(ui PRIVATE BLB_FONTCONFIG_LINKED)
    endif ()
    if (APPLE)
        target_compile_definitions(ui PRIVATE BLB_HAS_METAL)
        target_link_libraries(ui PUBLIC "-framework CoreText" "-framework CoreFoundation"
                "-framework Metal" "-framework QuartzCore")
    endif ()
endif ()

embed_files(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedIcons.cpp HEADER app/system/EmbeddedIcons.h NAMESPACE EmbeddedIcons FILES
        logoSvg assets/images/logo.svg
        geminiSvg assets/images/gemini.svg
        forge assets/images/forge.png
        vanilla assets/images/vanilla.png
        neoforge assets/images/neoforge.png
        cleanroom assets/images/cleanroom.png
        fabric assets/images/fabric.png
        quilt assets/images/quilt.png
        optifine assets/images/optifine.png
        legacyFabric assets/images/legacy-fabric.png
        liteloader assets/images/liteloader.png
        iris assets/images/iris.png
        canvas assets/images/canvas.png
        hmcl assets/images/hmcl.png
        pcl assets/images/pcl.png
        prism assets/images/prism.png
        microsoft assets/images/microsoft.png
        littleskin assets/images/littleskin.png
        defaultSkin assets/images/default-skin.png
        backgroundSidebar assets/images/background-sidebar.jpg
        backgroundPanel assets/images/background-panel.jpg)
embed_files(${BLB_EMBED_COMPRESS_ARG} OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedSounds.cpp HEADER ui/imgui/screens/shell/EmbeddedSounds.h NAMESPACE EmbeddedSounds FILES
        press assets/sounds/press.wav
        tick assets/sounds/tick.wav
        release assets/sounds/release.wav
        page assets/sounds/page.wav
        pulse assets/sounds/pulse.wav)

set(GENERATED_AGENT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedAgent.cpp)
set(APP_GENERATED_AGENT ${GENERATED_AGENT})
if (LOCALE_PYTHON)
    set(GENERATED_AGENT_STAMP ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedAgent.stamp)
    add_custom_command(OUTPUT ${GENERATED_AGENT_STAMP}
            BYPRODUCTS ${GENERATED_AGENT}
            COMMAND ${LOCALE_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_agent.py
                    ${GENERATED_AGENT} ${GENERATED_AGENT_STAMP} ${BLB_FONT_COMPRESS_ARG}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_agent.py
                    ${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher-agent.jar
            COMMENT "Repacking embedded launcher agent"
            VERBATIM)
    list(APPEND APP_GENERATED_AGENT ${GENERATED_AGENT_STAMP})
else ()
    embed_files(${BLB_EMBED_COMPRESS_ARG} OUTPUT ${GENERATED_AGENT}
            HEADER app/launch/EmbeddedAgent.h NAMESPACE EmbeddedAgent FILES
            launcherAgent assets/launcher-agent.jar)
endif ()

embed_tree(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedThemes.cpp HEADER ui/imgui/screens/theme/EmbeddedThemes.h
        NAMESPACE EmbeddedThemes ROOT assets/themes)

add_library(qrcodegen STATIC third_party/qrcodegen/qrcodegen.c)
target_include_directories(qrcodegen SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/qrcodegen)
if (MSVC)
    target_compile_options(qrcodegen PRIVATE /w)
else ()
    target_compile_options(qrcodegen PRIVATE -w)
endif ()

add_library(duktape STATIC third_party/duktape/duktape.c)
target_include_directories(duktape SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/duktape)
if (MSVC)
    target_compile_options(duktape PRIVATE /w)
else ()
    target_compile_options(duktape PRIVATE -w)
endif ()

if (WIN32)
    embed_files(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedSkins.cpp HEADER ui/exui/EmbeddedSkins.h NAMESPACE EmbeddedSkins FILES
            mainBackground assets/exui/main_background.jpg
            dialogBackground assets/exui/dialog_background.jpg
            msgBoxBorder assets/exui/msgbox_border.png
            msgBoxSkin assets/exui/msgbox_skin.png
            frameAtlas assets/exui/frame_atlas.png
            comboButtonNormal assets/exui/combo_button_normal.png
            comboButtonHover assets/exui/combo_button_hover.png
            radioSprites assets/exui/radio_sprites.png
            checkSprites assets/exui/check_sprites.png
            menuCheckmark assets/exui/menu_checkmark.png)
    file(GLOB_RECURSE EXUI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/exui/*.cpp)
    list(FILTER EXUI_SOURCES EXCLUDE REGEX "/src/ui/exui/(gallery|windows)/")
    add_library(exui STATIC ${EXUI_SOURCES} ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedSkins.cpp)
    blb_disable_rtti(exui)
    target_include_directories(exui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(exui PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
    target_link_libraries(exui PUBLIC gdiplus msimg32 dwmapi uxtheme shcore imm32 ole32 d2d1 dwrite)
    target_link_libraries(exui PRIVATE core)
    if (MSVC)
        target_compile_options(exui PRIVATE /W4)
    endif ()
    option(BLB_EXUI_GALLERY "Build exui_gallery, which renders the EXUI widgets and windows to PNG files" OFF)
    if (BLB_EXUI_GALLERY)
        add_executable(exui_gallery src/ui/exui/gallery/Gallery.cpp)
        blb_disable_rtti(exui_gallery)
        target_compile_definitions(exui_gallery PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
        target_link_libraries(exui_gallery PRIVATE exui)
        if (MSVC)
            target_compile_options(exui_gallery PRIVATE /W4)
        endif ()
    endif ()
endif ()

file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/screens/*.cpp)
if (WIN32)
    file(GLOB_RECURSE EXUI_WINDOW_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/exui/windows/*.cpp)
    list(APPEND APP_SOURCES ${EXUI_WINDOW_SOURCES})
    list(SORT APP_SOURCES)
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/system/(Platform(Posix|Linux|Mac)|FolderWatch(Linux|Mac)|DiskScanPosix|SystemColorsLinux)\\.cpp$")
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/ui/imgui/screens/shell/(SdlWindow|ImGuiAppSdl)\\.cpp$")
    set(APP_RESOURCES src/app.rc)
else ()
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/system/(PclThemes|PlatformWindows|FolderWatch|DiskScan|SystemColorsWindows)\\.cpp$")
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/ui/imgui/screens/shell/(BorderlessWindow|ResizeSurface|WindowShadow|ImGuiApp|TrayPanel)\\.cpp$")
    if (APPLE)
        list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/system/(PlatformLinux|FolderWatchLinux|SystemColorsLinux)\\.cpp$")
        list(APPEND APP_SOURCES src/app/system/TrashMac.mm src/app/system/SystemColorsMac.mm
                src/ui/imgui/screens/shell/SdlScrollMac.mm)
    else ()
        list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/system/(PlatformMac|FolderWatchMac)\\.cpp$")
    endif ()
    set(APP_RESOURCES "")
endif ()
add_executable(b-launcher WIN32 src/main.cpp ${APP_SOURCES} ${APP_RESOURCES}
        ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedIcons.cpp ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedSounds.cpp
        ${APP_GENERATED_AGENT} ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedThemes.cpp)
blb_disable_rtti(b-launcher)
target_include_directories(b-launcher PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(b-launcher SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nanosvg)
target_compile_definitions(b-launcher PRIVATE B_LAUNCHER_VERSION="${PROJECT_VERSION}" ${BLB_DISCORD_DEFINITION})
if (MSVC)
    target_compile_options(b-launcher PRIVATE /W4)
else ()
    target_compile_options(b-launcher PRIVATE -Wall -Wextra)
endif ()
# Every build writes generated/GitCommit.h again, but only when the hash changes.
find_package(Git QUIET)
add_custom_target(git_commit
        COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -DGIT=${GIT_EXECUTABLE}
                -DCOMMIT=${BLB_GIT_COMMIT} -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/GitCommit.h
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/git_commit.cmake
        BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/generated/GitCommit.h
        VERBATIM)
add_dependencies(b-launcher git_commit)
target_link_libraries(b-launcher PRIVATE duktape qrcodegen)
target_include_directories(b-launcher PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
if (NOT BLB_UPDATE_CHECK)
    target_compile_definitions(b-launcher PRIVATE BLB_NO_UPDATE_CHECK)
endif ()
if (WIN32)
    target_link_libraries(b-launcher PRIVATE ui exui imgui core nlohmann_json::nlohmann_json opengl32 dwmapi shell32 ole32 crypt32 bcrypt ws2_32)
else ()
    target_link_libraries(b-launcher PRIVATE ui imgui core nlohmann_json::nlohmann_json ZLIB::ZLIB)
    if (APPLE)
        target_link_libraries(b-launcher PRIVATE "-framework CoreServices" "-framework Foundation" "-framework AppKit")
    endif ()
endif ()
set(ZEROTIER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libzt)
if (WIN32)
    target_link_libraries(b-launcher PRIVATE iphlpapi)
    if (BLB_WIN_X64 AND EXISTS ${ZEROTIER_DIR}/zt.lib AND EXISTS ${ZEROTIER_DIR}/ZeroTierSockets.h)
        target_include_directories(b-launcher SYSTEM PRIVATE ${ZEROTIER_DIR})
        target_link_libraries(b-launcher PRIVATE ${ZEROTIER_DIR}/zt.lib shlwapi advapi32)
        target_compile_definitions(b-launcher PRIVATE BLB_ZEROTIER)
    elseif (TARGET zt-static)
        target_include_directories(b-launcher SYSTEM PRIVATE ${libzt_SOURCE_DIR}/include)
        target_link_libraries(b-launcher PRIVATE zt-static shlwapi advapi32)
        target_compile_definitions(b-launcher PRIVATE BLB_ZEROTIER)
    else ()
        message(STATUS "No ZeroTier library in ${ZEROTIER_DIR}: multiplayer is left out")
    endif ()
elseif (TARGET zt-static)
    target_include_directories(b-launcher SYSTEM PRIVATE ${libzt_SOURCE_DIR}/include)
    target_link_libraries(b-launcher PRIVATE zt-static)
    target_compile_definitions(b-launcher PRIVATE BLB_ZEROTIER)
endif ()
if (MSVC)
    set_target_properties(b-launcher PROPERTIES LINK_FLAGS "/ENTRY:mainCRTStartup")
    # Delay-load EXUI / OpenGL / network-helper DLLs so default ImGui/D3D11 launches do not
    # pull unused GDI+/Direct2D/DirectWrite/OpenGL images into process working set at startup.
    target_link_libraries(b-launcher PRIVATE delayimp)
    target_link_options(b-launcher PRIVATE
            /IGNORE:4199
            /DELAYLOAD:gdiplus.dll
            /DELAYLOAD:d2d1.dll
            /DELAYLOAD:dwrite.dll
            /DELAYLOAD:opengl32.dll
            /DELAYLOAD:msimg32.dll
            /DELAYLOAD:uxtheme.dll
            /DELAYLOAD:iphlpapi.dll
            /DELAYLOAD:dnsapi.dll)
endif ()
if (APPLE)
    # The app bundle that Finder and Launchpad run, in <prefix>/Applications. The CI packages the
    # cross-built binary with the same script.
    install(CODE "
        execute_process(
            COMMAND sh \"${CMAKE_CURRENT_SOURCE_DIR}/cmake/package/macos-app.sh\"
                    \"$<TARGET_FILE:b-launcher>\" \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/Applications\"
                    \"${PROJECT_VERSION}\"
            COMMAND_ERROR_IS_FATAL ANY)")
endif ()
if (UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS b-launcher RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES assets/b-launcher.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES assets/images/logo.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME b-launcher.svg)
endif ()
if (WIN32 AND NOT BLB_WIN_ARM64)
    add_custom_command(TARGET b-launcher POST_BUILD
            COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -DUPX=${UPX_EXECUTABLE} -DFILE=$<TARGET_FILE:b-launcher>
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/upx.cmake
            VERBATIM)
endif ()

option(BLB_BUILD_TESTS "Build unit tests (ctest)" OFF)
if (BLB_BUILD_TESTS)
    enable_testing()
    add_executable(test_placeholders tests/test_placeholders.cpp src/app/launch/PlaceholdersExpand.cpp)
    blb_disable_rtti(test_placeholders)
    target_include_directories(test_placeholders PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_placeholders PRIVATE core)
    if (MSVC)
        target_compile_options(test_placeholders PRIVATE /W4)
    else ()
        target_compile_options(test_placeholders PRIVATE -Wall -Wextra)
    endif ()
    add_test(NAME placeholders COMMAND test_placeholders)

    add_executable(test_zip tests/test_zip.cpp)
    blb_disable_rtti(test_zip)
    target_include_directories(test_zip PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_zip PRIVATE core)
    if (MSVC)
        target_compile_options(test_zip PRIVATE /W4)
    else ()
        target_compile_options(test_zip PRIVATE -Wall -Wextra)
    endif ()
    add_test(NAME zip COMMAND test_zip)

    add_executable(test_discord_rpc tests/test_discord_rpc.cpp src/app/launch/DiscordRpc.cpp)
    blb_disable_rtti(test_discord_rpc)
    target_include_directories(test_discord_rpc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(test_discord_rpc PRIVATE ${BLB_DISCORD_DEFINITION})
    target_link_libraries(test_discord_rpc PRIVATE core)
    if (MSVC)
        target_compile_options(test_discord_rpc PRIVATE /W4)
    else ()
        target_compile_options(test_discord_rpc PRIVATE -Wall -Wextra)
    endif ()
    add_test(NAME discord_rpc COMMAND test_discord_rpc)

    add_executable(test_gfx tests/test_gfx.cpp src/ui/imgui/gfx/GfxSelection.cpp)
    blb_disable_rtti(test_gfx)
    target_include_directories(test_gfx PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_gfx PRIVATE core)
    if (MSVC)
        target_compile_options(test_gfx PRIVATE /W4)
    else ()
        target_compile_options(test_gfx PRIVATE -Wall -Wextra)
    endif ()
    add_test(NAME gfx COMMAND test_gfx)

    add_executable(test_thread_pool tests/test_thread_pool.cpp)
    blb_disable_rtti(test_thread_pool)
    target_include_directories(test_thread_pool PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_thread_pool PRIVATE core)
    if (MSVC)
        target_compile_options(test_thread_pool PRIVATE /W4)
    else ()
        target_compile_options(test_thread_pool PRIVATE -Wall -Wextra)
    endif ()
    add_test(NAME thread_pool COMMAND test_thread_pool)
endif ()
