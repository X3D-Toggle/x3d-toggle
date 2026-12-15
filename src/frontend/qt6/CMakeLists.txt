cmake_minimum_required(VERSION 3.22)

project(x3d-toggle-gui
    VERSION 2.2.0
    DESCRIPTION "Qt6 desktop dashboard for X3D Toggle"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
include(GNUInstallDirs)

add_executable(x3d-toggle-gui
    lib/main.cpp
    lib/view.hpp
    lib/view.cpp
)

target_link_libraries(x3d-toggle-gui PRIVATE
    Qt6::Widgets
)

target_compile_options(x3d-toggle-gui PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

install(TARGETS x3d-toggle-gui
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)