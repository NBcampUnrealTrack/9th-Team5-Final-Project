#include "Characters/Enemy/ZombieElite/ASZombieBruteCharacter.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "NativeGameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "TwoBoneIK.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GrabSlamShakeTag, "Monster.Zombie.Brute.GrabSlam");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SlamShakeTag, "Monster.Zombie.Brute.Slam");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(WallCrashShakeTag, "Monster.Zombie.Brute.WallCrash");

	USkeletalMeshComponent* FindGrabTargetMesh(const AASPlayerCharacter& Victim, const FASZombieBruteGripConfig& Config)
	{
		for (UActorComponent* Component : Victim.GetComponentsByTag(USkeletalMeshComponent::StaticClass(), Config.VictimVisualTag))
		{
			if (auto* Visual = Cast<USkeletalMeshComponent>(Component); Visual && Visual->DoesSocketExist(Config.VictimChest))
			{
				return Visual;
			}
		}
		return Victim.GetMesh();
	}

	double GetGrabServerTime(const UWorld& World)
	{
		const AGameStateBase* GameState = World.GetGameState();
		return GameState ? GameState->GetServerWorldTimeSeconds() : World.GetTimeSeconds();
	}

	FQuat GetSlamTorsoLean(const FVector& Pivot, const FVector& Shoulder, const FVector& WristTarget,
		const double ArmLength, const double MaximumLeanAngle)
	{
		if (MaximumLeanAngle <= 0.0 || FVector::DistSquared(Shoulder, WristTarget) <= FMath::Square(ArmLength))
		{
			return FQuat::Identity;
		}

		const FVector PivotToShoulder = Shoulder - Pivot;
		const FVector PivotToWrist = WristTarget - Pivot;
		const FVector LeanAxis = FVector::CrossProduct(PivotToShoulder, PivotToWrist).GetSafeNormal();
		if (LeanAxis.IsNearlyZero())
		{
			return FQuat::Identity;
		}

		// Find the angle where the shoulder, pivot and wrist form a triangle with the arm at full reach.
		const double TwiceRadiusProduct = 2.0 * PivotToShoulder.Size() * PivotToWrist.Size();
		const double TargetCos = (PivotToShoulder.SizeSquared() + PivotToWrist.SizeSquared() - FMath::Square(ArmLength))
			/ TwiceRadiusProduct;
		const double CurrentCos = 2.0 * FVector::DotProduct(PivotToShoulder, PivotToWrist) / TwiceRadiusProduct;
		const double RequiredAngle = FMath::Acos(FMath::Clamp(CurrentCos, -1.0, 1.0))
			- FMath::Acos(FMath::Clamp(TargetCos, -1.0, 1.0));
		return FQuat(LeanAxis, FMath::Clamp(RequiredAngle, 0.0, MaximumLeanAngle));
	}

	void ApplySlamTorsoLean(TArray<FTransform>& Pose, const FReferenceSkeleton& Skeleton, const int32 Pivot, const FQuat& Lean)
	{
		if (Lean.IsIdentity())
		{
			return;
		}
		const FVector PivotLocation = Pose[Pivot].GetLocation();
		Pose[Pivot].SetRotation(Lean * Pose[Pivot].GetRotation());
		for (int32 Bone = Pivot + 1; Bone < Pose.Num(); ++Bone)
		{
			if (Skeleton.BoneIsChildOf(Bone, Pivot))
			{
				Pose[Bone].SetLocation(PivotLocation + Lean.RotateVector(Pose[Bone].GetLocation() - PivotLocation));
				Pose[Bone].SetRotation(Lean * Pose[Bone].GetRotation());
			}
		}
	}
}

void AASZombieBruteCharacter::PlayGrabSlamImpact(const FVector& Location)
{
	SendMonsterAudioCue(GrabSlamShakeTag, EASMonsterAudioCueKind::Play, Location);
}

void AASZombieBruteCharacter::PlaySlamShake(const FVector& Location)
{
	SendMonsterAudioCue(SlamShakeTag, EASMonsterAudioCueKind::Play, Location);
}

void AASZombieBruteCharacter::PlayWallCrashShake(const FVector& Location)
{
	SendMonsterAudioCue(WallCrashShakeTag, EASMonsterAudioCueKind::Play, Location);
}

