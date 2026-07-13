cmake_minimum_required(VERSION 3.16)
project(port-manager CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)

# --- FTXUI: TUI ---
FetchContent_Declare(
  ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI
  GIT_TAG        v5.0.0
)
FetchContent_MakeAvailable(ftxui)

# --- nlohmann/json: cabecera única para persistir la caché ---
FetchContent_Declare(
  json_hpp
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp
  DOWNLOAD_NO_EXTRACT TRUE
)
FetchContent_MakeAvailable(json_hpp)

add_executable(port-manager
  src/main.cpp
  src/scanner.cpp
  src/cache.cpp
  src/actions.cpp
)

target_include_directories(port-manager PRIVATE ${json_hpp_SOURCE_DIR})

target_link_libraries(port-manager PRIVATE
  ftxui::screen
  ftxui::dom
  ftxui::component
)
