#include "GAS/Characters/Enemies/Abilities/ASZombieRiotShieldBashAbility.h"

#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/ZombieElite/ASZombieRiotCharacter.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Characters/Enemies/Abilities/ASZombieRiotShieldBashMovement.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayAbilitySpec.h"
#include "NativeGameplayTags.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ShieldBashImpactAudioTag, "MonsterAudio.Zombie.Riot.BashImpact");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ShieldBashSwingAudioTag, "MonsterAudio.Zombie.Riot.BashSwing");

	bool IsStrikeObstructed(const AASZombieRiotCharacter& Monster, const AASPlayerCharacter& Player)
	{
		const UCapsuleComponent* Body = Monster.GetCapsuleComponent();
		FCollisionQueryParams Query(SCENE_QUERY_STAT(ZombieRiotShieldBashCover), false, &Monster);
		Query.AddIgnoredActor(&Player);
		FCollisionResponseParams Response(Body->GetCollisionResponseToChannels());
		Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		return Monster.GetWorld()->LineTraceTestByChannel(Body->GetComponentLocation(),
			Player.GetCapsuleComponent()->GetComponentLocation(), Body->GetCollisionObjectType(), Query, Response);
	}
}

DEFINE_LOG_CATEGORY_STATIC(LogASZombieRiotShieldBash, Log, All);

UASZombieRiotShieldBashAbility::UASZombieRiotShieldBashAbility()
{
	bFaceAimDirection = false;
}

bool UASZombieRiotShieldBashAbility::ResolveConfig()
{
	const AASZombieRiotCharacter* Monster = Cast<AASZombieRiotCharacter>(GetOwnerCharacter());
	const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec();
	if (!Monster || Monster->IsGuardBroken() || !Definition || !Definition->PatternSet || !Spec)
	{
		return false;
	}

	for (const FGameplayTag& Tag : Spec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Entry;
		if (Definition->PatternSet->ResolvePatternConfig(Tag, Entry) && Entry.bEnabled)
		{
			if (const FASZombieRiotShieldBashConfig* Config = Entry.RuntimeConfig.GetPtr<FASZombieRiotShieldBashConfig>())
			{
				ActiveConfig = *Config;
				return ActiveConfig.DamageEffectClass != nullptr
					&& FMath::IsFinite(Config->ForwardHitDistance) && Config->ForwardHitDistance > 0.0f
					&& FMath::IsFinite(Config->WindupTime)
					&& Config->WindupTime > 0.0f && FMath::IsFinite(Config->DashDistance)
					&& FMath::IsFinite(Config->DashDuration) && FMath::IsFinite(Config->FacingLockLeadTime);
			}
		}
	}
	return false;
}

void UASZombieRiotShieldBashAbility::BeginPatternWindup()
{
	AASZombieRiotCharacter* Monster = Cast<AASZombieRiotCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster) || !ResolveConfig())
	{
		FinishPattern(true);
		return;
	}

	FVector ShieldFront;
	LockedFacing = Monster->GetActorForwardVector().GetSafeNormal2D();
	if (LockedFacing.IsNearlyZero() || !Monster->GetShieldFrontGeometry(ShieldFront, ShieldHalfWidth)
		|| !Monster->CanStartShieldBash(ActiveConfig.BashStartSeparation, ActiveConfig.BashSeparationRadius))
	{
		FinishPattern(true);
		return;
	}

	Monster->RecordShieldBashStart();
	TrackedTarget = Monster->GetCombatComponent()->GetRequestedPatternTarget();
	Monster->GetCharacterMovement()->StopMovementImmediately();
	ShieldFrontOffset = LockedFacing.Rotation().UnrotateVector(ShieldFront - Monster->GetActorLocation());
	WindupDuration = ActiveConfig.WindupTime;
	const double DashDuration = FMath::Clamp(static_cast<double>(ActiveConfig.DashDuration), 0.0,
		static_cast<double>(WindupDuration));
	WindupStartTime = Monster->GetWorld()->GetTimeSeconds();
	LastWindupTime = 0.0;
	FacingLockTime = WindupDuration - FMath::Clamp(ActiveConfig.FacingLockLeadTime, 0.0f, WindupDuration);
	DashBeginTime = WindupDuration - DashDuration;
	DashSpeed = DashDuration > UE_SMALL_NUMBER ? FMath::Max(0.0f, ActiveConfig.DashDistance) / DashDuration : 0.0;
	DashTravel = 0.0;
	bFacingLocked = false;
	bDashStarted = false;
	bDashStopped = false;

	Monster->BeginShieldPush(WindupDuration, ActiveConfig.RecoveryTime, ActiveConfig.PushReach, ActiveConfig.PushThrustTime);
	const float PresentationDuration = WindupDuration + ActiveConfig.RecoveryTime;
	UAnimMontage* PlayedMontage = nullptr;
	if (UAnimMontage* PushMontage = ActiveConfig.PushMontage;
		PushMontage && PresentationDuration > UE_KINDA_SMALL_NUMBER)
	{
		const float Rate = PushMontage->GetPlayLength()
			/ (PresentationDuration * FMath::Max(PushMontage->RateScale, UE_KINDA_SMALL_NUMBER));
		if (PlayPresentationMontage(PushMontage, Rate))
		{
			PlayedMontage = PushMontage;
		}
	}
	UE_LOG(LogASZombieRiotShieldBash, Display,
		TEXT("[ZombieRiot][PushStarted] Actor=%s Montage=%s ImpactAfter=%.2f Frame=%llu Time=%.6f"),
		*Monster->GetName(), *GetNameSafe(PlayedMontage), WindupDuration, GFrameCounter, WindupStartTime);
	AdvanceWindup(*Monster, 0.0);
	WindupStepTimer = Monster->GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::TickWindup);

	FGameplayCueParameters Parameters;
	Parameters.Location = ShieldFront;
	Parameters.Normal = LockedFacing;
	ExecutePresentationCue(ActiveConfig.CueTag, Parameters);
}

