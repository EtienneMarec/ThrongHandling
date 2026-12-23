using UnrealBuildTool;

public class ThrongMassEditorTarget : TargetRules
{
	public ThrongMassEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("ThrongMass");
	}
}
