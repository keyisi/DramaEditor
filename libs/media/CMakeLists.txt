add_library(drama_media STATIC
    src/PrimaryExportPlan.cpp
    src/StubRenderBackend.cpp)

target_link_libraries(drama_media PUBLIC drama_domain)
target_include_directories(drama_media PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

drama_apply_warnings(drama_media)

if (DRAMAEDITOR_QT_AVAILABLE)
    add_library(drama_studio_media STATIC
        qt/StudioMedia.h
        qt/MediaImport.cpp
        qt/FrameComposer.cpp
        qt/StudioExport.cpp)
    target_include_directories(drama_studio_media PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/qt)
    target_link_libraries(drama_studio_media PUBLIC drama_media Qt6::Core Qt6::Gui)
    drama_apply_warnings(drama_studio_media)
endif()
