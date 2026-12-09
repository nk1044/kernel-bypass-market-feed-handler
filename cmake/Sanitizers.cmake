# Optional sanitizer builds, chosen with -DSANITIZER=address or -DSANITIZER=thread.
#   address -> AddressSanitizer + UndefinedBehaviorSanitizer (memory bugs, UB)
#   thread  -> ThreadSanitizer (data races)
# The flags are added globally so the tests and GoogleTest are built the same way.
set(SANITIZER "" CACHE STRING "Sanitizer to enable: address, thread or empty")

if(SANITIZER STREQUAL "address")
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
elseif(SANITIZER STREQUAL "thread")
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
elseif(NOT SANITIZER STREQUAL "")
    message(FATAL_ERROR "Unknown SANITIZER '${SANITIZER}'. Use address or thread.")
endif()
