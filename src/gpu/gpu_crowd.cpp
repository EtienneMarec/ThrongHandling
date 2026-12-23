#include "gpu/gpu_crowd.h"

#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/common/uniform_grid.h"

#define WIN32_LEAN_AND_MEAN
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <array>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace throng::gpu {

std::string_view crowdShader(); // crowd.hlsl, embedded by CMake

namespace {

using Microsoft::WRL::ComPtr;

struct Vec4 {
    float x, y, z, w;
};
static_assert(sizeof(AgentSnapshot) == 20 && sizeof(Vec4) == 16);

constexpr std::uint32_t kBlock = 512;      // as in crowd.hlsl
constexpr std::uint32_t kGroup = 128;      // agents per thread group
constexpr std::uint32_t kStagings = 3;     // ticks whose copies may be on their way

void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (" + std::to_string(static_cast<unsigned long>(hr)) + ")");
}

struct TickConstants {
    std::uint32_t agents, dim, tick, flags, seedLow, seedHigh;
    float side, invCellSize, dt, inv24;
    std::uint32_t unused[2];
};
struct LevelConstants {
    std::uint32_t count, hasParent, unused[2];
};
static_assert(sizeof(TickConstants) % 16 == 0 && sizeof(LevelConstants) == 16);

// Numbers on the card that shaders read and write.
struct Numbers {
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> read;
    ComPtr<ID3D11UnorderedAccessView> write;
};

std::vector<ComPtr<IDXGIAdapter1>> listAdapters() {
    ComPtr<IDXGIFactory1> factory;
    check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
    std::vector<ComPtr<IDXGIAdapter1>> out;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT k = 0; factory->EnumAdapters1(k, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++k) {
        DXGI_ADAPTER_DESC1 d{};
        check(adapter->GetDesc1(&d), "GetDesc1");
        if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) out.push_back(adapter);
    }
    return out;
}

Adapter describe(IDXGIAdapter1& adapter) {
    DXGI_ADAPTER_DESC1 d{};
    check(adapter.GetDesc1(&d), "GetDesc1");
    Adapter a;
    for (const wchar_t* c = d.Description; *c; ++c) a.name += *c < 128 ? static_cast<char>(*c) : '?';
    a.ownMemory = d.DedicatedVideoMemory;
    return a;
}

} // namespace

std::vector<Adapter> adapters() {
    std::vector<Adapter> out;
    for (const auto& a : listAdapters()) out.push_back(describe(*a.Get()));
    return out;
}

struct Crowd::Impl {
    Options options;
    std::uint32_t agents = 0, cells = 0, tick = 0;
    std::string card;
    TickConstants constants{};

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> count, reduce, scan, scatter, update;
    ComPtr<ID3D11Buffer> tickBuffer;
    std::array<ComPtr<ID3D11Buffer>, 5> levels; // reduce 0, reduce 1, scan 2, scan 1, scan 0
    std::array<std::uint32_t, 3> levelSize{};

    Numbers state, aims, id;                       // slot by slot, in the order of the tick before
    Numbers cellCount, place, sum1, sum2, before2, before1, start;
    Numbers sortedPosition, sortedVelocity, sortedAims, sortedId;
    Numbers stateById, aimsById;

    // Traffic. The last ones only with Both: what the processor owns, and the way in.
    std::array<ComPtr<ID3D11Buffer>, kStagings> stateBack, aimsBack;
    std::array<bool, kStagings> pending{};
    int mapped = -1;                               // staging that the processor is reading
    std::vector<Vec4> ownState, ownAims;
    ComPtr<ID3D11Buffer> stateIn, aimsIn, identity;

    struct Timer {
        ComPtr<ID3D11Query> disjoint, begin, end;
    };
    std::deque<Timer> running, idle;
    std::vector<std::int64_t> times;

