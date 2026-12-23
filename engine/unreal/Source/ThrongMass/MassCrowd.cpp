#include "MassCrowd.h"

#include "MassExecutionContext.h"
#include "UObject/Package.h"

#include "core/clock.h"
#include "sim/common/neighbor_sum.h"
#include "sim/common/steering.h"

using namespace throng;

namespace
{
	FBox PointBounds(Vec2 P, double Radius)
	{
		return FBox(FVector(P.x - Radius, P.y - Radius, 0.0), FVector(P.x + Radius, P.y + Radius, 0.0));
	}

	using FTerms = TArray<NeighborTerm, TInlineAllocator<64>>;

	Vec2 Sum(FTerms& Terms, bool bInIdOrder)
	{
		if (bInIdOrder)
		{
			return sumInIdOrder(std::span<NeighborTerm>(Terms.GetData(), static_cast<std::size_t>(Terms.Num())));
		}
		Vec2 Total{0.0f, 0.0f};
		for (const NeighborTerm& Term : Terms)
		{
			Total = Total + Term.term;
		}
		return Total;
	}
}

FMassCrowd::FMassCrowd(const FMassCrowdOptions& InOptions)
	: Options(InOptions)
	, Side(InOptions.Scenario.worldSide())
	, Seed(InOptions.Scenario.seed)
	, HashGrid(InOptions.HashCell)
{
	Manager = MakeShared<FMassEntityManager>(GetTransientPackage()); // it only needs an owner, not a world
	FMassEntityManagerStorageInitParams Storage;
	Storage.Emplace<FMassEntityManager_InitParams_Concurrent>();
	Manager->Initialize(Storage);
	Manager->PostInitialize();

	const FMassArchetypeHandle Archetype = Manager->CreateArchetype(TArray<const UScriptStruct*>{
		FThrongId::StaticStruct(), FThrongPosition::StaticStruct(), FThrongVelocity::StaticStruct(), FThrongGoal::StaticStruct(),
		FThrongWander::StaticStruct(), FThrongSeparation::StaticStruct(), FThrongGridCell::StaticStruct()});

	const int32 Count = static_cast<int32>(Options.Scenario.agentCount);
	TArray<FMassEntityHandle> Entities;
	{
		// The returned context holds back the engine's observers until it is destroyed.
		const auto CreationContext = Manager->BatchCreateEntities(Archetype, Count, Entities);
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const uint32 Id = static_cast<uint32>(Index);
		const FMassEntityHandle Entity = Entities[Index];
		const steer::AgentState State = steer::spawn(Side, Seed, Id);
		Manager->GetFragmentDataChecked<FThrongId>(Entity).Value = Id;
		Manager->GetFragmentDataChecked<FThrongPosition>(Entity).Value = State.position;
		Manager->GetFragmentDataChecked<FThrongVelocity>(Entity).Value = State.velocity;
		Manager->GetFragmentDataChecked<FThrongGoal>(Entity).Value = State.goal;
		Manager->GetFragmentDataChecked<FThrongWander>(Entity).Value = State.wander;
		if (Options.Neighbors == ENeighbors::HashGrid)
		{
			const FHashGrid::FCellLocation Cell = HashGrid.Add(FItem{Entity, Id}, PointBounds(State.position, 0.0));
			FThrongGridCell& Stored = Manager->GetFragmentDataChecked<FThrongGridCell>(Entity);
			Stored.X = Cell.X;
			Stored.Y = Cell.Y;
			Stored.Level = Cell.Level;
		}
	}
	PositionById.resize(Options.Scenario.agentCount);
	SortedPosition.resize(Options.Scenario.agentCount);

	const TSharedRef<FMassEntityManager> Shared = Manager.ToSharedRef();
	IndexQuery.Initialize(Shared);
	IndexQuery.AddRequirement<FThrongId>(EMassFragmentAccess::ReadOnly);
	IndexQuery.AddRequirement<FThrongPosition>(EMassFragmentAccess::ReadOnly);
	IndexQuery.AddRequirement<FThrongGridCell>(EMassFragmentAccess::ReadWrite);

	SteerQuery.Initialize(Shared);
	SteerQuery.AddRequirement<FThrongId>(EMassFragmentAccess::ReadOnly);
	SteerQuery.AddRequirement<FThrongPosition>(EMassFragmentAccess::ReadOnly);
	SteerQuery.AddRequirement<FThrongSeparation>(EMassFragmentAccess::ReadWrite);

	MoveQuery.Initialize(Shared);
	MoveQuery.AddRequirement<FThrongId>(EMassFragmentAccess::ReadOnly);
	MoveQuery.AddRequirement<FThrongSeparation>(EMassFragmentAccess::ReadOnly);
	MoveQuery.AddRequirement<FThrongPosition>(EMassFragmentAccess::ReadWrite);
	MoveQuery.AddRequirement<FThrongVelocity>(EMassFragmentAccess::ReadWrite);
	MoveQuery.AddRequirement<FThrongGoal>(EMassFragmentAccess::ReadWrite);
	MoveQuery.AddRequirement<FThrongWander>(EMassFragmentAccess::ReadWrite);
}

