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
    test_hpa.cpp
    test_avoid.cpp
    test_orca.cpp
    test_rvo.cpp)
target_link_libraries(throng_tests PRIVATE throng_bench doctest::doctest)
# Use the real <ostream> instead of doctest forward declarations, so std::string_view can be printed.
target_compile_definitions(throng_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)

# Groups of similar length, so that ctest can run them at the same time. The last one runs whatever is not in the
# others: a new test is never left out.
set(slow_routes "city sim: every route*")
add_test(NAME throng_tests_city_routes COMMAND throng_tests "--test-case=${slow_routes}")
add_test(NAME throng_tests_city COMMAND throng_tests "--test-case=city sim:*" "--test-case-exclude=${slow_routes}")
add_test(NAME throng_tests_city_simd COMMAND throng_tests "--test-case=city simd*")
add_test(NAME throng_tests_avoid_orca COMMAND throng_tests "--test-case=avoid sim (ORCA)*")
foreach(scene crossing door both circle lanes turns)
    add_test(NAME throng_tests_avoid_rvo_${scene} COMMAND throng_tests "--test-case=avoid sim (RVO) ${scene}*")
endforeach()
add_test(NAME throng_tests COMMAND throng_tests "--test-case-exclude=city sim:*,city simd*,avoid sim (ORCA)*,avoid sim (RVO)*")
