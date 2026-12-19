cmake_minimum_required(VERSION 3.28)
project(amaori VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(SDL2 CONFIG REQUIRED)
find_package(SDL2_image CONFIG REQUIRED)
find_package(SDL2_ttf CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(amaori_core src/desktop.cpp src/library.cpp src/theme.cpp)
target_include_directories(amaori_core PUBLIC include)
target_link_libraries(amaori_core PRIVATE nlohmann_json::nlohmann_json)

add_library(amaori_ui src/input.cpp src/renderer.cpp src/desktop_view.cpp
    src/library_view.cpp)
target_compile_definitions(amaori_ui PUBLIC SDL_MAIN_HANDLED NOMINMAX)
target_link_libraries(amaori_ui PUBLIC amaori_core SDL2::SDL2
    SDL2_image::SDL2_image SDL2_ttf::SDL2_ttf)

add_executable(amaori src/main.cpp)
target_link_libraries(amaori PRIVATE amaori_ui)
add_custom_command(TARGET amaori POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:amaori>/assets")
if(WIN32)
    target_link_libraries(amaori PRIVATE comdlg32)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(amaori_preview tests/preview.cpp)
    target_link_libraries(amaori_preview PRIVATE amaori_ui)
    file(COPY themes assets examples DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME preview COMMAND amaori_preview)
    set_tests_properties(preview PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_executable(amaori_tests tests/desktop.cpp)
    target_link_libraries(amaori_tests PRIVATE amaori_core)
    add_test(NAME desktop COMMAND amaori_tests
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
