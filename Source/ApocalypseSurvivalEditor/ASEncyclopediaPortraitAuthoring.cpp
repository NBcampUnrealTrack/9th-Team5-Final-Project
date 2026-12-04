#include "Core/Encyclopedia/ASEncyclopediaMonsterCatalog.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterStatDefinition.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "MassEntityConfigAsset.h"
#include "MassRepresentationTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"
#include "Mass/Monster/Traits/ASMassMonsterVisualizationTrait.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
constexpr int32 PortraitSize = 256;
const FString PortraitFolder = TEXT("/Game/ApocalypseSurvival/Core/UI/Encyclopedia/Portraits/");
const FString EnemyDataFolder = TEXT("/Game/ApocalypseSurvival/Data/Enemy/");
const FString EnemyBlueprintFolder = TEXT("/Game/ApocalypseSurvival/Characters/Enemy/");

template <typename T>
const T* ReadTraitProperty(const UObject& Trait, FName FieldName)
{
	const auto* Field = FindFProperty<FStructProperty>(Trait.GetClass(), FieldName);
	return Field && Field->GetElementSize() == static_cast<int32>(sizeof(T)) ? Field->ContainerPtrToValuePtr<T>(&Trait) : nullptr;
}

FBox VisibleMeshBounds(AActor& Actor)
{
	FBox Bounds(ForceInit);
	TInlineComponentArray<UPrimitiveComponent*> Components(&Actor);
	Actor.SetActorHiddenInGame(false);
	for (UPrimitiveComponent* Component : Components)
	{
		const auto* Skeletal = Cast<USkeletalMeshComponent>(Component);
		const auto* Static = Cast<UStaticMeshComponent>(Component);
		if ((Skeletal && Skeletal->GetSkeletalMeshAsset()) || (Static && Static->GetStaticMesh()))
		{
			if (!Component->bHiddenInGame && Component->IsVisible())
			{
				Component->UpdateBounds();
				Bounds += Component->Bounds.GetBox();
			}
		}
		else
		{
			Component->SetVisibility(false);
		}
	}
	return Bounds;
}

FBox AddBlueprintMesh(FPreviewScene& Scene, UBlueprintGeneratedClass& Class, FName ComponentName)
{
	const USCS_Node* Node = Class.SimpleConstructionScript ? Class.SimpleConstructionScript->FindSCSNode(ComponentName) : nullptr;
	const auto* Template = Node ? Cast<UStaticMeshComponent>(Node->GetActualComponentTemplate(&Class)) : nullptr;
	if (!Template || !Template->GetStaticMesh())
	{
		UE_LOG(LogTemp, Warning, TEXT("No static mesh on Blueprint component %s in %s."), *ComponentName.ToString(), *Class.GetPathName());
		return FBox(ForceInit);
	}
	auto* Component = NewObject<UStaticMeshComponent>();
	Component->SetStaticMesh(Template->GetStaticMesh());
	for (int32 Index = 0; Index < Template->GetNumMaterials(); ++Index)
		Component->SetMaterial(Index, Template->GetMaterial(Index));
	Scene.AddComponent(Component, Template->GetRelativeTransform());
	return Component->Bounds.GetBox();
}

FBox AddMassModel(FPreviewScene& Scene, const UMassEntityConfigAsset& Config)
{
	const auto* Trait = Config.FindTrait(UASMassMonsterVisualizationTrait::StaticClass());
	if (!Trait) return FBox(ForceInit);

	const auto* Skeletal = ReadTraitProperty<FASMassMonsterPresentationConfigFragment>(*Trait, TEXT("SkeletalPresentation"));
	if (Skeletal && Skeletal->SkeletalMesh)
	{
		auto* Actor = Scene.GetWorld()->SpawnActor<AASMassMonsterSkeletalPresentationActor>();
		if (!Actor) return FBox(ForceInit);
		Actor->ApplyConfiguration(*Skeletal);
		Actor->PreparePresentationPose();
		Actor->SetPresentationVisible(true);
		return VisibleMeshBounds(*Actor);
	}

	FBox Bounds(ForceInit);
	const auto* Static = ReadTraitProperty<FStaticMeshInstanceVisualizationDesc>(*Trait, TEXT("StaticMeshInstanceDesc"));
	if (!Static) return Bounds;
	for (const FMassStaticMeshInstanceVisualizationMeshDesc& Part : Static->Meshes)
	{
		if (!Part.Mesh) continue;
		auto* Component = NewObject<UStaticMeshComponent>();
		Component->SetStaticMesh(Part.Mesh);
		for (int32 Index = 0; Index < Part.MaterialOverrides.Num(); ++Index)
			Component->SetMaterial(Index, Part.MaterialOverrides[Index]);
		const FTransform Transform = Static->bUseTransformOffset ? Part.LocalTransform * Static->TransformOffset : Part.LocalTransform;
		Scene.AddComponent(Component, Transform);
		Bounds += Component->Bounds.GetBox();
	}
	return Bounds;
}

