#include "Characters/Enemy/Animation/ASAnimNotifyState_BossSpiderMeleeSlash.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyLibrary.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogBossSpiderMeleeSlash, Log, All);

namespace
{
	constexpr float PoseSamplesPerSecond = 120.0f;
	constexpr float HoldSeconds = 0.09f;
	constexpr float FadeSeconds = 0.22f;
	constexpr int32 RingSides = 10;
	constexpr int32 CornerSubdivisions = 5;

	void RoundSlashPath(TConstArrayView<FVector> Samples, TArray<FVector, TInlineAllocator<96>>& OutPoints)
	{
		OutPoints.Add(Samples[0]);
		for (int32 Index = 1; Index < Samples.Num() - 1; ++Index)
		{
			const FVector& Corner = Samples[Index];
			const FVector Incoming = Samples[Index - 1] - Corner;
			const FVector Outgoing = Samples[Index + 1] - Corner;
			const double Trim = FMath::Min(14.0, 0.38 * FMath::Min(Incoming.Size(), Outgoing.Size()));
			const FVector Begin = Corner + Incoming.GetSafeNormal() * Trim;
			const FVector End = Corner + Outgoing.GetSafeNormal() * Trim;
			// A quadratic corner stays inside the original three samples and keeps the foot-tip endpoints.
			for (int32 Step = 0; Step <= CornerSubdivisions; ++Step)
			{
				const double Alpha = double(Step) / CornerSubdivisions;
				const FVector BeforeCorner = FMath::Lerp(Begin, Corner, Alpha);
				const FVector AfterCorner = FMath::Lerp(Corner, End, Alpha);
				const FVector Point = FMath::Lerp(BeforeCorner, AfterCorner, Alpha);
				if (!OutPoints.Last().Equals(Point, 0.05))
				{
					OutPoints.Add(Point);
				}
			}
		}
		OutPoints.Add(Samples.Last());
	}

	UASBossSpiderMeleeSlashPlayback* FindPlayback(USkeletalMeshComponent& Mesh, int32 NotifyInstanceID)
	{
		TInlineComponentArray<UASBossSpiderMeleeSlashPlayback*> Playbacks(Mesh.GetOwner());
		for (UASBossSpiderMeleeSlashPlayback* Playback : Playbacks)
		{
			if (IsValid(Playback) && Playback->Matches(Mesh, NotifyInstanceID))
			{
				return Playback;
			}
		}
		return nullptr;
	}
}

UASAnimNotifyState_BossSpiderMeleeSlash::UASAnimNotifyState_BossSpiderMeleeSlash()
{
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
		TEXT("/Game/ApocalypseSurvival/Characters/Enemy/BossSpider/VFX/Melee/M_BossSpider_MeleeSlashPath.M_BossSpider_MeleeSlashPath"));
	SlashMaterial = Material.Object;
}

FString UASAnimNotifyState_BossSpiderMeleeSlash::GetNotifyName_Implementation() const
{
	return TEXT("Boss Spider Melee Slash");
}

void UASAnimNotifyState_BossSpiderMeleeSlash::NotifyBegin(USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	AActor* Owner = IsValid(MeshComp) ? MeshComp->GetOwner() : nullptr;
	const UWorld* World = IsValid(Owner) ? Owner->GetWorld() : nullptr;
	if (!SlashMaterial || !IsValid(Animation) || !World
		|| (!World->IsGameWorld() && World->WorldType != EWorldType::EditorPreview)
		|| World->GetNetMode() == NM_DedicatedServer
		|| FindPlayback(*MeshComp, EventReference.GetNotifyInstanceID()))
	{
		return;
	}

	UASBossSpiderMeleeSlashPlayback* Playback = NewObject<UASBossSpiderMeleeSlashPlayback>(Owner, NAME_None, RF_Transient);
	if (!Playback->Start(*MeshComp, *this, *Animation, EventReference))
	{
		Playback->DestroyComponent();
	}
}

