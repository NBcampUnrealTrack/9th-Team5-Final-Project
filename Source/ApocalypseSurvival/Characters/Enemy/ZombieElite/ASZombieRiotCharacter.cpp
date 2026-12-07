#include "Characters/Enemy/ZombieElite/ASZombieRiotCharacter.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "NativeGameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Skills/ASSkillAbility.h"
#include "TimerManager.h"
#include "TwoBoneIK.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GuardBrokenTag, "State.Monster.HitReact.GuardBroken");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GuardBlockCueTag, "GameplayCue.Monster.Zombie.Riot.GuardBlock");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GuardBreakCueTag, "GameplayCue.Monster.Zombie.Riot.GuardBreak");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GuardWeakBlockAudioTag, "MonsterAudio.Zombie.Riot.WeakBlock");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GuardBreakShakeTag, "Monster.Zombie.Riot.GuardBreak");

	// Only Riots that have actually started a bash are registered. Entries are weak and play worlds are filtered at lookup.
	TSet<TWeakObjectPtr<AASZombieRiotCharacter>> RiotsWithShieldBashStarts;

	struct FPoseBoneOverride
	{
		int32 Index;
		FTransform Transform;
	};

	void ApplyPoseBranch(TArray<FTransform>& Pose, const FReferenceSkeleton& Skeleton,
		const int32 Root, const TConstArrayView<FPoseBoneOverride> Overrides)
	{
		TArray<FTransform, TInlineAllocator<128>> OriginalPose;
		OriginalPose.Append(Pose);
		for (int32 Bone = Root; Bone < Pose.Num(); ++Bone)
		{
			if (const auto* Override = Overrides.FindByPredicate(
				[Bone](const FPoseBoneOverride& Value) { return Value.Index == Bone; }))
			{
				Pose[Bone] = Override->Transform;
			}
			else if (Skeleton.BoneIsChildOf(Bone, Root))
			{
				const int32 Parent = Skeleton.GetParentIndex(Bone);
				Pose[Bone] = OriginalPose[Bone].GetRelativeTransform(OriginalPose[Parent]) * Pose[Parent];
			}
		}
	}

	void SolveShieldArm(TArray<FTransform>& Pose, const FReferenceSkeleton& Skeleton, const FTransform& MeshToActor,
		const int32 UpperArm, const int32 Forearm, const int32 Wrist, const FVector& Target, const FQuat& Rotation)
	{
		FTransform Upper = Pose[UpperArm] * MeshToActor;
		FTransform Elbow = Pose[Forearm] * MeshToActor;
		FTransform Hand = Pose[Wrist] * MeshToActor;
		FVector Pole = Elbow.GetLocation();
		Pole.X = FMath::Min(Pole.X, Upper.GetLocation().X);
		AnimationCore::SolveTwoBoneIK(Upper, Elbow, Hand, Pole, Target, false, 1.0, 1.0);
		Hand.SetRotation(Rotation);
		const FPoseBoneOverride Overrides[] = {
			{UpperArm, Upper.GetRelativeTransform(MeshToActor)},
			{Forearm, Elbow.GetRelativeTransform(MeshToActor)},
			{Wrist, Hand.GetRelativeTransform(MeshToActor)}
		};
		ApplyPoseBranch(Pose, Skeleton, UpperArm, Overrides);
	}

	void ApplyShieldFingerGrip(TArray<FTransform>& Pose, const FReferenceSkeleton& Skeleton,
		const TArray<TPair<int32, FTransform>>& GripPose, const float Weight)
	{
		TArray<FTransform, TInlineAllocator<32>> FingerLocalPose;
		for (const TPair<int32, FTransform>& Finger : GripPose)
		{
			const int32 Parent = Skeleton.GetParentIndex(Finger.Key);
			const FTransform Animated = Pose[Finger.Key].GetRelativeTransform(Pose[Parent]);
			FingerLocalPose.AddDefaulted_GetRef().Blend(Animated, Finger.Value, Weight);
		}
		for (int32 Index = 0; Index < GripPose.Num(); ++Index)
		{
			const int32 Bone = GripPose[Index].Key;
			Pose[Bone] = FingerLocalPose[Index] * Pose[Skeleton.GetParentIndex(Bone)];
		}
	}
}

DEFINE_LOG_CATEGORY_STATIC(LogASZombieRiot, Log, All);

AASZombieRiotCharacter::AASZombieRiotCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	ShieldMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShieldMesh"));
	ShieldMesh->SetupAttachment(GetMesh(), GuardConfig.ShieldSocketName);
	ShieldMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShieldMesh->SetGenerateOverlapEvents(false);
	ShieldMesh->SetVisibility(false);
	ShieldGrip = CreateDefaultSubobject<USceneComponent>(TEXT("ShieldGrip"));
	ShieldGrip->SetupAttachment(ShieldMesh);
	ShieldGrip->SetAbsolute(false, false, true);
	const auto AddHandlePart = [this](const FName Name)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(ShieldMesh);
		Part->SetAbsolute(false, false, true);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetVisibility(false);
		return Part;
	};
	ShieldHandleBar = AddHandlePart(TEXT("ShieldHandleBar"));
	ShieldHandleUpperMount = AddHandlePart(TEXT("ShieldHandleUpperMount"));
	ShieldHandleLowerMount = AddHandlePart(TEXT("ShieldHandleLowerMount"));
	GuardConfig.GuardBlockCue = GuardBlockCueTag;
	GuardConfig.GuardBreakCue = GuardBreakCueTag;
}

UPrimitiveComponent* AASZombieRiotCharacter::GetFogPresentationAttachment() const
{
	return GuardConfig.ShieldAsset ? ShieldMesh.Get() : nullptr;
}

void AASZombieRiotCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyShieldConfig();
}

void AASZombieRiotCharacter::BeginPlay()
{
	ApplyShieldConfig();
	if (HasAuthority())
	{
		GuardDurability = GuardConfig.MaxDurability;
	}
	USkeletalMeshComponent* SkeletalComponent = GetMesh();
	const UClass* AnimClass = SkeletalComponent->GetAnimClass();
	const bool bCanSolveShield = GuardConfig.ShieldAsset
		&& SkeletalComponent->GetBoneIndex(GuardConfig.ShieldSocketName) != INDEX_NONE
		&& SkeletalComponent->GetBoneIndex(GuardConfig.ShieldUpperArmBone) != INDEX_NONE
		&& SkeletalComponent->GetBoneIndex(GuardConfig.ShieldForearmBone) != INDEX_NONE
		&& AnimClass && AnimClass->IsChildOf(UASZombieEliteAnimInstance::StaticClass());
	if (bCanSolveShield)
	{
		SkeletalComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		if (GetNetMode() != NM_DedicatedServer)
		{
			bRevealBodyAfterShieldPose = !SkeletalComponent->bHiddenInGame;
			SkeletalComponent->SetHiddenInGame(true);
		}
	}
	ShieldPoseHandle = SkeletalComponent->RegisterOnBoneTransformsFinalizedDelegate(
		FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this, &ThisClass::PresentShieldPose));
	Super::BeginPlay();
	if (HasAuthority() && GuardConfig.GuardStartMontage)
	{
		GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
			if (!IsDead() && !IsGuardBroken() && ASC && !ASC->GetCurrentMontage()
				&& PlayGuardMontage(GuardConfig.GuardStartMontage, 1.0f))
			{
				UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][GuardStarted] Actor=%s Montage=%s"),
					*GetName(), *GetNameSafe(GuardConfig.GuardStartMontage));
			}
		}));
	}
}

void AASZombieRiotCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
	RiotsWithShieldBashStarts.Remove(TWeakObjectPtr<AASZombieRiotCharacter>(this));
	if (ShieldPoseHandle.IsValid())
	{
		GetMesh()->UnregisterOnBoneTransformsFinalizedDelegate(ShieldPoseHandle);
		ShieldPoseHandle.Reset();
	}
	GetWorldTimerManager().ClearTimer(GuardBreakTimer);
	GetWorldTimerManager().ClearTimer(ShieldActionTimer);
	Super::EndPlay(Reason);
}

void AASZombieRiotCharacter::ApplyShieldConfig()
{
	ShieldMesh->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, GuardConfig.ShieldSocketName);
	ShieldMesh->SetStaticMesh(GuardConfig.ShieldAsset);
	ShieldMesh->SetRelativeTransform(GuardConfig.ShieldRelativeTransform);
	ShieldMesh->SetVisibility(GuardConfig.ShieldAsset && GetWorld() && !GetWorld()->IsGameWorld());
	for (UStaticMeshComponent* Part : {ShieldHandleBar.Get(), ShieldHandleUpperMount.Get(), ShieldHandleLowerMount.Get()})
	{
		// Reuse the derived shield material and shape for the small welded handle pieces.
		Part->SetStaticMesh(GuardConfig.ShieldAsset);
		Part->SetVisibility(false);
	}
	ShieldFitScale = GuardConfig.ShieldRelativeTransform.GetScale3D();
	GuardFingerGripPose.Reset();
	bHasGuardGrip = false;
	bHasShieldHandle = false;
	bShieldPoseReady = false;
	bShieldFogRefreshPending = true;
}

void AASZombieRiotCharacter::BeginShieldPush(const float WindupTime, const float RecoveryTime,
	const float Reach, const float ThrustTime)
{
	if (!HasAuthority())
	{
		return;
	}
	ShieldPush.StartTime = GetShieldWorldTime();
	ShieldPush.WindupTime = FMath::Max(0.0f, WindupTime);
	ShieldPush.RecoveryTime = FMath::Max(0.0f, RecoveryTime);
	ShieldPush.Reach = FMath::Max(0.0f, Reach);
	ShieldPush.ThrustTime = FMath::Clamp(ThrustTime, 0.0f, ShieldPush.WindupTime);
	ShieldPush.bActive = true;
	ForceNetUpdate();
}

void AASZombieRiotCharacter::EndShieldPush()
{
	if (HasAuthority() && ShieldPush.bActive)
	{
		ShieldPush.bActive = false;
		ForceNetUpdate();
	}
}

bool AASZombieRiotCharacter::CanStartShieldBash(const float Separation, const float Radius) const
{
	const UWorld* World = GetWorld();
	if (!HasAuthority() || !World || IsDead() || IsGuardBroken())
	{
		return false;
	}
	if (Separation <= 0.0f || Radius <= 0.0f)
	{
		return true;
	}

	const double EarliestAllowedStart = World->GetTimeSeconds() - Separation;
	const double RadiusSquared = FMath::Square(static_cast<double>(Radius));
	const FVector Location = GetActorLocation();
	for (const TWeakObjectPtr<AASZombieRiotCharacter>& Entry : RiotsWithShieldBashStarts)
	{
		const AASZombieRiotCharacter* Neighbor = Entry.Get();
		if (Neighbor && Neighbor != this && Neighbor->GetWorld() == World && !Neighbor->IsDead()
			&& Neighbor->LastShieldBashStartTime > EarliestAllowedStart
			&& FVector::DistSquared(Location, Neighbor->GetActorLocation()) <= RadiusSquared)
		{
			return false;
		}
	}
	return true;
}

void AASZombieRiotCharacter::RecordShieldBashStart()
{
	if (const UWorld* World = GetWorld(); HasAuthority() && World)
	{
		LastShieldBashStartTime = World->GetTimeSeconds();
		RiotsWithShieldBashStarts.Add(TWeakObjectPtr<AASZombieRiotCharacter>(this));
		UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][BashStartRecorded] Actor=%s Frame=%llu Time=%.3f"),
			*GetName(), GFrameCounter, LastShieldBashStartTime);
	}
}

void AASZombieRiotCharacter::LogShieldBashSpacingDeferred(const float Separation)
{
	const UWorld* World = GetWorld();
	if (!HasAuthority() || !World || IsDead() || IsGuardBroken())
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (Now >= NextShieldBashSpacingLogTime)
	{
		NextShieldBashSpacingLogTime = Now + FMath::Max(0.0f, Separation);
		UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][SpacingDeferred] Actor=%s Frame=%llu Time=%.3f"),
			*GetName(), GFrameCounter, Now);
	}
}

bool AASZombieRiotCharacter::GetShieldFrontGeometry(FVector& OutFrontCenter, float& OutHalfWidth) const
{
	const UStaticMesh* Plate = ShieldMesh->GetStaticMesh();
	if (!Plate || ShieldDrop.bDropped)
	{
		return false;
	}

	const FBoxSphereBounds Bounds = Plate->GetBounds();
	const FTransform& ActorToWorld = GetActorTransform();
	if (!bShieldPoseReady)
	{
		// Before the first pose evaluation, place the plate in its frontal guard using the capsule as the body bounds.
		const UCapsuleComponent* Capsule = GetCapsuleComponent();
		const double Radius = Capsule->GetUnscaledCapsuleRadius();
		const double HalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
		const FVector Scale = ShieldFitScale.GetAbs();
		const double HalfWidth = FMath::Max(Bounds.BoxExtent.X * Scale.X, Radius * GuardConfig.ShieldWidthToCapsuleRatio);
		const double Bottom = FMath::Min(-HalfHeight + GuardConfig.ShieldFloorClearance, 0.0);
		const double HalfPlateHeight = FMath::Max(Bounds.BoxExtent.Z * Scale.Z,
			(HalfHeight + GuardConfig.ShieldCoverageMargin - Bottom) * 0.5);
		const double Front = Radius + GuardConfig.ShieldCoverageMargin + 2.0 * Bounds.BoxExtent.Y * Scale.Y;
		OutFrontCenter = ActorToWorld.TransformPosition(FVector(Front, 0.0, Bottom + HalfPlateHeight));
		OutHalfWidth = static_cast<float>(ActorToWorld.TransformVector(FVector::RightVector * HalfWidth).Size());
		return OutHalfWidth > UE_KINDA_SMALL_NUMBER;
	}

	const FTransform PlateToWorld = PendingShieldToActor * ActorToWorld;
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector ExtentAxes[] = {
		PlateToWorld.TransformVector(FVector::ForwardVector * Bounds.BoxExtent.X),
		PlateToWorld.TransformVector(FVector::RightVector * Bounds.BoxExtent.Y),
		PlateToWorld.TransformVector(FVector::UpVector * Bounds.BoxExtent.Z)
	};
	const auto ProjectHalfExtent = [&ExtentAxes](const FVector& Direction)
	{
		double HalfExtent = 0.0;
		for (const FVector& Extent : ExtentAxes)
		{
			HalfExtent += FMath::Abs(FVector::DotProduct(Extent, Direction));
		}
		return HalfExtent;
	};
	OutFrontCenter = PlateToWorld.TransformPosition(Bounds.Origin) + Forward * ProjectHalfExtent(Forward);
	OutHalfWidth = static_cast<float>(ProjectHalfExtent(Right));
	return OutHalfWidth > UE_KINDA_SMALL_NUMBER;
}

