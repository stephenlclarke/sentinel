cmake_minimum_required(VERSION 3.20)
project(sentinel LANGUAGES C CXX)
set(CMAKE_POLICY_DEFAULT_CMP0177 NEW)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_subdirectory("${LVGL_DIR}" lvgl EXCLUDE_FROM_ALL)
target_include_directories(lvgl PUBLIC "${ROOT}/include")
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE=1)

add_executable(sentinel-sim MACOSX_BUNDLE main.cpp "${ROOT}/src/display.cpp")
set_target_properties(sentinel-sim PROPERTIES OUTPUT_NAME "Sentinel"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.stephenlclarke.sentinel.simulator"
    MACOSX_BUNDLE_BUNDLE_VERSION "1"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1.0"
    MACOSX_BUNDLE_BUNDLE_NAME "Sentinel")
target_link_libraries(sentinel-sim PRIVATE lvgl PkgConfig::SDL2)
if(APPLE)
    target_link_libraries(sentinel-sim PRIVATE "-framework CoreGraphics" "-framework CoreFoundation")
    add_custom_command(TARGET sentinel-sim POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_BUNDLE_DIR:sentinel-sim>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/sign.cmake"
        VERBATIM)
endif()
target_compile_options(sentinel-sim PRIVATE -Wall -Wextra -Werror)

enable_testing()
add_executable(journey-test "${ROOT}/test/journey.cpp")
target_include_directories(journey-test PRIVATE "${ROOT}/include")
target_compile_options(journey-test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME journey COMMAND journey-test)
add_executable(charger-test "${ROOT}/test/charger.cpp")
target_include_directories(charger-test PRIVATE "${ROOT}/include")
target_compile_options(charger-test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME charger COMMAND charger-test)
add_test(NAME touchscreen COMMAND sentinel-sim --test)
add_test(NAME renderer COMMAND sentinel-sim --render-test)
