cmake_minimum_required(VERSION 3.31)

project(DramaEditor
    VERSION 0.7.1
    DESCRIPTION "AIGC short-drama editor (magnetic timeline MVP)"
    LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Global toolchain contract (spec section 10)
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if (MSVC)
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus /EHsc)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(DRAMAEDITOR_BUILD_TESTS    "Build unit tests"                       ON)
option(DRAMAEDITOR_BUILD_QT_APP   "Build the Qt/QML desktop application"   ON)
option(DRAMAEDITOR_WITH_SQLITE3   "Link SQLite3 into the storage layer"    OFF)
option(DRAMAEDITOR_WITH_FFMPEG    "Link FFmpeg into the media layer"       OFF)
option(EDITOR_BUILD_MCP           "Build the Go MCP bridge (editor-mcp)"   ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(DramaEditorDeps)

# ---------------------------------------------------------------------------
# Libraries. Dependency direction is enforced per-target:
#   domain            -> nothing (pure C++20)
#   storage_sqlite    -> domain
#   media             -> domain
#   ipc               -> domain
#   app_services      -> domain, storage_sqlite (behind an interface)
#   apps/editor       -> app_services, ipc, media (Qt adapter layer only)
# ---------------------------------------------------------------------------
add_subdirectory(libs/domain)
add_subdirectory(libs/storage_sqlite)
add_subdirectory(libs/media)
add_subdirectory(libs/ipc)
add_subdirectory(libs/app_services)

if (DRAMAEDITOR_BUILD_QT_APP)
    add_subdirectory(apps/editor)
endif()

add_subdirectory(apps/media-worker)
if (TARGET DramaEditor)
    set_target_properties(DramaEditor drama-media-worker PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_dependencies(DramaEditor drama-media-worker)
endif()

if (DRAMAEDITOR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if (EDITOR_BUILD_MCP)
    include(McpBridge)
endif()

# ---------------------------------------------------------------------------
# Install / packaging staging (windeployqt runs against this prefix)
# ---------------------------------------------------------------------------
install(TARGETS drama_domain drama_app_services
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib)

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/contracts/mcp/v1/tools.json"
    DESTINATION share/dramaeditor/contracts)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/docs"
    DESTINATION share/dramaeditor
    FILES_MATCHING PATTERN "*.md")
