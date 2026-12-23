// Track C4: one tick of steps 1 to 4 (arrive, wander, separation; sim/common/steering.h) on the graphics card, meant to give the same bits as
// on the processor.
//
// Direct3D 11 rounds + - * as the processor does; `precise` keeps the compiler from fusing or reordering them. It promises only the last bit
// but one for divisions and square roots: these are corrected here (div, root).
//
// A tick: Count (agents per cell, and the place of each one inside its cell), a prefix sum in blocks of 512 (Reduce, Scan), Scatter (the state in
// the order of the cells), Update (neighbors, next state). The order inside a cell changes from one run to the next; the terms are added in the
// order of the ids, so the result does not.

cbuffer Tick : register(b0) {
    uint agents;
    uint dim;   // cells on each side
    uint tick;
    uint flags; // 1: corrected division and square root; 2: also give back goals and wander vectors
    uint seedLow, seedHigh; // splitmix64(seed)
    float side;
    float invCellSize;
    float dt;
    float inv24; // 2^-24
    uint2 unused0;
};
cbuffer Level : register(b1) {
    uint levelCount; // numbers to add at this level
    uint hasParent;
    uint2 unused1;
};

static const uint kBlock = 512;

// --- Arithmetic of the processor ---

precise float next(float v, bool up) { // the float beside v, for finite v != 0
    const uint b = asuint(v);
    return asfloat((v > 0.0f) == up ? b + 1 : b - 1);
}

// a * b - p, exactly, for p = a * b rounded (Dekker, Veltkamp).
precise float productError(float a, float b, float p) {
    precise float ca = 4097.0f * a, cb = 4097.0f * b;
    precise float ah = ca - (ca - a), bh = cb - (cb - b);
    precise float al = a - ah, bl = b - bh;
    precise float e = ((ah * bh - p) + ah * bl) + al * bh;
    e = e + al * bl;
    return e;
}

// a / b, rounded to the nearest. The remainder a - q * b fits in a float; if it is more than half a step, the next float is nearer.
precise float div(float a, float b) {
    precise float q = a / b;
    if ((flags & 1) == 0 || a == 0.0f) return q;
    [unroll] for (uint k = 0; k < 2; ++k) {
        precise float p = q * b;
        precise float r = (a - p) - productError(q, b, p);
        const bool up = (r > 0.0f) == (b > 0.0f);
        precise float other = next(q, up);
        precise float halfStep = abs(other - q) * 0.5f * abs(b);
        if (abs(r) > halfStep) q = other;
    }
    return q;
}

// Square root of x > 0, rounded to the nearest.
precise float root(float x) {
    precise float s = sqrt(x);
    if ((flags & 1) == 0) return s;
    [unroll] for (uint k = 0; k < 2; ++k) {
        precise float p = s * s;
        precise float r = (x - p) - productError(s, s, p);
        precise float above = asfloat(asuint(s) + 1), below = asfloat(asuint(s) - 1);
        precise float up = s * (above - s), down = s * (s - below);
        if (r > up) s = above;
        else if (r <= -down) s = below;
    }
    return s;
}

// --- Random numbers: core/rng.h. A 64-bit number is (low, high) ---

uint2 mul32(uint a, uint b) {
    const uint al = a & 0xFFFF, ah = a >> 16, bl = b & 0xFFFF, bh = b >> 16;
    const uint ll = al * bl, lh = al * bh, hl = ah * bl;
    const uint mid = (ll >> 16) + (lh & 0xFFFF) + (hl & 0xFFFF);
    return uint2((ll & 0xFFFF) | (mid << 16), ah * bh + (lh >> 16) + (hl >> 16) + (mid >> 16));
}
uint2 mul64(uint2 a, uint2 b) {
    uint2 r = mul32(a.x, b.x);
    r.y += a.x * b.y + a.y * b.x;
    return r;
}
uint2 xorShift(uint2 v, uint n) { return v ^ uint2((v.x >> n) | (v.y << (32 - n)), v.y >> n); }
uint2 splitmix64(uint2 v) {
    const uint low = v.x + 0x7F4A7C15u;
    v = uint2(low, v.y + 0x9E3779B9u + (low < v.x ? 1u : 0u));
    v = mul64(xorShift(v, 30), uint2(0x1CE4E5B9u, 0xBF58476Du));
    v = mul64(xorShift(v, 27), uint2(0x133111EBu, 0x94D049BBu));
    return xorShift(v, 31);
}
uint2 drawBase(uint id, uint t) { return splitmix64(uint2(seedLow, seedHigh) ^ uint2(t, id)); }
precise float minusOneToOne(uint2 base, uint stream) {
    precise float u = float(splitmix64(base ^ uint2(stream, 0)).y >> 8) * inv24;
    return -1.0f + 2.0f * u;
}

