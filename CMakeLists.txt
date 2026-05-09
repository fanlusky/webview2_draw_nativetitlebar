cmake_minimum_required(VERSION 3.25.0)

set(PROJECT_NAME "Webview2DrawNativetitlebar")

project(Webview2DrawNativetitlebar VERSION 1.0)

# Boost
set(Boost_ROOT "C:/Users/SonnyCalcr/scoop/apps/boost/current")
set (Boost_USE_STATIC_LIBS ON)
find_package(Boost)
include_directories(${Boost_INCLUDE_DIRS})

# fmt
find_package(fmt REQUIRED)

find_package(nlohmann_json CONFIG REQUIRED)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)


add_definitions(
    /D_UNICODE=1
    /DUNICODE=1
)

# add_definitions(
#     /DFANY_DEBUG=1
# )

include_directories("src/")

set(SRC_FILES
    "./src/main.cpp"
)

set(MY_EXECUTABLE_NAME "Webview2DrawNativetitlebar")

add_executable(${MY_EXECUTABLE_NAME} WIN32
    ${SRC_FILES}
)

target_link_libraries(${MY_EXECUTABLE_NAME}
    PRIVATE
    fmt::fmt
    nlohmann_json::nlohmann_json
)

# WebView2 loader (required for CreateCoreWebView2EnvironmentWithOptions)
set(WEBVIEW2_VCPKG_ROOT "${CMAKE_SOURCE_DIR}/build/vcpkg_installed/x64-windows")
set(WEBVIEW2_LOADER_RELEASE "${WEBVIEW2_VCPKG_ROOT}/lib/WebView2Loader.dll.lib")
set(WEBVIEW2_LOADER_DEBUG "${WEBVIEW2_VCPKG_ROOT}/debug/lib/WebView2Loader.dll.lib")
target_link_libraries(${PROJECT_NAME} PRIVATE
    $<$<CONFIG:Debug>:${WEBVIEW2_LOADER_DEBUG}>
    $<$<CONFIG:Release>:${WEBVIEW2_LOADER_RELEASE}>
)

# Ensure the loader DLL is next to the executable
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<$<CONFIG:Debug>:${WEBVIEW2_VCPKG_ROOT}/debug/bin/WebView2Loader.dll>
        $<$<CONFIG:Release>:${WEBVIEW2_VCPKG_ROOT}/bin/WebView2Loader.dll>
        $<TARGET_FILE_DIR:${PROJECT_NAME}>
)