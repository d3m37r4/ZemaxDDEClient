include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

include(GoogleTest)

set(TEST_SOURCES
    test_settings.cpp
    test_operation_monitor.cpp
    test_surface_map.cpp
    test_shortcuts.cpp
    test_input_validation.cpp
    test_gui_utils.cpp
    test_plot_image_export.cpp
    test_log_time_filter.cpp
    test_log_filter_util.cpp
    test_log_record_filter.cpp
    test_layout_snapshot.cpp
    test_dde_utils.cpp
    test_placement_geometry.cpp
    test_font_catalog.cpp
    test_update_version.cpp
    test_i18n.cpp
    test_locale_pack.cpp
    test_clipboard_table.cpp
)

set(TEST_LIB_SOURCES
    ${CMAKE_SOURCE_DIR}/src/app/settings.cpp
    ${CMAKE_SOURCE_DIR}/src/dde/operation_monitor.cpp
    ${CMAKE_SOURCE_DIR}/src/dde/utils.cpp
    ${CMAKE_SOURCE_DIR}/src/app/services/operation_monitor_service.cpp
    ${CMAKE_SOURCE_DIR}/src/app/compute/surface_map.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/plot_image_export_util.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/log_time_filter.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/log_filter_util.cpp
    ${CMAKE_SOURCE_DIR}/src/logger/log_record_filter.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/layout_snapshot.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/placement_geometry.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/font_catalog.cpp
    ${CMAKE_SOURCE_DIR}/src/gui/update_version_util.cpp
    ${CMAKE_SOURCE_DIR}/src/i18n/translator.cpp
    ${CMAKE_SOURCE_DIR}/src/i18n/locale_pack.cpp
)

add_executable(tests ${TEST_SOURCES} ${TEST_LIB_SOURCES})

target_include_directories(tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/gui
    ${CMAKE_SOURCE_DIR}/src/lib/json/single_include
)

target_link_libraries(tests PRIVATE GTest::gtest_main)

target_compile_options(tests PRIVATE
    -Wall -Wextra
    -DUNICODE -D_UNICODE
)

# Lets the tests validate the shipped locale catalogs in the source tree.
target_compile_definitions(tests PRIVATE
    TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

gtest_discover_tests(tests)
