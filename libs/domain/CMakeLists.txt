add_library(drama_domain STATIC
    src/Result.cpp
    src/Rational.cpp
    src/Uuid.cpp
    src/TimeMath.cpp
    src/Model.cpp
    src/SequenceEdit.cpp
    src/TimelineEditor.cpp)

target_include_directories(drama_domain PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)

target_compile_features(drama_domain PUBLIC cxx_std_20)

# The domain layer must stay free of Qt, SQLite, FFmpeg and OS headers. If a
# platform include ever leaks in, this target fails to compile on the
# headless-domain preset, which runs in CI without any of those dependencies.
drama_apply_warnings_as_errors(drama_domain)

add_library(DramaEditor::Domain ALIAS drama_domain)
