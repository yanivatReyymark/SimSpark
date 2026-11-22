using UnrealBuildTool;

public class ScenarioCore : ModuleRules
{
	public ScenarioCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "GeoreferencedViewer", "NavigationSystem" });

		// run-control panel is built in C++ (no Widget Blueprint)
		PrivateDependencyModuleNames.AddRange(new string[] { "UMG", "Slate", "SlateCore", "Json", "Sockets", "Networking", "Landscape" });
	}
}
