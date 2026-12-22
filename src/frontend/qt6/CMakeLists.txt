cmake_minimum_required(VERSION 3.22)

get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(X3D_PACKAGE_VERSION "2.2.0")
if(EXISTS "${REPOSITORY_ROOT}/Makefile")
    file(STRINGS "${REPOSITORY_ROOT}/Makefile" _x3d_ver_lines
         REGEX "^PACKAGE_VERSION[ \t]*\\?=[ \t]*[0-9]+\\.[0-9]+\\.[0-9]+")
    if(_x3d_ver_lines)
        list(GET _x3d_ver_lines 0 _x3d_ver_line)
        string(REGEX REPLACE "^PACKAGE_VERSION[ \t]*\\?=[ \t]*([^ \t#]+).*$" "\\1"
               X3D_PACKAGE_VERSION "${_x3d_ver_line}")
    endif()
endif()

project(x3d-toggle-gui
    VERSION ${X3D_PACKAGE_VERSION}
    DESCRIPTION "Qt6 desktop dashboard for X3D Toggle"
    LANGUAGES C CXX
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(LayerShellQt QUIET)
include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
endif()
include(GNUInstallDirs)

set(X3D_BUILD_DIR "${REPOSITORY_ROOT}/build" CACHE PATH
    "X3D Toggle generated build output directory")
set(X3D_DIR_BIN "/etc/x3d-toggle.d" CACHE PATH
    "X3D Toggle system configuration directory")
option(WITH_DEV "Enable Developer Mode build features" ON)
if(NOT DEFINED YCRUNCHER_BUILD_VERIFIED)
    if(WITH_DEV)
        find_program(_x3d_yc_bin NAMES y-cruncher
            PATHS /usr/local/bin /usr/bin /opt/y-cruncher /usr/lib/y-cruncher)
        if(_x3d_yc_bin)
            set(YCRUNCHER_BUILD_VERIFIED 1 CACHE STRING
                "y-cruncher binary verified at Developer Mode build time")
        else()
            set(YCRUNCHER_BUILD_VERIFIED 0 CACHE STRING
                "y-cruncher binary verified at Developer Mode build time")
        endif()
    else()
        set(YCRUNCHER_BUILD_VERIFIED 0 CACHE STRING
            "y-cruncher binary verified at Developer Mode build time")
    endif()
endif()

set(COMMON_CARD_SOURCES
    "${REPOSITORY_ROOT}/src/frontend/common/cards/cards.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_loader.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_switcher.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_gpu.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_cpu.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_irq.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_aod.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_status.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_system.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_about.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_modes.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_vectors.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_topology.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_verification.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_behavior.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_lifecycles.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_networking.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_hysteresis.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_kernel.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_clang.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_valgrind.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_cppcheck.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_logger.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_games.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_manager.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_policy.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_interface.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_layout.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_launcher.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/card_options.c"
)

set(QT_FRONTEND_SOURCES
    lib/main.cpp
    lib/controller.cpp
    lib/controller.hpp
    lib/theme.cpp
    lib/theme.hpp
    lib/view.cpp
    lib/view.hpp
    lib/widgets.cpp
    lib/widgets.hpp
    pages/pg_config.cpp
    pages/pg_config.hpp
    pages/pg_cpu.cpp
    pages/pg_cpu.hpp
    pages/pg_service.cpp
    pages/pg_service.hpp
    pages/pg_dashboard.cpp
    pages/pg_dashboard.hpp
    pages/pg_dev.cpp
    pages/pg_dev.hpp
    pages/pg_extras.cpp
    pages/pg_extras.hpp
    pages/pg_gpu.cpp
    pages/pg_gpu.hpp
    pages/pg_profile.cpp
    pages/pg_profile.hpp
    pages/pg_thread.cpp
    pages/pg_thread.hpp
    pages/pg_widgets.cpp
    pages/pg_widgets.hpp
    pages/pg_ycruncher.cpp
    pages/pg_ycruncher.hpp
    popups/popup_baselines.cpp
    popups/popup_baselines.hpp
    popups/popup_docs.cpp
    popups/popup_docs.hpp
    popups/popup_floor.cpp
    popups/popup_floor.hpp
    popups/popup_profiles.cpp
    popups/popup_profiles.hpp
    popups/popup_style.cpp
    popups/popup_style.hpp
    popups/popup_telemetry.cpp
    popups/popup_telemetry.hpp
    popups/popup_topology.cpp
    popups/popup_topology.hpp
    sni/sni_controller.cpp
    sni/sni_controller.hpp
    sni/sni_popover.cpp
    sni/sni_popover.hpp
    sni/sni_windows.cpp
    sni/sni_windows.hpp
    resources/docs.qrc
)

add_executable(x3d-toggle-qt6
    ${QT_FRONTEND_SOURCES}
    ${COMMON_CARD_SOURCES}
    "${REPOSITORY_ROOT}/src/frontend/common/model.c"
    "${REPOSITORY_ROOT}/src/frontend/common/desktop_session.c"
    "${REPOSITORY_ROOT}/src/frontend/common/sni_core.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cpu_telemetry.c"
    "${REPOSITORY_ROOT}/src/frontend/common/gpu_telemetry.c"
    "${REPOSITORY_ROOT}/src/frontend/common/telemetry_visual.c"
    "${REPOSITORY_ROOT}/src/frontend/common/ycruncher.c"
    "${REPOSITORY_ROOT}/src/frontend/common/ycruncher_facade.c"
    "${REPOSITORY_ROOT}/src/frontend/common/buttons.c"
    "${REPOSITORY_ROOT}/src/ipc/worker.c"
    "${REPOSITORY_ROOT}/src/ipc/transport.c"
    "${X3D_BUILD_DIR}/xui.c"
)

target_include_directories(x3d-toggle-qt6
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/lib"
        "${CMAKE_CURRENT_SOURCE_DIR}/pages"
        "${CMAKE_CURRENT_SOURCE_DIR}/popups"
        "${CMAKE_CURRENT_SOURCE_DIR}/sni"
        "${X3D_BUILD_DIR}"
        "${REPOSITORY_ROOT}/include"
        "${REPOSITORY_ROOT}/src/frontend/common"
        "${REPOSITORY_ROOT}/src/frontend/common/cards"
)

target_compile_definitions(x3d-toggle-qt6
    PRIVATE
        GUI_BUILD
        LIBC_NO_BOOTSTRAP
        PACKAGE_VERSION_STR="${X3D_PACKAGE_VERSION}"
        DIR_BIN="${X3D_DIR_BIN}"
        DEV_BUILD_ENABLED=$<IF:$<BOOL:${WITH_DEV}>,1,0>
        YCRUNCHER_BUILD_VERIFIED=$<IF:$<AND:$<BOOL:${WITH_DEV}>,$<BOOL:${YCRUNCHER_BUILD_VERIFIED}>>,1,0>
        _GNU_SOURCE
)

target_link_libraries(x3d-toggle-qt6
    PRIVATE
        Qt6::Widgets
)
if(TARGET LayerShellQt::Interface)
    target_link_libraries(x3d-toggle-qt6 PRIVATE LayerShellQt::Interface)
    target_compile_definitions(x3d-toggle-qt6 PRIVATE HAVE_LAYER_SHELL_QT=1)
endif()
target_link_options(x3d-toggle-qt6 PRIVATE LINKER:-z,relro,-z,now)

target_compile_options(x3d-toggle-qt6
    PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>
)

install(TARGETS x3d-toggle-qt6
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

set(X3D_TESTS_DIR "${REPOSITORY_ROOT}/extras/dev/dev-toolsets/tests")
if(BUILD_TESTING AND EXISTS "${X3D_TESTS_DIR}/qt6_controller_test.cpp")
    add_executable(qt6-controller-test
        "${X3D_TESTS_DIR}/qt6_controller_test.cpp"
        lib/controller.cpp
        lib/controller.hpp
        lib/theme.cpp
        lib/theme.hpp
        lib/widgets.cpp
        lib/widgets.hpp
        ${COMMON_CARD_SOURCES}
        "${REPOSITORY_ROOT}/src/frontend/common/model.c"
        "${REPOSITORY_ROOT}/src/frontend/common/desktop_session.c"
        "${REPOSITORY_ROOT}/src/frontend/common/sni_core.c"
        "${REPOSITORY_ROOT}/src/frontend/common/cpu_telemetry.c"
        "${REPOSITORY_ROOT}/src/frontend/common/gpu_telemetry.c"
        "${REPOSITORY_ROOT}/src/frontend/common/telemetry_visual.c"
        "${REPOSITORY_ROOT}/src/frontend/common/ycruncher.c"
        "${REPOSITORY_ROOT}/src/frontend/common/ycruncher_facade.c"
        "${REPOSITORY_ROOT}/src/frontend/common/buttons.c"
        "${REPOSITORY_ROOT}/src/ipc/worker.c"
        "${REPOSITORY_ROOT}/src/ipc/transport.c"
        "${X3D_BUILD_DIR}/xui.c"
    )
    target_include_directories(qt6-controller-test
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/lib"
            "${X3D_BUILD_DIR}"
            "${REPOSITORY_ROOT}/include"
            "${REPOSITORY_ROOT}/src/frontend/common"
            "${REPOSITORY_ROOT}/src/frontend/common/cards"
    )
    target_compile_definitions(qt6-controller-test
        PRIVATE
            GUI_BUILD
            LIBC_NO_BOOTSTRAP
            PACKAGE_VERSION_STR="${X3D_PACKAGE_VERSION}"
            DIR_BIN="${X3D_DIR_BIN}"
            DEV_BUILD_ENABLED=0
            YCRUNCHER_BUILD_VERIFIED=0
            _GNU_SOURCE
    )
    target_link_libraries(qt6-controller-test
        PRIVATE Qt6::Widgets Qt6::Test)
    target_compile_options(qt6-controller-test
        PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>
    )
    add_test(NAME qt6-controller COMMAND qt6-controller-test)
    set_tests_properties(qt6-controller PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    if(EXISTS "${X3D_TESTS_DIR}/qt6_visual_test.cpp")
        set(QT_VISUAL_SOURCES ${QT_FRONTEND_SOURCES})
        list(REMOVE_ITEM QT_VISUAL_SOURCES lib/main.cpp)
        add_executable(qt6-visual-test
            "${X3D_TESTS_DIR}/qt6_visual_test.cpp"
            ${QT_VISUAL_SOURCES}
            ${COMMON_CARD_SOURCES}
            "${REPOSITORY_ROOT}/src/frontend/common/model.c"
            "${REPOSITORY_ROOT}/src/frontend/common/desktop_session.c"
            "${REPOSITORY_ROOT}/src/frontend/common/sni_core.c"
            "${REPOSITORY_ROOT}/src/frontend/common/cpu_telemetry.c"
            "${REPOSITORY_ROOT}/src/frontend/common/gpu_telemetry.c"
            "${REPOSITORY_ROOT}/src/frontend/common/telemetry_visual.c"
            "${REPOSITORY_ROOT}/src/frontend/common/ycruncher.c"
            "${REPOSITORY_ROOT}/src/frontend/common/ycruncher_facade.c"
            "${REPOSITORY_ROOT}/src/frontend/common/buttons.c"
            "${REPOSITORY_ROOT}/src/ipc/worker.c"
            "${REPOSITORY_ROOT}/src/ipc/transport.c"
            "${X3D_BUILD_DIR}/xui.c"
        )
        target_include_directories(qt6-visual-test
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}"
                "${CMAKE_CURRENT_SOURCE_DIR}/lib"
                "${CMAKE_CURRENT_SOURCE_DIR}/pages"
                "${CMAKE_CURRENT_SOURCE_DIR}/popups"
                "${CMAKE_CURRENT_SOURCE_DIR}/sni"
                "${X3D_BUILD_DIR}"
                "${REPOSITORY_ROOT}/include"
                "${REPOSITORY_ROOT}/src/frontend/common"
                "${REPOSITORY_ROOT}/src/frontend/common/cards"
        )
        target_compile_definitions(qt6-visual-test
            PRIVATE
                GUI_BUILD
                LIBC_NO_BOOTSTRAP
                PACKAGE_VERSION_STR="${X3D_PACKAGE_VERSION}"
                DIR_BIN="${X3D_DIR_BIN}"
                DEV_BUILD_ENABLED=1
                YCRUNCHER_BUILD_VERIFIED=1
                _GNU_SOURCE
        )
        target_link_libraries(qt6-visual-test
            PRIVATE Qt6::Widgets Qt6::Test)
        if(TARGET LayerShellQt::Interface)
            target_link_libraries(qt6-visual-test PRIVATE LayerShellQt::Interface)
            target_compile_definitions(qt6-visual-test PRIVATE HAVE_LAYER_SHELL_QT=1)
        endif()
        target_compile_options(qt6-visual-test
            PRIVATE
                -Wall
                -Wextra
                -Wpedantic
                $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>
        )
        add_test(NAME qt6-visual COMMAND qt6-visual-test)
        set_tests_properties(qt6-visual PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()
