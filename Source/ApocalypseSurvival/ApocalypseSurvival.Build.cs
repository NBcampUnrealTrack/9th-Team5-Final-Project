// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ApocalypseSurvival : ModuleRules
{
	public ApocalypseSurvival(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bool WithSteamAvatars = Target.Platform == UnrealTargetPlatform.Win64 && Target.Type != TargetType.Server;
		PrivateDefinitions.Add("AS_WITH_STEAM_AVATARS=" + (WithSteamAvatars ? "1" : "0"));
		if (WithSteamAvatars) AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings",
			"OnlineSubsystem",
			"OnlineSubsystemUtils",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"NavigationSystem",

			// MVVM
			"UMG",
			"ModelViewViewModel",

			// StateTree
			"StateTreeModule",
			"GameplayStateTreeModule",

			// GAS
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",

			// Mass Framework
			"MassCore",
			"MassEntity",
			"MassCommon",
			"MassSpawner",
			"MassSimulation",
			"MassLOD",
			"MassMovement",
			"MassRepresentation",
			"MassActors",
			"MassSignals",

			// Mass AI / Navigation
			"MassNavigation",
			"MassNavMeshNavigation",
			"MassAIBehavior",

			// Mass Multiplayer
			"MassReplication",
			"MassAIReplication",
			"NetCore",

			"Niagara",
			"Slate",
			"SlateCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"AnimToTexture",
			"AssetRegistry",
			"MoviePlayer",
			"RenderCore",
			"GeometryCore",
			"GeometryFramework",
			"CoreOnline",
			"EngineSettings",
			"SlateCore",
			"NavCorridor"
		});

		PublicIncludePaths.AddRange(new string[] {
			"ApocalypseSurvival",
			"ApocalypseSurvival/Variant_Strategy",
			"ApocalypseSurvival/Variant_Strategy/UI",
			"ApocalypseSurvival/Variant_TwinStick",
			"ApocalypseSurvival/Variant_TwinStick/AI",
			"ApocalypseSurvival/Variant_TwinStick/Gameplay",
			"ApocalypseSurvival/Variant_TwinStick/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

	}
}
