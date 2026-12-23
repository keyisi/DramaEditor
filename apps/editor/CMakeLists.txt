if (NOT DRAMAEDITOR_QT_AVAILABLE)
    message(STATUS "apps/editor skipped: Qt6 not available")
    return()
endif()

add_library(drama_studio STATIC
    src/StudioDocument.cpp src/StudioDocument.h
    src/StudioModel.cpp src/StudioModel.h
    src/StudioCommands.cpp src/StudioJobs.cpp src/StudioPerformance.cpp src/StudioFrames.cpp
    src/StudioPlayer.cpp src/StudioPlayer.h)
set_target_properties(drama_studio PROPERTIES AUTOMOC ON)
target_include_directories(drama_studio PUBLIC src)
target_link_libraries(drama_studio PUBLIC drama_app_services drama_studio_media drama_storage_sqlite
    Qt6::Core Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent)
drama_apply_warnings(drama_studio)

qt_add_executable(DramaEditor WIN32 src/main.cpp)

set_target_properties(DramaEditor PROPERTIES AUTOMOC ON)
target_compile_definitions(DramaEditor PRIVATE DRAMAEDITOR_VERSION="${PROJECT_VERSION}")
qt_add_resources(DramaEditor "appicon" PREFIX "/" FILES assets/DramaEditor.ico)
if (WIN32)
    target_link_libraries(DramaEditor PRIVATE dwmapi)
    configure_file(assets/DramaEditor.rc.in "${CMAKE_CURRENT_BINARY_DIR}/DramaEditor.rc" @ONLY)
    target_sources(DramaEditor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/DramaEditor.rc")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/DramaEditor.rc"
        PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/DramaEditor.ico")
endif()

get_target_property(qt_core_type Qt6::Core TYPE)
if (WIN32 AND qt_core_type STREQUAL "SHARED_LIBRARY")
    # The shared Qt kit resolves these plugins at runtime. Deployment scans qml/.
    set(qml_import_options NO_IMPORT_SCAN)
endif()

qt_add_qml_module(DramaEditor
    URI DramaEditor
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    ${qml_import_options}
    QML_FILES
        qml/Main.qml
        qml/BrowserPane.qml
        qml/FramePreview.qml
        qml/PreviewPane.qml
        qml/Glyph.qml
        qml/StudioButton.qml
        qml/StudioDialogs.qml
        qml/GradeSlider.qml
        qml/GradeWheel.qml
        qml/ToneCurve.qml
        qml/TimelinePane.qml
        qml/InspectorPane.qml)

target_link_libraries(DramaEditor PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    drama_studio
    drama_ipc)

add_custom_command(TARGET DramaEditor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/coast" "$<TARGET_FILE_DIR:DramaEditor>/assets/coast")
install(DIRECTORY assets/coast DESTINATION bin/assets)

drama_apply_warnings(DramaEditor)

install(TARGETS DramaEditor
    RUNTIME DESTINATION bin
    BUNDLE DESTINATION .)

# Deployment for the staged ZIP (see spec section 10):
#   windeployqt --qmldir apps/editor/qml out/stage/bin/DramaEditor.exe