double AASZombieRiotCharacter::GetShieldWorldTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* State = World ? World->GetGameState() : nullptr;
	return State ? State->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0);
}

float AASZombieRiotCharacter::GetShieldPushPoseAlpha() const
{
	if (!ShieldPush.bActive || IsGuardBroken() || IsDead())
	{
		return 0.0f;
	}
	const double Elapsed = GetShieldWorldTime() - ShieldPush.StartTime;
	const double ThrustStart = ShieldPush.WindupTime - ShieldPush.ThrustTime;
	if (Elapsed < ThrustStart)
	{
		return ThrustStart > UE_SMALL_NUMBER ? -static_cast<float>(FMath::SmoothStep(0.0, ThrustStart, Elapsed)) : 0.0f;
	}
	if (Elapsed < ShieldPush.WindupTime)
	{
		const float StartAlpha = ThrustStart > UE_SMALL_NUMBER ? -1.0f : 0.0f;
		const float ThrustProgress = static_cast<float>(FMath::SmoothStep(ThrustStart, double(ShieldPush.WindupTime), Elapsed));
		return FMath::Lerp(StartAlpha, 1.0f, ThrustProgress);
	}
	return ShieldPush.RecoveryTime > UE_SMALL_NUMBER
		? 1.0f - static_cast<float>(FMath::SmoothStep(double(ShieldPush.WindupTime),
			double(ShieldPush.WindupTime + ShieldPush.RecoveryTime), Elapsed))
		: 0.0f;
}

float AASZombieRiotCharacter::GetShieldHandWeight(const UAnimInstance& Anim) const
{
	if (IsDead())
	{
		return 1.0f;
	}
	const FName Slot = GuardConfig.ShieldMontageSlot;
	const auto Weight = [&Anim, Slot](const UAnimMontage* Montage)
	{
		const FAnimMontageInstance* Instance = Montage && Montage->IsValidSlot(Slot)
			? Anim.GetInstanceForMontage(Montage) : nullptr;
		return Instance ? Instance->GetWeight() : 0.0f;
	};
	if (ShieldPush.bActive && !IsGuardBroken())
	{
		return 0.0f;
	}
	return FMath::Clamp(Anim.CalcSlotMontageLocalWeight(Slot) - Weight(HitMontage)
		- Weight(GuardConfig.GuardStartMontage) - Weight(GuardConfig.GuardImpactMontage), 0.0f, 1.0f);
}

