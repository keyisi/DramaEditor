# Shared warning profile. Applied through drama_apply_warnings(<target>).
# Warnings are errors only for the pure domain / services libraries so that a
# clean `headless-domain` preset also acts as a lint gate.

set(DRAMA_WARNINGS
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
    $<$<CXX_COMPILER_ID:MSVC>:/w14242;/w14254;/w14263;/w14265;/w14287;/w14289>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wextra>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wpedantic>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wshadow>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wconversion>)

function(drama_apply_warnings target)
    target_compile_options(${target} PRIVATE ${DRAMA_WARNINGS})
endfunction()

function(drama_apply_warnings_as_errors target)
    drama_apply_warnings(${target})
    if (MSVC)
        target_compile_options(${target} PRIVATE /WX)
    else()
        target_compile_options(${target} PRIVATE -Werror)
    endif()
endfunction()