const FVector DefaultViewDirection(1, -0.67, 0.70);

bool CapturePortrait(FPreviewScene& Scene, const FBox& Bounds, TArray<FColor>& Pixels,
	const FVector& ViewDirection = DefaultViewDirection)
{
	if (!Bounds.IsValid || Bounds.GetExtent().IsNearlyZero()) return false;

	auto* Fill = NewObject<UDirectionalLightComponent>();
	Fill->SetIntensity(1.5f);
	Fill->SetLightColor(FLinearColor(.58f, .76f, 1.0f));
	Fill->SetCastShadows(false);
	Scene.AddComponent(Fill, FTransform(FRotator(-18, 140, 0)));

	auto* Target = NewObject<UTextureRenderTarget2D>();
	Target->ClearColor = FLinearColor(0, 0, 0, 1);
	Target->InitCustomFormat(PortraitSize, PortraitSize, PF_FloatRGBA, true);
	Target->UpdateResourceImmediate(true);

	auto* Camera = NewObject<USceneCaptureComponent2D>();
	Camera->TextureTarget = Target;
	Camera->CaptureSource = SCS_SceneColorHDR;
	Camera->ProjectionType = ECameraProjectionMode::Orthographic;
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	Camera->bAutoCalculateOrthoPlanes = true;
	Camera->ShowFlags.SetFog(false);
	Camera->ShowFlags.SetAtmosphere(false);

	const FVector Direction = ViewDirection.GetSafeNormal();
	const FRotator Rotation = (-Direction).Rotation();
	const FVector Extent = Bounds.GetExtent();
	const double Horizontal = FVector::DotProduct(Rotation.RotateVector(FVector::RightVector).GetAbs(), Extent);
	const double Vertical = FVector::DotProduct(Rotation.RotateVector(FVector::UpVector).GetAbs(), Extent);
	const double Distance = Extent.Length() * 3.0 + 100.0;
	Camera->OrthoWidth = 2.24 * FMath::Max(Horizontal, Vertical);
	Scene.AddComponent(Camera, FTransform(Rotation, Bounds.GetCenter() + Direction * Distance));
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	Scene.UpdateCaptureContents();
	Camera->CaptureScene();
	FlushRenderingCommands();

	FReadSurfaceDataFlags ReadFlags(RCM_MinMax);
	TArray<FLinearColor> Linear;
	if (!Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Linear, ReadFlags)
		|| Linear.Num() != PortraitSize * PortraitSize) return false;

	int32 Foreground = 0;
	Pixels.Reset(Linear.Num());
	for (const FLinearColor& Pixel : Linear)
	{
		const float Opacity = FMath::Clamp(1.0f - Pixel.A, 0.0f, 1.0f);
		if (Opacity > 0.5f) ++Foreground;
		FLinearColor Color = Pixel * 1.25f;
		Color.A = Opacity;
		Pixels.Add(Color.ToFColorSRGB());
	}
	const bool bValidForeground = Foreground > PortraitSize * PortraitSize / 100 && Foreground < PortraitSize * PortraitSize * 85 / 100;
	if (!bValidForeground)
		UE_LOG(LogTemp, Warning, TEXT("Monster portrait has %d foreground pixels."), Foreground);
	return bValidForeground;
}

bool SaveAsset(UObject& Asset)
{
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage* Package = Asset.GetOutermost();
	const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Package, &Asset, *File, Args);
}

bool SavePortraitPng(const FString& Folder, const FString& Name, const TArray<FColor>& Pixels)
{
	IFileManager::Get().MakeDirectory(*Folder, true);
	TArray64<uint8> PNG;
	FImageUtils::PNGCompressImageArray(PortraitSize, PortraitSize, MakeArrayView64(Pixels.GetData(), Pixels.Num()), PNG);
	return FFileHelper::SaveArrayToFile(PNG, *(Folder / (Name + TEXT(".png"))));
}

