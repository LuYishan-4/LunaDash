# KrakenWX, the display-server library LunaDash moves onto from wlroots, at the revision in
# packaging/krakenwx-revision. To build offline, fetch it with scripts/fetch-krakenwx.sh and
# configure with -DFETCHCONTENT_SOURCE_DIR_KRAKENWX=<directory>.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../packaging/krakenwx-revision"
    LUDASH_KRAKENWX_REVISION LIMIT_COUNT 1)
include(FetchContent)
FetchContent_Declare(KrakenWX
    GIT_REPOSITORY https://github.com/LunaDashWM/KrakenWX.git
    GIT_TAG ${LUDASH_KRAKENWX_REVISION})
# Linked into the compositor and its shared components: static, position-independent. Only
# the chosen session's half is built; the X11 session's tests also need the Wayland half, to
# host the X server they run on.
function(ludash_add_krakenwx)
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(KRAKENWX_TESTS OFF)
    if(LUDASH_SESSION STREQUAL "wayland" OR LUDASH_BUILD_TESTS)
        set(KRAKENWX_WAYLAND ON)
    else()
        set(KRAKENWX_WAYLAND OFF)
    endif()
    if(LUDASH_SESSION STREQUAL "x11")
        set(KRAKENWX_X11 ON)
    else()
        set(KRAKENWX_X11 OFF)
    endif()
    FetchContent_MakeAvailable(KrakenWX)
endfunction()
ludash_add_krakenwx()
