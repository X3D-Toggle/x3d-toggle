cmake_minimum_required(VERSION 3.22)
project(x3d_toggle_sandbox VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(X3D_ENABLE_WORKBENCH "Build synthetic Workbench mock sysfs/eBPF backend" ON)
option(X3D_ENABLE_LANDLOCK "Enable Linux Landlock LSM post-init confinement" ON)
option(ENABLE_SANITIZERS "Enable ASan/UBSan instrumentation" OFF)

include(CTest)

set(X3D_MAIN_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../include")
set(X3D_MAIN_LIBC_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/core/libc.c")

add_library(x3d_sandbox_warnings INTERFACE)
target_compile_options(x3d_sandbox_warnings INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
    -Wshadow
    $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes>
)

add_library(x3d_sandbox_sanitizers INTERFACE)
if(ENABLE_SANITIZERS)
    target_compile_options(x3d_sandbox_sanitizers INTERFACE
        -fsanitize=address,undefined
        -fno-omit-frame-pointer
    )
    target_link_options(x3d_sandbox_sanitizers INTERFACE
        -fsanitize=address,undefined
        -fno-omit-frame-pointer
    )
endif()

set(X3D_SANDBOX_CORE_SOURCES
    src/x3d_libc_util.c
    src/x3d_runtime_ctx.c
    src/linux_backend.c
    src/daemon/security/landlock.c
    src/daemon/security/bwrap_spawn.c
)
if(X3D_ENABLE_WORKBENCH)
    list(APPEND X3D_SANDBOX_CORE_SOURCES
        src/workbench/mock_sysfs.c
        src/workbench/mock_ebpf.c
    )
endif()

add_library(x3d_sandbox_core STATIC ${X3D_SANDBOX_CORE_SOURCES})
set_target_properties(x3d_sandbox_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
target_include_directories(x3d_sandbox_core PUBLIC
    ${X3D_MAIN_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src/daemon
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_definitions(x3d_sandbox_core
    PUBLIC
        _GNU_SOURCE
        SYSTEM_LIBC_BUILD
        LIBC_NO_BOOTSTRAP
    PRIVATE
        X3D_DEFAULT_BUILD_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugins"
)
if(X3D_ENABLE_WORKBENCH)
    target_compile_definitions(x3d_sandbox_core PUBLIC X3D_ENABLE_WORKBENCH=1)
endif()
if(X3D_ENABLE_LANDLOCK)
    target_compile_definitions(x3d_sandbox_core PUBLIC X3D_ENABLE_LANDLOCK=1)
endif()
target_link_libraries(x3d_sandbox_core
    PRIVATE x3d_sandbox_warnings
    PUBLIC x3d_sandbox_sanitizers
)

add_executable(x3d-toggled
    src/daemon/x3d_toggled.c
)
set_target_properties(x3d-toggled PROPERTIES
    BUILD_RPATH "\$ORIGIN;\$ORIGIN/../lib"
    BUILD_RPATH_USE_ORIGIN ON
)
target_link_libraries(x3d-toggled PRIVATE
    x3d_sandbox_core
    x3d_sandbox_warnings
    x3d_sandbox_sanitizers
)

# Pure freestanding daemon built directly against main/src/core/libc.c
# with zero external shared libraries (-nostdlib -fno-builtin).
set(X3D_FREESTANDING_SOURCES
    ${X3D_MAIN_LIBC_SRC}
    src/freestanding_stubs.c
    ${X3D_SANDBOX_CORE_SOURCES}
    src/daemon/x3d_toggled.c
)
add_executable(x3d-toggled-freestanding ${X3D_FREESTANDING_SOURCES})
set_target_properties(x3d-toggled-freestanding PROPERTIES
    BUILD_RPATH "\$ORIGIN;\$ORIGIN/../lib"
    BUILD_RPATH_USE_ORIGIN ON
)
target_include_directories(x3d-toggled-freestanding PRIVATE
    ${X3D_MAIN_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src/daemon
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_definitions(x3d-toggled-freestanding PRIVATE
    X3D_DEFAULT_BUILD_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugins"
)
if(X3D_ENABLE_WORKBENCH)
    target_compile_definitions(x3d-toggled-freestanding PRIVATE X3D_ENABLE_WORKBENCH=1)
endif()
if(X3D_ENABLE_LANDLOCK)
    target_compile_definitions(x3d-toggled-freestanding PRIVATE X3D_ENABLE_LANDLOCK=1)
endif()
target_compile_options(x3d-toggled-freestanding PRIVATE
    -Wall
    -Wextra
    -Werror=implicit-function-declaration
    -fno-builtin
    -fno-stack-protector
    -fno-tree-loop-distribute-patterns
    -fPIE
)
set_source_files_properties(
    src/freestanding_stubs.c
    ${X3D_SANDBOX_CORE_SOURCES}
    src/daemon/x3d_toggled.c
    TARGET_DIRECTORY x3d-toggled-freestanding
    PROPERTIES COMPILE_OPTIONS "-Wpedantic;-Werror;-Wshadow;-Wstrict-prototypes"
)
target_link_options(x3d-toggled-freestanding PRIVATE
    -nostdlib
    -pie
    -Wl,-z,relro,-z,now
)

set(X3D_UX_BUILD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/frontend/ux/build")
set(X3D_UX_HOST_PATH "${X3D_UX_BUILD_DIR}/x3d-toggle-ux")

if(BUILD_TESTING)
    add_executable(test_runtime_ctx
        tests/test_runtime_ctx.c
    )
    target_link_libraries(test_runtime_ctx PRIVATE
        x3d_sandbox_core
        x3d_sandbox_warnings
        x3d_sandbox_sanitizers
    )
    add_test(NAME test_runtime_ctx COMMAND test_runtime_ctx)

    if(X3D_ENABLE_WORKBENCH)
        add_executable(test_workbench_e2e
            tests/test_workbench_e2e.c
        )
        target_compile_definitions(test_workbench_e2e PRIVATE
            X3D_TOGGLED_BIN="$<TARGET_FILE:x3d-toggled>"
        )
        if(EXISTS "${X3D_UX_HOST_PATH}")
            target_compile_definitions(test_workbench_e2e PRIVATE
                X3D_UX_HOST_BIN="${X3D_UX_HOST_PATH}"
                X3D_UX_PLUGIN_DIR="${X3D_UX_BUILD_DIR}"
            )
        endif()
        target_link_libraries(test_workbench_e2e PRIVATE
            x3d_sandbox_core
            x3d_sandbox_warnings
            x3d_sandbox_sanitizers
        )
        add_test(NAME test_workbench_e2e COMMAND test_workbench_e2e)
    endif()

    add_executable(test_immutable_overlay
        tests/test_immutable_overlay.c
    )
    target_compile_definitions(test_immutable_overlay PRIVATE
        X3D_TOGGLED_BIN="$<TARGET_FILE:x3d-toggled>"
        X3D_DEV_IMMUTABLE_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/scripts/dev-immutable.sh"
    )
    if(EXISTS "${X3D_UX_HOST_PATH}")
        target_compile_definitions(test_immutable_overlay PRIVATE
            X3D_UX_HOST_BIN="${X3D_UX_HOST_PATH}"
            X3D_UX_PLUGIN_DIR="${X3D_UX_BUILD_DIR}"
            X3D_UX_LSAN_SUPP="${X3D_UX_BUILD_DIR}/lsan_thirdparty.supp"
        )
    endif()
    target_link_libraries(test_immutable_overlay PRIVATE
        x3d_sandbox_core
        x3d_sandbox_warnings
        x3d_sandbox_sanitizers
    )
    add_test(NAME test_immutable_overlay COMMAND test_immutable_overlay)

    add_executable(test_security_isolated
        tests/test_security_isolated.c
    )
    target_compile_definitions(test_security_isolated PRIVATE
        X3D_TOGGLED_BIN="$<TARGET_FILE:x3d-toggled>"
        X3D_SYSTEMD_UNIT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/packaging/systemd/x3d-toggle.service"
    )
    target_link_libraries(test_security_isolated PRIVATE
        x3d_sandbox_core
        x3d_sandbox_warnings
        x3d_sandbox_sanitizers
    )
    add_test(NAME test_security_isolated COMMAND test_security_isolated)
endif()