void UASAnimNotifyState_BossSpiderMeleeSlash::NotifyTick(USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
	if (IsValid(MeshComp) && IsValid(MeshComp->GetOwner()))
	{
		if (UASBossSpiderMeleeSlashPlayback* Playback = FindPlayback(*MeshComp, EventReference.GetNotifyInstanceID()))
		{
			const UAnimMontage* Montage = Cast<UAnimMontage>(Animation);
			const UAnimInstance* Instance = MeshComp->GetAnimInstance();
			const float MontageTime = Montage && Instance ? Instance->Montage_GetPosition(Montage) : 0.0f;
			Playback->SetAnimationTime(FMath::Max(MontageTime, EventReference.GetCurrentAnimationTime()));
		}
	}
}

void UASAnimNotifyState_BossSpiderMeleeSlash::NotifyEnd(USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	if (IsValid(MeshComp) && IsValid(MeshComp->GetOwner()))
	{
		if (UASBossSpiderMeleeSlashPlayback* Playback = FindPlayback(*MeshComp, EventReference.GetNotifyInstanceID()))
		{
			Playback->Finish(UAnimNotifyLibrary::NotifyStateReachedEnd(EventReference));
		}
	}
}

UASBossSpiderMeleeSlashPlayback::UASBossSpiderMeleeSlashPlayback()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bAllowTickOnDedicatedServer = false;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	PrimaryComponentTick.EndTickGroup = TG_PostUpdateWork;
}

bool UASBossSpiderMeleeSlashPlayback::Start(USkeletalMeshComponent& InMesh,
	const UASAnimNotifyState_BossSpiderMeleeSlash& InNotify, const UAnimSequenceBase& Animation,
	const FAnimNotifyEventReference& EventReference)
{
	const FAnimNotifyEvent* NotifyEvent = EventReference.GetNotify();
	if (!NotifyEvent)
	{
		return false;
	}
	Mesh = &InMesh;
	Notify = &InNotify;
	NotifyInstanceID = EventReference.GetNotifyInstanceID();
	AnimationTime = FMath::Max(NotifyEvent->GetTriggerTime(), EventReference.GetCurrentAnimationTime());
	LeftPath.TipBone = InNotify.LeftTipBone;
	RightPath.TipBone = InNotify.RightTipBone;
	const bool bLeft = BuildAuthoredPath(LeftPath, Animation, *NotifyEvent);
	const bool bRight = BuildAuthoredPath(RightPath, Animation, *NotifyEvent);
	UE_LOG(LogBossSpiderMeleeSlash, Log, TEXT("%s: authored downstroke samples L=%d (%s), R=%d (%s)"),
		*Animation.GetName(), bLeft ? LeftPath.EndIndex - LeftPath.PeakIndex + 1 : 0, *LeftPath.TipBone.ToString(),
		bRight ? RightPath.EndIndex - RightPath.PeakIndex + 1 : 0, *RightPath.TipBone.ToString());
	if (!bLeft && !bRight)
	{
		return false;
	}
	AddTickPrerequisiteComponent(&InMesh);
	RegisterComponent();
	return true;
}

bool UASBossSpiderMeleeSlashPlayback::Matches(const USkeletalMeshComponent& InMesh, int32 InNotifyInstanceID) const
{
	return !bEnding && !bFading && Mesh.Get() == &InMesh && NotifyInstanceID == InNotifyInstanceID;
}

void UASBossSpiderMeleeSlashPlayback::SetAnimationTime(float NewTime)
{
	AnimationTime = FMath::Max(AnimationTime, NewTime);
}

void UASBossSpiderMeleeSlashPlayback::Finish(bool bReachedEnd)
{
	bEnding = bReachedEnd;
	bFading = !bReachedEnd;
	if (bReachedEnd)
	{
		// The queued end notify can run before this frame's final pose is available.
		AnimationTime = TNumericLimits<float>::Max();
	}
}

