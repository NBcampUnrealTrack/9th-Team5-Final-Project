#include "Characters/Enemy/BossSpider/ASBossSpiderStoneRupture.h"

#include "CollisionQueryParams.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SceneComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	using namespace UE::Geometry;

	constexpr float RiseDuration = 0.16f;
	constexpr float DustTriggerAge = 0.025f;
	constexpr float SinkStart = 0.43f;
	constexpr float SinkDuration = 0.30f;
	constexpr float VisibleDuration = 0.88f;
	const FName GlowStrength(TEXT("GlowStrength"));
	const FVector4f FractureColor(0.18f, 0.027f, 0.34f, 1.0f);

	void AppendFace(FDynamicMesh3& Mesh, const FVector& A, const FVector& B, const FVector& C,
		const FVector4f& Color)
	{
		const int32 VertexA = Mesh.AppendVertex(A);
		const int32 VertexB = Mesh.AppendVertex(B);
		const int32 VertexC = Mesh.AppendVertex(C);
		// The shape math uses outward cross products. Unreal renders clockwise faces.
		const int32 Triangle = Mesh.AppendTriangle(VertexA, VertexC, VertexB);
		FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
		const int32 ColorA = Colors->AppendElement(Color);
		const int32 ColorB = Colors->AppendElement(Color);
		const int32 ColorC = Colors->AppendElement(Color);
		Colors->SetTriangle(Triangle, FIndex3i(ColorA, ColorC, ColorB));
	}

	void AppendStone(FDynamicMesh3& Mesh, FRandomStream& Random, float Height, float HalfWidth,
		float HalfDepth, float Lean)
	{
		constexpr int32 Sides = 6;
		const float Profile[] = {0.72f, 1.0f, 0.76f, 0.21f};
		const float Elevation[] = {-0.40f, 0.02f, 0.62f, 0.92f};
		FVector Points[UE_ARRAY_COUNT(Profile)][Sides];
		const float Phase = Random.FRandRange(0.0f, UE_TWO_PI);
		for (int32 Layer = 0; Layer < UE_ARRAY_COUNT(Profile); ++Layer)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const float Angle = Phase + UE_TWO_PI * Side / Sides;
				const float Shape = Profile[Layer] * Random.FRandRange(0.79f, 1.14f);
				const float Z = Elevation[Layer] * Height;
				Points[Layer][Side] = FVector(Z * Lean + FMath::Cos(Angle) * HalfDepth * Shape,
					FMath::Sin(Angle) * HalfWidth * Shape, Z + Height * Random.FRandRange(-0.065f, 0.065f));
			}
		}

		for (int32 Layer = 0; Layer < UE_ARRAY_COUNT(Profile) - 1; ++Layer)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const int32 Next = (Side + 1) % Sides;
				const FVector& A = Points[Layer][Side];
				const FVector& B = Points[Layer][Next];
				const FVector& C = Points[Layer + 1][Side];
				const FVector& D = Points[Layer + 1][Next];
				const float Shade = Random.FRandRange(0.034f, 0.13f);
				const FVector4f StoneColor(Shade * 0.87f, Shade * 0.74f, Shade, 0.0f);
				AppendFace(Mesh, A, B, C, StoneColor);
				AppendFace(Mesh, B, D, C, StoneColor * 0.80f);

				// The veins follow the surface of individual facets as the rock moves.
				if (Layer > 0 && (Side + Layer) % 3 == 0)
				{
					const FVector Lift = FVector::CrossProduct(B - A, C - A).GetSafeNormal() * 0.65f;
					AppendFace(Mesh, A * 0.68 + B * 0.28 + C * 0.04 + Lift,
						A * 0.58 + B * 0.34 + C * 0.08 + Lift,
						A * 0.10 + B * 0.05 + C * 0.85 + Lift, FractureColor);
				}
			}
		}
		const FVector Tip(Height * Lean, 0.0f, Height * 1.06f);
		const FVector (&Top)[Sides] = Points[UE_ARRAY_COUNT(Profile) - 1];
		for (int32 Side = 0; Side < Sides; ++Side)
		{
			AppendFace(Mesh, Top[Side], Top[(Side + 1) % Sides], Tip, FVector4f(0.09f, 0.076f, 0.11f, 0.0f));
		}
	}

	bool FindFloor(const UWorld& World, const FVector& Position, FVector& Floor)
	{
		// Match the telegraph decal's ground channels, including movable map floors.
		FCollisionObjectQueryParams GroundObjects;
		GroundObjects.AddObjectTypesToQuery(ECC_WorldStatic);
		GroundObjects.AddObjectTypesToQuery(ECC_WorldDynamic);

		FHitResult Hit;
		if (!World.LineTraceSingleByObjectType(Hit, Position + FVector(0, 0, 170), Position - FVector(0, 0, 500),
			GroundObjects, FCollisionQueryParams(SCENE_QUERY_STAT(SpiderRuptureFloor)))
			|| Hit.ImpactNormal.Z < 0.55f)
		{
			return false;
		}
		Floor = Hit.ImpactPoint;
		return true;
	}

	UDynamicMeshComponent* CreateMesh(AActor& Owner, FDynamicMesh3&& Mesh, const FTransform& Transform,
		UMaterialInterface* Material, bool bCastShadow)
	{
		FMeshNormals::InitializeOverlayToPerTriangleNormals(Mesh.Attributes()->PrimaryNormals());
		UDynamicMeshComponent* Component = NewObject<UDynamicMeshComponent>(&Owner, NAME_None, RF_Transient);
		Owner.AddInstanceComponent(Component);
		Component->SetupAttachment(Owner.GetRootComponent());
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->SetReceivesDecals(false);
		Component->SetCastShadow(bCastShadow);
		Component->SetRelativeTransform(Transform);
		Component->SetMaterial(0, Material);
		Component->SetMesh(MoveTemp(Mesh));
		Component->SetVisibility(false);
		Component->RegisterComponent();
		return Component;
	}
}

