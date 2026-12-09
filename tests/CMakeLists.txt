set(LUDASH_TEST_RUNTIME_DIR "${CMAKE_CURRENT_BINARY_DIR}/runtime")
file(MAKE_DIRECTORY "${LUDASH_TEST_RUNTIME_DIR}")
file(CHMOD "${LUDASH_TEST_RUNTIME_DIR}" DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

function(ludash_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
    # Never the session's own: no compositor socket, display or LunaDash state leaks in.
    set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
        "XDG_RUNTIME_DIR=set:${LUDASH_TEST_RUNTIME_DIR};WAYLAND_DISPLAY=unset:;DISPLAY=unset:;XDG_CONFIG_HOME=set:${CMAKE_CURRENT_BINARY_DIR}/config;XDG_STATE_HOME=set:${CMAKE_CURRENT_BINARY_DIR}/state;XDG_DATA_HOME=set:${CMAKE_CURRENT_BINARY_DIR}/data")
endfunction()

ludash_test(DisplayServerTest ludash-display-server ludash-desktop-preferences
    PkgConfig::LUDASH_GIO)
