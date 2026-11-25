using UnrealBuildTool;
public class ApocalypseSurvivalEditor : ModuleRules
{
 public ApocalypseSurvivalEditor(ReadOnlyTargetRules Target):base(Target)
 {
  PCHUsage=PCHUsageMode.UseExplicitOrSharedPCHs;
  PrivateDependencyModuleNames.AddRange(new[]{"Core","CoreUObject","Engine","UnrealEd","UMG","UMGEditor","Slate","SlateCore","Kismet","KismetCompiler","AssetRegistry","AssetTools","ApocalypseSurvival","ModelViewViewModel","ModelViewViewModelBlueprint","NavigationSystem","StateTreeModule","GameplayTags","GameplayAbilities","AnimGraph","AnimGraphRuntime","BlueprintGraph"});
  PrivateDependencyModuleNames.AddRange(new[]{"AIModule","InputCore","MassCore","MassEntity","MassCommon","MassLOD","MassMovement","MassSpawner"});
 }
}