    Impl(const ScenarioConfig& scenario, const Options& o) : options(o), agents(scenario.agentCount) {
        openDevice();
        count = compile("Count");
        reduce = compile("Reduce");
        scan = compile("Scan");
        scatter = compile("Scatter");
        update = compile("Update");

        const float side = scenario.worldSide();
        UniformGrid grid;
        grid.configure(side, steer::kNeighborRadius);
        const std::uint64_t seed = rng::splitmix64(scenario.seed);
        cells = grid.dim() * grid.dim();
        constants = {agents, grid.dim(), 0, (o.sameBits ? 1u : 0u) | (o.traffic == Traffic::Both ? 2u : 0u), static_cast<std::uint32_t>(seed), static_cast<std::uint32_t>(seed >> 32),
                     side, grid.invCellSize(), kDt, 1.0f / 16777216.0f, {}};

        ownState.resize(agents);
        ownAims.resize(agents);
        std::vector<std::uint32_t> ids(agents);
        for (std::uint32_t k = 0; k < agents; ++k) {
            const steer::AgentState s = steer::spawn(side, scenario.seed, k);
            ownState[k] = {s.position.x, s.position.y, s.velocity.x, s.velocity.y};
            ownAims[k] = {s.goal.x, s.goal.y, s.wander.x, s.wander.y};
            ids[k] = k;
        }
        state = numbers(agents, sizeof(Vec4), ownState.data());
        aims = numbers(agents, sizeof(Vec4), ownAims.data());
        id = numbers(agents, 4, ids.data());
        stateById = numbers(agents, sizeof(Vec4), ownState.data());
        aimsById = numbers(o.traffic == Traffic::Both ? agents : 1, sizeof(Vec4));
        place = numbers(agents, 8);
        sortedPosition = numbers(agents, 8);
        sortedVelocity = numbers(agents, 8);
        sortedAims = numbers(agents, sizeof(Vec4));
        sortedId = numbers(agents, 4);

        const auto blocks = [](std::uint32_t n) { return (n + kBlock - 1) / kBlock; };
        levelSize = {cells + 1, blocks(cells + 1), blocks(blocks(cells + 1))};
        if (levelSize[2] > kBlock) throw std::runtime_error("too many cells for the prefix sum");
        cellCount = numbers(levelSize[0], 4);
        start = numbers(levelSize[0], 4);
        sum1 = numbers(levelSize[1], 4);
        before1 = numbers(levelSize[1], 4);
        sum2 = numbers(levelSize[2], 4);
        before2 = numbers(levelSize[2], 4);
        const LevelConstants steps[5] = {{levelSize[0], 0, {}}, {levelSize[1], 0, {}}, {levelSize[2], 0, {}}, {levelSize[1], 1, {}}, {levelSize[0], 1, {}}};
        for (std::size_t k = 0; k < levels.size(); ++k) levels[k] = buffer(16, D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, &steps[k]);
        tickBuffer = buffer(sizeof(TickConstants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE);

        const std::uint32_t bytes = agents * static_cast<std::uint32_t>(sizeof(Vec4));
        if (o.traffic != Traffic::None)
            for (auto& b : stateBack) b = buffer(bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ);
        if (o.traffic == Traffic::Both) {
            for (auto& b : aimsBack) b = buffer(bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ);
            // Dynamic buffers need a way to be bound; nobody binds these.
            stateIn = buffer(bytes, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE);
            aimsIn = buffer(bytes, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE);
            identity = buffer(agents * 4, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, 0, ids.data());
        }
    }

    void openDevice() {
        const auto all = listAdapters();
        if (all.empty()) throw std::runtime_error("no graphics card");
        std::size_t best = 0;
        for (std::size_t k = 1; k < all.size(); ++k)
            if (describe(*all[k].Get()).ownMemory > describe(*all[best].Get()).ownMemory) best = k;
        if (options.adapter >= 0) best = static_cast<std::size_t>(options.adapter);
        if (best >= all.size()) throw std::runtime_error("no graphics card with this number");
        card = describe(*all[best].Get()).name;
        const D3D_FEATURE_LEVEL wanted = D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDevice(all[best].Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED, &wanted, 1, D3D11_SDK_VERSION, &device, nullptr, &context),
              "D3D11CreateDevice");
    }

