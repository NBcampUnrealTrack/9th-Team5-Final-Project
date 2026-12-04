#include "Core/Framework/ASMoveCursorIndicator.h"
#include "Core/Framework/ASMoveCursorSettings.h"

#include "CollisionQueryParams.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SceneComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RotationMatrix.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	using UE::Geometry::FDynamicMesh3;

	constexpr float RingRadius = 33.0f;
	constexpr float RingWidth = 2.8f;
	constexpr float RingOutlineWidth = 1.4f;
	constexpr float SurfaceLift = 2.0f;
	constexpr float TravelDuration = 0.375f;
	const FVector2D ApproachStart(33.5, 13.0);
	const FVector2D ApproachControlIn(17.0, 13.0);
	const FVector2D ApproachControlOut(0.0, 8.0);
	const FVector4f RingColor(0.025f, 0.65f, 0.44f, 1.0f);
	const FVector4f ArrowColor(0.025f, 0.80f, 0.54f, 1.0f);
	const FVector4f OutlineColor(0.006f, 0.017f, 0.014f, 1.0f);
	const FName OpacityParameter(TEXT("Opacity"));

	void AddTriangle(FDynamicMesh3& Mesh, const FVector& A, const FVector& B, const FVector& C, const FVector4f& Color)
	{
		const int32 VertexA = Mesh.AppendVertex(A);
		const int32 VertexB = Mesh.AppendVertex(B);
		const int32 VertexC = Mesh.AppendVertex(C);
		// Unreal renders clockwise faces.
		const int32 Triangle = Mesh.AppendTriangle(VertexA, VertexC, VertexB);
		UE::Geometry::FDynamicMeshColorOverlay& Colors = *Mesh.Attributes()->PrimaryColors();
		const int32 ColorA = Colors.AppendElement(Color);
		const int32 ColorB = Colors.AppendElement(Color);
		const int32 ColorC = Colors.AppendElement(Color);
		Colors.SetTriangle(Triangle, UE::Geometry::FIndex3i(ColorA, ColorC, ColorB));
	}

	void AddQuad(FDynamicMesh3& Mesh, const FVector& A, const FVector& B, const FVector& C,
		const FVector& D, const FVector4f& Color)
	{
		AddTriangle(Mesh, A, B, C, Color);
		AddTriangle(Mesh, A, C, D, Color);
	}

	FDynamicMesh3 MakeRing()
	{
		FDynamicMesh3 Mesh;
		Mesh.EnableAttributes();
		Mesh.Attributes()->EnablePrimaryColors();
		constexpr int32 Segments = 64;
		constexpr float InnerRadius = RingRadius - RingWidth;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const double Angle = UE_TWO_PI * Index / Segments;
			const double NextAngle = UE_TWO_PI * (Index + 1) / Segments;
			const FVector From(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
			const FVector To(FMath::Cos(NextAngle), FMath::Sin(NextAngle), 0.0);
			AddQuad(Mesh, From * (InnerRadius - RingOutlineWidth), From * InnerRadius,
				To * InnerRadius, To * (InnerRadius - RingOutlineWidth), OutlineColor);
			AddQuad(Mesh, From * InnerRadius, From * RingRadius, To * RingRadius, To * InnerRadius, RingColor);
			AddQuad(Mesh, From * RingRadius, From * (RingRadius + RingOutlineWidth),
				To * (RingRadius + RingOutlineWidth), To * RingRadius, OutlineColor);
		}
		UE::Geometry::FMeshNormals::InitializeOverlayToPerTriangleNormals(Mesh.Attributes()->PrimaryNormals());
		return Mesh;
	}

	FDynamicMesh3 MakeArrow()
	{
		// The tip sits at the origin and points along +X.
		const FVector2D Outline[] = {
			{0.0, 0.0}, {-6.6, 5.2}, {-6.6, 2.05}, {-13.0, 2.05},
			{-13.0, -2.05}, {-6.6, -2.05}, {-6.6, -5.2}
		};
		const FVector2D Inset[] = {
			{-1.2, 0.0}, {-5.85, 3.66}, {-5.85, 1.3}, {-12.25, 1.3},
			{-12.25, -1.3}, {-5.85, -1.3}, {-5.85, -3.66}
		};
		const FIntVector CapTriangles[] = {{0, 1, 6}, {2, 3, 4}, {2, 4, 5}};
		constexpr double HalfThickness = 1.5;

		FDynamicMesh3 Mesh;
		Mesh.EnableAttributes();
		Mesh.Attributes()->EnablePrimaryColors();
		for (const FIntVector& Triangle : CapTriangles)
		{
			AddTriangle(Mesh, FVector(Inset[Triangle.X], HalfThickness), FVector(Inset[Triangle.Y], HalfThickness),
				FVector(Inset[Triangle.Z], HalfThickness), ArrowColor);
			AddTriangle(Mesh, FVector(Inset[Triangle.Z], -HalfThickness), FVector(Inset[Triangle.Y], -HalfThickness),
				FVector(Inset[Triangle.X], -HalfThickness), ArrowColor);
		}
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Outline); ++Index)
		{
			const int32 Next = (Index + 1) % UE_ARRAY_COUNT(Outline);
			const FVector Top(Outline[Index], HalfThickness);
			const FVector NextTop(Outline[Next], HalfThickness);
			const FVector Bottom(Outline[Index], -HalfThickness);
			const FVector NextBottom(Outline[Next], -HalfThickness);
			AddQuad(Mesh, Top, NextTop, FVector(Inset[Next], HalfThickness), FVector(Inset[Index], HalfThickness),
				OutlineColor);
			AddQuad(Mesh, Bottom, FVector(Inset[Index], -HalfThickness), FVector(Inset[Next], -HalfThickness),
				NextBottom, OutlineColor);
			AddQuad(Mesh, Top, Bottom, NextBottom, NextTop, OutlineColor);
		}
		UE::Geometry::FMeshNormals::InitializeOverlayToPerTriangleNormals(Mesh.Attributes()->PrimaryNormals());
		return Mesh;
	}

	void ConfigureMesh(UDynamicMeshComponent& Mesh, USceneComponent& Root)
	{
		Mesh.SetupAttachment(&Root);
		Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh.SetGenerateOverlapEvents(false);
		Mesh.SetCanEverAffectNavigation(false);
		Mesh.SetCastShadow(false);
		Mesh.SetReceivesDecals(false);
	}
}

