# Writes the build's commit into a header (cmake -P, run by the fusion_build_info target at
# every build), so the first line of the log names what the binary was built from. The
# header is rewritten only when its content changes: an unchanged commit rebuilds nothing.
#
# In: GIT_EXECUTABLE (may be empty), SOURCE_DIR, TEMPLATE, OUTPUT.
# Build number: the number of commits up to HEAD; 0 in a shallow clone (CI checks) or
# without git, where it would be wrong.
set(FUSION_BUILD_NUMBER 0)
set(FUSION_BUILD_COMMIT "")
set(FUSION_BUILD_CHANGES false)

function(fusion_git out)
    execute_process(COMMAND "${GIT_EXECUTABLE}" ${ARGN}
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE output RESULT_VARIABLE result
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(result EQUAL 0)
        set(${out} "${output}" PARENT_SCOPE)
    else()
        set(${out} "" PARENT_SCOPE)
    endif()
endfunction()

if(GIT_EXECUTABLE)
    fusion_git(commit rev-parse --short=7 HEAD)
    if(commit)
        set(FUSION_BUILD_COMMIT "${commit}")
        fusion_git(shallow rev-parse --is-shallow-repository)
        if(shallow STREQUAL "false")
            fusion_git(count rev-list --count HEAD)
            if(count MATCHES "^[0-9]+$")
                set(FUSION_BUILD_NUMBER ${count})
            endif()
        endif()
        fusion_git(changes status --porcelain --untracked-files=no)
        if(changes)
            set(FUSION_BUILD_CHANGES true)
        endif()
    endif()
endif()

configure_file("${TEMPLATE}" "${OUTPUT}" @ONLY)
