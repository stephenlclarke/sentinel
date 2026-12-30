cmake_minimum_required(VERSION 3.20)
project(sentinel LANGUAGES C CXX OBJCXX)
set(CMAKE_POLICY_DEFAULT_CMP0177 NEW)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 17)
find_package(SQLite3 REQUIRED)
if(NOT TARGET SQLite3::SQLite3)
    add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_subdirectory("${LVGL_DIR}" lvgl EXCLUDE_FROM_ALL)
target_include_directories(lvgl PUBLIC "${ROOT}/include")
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE=1)

add_executable(sentinel-sim MACOSX_BUNDLE main.cpp results.cpp mac_radio.mm journal.cpp "${ROOT}/src/display.cpp")
set_source_files_properties(mac_radio.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
set_target_properties(sentinel-sim PROPERTIES OUTPUT_NAME "Sentinel"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.stephenlclarke.sentinel.simulator"
    MACOSX_BUNDLE_BUNDLE_VERSION "1"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1.0"
    MACOSX_BUNDLE_BUNDLE_NAME "Sentinel")
target_link_libraries(sentinel-sim PRIVATE lvgl PkgConfig::SDL2 SQLite3::SQLite3
    "-framework CoreWLAN" "-framework CoreBluetooth" "-framework CoreLocation" "-framework Foundation")
if(APPLE)
    target_link_libraries(sentinel-sim PRIVATE "-framework CoreGraphics" "-framework CoreFoundation")
    add_custom_command(TARGET sentinel-sim POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_BUNDLE_DIR:sentinel-sim>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/sign.cmake"
        VERBATIM)
endif()
target_compile_options(sentinel-sim PRIVATE -Wall -Wextra -Werror)

enable_testing()
add_executable(outbox-test "${ROOT}/test/outbox.cpp")
target_include_directories(outbox-test PRIVATE "${ROOT}/include")
target_compile_options(outbox-test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME outbox COMMAND outbox-test)
add_executable(journal-test "${ROOT}/test/journal.cpp" journal.cpp)
target_include_directories(journal-test PRIVATE "${ROOT}/include" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(journal-test PRIVATE SQLite3::SQLite3)
target_compile_options(journal-test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME journal COMMAND journal-test)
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