FMassCrowd::~FMassCrowd()
{
	Manager->Deinitialize();
}

void FMassCrowd::ForEachChunk(FMassEntityQuery& Query, const FMassExecuteFunction& Function, bool bCanBeParallel)
{
	FMassExecutionContext Context = Manager->CreateExecutionContext(kDt);
	if (Options.bParallel && bCanBeParallel)
	{
		using EFlags = FMassEntityQuery::EParallelExecutionFlags;
		Query.ParallelForEachEntityChunk(Context, Function, Options.bAutoBalance ? EFlags::AutoBalance : EFlags::Default);
	}
	else
	{
		Query.ForEachEntityChunk(Context, Function);
	}
}

void FMassCrowd::IndexHashGrid()
{
	ForEachChunk(IndexQuery, [this](FMassExecutionContext& Context)
	{
		const TConstArrayView<FThrongId> Ids = Context.GetFragmentView<FThrongId>();
		const TConstArrayView<FThrongPosition> Positions = Context.GetFragmentView<FThrongPosition>();
		const TArrayView<FThrongGridCell> Cells = Context.GetMutableFragmentView<FThrongGridCell>();
		for (int32 Index = 0; Index < Context.GetNumEntities(); ++Index)
		{
			if (Options.bCopyPositions)
			{
				PositionById[Ids[Index].Value] = Positions[Index].Value;
			}
			FThrongGridCell& Stored = Cells[Index];
			const FHashGrid::FCellLocation Cell = HashGrid.Move(FItem{Context.GetEntity(Index), Ids[Index].Value},
				FHashGrid::FCellLocation(Stored.X, Stored.Y, Stored.Level), PointBounds(Positions[Index].Value, 0.0));
			Stored.X = Cell.X;
			Stored.Y = Cell.Y;
			Stored.Level = Cell.Level;
		}
	}, false);
}

void FMassCrowd::IndexSorted()
{
	ForEachChunk(IndexQuery, [this](FMassExecutionContext& Context)
	{
		const TConstArrayView<FThrongId> Ids = Context.GetFragmentView<FThrongId>();
		const TConstArrayView<FThrongPosition> Positions = Context.GetFragmentView<FThrongPosition>();
		for (int32 Index = 0; Index < Context.GetNumEntities(); ++Index)
		{
			PositionById[Ids[Index].Value] = Positions[Index].Value;
		}
	}, true);
	SortedGrid.build(PositionById, Side, steer::kNeighborRadius);
	const std::span<const std::uint32_t> Order = SortedGrid.items();
	for (std::size_t Slot = 0; Slot < Order.size(); ++Slot)
	{
		SortedPosition[Slot] = PositionById[Order[Slot]];
	}
}

