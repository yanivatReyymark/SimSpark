using UnrealBuildTool;

public class ScenarioCore : ModuleRules
{
	public ScenarioCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "GeoreferencedViewer", "NavigationSystem" });

		// run-control panel is built in C++ (no Widget Blueprint)
		PrivateDependencyModuleNames.AddRange(new string[] { "UMG", "Slate", "SlateCore", "Json", "Sockets", "Networking", "Landscape" });

		// route.commit writes a route edited during Play back into the level (editor only)
		// Mark roads (AScenarioRoadAreas) reads the road meshes' source triangles (editor only)
		if (Target.bBuildEditor)
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "MeshDescription", "StaticMeshDescription" });
	}
}
