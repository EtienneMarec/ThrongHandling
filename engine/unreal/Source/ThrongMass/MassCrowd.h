#pragma once

#include "Fragments.h"
#include "HierarchicalHashGrid2D.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"

#include "core/fingerprint.h"
#include "core/scenario.h"
#include "sim/common/uniform_grid.h"

#include <vector>

// The crowd of steps 1 to 4 (arrive, wander, separation on open ground) stored in Mass Entity. The arithmetic is the
// repository's own (sim/common/steering.h); what comes from the engine is the storage in chunks, the queries over
// them, the threads and, for Neighbors::HashGrid, the structure that finds the neighbors.
//
// A tick is three passes, cut the way the engine cuts its own crowd:
//   1. index: put every agent in the grid (one thread: neither grid has a parallel build here);
//   2. steer: find the neighbors of each agent and write its separation (parallel over chunks);
//   3. move: integrate each agent in place, from its own fragments only (parallel over chunks).

enum class ENeighbors : uint8
{
	HashGrid, // THierarchicalHashGrid2D, kept from tick to tick; positions read through the entity manager
	Sorted,   // the repository's uniform grid, rebuilt every tick by a counting sort, positions copied in cell order
};

struct FMassCrowdOptions
{
	throng::ScenarioConfig Scenario;
	ENeighbors Neighbors = ENeighbors::HashGrid;
	float HashCell = 2.0f;     // m, finest cell of the hash grid; 2 is the fastest of 1 to 8 m
	bool bCopyPositions = false; // hash grid: read the neighbors in a copy of the positions, not through the entity manager
	bool bParallel = false;    // passes 2 and 3 with ParallelForEachEntityChunk
	bool bAutoBalance = false; // hand the chunks out one by one instead of splitting them evenly beforehand
	bool bSumInIdOrder = true; // false: control, the terms are added in the order they are found
};

class FMassCrowd
{
public:
	explicit FMassCrowd(const FMassCrowdOptions& InOptions);
	~FMassCrowd();

	void Step();
	void Snapshot(std::vector<throng::AgentSnapshot>& Out);
	uint32 GetTick() const { return Tick; }

	// Time of each pass of the last tick.
	int64 IndexNs = 0, SteerNs = 0, MoveNs = 0;

private:
	struct FItem
	{
		FMassEntityHandle Entity;
		uint32 Id = 0;
		bool operator==(const FItem& Other) const { return Entity == Other.Entity; }
	};
	using FHashGrid = THierarchicalHashGrid2D<2, 4, FItem>; // the levels of the engine's own avoidance grid

	void IndexHashGrid();
	void IndexSorted();
	void ForEachChunk(FMassEntityQuery& Query, const FMassExecuteFunction& Function, bool bCanBeParallel);

	FMassCrowdOptions Options;
	float Side;
	uint64 Seed;
	uint32 Tick = 0;

	TSharedPtr<FMassEntityManager> Manager;
	FMassEntityQuery IndexQuery, SteerQuery, MoveQuery;

	FHashGrid HashGrid;

	throng::UniformGrid SortedGrid;
	std::vector<throng::Vec2> PositionById;
	std::vector<throng::Vec2> SortedPosition;
};