AASBossSpiderStoneRupture::AASBossSpiderStoneRupture()
{
	bReplicates = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MaterialFinder(
		TEXT("/Game/ApocalypseSurvival/Characters/Enemy/BossSpider/VFX/CeilingSlam/M_BossSpider_StoneRupture.M_BossSpider_StoneRupture"));
	StoneMaterial = MaterialFinder.Object;
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DustFinder(
		TEXT("/Game/ApocalypseSurvival/Characters/Enemy/BossSpider/VFX/CeilingSlam/NS_BossSpider_StoneRuptureDust.NS_BossSpider_StoneRuptureDust"));
	DustSystem = DustFinder.Object;
}

void AASBossSpiderStoneRupture::Spawn(AActor& Source, const FVector& Origin, float InRadius, float InWidth, bool bIsLanding)
{
	UWorld* World = Source.GetWorld();
	if (!Source.HasAuthority() || !World || Origin.ContainsNaN() || InRadius <= 0.0f || InWidth <= 0.0f)
	{
		return;
	}

	const FTransform Transform(FRotator::ZeroRotator, Origin);
	if (AASBossSpiderStoneRupture* Effect = World->SpawnActorDeferred<AASBossSpiderStoneRupture>(
		StaticClass(), Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
	{
		Effect->RingRadius = InRadius;
		Effect->RingWidth = InWidth;
		Effect->bLanding = bIsLanding;
		Effect->StartServerTime = World->GetTimeSeconds();
		Effect->Seed = static_cast<int32>(HashCombine(GetTypeHash(Origin), GetTypeHash(Effect->StartServerTime)));
		Effect->FinishSpawning(Transform);
		Effect->SetLifeSpan(VisibleDuration + 0.6f);
	}
}

void AASBossSpiderStoneRupture::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ThisClass, RingRadius, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ThisClass, RingWidth, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ThisClass, bLanding, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ThisClass, Seed, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ThisClass, StartServerTime, COND_InitialOnly);
}

