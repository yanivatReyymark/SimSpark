// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class SimSpark : ModuleRules
{
	public SimSpark(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore" });

		// Pixel Streaming 2: start the stream by itself once Play has a viewport (step 3.7)
		PrivateDependencyModuleNames.AddRange(new string[] { "PixelStreaming2", "PixelStreaming2Core", "PixelStreaming2Input", "PixelStreaming2Settings", "Slate", "SlateCore" });
		if (Target.bBuildEditor)
		{
			// in the editor, Play runs inside the level viewport: stream that, input included
			PrivateDependencyModuleNames.AddRange(new string[] { "PixelStreaming2Editor", "PixelStreaming2Servers" });
		}

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
