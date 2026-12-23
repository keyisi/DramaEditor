add_library(drama_app_services STATIC
    src/EditorService.cpp
    src/SavedPrimaryEdit.cpp)

target_link_libraries(drama_app_services PUBLIC drama_domain PRIVATE drama_storage_sqlite)
target_include_directories(drama_app_services PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

drama_apply_warnings_as_errors(drama_app_services)

add_library(DramaEditor::AppServices ALIAS drama_app_services)
