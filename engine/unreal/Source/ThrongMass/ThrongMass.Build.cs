using System.IO;
using UnrealBuildTool;

public class ThrongMass : ModuleRules
{
	public ThrongMass(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "MassCore", "MassEntity" });
		PrivateDependencyModuleNames.Add("AIModule"); // for THierarchicalHashGrid2D

		// The arithmetic of the repository is included as it is, and compiled with the floating-point rules and the
		// instruction set of the repository (cmake/ThrongCompilerFlags.cmake): the engine's default is /fp:fast.
		PrivateIncludePaths.Add(Path.GetFullPath(Path.Combine(ModuleDirectory, "../../../../src")));
		FPSemantics = FPSemanticsMode.Precise;
		MinCpuArchX64 = MinimumCpuArchitectureX64.AVX2;
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		bEnableExceptions = true;
		CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Off;
	}
}
