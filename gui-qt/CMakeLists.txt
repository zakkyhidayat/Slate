cmake_minimum_required(VERSION 3.22)
project(uscreen-gui VERSION 1.2.15 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

add_executable(uscreen-gui src/main.cpp icons.qrc)
target_compile_definitions(uscreen-gui PRIVATE USCREEN_VERSION="${PROJECT_VERSION}")
target_link_libraries(uscreen-gui PRIVATE Qt6::Widgets Qt6::Network)

# Tray and window pictures are compiled in from icons.qrc (see that file).