void UASZombieRiotShieldBashAbility::TickWindup()
{
	AASZombieRiotCharacter* Monster = Cast<AASZombieRiotCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster) || Monster->IsDead() || Monster->IsGuardBroken())
	{
		FinishPattern(true);
		return;
	}
	AdvanceWindup(*Monster, Monster->GetWorld()->GetTimeSeconds() - WindupStartTime);
	WindupStepTimer = Monster->GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::TickWindup);
}

FASCombatTargetQuery UASZombieRiotShieldBashAbility::AdvanceWindup(AASZombieRiotCharacter& Monster, const double Elapsed)
{
	FVector ShieldFront;
	float CurrentShieldHalfWidth;
	if (Monster.GetShieldFrontGeometry(ShieldFront, CurrentShieldHalfWidth))
	{
		ShieldFrontOffset = Monster.GetActorRotation().UnrotateVector(ShieldFront - Monster.GetActorLocation());
		ShieldHalfWidth = CurrentShieldHalfWidth;
	}
	const double End = !bFacingLocked && FMath::IsNearlyEqual(Elapsed, FacingLockTime, UE_KINDA_SMALL_NUMBER)
		? FacingLockTime : FMath::Clamp(Elapsed, LastWindupTime, static_cast<double>(WindupDuration));
	if (!bFacingLocked)
	{
		const double TrackEnd = FMath::Min(End, FacingLockTime);
		const float TurnStep = static_cast<float>(TrackEnd - LastWindupTime) * FMath::Max(0.0f, Monster.GetShieldBashTurnRate());
		if (const AActor* Target = TrackedTarget.Get(); Target && TurnStep > UE_SMALL_NUMBER)
		{
			const FVector Desired = (Target->GetActorLocation() - Monster.GetActorLocation()).GetSafeNormal2D();
			if (!Desired.IsNearlyZero())
			{
				const float FacingYaw = FMath::FixedTurn(static_cast<float>(Monster.GetActorRotation().Yaw),
					static_cast<float>(Desired.Rotation().Yaw), TurnStep);
				Monster.SetActorRotation(FRotator(0.0, FacingYaw, 0.0));
				LockedFacing = Monster.GetActorForwardVector().GetSafeNormal2D();
			}
		}
		// The first part of the dash can overlap the final part of tracking.
		AdvanceDash(Monster, LastWindupTime, TrackEnd);
		LastWindupTime = TrackEnd;
		if (End >= FacingLockTime)
		{
			bFacingLocked = true;
			UE_LOG(LogASZombieRiotShieldBash, Display, TEXT("[ZombieRiot][AimLocked] Actor=%s Frame=%llu Time=%.6f Yaw=%.3f"),
				*Monster.GetName(), GFrameCounter, Monster.GetWorld()->GetTimeSeconds(), LockedFacing.Rotation().Yaw);
		}
	}
	AdvanceDash(Monster, LastWindupTime, End);
	LastWindupTime = End;
	UE_LOG(LogASZombieRiotShieldBash, Verbose, TEXT("[ZombieRiot][WindupAim] Actor=%s Frame=%llu Time=%.6f Yaw=%.3f"),
		*Monster.GetName(), GFrameCounter, Monster.GetWorld()->GetTimeSeconds(), Monster.GetActorRotation().Yaw);
	const FASCombatTargetQuery Query = MakeStrikeQuery(Monster);
	UpdatePreview(Monster, Query);
	return Query;
}

