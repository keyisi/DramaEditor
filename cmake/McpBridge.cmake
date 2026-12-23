# Builds apps/mcp-bridge (Go, official MCP Go SDK) into editor-mcp.exe.
# The user never needs a Go toolchain: the binary ships signed with the app.

include_guard(GLOBAL)

find_program(GO_EXECUTABLE go)
set(DRAMA_MCP_OUTPUT "${CMAKE_BINARY_DIR}/bin/editor-mcp${CMAKE_EXECUTABLE_SUFFIX}")

if (NOT GO_EXECUTABLE)
    message(WARNING
        "Go toolchain not found. Skipping editor-mcp bridge build. "
        "Install Go (build machine only) or configure with -DEDITOR_BUILD_MCP=OFF.")
    return()
endif()

add_custom_target(editor_mcp_bridge ALL
    COMMAND ${CMAKE_COMMAND} -E echo "Building editor-mcp (Go)..."
    COMMAND ${GO_EXECUTABLE} build -trimpath -o "${DRAMA_MCP_OUTPUT}" ./cmd/editor-mcp
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/apps/mcp-bridge"
    COMMENT "go build editor-mcp"
    VERBATIM)

install(PROGRAMS "${DRAMA_MCP_OUTPUT}" DESTINATION bin OPTIONAL)
