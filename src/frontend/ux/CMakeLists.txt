cmake_minimum_required(VERSION 3.24)

project(x3d_ui_facade
  VERSION 1.0.0
  DESCRIPTION "C++20 Declarative IR UI Facade (Single Host + dlopen extern C Plugins)"
  LANGUAGES C CXX
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENABLE_SANITIZERS "Enable ASan and UBSan on targets" OFF)
option(ENABLE_QT6 "Build Qt6 Widgets backend plugin module" ON)
option(ENABLE_GTK4 "Build GTK4 + libadwaita backend plugin module" ON)

include(CTest)
include(GNUInstallDirs)

set(UI_PRIMARY_BACKEND "qt6" CACHE STRING "Default UI backend when CLI/env unset")
set(UI_PLUGIN_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/x3d-toggle-ux/plugins")
set(UI_SCHEMA_INSTALL_DIR "${CMAKE_INSTALL_DATADIR}/x3d-toggle-ux/schemas")

function(ui_apply_strict_flags target_name)
  target_compile_options(${target_name} PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
  )
  if(ENABLE_SANITIZERS)
    target_compile_options(${target_name} PRIVATE
      -fsanitize=address,undefined
      -fno-omit-frame-pointer
    )
    target_link_options(${target_name} PRIVATE
      -fsanitize=address,undefined
    )
  endif()
endfunction()

set(UI_PLUGIN_EXPORT_MAP "${CMAKE_CURRENT_BINARY_DIR}/ui_plugin_exports.map")
file(WRITE "${UI_PLUGIN_EXPORT_MAP}" "{\n  global:\n    ui_backend_create;\n  local:\n    *;\n};\n")

# ---------------------------------------------------------------------------
# Phase 1: C++20 Core IR, Validator, EventBus, and ABI Bridge
# ---------------------------------------------------------------------------
add_library(ui_core STATIC
  src/core/json_lite.cpp
  src/core/theme_tokens.cpp
  src/core/layout_ir.cpp
  src/core/event_bus.cpp
  src/core/abi_bridge.cpp
)
set_target_properties(ui_core PROPERTIES
  POSITION_INDEPENDENT_CODE ON
)
target_include_directories(ui_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
ui_apply_strict_flags(ui_core)

# ---------------------------------------------------------------------------
# Phase 2: Headless Pure C++20 Theme Compilers (Zero GUI / Zero D-Bus Linkage)
# ---------------------------------------------------------------------------
add_library(ui_theme_compiler_gtk4 STATIC
  src/theme_compilers/gtk4_css_compiler.cpp
)
set_target_properties(ui_theme_compiler_gtk4 PROPERTIES
  POSITION_INDEPENDENT_CODE ON
)
target_include_directories(ui_theme_compiler_gtk4 PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
ui_apply_strict_flags(ui_theme_compiler_gtk4)

add_library(ui_theme_compiler_qt6 STATIC
  src/theme_compilers/qt6_theme_compiler.cpp
)
set_target_properties(ui_theme_compiler_qt6 PROPERTIES
  POSITION_INDEPENDENT_CODE ON
)
target_include_directories(ui_theme_compiler_qt6 PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
ui_apply_strict_flags(ui_theme_compiler_qt6)

# ---------------------------------------------------------------------------
# Phase 3: Primary Backend Plugin Module (Qt6 Widgets, Zero D-Bus)
# ---------------------------------------------------------------------------
if(ENABLE_QT6)
  find_package(Qt6 REQUIRED COMPONENTS Widgets)

  add_library(ui_backend_qt6 MODULE
    src/backends/qt6/qt6_hydrator.cpp
    src/backends/qt6/qt6_plugin.cpp
  )
  set_target_properties(ui_backend_qt6 PROPERTIES
    PREFIX "lib"
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    BUILD_RPATH "\$ORIGIN;\$ORIGIN/../lib"
    BUILD_RPATH_USE_ORIGIN ON
  )
  target_include_directories(ui_backend_qt6 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_link_libraries(ui_backend_qt6 PRIVATE
    ui_theme_compiler_qt6
    Qt6::Widgets
  )
  target_link_options(ui_backend_qt6 PRIVATE
    "-Wl,--exclude-libs,ALL"
    "-Wl,--version-script=${UI_PLUGIN_EXPORT_MAP}"
  )
  ui_apply_strict_flags(ui_backend_qt6)

  install(TARGETS ui_backend_qt6
    LIBRARY DESTINATION "${UI_PLUGIN_INSTALL_DIR}"
    COMPONENT qt6
  )
endif()

# ---------------------------------------------------------------------------
# Phase 4: Secondary Backend Plugin Module (GTK4 + libadwaita, Zero D-Bus)
# ---------------------------------------------------------------------------
if(ENABLE_GTK4)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4 libadwaita-1)

  add_library(ui_backend_gtk4 MODULE
    src/backends/gtk4/gtk4_hydrator.cpp
    src/backends/gtk4/gtk4_plugin.cpp
  )
  set_target_properties(ui_backend_gtk4 PROPERTIES
    PREFIX "lib"
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    BUILD_RPATH "\$ORIGIN;\$ORIGIN/../lib"
    BUILD_RPATH_USE_ORIGIN ON
  )
  target_include_directories(ui_backend_gtk4 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  target_link_libraries(ui_backend_gtk4 PRIVATE
    ui_theme_compiler_gtk4
    PkgConfig::GTK4
  )
  target_link_options(ui_backend_gtk4 PRIVATE
    "-Wl,--exclude-libs,ALL"
    "-Wl,--version-script=${UI_PLUGIN_EXPORT_MAP}"
  )
  ui_apply_strict_flags(ui_backend_gtk4)

  install(TARGETS ui_backend_gtk4
    LIBRARY DESTINATION "${UI_PLUGIN_INSTALL_DIR}"
    COMPONENT gtk4
  )
endif()

# ---------------------------------------------------------------------------
# Phase 4: Toolkit-Free RAII dlopen Plugin Factory & Single Host Binary
# ---------------------------------------------------------------------------
add_library(ui_plugin_loader STATIC
  src/factory/plugin_loader.cpp
)
set_target_properties(ui_plugin_loader PROPERTIES
  POSITION_INDEPENDENT_CODE ON
)
target_include_directories(ui_plugin_loader PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(ui_plugin_loader PUBLIC
  ui_core
  ${CMAKE_DL_LIBS}
)
ui_apply_strict_flags(ui_plugin_loader)

add_executable(x3d-toggle-ux
  src/main.cpp
)
set_target_properties(x3d-toggle-ux PROPERTIES
  BUILD_RPATH "\$ORIGIN;\$ORIGIN/../lib"
  BUILD_RPATH_USE_ORIGIN ON
  INSTALL_RPATH "\$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
)
target_include_directories(x3d-toggle-ux PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../../../include"
)
target_link_libraries(x3d-toggle-ux PRIVATE
  ui_core
  ui_plugin_loader
)
target_compile_definitions(x3d-toggle-ux PRIVATE
  GUI_BUILD
  LIBC_NO_BOOTSTRAP
  _GNU_SOURCE
  UI_PRIMARY_BACKEND="${UI_PRIMARY_BACKEND}"
  UI_BUILD_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}"
  UI_INSTALL_PLUGIN_DIR="${CMAKE_INSTALL_FULL_LIBDIR}/x3d-toggle-ux/plugins"
  UI_DEFAULT_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas"
  UI_INSTALL_SCHEMA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/x3d-toggle-ux/schemas"
)
ui_apply_strict_flags(x3d-toggle-ux)

install(TARGETS x3d-toggle-ux
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
  COMPONENT common
)
install(FILES
  schemas/theme_tokens.json
  schemas/layout_ir.json
  DESTINATION "${UI_SCHEMA_INSTALL_DIR}"
  COMPONENT common
)
install(FILES
  include/ui_plugin_abi.h
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/x3d-toggle-ux"
  COMPONENT common
)

# ---------------------------------------------------------------------------
# CTest Suites
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
  add_executable(test_core_ir
    tests/test_core_ir.cpp
  )
  target_link_libraries(test_core_ir PRIVATE ui_core)
  target_compile_definitions(test_core_ir PRIVATE
    UI_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas"
  )
  ui_apply_strict_flags(test_core_ir)
  add_test(NAME test_core_ir COMMAND test_core_ir)

  add_executable(test_theme_compilers
    tests/test_theme_compilers.cpp
  )
  target_link_libraries(test_theme_compilers PRIVATE
    ui_core
    ui_theme_compiler_gtk4
    ui_theme_compiler_qt6
  )
  target_compile_definitions(test_theme_compilers PRIVATE
    UI_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas"
  )
  ui_apply_strict_flags(test_theme_compilers)
  add_test(NAME test_theme_compilers COMMAND test_theme_compilers)
  set_tests_properties(test_theme_compilers PROPERTIES
    ENVIRONMENT "DISPLAY=;WAYLAND_DISPLAY="
  )

  if(ENABLE_QT6)
    add_executable(test_qt6_plugin_smoke
      tests/test_qt6_plugin_smoke.cpp
    )
    target_link_libraries(test_qt6_plugin_smoke PRIVATE
      ui_core
      Qt6::Widgets
      ${CMAKE_DL_LIBS}
    )
    target_compile_definitions(test_qt6_plugin_smoke PRIVATE
      UI_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas"
      UI_QT6_PLUGIN_PATH="$<TARGET_FILE:ui_backend_qt6>"
    )
    ui_apply_strict_flags(test_qt6_plugin_smoke)
    add_dependencies(test_qt6_plugin_smoke ui_backend_qt6)

    add_test(NAME test_qt6_plugin_smoke COMMAND test_qt6_plugin_smoke)
    set_tests_properties(test_qt6_plugin_smoke PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
  endif()

  if(ENABLE_GTK4)
    set(UI_LSAN_SUPP "${CMAKE_CURRENT_BINARY_DIR}/lsan_thirdparty.supp")
    file(WRITE "${UI_LSAN_SUPP}" "leak:libfontconfig\nleak:libglib-2.0\nleak:libgobject-2.0\n")

    add_executable(test_gtk4_plugin_smoke
      tests/test_gtk4_plugin_smoke.cpp
    )
    target_link_libraries(test_gtk4_plugin_smoke PRIVATE
      ui_core
      PkgConfig::GTK4
      ${CMAKE_DL_LIBS}
    )
    target_compile_definitions(test_gtk4_plugin_smoke PRIVATE
      UI_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas"
      UI_GTK4_PLUGIN_PATH="$<TARGET_FILE:ui_backend_gtk4>"
    )
    ui_apply_strict_flags(test_gtk4_plugin_smoke)
    add_dependencies(test_gtk4_plugin_smoke ui_backend_gtk4)

    add_test(NAME test_gtk4_plugin_smoke COMMAND test_gtk4_plugin_smoke)
    set_tests_properties(test_gtk4_plugin_smoke PROPERTIES
      ENVIRONMENT "UI_HEADLESS_GTK4=1;LSAN_OPTIONS=suppressions=${UI_LSAN_SUPP}"
    )
  endif()

  add_executable(test_backend_parity
    tests/test_backend_parity.cpp
  )
  target_link_libraries(test_backend_parity PRIVATE
    ui_core
    ui_plugin_loader
  )
  target_compile_definitions(test_backend_parity PRIVATE
    UI_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas"
    UI_BUILD_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    UI_HOST_BIN_PATH="$<TARGET_FILE:x3d-toggle-ux>"
    UI_HAVE_QT6=$<BOOL:${ENABLE_QT6}>
    UI_HAVE_GTK4=$<BOOL:${ENABLE_GTK4}>
    $<$<BOOL:${ENABLE_QT6}>:UI_QT6_SMOKE_BIN="$<TARGET_FILE:test_qt6_plugin_smoke>">
    $<$<BOOL:${ENABLE_GTK4}>:UI_GTK4_SMOKE_BIN="$<TARGET_FILE:test_gtk4_plugin_smoke>">
  )
  ui_apply_strict_flags(test_backend_parity)
  add_dependencies(test_backend_parity x3d-toggle-ux)
  if(ENABLE_QT6)
    add_dependencies(test_backend_parity ui_backend_qt6 test_qt6_plugin_smoke)
  endif()
  if(ENABLE_GTK4)
    add_dependencies(test_backend_parity ui_backend_gtk4 test_gtk4_plugin_smoke)
  endif()

  add_test(NAME test_backend_parity COMMAND test_backend_parity)
  if(ENABLE_GTK4)
    set_tests_properties(test_backend_parity PROPERTIES
      ENVIRONMENT "UI_HEADLESS_GTK4=1;LSAN_OPTIONS=suppressions=${UI_LSAN_SUPP}"
    )
  endif()
endif()