void AASZombieRiotCharacter::ApplyPostEvaluatePose(USkeletalMeshComponent& SkeletalComponent)
{
	const UStaticMesh* Plate = ShieldMesh->GetStaticMesh();
	const USkeletalMesh* SkeletalAsset = SkeletalComponent.GetSkeletalMeshAsset();
	const UAnimInstance* Anim = SkeletalComponent.GetAnimInstance();
	if (!ShieldPoseHandle.IsValid() || !Plate || !SkeletalAsset || !Anim)
	{
		return;
	}
	TArray<FTransform>& Pose = SkeletalComponent.GetEditableComponentSpaceTransforms();
	const FReferenceSkeleton& Skeleton = SkeletalAsset->GetRefSkeleton();
	const int32 UpperArm = Skeleton.FindBoneIndex(GuardConfig.ShieldUpperArmBone);
	const int32 Forearm = Skeleton.FindBoneIndex(GuardConfig.ShieldForearmBone);
	const int32 Wrist = Skeleton.FindBoneIndex(GuardConfig.ShieldSocketName);
	if (!Pose.IsValidIndex(UpperArm) || !Pose.IsValidIndex(Forearm) || !Pose.IsValidIndex(Wrist))
	{
		return;
	}

	const FBoxSphereBounds PlateBounds = Plate->GetBounds();
	if (PlateBounds.BoxExtent.X <= UE_SMALL_NUMBER || PlateBounds.BoxExtent.Z <= UE_SMALL_NUMBER)
	{
		return;
	}
	const FTransform MeshToActor = SkeletalComponent.GetComponentTransform().GetRelativeTransform(GetActorTransform());
	const int32 Spine = Skeleton.FindBoneIndex(GuardConfig.ShieldPushSpineBone);
	const auto ShiftTorso = [&](const FVector& Offset)
	{
		if (Pose.IsValidIndex(Spine) && !Offset.IsNearlyZero())
		{
			FTransform ReachingSpine = Pose[Spine] * MeshToActor;
			ReachingSpine.AddToTranslation(Offset);
			const FPoseBoneOverride Override[] = {{Spine, ReachingSpine.GetRelativeTransform(MeshToActor)}};
			ApplyPoseBranch(Pose, Skeleton, Spine, Override);
		}
	};
	if (ShieldDrop.bDropped)
	{
		if (bHasGuardGrip && ShieldDrop.PickupAt > ShieldDrop.PickupStartedAt)
		{
			const double ContactAt = FMath::Max(ShieldDrop.PickupStartedAt, ShieldDrop.PickupAt - GuardConfig.ShieldPickupContactLeadTime);
			const float Alpha = static_cast<float>(FMath::SmoothStep(ShieldDrop.PickupStartedAt,
				ContactAt, GetShieldWorldTime()));
			const FTransform GroundToActor = ShieldDrop.Ground.GetRelativeTransform(GetActorTransform());
			const FVector GroundGrip = GroundToActor.TransformPosition(GuardGripInShield);
			if (Pose.IsValidIndex(Spine))
			{
				const FVector Shoulder = (Pose[UpperArm] * MeshToActor).GetLocation();
				const FVector Elbow = (Pose[Forearm] * MeshToActor).GetLocation();
				const FVector WristPosition = (Pose[Wrist] * MeshToActor).GetLocation();
				const double ArmLength = FVector::Distance(Shoulder, Elbow) + FVector::Distance(Elbow, WristPosition);
				const FVector ToGrip = GroundGrip - Shoulder;
				const double Adjustment = FMath::Clamp(ToGrip.Size() - ArmLength, 0.0, double(GuardConfig.ShieldPickupTorsoReach));
				PendingPickupTorsoOffset = ToGrip.GetSafeNormal() * (Adjustment * Alpha);
				ShiftTorso(PendingPickupTorsoOffset);
			}
			const FTransform AnimatedHand = Pose[Wrist] * MeshToActor;
			const FVector Target = FMath::Lerp(AnimatedHand.GetLocation(),
				GroundGrip, Alpha);
			const FQuat Rotation = FQuat::Slerp(AnimatedHand.GetRotation(),
				GroundToActor.GetRotation() * GuardGripRotationInShield, Alpha);
			SolveShieldArm(Pose, Skeleton, MeshToActor, UpperArm, Forearm, Wrist, Target, Rotation);
			ApplyShieldFingerGrip(Pose, Skeleton, GuardFingerGripPose, Alpha);
		}
		return;
	}
	const double Now = GetShieldWorldTime();
	const bool bEquippingShield = ShieldDrop.PickupAt > 0.0 && Now < ShieldDrop.RecoveryEndsAt;
	if (bEquippingShield)
	{
		const double Weight = 1.0 - FMath::SmoothStep(ShieldDrop.PickupAt, ShieldDrop.RecoveryEndsAt, Now);
		ShiftTorso(ShieldDrop.PickupTorsoOffset * Weight);
	}
	const float PushPoseAlpha = GetShieldPushPoseAlpha();
	const float PushAlpha = FMath::Max(0.0f, PushPoseAlpha);
	ShiftTorso(FVector::ForwardVector * (PushAlpha * GuardConfig.ShieldPushTorsoReach));
	if (!FMath::IsNearlyZero(PushPoseAlpha) && Pose.IsValidIndex(Spine))
	{
		FTransform LeanedSpine = Pose[Spine] * MeshToActor;
		const float LeanDegrees = PushPoseAlpha * (PushPoseAlpha < 0.0f ? GuardConfig.ShieldPushDrawbackDegrees : GuardConfig.ShieldPushLeanDegrees);
		const FQuat Lean(FVector::RightVector, FMath::DegreesToRadians(LeanDegrees));
		LeanedSpine.SetRotation(Lean * LeanedSpine.GetRotation());
		const FPoseBoneOverride Override[] = {{Spine, LeanedSpine.GetRelativeTransform(MeshToActor)}};
		ApplyPoseBranch(Pose, Skeleton, Spine, Override);
	}

	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const double HalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
	const double Radius = Capsule->GetUnscaledCapsuleRadius();
	const float HandWeight = bHasGuardGrip && !bEquippingShield ? GetShieldHandWeight(*Anim) : 0.0f;
	FBox BodyBounds(FVector(-Radius, -Radius, -HalfHeight), FVector(Radius, Radius, HalfHeight));
	const FTransform OriginalHand = Pose[Wrist] * MeshToActor;
	double FingerReach = 0.0;
	if (HandWeight < 1.0f)
	{
		if (const UPhysicsAsset* PhysicsAsset = SkeletalComponent.GetPhysicsAsset())
		{
			for (const USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
			{
				if (Body)
				{
					const int32 Bone = Skeleton.FindBoneIndex(Body->BoneName);
					if (Pose.IsValidIndex(Bone))
					{
						BodyBounds += Body->AggGeom.CalcAABB(Pose[Bone] * MeshToActor);
					}
				}
			}
		}
		for (const FName BoneName : GuardConfig.ShieldCoverageBones)
		{
			const int32 Bone = Skeleton.FindBoneIndex(BoneName);
			if (Pose.IsValidIndex(Bone))
			{
				BodyBounds += MeshToActor.TransformPosition(Pose[Bone].GetLocation());
			}
		}
		if (!bHasGuardGrip)
		{
			for (int32 Bone = Wrist + 1; Bone < Pose.Num(); ++Bone)
			{
				if (Skeleton.BoneIsChildOf(Bone, Wrist))
				{
					const FVector FingerPosition = MeshToActor.TransformPosition(Pose[Bone].GetLocation());
					FingerReach = FMath::Max(FingerReach, FingerPosition.X - OriginalHand.GetLocation().X);
				}
			}
		}
	}

	// The authored plate's local X is its width, Y is its thickness, and Z is its height.
	const double GuardHalfWidth = FMath::Max(Radius * GuardConfig.ShieldWidthToCapsuleRatio,
		FMath::Max(-BodyBounds.Min.Y, BodyBounds.Max.Y) + GuardConfig.ShieldCoverageMargin);
	const double GuardBottom = FMath::Min(-HalfHeight + GuardConfig.ShieldFloorClearance, 0.0);
	const double GuardTop = BodyBounds.Max.Z + GuardConfig.ShieldCoverageMargin;
	if (HandWeight <= UE_SMALL_NUMBER)
	{
		ShieldFitScale.X = FMath::Max(ShieldFitScale.X, GuardHalfWidth / PlateBounds.BoxExtent.X);
		ShieldFitScale.Z = FMath::Max(ShieldFitScale.Z, (GuardTop - GuardBottom) / (2.0 * PlateBounds.BoxExtent.Z));
	}

	const FVector& Scale = ShieldFitScale;
	const double HalfDepth = PlateBounds.BoxExtent.Y * Scale.Y;
	FTransform HeldShield(OriginalHand.GetRotation() * GuardGripRotationInShield.Inverse(), OriginalHand.GetLocation(), Scale);
	HeldShield.AddToTranslation(-HeldShield.TransformVector(GuardGripInShield));
	if (HandWeight >= 1.0f)
	{
		PendingShieldToActor = HeldShield;
		SolveShieldArm(Pose, Skeleton, MeshToActor, UpperArm, Forearm, Wrist, HeldShield.TransformPosition(GuardGripInShield),
			HeldShield.GetRotation() * GuardGripRotationInShield);
		ApplyShieldFingerGrip(Pose, Skeleton, GuardFingerGripPose, 1.0f);
		bShieldPoseReady = true;
		return;
	}

	const FTransform Upper = Pose[UpperArm] * MeshToActor;
	const FTransform Elbow = Pose[Forearm] * MeshToActor;
	const FTransform& Hand = OriginalHand;
	const FVector Shoulder = Upper.GetLocation();
	const double ArmReach = FVector::Distance(Shoulder, Elbow.GetLocation())
		+ FVector::Distance(Elbow.GetLocation(), Hand.GetLocation());
	const double MinimumRearX = BodyBounds.Max.X + GuardConfig.ShieldCoverageMargin;
	const FQuat GuardRotation(FRotator(0.0, -90.0, 0.0));
	const FVector GuardCenter(MinimumRearX + HalfDepth, 0.0, GuardBottom + PlateBounds.BoxExtent.Z * Scale.Z);
	FTransform GuardShield(GuardRotation, GuardCenter - GuardRotation.RotateVector(PlateBounds.Origin * Scale), Scale);
	if (!bHasGuardGrip)
	{
		FVector RestGrip = OriginalHand.GetLocation();
		RestGrip.X = MinimumRearX - GuardConfig.ShieldGripClearance - FingerReach;
		const FVector Lateral(0.0, RestGrip.Y - Shoulder.Y, RestGrip.Z - Shoulder.Z);
		const double LateralLimit = FMath::Sqrt(FMath::Max(0.0, FMath::Square(ArmReach) - FMath::Square(RestGrip.X - Shoulder.X)));
		const FVector FeasibleLateral = Lateral.GetClampedToMaxSize(LateralLimit);
		RestGrip.Y = Shoulder.Y + FeasibleLateral.Y;
		RestGrip.Z = Shoulder.Z + FeasibleLateral.Z;
		GuardGripInShield = GuardShield.InverseTransformPosition(RestGrip);
		GuardGripRotationInShield = GuardRotation.Inverse() * OriginalHand.GetRotation();
		for (int32 Bone = Wrist + 1; Bone < Pose.Num(); ++Bone)
		{
			if (Skeleton.BoneIsChildOf(Bone, Wrist))
			{
				GuardFingerGripPose.Emplace(Bone, Pose[Bone].GetRelativeTransform(Pose[Skeleton.GetParentIndex(Bone)]));
			}
		}
		bHasGuardGrip = true;
	}

	// Keep the grip rigidly on the plate. A small lateral plate correction is allowed only while the
	// guarded silhouette still fits. Limit the push to the arm's physical reach at that grip.
	const FVector RestGrip = GuardShield.TransformPosition(GuardGripInShield);
	const double ActualHalfWidth = PlateBounds.BoxExtent.X * Scale.X;
	const double MinPlateY = BodyBounds.Max.Y + GuardConfig.ShieldCoverageMargin - ActualHalfWidth;
	const double MaxPlateY = BodyBounds.Min.Y - GuardConfig.ShieldCoverageMargin + ActualHalfWidth;
	const double ClosestPlateY = FMath::Clamp(Shoulder.Y - RestGrip.Y, MinPlateY, MaxPlateY);
	const double ClosestGripY = RestGrip.Y + ClosestPlateY;
	const double VerticalDistanceSquared = FMath::Square(RestGrip.Z - Shoulder.Z);
	const double ReachSquared = FMath::Square(ArmReach);
	const double MaxGripX = Shoulder.X + FMath::Sqrt(FMath::Max(0.0,
		ReachSquared - VerticalDistanceSquared - FMath::Square(ClosestGripY - Shoulder.Y)));
	const double Thrust = FMath::Min(PushAlpha * double(ShieldPush.Reach), FMath::Max(0.0, MaxGripX - RestGrip.X));
	const double LateralLimit = FMath::Sqrt(FMath::Max(0.0,
		ReachSquared - VerticalDistanceSquared - FMath::Square(RestGrip.X + Thrust - Shoulder.X)));
	const double NearY = FMath::Max(MinPlateY, Shoulder.Y - RestGrip.Y - LateralLimit);
	const double FarY = FMath::Min(MaxPlateY, Shoulder.Y - RestGrip.Y + LateralLimit);
	const double PlateY = NearY <= FarY ? FMath::Clamp(0.0, NearY, FarY) : ClosestPlateY;
	GuardShield.AddToTranslation(FVector(Thrust, PlateY, 0.0));

	if (bEquippingShield)
	{
		const FTransform GroundToActor = ShieldDrop.Ground.GetRelativeTransform(GetActorTransform());
		const double ReachDuration = ShieldDrop.PickupAt - ShieldDrop.PickupStartedAt;
		const double LiftSettledAt = FMath::Min(ShieldDrop.RecoveryEndsAt, ShieldDrop.PickupAt + ReachDuration);
		const float LiftAlpha = static_cast<float>(FMath::SmoothStep(ShieldDrop.PickupAt, LiftSettledAt, Now));
		// Rotate up to the frontal guard while the arm rises. A freely animated wrist would swing the plate across the torso.
		PendingShieldToActor.Blend(GroundToActor, GuardShield, LiftAlpha);
	}
	else
	{
		PendingShieldToActor.Blend(GuardShield, HeldShield, HandWeight);
	}
	const FVector GripInActor = PendingShieldToActor.TransformPosition(GuardGripInShield);
	const FQuat Rotation = PendingShieldToActor.GetRotation() * GuardGripRotationInShield;
	SolveShieldArm(Pose, Skeleton, MeshToActor, UpperArm, Forearm, Wrist, GripInActor, Rotation);
	ApplyShieldFingerGrip(Pose, Skeleton, GuardFingerGripPose, 1.0f);
	bShieldPoseReady = true;
}

void AASZombieRiotCharacter::PresentShieldPose()
{
	if (ShieldDrop.bDropped)
	{
		ApplyDroppedShieldPose();
	}
	else if (bShieldPoseReady)
	{
		const FTransform HandToActor = GetMesh()->GetSocketTransform(GuardConfig.ShieldSocketName, RTS_Actor);
		ShieldMesh->SetRelativeTransform(PendingShieldToActor.GetRelativeTransform(HandToActor));
		ShieldGrip->SetRelativeLocation(GuardGripInShield);
		UpdateShieldHandle();
		ShowShield();
	}
	else
	{
		return;
	}

	if (bRevealBodyAfterShieldPose)
	{
		GetMesh()->SetHiddenInGame(false);
		bRevealBodyAfterShieldPose = false;
	}
}

void AASZombieRiotCharacter::UpdateShieldHandle()
{
	const UStaticMesh* Plate = ShieldMesh->GetStaticMesh();
	if (!Plate || !bHasGuardGrip)
	{
		return;
	}

	const FTransform& PlateTransform = ShieldMesh->GetComponentTransform();
	const FVector PlateScale = PlateTransform.GetScale3D();
	if (bHasShieldHandle && PlateScale.Equals(HandlePlateScale))
	{
		return;
	}

	const FBoxSphereBounds PlateBounds = Plate->GetBounds();
	const FVector PieceSourceSize = PlateBounds.BoxExtent * 2.0;
	if (PieceSourceSize.GetMin() <= UE_SMALL_NUMBER || PlateScale.GetMin() <= UE_SMALL_NUMBER)
	{
		return;
	}
	if (!bHasShieldHandle)
	{
		const USkeletalMeshComponent* SkeletalComponent = GetMesh();
		if (!SkeletalComponent->DoesSocketExist(GuardConfig.ShieldGripPalmBone))
		{
			return;
		}
		const FVector Grip = PlateTransform.TransformPosition(GuardGripInShield);
		HandlePalmOffsetFromGrip = PlateTransform.InverseTransformVectorNoScale(
			SkeletalComponent->GetSocketLocation(GuardConfig.ShieldGripPalmBone) - Grip);
	}

	// Work in centimeters along the plate axes so fitting the shield does not stretch the handle.
	const FVector PalmCenter = GuardGripInShield * PlateScale + HandlePalmOffsetFromGrip;
	const double Section = GuardConfig.ShieldHandleThickness;
	const double HandleHeight = FMath::Max(double(GuardConfig.ShieldHandleHeight), 2.0 * Section);
	const double RearFace = (PlateBounds.Origin.Y - PlateBounds.BoxExtent.Y) * PlateScale.Y;
	const double RailY = FMath::Min(PalmCenter.Y, RearFace - Section * 0.5);
	// The sheet is corrugated. Span its depth to meet the surface at this width without extending past it.
	const double WeldY = (PlateBounds.Origin.Y + PlateBounds.BoxExtent.Y) * PlateScale.Y;
	const double MountDepth = WeldY - RailY;
	const double MountY = (RailY + WeldY) * 0.5;
	const double MountHeight = (HandleHeight - Section) * 0.5;
	const auto PlacePart = [&PlateBounds, &PlateScale, &PieceSourceSize](
		UStaticMeshComponent& Part, const FVector& Center, const FVector& Dimensions)
	{
		const FVector PieceScale = Dimensions / PieceSourceSize;
		const FVector PieceOrigin = (Center - PlateBounds.Origin * PieceScale) / PlateScale;
		Part.SetRelativeTransform(FTransform(FQuat::Identity, PieceOrigin, PieceScale));
		Part.SetVisibility(true);
	};

	PlacePart(*ShieldHandleBar, FVector(PalmCenter.X, RailY, PalmCenter.Z), FVector(Section, Section, HandleHeight));
	PlacePart(*ShieldHandleUpperMount, FVector(PalmCenter.X, MountY, PalmCenter.Z + MountHeight),
		FVector(Section, MountDepth, Section));
	PlacePart(*ShieldHandleLowerMount, FVector(PalmCenter.X, MountY, PalmCenter.Z - MountHeight),
		FVector(Section, MountDepth, Section));
	HandlePlateScale = PlateScale;
	bHasShieldHandle = true;
}

void AASZombieRiotCharacter::ShowShield()
{
	if (bShieldFogRefreshPending)
	{
		bShieldFogRefreshPending = false;
		if (UASVisibilityComponent* Visibility = FindComponentByClass<UASVisibilityComponent>())
		{
			Visibility->RefreshLocalPresentation();
		}
	}
	ShieldMesh->SetVisibility(true);
}

bool AASZombieRiotCharacter::FindShieldGroundTransform(const FTransform& Release, FTransform& OutGround) const
{
	const UStaticMesh* Plate = ShieldMesh->GetStaticMesh();
	const UWorld* World = GetWorld();
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!Plate || !World || !Movement)
	{
		return false;
	}

	const FVector Grip = bHasGuardGrip ? GuardGripInShield
		: Release.InverseTransformPosition(GetMesh()->GetSocketLocation(GuardConfig.ShieldSocketName));
	const FTransform ActorToWorld = GetActorTransform();
	const FVector2D PickupOffset = GuardConfig.ShieldPickupGripOffset;
	const FVector Desired = PickupOffset.IsNearlyZero()
		? Release.TransformPosition(Grip)
		: ActorToWorld.TransformPositionNoScale(FVector(PickupOffset.X, PickupOffset.Y, 0.0));
	const double Extent = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector TraceStart(Desired.X, Desired.Y, GetActorLocation().Z + Extent);
	const FVector TraceEnd(Desired.X, Desired.Y, GetActorLocation().Z - 2.0 * Extent);
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(RiotShieldFloor), false, this);
	const FCollisionObjectQueryParams Objects(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic));
	FHitResult FloorHit;
	if (!World->LineTraceSingleByObjectType(FloorHit, TraceStart, TraceEnd, Objects, Query)
		|| !Movement->IsWalkable(FloorHit))
	{
		return false;
	}

	// Lay the outer face down. Align the projected grip with the recovery hand.
	const FBoxSphereBounds Bounds = Plate->GetBounds();
	const FQuat Rotation = FRotationMatrix::MakeFromYX(-FloorHit.ImpactNormal, -GetActorRightVector()).ToQuat();
	const FVector Scale = Release.GetScale3D();
	const FVector ContactOnFloor(Grip.X, Bounds.Origin.Y + Bounds.BoxExtent.Y, Grip.Z);
	OutGround = FTransform(Rotation, FloorHit.ImpactPoint - Rotation.RotateVector(ContactOnFloor * Scale), Scale);
	return true;
}

