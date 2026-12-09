# Warning flags used by every target in this project.
# Call set_warnings(<target>) after add_library / add_executable.
function(set_warnings target)
    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
        -Wsign-conversion
    )
endfunction()
