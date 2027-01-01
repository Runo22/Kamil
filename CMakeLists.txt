cmake_minimum_required(VERSION 3.25)

include(cmake/version.cmake)  # KAMIL_VERSION_* from the nearest "vX.Y.Z" git tag

project(Kamil VERSION ${KAMIL_VERSION_MAJOR}.${KAMIL_VERSION_MINOR}.${KAMIL_VERSION_PATCH}.${KAMIL_VERSION_BUILD} DESCRIPTION "Offline developer launcher for Windows" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static CRT: Kamil.exe runs on machines without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Version and commit for the exe (kamil_version.h): rewritten only when they change.
configure_file(cmake/kamil_version.h.in ${CMAKE_BINARY_DIR}/generated/kamil_version.h @ONLY)
message(STATUS "Kamil version: ${KAMIL_VERSION_STRING} (${KAMIL_COMMIT})")

option(KAMIL_BUILD_TESTS "Build the platform independent unit tests" ON)

if(MSVC)
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor /EHsc /MP)
    set(KAMIL_WARNINGS /W4)
else()
    set(KAMIL_WARNINGS -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------------------------
# rapidyaml (vendored single header, compiled once)

add_library(kamil_ryml STATIC src/core/ryml_impl.cpp)
target_include_directories(kamil_ryml SYSTEM PUBLIC third_party/rapidyaml)
if(MINGW)
    # fast_float (inside the rapidyaml header) calls _umul128 on _WIN64 without declaring it.
    target_compile_options(kamil_ryml PUBLIC -include intrin.h)
endif()

# ---------------------------------------------------------------------------------------------
# Core: platform independent, unit tested

add_library(kamil_core STATIC
    src/core/bookmarks.cpp
    src/core/calc.cpp
    src/core/cmake.cpp
    src/core/conan.cpp
    src/core/console_buffer.cpp
    src/core/copy_gesture.cpp
    src/core/devices.cpp
    src/core/disk_search.cpp
    src/core/environment.cpp
    src/core/error_code.cpp
    src/core/file_index.cpp
    src/core/fuzzy.cpp
    src/core/git.cpp
    src/core/help.cpp
    src/core/hotkey.cpp
    src/core/i18n.cpp
    src/core/ignore.cpp
    src/core/ip_setup.cpp
    src/core/lan.cpp
    src/core/log.cpp
    src/core/line_edit.cpp
    src/core/notes.cpp
    src/core/path_input.cpp
    src/core/pixels.cpp
    src/core/processes.cpp
    src/core/programs.cpp
    src/core/project_state.cpp
    src/core/ryml_support.cpp
    src/core/search.cpp
    src/core/svg_path.cpp
    src/core/settings.cpp
    src/core/settings_schema.cpp
    src/core/settings_writer.cpp
    src/core/smbios.cpp
    src/core/spell.cpp
    src/core/text.cpp
    src/core/text_search.cpp
    src/core/units.cpp
    src/core/usage.cpp
    src/core/version.cpp
    src/core/when.cpp
    src/core/workspaces.cpp
    src/core/remote.cpp
)
target_include_directories(kamil_core PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(kamil_core PUBLIC kamil_ryml Threads::Threads)
target_compile_options(kamil_core PRIVATE ${KAMIL_WARNINGS})

# ---------------------------------------------------------------------------------------------
# Kamil.exe (Windows)

if(WIN32)
    enable_language(RC)
    add_executable(Kamil WIN32
        src/app/main.cpp
        src/app/app.cpp
        src/app/app_files.cpp
        src/app/app_preview.cpp
        src/app/app_usb.cpp
        src/app/app_git.cpp
        src/app/app_inside.cpp
        src/app/app_lan.cpp
        src/app/app_processes.cpp
        src/app/app_projects.cpp
        src/app/app_spell.cpp
        src/app/app_system.cpp
        src/app/app_diagnostics.cpp
        src/app/app_dialog.cpp
        src/app/app_disks.cpp
        src/app/app_install.cpp
        src/app/app_notes.cpp
        src/app/app_commands.cpp
        src/app/app_console.cpp
        src/app/app_workspaces.cpp
        src/app/app_remote.cpp
        src/app/app_settings.cpp
        src/app/paths.cpp
        src/platform/autostart.cpp
        src/platform/child_process.cpp
        src/platform/com_ports.cpp
        src/platform/crash.cpp
        src/platform/devices.cpp
        src/platform/disks.cpp
        src/platform/environment.cpp
        src/platform/file_dialog.cpp
        src/platform/file_watcher.cpp
        src/platform/icon_loader.cpp
        src/platform/install.cpp
        src/platform/key_hook.cpp
        src/platform/net_adapters.cpp
        src/platform/net_probe.cpp
        src/platform/lan_scan.cpp
        src/platform/pc_info.cpp
        src/platform/process.cpp
        src/platform/processes.cpp
        src/platform/shell.cpp
        src/platform/spell_checker.cpp
        src/platform/system_theme.cpp
        src/platform/tools.cpp
        src/platform/tree_watcher.cpp
        src/platform/usb_drives.cpp
        src/platform/tray.cpp
        src/platform/vs_bridge.cpp
        src/platform/window_focus.cpp
        src/providers/apps_provider.cpp
        src/providers/path_programs.cpp
        src/providers/repo_provider.cpp
        src/ui/console_window.cpp
        src/ui/fluent_geometry.cpp
        src/ui/spell_window.cpp
        src/ui/toast_window.cpp
        src/ui/launcher_window.cpp
        src/ui/note_art.cpp
        src/ui/notes_widget.cpp
        src/ui/launcher_notes.cpp
        src/ui/launcher_settings.cpp
        src/ui/renderer.cpp
        res/kamil.rc
    )
    target_link_libraries(Kamil PRIVATE kamil_core
        d2d1 dwrite d3d11 dxgi dcomp dwmapi windowscodecs
        setupapi shell32 shcore shlwapi ole32 oleaut32 taskschd uuid propsys comctl32 user32 gdi32 advapi32 credui userenv version iphlpapi ws2_32)
    target_include_directories(Kamil PRIVATE ${CMAKE_BINARY_DIR}/generated)  # kamil_version.h, also for kamil.rc
    target_compile_definitions(Kamil PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
        _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_compile_options(Kamil PRIVATE ${KAMIL_WARNINGS})
    set_target_properties(Kamil PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    if(MSVC)
        target_link_options(Kamil PRIVATE /MANIFEST:NO)  # res/kamil.manifest is embedded via kamil.rc
    elseif(MINGW)
        target_link_options(Kamil PRIVATE -static -municode)
    endif()

    # Tries parts of src/platform on a real Windows: only the workflow of tools/desktop builds it.
    add_executable(system_lab EXCLUDE_FROM_ALL tools/desktop/system_lab.cpp
        src/platform/com_ports.cpp src/platform/devices.cpp src/platform/disks.cpp src/platform/environment.cpp src/platform/lan_scan.cpp src/platform/net_adapters.cpp
        src/platform/pc_info.cpp src/platform/process.cpp src/platform/processes.cpp src/platform/shell.cpp)
    target_link_libraries(system_lab PRIVATE kamil_core dxgi dwmapi setupapi shell32 shcore ole32 oleaut32 uuid user32 gdi32 advapi32 userenv iphlpapi ws2_32)
    target_compile_definitions(system_lab PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    if(MINGW)
        target_link_options(system_lab PRIVATE -static -municode)
    endif()

    add_executable(dialog_lab EXCLUDE_FROM_ALL tools/desktop/dialog_lab.cpp src/platform/file_dialog.cpp)
    target_link_libraries(dialog_lab PRIVATE kamil_core comdlg32 shell32 shlwapi ole32 oleaut32 uuid user32)
    target_compile_definitions(dialog_lab PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    if(MINGW)
        target_link_options(dialog_lab PRIVATE -static -municode)
    endif()
endif()

# ---------------------------------------------------------------------------------------------
# Tests

if(KAMIL_BUILD_TESTS)
    enable_testing()
    add_executable(kamil_tests tests/test_main.cpp tests/test_bookmarks.cpp tests/test_calc.cpp tests/test_cmake.cpp tests/test_conan.cpp tests/test_console.cpp tests/test_copy_gesture.cpp tests/test_core.cpp tests/test_devices.cpp tests/test_disk_search.cpp tests/test_environment.cpp tests/test_error_code.cpp tests/test_file_index.cpp tests/test_git.cpp tests/test_help.cpp tests/test_ignore.cpp tests/test_ip_setup.cpp tests/test_lan.cpp tests/test_notes.cpp tests/test_path_input.cpp tests/test_processes.cpp tests/test_programs.cpp tests/test_settings.cpp tests/test_settings_writer.cpp tests/test_smbios.cpp tests/test_spell.cpp tests/test_svg_path.cpp tests/test_text_search.cpp tests/test_units.cpp tests/test_version.cpp tests/test_when.cpp tests/test_workspaces.cpp tests/test_remote.cpp)
    target_link_libraries(kamil_tests PRIVATE kamil_core)
    target_compile_options(kamil_tests PRIVATE ${KAMIL_WARNINGS})
    if(MINGW)
        target_link_options(kamil_tests PRIVATE -static)
    endif()
    add_test(NAME kamil_tests COMMAND kamil_tests)

    add_executable(kamil_bench tests/bench.cpp)
    target_link_libraries(kamil_bench PRIVATE kamil_core)
    target_compile_options(kamil_bench PRIVATE ${KAMIL_WARNINGS})
    if(MINGW)
        target_link_options(kamil_bench PRIVATE -static)
    endif()
endif()
