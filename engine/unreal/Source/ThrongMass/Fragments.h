#pragma once

#include "Mass/EntityElementTypes.h"

#include "core/vec2.h"

#include "Fragments.generated.h"

// The state of one agent, one fragment per field: Mass stores each fragment type as its own array in every chunk.

USTRUCT()
struct FThrongId : public FMassFragment
{
	GENERATED_BODY()
	uint32 Value = 0;
};

USTRUCT()
struct FThrongPosition : public FMassFragment
{
	GENERATED_BODY()
	throng::Vec2 Value;
};

USTRUCT()
struct FThrongVelocity : public FMassFragment
{
	GENERATED_BODY()
	throng::Vec2 Value;
};

USTRUCT()
struct FThrongGoal : public FMassFragment
{
	GENERATED_BODY()
	throng::Vec2 Value;
};

USTRUCT()
struct FThrongWander : public FMassFragment
{
	GENERATED_BODY()
	throng::Vec2 Value;
};

// Separation of the current tick: written by the steering pass, read by the movement pass.
USTRUCT()
struct FThrongSeparation : public FMassFragment
{
	GENERATED_BODY()
	throng::Vec2 Value;
};

// Cell of the engine's hash grid that holds the agent, needed to move it to another one.
USTRUCT()
struct FThrongGridCell : public FMassFragment
{
	GENERATED_BODY()
	int32 X = 0;
	int32 Y = 0;
	int32 Level = 0;
};