AASMoveCursorIndicator::AASMoveCursorIndicator()
{
	PrimaryActorTick.bCanEverTick = true;
	InitialLifeSpan = 1.25f; // Replaced by the Move Cursor settings in Initialize().
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Ring = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("Ring"));
	ConfigureMesh(*Ring, *GetRootComponent());
	Ring->SetVisibility(false);

	Arrows.Reserve(ArrowCount);
	for (int32 Index = 0; Index < ArrowCount; ++Index)
	{
		UDynamicMeshComponent* Arrow = CreateDefaultSubobject<UDynamicMeshComponent>(
			FName(*FString::Printf(TEXT("Arrow%d"), Index)));
		ConfigureMesh(*Arrow, *GetRootComponent());
		Arrows.Add(Arrow);
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
		TEXT("/Game/ApocalypseSurvival/Core/Effects/MoveCursor/M_MoveCursorSolid.M_MoveCursorSolid"));
	SolidMaterial = Material.Object;
}

void AASMoveCursorIndicator::Spawn(AActor& Owner, const FVector& Destination, UNiagaraSystem* RingFX)
{
	UWorld* World = Owner.GetWorld();
	if (!World || Destination.ContainsNaN())
	{
		return;
	}

	FVector Center = Destination;
	FVector SurfaceNormal = FVector::UpVector;
	FCollisionObjectQueryParams GroundObjects;
	GroundObjects.AddObjectTypesToQuery(ECC_WorldStatic);
	GroundObjects.AddObjectTypesToQuery(ECC_WorldDynamic);
	const FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MoveCursorGround), true, &Owner);
	FHitResult Ground;
	if (World->LineTraceSingleByObjectType(Ground, Destination + FVector(0, 0, 24),
		Destination - FVector(0, 0, 64), GroundObjects, QueryParams) && Ground.ImpactNormal.Z > 0.5)
	{
		Center = Ground.ImpactPoint;
		SurfaceNormal = Ground.ImpactNormal;
	}

	const FTransform Transform(FRotationMatrix::MakeFromZ(SurfaceNormal).ToQuat(), Center + SurfaceNormal * SurfaceLift);
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = &Owner;
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AASMoveCursorIndicator* Indicator = World->SpawnActor<AASMoveCursorIndicator>(StaticClass(), Transform, SpawnParams))
	{
		Indicator->Initialize(RingFX);
	}
}

