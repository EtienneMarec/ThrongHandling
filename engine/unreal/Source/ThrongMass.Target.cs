using UnrealBuildTool;

public class ThrongMassTarget : TargetRules
{
	public ThrongMassTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("ThrongMass");
	}
}