void AASZombieBruteCharacter::MulticastPlayMonsterAudioCue_Implementation(const FGameplayTag Tag,
	const EASMonsterAudioCueKind Kind, const FVector_NetQuantize Location, const float Magnitude, const int32 Index)
{
	Super::MulticastPlayMonsterAudioCue_Implementation(Tag, Kind, Location, Magnitude, Index);
	if (Tag == GrabSlamShakeTag.GetTag() && Kind == EASMonsterAudioCueKind::Play && GrabSlamDust
		&& GetNetMode() != NM_DedicatedServer)
	{
		const bool bSpawned = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, GrabSlamDust,
			Location, GetActorRotation(), FVector(GrabSlamDustScale)) != nullptr;
		UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] GrabSlamDust Spawned=%d Frame=%llu"), bSpawned, GFrameCounter);
	}
}

void AASZombieBruteCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASZombieBruteCharacter, GrabContactTarget);
}

void AASZombieBruteCharacter::SetGrabContactTarget(AASPlayerCharacter* Victim)
{
	if (HasAuthority() && GrabContactTarget != Victim)
	{
		GrabContactTarget = Victim;
		OnRep_GrabContactTarget();
		ForceNetUpdate();
	}
}

void AASZombieBruteCharacter::OnRep_GrabContactTarget()
{
	if (IsValid(GrabContactTarget))
	{
		LastGrabPoseVictim.Reset();
		LastGrabArmPose.Reset();
		GrabSlamHandRelease.Reset();
		SetGrabPoseTickPrerequisite(FindGrabTargetMesh(*GrabContactTarget, GrabGripConfig));
		return;
	}
	// The target property may clear before the release RPC, so retain the last render pose.
	SetGrabPoseTickPrerequisite(nullptr);
}

void AASZombieBruteCharacter::SetGrabPoseTickPrerequisite(USkeletalMeshComponent* VictimMesh)
{
	if (USkeletalMeshComponent* Previous = GrabPoseTickPrerequisite.Get())
	{
		GetMesh()->RemoveTickPrerequisiteComponent(Previous);
	}
	GrabPoseTickPrerequisite = VictimMesh;
	if (VictimMesh)
	{
		// The victim root attaches to the Brute capsule, so the victim mesh can evaluate before the Brute mesh.
		GetMesh()->AddTickPrerequisiteComponent(VictimMesh);
	}
}

void AASZombieBruteCharacter::BeginGrabSlamHandRelease(AASPlayerCharacter& Victim, const UAnimMontage* Montage)
{
	const UWorld* World = GetWorld();
	if (!HasAuthority() || GrabContactTarget.Get() != &Victim || !World)
	{
		return;
	}
	const float Duration = FMath::Max(GrabGripConfig.MinimumSlamReleaseBlendTime,
		Montage ? Montage->GetDefaultBlendOutTime() : 0.0f);
	if (Duration > UE_KINDA_SMALL_NUMBER)
	{
		MulticastBeginGrabSlamHandRelease(&Victim, GetGrabServerTime(*World), Duration);
	}
}

void AASZombieBruteCharacter::MulticastBeginGrabSlamHandRelease_Implementation(AASPlayerCharacter* Victim,
	const double ServerStartTime, const float Duration)
{
	if (IsValid(Victim) && LastGrabPoseVictim.Get() == Victim && LastGrabArmPose.IsSet())
	{
		GrabSlamHandRelease = FGrabSlamHandRelease{ServerStartTime, Duration};
	}
}

