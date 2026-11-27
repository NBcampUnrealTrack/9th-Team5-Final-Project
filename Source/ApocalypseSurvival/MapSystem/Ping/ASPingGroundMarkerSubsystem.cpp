#include "MapSystem/Ping/ASPingGroundMarkerSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

bool UASPingGroundMarkerSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UASPingGroundMarkerSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->HasBegunPlay())
	{
		return;
	}

	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
	if (!Definition || Definition->PingGroundMaterial.IsNull())
	{
		DestroyMarkers();
		return;
	}

	if (!bTriedLoadingAssets)
	{
		bTriedLoadingAssets = true;
		GroundMaterial = Definition->PingGroundMaterial.LoadSynchronous();
		if (!GroundMaterial)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("Failed to load ping ground material: %s"),
				*Definition->PingGroundMaterial.ToString());
			return;
		}

		PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		if (!PlaneMesh)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("Failed to load the ping ground marker plane."));
		}
	}
	if (!GroundMaterial || !PlaneMesh)
	{
		return;
	}

	const UASPingSubsystem* PingSubsystem = World->GetSubsystem<UASPingSubsystem>();
	const TArray<FASPingState> ActivePings = PingSubsystem ? PingSubsystem->GetActivePings() : TArray<FASPingState>();
	if (ActivePings.IsEmpty())
	{
		DestroyMarkers();
		return;
	}

	if (!IsValid(MarkerOwner))
	{
		DestroyMarkers();

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags |= RF_Transient;
		MarkerOwner = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParameters);
		if (!MarkerOwner)
		{
			return;
		}

		MarkerOwner->SetReplicates(false);
		USceneComponent* Root = NewObject<USceneComponent>(MarkerOwner, NAME_None, RF_Transient);
		MarkerOwner->SetRootComponent(Root);
		Root->RegisterComponent();
	}

	static const FName ColorParameter(TEXT("Color"));
	static const FName AgeParameter(TEXT("Age"));
	static const FName FadeParameter(TEXT("Fade"));

	TSet<int32> ActivePingIds;
	ActivePingIds.Reserve(ActivePings.Num());
	for (const FASPingState& Ping : ActivePings)
	{
		ActivePingIds.Add(Ping.PingId);

		UStaticMeshComponent* Marker = Markers.FindRef(Ping.PingId);
		if (!IsValid(Marker))
		{
			Marker = CreateMarker(Ping.Location + FVector(0.0, 0.0, Definition->PingGroundHeight), Definition->PingGroundRadius);
			Markers.Add(Ping.PingId, Marker);
		}

		UMaterialInstanceDynamic* Material = CastChecked<UMaterialInstanceDynamic>(Marker->GetMaterial(0));
		const float Age = UASPingSubsystem::GetPingAge(this, Ping);
		Material->SetVectorParameterValue(ColorParameter, UASPingSubsystem::GetTypeColor(Ping.Type));
		Material->SetScalarParameterValue(AgeParameter, Age);
		Material->SetScalarParameterValue(FadeParameter, FMath::Clamp(ASPing::DurationSeconds - Age, 0.0f, 1.0f));
	}

	for (auto It = Markers.CreateIterator(); It; ++It)
	{
		if (!ActivePingIds.Contains(It.Key()))
		{
			if (IsValid(It.Value()))
			{
				It.Value()->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}
}

TStatId UASPingGroundMarkerSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASPingGroundMarkerSubsystem, STATGROUP_Tickables);
}

void UASPingGroundMarkerSubsystem::Deinitialize()
{
	DestroyMarkers();
	if (IsValid(MarkerOwner) && MarkerOwner->GetWorld() && !MarkerOwner->GetWorld()->bIsTearingDown)
	{
		MarkerOwner->Destroy();
	}
	MarkerOwner = nullptr;
	GroundMaterial = nullptr;
	PlaneMesh = nullptr;
	bTriedLoadingAssets = false;

	Super::Deinitialize();
}

UStaticMeshComponent* UASPingGroundMarkerSubsystem::CreateMarker(const FVector& Location, float Radius)
{
	UStaticMeshComponent* Marker = NewObject<UStaticMeshComponent>(MarkerOwner, NAME_None, RF_Transient);
	Marker->SetMobility(EComponentMobility::Movable);
	Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Marker->SetCastShadow(false);
	Marker->bReceivesDecals = false;
	Marker->SetCanEverAffectNavigation(false);
	Marker->SetGenerateOverlapEvents(false);
	Marker->SetStaticMesh(PlaneMesh);
	Marker->SetMaterial(0, UMaterialInstanceDynamic::Create(GroundMaterial, Marker));

	// 기본 평면은 한 변이 100cm다.
	const float Scale = Radius * 2.0f / 100.0f;
	Marker->SetWorldTransform(FTransform(FRotator::ZeroRotator, Location,
		FVector(Scale, Scale, 1.0)));
	Marker->RegisterComponent();
	Marker->AttachToComponent(MarkerOwner->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
	return Marker;
}

void UASPingGroundMarkerSubsystem::DestroyMarkers()
{
	for (const auto& Entry : Markers)
	{
		if (IsValid(Entry.Value))
		{
			Entry.Value->DestroyComponent();
		}
	}
	Markers.Reset();
}