void AASZombieRiotCharacter::ApplyDroppedShieldPose()
{
	if (ShieldMesh->GetAttachParent())
	{
		ShieldMesh->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		bShieldFogRefreshPending = true;
	}

	const double Duration = FMath::Max(GuardConfig.ShieldFallDuration, UE_KINDA_SMALL_NUMBER);
	const float Alpha = static_cast<float>(FMath::Clamp((GetShieldWorldTime() - ShieldDrop.ReleasedAt) / Duration, 0.0, 1.0));
	FTransform Current;
	Current.Blend(ShieldDrop.Release, ShieldDrop.Ground, Alpha);
	FVector Location = Current.GetLocation();
	Location.Z = FMath::Lerp(ShieldDrop.Release.GetLocation().Z, ShieldDrop.Ground.GetLocation().Z, FMath::Square(Alpha));
	Current.SetLocation(Location);
	ShieldMesh->SetWorldTransform(Current);
	ShieldGrip->SetRelativeLocation(GuardGripInShield);
	UpdateShieldHandle();
	ShowShield();
}

void AASZombieRiotCharacter::OnRep_ShieldDrop()
{
	if (ShieldDrop.bDropped)
	{
		ApplyDroppedShieldPose();
	}
	else if (!ShieldMesh->GetAttachParent())
	{
		ShieldMesh->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepWorldTransform, GuardConfig.ShieldSocketName);
		bShieldPoseReady = false;
		bShieldFogRefreshPending = true;
	}
}