    ComPtr<ID3D11ComputeShader> compile(const char* entry) {
        const std::string_view text = crowdShader();
        ComPtr<ID3DBlob> code, errors;
        const HRESULT hr = D3DCompile(text.data(), text.size(), "crowd.hlsl", nullptr, nullptr, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_IEEE_STRICTNESS, 0, &code, &errors);
        if (FAILED(hr)) throw std::runtime_error(errors ? static_cast<const char*>(errors->GetBufferPointer()) : "D3DCompile failed");
        ComPtr<ID3D11ComputeShader> shader;
        check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "CreateComputeShader");
        return shader;
    }

    ComPtr<ID3D11Buffer> buffer(std::uint32_t bytes, D3D11_USAGE usage, UINT bind, UINT access, const void* data = nullptr, UINT misc = 0, UINT stride = 0) {
        const D3D11_BUFFER_DESC d{bytes, usage, bind, access, misc, stride};
        const D3D11_SUBRESOURCE_DATA init{data, 0, 0};
        ComPtr<ID3D11Buffer> b;
        check(device->CreateBuffer(&d, data ? &init : nullptr, &b), "CreateBuffer");
        return b;
    }

    Numbers numbers(std::uint32_t n, std::uint32_t stride, const void* data = nullptr) {
        Numbers out;
        out.buffer = buffer(n * stride, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, data, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, stride);
        check(device->CreateShaderResourceView(out.buffer.Get(), nullptr, &out.read), "CreateShaderResourceView");
        check(device->CreateUnorderedAccessView(out.buffer.Get(), nullptr, &out.write), "CreateUnorderedAccessView");
        return out;
    }

    void run(const ComPtr<ID3D11ComputeShader>& shader, std::initializer_list<const Numbers*> in, std::initializer_list<const Numbers*> out, std::uint32_t groups) {
        std::array<ID3D11ShaderResourceView*, 6> reads{};
        std::array<ID3D11UnorderedAccessView*, 6> writes{};
        std::size_t k = 0;
        for (const Numbers* n : in) reads[k++] = n->read.Get();
        k = 0;
        for (const Numbers* n : out) writes[k++] = n->write.Get();
        // What was written is read next: first the writes are let go, then the reads are taken.
        const std::array<ID3D11UnorderedAccessView*, 6> nothing{};
        context->CSSetUnorderedAccessViews(0, 6, nothing.data(), nullptr);
        context->CSSetShaderResources(0, 6, reads.data());
        context->CSSetUnorderedAccessViews(0, 6, writes.data(), nullptr);
        context->CSSetShader(shader.Get(), nullptr, 0);
        context->Dispatch(groups, 1, 1);
        const std::array<ID3D11ShaderResourceView*, 6> none{};
        context->CSSetShaderResources(0, 6, none.data());
    }

    void sum(const ComPtr<ID3D11ComputeShader>& shader, std::size_t step, std::initializer_list<const Numbers*> in, const Numbers& out, std::uint32_t n) {
        context->CSSetConstantBuffers(1, 1, levels[step].GetAddressOf());
        run(shader, in, {&out}, (n + kBlock - 1) / kBlock);
    }

    void write(ID3D11Buffer* to, const void* from, std::size_t bytes) {
        D3D11_MAPPED_SUBRESOURCE m{};
        check(context->Map(to, 0, D3D11_MAP_WRITE_DISCARD, 0, &m), "Map");
        std::memcpy(m.pData, from, bytes);
        context->Unmap(to, 0);
    }

    Timer timer() {
        if (!idle.empty()) {
            Timer t = std::move(idle.front());
            idle.pop_front();
            return t;
        }
        Timer t;
        const D3D11_QUERY_DESC disjoint{D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, stamp{D3D11_QUERY_TIMESTAMP, 0};
        check(device->CreateQuery(&disjoint, &t.disjoint), "CreateQuery");
        check(device->CreateQuery(&stamp, &t.begin), "CreateQuery");
        check(device->CreateQuery(&stamp, &t.end), "CreateQuery");
        return t;
    }

    // Reads the timers that are over; with `wait`, all of them.
    void collect(bool wait) {
        while (!running.empty()) {
            Timer& t = running.front();
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};
            const UINT how = wait ? 0u : static_cast<UINT>(D3D11_ASYNC_GETDATA_DONOTFLUSH);
            HRESULT hr = S_OK;
            while ((hr = context->GetData(t.disjoint.Get(), &d, sizeof d, how)) == S_FALSE && wait) {}
            check(hr, "GetData");
            if (hr == S_FALSE) return;
            std::uint64_t a = 0, b = 0;
            while (context->GetData(t.begin.Get(), &a, sizeof a, 0) == S_FALSE) {}
            while (context->GetData(t.end.Get(), &b, sizeof b, 0) == S_FALSE) {}
            // Disjoint: the clock of the card changed meanwhile, the time means nothing.
            times.push_back(d.Disjoint ? -1 : static_cast<std::int64_t>(static_cast<double>(b - a) * 1e9 / static_cast<double>(d.Frequency)));
            idle.push_back(std::move(t));
            running.pop_front();
        }
    }

    // Makes the copies of tick `k` readable by the processor; waits for the card if needed. They stay so until the next call.
    void look(std::uint32_t k) {
        letGo();
        if (!pending[k]) return;
        D3D11_MAPPED_SUBRESOURCE m{};
        check(context->Map(stateBack[k].Get(), 0, D3D11_MAP_READ, 0, &m), "Map");
        if (options.traffic == Traffic::Both) std::memcpy(ownState.data(), m.pData, agents * sizeof(Vec4));
        mapped = static_cast<int>(k);
        if (options.traffic == Traffic::Both) {
            check(context->Map(aimsBack[k].Get(), 0, D3D11_MAP_READ, 0, &m), "Map");
            std::memcpy(ownAims.data(), m.pData, agents * sizeof(Vec4));
            context->Unmap(aimsBack[k].Get(), 0);
        }
        pending[k] = false;
    }
    void letGo() {
        if (mapped >= 0) context->Unmap(stateBack[static_cast<std::size_t>(mapped)].Get(), 0);
        mapped = -1;
    }

    void step() {
        const std::uint32_t slot = tick % kStagings;
        if (options.traffic == Traffic::Late && tick > 0) look((tick - 1) % kStagings);
        else letGo();

        constants.tick = tick;
        write(tickBuffer.Get(), &constants, sizeof constants);
        Timer t = timer();
        context->Begin(t.disjoint.Get());
        context->End(t.begin.Get());
        if (options.traffic == Traffic::Both) {
            write(stateIn.Get(), ownState.data(), agents * sizeof(Vec4));
            write(aimsIn.Get(), ownAims.data(), agents * sizeof(Vec4));
            context->CopyResource(state.buffer.Get(), stateIn.Get());
            context->CopyResource(aims.buffer.Get(), aimsIn.Get());
            context->CopyResource(id.buffer.Get(), identity.Get());
        }
        context->CSSetConstantBuffers(0, 1, tickBuffer.GetAddressOf());
        const UINT zero[4] = {};
        const std::uint32_t groups = (agents + kGroup - 1) / kGroup;
        context->ClearUnorderedAccessViewUint(cellCount.write.Get(), zero);
        run(count, {&state}, {&cellCount, &place}, groups);
        sum(reduce, 0, {&cellCount}, sum1, levelSize[0]);
        sum(reduce, 1, {&sum1}, sum2, levelSize[1]);
        sum(scan, 2, {&sum2}, before2, levelSize[2]);
        sum(scan, 3, {&sum1, &before2}, before1, levelSize[1]);
        sum(scan, 4, {&cellCount, &before1}, start, levelSize[0]);
        run(scatter, {&state, &aims, &id, &place, &start}, {&sortedPosition, &sortedVelocity, &sortedAims, &sortedId}, groups);
        run(update, {&start, &sortedPosition, &sortedVelocity, &sortedAims, &sortedId}, {&state, &aims, &id, &stateById, &aimsById}, groups);
        const std::array<ID3D11UnorderedAccessView*, 6> nothing{};
        context->CSSetUnorderedAccessViews(0, 6, nothing.data(), nullptr);
        if (options.traffic != Traffic::None) context->CopyResource(stateBack[slot].Get(), stateById.buffer.Get());
        if (options.traffic == Traffic::Both) context->CopyResource(aimsBack[slot].Get(), aimsById.buffer.Get());
        pending[slot] = options.traffic != Traffic::None;
        context->End(t.end.Get());
        context->End(t.disjoint.Get());
        running.push_back(std::move(t));
        context->Flush();
        ++tick;
        if (options.traffic == Traffic::Read || options.traffic == Traffic::Both) look(slot);
    }

    // A copy of `from`, read by the processor.
    template <typename T>
    std::vector<T> readAll(ID3D11Buffer* from, std::uint32_t n) {
        const auto back = buffer(n * static_cast<std::uint32_t>(sizeof(T)), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ);
        context->CopyResource(back.Get(), from);
        D3D11_MAPPED_SUBRESOURCE m{};
        check(context->Map(back.Get(), 0, D3D11_MAP_READ, 0, &m), "Map");
        const T* values = static_cast<const T*>(m.pData);
        std::vector<T> out(values, values + n);
        context->Unmap(back.Get(), 0);
        return out;
    }
};

Crowd::Crowd(const ScenarioConfig& scenario, const Options& options) : impl_(std::make_unique<Impl>(scenario, options)) {}
Crowd::~Crowd() = default;
void Crowd::step() { impl_->step(); }
void Crowd::finish() { impl_->collect(true); }
std::vector<std::int64_t> Crowd::takeCardTimes() {
    impl_->collect(false);
    return std::exchange(impl_->times, {});
}
const std::string& Crowd::cardName() const { return impl_->card; }
std::uint32_t Crowd::tick() const { return impl_->tick; }
std::uint64_t Crowd::bytesPerTick() const {
    const std::uint64_t one = std::uint64_t{impl_->agents} * sizeof(Vec4);
    return impl_->options.traffic == Traffic::None ? 0 : impl_->options.traffic == Traffic::Both ? 4 * one : one;
}
void Crowd::snapshot(std::vector<AgentSnapshot>& out) {
    const auto all = impl_->readAll<Vec4>(impl_->stateById.buffer.Get(), impl_->agents);
    out.resize(all.size());
    for (std::uint32_t k = 0; k < all.size(); ++k) out[k] = {k, {all[k].x, all[k].y}, {all[k].z, all[k].w}};
}

} // namespace throng::gpu