UTexture2D* SavePortrait(const FString& Name, const TArray<FColor>& Pixels)
{
	const FString PackageName = PortraitFolder + Name;
	const bool bNew = !FPackageName::DoesPackageExist(PackageName);
	UTexture2D* Texture = bNew
		? NewObject<UTexture2D>(CreatePackage(*PackageName), FName(*Name), RF_Public | RF_Standalone)
		: LoadObject<UTexture2D>(nullptr, *(PackageName + TEXT(".") + Name));
	if (!Texture) return nullptr;
	Texture->Source.Init(PortraitSize, PortraitSize, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
	Texture->SRGB = true;
	Texture->CompressionSettings = TC_EditorIcon;
	Texture->LODGroup = TEXTUREGROUP_UI;
	Texture->MipGenSettings = TMGS_NoMipmaps;
	Texture->PostEditChange();
	if (bNew) FAssetRegistryModule::AssetCreated(Texture);
	if (!SaveAsset(*Texture)) return nullptr;

	const FString PreviewFolder = FPaths::ProjectSavedDir() / TEXT("EncyclopediaPortraits");
	SavePortraitPng(PreviewFolder, Name, Pixels);
	UE_LOG(LogTemp, Display, TEXT("Saved monster portrait: %s"), *Texture->GetPathName());
	return Texture;
}

bool CaptureMassPortrait(const FString& Name, TArray<FColor>& Pixels)
{
	const FString ConfigName = TEXT("DA_MassMonster_") + Name;
	const FString ConfigPath = EnemyDataFolder + TEXT("MassEntityConfigs/") + ConfigName + TEXT(".") + ConfigName;
	const auto* Config = LoadObject<UMassEntityConfigAsset>(nullptr, *ConfigPath);
	if (!Config) return false;

	FPreviewScene Scene(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false));
	const FBox Bounds = AddMassModel(Scene, *Config);
	return CapturePortrait(Scene, Bounds, Pixels);
}

UTexture2D* CaptureActorPortrait(const FString& RelativePath, const FString& Name, FName OnlyComponent)
{
	const FString ClassName = FPackageName::GetShortName(RelativePath);
	const FString ClassPath = EnemyBlueprintFolder + RelativePath + TEXT(".") + ClassName + TEXT("_C");
	auto* Class = Cast<UBlueprintGeneratedClass>(LoadClass<AActor>(nullptr, *ClassPath));
	if (!Class) return nullptr;

	FPreviewScene Scene(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false));
	FBox Bounds(ForceInit);
	if (!OnlyComponent.IsNone())
	{
		Bounds = AddBlueprintMesh(Scene, *Class, OnlyComponent);
	}
	else if (AActor* Actor = Scene.GetWorld()->SpawnActor<AActor>(Class, FTransform::Identity))
	{
		Bounds = VisibleMeshBounds(*Actor);
	}
	FVector Direction = DefaultViewDirection;
	if (Name == TEXT("HumanoidBoss"))
	{
		Direction = FVector(1, 0.5, 0.26);
		Scene.SetLightDirection((-Direction).Rotation());
		Scene.SetLightBrightness(7.0f);
		Scene.SetSkyBrightness(1.5f);
	}
	TArray<FColor> Pixels;
	return CapturePortrait(Scene, Bounds, Pixels, Direction)
		? SavePortrait(TEXT("T_Portrait_") + Name, Pixels) : nullptr;
}
}

