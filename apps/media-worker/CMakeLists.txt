if (NOT DRAMAEDITOR_QT_AVAILABLE)
    message(STATUS "apps/media-worker still builds without Qt")
endif()

# Deliberately Qt-free: the worker must stay a thin process that links only the
# media layer, so a codec crash cannot propagate into the UI process.
add_executable(drama-media-worker src/main.cpp)
target_link_libraries(drama-media-worker PRIVATE drama_media)
if (WIN32)
    target_sources(drama-media-worker PRIVATE src/ExportSmokeWindows.cpp src/ExportPlanCommand.cpp)
    target_compile_definitions(drama-media-worker PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(drama-media-worker PRIVATE drama_app_services drama_storage_sqlite shell32)
endif()
set_target_properties(drama-media-worker PROPERTIES OUTPUT_NAME "DramaMediaWorker")
drama_apply_warnings(drama-media-worker)

install(TARGETS drama-media-worker RUNTIME DESTINATION bin)
