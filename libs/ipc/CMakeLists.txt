add_library(drama_ipc STATIC
    src/Frame.cpp
    src/PipeServer.cpp)

target_link_libraries(drama_ipc PUBLIC drama_domain)
target_include_directories(drama_ipc PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

if (WIN32)
    target_link_libraries(drama_ipc PRIVATE advapi32)
endif()

drama_apply_warnings(drama_ipc)
