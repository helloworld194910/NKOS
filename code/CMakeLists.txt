cmake_minimum_required(VERSION 3.17)
project(lab7 LANGUAGES NONE)

find_program(LAB7_MAKE NAMES gmake make)
if(NOT LAB7_MAKE)
    message(FATAL_ERROR "GNU Make is required to build Lab7. Configure in WSL or Linux.")
endif()

# Keep the kernel, user binaries, and linker inputs defined in the course Makefile.
add_custom_target(lab7 ALL
    COMMAND "${LAB7_MAKE}" -C "${CMAKE_CURRENT_SOURCE_DIR}"
    USES_TERMINAL
    VERBATIM
)