void AASZombieBruteCharacter::ApplyPostEvaluatePose(USkeletalMeshComponent& SkeletalComponent)
{
	const AASPlayerCharacter* Victim = GrabContactTarget;
	const USkeletalMesh* BruteSkeletalMesh = SkeletalComponent.GetSkeletalMeshAsset();
	const UWorld* World = GetWorld();
	const bool bIsReleasing = GrabSlamHandRelease.IsSet();
	if (!BruteSkeletalMesh || !World || IsDead()
		|| (!bIsReleasing && (!IsValid(Victim) || Victim->GetAttachParentActor() != this)))
	{
		return;
	}

	float ReleaseWeight = 0.0f;
	if (bIsReleasing)
	{
		const double Elapsed = GetGrabServerTime(*World) - GrabSlamHandRelease->ServerStartTime;
		ReleaseWeight = static_cast<float>(1.0 - FMath::SmoothStep(0.0,
			static_cast<double>(GrabSlamHandRelease->Duration), Elapsed));
		if (ReleaseWeight <= 0.0f || !LastGrabArmPose.IsSet())
		{
			return;
		}
	}

	const FASZombieBruteGripConfig& Config = GrabGripConfig;
	const FReferenceSkeleton& Skeleton = BruteSkeletalMesh->GetRefSkeleton();
	TArray<FTransform>& Pose = SkeletalComponent.GetEditableComponentSpaceTransforms();
	const int32 Upper = Skeleton.FindBoneIndex(Config.ArmUpper);
	const int32 Lower = Skeleton.FindBoneIndex(Config.ArmLower);
	const int32 Hand = Skeleton.FindBoneIndex(Config.Wrist);
	const int32 Palm = Skeleton.FindBoneIndex(Config.Palm);
	const int32 Index = Skeleton.FindBoneIndex(Config.IndexFinger);
	const int32 Pinky = Skeleton.FindBoneIndex(Config.Pinky);
	if (!Pose.IsValidIndex(Upper) || !Pose.IsValidIndex(Lower) || !Pose.IsValidIndex(Hand)
		|| !Pose.IsValidIndex(Palm) || !Pose.IsValidIndex(Index) || !Pose.IsValidIndex(Pinky)
		|| Skeleton.GetParentIndex(Lower) != Upper || Skeleton.GetParentIndex(Hand) != Lower)
	{
		return;
	}
	const int32 UpperParent = Skeleton.GetParentIndex(Upper);
	if (!Pose.IsValidIndex(UpperParent))
	{
		return;
	}
	const int32 LeanPivot = Skeleton.FindBoneIndex(Config.SlamTorsoLeanPivot);
	const bool bCanLean = Pose.IsValidIndex(LeanPivot) && Skeleton.BoneIsChildOf(Upper, LeanPivot);

	FTransform SolvedUpper;
	FTransform SolvedLower;
	FTransform SolvedHand;
	if (bIsReleasing)
	{
		if (bCanLean)
		{
			ApplySlamTorsoLean(Pose, Skeleton, LeanPivot, FQuat::Slerp(FQuat::Identity, LastGrabArmPose->TorsoLean, ReleaseWeight));
		}
		// Blend local joints against the current torso pose so the arm follows the recovering shoulder.
		FTransform UpperInParent;
		FTransform LowerInUpper;
		FTransform WristInLower;
		UpperInParent.Blend(Pose[Upper].GetRelativeTransform(Pose[UpperParent]), LastGrabArmPose->UpperInParent, ReleaseWeight);
		LowerInUpper.Blend(Pose[Lower].GetRelativeTransform(Pose[Upper]), LastGrabArmPose->LowerInUpper, ReleaseWeight);
		WristInLower.Blend(Pose[Hand].GetRelativeTransform(Pose[Lower]), LastGrabArmPose->WristInLower, ReleaseWeight);
		SolvedUpper = UpperInParent * Pose[UpperParent];
		SolvedLower = LowerInUpper * SolvedUpper;
		SolvedHand = WristInLower * SolvedLower;
	}
	else
	{
		const USkeletalMeshComponent* VictimMesh = FindGrabTargetMesh(*Victim, Config);
		if (!VictimMesh || !VictimMesh->DoesSocketExist(Config.VictimChest))
		{
			return;
		}

		const FVector Chest = VictimMesh->GetSocketLocation(Config.VictimChest);
		const FVector Neck = VictimMesh->DoesSocketExist(Config.VictimNeck) ? VictimMesh->GetSocketLocation(Config.VictimNeck) : Chest;
		FVector ContactUp = Victim->GetActorUpVector();
		FVector ChestNormal = Victim->GetActorForwardVector();
		FVector PalmAcross = -GetActorRightVector();
		FVector PresentationLift = FVector::ZeroVector;
		const bool bSlamDescending = Victim->IsZombieGrabSlamDescending();
		if (bSlamDescending)
		{
			ContactUp = (Neck - Chest).GetSafeNormal(UE_SMALL_NUMBER, ContactUp);
			PalmAcross = Victim->GetActorRightVector();
			ChestNormal = FVector::CrossProduct(PalmAcross, ContactUp).GetSafeNormal(UE_SMALL_NUMBER, ChestNormal);
			PresentationLift.Z = Victim->GetZombieSlamPresentationOffset();
		}
		const FVector Contact = FMath::Lerp(Chest, Neck, Config.ContactHeightAlpha)
			+ ChestNormal * Config.ChestSurfaceDepth + PresentationLift;
		const FTransform ToWorld = SkeletalComponent.GetComponentTransform();
		const FVector LocalContact = ToWorld.InverseTransformPosition(Contact);
		const FQuat NewPalmRotation = FRotationMatrix::MakeFromXY(ToWorld.InverseTransformVectorNoScale(ContactUp),
			ToWorld.InverseTransformVectorNoScale(PalmAcross)).ToQuat();
		const auto ResolveWristTarget = [&](FQuat& OutWristRotation)
		{
			const FTransform& OriginalHand = Pose[Hand];
			const FVector PalmFromWrist = OriginalHand.InverseTransformPosition(Pose[Palm].GetLocation());
			const FQuat OldPalmRotation = FRotationMatrix::MakeFromXY(Pose[Palm].GetLocation() - OriginalHand.GetLocation(),
				Pose[Index].GetLocation() - Pose[Pinky].GetLocation()).ToQuat();
			OutWristRotation = (NewPalmRotation * OldPalmRotation.Inverse() * OriginalHand.GetRotation()).GetNormalized();
			return LocalContact - OutWristRotation.RotateVector(PalmFromWrist * OriginalHand.GetScale3D());
		};

		FQuat WristRotation;
		FVector WristTarget = ResolveWristTarget(WristRotation);
		FQuat TorsoLean = FQuat::Identity;
		if (bSlamDescending && bCanLean)
		{
			const double ArmLength = FVector::Dist(Pose[Upper].GetLocation(), Pose[Lower].GetLocation())
				+ FVector::Dist(Pose[Lower].GetLocation(), Pose[Hand].GetLocation());
			TorsoLean = GetSlamTorsoLean(Pose[LeanPivot].GetLocation(), Pose[Upper].GetLocation(), WristTarget,
				ArmLength, FMath::DegreesToRadians(static_cast<double>(Config.MaximumSlamTorsoLeanAngle)));
			ApplySlamTorsoLean(Pose, Skeleton, LeanPivot, TorsoLean);
			WristTarget = ResolveWristTarget(WristRotation);
		}

		SolvedUpper = Pose[Upper];
		SolvedLower = Pose[Lower];
		SolvedHand = Pose[Hand];
		AnimationCore::SolveTwoBoneIK(SolvedUpper, SolvedLower, SolvedHand, SolvedLower.GetLocation(), WristTarget,
			bSlamDescending, 1.0, FMath::Max(1.0f, Config.MaximumSlamArmStretchScale));
		SolvedHand.SetRotation(WristRotation);
		LastGrabArmPose = FGrabArmPose{TorsoLean, SolvedUpper.GetRelativeTransform(Pose[UpperParent]),
			SolvedLower.GetRelativeTransform(SolvedUpper), SolvedHand.GetRelativeTransform(SolvedLower)};
		LastGrabPoseVictim = Victim;
	}

	TArray<FTransform, TInlineAllocator<128>> OriginalPose;
	OriginalPose.Append(Pose);
	Pose[Upper] = SolvedUpper;
	for (int32 Bone = Upper + 1; Bone < Pose.Num(); ++Bone)
	{
		if (Bone == Lower)
		{
			Pose[Bone] = SolvedLower;
		}
		else if (Bone == Hand)
		{
			Pose[Bone] = SolvedHand;
		}
		else if (Skeleton.BoneIsChildOf(Bone, Upper))
		{
			const int32 Parent = Skeleton.GetParentIndex(Bone);
			Pose[Bone] = OriginalPose[Bone].GetRelativeTransform(OriginalPose[Parent]) * Pose[Parent];
		}
	}
}