bool UASBossSpiderMeleeSlashPlayback::BuildAuthoredPath(FFootPath& Path, const UAnimSequenceBase& Animation,
	const FAnimNotifyEvent& NotifyEvent)
{
	const float Start = FMath::Max(NotifyEvent.GetTime(), 0.0f);
	const float End = FMath::Min(Start + NotifyEvent.GetDuration(), Animation.GetPlayLength());
	if (End <= Start || !Mesh->DoesSocketExist(Path.TipBone))
	{
		return false;
	}

	const FAnimSegment* Segment = nullptr;
	const UAnimSequence* Sequence = Cast<UAnimSequence>(&Animation);
	if (const UAnimMontage* Montage = Cast<UAnimMontage>(&Animation))
	{
		const int32 Slot = NotifyEvent.GetSlotIndex();
		if (Montage->SlotAnimTracks.IsValidIndex(Slot))
		{
			const FAnimTrack& Track = Montage->SlotAnimTracks[Slot].AnimTrack;
			Segment = Track.GetSegmentAtTime((Start + End) * 0.5f);
			if (Segment && Track.GetSegmentAtTime(Start) == Segment && Track.GetSegmentAtTime(End) == Segment)
			{
				Sequence = Cast<UAnimSequence>(Segment->GetAnimReference().Get());
			}
		}
	}
	const USkeleton* Skeleton = Sequence ? Sequence->GetSkeleton() : nullptr;
	if (!Skeleton || Sequence->IsValidAdditive())
	{
		return false;
	}
	const FReferenceSkeleton& Reference = Skeleton->GetReferenceSkeleton();
	const int32 TipIndex = Reference.FindBoneIndex(Path.TipBone);
	if (TipIndex == INDEX_NONE)
	{
		return false;
	}

	const int32 Steps = FMath::Clamp(FMath::CeilToInt((End - Start) * PoseSamplesPerSecond), 2, 120);
	int32 Peak = 0;
	for (int32 Index = 0; Index <= Steps; ++Index)
	{
		const float Time = FMath::Lerp(Start, End, float(Index) / Steps);
		const float SequenceTime = Segment ? Segment->ConvertTrackPosToAnimPos(Time) : Time;
		const FAnimExtractContext Context(static_cast<double>(SequenceTime), false);
		FTransform TipInComponent = FTransform::Identity;
		for (int32 Bone = TipIndex; Bone != INDEX_NONE; Bone = Reference.GetParentIndex(Bone))
		{
			FTransform Local = Reference.GetRefBonePose()[Bone];
			Sequence->GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), Context, false);
			TipInComponent *= Local;
		}
		const FVector Position = TipInComponent.GetLocation();
		Path.AuthoredSamples.Add({Time, Position});
		if (Position.Z > Path.AuthoredSamples[Peak].Position.Z)
		{
			Peak = Index;
		}
	}

	int32 Bottom = Peak;
	for (int32 Index = Peak + 1; Index < Path.AuthoredSamples.Num(); ++Index)
	{
		if (Path.AuthoredSamples[Index].Position.Z < Path.AuthoredSamples[Bottom].Position.Z)
		{
			Bottom = Index;
		}
	}
	if (Path.AuthoredSamples[Peak].Position.Z - Path.AuthoredSamples[Bottom].Position.Z < 2.0)
	{
		return false;
	}
	Path.PeakIndex = Peak;
	Path.EndIndex = Bottom;
	Path.NextIndex = Peak;
	return true;
}

void UASBossSpiderMeleeSlashPlayback::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const USkeletalMeshComponent* MeshComponent = Mesh.Get();
	if (!MeshComponent || !Notify)
	{
		DestroyComponent();
		return;
	}
	const bool bWasFading = bFading;
	for (FFootPath* Path : { &LeftPath, &RightPath })
	{
		if (!bFading && Path->NextIndex != INDEX_NONE && Path->NextIndex <= Path->EndIndex)
		{
			UpdateFoot(*Path, *MeshComponent);
		}
	}
	bFading |= bEnding
		|| ((LeftPath.NextIndex == INDEX_NONE || LeftPath.NextIndex > LeftPath.EndIndex)
			&& (RightPath.NextIndex == INDEX_NONE || RightPath.NextIndex > RightPath.EndIndex));
	if (bFading)
	{
		LingerTime += bWasFading ? DeltaTime : 0.0f;
		const float Opacity = 1.0f - FMath::SmoothStep(HoldSeconds, HoldSeconds + FadeSeconds, LingerTime);
		for (UMaterialInstanceDynamic* Material : {LeftPath.Material.Get(), RightPath.Material.Get()})
		{
			if (Material)
			{
				Material->SetScalarParameterValue(TEXT("SlashOpacity"), Opacity);
			}
		}
		if (LingerTime >= HoldSeconds + FadeSeconds)
		{
			DestroyComponent();
		}
	}
}