// --- Steering: sim/common/steering.h, the same operations in the same order ---

precise float squared(float2 v) { return v.x * v.x + v.y * v.y; }
precise float2 truncated(float2 v, float maxLength) {
    precise float len2 = squared(v);
    if (len2 > maxLength * maxLength) {
        precise float scale = div(maxLength, root(len2));
        return v * scale;
    }
    return v;
}
precise float reflectInside(float v) {
    if (v < 0.0f) v = -v;
    else if (v > side) v = side - (v - side);
    return v < 0.0f ? 0.0f : (v > side ? side : v);
}
precise float2 newGoal(float2 position, uint id, uint t) {
    const uint2 base = drawBase(id, t);
    precise float2 at = 0;
    [loop] for (uint attempt = 0; attempt < 64; ++attempt) {
        at = float2(minusOneToOne(base, 1000 + 2 * attempt), minusOneToOne(base, 1001 + 2 * attempt));
        if (squared(at) <= 1.0f) break;
    }
    precise float2 g = position + at * 20.0f;
    return float2(reflectInside(g.x), reflectInside(g.y));
}

uint2 cellOf(float2 p) {
    precise float2 c = p * invCellSize;
    return uint2(clamp(int2(c), 0, int(dim) - 1));
}

// --- Count ---

StructuredBuffer<float4> countState : register(t0); // position, velocity
RWStructuredBuffer<uint> cellCount : register(u0);
RWStructuredBuffer<uint2> placeOut : register(u1); // cell, rank inside it

[numthreads(128, 1, 1)] void Count(uint3 at : SV_DispatchThreadID) {
    if (at.x >= agents) return;
    const uint2 c = cellOf(countState[at.x].xy);
    const uint cell = c.y * dim + c.x;
    uint rank;
    InterlockedAdd(cellCount[cell], 1, rank);
    placeOut[at.x] = uint2(cell, rank);
}

// --- Prefix sum ---

StructuredBuffer<uint> levelIn : register(t0);
StructuredBuffer<uint> levelParent : register(t1);
RWStructuredBuffer<uint> levelOut : register(u0);
groupshared uint shared0[kBlock], shared1[kBlock];

[numthreads(512, 1, 1)] void Reduce(uint3 at : SV_DispatchThreadID, uint k : SV_GroupIndex, uint3 group : SV_GroupID) {
    shared0[k] = at.x < levelCount ? levelIn[at.x] : 0;
    [unroll] for (uint s = kBlock / 2; s > 0; s >>= 1) {
        GroupMemoryBarrierWithGroupSync();
        if (k < s) shared0[k] += shared0[k + s];
    }
    GroupMemoryBarrierWithGroupSync();
    if (k == 0) levelOut[group.x] = shared0[0];
}

// Sum of everything before each number.
[numthreads(512, 1, 1)] void Scan(uint3 at : SV_DispatchThreadID, uint k : SV_GroupIndex, uint3 group : SV_GroupID) {
    shared0[k] = k > 0 && at.x - 1 < levelCount ? levelIn[at.x - 1] : 0;
    [unroll] for (uint s = 1; s < kBlock; s <<= 2) {
        GroupMemoryBarrierWithGroupSync();
        shared1[k] = shared0[k] + (k >= s ? shared0[k - s] : 0);
        GroupMemoryBarrierWithGroupSync();
        if (2 * s < kBlock) shared0[k] = shared1[k] + (k >= 2 * s ? shared1[k - 2 * s] : 0);
        else shared0[k] = shared1[k];
    }
    if (at.x < levelCount) levelOut[at.x] = shared0[k] + (hasParent ? levelParent[group.x] : 0);
}

// --- Scatter ---

StructuredBuffer<float4> scatterState : register(t0);
StructuredBuffer<float4> scatterAims : register(t1); // goal, wander
StructuredBuffer<uint> scatterId : register(t2);
StructuredBuffer<uint2> place : register(t3);
StructuredBuffer<uint> scatterStart : register(t4);
RWStructuredBuffer<float2> sortedPosition : register(u0);
RWStructuredBuffer<float2> sortedVelocity : register(u1);
RWStructuredBuffer<float4> sortedAims : register(u2);
RWStructuredBuffer<uint> sortedId : register(u3);