void AASZombieRiotCharacter::DropShield()
{
	if (IsDead() || !IsGuardBroken() || ShieldDrop.bDropped)
	{
		return;
	}
	FASZombieRiotShieldDrop Drop;
	Drop.Release = ShieldMesh->GetComponentTransform();
	if (!FindShieldGroundTransform(Drop.Release, Drop.Ground))
	{
		return;
	}
	Drop.ReleasedAt = GetShieldWorldTime();
	Drop.bDropped = true;
	ShieldDrop = Drop;
	PendingPickupTorsoOffset = FVector::ZeroVector;
	OnRep_ShieldDrop();
	ForceNetUpdate();
	UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][ShieldDropped] Actor=%s Ground=%s"),
		*GetName(), *ShieldDrop.Ground.GetLocation().ToCompactString());
}

void AASZombieRiotCharacter::PickUpShield()
{
	if (IsDead() || !ShieldDrop.bDropped)
	{
		return;
	}
	const FTransform Hand = GetMesh()->GetSocketTransform(GuardConfig.ShieldSocketName);
	const double WristGap = FVector::Distance(Hand.GetLocation(), ShieldDrop.Ground.TransformPosition(GuardGripInShield));
	ShieldDrop.PickupTorsoOffset = PendingPickupTorsoOffset;
	ShieldDrop.bDropped = false;
	OnRep_ShieldDrop();
	ForceNetUpdate();
	UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][ShieldPickedUp] Actor=%s Montage=%s WristGap=%.2f"),
		*GetName(), *GetNameSafe(GuardConfig.GuardRecoveryMontage), WristGap);
}