void UASZombieRiotShieldBashAbility::AdvanceDash(AASZombieRiotCharacter& Monster, const double FromTime, const double ToTime)
{
	const double Distance = (ToTime - FMath::Max(FromTime, DashBeginTime)) * DashSpeed;
	if (Distance <= UE_SMALL_NUMBER || bDashStopped)
	{
		return;
	}

	const FVector FromLocation = Monster.GetActorLocation();
	if (!bDashStarted)
	{
		bDashStarted = true;
		DashStartLocation = FromLocation;
	}
	bDashStopped = ASZombieRiotShieldBashMovement::StepDash(Monster, LockedFacing, Distance);
	const FVector End = Monster.GetActorLocation();
	DashTravel += FVector::Dist2D(FromLocation, End);
	if (bDashStopped)
	{
		UE_LOG(LogASZombieRiotShieldBash, Display,
			TEXT("[ZombieRiot][DashStopped] Actor=%s Frame=%llu Time=%.6f Travel=%.3f Start=%s End=%s"),
			*Monster.GetName(), GFrameCounter, Monster.GetWorld()->GetTimeSeconds(), DashTravel,
			*DashStartLocation.ToCompactString(), *End.ToCompactString());
	}
}

FVector UASZombieRiotShieldBashAbility::GetShieldFrontAt(const FVector& Location) const
{
	return Location + LockedFacing.Rotation().RotateVector(ShieldFrontOffset);
}

FASCombatTargetQuery UASZombieRiotShieldBashAbility::MakeStrikeQuery(const AASZombieRiotCharacter& Monster) const
{
	const FVector Location = Monster.GetActorLocation();
	const FVector ShieldFront = GetShieldFrontAt(Location);
	const double RemainingTravel = bDashStopped ? 0.0
		: DashSpeed * FMath::Max(0.0, WindupDuration - FMath::Max(LastWindupTime, DashBeginTime));
	const FVector DashEnd = RemainingTravel > UE_SMALL_NUMBER
		? ASZombieRiotShieldBashMovement::FindDashEndpoint(Monster, LockedFacing, RemainingTravel) : Location;
	const double RemainingDashDistance = FMath::Max(0.0, FVector::DotProduct(DashEnd - Location, LockedFacing));
	const double HalfLength = (RemainingDashDistance + ActiveConfig.ForwardHitDistance) * 0.5;

	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Box;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.SearchOrigin = ShieldFront + LockedFacing * HalfLength;
	Query.Direction = LockedFacing;
	Query.BoxHalfExtent = FVector(HalfLength, ShieldHalfWidth, Monster.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	Query.Instigator = &Monster;
	Query.bCanHitPlayers = true;
	return Query;
}

bool UASZombieRiotShieldBashAbility::ExecutePatternEffect()
{
	AASZombieRiotCharacter* Monster = Cast<AASZombieRiotCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster) || Monster->IsDead() || Monster->IsGuardBroken())
	{
		return true;
	}
	Monster->GetWorldTimerManager().ClearTimer(WindupStepTimer);
	const FASCombatTargetQuery Query = AdvanceWindup(*Monster, WindupDuration);
	if (!bDashStopped)
	{
		UE_LOG(LogASZombieRiotShieldBash, Display,
			TEXT("[ZombieRiot][DashFinished] Actor=%s Frame=%llu Time=%.6f Travel=%.3f Start=%s End=%s"),
			*Monster->GetName(), GFrameCounter, Monster->GetWorld()->GetTimeSeconds(), DashTravel,
			*(bDashStarted ? DashStartLocation : Monster->GetActorLocation()).ToCompactString(),
			*Monster->GetActorLocation().ToCompactString());
	}
	const FVector StrikeOrigin = GetShieldFrontAt(Monster->GetActorLocation());
	UE_LOG(LogASZombieRiotShieldBash, Display,
		TEXT("[ZombieRiot][ImpactShape] Actor=%s Frame=%llu Time=%.6f Center=%s Yaw=%.3f Length=%.3f Width=%.3f ShieldFront=%s"),
		*Monster->GetName(), GFrameCounter, Monster->GetWorld()->GetTimeSeconds(), *Query.SearchOrigin.ToCompactString(),
		Query.Direction.Rotation().Yaw, Query.BoxHalfExtent.X * 2.0, Query.BoxHalfExtent.Y * 2.0, *StrikeOrigin.ToCompactString());
	DestroyIndicator();

	bool bHit = false;
	FGameplayEffectSpecHandle Damage = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
	if (auto* Targets = Monster->GetWorld()->GetSubsystem<UASCombatTargetSubsystem>(); Targets && Damage.IsValid())
	{
		Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -ActiveConfig.Damage);
		FASCombatImpactContext Impact;
		Impact.Preset = ActiveConfig.StaggerTime > 0.0f ? EASImpactPreset::Knockdown : EASImpactPreset::None;
		Impact.PlayerGroggyDuration = ActiveConfig.StaggerTime;
		Impact.HitLocation = StrikeOrigin;
		Impact.HitDirection = LockedFacing;
		const FGameplayEffectSpecHandle Effects[] = {Damage};
		for (AActor* Target : Targets->FindActorTargets(Query))
		{
			AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Target);
			if (!IsValid(Player) || IsStrikeObstructed(*Monster, *Player)
				|| UASCombatTargetSubsystem::ApplyEffectSpecsToActor(MakeArrayView(Effects), Player, Impact) == 0)
			{
				continue;
			}
			bHit = true;
			const bool bPushed = Player->ApplyLandingKnockback(LockedFacing, ActiveConfig.KnockbackDistance,
				ActiveConfig.KnockbackHeight, ActiveConfig.KnockbackTime, 0.0f);
			UE_LOG(LogASZombieRiotShieldBash, Display,
				TEXT("[ZombieRiot][ShieldBash] Player=%s Damage=%.2f KnockbackDistance=%.2f StaggerTime=%.2f Pushed=%d Actor=%s Frame=%llu Time=%.6f"),
				*GetNameSafe(Player), ActiveConfig.Damage, ActiveConfig.KnockbackDistance, ActiveConfig.StaggerTime,
				bPushed, *Monster->GetName(), GFrameCounter, Monster->GetWorld()->GetTimeSeconds());
		}
	}
	PlayPresentationAudio(bHit ? ShieldBashImpactAudioTag.GetTag() : ShieldBashSwingAudioTag.GetTag(), StrikeOrigin);

	if (ActiveConfig.RecoveryTime <= 0.0f)
	{
		return true;
	}
	Monster->GetWorldTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery, ActiveConfig.RecoveryTime, false);
	return false;
}