[numthreads(128, 1, 1)] void Scatter(uint3 at : SV_DispatchThreadID) {
    if (at.x >= agents) return;
    const uint2 where = place[at.x];
    const uint to = scatterStart[where.x] + where.y;
    const float4 s = scatterState[at.x];
    sortedPosition[to] = s.xy;
    sortedVelocity[to] = s.zw;
    sortedAims[to] = scatterAims[at.x];
    sortedId[to] = scatterId[at.x];
}

// --- Update ---

StructuredBuffer<uint> cellStart : register(t0);
StructuredBuffer<float2> position : register(t1);
StructuredBuffer<float2> velocity : register(t2);
StructuredBuffer<float4> aims : register(t3);
StructuredBuffer<uint> ids : register(t4);
RWStructuredBuffer<float4> nextState : register(u0);
RWStructuredBuffer<float4> nextAims : register(u1);
RWStructuredBuffer<uint> nextId : register(u2);
RWStructuredBuffer<float4> stateById : register(u3); // what the processor reads
RWStructuredBuffer<float4> aimsById : register(u4);

precise float2 separation(float2 p) {
    const uint2 c = cellOf(p);
    const uint x0 = c.x == 0 ? 0 : c.x - 1, x1 = min(c.x + 1, dim - 1);
    const uint y0 = c.y == 0 ? 0 : c.y - 1, y1 = min(c.y + 1, dim - 1);
    // The smallest id not added yet, again and again: a handful of neighbors, no array, no limit.
    precise float2 sum = 0.0f;
    uint from = 0;
    [loop] while (true) {
        uint best = 0xFFFFFFFF;
        precise float2 term = 0.0f;
        precise float term2 = 1.0f;
        [loop] for (uint y = y0; y <= y1; ++y) {
            const uint end = cellStart[y * dim + x1 + 1];
            [loop] for (uint j = cellStart[y * dim + x0]; j < end; ++j) {
                const uint id = ids[j];
                if (id < from || id >= best) continue;
                precise float2 d = p - position[j];
                precise float d2 = squared(d);
                if (!(d2 > 0.0f && d2 < 4.0f)) continue;
                best = id;
                term = d;
                term2 = d2;
            }
        }
        if (best == 0xFFFFFFFF) break;
        precise float inverse = div(1.0f, term2);
        sum = sum + term * inverse;
        from = best + 1;
    }
    return sum;
}

[numthreads(128, 1, 1)] void Update(uint3 at : SV_DispatchThreadID) {
    const uint i = at.x;
    if (i >= agents) return;
    const float2 p = position[i], v = velocity[i];
    const float2 goal = aims[i].xy, oldWander = aims[i].zw;
    const uint id = ids[i];
    precise float2 push = separation(p);

    precise float2 toGoal = goal - p;
    precise float dist2 = squared(toGoal);
    precise float2 desired = 0.0f;
    if (dist2 > 0.0f) {
        precise float dist = root(dist2);
        precise float speed = 1.5f;
        if (dist < 3.0f) speed = 1.5f * div(dist, 3.0f);
        precise float scale = div(speed, dist);
        desired = toGoal * scale;
    }
    precise float2 arrive = desired - v;

    const uint2 base = drawBase(id, tick);
    precise float2 wander = oldWander + float2(minusOneToOne(base, 10), minusOneToOne(base, 11)) * 0.3f;
    precise float w2 = squared(wander);
    if (w2 > 0.0f) {
        precise float inverse = div(1.0f, root(w2));
        wander = wander * inverse;
    } else {
        wander = oldWander;
    }

    precise float2 force = arrive + push * 2.0f;
    force = force + wander * 0.5f;
    force = truncated(force, 3.0f);
    precise float2 nv = truncated(v + force * dt, 1.5f);
    precise float2 np = p + nv * dt;
    if (np.x < 0.0f || np.x > side) {
        np.x = np.x < 0.0f ? 0.0f : side;
        nv.x = 0.0f;
    }
    if (np.y < 0.0f || np.y > side) {
        np.y = np.y < 0.0f ? 0.0f : side;
        nv.y = 0.0f;
    }
    precise float2 left = goal - np;
    precise float2 ng = goal;
    if (squared(left) < 1.0f) ng = newGoal(np, id, tick + 1);

    nextState[i] = float4(np, nv);
    nextAims[i] = float4(ng, wander);
    nextId[i] = id;
    stateById[id] = float4(np, nv);
    if (flags & 2) aimsById[id] = float4(ng, wander);
}
