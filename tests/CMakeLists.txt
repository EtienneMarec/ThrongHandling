add_executable(throng_tests
    main.cpp
    test_rng.cpp
    test_fingerprint.cpp
    test_stats.cpp
    test_options.cpp
    test_drift.cpp
    test_naive.cpp
    test_grid.cpp
    test_soa.cpp
    test_simd.cpp
    test_threads.cpp
    test_city.cpp
    test_astar.cpp
    test_flow_field.cpp
    test_city_sim.cpp
    test_hpa.cpp)
target_link_libraries(throng_tests PRIVATE throng_bench doctest::doctest)
# Use the real <ostream> instead of doctest forward declarations, so std::string_view can be printed.
target_compile_definitions(throng_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)

add_test(NAME throng_tests COMMAND throng_tests)