void UASZombieRiotShieldBashAbility::UpdatePreview(AASZombieRiotCharacter& Monster, const FASCombatTargetQuery& Query)
{
	const FRotator Rotation = Query.Direction.Rotation();
	const float Length = static_cast<float>(Query.BoxHalfExtent.X * 2.0);
	const float Width = static_cast<float>(Query.BoxHalfExtent.Y * 2.0);
	if (AASMonsterAttackIndicatorActor* Indicator = BashIndicator.Get())
	{
		Indicator->SetActorRotation(Rotation);
		if (Indicator->GetLength() != Length || Indicator->GetWidth() != Width)
		{
			Indicator->UpdateRectangleBounds(Query.SearchOrigin, Length, Width);
		}
		else
		{
			Indicator->SetActorLocation(Query.SearchOrigin);
		}
	}
	else if (ActiveConfig.IndicatorClass)
	{
		const FTransform SpawnTransform(Rotation, Query.SearchOrigin);
		Indicator = Monster.GetWorld()->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
			ActiveConfig.IndicatorClass, SpawnTransform, &Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Indicator)
		{
			Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f, Length, Width, WindupDuration);
			Indicator->FinishSpawning(SpawnTransform);
			Indicator->SetReplicateMovement(true);
			BashIndicator = Indicator;
		}
	}

	if (const AASMonsterAttackIndicatorActor* Indicator = BashIndicator.Get(); Indicator && LastWindupTime >= WindupDuration)
	{
		UE_LOG(LogASZombieRiotShieldBash, Display,
			TEXT("[ZombieRiot][PreviewFinal] Actor=%s Frame=%llu Time=%.6f Center=%s Yaw=%.3f Length=%.3f Width=%.3f"),
			*Monster.GetName(), GFrameCounter, Monster.GetWorld()->GetTimeSeconds(), *Indicator->GetActorLocation().ToCompactString(),
			Indicator->GetActorRotation().Yaw, Indicator->GetLength(), Indicator->GetWidth());
	}
}

void UASZombieRiotShieldBashAbility::DestroyIndicator()
{
	if (AASMonsterAttackIndicatorActor* Indicator = BashIndicator.Get())
	{
		Indicator->Destroy();
	}
	BashIndicator.Reset();
}

void UASZombieRiotShieldBashAbility::EndPattern(bool)
{
	DestroyIndicator();
	if (AASZombieRiotCharacter* Monster = Cast<AASZombieRiotCharacter>(GetOwnerCharacter()))
	{
		Monster->EndShieldPush();
		Monster->GetWorldTimerManager().ClearTimer(WindupStepTimer);
		Monster->GetWorldTimerManager().ClearTimer(RecoveryTimer);
	}
}

void UASZombieRiotShieldBashAbility::FinishRecovery()
{
	FinishPattern(false);
}
