add_library(drama_storage_sqlite STATIC
    src/SqliteProjectRepository.cpp)

target_link_libraries(drama_storage_sqlite PUBLIC drama_domain)
target_include_directories(drama_storage_sqlite PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

if (TARGET drama_sqlite3)
    target_link_libraries(drama_storage_sqlite PRIVATE drama_sqlite3)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/migrations/0001_init.sql" DRAMA_INITIAL_SCHEMA)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS migrations/0001_init.sql)
    configure_file(src/InitialSchema.h.in generated/InitialSchema.h @ONLY)
    target_include_directories(drama_storage_sqlite PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
endif()

drama_apply_warnings(drama_storage_sqlite)
