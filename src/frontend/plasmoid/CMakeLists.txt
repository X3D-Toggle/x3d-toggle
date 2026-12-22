cmake_minimum_required(VERSION 3.21)

project(x3d_toggle_plasmoid VERSION 2.2.0 LANGUAGES C CXX)

include(GNUInstallDirs)
include(CTest)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Qml)

get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(X3D_BUILD_DIR "${REPOSITORY_ROOT}/build" CACHE PATH "Path to generated X3D Toggle build files")

if(NOT EXISTS "${X3D_BUILD_DIR}/xui.c")
    message(FATAL_ERROR "Generated ${X3D_BUILD_DIR}/xui.c not found. Run 'make framework' first.")
endif()

set(COMMON_C_SOURCES
    "${REPOSITORY_ROOT}/src/frontend/common/model.c"
    "${REPOSITORY_ROOT}/src/frontend/common/sni_core.c"
    "${REPOSITORY_ROOT}/src/ipc/worker.c"
    "${REPOSITORY_ROOT}/src/ipc/transport.c"
    "${X3D_BUILD_DIR}/xui.c"
)

set(COMMON_INCLUDE_DIRS
    "${X3D_BUILD_DIR}"
    "${REPOSITORY_ROOT}/include"
    "${REPOSITORY_ROOT}/src/frontend/common"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugin"
)

set(QML_PLUGIN_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/org/x3dtoggle/ipc")

add_library(x3dtoggle_ipc_plugin MODULE
    plugin/plugin.cpp
    plugin/plasmoid_ipc_bridge.cpp
    plugin/plasmoid_ipc_bridge.hpp
    ${COMMON_C_SOURCES}
)

set_target_properties(x3dtoggle_ipc_plugin PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${QML_PLUGIN_BUILD_DIR}"
)

target_include_directories(x3dtoggle_ipc_plugin PRIVATE ${COMMON_INCLUDE_DIRS})
target_compile_definitions(x3dtoggle_ipc_plugin PRIVATE
    _GNU_SOURCE
    GUI_BUILD
    LIBC_NO_BOOTSTRAP
)
target_link_libraries(x3dtoggle_ipc_plugin PRIVATE
    Qt6::Core
    Qt6::Qml
    m
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/plugin/qmldir"
    "${QML_PLUGIN_BUILD_DIR}/qmldir"
    COPYONLY
)

set(QML_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/qt6/qml/org/x3dtoggle/ipc")
set(PLASMOID_INSTALL_DIR "${CMAKE_INSTALL_DATADIR}/plasma/plasmoids/org.x3dtoggle.plasmoid")

install(TARGETS x3dtoggle_ipc_plugin
    LIBRARY DESTINATION "${QML_INSTALL_DIR}"
)
install(FILES plugin/qmldir
    DESTINATION "${QML_INSTALL_DIR}"
)
install(FILES metadata.json
    DESTINATION "${PLASMOID_INSTALL_DIR}"
)
install(FILES
    contents/ui/main.qml
    contents/ui/CompactRepresentation.qml
    contents/ui/FullRepresentation.qml
    contents/ui/configGeneral.qml
    DESTINATION "${PLASMOID_INSTALL_DIR}/contents/ui"
)
install(FILES
    contents/config/main.xml
    contents/config/config.qml
    DESTINATION "${PLASMOID_INSTALL_DIR}/contents/config"
)

if(BUILD_TESTING)
    add_executable(plasmoid_ipc_test
        tests/plasmoid_ipc_test.cpp
        plugin/plasmoid_ipc_bridge.cpp
        plugin/plasmoid_ipc_bridge.hpp
        ${COMMON_C_SOURCES}
    )
    target_include_directories(plasmoid_ipc_test PRIVATE ${COMMON_INCLUDE_DIRS})
    target_compile_definitions(plasmoid_ipc_test PRIVATE
        _GNU_SOURCE
        GUI_BUILD
        LIBC_NO_BOOTSTRAP
        X3D_PLASMOID_QML_IMPORT_DIR="${CMAKE_CURRENT_BINARY_DIR}"
        X3D_PLASMOID_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(plasmoid_ipc_test PRIVATE
        Qt6::Core
        Qt6::Qml
        m
    )
    add_dependencies(plasmoid_ipc_test x3dtoggle_ipc_plugin)
    add_test(NAME plasmoid_ipc_test COMMAND plasmoid_ipc_test)
endif()
