#include "MassCrowd.h"

#include "Async/TaskGraphInterfaces.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"

#include "core/clock.h"
#include "core/stats.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

// A bench, not a game: started with -throng, the program runs the crowd as soon as the engine can create objects
// and its worker threads run, writes its files and exits. No world, no map, no window. The engine itself reads some cooked content before.
//
//   ThrongMass-Win64-Shipping.exe -throng -nullrhi -unattended -impl=mass|mass-copy|mass-grid -threads=1|N -corelimit=N
//       -agents=N -seed=N -warmup=N -ticks=N [-hashevery=N] [-hashcell=M] [-autobalance] [-unsorted] [-label=TEXT]
//       [-ticks-csv=PATH] -summary-csv=PATH
//
// -corelimit is the engine's own option: it starts N - 1 workers, the calling thread is the last one. The files have the columns of
// throng.exe (src/bench/bench.cpp), so tools/run_all.py reads both.

namespace
{
	std::string Text(const TCHAR* Key, const TCHAR* Default)
	{
		FString Value = Default;
		FParse::Value(FCommandLine::Get(), Key, Value);
		return TCHAR_TO_UTF8(*Value);
	}

	uint32 Number(const TCHAR* Key, uint32 Default)
	{
		FParse::Value(FCommandLine::Get(), Key, Default);
		return Default;
	}

	std::string Hex(uint64 Value)
	{
		char Buffer[17];
		std::snprintf(Buffer, sizeof Buffer, "%016llx", static_cast<unsigned long long>(Value));
		return Buffer;
	}

	int32 RunBench()
	{
		const TCHAR* CommandLine = FCommandLine::Get();
		FMassCrowdOptions Options;
		const std::string Impl = Text(TEXT("-impl="), TEXT("mass"));
		if (Impl != "mass" && Impl != "mass-copy" && Impl != "mass-grid")
		{
			return 2;
		}
		Options.Neighbors = Impl == "mass-grid" ? ENeighbors::Sorted : ENeighbors::HashGrid;
		Options.bCopyPositions = Impl == "mass-copy";
		Options.Scenario.agentCount = Number(TEXT("-agents="), 1000);
		Options.Scenario.seed = Number(TEXT("-seed="), 1);
		FParse::Value(CommandLine, TEXT("-hashcell="), Options.HashCell);
		Options.bAutoBalance = FParse::Param(CommandLine, TEXT("autobalance"));
		Options.bSumInIdOrder = !FParse::Param(CommandLine, TEXT("unsorted"));
		const uint32 Threads = Number(TEXT("-threads="), 1);
		Options.bParallel = Threads > 1;
		const uint32 Warmup = Number(TEXT("-warmup="), 60);
		const uint32 Ticks = Number(TEXT("-ticks="), 600);
		const uint32 HashEvery = Number(TEXT("-hashevery="), 0);

		FModuleManager::Get().LoadModuleChecked(TEXT("MassEntity"));
		FMassCrowd Crowd(Options);
		for (uint32 Index = 0; Index < Warmup; ++Index)
		{
			Crowd.Step();
		}

		std::vector<std::int64_t> TickNs(Ticks), IndexNs(Ticks), SteerNs(Ticks), MoveNs(Ticks);
		std::vector<std::string> Hashes(Ticks);
		std::vector<throng::AgentSnapshot> State;
		for (uint32 Index = 0; Index < Ticks; ++Index)
		{
			const int64 Start = throng::nowNs();
			Crowd.Step();
			TickNs[Index] = throng::nowNs() - Start;
			IndexNs[Index] = Crowd.IndexNs;
			SteerNs[Index] = Crowd.SteerNs;
			MoveNs[Index] = Crowd.MoveNs;
			if (HashEvery != 0 && Index % HashEvery == 0)
			{
				Crowd.Snapshot(State);
				Hashes[Index] = Hex(throng::fingerprint(State));
			}
		}
		Crowd.Snapshot(State);
		const std::string FinalHash = Hex(throng::fingerprint(State));

		const std::string TicksCsv = Text(TEXT("-ticks-csv="), TEXT(""));
		if (!TicksCsv.empty())
		{
			std::ofstream File(TicksCsv);
			File << "tick,ns,fingerprint\n";
			for (uint32 Index = 0; Index < Ticks; ++Index)
			{
				File << Warmup + Index + 1 << ',' << TickNs[Index] << ',' << Hashes[Index] << '\n';
			}
			if (!File)
			{
				return 2;
			}
		}

		const throng::TickStats Stats = throng::computeStats(TickNs);
		const std::string SummaryCsv = Text(TEXT("-summary-csv="), TEXT("throng_mass.csv"));
		const bool bFresh = !std::filesystem::exists(SummaryCsv) || std::filesystem::file_size(SummaryCsv) == 0;
		std::ofstream File(SummaryCsv, std::ios::app);
		if (bFresh)
		{
			File << "impl,agents,threads,seed,density,warmup,ticks,median_us,p95_us,p99_us,max_us,mean_us,final_tick,"
					"final_fingerprint,label,index_median_us,steer_median_us,move_median_us,workers\n";
		}
		File << Impl << ',' << Options.Scenario.agentCount << ',' << Threads << ',' << Options.Scenario.seed << ','
			 << Options.Scenario.density << ',' << Warmup << ',' << Ticks << ',' << Stats.medianUs << ',' << Stats.p95Us << ','
			 << Stats.p99Us << ',' << Stats.maxUs << ',' << Stats.meanUs << ',' << Crowd.GetTick() << ',' << FinalHash << ','
			 << Text(TEXT("-label="), TEXT("")) << ',' << throng::computeStats(IndexNs).medianUs << ','
			 << throng::computeStats(SteerNs).medianUs << ',' << throng::computeStats(MoveNs).medianUs << ','
			 << FTaskGraphInterface::Get().GetNumWorkerThreads() << '\n';
		return File ? 0 : 2;
	}

	FDelayedAutoRegisterHelper RunWhenObjectsAreReady(EDelayedRegisterRunPhase::ObjectSystemReady, []
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("throng")))
		{
			FPlatformMisc::RequestExitWithStatus(true, static_cast<uint8>(RunBench()));
		}
	});
}

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, ThrongMass, "ThrongMass");
