# KrakenWX, the display-server library LunaDash runs on, at the revision in
# packaging/krakenwx-revision. To build offline, fetch it with scripts/fetch-krakenwx.sh and
# configure with -DFETCHCONTENT_SOURCE_DIR_KRAKENWX=<directory>.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../packaging/krakenwx-revision"
    LUDASH_KRAKENWX_REVISION LIMIT_COUNT 1)
include(FetchContent)
FetchContent_Declare(KrakenWX
    GIT_REPOSITORY https://github.com/LunaDashWM/KrakenWX.git
    GIT_TAG ${LUDASH_KRAKENWX_REVISION})
# Linked into the compositor and its shared components: static, position-independent. Only
# the chosen session's half is built.
function(ludash_add_krakenwx)
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    if(LUDASH_SESSION STREQUAL "wayland")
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
