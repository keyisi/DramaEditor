# Third-party dependency resolution. Everything here is optional so that the
# domain-layer preset builds on a machine with no Qt, no SQLite and no FFmpeg.

include_guard(GLOBAL)

if (DRAMAEDITOR_BUILD_QT_APP)
    find_package(Qt6 6.8 QUIET COMPONENTS Core Gui Qml Quick QuickControls2 Multimedia Concurrent)
    if (NOT Qt6_FOUND)
        message(WARNING
            "Qt6 not found. Set EDITOR_QT_PREFIX (e.g. C:/Qt/6.12.0/msvc2022_64) "
            "or configure with -DDRAMAEDITOR_BUILD_QT_APP=OFF. "
            "The Qt targets will be skipped.")
        set(DRAMAEDITOR_QT_AVAILABLE OFF CACHE BOOL "" FORCE)
    else()
        set(DRAMAEDITOR_QT_AVAILABLE ON CACHE BOOL "" FORCE)
        qt_policy(SET QTP0004 NEW)
        qt_policy(SET QTP0005 NEW)
        message(STATUS "Qt6 ${Qt6_VERSION} found at ${Qt6_DIR}")
    endif()
else()
    set(DRAMAEDITOR_QT_AVAILABLE OFF CACHE BOOL "" FORCE)
endif()

function(drama_find_sqlite)
    if (NOT DRAMAEDITOR_WITH_SQLITE3)
        return()
    endif()
    find_package(SQLite3 QUIET)
    if (SQLite3_FOUND)
        add_library(drama_sqlite3 INTERFACE)
        target_link_libraries(drama_sqlite3 INTERFACE SQLite::SQLite3)
        target_compile_definitions(drama_sqlite3 INTERFACE DRAMAEDITOR_WITH_SQLITE3=1)
        message(STATUS "SQLite3 ${SQLite3_VERSION} found")
    else()
        message(FATAL_ERROR "SQLite3 was enabled but could not be found. Provide SQLite3 or use headless-domain.")
    endif()
endfunction()

drama_find_sqlite()
