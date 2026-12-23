# Tests are grouped by layer. Each executable is registered with ctest so that a
# failure names the layer it belongs to (spec section 12, "层 / 测试设计").

add_library(drama_test_support INTERFACE)
target_include_directories(drama_test_support INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(drama_test_support INTERFACE drama_domain)

function(drama_add_test name)
    add_executable(${name} ${ARGN} support/main.cpp)
    target_link_libraries(${name} PRIVATE drama_test_support)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
    drama_apply_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

drama_add_test(drama_tests_domain
    domain/test_time_math.cpp
    domain/test_timeline.cpp)

drama_add_test(drama_tests_services
    integration/test_editor_service.cpp)
target_link_libraries(drama_tests_services PRIVATE drama_app_services)

drama_add_test(drama_tests_media media/test_primary_export_plan.cpp)
target_link_libraries(drama_tests_media PRIVATE drama_media)

if (TARGET drama_sqlite3)
    drama_add_test(drama_tests_storage integration/test_sqlite_project_repository.cpp)
    target_link_libraries(drama_tests_storage PRIVATE drama_storage_sqlite drama_app_services)
endif()

if (WIN32 AND TARGET DramaEditor AND TARGET drama_sqlite3)
    add_executable(drama_tests_desktop
        integration/test_desktop_export.cpp
        ../apps/editor/src/EditorViewModel.cpp
        ../apps/editor/src/EditorViewModel.h
        ../apps/editor/src/ProjectPlayback.cpp
        ../apps/editor/src/ProjectPlayback.h)
    set_target_properties(drama_tests_desktop PROPERTIES
        AUTOMOC ON RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    target_include_directories(drama_tests_desktop PRIVATE ../apps/editor/src)
    target_link_libraries(drama_tests_desktop PRIVATE Qt6::Core Qt6::Gui drama_app_services
        drama_media drama_storage_sqlite mfplay mfuuid ole32)
    add_dependencies(drama_tests_desktop drama-media-worker)
    drama_apply_warnings(drama_tests_desktop)
    add_test(NAME drama_tests_desktop COMMAND drama_tests_desktop)

    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    add_executable(drama_tests_studio integration/test_studio.cpp)
    target_link_libraries(drama_tests_studio PRIVATE drama_studio Qt6::QuickControls2 Qt6::Test)
    set_target_properties(drama_tests_studio PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    target_compile_definitions(drama_tests_studio PRIVATE
        STUDIO_QML_PATH="${CMAKE_SOURCE_DIR}/apps/editor/qml/Main.qml")
    add_dependencies(drama_tests_studio DramaEditor)
    drama_apply_warnings(drama_tests_studio)
    add_test(NAME drama_tests_studio COMMAND drama_tests_studio)
    set_tests_properties(drama_tests_studio PROPERTIES TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()