bool ASAuthorEncyclopediaPortraits(const FString& PreviewMassName)
{
	if (!FApp::CanEverRender())
	{
		UE_LOG(LogTemp, Error, TEXT("Monster portraits require -AllowCommandletRendering and a rendering RHI."));
		return false;
	}
	// The shared UI authoring commandlet otherwise creates a dummy scene, even with an active RHI.
	TGuardValue<bool> RenderAsClient(GIsClient, true);
	if (!PreviewMassName.IsEmpty())
	{
		if (FName::IsValidXName(PreviewMassName, INVALID_OBJECTNAME_CHARACTERS)
			&& FPackageName::GetShortName(PreviewMassName) == PreviewMassName)
		{
			TArray<FColor> Pixels;
			const FString Name = TEXT("T_Portrait_") + PreviewMassName;
			const FString PreviewFolder = FPaths::ProjectSavedDir() / TEXT("EncyclopediaPortraits/Preview");
			if (CaptureMassPortrait(PreviewMassName, Pixels) && SavePortraitPng(PreviewFolder, Name, Pixels))
			{
				UE_LOG(LogTemp, Display, TEXT("Saved Mass monster portrait preview: %s/%s.png"),
					*PreviewFolder, *Name);
				const FString ReferencePath = PortraitFolder + Name + TEXT(".") + Name;
				if (UTexture2D* Reference = LoadObject<UTexture2D>(nullptr, *ReferencePath);
					Reference && Reference->Source.GetFormat() == TSF_BGRA8
					&& Reference->Source.GetSizeX() == PortraitSize && Reference->Source.GetSizeY() == PortraitSize)
				{
					TArray64<uint8> ReferenceBytes;
					if (Reference->Source.GetMipData(ReferenceBytes, 0)
						&& ReferenceBytes.Num() == Pixels.Num() * sizeof(FColor))
					{
						const TArrayView<const FColor> ReferencePixels(
							reinterpret_cast<const FColor*>(ReferenceBytes.GetData()), Pixels.Num());
						int32 DifferentPixels = 0;
						int32 DifferentSilhouettePixels = 0;
						for (int32 Index = 0; Index < Pixels.Num(); ++Index)
						{
							DifferentPixels += Pixels[Index] != ReferencePixels[Index];
							DifferentSilhouettePixels += (Pixels[Index].A > 127) != (ReferencePixels[Index].A > 127);
						}
						UE_LOG(LogTemp, Display, TEXT("Mass monster portrait reference %s: %d/%d changed pixels, %d changed silhouette pixels."),
							*ReferencePath, DifferentPixels, Pixels.Num(), DifferentSilhouettePixels);
					}
				}
				return true;
			}
		}
		UE_LOG(LogTemp, Error, TEXT("Could not capture the Mass monster portrait preview: %s"), *PreviewMassName);
		return false;
	}
	auto* Catalog = GetDefault<UASEncyclopediaSettings>()->MonsterCatalog.LoadSynchronous();
	if (!Catalog) return false;

	bool bComplete = true;
	for (auto& Entry : Catalog->Monsters)
	{
		FString Name = Entry.MonsterStats.ToSoftObjectPath().GetAssetName();
		if (!Name.RemoveFromStart(TEXT("DA_MonsterStats_"))) continue;
		TArray<FColor> Pixels;
		UTexture2D* Portrait = CaptureMassPortrait(Name, Pixels) ? SavePortrait(TEXT("T_Portrait_") + Name, Pixels) : nullptr;
		if (!Portrait)
		{
			UE_LOG(LogTemp, Error, TEXT("Could not capture the Mass monster portrait: %s"), *Name);
			bComplete = false;
			continue;
		}
		Entry.Icon = Portrait;
	}

	struct FActorPortrait
	{
		const TCHAR* Name;
		const TCHAR* BlueprintPath;
		FName OnlyComponent = NAME_None;
	};
	const FActorPortrait Actors[] = {
		{TEXT("ArmoredSpider"), TEXT("Spider/BP_ArmoredSpider")},
		{TEXT("VenomSpider"), TEXT("Spider/BP_VenomSpider")},
		{TEXT("BossSpider"), TEXT("Spider/BP_BossSpider")},
		{TEXT("SpiderEliteEgg"), TEXT("Spider/BP_SpiderEliteEgg_Native"), TEXT("EggShell")},
		{TEXT("HumanoidBoss"), TEXT("HumanoidBoss/BP_HumanoidBoss")}
	};
	for (const FActorPortrait& Entry : Actors)
	{
		const FString DefinitionName = FString(TEXT("DA_")) + Entry.Name;
		const FString DefinitionPath = EnemyDataFolder + TEXT("Definitions/") + DefinitionName + TEXT(".") + DefinitionName;
		UTexture2D* Portrait = CaptureActorPortrait(Entry.BlueprintPath, Entry.Name, Entry.OnlyComponent);
		if (!Portrait)
		{
			UE_LOG(LogTemp, Error, TEXT("Could not capture the actor monster portrait: %s"), Entry.Name);
			bComplete = false;
			continue;
		}
		Catalog->ActorPortraits.Add(TSoftObjectPtr<UASMonsterDefinition>(FSoftObjectPath(DefinitionPath)), Portrait);
	}
	return SaveAsset(*Catalog) && bComplete;
}