void FMassCrowd::Step()
{
	int64 Mark = nowNs();
	const auto Lap = [&Mark](int64& Into)
	{
		const int64 Now = nowNs();
		Into = Now - Mark;
		Mark = Now;
	};

	const bool bHash = Options.Neighbors == ENeighbors::HashGrid;
	bHash ? IndexHashGrid() : IndexSorted();
	Lap(IndexNs);

	if (bHash)
	{
		ForEachChunk(SteerQuery, [this](FMassExecutionContext& Context)
		{
			const FMassEntityManager& Entities = *Manager;
			const TConstArrayView<FThrongPosition> Positions = Context.GetFragmentView<FThrongPosition>();
			const TArrayView<FThrongSeparation> Separations = Context.GetMutableFragmentView<FThrongSeparation>();
			TArray<FItem, TInlineAllocator<64>> Near;
			FTerms Terms;
			for (int32 Index = 0; Index < Context.GetNumEntities(); ++Index)
			{
				const Vec2 Self = Positions[Index].Value;
				Near.Reset();
				Terms.Reset();
				HashGrid.QuerySmall(PointBounds(Self, steer::kNeighborRadius), Near);
				for (const FItem& Item : Near)
				{
					const Vec2 Other = Options.bCopyPositions ? PositionById[Item.Id] : Entities.GetFragmentDataChecked<FThrongPosition>(Item.Entity).Value;
					Vec2 Term;
					if (steer::separationTerm(Self, Other, Term))
					{
						Terms.Add({Item.Id, Term});
					}
				}
				Separations[Index].Value = Sum(Terms, Options.bSumInIdOrder);
			}
		}, true);
	}
	else
	{
		ForEachChunk(SteerQuery, [this](FMassExecutionContext& Context)
		{
			const TConstArrayView<FThrongPosition> Positions = Context.GetFragmentView<FThrongPosition>();
			const TArrayView<FThrongSeparation> Separations = Context.GetMutableFragmentView<FThrongSeparation>();
			const std::span<const std::uint32_t> Order = SortedGrid.items();
			FTerms Terms;
			for (int32 Index = 0; Index < Context.GetNumEntities(); ++Index)
			{
				const Vec2 Self = Positions[Index].Value;
				Terms.Reset();
				SortedGrid.forEachNearbyRow(Self, [&](std::uint32_t Begin, std::uint32_t End)
				{
					for (std::uint32_t Slot = Begin; Slot < End; ++Slot)
					{
						Vec2 Term;
						if (steer::separationTerm(Self, SortedPosition[Slot], Term))
						{
							Terms.Add({Order[Slot], Term});
						}
					}
				});
				Separations[Index].Value = Sum(Terms, Options.bSumInIdOrder);
			}
		}, true);
	}
	Lap(SteerNs);

	ForEachChunk(MoveQuery, [this](FMassExecutionContext& Context)
	{
		const TConstArrayView<FThrongId> Ids = Context.GetFragmentView<FThrongId>();
		const TConstArrayView<FThrongSeparation> Separations = Context.GetFragmentView<FThrongSeparation>();
		const TArrayView<FThrongPosition> Positions = Context.GetMutableFragmentView<FThrongPosition>();
		const TArrayView<FThrongVelocity> Velocities = Context.GetMutableFragmentView<FThrongVelocity>();
		const TArrayView<FThrongGoal> Goals = Context.GetMutableFragmentView<FThrongGoal>();
		const TArrayView<FThrongWander> Wanders = Context.GetMutableFragmentView<FThrongWander>();
		for (int32 Index = 0; Index < Context.GetNumEntities(); ++Index)
		{
			const steer::AgentState Next = steer::integrate(
				{Positions[Index].Value, Velocities[Index].Value, Goals[Index].Value, Wanders[Index].Value},
				Separations[Index].Value, Side, Seed, Ids[Index].Value, Tick);
			Positions[Index].Value = Next.position;
			Velocities[Index].Value = Next.velocity;
			Goals[Index].Value = Next.goal;
			Wanders[Index].Value = Next.wander;
		}
	}, true);
	Lap(MoveNs);
	++Tick;
}

void FMassCrowd::Snapshot(std::vector<AgentSnapshot>& Out)
{
	Out.resize(Options.Scenario.agentCount);
	ForEachChunk(MoveQuery, [&Out](FMassExecutionContext& Context)
	{
		const TConstArrayView<FThrongId> Ids = Context.GetFragmentView<FThrongId>();
		const TConstArrayView<FThrongPosition> Positions = Context.GetFragmentView<FThrongPosition>();
		const TConstArrayView<FThrongVelocity> Velocities = Context.GetFragmentView<FThrongVelocity>();
		for (int32 Index = 0; Index < Context.GetNumEntities(); ++Index)
		{
			Out[Ids[Index].Value] = {Ids[Index].Value, Positions[Index].Value, Velocities[Index].Value};
		}
	}, false);
}