void UASBossSpiderMeleeSlashPlayback::UpdateFoot(FFootPath& Path, const USkeletalMeshComponent& MeshComponent)
{
	const float Time = FMath::Clamp(AnimationTime, Path.AuthoredSamples[0].Time, Path.AuthoredSamples.Last().Time);
	int32 Upper = 1;
	while (Upper < Path.AuthoredSamples.Num() - 1 && Path.AuthoredSamples[Upper].Time < Time)
	{
		++Upper;
	}
	const FPathSample& A = Path.AuthoredSamples[Upper - 1];
	const FPathSample& B = Path.AuthoredSamples[Upper];
	const FVector AuthoredTip = FMath::Lerp(A.Position, B.Position,
		FMath::GetRangePct(A.Time, B.Time, Time));

	const FTransform& Transform = MeshComponent.GetComponentTransform();
	const FVector LiveTip = MeshComponent.GetSocketLocation(Path.TipBone);
	if (LiveTip.ContainsNaN())
	{
		return;
	}
	const FVector Offset = LiveTip - Transform.TransformPosition(AuthoredTip);
	const float PoseDelta = Time - Path.PreviousSampleTime;
	while (Path.NextIndex <= Path.EndIndex && Path.AuthoredSamples[Path.NextIndex].Time <= Time)
	{
		const FPathSample& Sample = Path.AuthoredSamples[Path.NextIndex++];
		const FVector CurrentPosition = Transform.TransformPosition(Sample.Position) + Offset;
		const bool bCanInterpolatePose = Path.bHasPreviousPose && PoseDelta > UE_SMALL_NUMBER;
		const FVector Position = bCanInterpolatePose
			? FMath::Lerp(Path.PreviousMeshTransform.TransformPosition(Sample.Position) + Path.PreviousPoseOffset,
				CurrentPosition, FMath::Clamp((Sample.Time - Path.PreviousSampleTime) / PoseDelta, 0.0f, 1.0f))
			: CurrentPosition;
		if (Path.WorldPoints.IsEmpty() || !Path.WorldPoints.Last().Equals(Position, 0.35))
		{
			Path.WorldPoints.Add(Position);
		}
	}
	Path.PreviousMeshTransform = Transform;
	Path.PreviousPoseOffset = Offset;
	Path.PreviousSampleTime = Time;
	Path.bHasPreviousPose = true;

	if (!Path.WorldPoints.IsEmpty())
	{
		TArray<FVector, TInlineAllocator<41>> Visible(Path.WorldPoints);
		if (Path.NextIndex <= Path.EndIndex && !Visible.Last().Equals(LiveTip, 0.35))
		{
			Visible.Add(LiveTip);
		}
		if (Visible.Num() >= 2)
		{
			DrawFoot(Path, Visible);
		}
	}
}