bool AASZombieRiotCharacter::PlayGuardMontage(UAnimMontage* Montage, const float PlayRate)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && Montage && ASC->PlayMontage(nullptr, FGameplayAbilityActivationInfo(), Montage, PlayRate) > 0.0f;
}

void AASZombieRiotCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASZombieRiotCharacter, GuardDurability);
	DOREPLIFETIME(AASZombieRiotCharacter, ShieldPush);
	DOREPLIFETIME(AASZombieRiotCharacter, ShieldDrop);
}

bool AASZombieRiotCharacter::IsGuardBroken() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && ASC->HasMatchingGameplayTag(GuardBrokenTag);
}

void AASZombieRiotCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && !IsDead())
	{
		RecoverGuardDurability(GetWorld()->GetTimeSeconds());
	}
}

void AASZombieRiotCharacter::RecoverGuardDurability(const double Now)
{
	if (IsGuardBroken() || GuardDurability >= GuardConfig.MaxDurability || Now <= NextGuardRecoveryTime)
	{
		return;
	}

	const float Recovered = static_cast<float>((Now - NextGuardRecoveryTime) * GuardConfig.DurabilityRecoveryPerSecond);
	GuardDurability = FMath::Min(GuardConfig.MaxDurability, GuardDurability + Recovered);
	NextGuardRecoveryTime = Now;
}

bool AASZombieRiotCharacter::IsFrontalHit(const FGameplayEffectSpec& Spec) const
{
	const FGameplayEffectContextHandle& Context = Spec.GetContext();
	FVector DirectionToSource = FVector::ZeroVector;
	if (const FHitResult* Hit = Context.GetHitResult(); Hit && !Hit->TraceStart.Equals(Hit->TraceEnd))
	{
		DirectionToSource = Hit->TraceStart - GetActorLocation();
	}
	if (DirectionToSource.SizeSquared2D() <= UE_SMALL_NUMBER)
	{
		if (const AActor* Causer = Context.GetEffectCauser(); IsValid(Causer) && Causer != this)
		{
			DirectionToSource = Causer->GetActorLocation() - GetActorLocation();
		}
		else if (const UAbilitySystemComponent* SourceASC = Context.GetOriginalInstigatorAbilitySystemComponent())
		{
			if (const AActor* Source = SourceASC->GetAvatarActor(); IsValid(Source) && Source != this)
			{
				DirectionToSource = Source->GetActorLocation() - GetActorLocation();
			}
		}
	}

	const FVector PlanarDirection = DirectionToSource.GetSafeNormal2D();
	return !PlanarDirection.IsZero()
		&& FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), PlanarDirection)
			>= FMath::Cos(FMath::DegreesToRadians(GuardConfig.GuardHalfAngleDegrees)) - UE_SMALL_NUMBER;
}

bool AASZombieRiotCharacter::IsEnhancedGuardHit(const FGameplayEffectSpec& Spec) const
{
	static const FGameplayTag HeavyImpactTag = FGameplayTag::RequestGameplayTag(TEXT("Damage.Impact.Heavy"), false);
	FGameplayTagContainer AssetTags;
	Spec.GetAllAssetTags(AssetTags);
	return AssetTags.HasTagExact(HeavyImpactTag) || AssetTags.HasAny(GuardConfig.EnhancedGuardDamageTags)
		|| Cast<UASSkillAbility>(Spec.GetContext().GetAbility()) != nullptr;
}

float AASZombieRiotCharacter::ModifyIncomingDamage(const float Damage, const FGameplayEffectSpec& Spec)
{
	if (!HasAuthority() || IsDead() || Damage <= 0.0f)
	{
		return Damage;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	RecoverGuardDurability(Now);
	const float GuardBefore = GuardDurability;
	const bool bWasBroken = IsGuardBroken();
	const bool bBlocked = !bWasBroken && IsFrontalHit(Spec);
	float AppliedDamage = bWasBroken ? Damage * GuardConfig.BrokenDamageMultiplier : Damage;
	if (bBlocked)
	{
		AppliedDamage = Damage * GuardConfig.BlockedDamageMultiplier;
		const float DurabilityMultiplier = IsEnhancedGuardHit(Spec) ? GuardConfig.EnhancedDurabilityDamageMultiplier : 1.0f;
		GuardDurability = FMath::Max(0.0f, GuardDurability - Damage * DurabilityMultiplier);
		NextGuardRecoveryTime = Now + GuardConfig.RecoveryDelay;

		const FVector ShieldLocation = ShieldMesh->GetComponentLocation();
		SendGuardCue(GuardConfig.GuardBlockCue, ShieldLocation, false);
		if (GuardDurability > 0.0f && Now >= NextGuardBlockSoundTime)
		{
			const bool bWeakBlock = GuardDurability <= GuardConfig.MaxDurability * GuardConfig.WeakBlockSoundDurabilityFraction;
			const FGameplayTag AudioTag = bWeakBlock ? GuardWeakBlockAudioTag.GetTag() : GuardConfig.GuardBlockCue;
			NextGuardBlockSoundTime = Now + GuardConfig.GuardBlockSoundInterval;
			SendMonsterAudioCue(AudioTag, EASMonsterAudioCueKind::Play, ShieldLocation);
		}
		if (GuardConfig.BlockImpactVFX)
		{
			MulticastPlayBlockImpact(ShieldLocation);
		}
		if (GuardDurability <= 0.0f)
		{
			BreakGuard();
		}
		else if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
			ASC && !ASC->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Attacking))
		{
			if (PlayGuardMontage(GuardConfig.GuardImpactMontage, 1.0f))
			{
				UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][GuardImpact] Actor=%s Montage=%s"),
					*GetName(), *GetNameSafe(GuardConfig.GuardImpactMontage));
			}
		}
	}

	UE_LOG(LogASZombieRiot, Display,
		TEXT("[ZombieRiot][Damage] Actor=%s Incoming=%.2f Applied=%.2f GuardBefore=%.2f GuardAfter=%.2f Blocked=%d GuardBroken=%d"),
		*GetName(), Damage, AppliedDamage, GuardBefore, GuardDurability, bBlocked, IsGuardBroken());
	return AppliedDamage;
}

