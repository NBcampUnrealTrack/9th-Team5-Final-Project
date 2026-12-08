using UnrealBuildTool;
public class ApocalypseSurvivalEditor : ModuleRules
{
 public ApocalypseSurvivalEditor(ReadOnlyTargetRules Target):base(Target)
 {
  PCHUsage=PCHUsageMode.UseExplicitOrSharedPCHs;
  // The independent authoring commandlets have file-local helpers with the same names.
  bUseUnity=false;
  PrivateDependencyModuleNames.AddRange(new[]{"Core","CoreUObject","Engine","UnrealEd","UMG","UMGEditor","Slate","SlateCore","Kismet","KismetCompiler","AssetRegistry","AssetTools","ApocalypseSurvival","ModelViewViewModel","ModelViewViewModelBlueprint","NavigationSystem","StateTreeModule","GameplayTags","GameplayAbilities","AnimGraph","AnimGraphRuntime","BlueprintGraph","Niagara"});
  PrivateDependencyModuleNames.AddRange(new[]{"MassSpawner","MassRepresentation","RenderCore","RHI","AnimToTexture","ImageCore","Json","AnimationCore"});
 }
}