float AASZombieBruteCharacter::ModifyIncomingDamage(const float Damage, const FGameplayEffectSpec& Spec)
{
	return Super::ModifyIncomingDamage(Damage, Spec)
		* (GetWorld()->GetTimeSeconds() < VulnerableUntil ? VulnerabilityDamageMultiplier : 1.0f);
}

void AASZombieBruteCharacter::ApplyChargeStun(const float Duration, const float DamageMultiplier, UAnimMontage* Montage)
{
	if (!ApplyHitReactForDuration(Duration))
	{
		return;
	}
	VulnerableUntil = GetWorld()->GetTimeSeconds() + Duration;
	VulnerabilityDamageMultiplier = DamageMultiplier;
	if (Montage)
	{
		const float PlayRate = Montage->GetPlayLength() / (Duration * FMath::Max(Montage->RateScale, UE_SMALL_NUMBER));
		GetAbilitySystemComponent()->PlayMontage(nullptr, FGameplayAbilityActivationInfo(), Montage, PlayRate);
	}
}

void AASZombieBruteCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent(); HasAuthority() && ASC)
	{
		FGameplayTagContainer AttackAbilities(ASGameplayTags::Ability_Monster_Attack);
		ASC->CancelAbilities(&AttackAbilities);
	}
	SetGrabPoseTickPrerequisite(nullptr);
	LastGrabPoseVictim.Reset();
	LastGrabArmPose.Reset();
	GrabSlamHandRelease.Reset();
	Super::EndPlay(Reason);
}