void AASZombieRiotCharacter::BreakGuard()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC || IsGuardBroken())
	{
		return;
	}
	const float Duration = FMath::Max(UE_SMALL_NUMBER, GuardConfig.BreakDuration);
	ASC->AddLooseGameplayTag(GuardBrokenTag, 1, EGameplayTagReplicationState::TagAndCountToAll);

	const FGameplayTagContainer AttackTags(ASGameplayTags::Ability_Monster_Attack);
	ASC->CancelAbilities(&AttackTags);
	if (AASMonsterAIController* AI = Cast<AASMonsterAIController>(GetController()))
	{
		AI->NotifyMonsterHitReact();
	}

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	PreBreakMovementMode = Movement->MovementMode;
	PreBreakCustomMovementMode = Movement->CustomMovementMode;
	Movement->StopMovementImmediately();
	Movement->DisableMovement();

	UAnimMontage* BreakMontage = GuardConfig.GuardBreakMontage;
	UAnimMontage* RecoveryMontage = GuardConfig.GuardRecoveryMontage;
	const auto NativeDuration = [](const UAnimMontage* Montage)
	{
		return Montage ? Montage->GetPlayLength() / FMath::Max(Montage->RateScale, UE_KINDA_SMALL_NUMBER) : 0.0f;
	};
	const float BreakLength = NativeDuration(BreakMontage);
	const float RecoveryLength = NativeDuration(RecoveryMontage);
	const bool bHasRecovery = BreakLength > UE_KINDA_SMALL_NUMBER && RecoveryLength > UE_KINDA_SMALL_NUMBER;
	const float PlayRate = (BreakLength + (bHasRecovery ? RecoveryLength : 0.0f)) / Duration;
	const float BreakTime = bHasRecovery ? BreakLength / PlayRate : Duration;
	GuardRecoveryDuration = Duration - BreakTime;
	if (BreakMontage && PlayGuardMontage(BreakMontage, PlayRate) && bHasRecovery)
	{
		const float DropDelay = FMath::Clamp(GuardConfig.ShieldDropTimeFraction, 0.0f, 1.0f) * BreakTime;
		if (DropDelay <= 0.0f)
		{
			DropShield();
		}
		else
		{
			GetWorldTimerManager().SetTimer(ShieldActionTimer, this, &ThisClass::DropShield, DropDelay, false);
		}
	}
	SendGuardCue(GuardConfig.GuardBreakCue, ShieldMesh->GetComponentLocation());
	SendMonsterAudioCue(GuardBreakShakeTag, EASMonsterAudioCueKind::Play, ShieldMesh->GetComponentLocation());
	if (bHasRecovery)
	{
		GetWorldTimerManager().SetTimer(GuardBreakTimer, this, &ThisClass::BeginGuardRecovery, BreakTime, false);
	}
	else
	{
		GetWorldTimerManager().SetTimer(GuardBreakTimer, this, &ThisClass::FinishGuardBreak, Duration, false);
	}
	ForceNetUpdate();
	UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][GuardBroken] Actor=%s Duration=%.2f"), *GetName(), Duration);
}

void AASZombieRiotCharacter::BeginGuardRecovery()
{
	if (IsDead() || !IsGuardBroken())
	{
		return;
	}
	if (GetWorldTimerManager().IsTimerActive(ShieldActionTimer))
	{
		DropShield();
	}
	GetWorldTimerManager().ClearTimer(ShieldActionTimer);
	UAnimMontage* Recovery = GuardConfig.GuardRecoveryMontage;
	if (Recovery && GuardRecoveryDuration > UE_KINDA_SMALL_NUMBER)
	{
		const float Rate = Recovery->GetPlayLength() / (GuardRecoveryDuration * FMath::Max(Recovery->RateScale, UE_KINDA_SMALL_NUMBER));
		PlayGuardMontage(Recovery, Rate);
	}
	if (ShieldDrop.bDropped)
	{
		const float PickupDelay = GuardRecoveryDuration * FMath::Clamp(GuardConfig.ShieldPickupTimeFraction, 0.0f, 1.0f);
		ShieldDrop.PickupStartedAt = GetShieldWorldTime();
		ShieldDrop.PickupAt = ShieldDrop.PickupStartedAt + PickupDelay;
		ShieldDrop.RecoveryEndsAt = ShieldDrop.PickupStartedAt + GuardRecoveryDuration;
		if (PickupDelay > 0.0f)
		{
			GetWorldTimerManager().SetTimer(ShieldActionTimer, this, &ThisClass::PickUpShield, PickupDelay, false);
		}
		else
		{
			PickUpShield();
		}
		ForceNetUpdate();
	}
	GetWorldTimerManager().SetTimer(GuardBreakTimer, this, &ThisClass::FinishGuardBreak, GuardRecoveryDuration, false);
}

void AASZombieRiotCharacter::FinishGuardBreak()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (IsDead() || !ASC)
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(ShieldActionTimer);
	PickUpShield();
	GuardDurability = GuardConfig.MaxDurability;
	const UAnimMontage* Current = ASC->GetCurrentMontage();
	if (Current && (Current == GuardConfig.GuardBreakMontage || Current == GuardConfig.GuardRecoveryMontage))
	{
		ASC->CurrentMontageStop();
	}
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (Movement->MovementMode == MOVE_None)
	{
		Movement->SetMovementMode(static_cast<EMovementMode>(PreBreakMovementMode), PreBreakCustomMovementMode);
	}
	ASC->RemoveLooseGameplayTag(GuardBrokenTag, 1, EGameplayTagReplicationState::TagAndCountToAll);
	ForceNetUpdate();
	UE_LOG(LogASZombieRiot, Display, TEXT("[ZombieRiot][GuardRecovered] Actor=%s Durability=%.2f"), *GetName(), GuardDurability);
}

void AASZombieRiotCharacter::HandleDeath()
{
	Super::HandleDeath();
	if (IsDead())
	{
		EndShieldPush();
		GetWorldTimerManager().ClearTimer(GuardBreakTimer);
		GetWorldTimerManager().ClearTimer(ShieldActionTimer);
		if (ShieldDrop.bDropped)
		{
			ShieldDrop.PickupStartedAt = 0.0;
			ShieldDrop.PickupAt = 0.0;
			ShieldDrop.RecoveryEndsAt = 0.0;
			ForceNetUpdate();
		}
		if (IsGuardBroken())
		{
			GetAbilitySystemComponent()->RemoveLooseGameplayTag(
				GuardBrokenTag, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
	}
}

void AASZombieRiotCharacter::SendGuardCue(const FGameplayTag Tag, const FVector& Location, const bool bSendAudio)
{
	if (Tag.IsValid())
	{
		FGameplayCueParameters Parameters;
		Parameters.Location = Location;
		Parameters.Instigator = this;
		Parameters.EffectCauser = this;
		GetAbilitySystemComponent()->ExecuteGameplayCue(Tag, Parameters);
		if (bSendAudio)
		{
			SendMonsterAudioCue(Tag, EASMonsterAudioCueKind::Play, Location);
		}
	}
}

void AASZombieRiotCharacter::MulticastPlayBlockImpact_Implementation(const FVector_NetQuantize Location)
{
	if (!GuardConfig.BlockImpactVFX || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	if (UNiagaraComponent* Sparks = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, GuardConfig.BlockImpactVFX,
		Location, GetActorRotation(), FVector::OneVector, true, true, ENCPoolMethod::None))
	{
		// Looping systems never trigger Niagara's auto-destroy, so cap each impact's lifetime here.
		FTimerHandle Cleanup;
		GetWorldTimerManager().SetTimer(Cleanup, FTimerDelegate::CreateWeakLambda(Sparks, [Sparks]
		{
			Sparks->DestroyComponent();
		}), FMath::Max(UE_SMALL_NUMBER, GuardConfig.BlockImpactVFXLifetime), false);
	}
}
