set(LUDASH_TEST_RUNTIME_DIR "${CMAKE_CURRENT_BINARY_DIR}/runtime")
file(MAKE_DIRECTORY "${LUDASH_TEST_RUNTIME_DIR}")
file(CHMOD "${LUDASH_TEST_RUNTIME_DIR}" DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

function(ludash_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
    # Never the session's own: no compositor socket, display or LunaDash state
    # leaks in, and no test's state reaches another.
    set(home "${CMAKE_CURRENT_BINARY_DIR}/home/${name}")
    set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
        "XDG_RUNTIME_DIR=set:${LUDASH_TEST_RUNTIME_DIR};WAYLAND_DISPLAY=unset:;DISPLAY=unset:;XDG_CONFIG_HOME=set:${home}/config;XDG_STATE_HOME=set:${home}/state;XDG_DATA_HOME=set:${home}/data")
endfunction()

pkg_check_modules(LUDASH_TEST_XCB REQUIRED IMPORTED_TARGET xcb)

if(LUDASH_SESSION STREQUAL "wayland")
    # What the test clients speak.
    set(LUDASH_TEST_PROTOCOLS
        "${WAYLAND_PROTOCOLS_DATADIR}/stable/xdg-shell/xdg-shell.xml"
        "${WAYLAND_PROTOCOLS_DATADIR}/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml"
        "${WAYLAND_PROTOCOLS_DATADIR}/unstable/relative-pointer/relative-pointer-unstable-v1.xml"
        "${WAYLAND_PROTOCOLS_DATADIR}/staging/ext-session-lock/ext-session-lock-v1.xml"
        "${PROJECT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml"
        "${PROJECT_SOURCE_DIR}/protocols/wlr-screencopy-unstable-v1.xml")
    set(LUDASH_TEST_PROTOCOL_SOURCES)
    foreach(xml IN LISTS LUDASH_TEST_PROTOCOLS)
        get_filename_component(protocol "${xml}" NAME_WE)
        set(header "${CMAKE_CURRENT_BINARY_DIR}/${protocol}-client-protocol.h")
        set(code "${CMAKE_CURRENT_BINARY_DIR}/${protocol}-protocol.c")
        add_custom_command(OUTPUT "${header}" "${code}"
            COMMAND ${WAYLAND_SCANNER} client-header "${xml}" "${header}"
            COMMAND ${WAYLAND_SCANNER} private-code "${xml}" "${code}"
            DEPENDS "${xml}" VERBATIM)
        list(APPEND LUDASH_TEST_PROTOCOL_SOURCES "${header}" "${code}")
    endforeach()
    add_library(ludash-test-client STATIC ${LUDASH_TEST_PROTOCOL_SOURCES})
    target_include_directories(ludash-test-client PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
    pkg_check_modules(LUDASH_TEST_WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
    target_link_libraries(ludash-test-client PUBLIC PkgConfig::LUDASH_TEST_WAYLAND_CLIENT)

    ludash_test(DisplayServerTest ludash-display-server ludash-desktop-preferences
        PkgConfig::LUDASH_GIO)
    ludash_test(LayerSurfacesTest ludash-display-server ludash-test-client)
    ludash_test(InputSeatTest ludash-display-server ludash-test-client)
    ludash_test(LockScreenTest ludash-display-server ludash-test-client)
    ludash_test(OutputCaptureTest ludash-display-server ludash-test-client)
    ludash_test(X11DisplayTest ludash-display-server PkgConfig::LUDASH_TEST_XCB)
else()
    pkg_check_modules(LUDASH_TEST_XCB_EXTENSIONS REQUIRED IMPORTED_TARGET xcb-xtest)
    ludash_test(X11CompositorTest ludash-x11-session KrakenWX::wayland
        PkgConfig::LUDASH_TEST_XCB PkgConfig::LUDASH_TEST_XCB_EXTENSIONS)
endif()