void AASBossSpiderStoneRupture::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer || RingRadius <= 0.0f || GetAge() >= VisibleDuration)
	{
		return;
	}

	using namespace UE::Geometry;
	const UWorld& World = *GetWorld();
	const FVector Origin = GetActorLocation();
	FRandomStream Random(Seed);
	// Increase coverage along the circumference as the burst travels outward.
	constexpr float InnerBurstRadius = 700.0f;
	constexpr float OuterBurstRadius = 1400.0f;
	const float OuterRingAlpha = bLanding ? 0.0f : FMath::Clamp(
		(RingRadius - InnerBurstRadius) / (OuterBurstRadius - InnerBurstRadius), 0.0f, 1.0f);
	const int32 StoneCount = bLanding ? 7 : FMath::RoundToInt(FMath::Lerp(8.0f, 14.0f, OuterRingAlpha));
	const float StartAngle = Random.FRandRange(0.0f, UE_TWO_PI);
	const float StoneSize = FMath::Clamp(RingWidth / (bLanding ? 195.0f : 320.0f), 0.20f, 1.15f);
	const float TangentialScale = FMath::Lerp(1.0f, 1.30f, OuterRingAlpha);
	const float HeightScale = FMath::Lerp(1.0f, 1.16f, OuterRingAlpha);
	constexpr float MainHeightScale = 1.25f;
	ActiveMaterial = UMaterialInstanceDynamic::Create(StoneMaterial, this);
	FDynamicMesh3 Fissures;
	Fissures.EnableAttributes();
	Fissures.Attributes()->EnablePrimaryColors();

	struct FStonePlacement
	{
		float Angle = 0.0f;
		float Radius = 0.0f;
		float HalfWidth = 0.0f;
		float Delay = 0.0f;
	};
	TArray<FStonePlacement, TInlineAllocator<14>> Placements;
	Placements.SetNum(StoneCount);

	for (int32 Index = 0; Index < StoneCount; ++Index)
	{
		FRandomStream StoneRandom(static_cast<int32>(Random.GetUnsignedInt()));
		const float Angle = StartAngle + UE_TWO_PI * (Index + StoneRandom.FRandRange(-0.31f, 0.31f)) / StoneCount;
		const FVector Outward(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
		const FVector Side(-Outward.Y, Outward.X, 0.0);
		const float Radius = FMath::Max(0.0f, RingRadius + RingWidth * StoneRandom.FRandRange(-0.14f, 0.03f));
		const float Height = StoneSize * HeightScale * MainHeightScale * StoneRandom.FRandRange(178.0f, 328.0f);
		const float HalfWidth = StoneSize * TangentialScale * 1.15f * StoneRandom.FRandRange(70.0f, 135.0f);
		const float HalfDepth = StoneSize * StoneRandom.FRandRange(48.0f, 76.0f);
		const float Lean = StoneRandom.FRandRange(0.28f, 0.44f) / (HeightScale * MainHeightScale);
		const float Yaw = FMath::RadiansToDegrees(Angle) + StoneRandom.FRandRange(-10.0f, 10.0f);
		FVector Floor;
		if (!FindFloor(World, Origin + Outward * Radius, Floor))
		{
			continue;
		}

		FDynamicMesh3 Slab;
		Slab.EnableAttributes();
		Slab.Attributes()->EnablePrimaryColors();
		AppendStone(Slab, StoneRandom, Height, HalfWidth, HalfDepth, Lean);
		const float Travel = Height * 1.12f + HalfDepth * 0.65f;
		const FVector Base = Floor - Origin;
		UDynamicMeshComponent* Component = CreateMesh(*this, MoveTemp(Slab),
			FTransform(FRotator(0, Yaw, 0), Base - FVector::UpVector * Travel), ActiveMaterial, true);
		const float Delay = static_cast<float>(0.018f * (Index % 4) + StoneRandom.FRandRange(0.0f, 0.062f));
		const float DustScale = FMath::Clamp(HalfWidth / 105.0f, 0.70f, 1.35f);
		Stones.Add({Component, Base, Travel, Delay, DustScale});
		Placements[Index] = {Angle, Radius, HalfWidth, Delay};

		for (const float Branch : {-1.0f, 1.0f})
		{
			FVector Bend;
			FVector Tip;
			const FVector BranchDirection = Branch * Side;
			if (FindFloor(World, Floor + BranchDirection * (HalfWidth * 0.92f) + Outward * (HalfDepth * 0.67f), Bend)
				&& FindFloor(World, Floor + BranchDirection * (HalfWidth * 1.76f) - Outward * (HalfDepth * 0.38f), Tip)
				&& FMath::Abs(Floor.Z - Bend.Z) < 70.0 && FMath::Abs(Bend.Z - Tip.Z) < 70.0)
			{
				const FVector Start = Base + FVector(0, 0, 3);
				Bend += FVector(0, 0, 3) - Origin;
				Tip += FVector(0, 0, 3) - Origin;
				const FVector Edge = Outward * (4.0 * StoneSize);
				// All faces must face up regardless of which way the branch extends.
				const FVector Left = Bend + Edge * Branch;
				const FVector Right = Bend - Edge * Branch;
				AppendFace(Fissures, Start, Left, Right, FractureColor);
				AppendFace(Fissures, Left, Tip, Right, FractureColor);
			}
		}
	}

	// Add a single low shard only where the main stones leave a wide gap.
	const float MinimumShardGap = 240.0f * StoneSize * TangentialScale;
	for (int32 Index = 0; Index < StoneCount; ++Index)
	{
		const FStonePlacement& Left = Placements[Index];
		const FStonePlacement& Right = Placements[(Index + 1) % StoneCount];
		if (Left.HalfWidth <= 0.0f || Right.HalfWidth <= 0.0f)
		{
			continue;
		}

		const float NextAngle = Index + 1 == StoneCount ? Right.Angle + UE_TWO_PI : Right.Angle;
		const float ArcLength = (NextAngle - Left.Angle) * (Left.Radius + Right.Radius) * 0.5f;
		const float LeftEdge = Left.HalfWidth * 0.80f;
		const float GapWidth = ArcLength - LeftEdge - Right.HalfWidth * 0.80f;
		if (GapWidth < MinimumShardGap)
		{
			continue;
		}

		FRandomStream ShardRandom(static_cast<int32>(Random.GetUnsignedInt()));
		const float Fraction = (LeftEdge + GapWidth * ShardRandom.FRandRange(0.44f, 0.56f)) / ArcLength;
		const float Angle = FMath::Lerp(Left.Angle, NextAngle, Fraction);
		const float Radius = FMath::Lerp(Left.Radius, Right.Radius, Fraction);
		const FVector Outward(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
		FVector Floor;
		if (!FindFloor(World, Origin + Outward * Radius, Floor))
		{
			continue;
		}

		const float Height = StoneSize * HeightScale * ShardRandom.FRandRange(55.0f, 78.0f);
		const float HalfWidth = StoneSize * TangentialScale * ShardRandom.FRandRange(52.0f, 76.0f);
		const float HalfDepth = StoneSize * ShardRandom.FRandRange(28.0f, 44.0f);
		const float Yaw = FMath::RadiansToDegrees(Angle) + ShardRandom.FRandRange(-8.0f, 8.0f);
		FDynamicMesh3 Shard;
		Shard.EnableAttributes();
		Shard.Attributes()->EnablePrimaryColors();
		AppendStone(Shard, ShardRandom, Height, HalfWidth, HalfDepth, 0.23f);
		const float Travel = Height * 1.12f + HalfDepth * 0.65f;
		const FVector Base = Floor - Origin;
		UDynamicMeshComponent* Component = CreateMesh(*this, MoveTemp(Shard),
			FTransform(FRotator(0, Yaw, 0), Base - FVector::UpVector * Travel), ActiveMaterial, true);
		const float Delay = (Left.Delay + Right.Delay) * 0.5f + 0.025f;
		Stones.Add({Component, Base, Travel, Delay, 1.0f, true});
	}

	if (Fissures.TriangleCount() > 0)
	{
		GroundFissures = CreateMesh(*this, MoveTemp(Fissures), FTransform::Identity, ActiveMaterial, false);
	}
	UpdatePresentation(GetAge());
	SetActorTickEnabled(!Stones.IsEmpty());
}

float AASBossSpiderStoneRupture::GetAge() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World->GetGameState();
	const double Time = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	return FMath::Max(0.0f, static_cast<float>(Time - StartServerTime));
}

