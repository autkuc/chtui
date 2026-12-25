cmake_minimum_required(VERSION 3.20)
project(chtui VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

include(FetchContent)
FetchContent_Declare(
  ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
  GIT_TAG v7.0.3
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(ftxui)

add_executable(chtui
  src/main.cpp
  src/perms.cpp
  src/owner.cpp
  src/ui.cpp
)

target_link_libraries(chtui PRIVATE ftxui::ftxui)
target_compile_definitions(chtui PRIVATE CHTUI_VERSION="${PROJECT_VERSION}")
target_compile_options(chtui PRIVATE -Wall -Wextra -Wpedantic)
install(TARGETS chtui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