void AASMoveCursorIndicator::Initialize(UNiagaraSystem* RingFX)
{
	const UASMoveCursorSettings* Settings = GetDefault<UASMoveCursorSettings>();
	SetLifeSpan(FMath::Max(Settings->FadeDelay + Settings->FadeDuration, TravelDuration));
	// Existing MoveCursorFX assignments can still supply the ring.
	const bool bSpawnedRing = IsValid(RingFX) && UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		this, RingFX, GetActorLocation(), GetActorRotation());
	if (!SolidMaterial)
	{
		return;
	}

	if (!bSpawnedRing)
	{
		static const FDynamicMesh3 RingMesh = MakeRing();
		RingMaterial = UMaterialInstanceDynamic::Create(SolidMaterial, this);
		Ring->SetMaterial(0, RingMaterial);
		Ring->SetMesh(FDynamicMesh3(RingMesh));
		Ring->SetVisibility(true);
	}

	static const FDynamicMesh3 ArrowMesh = MakeArrow();
	ArrowMaterial = UMaterialInstanceDynamic::Create(SolidMaterial, this);
	for (UDynamicMeshComponent* Arrow : Arrows)
	{
		Arrow->SetMaterial(0, ArrowMaterial);
		Arrow->SetMesh(FDynamicMesh3(ArrowMesh));
	}
	UpdatePresentation();
}

void AASMoveCursorIndicator::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	UpdatePresentation();
}

void AASMoveCursorIndicator::UpdatePresentation()
{
	const float Time = FMath::Clamp(Age / TravelDuration, 0.0f, 1.0f);
	const float Remaining = 1.0f - Time;
	if (RingMaterial)
	{
		const UASMoveCursorSettings* Settings = GetDefault<UASMoveCursorSettings>();
		RingMaterial->SetScalarParameterValue(OpacityParameter, UASMoveCursorSettings::ComputeFadeOpacity(
			Age, Settings->FadeDelay, Settings->FadeDuration, Settings->MinOpacity, Settings->bSmoothFade));
	}

	const float ArrowFade = 1.0f - FMath::SmoothStep(0.62f, 0.97f, Time);
	if (ArrowMaterial)
	{
		ArrowMaterial->SetScalarParameterValue(OpacityParameter, ArrowFade);
	}

	// Cubic curve with a horizontal start and vertical finish. Aim is calculated
	// separately so the arrowheads keep pointing at the center of the ground ring.
	const FVector2D Offset = ApproachStart * (Remaining * Remaining * Remaining)
		+ ApproachControlIn * (3.0f * Remaining * Remaining * Time)
		+ ApproachControlOut * (3.0f * Remaining * Time * Time);
	for (int32 Index = 0; Index < Arrows.Num(); ++Index)
	{
		UDynamicMeshComponent& Arrow = *Arrows[Index];
		if (ArrowFade <= 0.0f)
		{
			Arrow.SetVisibility(false);
			continue;
		}

		const double Angle = FMath::DegreesToRadians(26.0 + Index * 90.0);
		const FVector Outward(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
		const FVector Tip = Outward * Offset.X + FVector::UpVector * Offset.Y;
		const FVector Side(Outward.Y, -Outward.X, 0.0);
		Arrow.SetRelativeLocationAndRotation(Tip, FRotationMatrix::MakeFromXY(-Tip, Side).ToQuat());
	}
}
