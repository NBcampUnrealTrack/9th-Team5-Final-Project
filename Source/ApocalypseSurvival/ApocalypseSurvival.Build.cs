// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using EpicGames.Core;
using UnrealBuildTool;

public class ApocalypseSurvival : ModuleRules
{
	// Spacewar, Valve's shared test App ID. Only this ID is staged automatically.
	private const int SharedTestSteamAppId = 480;

	public ApocalypseSurvival(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bool WithSteamAvatars = Target.Platform == UnrealTargetPlatform.Win64 && Target.Type != TargetType.Server;
		PrivateDefinitions.Add("AS_WITH_STEAM_AVATARS=" + (WithSteamAvatars ? "1" : "0"));
		if (WithSteamAvatars) AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
		StageSteamAppIdFile(Target);

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings",
			"ApplicationCore",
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
			"AnimationCore",
			"AnimToTexture",
			"AssetRegistry",
			"MoviePlayer",
			"RenderCore",
			"GeometryCore",
			"GeometryFramework",
			"Landscape",
			"Json",
			"CoreOnline",
			"EngineCameras",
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

	// Shipping builds do not write steam_appid.txt (the engine only does that outside Shipping),
	// so a packaged game started outside Steam never connects to Steam (in testing it quit by itself
	// within about 10 seconds). Stage the file next to the
	// game executable while the project uses the shared test App ID. A real App ID turns this off,
	// because Steam release images must not contain steam_appid.txt.
	private void StageSteamAppIdFile(ReadOnlyTargetRules Target)
	{
		if (Target.Platform != UnrealTargetPlatform.Win64 || Target.Type == TargetType.Editor
			|| Target.Type == TargetType.Server || Target.ProjectFile == null)
		{
			return;
		}

		ConfigHierarchy EngineIni = ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine,
			DirectoryReference.FromFile(Target.ProjectFile), Target.Platform);
		int SteamAppId;
		if (!EngineIni.GetInt32("OnlineSubsystemSteam", "SteamDevAppId", out SteamAppId)
			|| SteamAppId != SharedTestSteamAppId)
		{
			return;
		}

		string GeneratedDir = Path.Combine(Target.ProjectFile.Directory.FullName, "Intermediate", "Steam");
		string GeneratedFile = Path.Combine(GeneratedDir, "steam_appid.txt");
		string Contents = SteamAppId.ToString();
		if (!File.Exists(GeneratedFile) || File.ReadAllText(GeneratedFile) != Contents)
		{
			Directory.CreateDirectory(GeneratedDir);
			File.WriteAllText(GeneratedFile, Contents);
		}

		// The engine switches the working directory to the executable folder, where Steam looks.
		RuntimeDependencies.Add("$(TargetOutputDir)/steam_appid.txt", GeneratedFile, StagedFileType.NonUFS);
	}
}