void UASBossSpiderMeleeSlashPlayback::DrawFoot(FFootPath& Path, TConstArrayView<FVector> Samples)
{
	using namespace UE::Geometry;
	TArray<FVector, TInlineAllocator<96>> Points;
	RoundSlashPath(Samples, Points);
	TArray<double, TInlineAllocator<96>> Distances;
	Distances.Add(0.0);
	for (int32 Ring = 1; Ring < Points.Num(); ++Ring)
	{
		Distances.Add(Distances.Last() + FVector::Distance(Points[Ring - 1], Points[Ring]));
	}
	const double Length = Distances.Last();
	if (Length < 4.0)
	{
		return;
	}

	UDynamicMeshComponent* EffectMesh = Path.MeshComponent.Get();
	if (!EffectMesh)
	{
		EffectMesh = NewObject<UDynamicMeshComponent>(GetOwner(), NAME_None, RF_Transient);
		EffectMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		EffectMesh->SetCastShadow(false);
		EffectMesh->SetCanEverAffectNavigation(false);
		EffectMesh->SetReceivesDecals(false);
		EffectMesh->RegisterComponent();
		Path.Origin = Points[0];
		EffectMesh->SetWorldLocation(Path.Origin);
		UMaterialInstanceDynamic* Material = EffectMesh->CreateDynamicMaterialInstance(0, Notify->SlashMaterial);
		Path.MeshComponent = EffectMesh;
		Path.Material = Material;
		UE_LOG(LogBossSpiderMeleeSlash, Log, TEXT("3D slash drawn. Bone=%s Start=%s"),
			*Path.TipBone.ToString(), *Path.Origin.ToCompactString());
	}

	FDynamicMesh3 Geometry;
	Geometry.EnableAttributes();
	FDynamicMeshUVOverlay* UV = Geometry.Attributes()->PrimaryUV();
	const FVector Right = GetOwner()->GetActorRightVector();
	const double HalfWidth = FMath::Clamp(Length * 0.19, 4.0, 15.0);
	const double HalfDepth = HalfWidth * 0.44 * Notify->DepthScale;
	FVector Depth = Right;
	for (int32 Ring = 0; Ring < Points.Num(); ++Ring)
	{
		const FVector Tangent = (Points[FMath::Min(Ring + 1, Points.Num() - 1)]
			- Points[FMath::Max(Ring - 1, 0)]).GetSafeNormal();
		if (Tangent.IsNearlyZero())
		{
			return;
		}
		Depth = FVector::VectorPlaneProject(Depth, Tangent).GetSafeNormal();
		if (Depth.IsNearlyZero())
		{
			Depth = FVector::VectorPlaneProject(GetOwner()->GetActorForwardVector(), Tangent).GetSafeNormal();
		}
		const FVector WidthAxis = FVector::CrossProduct(Tangent, Depth);
		const float U = static_cast<float>(Distances[Ring] / Length);
		const double Rise = FMath::SmoothStep(0.0, 0.52, double(U));
		const double TipTaper = 1.0 - 0.56 * FMath::SmoothStep(0.84, 1.0, double(U));
		const double Taper = (0.10 + 0.90 * Rise) * TipTaper;
		for (int32 Side = 0; Side < RingSides; ++Side)
		{
			const double V = double(Side) / RingSides;
			const double Angle = 2.0 * UE_DOUBLE_PI * V;
			Geometry.AppendVertex(Points[Ring] - Path.Origin + Taper
				* (WidthAxis * (HalfWidth * FMath::Cos(Angle)) + Depth * (HalfDepth * FMath::Sin(Angle))));
			UV->AppendElement(FVector2f(U, static_cast<float>(V)));
		}
		UV->AppendElement(FVector2f(U, 1.0f));
	}

	for (int32 Ring = 0; Ring < Points.Num() - 1; ++Ring)
	{
		for (int32 Side = 0; Side < RingSides; ++Side)
		{
			const int32 Next = (Side + 1) % RingSides;
			const int32 A = Ring * RingSides + Side;
			const int32 B = Ring * RingSides + Next;
			const int32 C = A + RingSides;
			const int32 D = B + RingSides;
			const int32 UvA = Ring * (RingSides + 1) + Side;
			const int32 UvC = UvA + RingSides + 1;
			UV->SetTriangle(Geometry.AppendTriangle(A, C, B), FIndex3i(UvA, UvC, UvA + 1));
			UV->SetTriangle(Geometry.AppendTriangle(B, C, D), FIndex3i(UvA + 1, UvC, UvC + 1));
		}
	}
	FMeshNormals::InitializeOverlayToPerVertexNormals(Geometry.Attributes()->PrimaryNormals(), false);
	EffectMesh->SetMesh(MoveTemp(Geometry));
}

void UASBossSpiderMeleeSlashPlayback::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (UDynamicMeshComponent* EffectMesh : {LeftPath.MeshComponent.Get(), RightPath.MeshComponent.Get()})
	{
		if (IsValid(EffectMesh))
		{
			EffectMesh->DestroyComponent();
		}
	}
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
