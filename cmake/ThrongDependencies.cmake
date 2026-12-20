# Third-party dependencies, pinned by release tag. Licences checked before adding:
#   raylib  6.2     zlib   https://github.com/raysan5/raylib   (viewer only, never linked into the simulation)
#   doctest v2.5.3  MIT    https://github.com/doctest/doctest  (tests only)

include(FetchContent)

if(THRONG_BUILD_APP)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    set(CUSTOMIZE_BUILD OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(raylib
        GIT_REPOSITORY https://github.com/raysan5/raylib.git
        GIT_TAG 6.2
        GIT_SHALLOW TRUE
        SYSTEM)
    FetchContent_MakeAvailable(raylib)
endif()

if(THRONG_BUILD_TESTS)
    set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
    set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(doctest
        GIT_REPOSITORY https://github.com/doctest/doctest.git
        GIT_TAG v2.5.3
        GIT_SHALLOW TRUE
        SYSTEM)
    FetchContent_MakeAvailable(doctest)
endif()
