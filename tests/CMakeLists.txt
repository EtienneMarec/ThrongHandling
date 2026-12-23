add_executable(throng_tests
    main.cpp
    test_rng.cpp
    test_fingerprint.cpp
    test_stats.cpp
    test_talk.cpp
    test_talk_rules.cpp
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
    test_rvo.cpp
    test_village.cpp
    test_village_day.cpp
    test_village_trips.cpp
    test_world.cpp
    test_economy.cpp
    test_perception.cpp
    test_stroll.cpp)
target_link_libraries(throng_tests PRIVATE throng_bench doctest::doctest)
# Use the real <ostream> instead of doctest forward declarations, so std::string_view can be printed.
target_compile_definitions(throng_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)

# Groups of similar length, so that ctest can run them at the same time. The last one runs whatever is not in the
# others: a new test is never left out.
set(slow_routes "city sim: every route*")
add_test(NAME throng_tests_city_routes COMMAND throng_tests "--test-case=${slow_routes}")
add_test(NAME throng_tests_city COMMAND throng_tests "--test-case=city sim:*" "--test-case-exclude=${slow_routes}")
set(others "city sim:*,avoid sim (ORCA)*,avoid sim (RVO)*")
foreach(version "searches" "flow fields" "ORCA" "mixed")
    string(REPLACE " " "_" name "${version}")
    add_test(NAME throng_tests_city_simd_${name} COMMAND throng_tests "--test-case=city simd: ${version}*")
    string(APPEND others ",city simd: ${version}*")
endforeach()
foreach(trips "to work" "far away")
    string(REPLACE " " "_" name "${trips}")
    add_test(NAME throng_tests_village_trips_${name} COMMAND throng_tests "--test-case=village trips ${trips}*")
    string(APPEND others ",village trips ${trips}*")
endforeach()
add_test(NAME throng_tests_village_life COMMAND throng_tests "--test-case=village life*")
string(APPEND others ",village life*")
add_test(NAME throng_tests_talk_day COMMAND throng_tests "--test-case=talk day*")
string(APPEND others ",talk day*")
add_test(NAME throng_tests_avoid_orca COMMAND throng_tests "--test-case=avoid sim (ORCA)*")
foreach(scene crossing door both circle lanes turns)
    add_test(NAME throng_tests_avoid_rvo_${scene} COMMAND throng_tests "--test-case=avoid sim (RVO) ${scene}*")
endforeach()
add_test(NAME throng_tests COMMAND throng_tests "--test-case-exclude=${others}")

# The crowd on the graphics card has the bits of the simd version, transfers or not. Skipped without a card.
if(TARGET throng_gpu)
    foreach(traffic read both)
        add_test(NAME throng_gpu_${traffic} COMMAND throng_gpu --verify --agents 5000 --ticks 200 --traffic ${traffic})
        set_tests_properties(throng_gpu_${traffic} PROPERTIES SKIP_RETURN_CODE 3)
    endforeach()
endif()
