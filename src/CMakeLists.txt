# throng_core : math, RNG, fingerprint, statistics. No dependencies.
add_library(throng_core STATIC
    core/bytes.cpp
    core/fingerprint.cpp
    core/stats.cpp)
target_include_directories(throng_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(throng_core PUBLIC throng_flags)

# throng_sim : every simulation version. Never links raylib, never includes OS headers.
add_library(throng_sim STATIC
    sim/simulation.cpp
    sim/avoid/avoid_sim.cpp
    sim/avoid/orca.cpp
    sim/avoid/rvo.cpp
    sim/avoid/scene.cpp
    sim/city/city_sim.cpp
    sim/city/city_simd.cpp
    sim/city/route_service.cpp
    sim/city/stroll_sim.cpp
    sim/common/job_system.cpp
    sim/common/uniform_grid.cpp
    sim/nav/astar.cpp
    sim/nav/city.cpp
    sim/nav/crowd_map.cpp
    sim/nav/flow_field.cpp
    sim/nav/follow_path.cpp
    sim/nav/hpa.cpp
    sim/drift/drift_sim.cpp
    sim/grid/grid_sim.cpp
    sim/naive/naive_sim.cpp
    sim/soa/soa_sim.cpp
    sim/simd/simd_sim.cpp
    sim/village/economy.cpp
    sim/village/perception.cpp
    sim/village/mind.cpp
    sim/village/reservations.cpp
    sim/village/talk.cpp
    sim/village/talk_book.cpp
    sim/village/talk_checker.cpp
    sim/village/talk_events.cpp
    sim/village/talk_inspect.cpp
    sim/village/talk_rules.cpp
    sim/village/trips.cpp
    sim/village/village.cpp
    sim/village/village_commute.cpp
    sim/village/village_sim.cpp
    sim/village/walkers.cpp
    sim/village/world.cpp)
throng_embed_text("${PROJECT_SOURCE_DIR}/data/talk_rules.txt" village villageTalkText "${CMAKE_CURRENT_BINARY_DIR}/talk_text.cpp")
target_sources(throng_sim PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/talk_text.cpp")
find_package(Threads REQUIRED)
target_link_libraries(throng_sim PUBLIC throng_core Threads::Threads)

# throng_bench : headless runner that writes the CSV files.
add_library(throng_bench STATIC
    bench/bench.cpp
    bench/nav_bench.cpp
    bench/options.cpp
    bench/scene_bench.cpp
    bench/scene_metrics.cpp
    bench/talk_bench.cpp
    bench/trade_bench.cpp
    bench/sense_bench.cpp
    bench/stroll_bench.cpp
    bench/talk_report.cpp
    bench/village_bench.cpp)
target_link_libraries(throng_bench PUBLIC throng_sim)

# throng : the executable. `--headless` runs the bench; otherwise it opens the viewer.
add_executable(throng app/main.cpp)
target_link_libraries(throng PRIVATE throng_bench)
if(THRONG_BUILD_APP AND EMSCRIPTEN)
    # The city in a web page, on one thread: build/web/bin/index.html with throng.wasm (see README.md).
    add_executable(throng_web web/main.cpp)
    target_link_libraries(throng_web PRIVATE throng_sim raylib)
    set(page "${CMAKE_CURRENT_SOURCE_DIR}/web/page.html")
    target_link_options(throng_web PRIVATE --shell-file ${page} -sUSE_GLFW=3 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB
        -sENVIRONMENT=web)
    set_target_properties(throng_web PROPERTIES OUTPUT_NAME index SUFFIX .html LINK_DEPENDS ${page}
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
elseif(THRONG_BUILD_APP)
    target_sources(throng PRIVATE app/talk_view.cpp app/viewer.cpp)
    target_link_libraries(throng PRIVATE raylib)
    target_compile_definitions(throng PRIVATE THRONG_HAS_VIEWER=1)
endif()
set_target_properties(throng PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# throng_gpu : the crowd on the graphics card, with what comes with Windows (Direct3D 11 and its compiler). A program of its own.
if(WIN32)
    add_library(throng_gpu_crowd STATIC gpu/gpu_crowd.cpp)
    throng_embed_text("${CMAKE_CURRENT_SOURCE_DIR}/gpu/crowd.hlsl" gpu crowdShader "${CMAKE_CURRENT_BINARY_DIR}/crowd_hlsl.cpp")
    target_sources(throng_gpu_crowd PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/crowd_hlsl.cpp")
    target_link_libraries(throng_gpu_crowd PUBLIC throng_sim PRIVATE d3d11 dxgi d3dcompiler)
    add_executable(throng_gpu gpu/main.cpp)
    target_link_libraries(throng_gpu PRIVATE throng_gpu_crowd)
    set_target_properties(throng_gpu PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
