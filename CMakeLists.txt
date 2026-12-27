cmake_minimum_required(VERSION 3.24)
project(APITester VERSION 4.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Optimization & warning defaults
if(MSVC)
    add_compile_options(/W3 /utf-8 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Network
    WebSockets
    Qml
    Concurrent
)

find_package(CURL REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)
find_package(yaml-cpp QUIET)

# Optional WebView2 (Windows) - loaded dynamically via WebView2Loader.dll
set(HAS_WEBVIEW2 OFF)
if(WIN32)
    find_path(WEBVIEW2_INCLUDE_DIR WebView2.h
        PATHS
            "${CMAKE_PREFIX_PATH}/include"
            "C:/msys64/ucrt64/include"
            "C:/msys64/ucrt64/include/webview2"
    )
    if(WEBVIEW2_INCLUDE_DIR)
        set(HAS_WEBVIEW2 ON)
        message(STATUS "WebView2 headers found: ${WEBVIEW2_INCLUDE_DIR} (dynamic loader)")
    else()
        message(STATUS "WebView2 SDK not found - Web Runner will use fallback view")
    endif()
endif()

set(CORE_SOURCES
    src/core/models.hpp
    src/core/models.cpp
    src/core/secret_vault.hpp
    src/core/secret_vault.cpp
    src/core/auth_tools.hpp
    src/core/auth_tools.cpp
    src/core/request_engine.hpp
    src/core/request_engine.cpp
    src/core/scripts.hpp
    src/core/scripts.cpp
    src/core/codegen.hpp
    src/core/codegen.cpp
    src/core/importers.hpp
    src/core/importers.cpp
    src/core/runner.hpp
    src/core/runner.cpp
    src/core/mock_server.hpp
    src/core/mock_server.cpp
    src/core/docs_exporter.hpp
    src/core/docs_exporter.cpp
    src/core/json_schema.hpp
    src/core/json_schema.cpp
    src/core/load_tester.hpp
    src/core/load_tester.cpp
    src/core/request_diff.hpp
    src/core/request_diff.cpp
    src/core/monitor.hpp
    src/core/monitor.cpp
    src/core/mqtt_client.hpp
    src/core/mqtt_client.cpp
    src/core/grpc_client.hpp
    src/core/grpc_client.cpp
    src/core/openapi_sync.hpp
    src/core/openapi_sync.cpp
    src/core/workspace_manager.hpp
    src/core/workspace_manager.cpp
    src/cli/cli_runner.hpp
    src/cli/cli_runner.cpp
)

set(UI_SOURCES
    src/ui/theme.hpp
    src/ui/theme.cpp
    src/ui/icon.hpp
    src/ui/icon.cpp
    src/ui/dialogs.hpp
    src/ui/dialogs.cpp
    src/ui/fluent_icons.hpp
    src/ui/fluent_icons.cpp
    src/ui/toggle_switch.hpp
    src/ui/toggle_switch.cpp
    src/ui/validators.hpp
    src/ui/validators.cpp
    src/ui/loading_overlay.hpp
    src/ui/loading_overlay.cpp
    src/ui/editor.hpp
    src/ui/editor.cpp
    src/ui/key_value_table.hpp
    src/ui/key_value_table.cpp
    src/ui/var_line_edit.hpp
    src/ui/var_line_edit.cpp
    src/ui/console_drawer.hpp
    src/ui/console_drawer.cpp
    src/ui/collection_tab.hpp
    src/ui/collection_tab.cpp
    src/ui/command_palette.hpp
    src/ui/command_palette.cpp
    src/ui/global_search.hpp
    src/ui/global_search.cpp
    src/ui/toast.hpp
    src/ui/toast.cpp
    src/ui/welcome_tab.hpp
    src/ui/welcome_tab.cpp
    src/ui/code_dialog.hpp
    src/ui/code_dialog.cpp
    src/ui/env_dialog.hpp
    src/ui/env_dialog.cpp
    src/ui/cookie_dialog.hpp
    src/ui/cookie_dialog.cpp
    src/ui/jwt_dialog.hpp
    src/ui/jwt_dialog.cpp
    src/ui/mock_server_dialog.hpp
    src/ui/mock_server_dialog.cpp
    src/ui/load_test_dialog.hpp
    src/ui/load_test_dialog.cpp
    src/ui/request_compare_dialog.hpp
    src/ui/request_compare_dialog.cpp
    src/ui/monitor_dialog.hpp
    src/ui/monitor_dialog.cpp
    src/ui/mqtt_tab.hpp
    src/ui/mqtt_tab.cpp
    src/ui/grpc_tab.hpp
    src/ui/grpc_tab.cpp
    src/ui/openapi_editor_dialog.hpp
    src/ui/openapi_editor_dialog.cpp
    src/ui/diff_dialog.hpp
    src/ui/diff_dialog.cpp
    src/ui/runner_dialog.hpp
    src/ui/runner_dialog.cpp
    src/ui/settings_dialog.hpp
    src/ui/settings_dialog.cpp
    src/ui/response_viewer.hpp
    src/ui/response_viewer.cpp
    src/ui/sandboxed_preview.hpp
    src/ui/sandboxed_preview.cpp
    src/ui/sidebar.hpp
    src/ui/sidebar.cpp
    src/ui/request_tab.hpp
    src/ui/request_tab.cpp
    src/ui/websocket_tab.hpp
    src/ui/websocket_tab.cpp
    src/ui/web_runner.hpp
    src/ui/web_runner.cpp
    src/ui/main_window.hpp
    src/ui/main_window.cpp
)

set(APP_RC "")
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/app.rc")
    set(APP_RC src/resources/app.rc)
endif()

qt_add_executable(APITester WIN32
    src/main.cpp
    src/resources/icons.qrc
    ${APP_RC}
    ${CORE_SOURCES}
    ${UI_SOURCES}
)

target_include_directories(APITester PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(APITester PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::WebSockets
    Qt6::Qml
    Qt6::Concurrent
    CURL::libcurl
    nlohmann_json::nlohmann_json
)

target_compile_definitions(APITester PRIVATE JSON_USE_IMPLICIT_CONVERSIONS=0)

if(yaml-cpp_FOUND)
    target_link_libraries(APITester PRIVATE yaml-cpp::yaml-cpp)
    target_compile_definitions(APITester PRIVATE HAS_YAML_CPP=1)
    message(STATUS "yaml-cpp found: YAML OpenAPI/Swagger imports enabled")
else()
    message(STATUS "yaml-cpp not found: YAML OpenAPI/Swagger imports disabled")
endif()

if(HAS_WEBVIEW2)
    target_include_directories(APITester PRIVATE "${WEBVIEW2_INCLUDE_DIR}")
    target_link_libraries(APITester PRIVATE ole32 oleaut32 uuid shlwapi user32 gdi32 shell32 dwmapi crypt32)
    target_compile_definitions(APITester PRIVATE HAS_WEBVIEW2=1 WIN32_LEAN_AND_MEAN NOMINMAX)
elseif(WIN32)
    target_link_libraries(APITester PRIVATE shell32 ole32 user32 dwmapi crypt32)
    target_compile_definitions(APITester PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

# Embed Qt resource-free app properties
set_target_properties(APITester PROPERTIES
    OUTPUT_NAME "APITester"
    WIN32_EXECUTABLE ON
)

install(TARGETS APITester RUNTIME DESTINATION .)

# Dedicated console-subsystem CLI binary for clean stdout/stderr/ANSI output in CMD/PowerShell/CI
qt_add_executable(APITesterCLI
    src/cli/main.cpp
    ${CORE_SOURCES}
)
target_include_directories(APITesterCLI PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(APITesterCLI PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Qml
    Qt6::Concurrent
    CURL::libcurl
    nlohmann_json::nlohmann_json
)
target_compile_definitions(APITesterCLI PRIVATE JSON_USE_IMPLICIT_CONVERSIONS=0)
if(yaml-cpp_FOUND)
    target_link_libraries(APITesterCLI PRIVATE yaml-cpp::yaml-cpp)
    target_compile_definitions(APITesterCLI PRIVATE HAS_YAML_CPP=1)
endif()
if(WIN32)
    target_link_libraries(APITesterCLI PRIVATE crypt32)
endif()
set_target_properties(APITesterCLI PROPERTIES
    OUTPUT_NAME "APITesterCLI"
    WIN32_EXECUTABLE OFF
)
install(TARGETS APITesterCLI RUNTIME DESTINATION .)

# Automated unit & integration test suite (CTest)
option(BUILD_TESTS "Build automated core test suite" ON)
if(BUILD_TESTS)
    enable_testing()
    qt_add_executable(APITesterTests
        tests/test_main.cpp
        ${CORE_SOURCES}
    )
    target_include_directories(APITesterTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(APITesterTests PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Qml
        Qt6::Concurrent
        CURL::libcurl
        nlohmann_json::nlohmann_json
    )
    target_compile_definitions(APITesterTests PRIVATE JSON_USE_IMPLICIT_CONVERSIONS=0)
    if(yaml-cpp_FOUND)
        target_link_libraries(APITesterTests PRIVATE yaml-cpp::yaml-cpp)
        target_compile_definitions(APITesterTests PRIVATE HAS_YAML_CPP=1)
    endif()
    if(WIN32)
        target_link_libraries(APITesterTests PRIVATE crypt32)
    endif()
    add_test(NAME APITesterTests COMMAND APITesterTests)
endif()
