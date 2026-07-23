cmake_minimum_required(VERSION 3.24)

project(OIT
  VERSION 0.1.1
  DESCRIPTION "OS Internals Toolkit"
  LANGUAGES CXX)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/oit-version.txt" "${PROJECT_VERSION}\n")

if(APPLE)
  enable_language(OBJCXX)
endif()

include(GNUInstallDirs)
include(cmake/CompilerOptions.cmake)
include(cmake/Dependencies.cmake)

set(CMAKE_INSTALL_REMOVE_ENVIRONMENT_RPATH TRUE)

set(OIT_APP_ID "io.github.aelxtpt.oit")
set(OIT_HOMEPAGE_URL "https://github.com/aelxtpt/oit")

set(OIT_PLATFORM_LINUX OFF)
set(OIT_PLATFORM_MACOS OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(OIT_PLATFORM_LINUX ON)
elseif(APPLE)
  set(OIT_PLATFORM_MACOS ON)
endif()

set(OIT_COMMON_SOURCES
  src/app/App.cpp
  src/app/Command.cpp
  src/app/Config.cpp
  src/core/Process.cpp
  src/core/Severity.cpp
  src/model/Columns.cpp
  src/model/ProcessDetailsWire.cpp
  src/model/ServiceDetailsWire.cpp
  src/model/SnapshotWire.cpp
  src/target/TargetActionProtocol.cpp
  src/target/TargetBackend.cpp
  src/target/TargetFactory.cpp
  src/target/SshTargetBackend.cpp
  src/ui/Theme.cpp
  src/ui/UiRoot.cpp)

set(OIT_PLATFORM_SOURCES)
set(OIT_CAN_BUILD_BPF_SKELETONS OFF)

if(OIT_PLATFORM_LINUX)
  find_program(OIT_BPF_CLANG NAMES clang)
  find_program(OIT_BPFTOOL NAMES bpftool)
  if(OIT_BPFTOOL AND EXISTS "/sys/kernel/btf/vmlinux")
    execute_process(COMMAND ${OIT_BPFTOOL} btf dump file /sys/kernel/btf/vmlinux format c
                    OUTPUT_QUIET ERROR_QUIET
                    RESULT_VARIABLE OIT_BPFTOOL_TEST)
    if(OIT_BPFTOOL_TEST)
      message(STATUS "bpftool found but cannot dump BTF (exit ${OIT_BPFTOOL_TEST}); "
                      "building without BPF skeletons")
      set(OIT_BPFTOOL OIT_BPFTOOL-NOTFOUND CACHE PATH "" FORCE)
    endif()
  endif()

  set(OIT_BPF_TARGET_ARCH "")
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    set(OIT_BPF_TARGET_ARCH "__TARGET_ARCH_x86")
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(OIT_BPF_TARGET_ARCH "__TARGET_ARCH_arm64")
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(riscv64)$")
    set(OIT_BPF_TARGET_ARCH "__TARGET_ARCH_riscv")
  endif()

  set(OIT_BPF_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/bpf")
  if(TARGET PkgConfig::LIBBPF
      AND OIT_BPF_CLANG
      AND OIT_BPFTOOL
      AND OIT_BPF_TARGET_ARCH
      AND EXISTS "/sys/kernel/btf/vmlinux")
    set(OIT_CAN_BUILD_BPF_SKELETONS ON)
    set(OIT_VMLINUX_H "${OIT_BPF_GENERATED_DIR}/vmlinux.h")
    set(OIT_PROC_EVENTS_BPF_O
        "${OIT_BPF_GENERATED_DIR}/proc_events.bpf.o")
    set(OIT_PROC_EVENTS_SKEL_H
        "${OIT_BPF_GENERATED_DIR}/proc_events.skel.h")
    set(OIT_NET_IO_BPF_O
        "${OIT_BPF_GENERATED_DIR}/net_io.bpf.o")
    set(OIT_NET_IO_SKEL_H
        "${OIT_BPF_GENERATED_DIR}/net_io.skel.h")
    set(OIT_DISK_IO_BPF_O
        "${OIT_BPF_GENERATED_DIR}/disk_io.bpf.o")
    set(OIT_DISK_IO_SKEL_H
        "${OIT_BPF_GENERATED_DIR}/disk_io.skel.h")

    add_custom_command(
      OUTPUT "${OIT_VMLINUX_H}"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${OIT_BPF_GENERATED_DIR}"
      COMMAND /bin/sh -c "${OIT_BPFTOOL} btf dump file /sys/kernel/btf/vmlinux format c > ${OIT_VMLINUX_H}"
      VERBATIM)

    add_custom_command(
      OUTPUT "${OIT_PROC_EVENTS_BPF_O}"
      COMMAND "${OIT_BPF_CLANG}" -g -O2 -target bpf
              -Wno-missing-declarations
              -D${OIT_BPF_TARGET_ARCH}
              -I${OIT_BPF_GENERATED_DIR}
              -I${CMAKE_CURRENT_SOURCE_DIR}/src/bpf
              -c "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/proc_events.bpf.c"
              -o "${OIT_PROC_EVENTS_BPF_O}"
      DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/proc_events.bpf.c"
              "${OIT_VMLINUX_H}"
      VERBATIM)

    add_custom_command(
      OUTPUT "${OIT_PROC_EVENTS_SKEL_H}"
      COMMAND /bin/sh -c "${OIT_BPFTOOL} gen skeleton ${OIT_PROC_EVENTS_BPF_O} > ${OIT_PROC_EVENTS_SKEL_H}"
      DEPENDS "${OIT_PROC_EVENTS_BPF_O}"
      VERBATIM)

    add_custom_command(
      OUTPUT "${OIT_NET_IO_BPF_O}"
      COMMAND "${OIT_BPF_CLANG}" -g -O2 -target bpf
              -Wno-missing-declarations
              -D${OIT_BPF_TARGET_ARCH}
              -I${OIT_BPF_GENERATED_DIR}
              -I${CMAKE_CURRENT_SOURCE_DIR}/src/bpf
              -c "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/net_io.bpf.c"
              -o "${OIT_NET_IO_BPF_O}"
      DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/net_io.bpf.c"
              "${OIT_VMLINUX_H}"
      VERBATIM)

    add_custom_command(
      OUTPUT "${OIT_NET_IO_SKEL_H}"
      COMMAND /bin/sh -c "${OIT_BPFTOOL} gen skeleton ${OIT_NET_IO_BPF_O} > ${OIT_NET_IO_SKEL_H}"
      DEPENDS "${OIT_NET_IO_BPF_O}"
      VERBATIM)

    add_custom_command(
      OUTPUT "${OIT_DISK_IO_BPF_O}"
      COMMAND "${OIT_BPF_CLANG}" -g -O2 -target bpf
              -Wno-missing-declarations
              -D${OIT_BPF_TARGET_ARCH}
              -I${OIT_BPF_GENERATED_DIR}
              -I${CMAKE_CURRENT_SOURCE_DIR}/src/bpf
              -c "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/disk_io.bpf.c"
              -o "${OIT_DISK_IO_BPF_O}"
      DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/disk_io.bpf.c"
              "${OIT_VMLINUX_H}"
      VERBATIM)

    add_custom_command(
      OUTPUT "${OIT_DISK_IO_SKEL_H}"
      COMMAND /bin/sh -c "${OIT_BPFTOOL} gen skeleton ${OIT_DISK_IO_BPF_O} > ${OIT_DISK_IO_SKEL_H}"
      DEPENDS "${OIT_DISK_IO_BPF_O}"
      VERBATIM)

    add_custom_target(oit_bpf_skeletons
      DEPENDS
        "${OIT_PROC_EVENTS_SKEL_H}"
        "${OIT_NET_IO_SKEL_H}"
        "${OIT_DISK_IO_SKEL_H}")
  else()
    message(STATUS "BPF skeleton generation disabled: clang, bpftool, libbpf, BTF, or target arch missing.")
  endif()

  list(APPEND OIT_PLATFORM_SOURCES
    src/platform/linux/Actions.cpp
    src/platform/linux/BpfManager.cpp
    src/platform/linux/DiskActions.cpp
    src/platform/linux/DesktopEntries.cpp
    src/platform/linux/Gpu.cpp
    src/platform/linux/LinuxBackend.cpp
    src/platform/linux/LinuxSampler.cpp
    src/platform/linux/Netlink.cpp
    src/platform/linux/Procfs.cpp
    src/platform/linux/Sensors.cpp
    src/platform/linux/Startup.cpp
    src/platform/linux/Sysfs.cpp
    src/platform/linux/Systemd.cpp)
elseif(OIT_PLATFORM_MACOS)
  list(APPEND OIT_PLATFORM_SOURCES
    src/platform/macos/MacBackend.cpp
    src/platform/macos/MacDisk.cpp
    src/platform/macos/MacDiskActions.cpp
    src/platform/macos/MacGpu.cpp
    src/platform/macos/MacProcessDetails.cpp
    src/platform/macos/MacSensors.cpp
    src/platform/macos/MacLaunchd.cpp)
endif()

add_library(oit_core
  ${OIT_COMMON_SOURCES}
  ${OIT_PLATFORM_SOURCES})

target_include_directories(oit_core PUBLIC src)
target_compile_features(oit_core PUBLIC cxx_std_23)
oit_apply_warnings(oit_core)

target_link_libraries(oit_core PUBLIC Threads::Threads)

if(OIT_PLATFORM_LINUX)
  target_compile_definitions(oit_core PUBLIC OIT_PLATFORM_LINUX=1)

  if(TARGET PkgConfig::SYSTEMD)
    target_link_libraries(oit_core PUBLIC PkgConfig::SYSTEMD)
  endif()

  if(TARGET PkgConfig::LIBUDEV)
    target_link_libraries(oit_core PUBLIC PkgConfig::LIBUDEV)
  endif()

  if(TARGET PkgConfig::LIBBPF)
    target_link_libraries(oit_core PUBLIC PkgConfig::LIBBPF)
    target_compile_definitions(oit_core PUBLIC OIT_HAVE_LIBBPF=1)
  endif()

  if(OIT_CAN_BUILD_BPF_SKELETONS)
    add_dependencies(oit_core oit_bpf_skeletons)
    target_include_directories(oit_core SYSTEM PRIVATE
      "${OIT_BPF_GENERATED_DIR}")
    target_compile_definitions(oit_core PUBLIC
      OIT_HAVE_BPF_SKELETONS=1)
  endif()
elseif(OIT_PLATFORM_MACOS)
  target_compile_definitions(oit_core PUBLIC OIT_PLATFORM_MACOS=1)
  target_link_libraries(oit_core PUBLIC
    "-framework CoreFoundation"
    "-framework IOKit")
else()
  target_compile_definitions(oit_core PUBLIC OIT_PLATFORM_UNSUPPORTED=1)
endif()

add_executable(oitctl src/main.cpp)
target_link_libraries(oitctl PRIVATE oit_core)
oit_apply_warnings(oitctl)

option(OIT_BUILD_GUI "Build Dear ImGui SDL3/Vulkan GUI" ON)
set(OIT_GUI_TARGET_BUILT OFF)
set(OIT_GUI_PLATFORM_SUPPORTED OFF)
if(OIT_PLATFORM_LINUX OR OIT_PLATFORM_MACOS)
  set(OIT_GUI_PLATFORM_SUPPORTED ON)
endif()

set(OIT_GUI_SDL_TARGET)
if(OIT_FETCH_SDL3 AND TARGET SDL3::SDL3-static)
  set(OIT_GUI_SDL_TARGET SDL3::SDL3-static)
elseif(TARGET PkgConfig::SDL3)
  set(OIT_GUI_SDL_TARGET PkgConfig::SDL3)
elseif(TARGET SDL3::SDL3)
  set(OIT_GUI_SDL_TARGET SDL3::SDL3)
endif()

set(OIT_GUI_VULKAN_TARGET)
if(TARGET PkgConfig::VULKAN)
  set(OIT_GUI_VULKAN_TARGET PkgConfig::VULKAN)
elseif(TARGET Vulkan::Vulkan)
  set(OIT_GUI_VULKAN_TARGET Vulkan::Vulkan)
endif()

if(OIT_GUI_PLATFORM_SUPPORTED
    AND OIT_BUILD_GUI
    AND OIT_GUI_SDL_TARGET
    AND OIT_GUI_VULKAN_TARGET
    AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/imgui.h"
    AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/implot/implot.h")
  add_library(imgui_vendor STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/misc/cpp/imgui_stdlib.cpp
    third_party/imgui/backends/imgui_impl_sdl3.cpp
    third_party/imgui/backends/imgui_impl_vulkan.cpp
    third_party/implot/implot.cpp
    third_party/implot/implot_items.cpp)
  target_include_directories(imgui_vendor SYSTEM PUBLIC
    third_party/imgui
    third_party/imgui/backends
    third_party/imgui/misc/cpp
    third_party/implot)
  target_compile_features(imgui_vendor PUBLIC cxx_std_23)
  target_compile_options(imgui_vendor PRIVATE -w)
  target_link_libraries(imgui_vendor PUBLIC
    ${OIT_GUI_SDL_TARGET}
    ${OIT_GUI_VULKAN_TARGET})

  add_executable(oit-gui
    src/gui/main_gui.cpp
    src/gui/GuiActionWorkers.cpp
    src/gui/GuiApp.cpp
    src/gui/GuiDiskUsage.cpp
    src/gui/GuiHostnameResolver.cpp
    src/gui/MenuBarMetrics.cpp
    src/gui/GuiPrivileges.cpp
    src/gui/GuiTarget.cpp
    src/gui/GuiWorkers.cpp
    src/gui/UiKit.cpp)
  target_link_libraries(oit-gui PRIVATE oit_core imgui_vendor)
  set(OIT_UI_FONT
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/JetBrainsMono-Regular.ttf")
  set(OIT_UI_FONT_LICENSE
      "${CMAKE_CURRENT_SOURCE_DIR}/third_party/licenses/JetBrainsMono-OFL.txt")
  target_compile_definitions(oit-gui PRIVATE
    OIT_INSTALL_GUI_PATH="${CMAKE_INSTALL_FULL_BINDIR}/oit-gui"
    OIT_INSTALL_ICON_PATH="${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor/512x512/apps/${OIT_APP_ID}.png"
    OIT_SOURCE_ICON_PATH="${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/hicolor/512x512/apps/${OIT_APP_ID}.png"
    OIT_INSTALL_FONT_PATH="${CMAKE_INSTALL_FULL_DATADIR}/oit/fonts/JetBrainsMono-Regular.ttf"
    OIT_SOURCE_FONT_PATH="${OIT_UI_FONT}")
  if(OIT_PLATFORM_MACOS)
    set(OIT_MACOS_MOLTENVK_ROOT "" CACHE PATH
        "MoltenVK prefix containing lib/libMoltenVK.dylib and etc/vulkan/icd.d/MoltenVK_icd.json")
    if(NOT OIT_MACOS_MOLTENVK_ROOT)
      find_path(OIT_MACOS_MOLTENVK_ROOT_AUTO
        NAMES etc/vulkan/icd.d/MoltenVK_icd.json
        HINTS
          /opt/homebrew/opt/molten-vk
          /usr/local/opt/molten-vk
        NO_DEFAULT_PATH)
      if(OIT_MACOS_MOLTENVK_ROOT_AUTO)
        set(OIT_MACOS_MOLTENVK_ROOT "${OIT_MACOS_MOLTENVK_ROOT_AUTO}"
            CACHE PATH
            "MoltenVK prefix containing lib/libMoltenVK.dylib and etc/vulkan/icd.d/MoltenVK_icd.json"
            FORCE)
      endif()
    endif()

    set(OIT_MACOS_BUNDLE_ICON
        "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/macos/OIT.icns")
    set(OIT_MACOS_RUNTIME_ICON
        "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/hicolor/512x512/apps/${OIT_APP_ID}.png")
    set_source_files_properties("${OIT_UI_FONT}" PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources/fonts")
    set_source_files_properties("${OIT_UI_FONT_LICENSE}" PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources/licenses")
    set_source_files_properties("${OIT_MACOS_BUNDLE_ICON}" PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources")
    set_source_files_properties("${OIT_MACOS_RUNTIME_ICON}" PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources/icons")
    target_sources(oit-gui PRIVATE
      src/platform/macos/MacApplication.mm
      src/platform/macos/MacMenuBar.mm
      src/platform/macos/MacMenuBarContent.mm
      "${OIT_UI_FONT}"
      "${OIT_UI_FONT_LICENSE}"
      "${OIT_MACOS_BUNDLE_ICON}"
      "${OIT_MACOS_RUNTIME_ICON}")
    target_link_libraries(oit-gui PRIVATE "-framework AppKit")
    set_target_properties(oit-gui PROPERTIES
      MACOSX_BUNDLE TRUE
      MACOSX_BUNDLE_BUNDLE_NAME "OIT"
      MACOSX_BUNDLE_GUI_IDENTIFIER "${OIT_APP_ID}"
      MACOSX_BUNDLE_ICON_FILE "OIT.icns"
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")

    set(OIT_MACOS_RUNTIME_SEARCH_DIRS
      /opt/homebrew/opt/sdl3/lib
      /opt/homebrew/opt/vulkan-loader/lib
      /usr/local/opt/sdl3/lib
      /usr/local/opt/vulkan-loader/lib)

    if(OIT_MACOS_MOLTENVK_ROOT
        AND EXISTS "${OIT_MACOS_MOLTENVK_ROOT}/lib/libMoltenVK.dylib"
        AND EXISTS "${OIT_MACOS_MOLTENVK_ROOT}/etc/vulkan/icd.d/MoltenVK_icd.json")
      set(OIT_MACOS_BUNDLE_MOLTENVK ON)
    else()
      message(WARNING
        "MoltenVK was not found. The macOS bundle will require a system Vulkan driver.")
    endif()

    configure_file(
      cmake/InstallMacBundle.cmake.in
      "${CMAKE_CURRENT_BINARY_DIR}/InstallMacBundle.cmake"
      @ONLY)
  endif()
  oit_apply_warnings(oit-gui)
  if(OIT_PLATFORM_MACOS)
    install(TARGETS oit-gui
            BUNDLE DESTINATION "."
            RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    if(OIT_MACOS_BUNDLE_MOLTENVK)
      install(FILES "${OIT_MACOS_MOLTENVK_ROOT}/lib/libMoltenVK.dylib"
              DESTINATION "oit-gui.app/Contents/Resources/molten-vk/lib")
      install(FILES "${OIT_MACOS_MOLTENVK_ROOT}/etc/vulkan/icd.d/MoltenVK_icd.json"
              DESTINATION "oit-gui.app/Contents/Resources/molten-vk/etc/vulkan/icd.d")
    endif()
    install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/InstallMacBundle.cmake")
  else()
    install(TARGETS oit-gui RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(FILES "${OIT_UI_FONT}"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/oit/fonts")
  endif()
  install(FILES "${OIT_UI_FONT_LICENSE}"
          DESTINATION "${CMAKE_INSTALL_DOCDIR}/licenses")
  set(OIT_GUI_TARGET_BUILT ON)
else()
  message(STATUS "GUI build disabled or missing SDL3/Vulkan/Dear ImGui/ImPlot dependencies.")
endif()

option(OIT_BUILD_TESTS "Build unit tests" ON)
if(OIT_BUILD_TESTS)
  enable_testing()

  set(OIT_TEST_SOURCES
    src/gui/GuiDiskUsage.cpp
    src/gui/GuiHostnameResolver.cpp
    src/gui/MenuBarMetrics.cpp
    src/gui/GuiPrivileges.cpp
    src/gui/GuiTarget.cpp
    tests/unit/test_main.cpp
    tests/unit/test_command.cpp
    tests/unit/test_config.cpp
    tests/unit/test_gui_connection_selection.cpp
    tests/unit/test_gui_disk_usage.cpp
    tests/unit/test_gui_hostname_resolver.cpp
    tests/unit/test_gui_privileges.cpp
    tests/unit/test_gui_target.cpp
    tests/unit/test_menu_bar_metrics.cpp
    tests/unit/test_process_details_wire.cpp
    tests/unit/test_service_details_wire.cpp
    tests/unit/test_severity.cpp
    tests/unit/test_snapshot_wire.cpp
    tests/unit/test_ssh_target_backend.cpp)

  if(OIT_PLATFORM_LINUX)
    list(APPEND OIT_TEST_SOURCES
      tests/unit/test_actions.cpp
      tests/unit/test_bpf.cpp
      tests/unit/test_desktop_entries.cpp
      tests/unit/test_procfs.cpp
      tests/unit/test_startup.cpp
      tests/unit/test_systemd.cpp)
  endif()

  if(OIT_PLATFORM_MACOS)
    list(APPEND OIT_TEST_SOURCES
      src/platform/macos/MacApplication.mm
      tests/unit/test_mac_disk_actions.cpp
      tests/unit/test_mac_disk.cpp
      tests/unit/test_mac_gpu.cpp
      tests/unit/test_mac_process_details.cpp
      tests/unit/test_mac_sensors.cpp
      tests/unit/test_mac_launchd.cpp)
  endif()

  add_executable(oit-tests ${OIT_TEST_SOURCES})
  target_link_libraries(oit-tests PRIVATE oit_core)
  if(OIT_PLATFORM_MACOS)
    target_link_libraries(oit-tests PRIVATE "-framework AppKit")
  endif()
  oit_apply_warnings(oit-tests)
  add_test(NAME oit-tests COMMAND oit-tests)
  add_test(NAME oit-cli-help COMMAND oitctl --help)
  set_tests_properties(oit-cli-help PROPERTIES
    PASS_REGULAR_EXPRESSION "Usage:")
  add_test(NAME oit-cli-json-smoke
           COMMAND oitctl --once --json --processes 3 --no-services
                   --no-startup --no-connections)
  set_tests_properties(oit-cli-json-smoke PROPERTIES
    PASS_REGULAR_EXPRESSION "\"processes\"")

  if(OIT_PLATFORM_MACOS AND OIT_GUI_TARGET_BUILT)
    add_test(NAME oit-macos-bundle-icon
             COMMAND "${CMAKE_COMMAND}"
                     "-DOIT_APP_BUNDLE=$<TARGET_BUNDLE_DIR:oit-gui>"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyMacBundleIcon.cmake")
  endif()
endif()

install(TARGETS oitctl RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(OIT_PLATFORM_LINUX)
  set(OIT_DESKTOP_FILE
      "${CMAKE_CURRENT_BINARY_DIR}/${OIT_APP_ID}.desktop")
  set(OIT_POLICY_FILE
      "${CMAKE_CURRENT_BINARY_DIR}/${OIT_APP_ID}.policy")

  configure_file(
    packaging/${OIT_APP_ID}.desktop.in
    "${OIT_DESKTOP_FILE}"
    @ONLY)
  configure_file(
    packaging/${OIT_APP_ID}.policy.in
    "${OIT_POLICY_FILE}"
    @ONLY)

  install(FILES "${OIT_DESKTOP_FILE}"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  install(FILES packaging/${OIT_APP_ID}.metainfo.xml
          DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo")
  install(DIRECTORY packaging/icons/hicolor/
          DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor"
          FILES_MATCHING PATTERN "*.png")
  install(FILES "${OIT_POLICY_FILE}"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/actions")

  if(OIT_BUILD_TESTS)
    find_program(OIT_DESKTOP_FILE_VALIDATE desktop-file-validate)
    if(OIT_DESKTOP_FILE_VALIDATE)
      add_test(NAME oit-desktop-metadata
               COMMAND "${OIT_DESKTOP_FILE_VALIDATE}"
                       "${OIT_DESKTOP_FILE}")
    endif()

    find_program(OIT_XMLLINT xmllint)
    if(OIT_XMLLINT)
      add_test(NAME oit-package-xml
               COMMAND "${OIT_XMLLINT}" --noout
                       "${OIT_POLICY_FILE}"
                       "${CMAKE_CURRENT_SOURCE_DIR}/packaging/${OIT_APP_ID}.metainfo.xml")
    endif()

    find_program(OIT_APPSTREAMCLI appstreamcli)
    if(OIT_APPSTREAMCLI)
      add_test(NAME oit-appstream-metadata
               COMMAND "${OIT_APPSTREAMCLI}" validate --no-net
                       "${CMAKE_CURRENT_SOURCE_DIR}/packaging/${OIT_APP_ID}.metainfo.xml")
    endif()
  endif()
endif()

install(FILES README.md LICENSE NOTICE docs/FEATURES.md
        DESTINATION "${CMAKE_INSTALL_DOCDIR}")

find_program(OIT_CLANG_FORMAT clang-format)
if(OIT_CLANG_FORMAT)
  set(OIT_FORMAT_SOURCES
    src/app/App.cpp
    src/app/App.hpp
    src/app/Command.cpp
    src/app/Command.hpp
    src/app/Config.cpp
    src/app/Config.hpp
    src/bpf/disk_io.bpf.c
    src/bpf/net_io.bpf.c
    src/bpf/proc_events.bpf.c
    src/core/RingBuffer.hpp
    src/core/Process.cpp
    src/core/Process.hpp
    src/core/Severity.cpp
    src/core/Severity.hpp
    src/core/FileIO.hpp
    src/core/Text.hpp
    src/gui/GuiActionWorkers.cpp
    src/gui/GuiActionWorkers.hpp
    src/gui/GuiApp.cpp
    src/gui/GuiApp.hpp
    src/gui/GuiConnectionSelection.hpp
    src/gui/GuiDiskUsage.cpp
    src/gui/GuiDiskUsage.hpp
    src/gui/GuiHostnameResolver.cpp
    src/gui/GuiHostnameResolver.hpp
    src/gui/GuiPrivileges.cpp
    src/gui/GuiPrivileges.hpp
    src/gui/GuiTarget.cpp
    src/gui/GuiTarget.hpp
    src/gui/GuiWorkers.cpp
    src/gui/GuiWorkers.hpp
    src/gui/sections/GuiStateConnectionsInfoSettings.inc
    src/gui/sections/GuiStateDisks.inc
    src/gui/sections/GuiStateModals.inc
    src/gui/sections/GuiStateProcesses.inc
    src/gui/sections/GuiStateServicesStartup.inc
    src/gui/main_gui.cpp
    src/gui/UiKit.cpp
    src/gui/UiKit.hpp
    src/main.cpp
    src/model/Columns.cpp
    src/model/Columns.hpp
    src/model/ProcessDetailsWire.cpp
    src/model/ProcessDetailsWire.hpp
    src/model/ServiceDetailsWire.cpp
    src/model/ServiceDetailsWire.hpp
    src/model/Snapshot.hpp
    src/model/SnapshotWire.cpp
    src/model/SnapshotWire.hpp
    src/model/Types.hpp
    src/platform/linux/Actions.cpp
    src/platform/linux/Actions.hpp
    src/platform/linux/BpfManager.cpp
    src/platform/linux/BpfManager.hpp
    src/platform/linux/DiskActions.cpp
    src/platform/linux/DiskActions.hpp
    src/platform/linux/DesktopEntries.cpp
    src/platform/linux/DesktopEntries.hpp
    src/platform/linux/Gpu.cpp
    src/platform/linux/Gpu.hpp
    src/platform/linux/LinuxBackend.cpp
    src/platform/linux/LinuxBackend.hpp
    src/platform/linux/LinuxHelpers.hpp
    src/platform/linux/LinuxSampler.cpp
    src/platform/linux/LinuxSampler.hpp
    src/platform/linux/Netlink.cpp
    src/platform/linux/Netlink.hpp
    src/platform/linux/Procfs.cpp
    src/platform/linux/Procfs.hpp
    src/platform/linux/Sensors.cpp
    src/platform/linux/Sensors.hpp
    src/platform/linux/Startup.cpp
    src/platform/linux/Startup.hpp
    src/platform/linux/Sysfs.cpp
    src/platform/linux/Sysfs.hpp
    src/platform/linux/Systemd.cpp
    src/platform/linux/Systemd.hpp
    src/platform/macos/MacBackend.cpp
    src/platform/macos/MacBackend.hpp
    src/platform/macos/MacApplication.hpp
    src/platform/macos/MacApplication.mm
    src/platform/macos/MacDisk.cpp
    src/platform/macos/MacDisk.hpp
    src/platform/macos/MacDiskActions.cpp
    src/platform/macos/MacDiskActions.hpp
    src/platform/macos/MacGpu.cpp
    src/platform/macos/MacGpu.hpp
    src/platform/macos/MacProcessDetails.cpp
    src/platform/macos/MacProcessDetails.hpp
    src/platform/macos/MacSensors.cpp
    src/platform/macos/MacSensors.hpp
    src/platform/macos/MacLaunchd.cpp
    src/platform/macos/MacLaunchd.hpp
    src/target/TargetBackend.cpp
    src/target/TargetBackend.hpp
    src/target/TargetFactory.cpp
    src/target/TargetFactory.hpp
    src/target/SshTargetBackend.cpp
    src/target/SshTargetBackend.hpp
    src/ui/Icons.hpp
    src/ui/Tables.hpp
    src/ui/Theme.cpp
    src/ui/Theme.hpp
    src/ui/UiRoot.cpp
    src/ui/UiRoot.hpp
    src/ui/Widgets.hpp
    tests/unit/Test.hpp
    tests/unit/test_actions.cpp
    tests/unit/test_bpf.cpp
    tests/unit/test_config.cpp
    tests/unit/test_desktop_entries.cpp
    tests/unit/test_gui_connection_selection.cpp
    tests/unit/test_gui_disk_usage.cpp
    tests/unit/test_gui_hostname_resolver.cpp
    tests/unit/test_gui_privileges.cpp
    tests/unit/test_gui_target.cpp
    tests/unit/test_mac_disk_actions.cpp
    tests/unit/test_mac_launchd.cpp
    tests/unit/test_main.cpp
    tests/unit/test_process_details_wire.cpp
    tests/unit/test_service_details_wire.cpp
    tests/unit/test_procfs.cpp
    tests/unit/test_severity.cpp
    tests/unit/test_snapshot_wire.cpp
    tests/unit/test_ssh_target_backend.cpp
    tests/unit/test_startup.cpp
    tests/unit/test_systemd.cpp)

  add_custom_target(format
    COMMAND "${OIT_CLANG_FORMAT}" -i ${OIT_FORMAT_SOURCES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Formatting OIT C and C++ sources")

  add_custom_target(format-check
    COMMAND "${OIT_CLANG_FORMAT}" --dry-run --Werror ${OIT_FORMAT_SOURCES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Checking OIT C and C++ formatting")
endif()

set(CPACK_PACKAGE_NAME "oit")
set(CPACK_PACKAGE_VENDOR "OIT")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${OIT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_CONTACT "Alexsander Soares")
set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")

if(OIT_PLATFORM_MACOS)
  set(CPACK_GENERATOR "TGZ;ZIP")
  set(CPACK_PACKAGE_FILE_NAME "oit-${PROJECT_VERSION}-macOS-${CMAKE_SYSTEM_PROCESSOR}")
  set(CPACK_DMG_VOLUME_NAME "OIT ${PROJECT_VERSION}")
  set(CPACK_DMG_FORMAT "UDZO")
  if(OIT_GUI_TARGET_BUILT)
    list(APPEND CPACK_GENERATOR "DragNDrop")
  endif()
else()
  set(CPACK_PACKAGE_FILE_NAME
      "oit-${PROJECT_VERSION}-linux-${CMAKE_SYSTEM_PROCESSOR}")
  set(CPACK_GENERATOR "TGZ")
endif()

if(OIT_PLATFORM_LINUX)
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${CPACK_PACKAGE_CONTACT}")
  set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
  set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "policykit-1")

  set(CPACK_RPM_PACKAGE_LICENSE "MIT")
  set(CPACK_RPM_PACKAGE_GROUP "Applications/System")
  set(CPACK_RPM_PACKAGE_RELEASE 1)
  set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
  set(CPACK_RPM_PACKAGE_REQUIRES "polkit")
endif()

include(CPack)
