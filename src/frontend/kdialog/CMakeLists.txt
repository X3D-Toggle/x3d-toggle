cmake_minimum_required(VERSION 3.22)

project(x3d-toggle-kde-surfaces
    VERSION 2.2.0
    DESCRIPTION "Bounded KDialog and Plasma tray surfaces for X3D Toggle"
    LANGUAGES C CXX
)

include(CTest)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core)

get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(X3D_BUILD_DIR "${REPOSITORY_ROOT}/build" CACHE PATH
    "X3D Toggle generated build output directory")

set(PHASE_COMMON_SOURCES
    "${REPOSITORY_ROOT}/src/frontend/common/model.c"
    "${REPOSITORY_ROOT}/src/frontend/common/buttons.c"
    "${REPOSITORY_ROOT}/src/frontend/common/sni_core.c"
    "${REPOSITORY_ROOT}/src/frontend/common/cards/cards.c"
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
    "${REPOSITORY_ROOT}/src/ipc/worker.c"
    "${REPOSITORY_ROOT}/src/ipc/transport.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/format_bridge.cpp"
)

add_library(phase7_frontend_common STATIC ${PHASE_COMMON_SOURCES})
target_include_directories(phase7_frontend_common
    BEFORE
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/sni"
        "${CMAKE_CURRENT_SOURCE_DIR}/compat"
        "${X3D_BUILD_DIR}"
        "${REPOSITORY_ROOT}/include"
        "${REPOSITORY_ROOT}/src/frontend/common"
        "${REPOSITORY_ROOT}/src/frontend/common/cards"
)
target_compile_definitions(phase7_frontend_common
    PUBLIC
        GUI_BUILD
        LIBC_NO_BOOTSTRAP
        DEV_BUILD_ENABLED=0
        _GNU_SOURCE
)
target_compile_options(phase7_frontend_common
    PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -ffunction-sections
        -fdata-sections
)

add_executable(x3d-toggle-kdialog qt_kdialog.cpp)
target_link_libraries(x3d-toggle-kdialog
    PRIVATE
        phase7_frontend_common
        Qt6::Core
)
target_compile_options(x3d-toggle-kdialog PRIVATE -Wall -Wextra -Wpedantic)
target_link_options(x3d-toggle-kdialog PRIVATE
    LINKER:--gc-sections LINKER:-z,relro,-z,now)
install(TARGETS x3d-toggle-kdialog RUNTIME DESTINATION bin)

add_executable(x3d-sni sni/sni_launcher.c)
target_include_directories(x3d-sni
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/sni"
        "${REPOSITORY_ROOT}/include"
)
target_compile_definitions(x3d-sni
    PRIVATE
        GUI_BUILD
        LIBC_NO_BOOTSTRAP
        _GNU_SOURCE
)
target_compile_options(x3d-sni PRIVATE -Wall -Wextra -Wpedantic)
target_link_options(x3d-sni PRIVATE
    LINKER:--gc-sections LINKER:-z,relro,-z,now)
install(TARGETS x3d-sni RUNTIME DESTINATION bin)

set(X3D_TESTS_DIR "${REPOSITORY_ROOT}/extras/dev/dev-toolsets/tests")
if(BUILD_TESTING AND EXISTS "${X3D_TESTS_DIR}/kdialog_sni_test.cpp")
    add_executable(kdialog-sni-test
        "${X3D_TESTS_DIR}/kdialog_sni_test.cpp"
        qt_kdialog.cpp
        sni/sni_launcher.c
    )
    target_include_directories(kdialog-sni-test
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/sni"
    )
    target_compile_definitions(kdialog-sni-test
        PRIVATE
            KDIALOG_HELPER_NO_MAIN
            SNI_LAUNCHER_NO_MAIN
            PHASE7_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(kdialog-sni-test
        PRIVATE
            phase7_frontend_common
            Qt6::Core
    )
    target_compile_options(
        kdialog-sni-test PRIVATE -Wall -Wextra -Wpedantic)
    target_link_options(
        kdialog-sni-test PRIVATE LINKER:--gc-sections)
    add_test(NAME kdialog-sni COMMAND kdialog-sni-test)
endif()