void AASBossSpiderStoneRupture::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Age = GetAge();
	UpdatePresentation(Age);
	if (Age >= VisibleDuration)
	{
		SetActorTickEnabled(false);
	}
}

void AASBossSpiderStoneRupture::UpdatePresentation(float Age)
{
	for (FStone& Stone : Stones)
	{
		const float LocalAge = Age - Stone.Delay;
		if (!Stone.bDustTriggered && LocalAge >= DustTriggerAge)
		{
			Stone.bDustTriggered = true;
			// Late-replicated stones can already be above ground. Skip the dust in that case.
			if (DustSystem && LocalAge < RiseDuration)
			{
				const FVector DustLocation = GetActorLocation() + Stone.GroundLocation + FVector(0, 0, 12);
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, DustSystem, DustLocation, FRotator::ZeroRotator,
					FVector(Stone.DustScale), true, true, ENCPoolMethod::AutoRelease);
			}
		}
		const bool bVisible = LocalAge >= 0.0f && LocalAge < SinkStart + SinkDuration;
		Stone.Mesh->SetVisibility(bVisible);
		if (bVisible)
		{
			const float Rise = FMath::InterpEaseOut(0.0f, 1.0f, FMath::Clamp(LocalAge / RiseDuration, 0.0f, 1.0f), 2.7f);
			const float Sink = FMath::SmoothStep(0.0f, 1.0f, (LocalAge - SinkStart) / SinkDuration);
			Stone.Mesh->SetRelativeLocation(Stone.GroundLocation - FVector::UpVector * Stone.Travel * (1.0f - Rise + Sink));
		}
	}
	if (GroundFissures)
	{
		GroundFissures->SetVisibility(Age < 0.62f);
	}
	if (ActiveMaterial)
	{
		ActiveMaterial->SetScalarParameterValue(GlowStrength, FMath::Lerp(3.5f, 0.10f,
			FMath::SmoothStep(0.03f, 0.60f, Age)));
	}
}
