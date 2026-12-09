#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossChargeAbility.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimMontage.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossAudioTags.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayEffectTypes.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

bool FASHumanoidBossChargeConfig::IsValid() const
{
	return RequiredPhase >= 1 && RequiredPhase <= 2 && WindupMontage && ActionMontage && UppercutMontage && DamageEffectClass && IndicatorClass
		&& FMath::IsFinite(WindupTime) && WindupTime > 0 && FMath::IsFinite(MoveSpeed) && MoveSpeed > 0
		&& FMath::IsFinite(MinTravelDistance) && MinTravelDistance > 0 && FMath::IsFinite(MaxTravelDistance) && MaxTravelDistance >= MinTravelDistance
		&& FMath::IsFinite(UppercutPlayRate) && UppercutPlayRate > 0 && FMath::IsFinite(UppercutHitFraction) && UppercutHitFraction > 0 && UppercutHitFraction < 1
		&& FMath::IsFinite(UppercutRadius) && UppercutRadius > 0 && FMath::IsFinite(UppercutAngle) && UppercutAngle > 0 && UppercutAngle <= 360
		&& FMath::IsFinite(UppercutDamage) && UppercutDamage >= 0 && FMath::IsFinite(GroggyDuration) && GroggyDuration >= 0 && FMath::IsFinite(UppercutLaunchSpeed) && UppercutLaunchSpeed >= 0
		&& FMath::IsFinite(MissRecoveryTime) && MissRecoveryTime >= 0 && FMath::IsFinite(WallStunDuration) && WallStunDuration >= 0
		&& FMath::IsFinite(WallContactRadiusScale) && WallContactRadiusScale >= 0.1f && WallContactRadiusScale <= 1.0f;
}

bool UASHumanoidBossChargeAbility::LoadConfig()
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const auto* Spec = GetCurrentAbilitySpec();
	const auto* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (!Definition || !Definition->PatternSet || !Spec) return false;
	for (const auto& Tag : Spec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Entry;
		if (!Definition->PatternSet->ResolvePatternConfig(Tag, Entry)) continue;
		if (const auto* Value = Entry.RuntimeConfig.GetPtr<FASHumanoidBossChargeConfig>(); Value && Value->IsValid())
		{
			const auto* Phase = Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>();
			if (!Phase || !Phase->AllowsPattern(Entry)) return false;
			Config = *Value; Config.HitPadding = 0; WindupScale = Phase->GetAttackWindupScale(); Config.WindupTime *= WindupScale;
				// 가드 뒤 연계 돌진은 선딜만 줄인다(어퍼컷 타이밍 등 나머지는 그대로).
				Config.WindupTime *= Phase->GetChargeFollowUpWindupScale();
			if (const TArray<float> HitTimes = UASHumanoidBossPatternAbility::GetMontageHitTimes(Config.UppercutMontage); HitTimes.Num() > 0)
			{
				const float Fraction = HitTimes[0] / Config.UppercutMontage->GetPlayLength();
				if (Fraction > 0 && Fraction < 1) Config.UppercutHitFraction = Fraction;
			}
			return true;
		}
	}
	return false;
}

void UASHumanoidBossChargeAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	SetCurrentActorInfo(Handle, ActorInfo);
	bUppercutStarted = false; bHitWall = false; ContactTarget.Reset(); RequestedTarget.Reset();
	if (!HasSkillAuthority() || !LoadConfig()) { EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	auto* Monster = CastChecked<AASMonsterCharacter>(GetOwnerCharacter());
	RequestedTarget = Monster->GetCombatComponent()->GetRequestedPatternTarget();
	Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>()->FaceTarget(RequestedTarget.Get());
	ChargeFacing = Monster->GetActorForwardVector();
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, Event);
}

bool UASHumanoidBossChargeAbility::ResolveChargeConfig(FASBossSpiderChargeConfig& Out) const { Out = Config; return Config.IsValid(); }
AActor* UASHumanoidBossChargeAbility::ResolveChargeTarget() const { return RequestedTarget.Get(); }

void UASHumanoidBossChargeAbility::StartWindupPresentation()
{
	GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>()->StopForAttackWindup();
	PlayVfxCues(WindupCues, GetOwnerCharacter()->GetActorLocation(), ChargeFacing, 0.0f);
	PlayPresentationMontage(Config.WindupMontage, Config.WindupMontage->GetPlayLength() / Config.WindupTime);
	PlayPresentationAudio(GetWindupAudioTag());
}

FGameplayTag UASHumanoidBossChargeAbility::GetWindupAudioTag() const
{
	return ASHumanoidBossAudioTags::Charge_WindupVoice;
}

void UASHumanoidBossChargeAbility::StartActionPresentation()
{
	PlayPresentationAudio(ASHumanoidBossAudioTags::Charge_Launch);
	if (HasSkillAuthority() && ChargeTrailCueTag.IsValid())
	{
		// One streak effect from the start point toward the destination. RawMagnitude is the distance in cm and
		// NormalizedMagnitude is the run time in seconds, so the cue can stretch and pace the effect to the run.
		FGameplayCueParameters Parameters;
		Parameters.Location = GetOwnerCharacter()->GetActorLocation();
		Parameters.Normal = ChargeFacing;
		Parameters.RawMagnitude = GetResolvedChargeDistance();
		Parameters.NormalizedMagnitude = GetResolvedChargeDistance() / Config.MoveSpeed + Config.MovementStartDelay;
		ExecutePresentationCue(ChargeTrailCueTag, Parameters);
	}
	if (HasSkillAuthority() && ChargeDustCueTag.IsValid() && GetWorld())
	{
		const float Interval = ChargeDustSpacing / FMath::Max(1.0f, Config.MoveSpeed);
		GetWorld()->GetTimerManager().SetTimer(ChargeDustTimer, this, &ThisClass::EmitChargeDust, Interval, true, Config.MovementStartDelay);
	}
	const float Duration = GetResolvedChargeDistance() / Config.MoveSpeed + Config.MovementStartDelay + Config.StepInterval * 2;
	PlayPresentationMontage(Config.ActionMontage, Config.ActionMontage->GetPlayLength() / FMath::Max(0.05f, Duration));
}

void UASHumanoidBossChargeAbility::EmitChargeDust()
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!IsActive() || !Monster || !ChargeDustCueTag.IsValid()) return;
	FVector Location = Monster->GetActorLocation() - ChargeFacing * ChargePuffRearOffset;
	if (const UCapsuleComponent* Capsule = Monster->GetCapsuleComponent()) Location.Z -= Capsule->GetScaledCapsuleHalfHeight();
	FGameplayCueParameters Parameters;
	Parameters.Location = Location + FVector(0.0f, 0.0f, 3.0f);
	Parameters.Normal = FVector::UpVector;
	Parameters.RawMagnitude = ChargeDustMagnitude;
	ExecutePresentationCue(ChargeDustCueTag, Parameters);
}

void UASHumanoidBossChargeAbility::OnChargeContact(AActor* Target)
{
	if (ContactTarget.IsValid()) return;
	ContactTarget = Target;
	PlayPresentationAudio(ASHumanoidBossAudioTags::Charge_Contact, Target ? Target->GetActorLocation() : FVector::ZeroVector);
	BeginRecovery();
}

bool UASHumanoidBossChargeAbility::FindWorldWall(const AASMonsterCharacter& Monster, const FVector& Start,
	const FVector& End, FHitResult& OutHit) const
{
	const UWorld* World = Monster.GetWorld();
	const UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
	const UCharacterMovementComponent* Movement = Monster.GetCharacterMovement();
	if (!World || !Capsule || !Movement)
	{
		return false;
	}

	const FCollisionQueryParams Params(SCENE_QUERY_STAT(GiantChargeWall), false, &Monster);
	FCollisionObjectQueryParams Geometry;
	Geometry.AddObjectTypesToQuery(ECC_WorldStatic);
	Geometry.AddObjectTypesToQuery(ECC_WorldDynamic);
	const float WallRadius = FMath::Max(1.0f, Capsule->GetScaledCapsuleRadius() * Config.WallContactRadiusScale);
	const float CapsuleHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float StepClearance = Movement->MaxStepHeight + 2.0f;
	const float HalfHeight = FMath::Max(WallRadius, CapsuleHalfHeight - StepClearance * 0.5f);
	const FVector Lift = FVector::UpVector * (StepClearance - CapsuleHalfHeight + HalfHeight);
	TArray<FHitResult> Walls;
	World->SweepMultiByObjectType(Walls, Start + Lift, End + Lift, FQuat::Identity,
		Geometry, FCollisionShape::MakeCapsule(WallRadius, HalfHeight), Params);
	if (const FHitResult* Wall = Walls.FindByPredicate([Movement](const FHitResult& Hit)
		{
			const UPrimitiveComponent* Component = Hit.GetComponent();
			const bool bWalkable = Hit.bStartPenetrating
				? Hit.ImpactNormal.Z >= Movement->GetWalkableFloorZ() : Movement->IsWalkable(Hit);
			return Component && !Cast<AASPlayerCharacter>(Hit.GetActor()) && !bWalkable
				&& Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
		}))
	{
		OutHit = *Wall;
		return true;
	}
	return false;
}

bool UASHumanoidBossChargeAbility::MoveChargeStep(AASMonsterCharacter& Monster, const FVector& Start, const FVector& RequestedEnd)
{
	if (ContactTarget.IsValid()) return false;
	const auto& ChargeConfig = Config;
	const auto* Capsule = Monster.GetCapsuleComponent();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(GiantChargeContact), false, &Monster);
	FHitResult Wall;
	// 내비메시(걸을 수 있는 땅)가 끝나는 곳에서 멈춘다. 내비메시는 벽에서 조금 물러나 있어서 벽에 닿기 전에 먼저 멈추므로,
	// 멈춘 곳 바로 앞에 벽이 있으면 벽에 부딪힌 것으로 끝내고(벽 경직), 없으면 빗나간 돌진처럼 끝낸다.
	bool bLeavesNavigation = false;
	const FVector End = UASCharacterMovementComponent::LimitMoveToNavigation(Monster, Start, RequestedEnd, &bLeavesNavigation);
	FHitResult WallAhead;
	const bool bWallAhead = bLeavesNavigation && FindChargeBlocker(Monster, End, End + (RequestedEnd - Start).GetSafeNormal2D()
		* UASCharacterMovementComponent::NavLimitWallLookAhead, WallAhead);
	if (bLeavesNavigation && End.Equals(Start, 1.0))
	{
		// 이미 내비메시 끝에 서 있다. 출발 검사가 더 먼 벽을 보고 "벽에 막힌 돌진"으로 적어 둔 것도 여기서 다시 정한다.
		bHitWall = bWallAhead;
		SetChargeBlockedByWall(bWallAhead);
		BeginRecovery();
		return false;
	}
	const bool bStopsAtWall = FindChargeBlocker(Monster, Start, End, Wall);
	const FVector WallStop = FMath::Lerp(Start, End, Wall.Time);
	const FVector Direction = (End - Start).GetSafeNormal2D();
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity,
		FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), Params);
	Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Time < B.Time; });
	for (const auto& Hit : Hits)
	{
		if (bStopsAtWall && Hit.Time >= Wall.Time) break;
		auto* Player = Cast<AASPlayerCharacter>(Hit.GetActor());
		if (!Player || Hit.GetComponent() != Player->GetCapsuleComponent()
			|| IsBeyondBlockedCharge(Player->GetActorLocation())
			|| (bStopsAtWall && FVector::DotProduct(Player->GetActorLocation() - WallStop, Direction) > 0.0)
			|| !UASCombatTargetSubsystem::IsValidActorTarget(Player, &Monster, true)) continue;
		auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
		if (!ASC || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead) || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)) continue;
		auto Damage = MakeOutgoingGameplayEffectSpec(ChargeConfig.DamageEffectClass, GetAbilityLevel());
		if (!Damage.IsValid()) return false;
		const float Power = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
		Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -(ChargeConfig.BaseDamage + Power * ChargeConfig.AttackPowerScale));
		FASCombatImpactContext Impact; Impact.Preset = ChargeConfig.ImpactPreset;
		Impact.bAlignPlayerFallToHitDirection = true;
		Impact.PlayerGroggyDuration = ChargeConfig.GroggyDuration;
		if (Impact.PlayerGroggyDuration <= 0.0f) Impact.PlayerReactionDurationOverride = ChargeConfig.PlayerReactionDuration;
		if (ChargeConfig.bContactUsesUppercutReaction)
		{
			// 어퍼컷 피격(HitUppercut)과 같은 반응: 그로기 없이 쓰러진다.
			Impact.Preset = EASImpactPreset::Knockdown;
			Impact.PlayerGroggyDuration = 0.0f;
			Impact.PlayerReactionDurationOverride = ChargeConfig.PlayerReactionDuration;
		}
		Impact.HitLocation = Hit.ImpactPoint; Impact.HitDirection = (End - Hit.TraceStart).GetSafeNormal2D();
		Monster.SetActorLocation(Hit.Location, false, nullptr, ETeleportType::TeleportPhysics);
		const bool bContactEffectsApplied = UASCombatTargetSubsystem::ApplyEffectSpecToActor(Damage, Player, Impact) > 0;
		if (ChargeConfig.ContactKnockbackDistance > 0.0f)
		{
			Player->ApplyChargeKnockback(Impact.HitDirection, bContactEffectsApplied, ChargeConfig.ContactKnockbackDistance, 55.0f, 0.3f);
		}
		// Shows whether the charge hit put the player into knockdown (Phase 1 = Falling) and whether it is held.
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] ContactReaction Player=%s Preset=%d Override=%.2f Phase=%d KnockedDown=%d Staggered=%d Protected=%d"),
			*Player->GetName(), static_cast<int32>(Impact.Preset), Impact.PlayerReactionDurationOverride, static_cast<int32>(Player->GetKnockdownPhase()),
			static_cast<int32>(ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown)),
			static_cast<int32>(ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered)),
			static_cast<int32>(ASC->HasMatchingGameplayTag(ASGameplayTags::State_StaggerProtected)));
		// Geometric contact triggers the follow-up; immunity only suppresses the damage.
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] BodyContact Hit=1 Boss=%s Player=%s Invulnerable=%d -> Uppercut"),
			*Monster.GetName(), *Player->GetName(), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable));
		OnChargeContact(Player);
		return false;
	}
	if (bStopsAtWall)
	{
		Monster.SetActorLocation(WallStop, false, nullptr, ETeleportType::TeleportPhysics);
		bHitWall = true;
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] 이동 중 벽 충돌: Boss=%s Wall=%s Location=%s"), *Monster.GetName(),
			*GetNameSafe(Wall.GetComponent()), *WallStop.ToString());
		BeginRecovery();
		return false;
	}
	Monster.SetActorLocation(End, false, nullptr, ETeleportType::TeleportPhysics);
	if (bLeavesNavigation)
	{
		// 벽이 아니라 내비메시 끝에서 멈춘 돌진은 빗나간 돌진이다(출발 검사가 더 먼 벽을 봤더라도).
		bHitWall = bWallAhead;
		SetChargeBlockedByWall(bWallAhead);
		if (bWallAhead)
		{
			UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] 이동 중 벽 충돌(내비메시 끝, 벽 바로 앞): Boss=%s Wall=%s Location=%s"),
				*Monster.GetName(), *GetNameSafe(WallAhead.GetComponent()), *End.ToString());
		}
		BeginRecovery();
		return false;
	}
	return true;
}

void UASHumanoidBossChargeAbility::ApplyLockedFacing()
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!Monster) return;
	Monster->SetActorRotation(ChargeFacing.Rotation());
}

float UASHumanoidBossChargeAbility::GetChargeRecoveryDuration() const
{
	if (bUppercutStarted) return Config.UppercutMontage->GetPlayLength() / Config.UppercutPlayRate * (1 - Config.UppercutHitFraction * (1 - WindupScale)) + 0.05f;
	if ((bHitWall || IsChargeBlockedByWall()) && Config.WallStunDuration > 0) return Config.WallStunDuration;
	return Config.MissRecoveryMontage ? Config.MissRecoveryMontage->GetPlayLength() + 0.05f : Config.MissRecoveryTime;
}

void UASHumanoidBossChargeAbility::StartRecoveryPresentation()
{
	StopPresentationMontage();
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(ChargeDustTimer);
	const bool bWallStop = bHitWall || IsChargeBlockedByWall();
	PlayPresentationAudio(bWallStop ? ASHumanoidBossAudioTags::Charge_Wall : ASHumanoidBossAudioTags::Charge_Stop);
	if (bWallStop) PlayPresentationAudio(ASHumanoidBossAudioTags::Charge_StunVoice);
	if (auto* Phase = GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>())
		Phase->ReportChargeResult(!ContactTarget.IsValid() && (bHitWall || IsChargeBlockedByWall()));
	if (!ContactTarget.IsValid())
	{
		const bool bWallStun = (bHitWall || IsChargeBlockedByWall()) && Config.WallStunDuration > 0;
		UAnimMontage* Montage = bWallStun && Config.WallStunMontage ? Config.WallStunMontage.Get() : Config.MissRecoveryMontage.Get();
		if (Montage)
		{
			float PlayRate = 1.0f;
			if (bWallStun && Config.WallStunMontage)
				PlayRate = Config.WallStunMontagePlayRate > 0 ? Config.WallStunMontagePlayRate : Montage->GetPlayLength() / Config.WallStunDuration;
			PlayPresentationMontage(Montage, PlayRate);
		}
		if (bWallStun && Config.bLeapAfterWallStun)
			if (auto* Phase = GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>())
				Phase->QueueLeapFollowUp(Config.WallStunDuration + Config.LeapFollowUpWindow);
		return;
	}
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!Monster) return;
	// The uppercut area is centered on the first player the charge hit, at the boss's height like the other telegraphs.
	const FVector ContactLocation = ContactTarget->GetActorLocation();
	UppercutOrigin = FVector(ContactLocation.X, ContactLocation.Y, Monster->GetActorLocation().Z);
	UppercutFacing = ChargeFacing;
	const float Delay = Config.UppercutMontage->GetPlayLength() * Config.UppercutHitFraction / Config.UppercutPlayRate * WindupScale;
	auto* Indicator = GetWorld()->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(Config.IndicatorClass,
		FTransform(UppercutFacing.Rotation(), UppercutOrigin), Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Indicator) return;
	Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Circle, Config.UppercutRadius, 0, 0, Delay, Config.UppercutAngle);
	Indicator->FinishSpawning(FTransform(UppercutFacing.Rotation(), UppercutOrigin)); UppercutIndicator = Indicator;
	if (!PlayPresentationMontage(Config.UppercutMontage, Config.UppercutPlayRate / WindupScale)) { Indicator->Destroy(); UppercutIndicator.Reset(); return; }
	PlayPresentationAudio(ASHumanoidBossAudioTags::Uppercut_Swing, UppercutOrigin, Delay);
	PlaySwingTrail(Delay);
	bUppercutStarted = true; ApplyLockedFacing();
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] UppercutStarted Boss=%s Player=%s Montage=%s"), *Monster->GetName(), *GetNameSafe(ContactTarget.Get()), *GetNameSafe(Config.UppercutMontage));
	GetWorld()->GetTimerManager().SetTimer(UppercutTimer, this, &ThisClass::HitUppercut, Delay, false);
}

void UASHumanoidBossChargeAbility::HitUppercut()
{
	GetAbilitySystemComponentFromActorInfo()->CurrentMontageSetPlayRate(Config.UppercutPlayRate);
	if (auto* Indicator = UppercutIndicator.Get()) Indicator->Destroy(); UppercutIndicator.Reset();
	auto* Monster = GetOwnerCharacter();
	auto* Targets = GetWorld() ? GetWorld()->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (!IsActive() || !Monster || !Targets) return;
	PlayPresentationAudio(ASHumanoidBossAudioTags::Uppercut_Impact, UppercutOrigin);
	auto Damage = MakeOutgoingGameplayEffectSpec(Config.DamageEffectClass, GetAbilityLevel());
	if (!Damage.IsValid()) return;
	const float Power = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
	Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -(Config.UppercutDamage + Power));
	FASCombatTargetQuery Query;
	Query.Shape = Config.UppercutAngle >= 360 ? EASCombatTargetShape::Radius : EASCombatTargetShape::Cone;
	Query.SearchOrigin = UppercutOrigin;
	Query.Direction = UppercutFacing;
	Query.SearchRadius = Config.UppercutRadius;
	Query.AngleDegrees = Config.UppercutAngle;
	Query.Instigator = Monster;
	Query.bBroadphaseFromInstigatorFeet = true;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = true;
	FASCombatImpactContext Impact; Impact.Preset = EASImpactPreset::Knockdown;
	Impact.PlayerReactionDurationOverride = Config.PlayerReactionDuration;
	// 돌진 접촉 직후라 이미 넉다운 보호 중이어도 체공 연출과 함께 다시 쓰러뜨린다.
	Impact.PlayerAirHangTime = Config.UppercutHangTime;
	Impact.PlayerLandingLieDuration = Config.UppercutLandingLieTime;
	Impact.bIgnorePlayerStaggerProtection = true;
	Impact.HitDirection = UppercutFacing; Impact.HitLocation = UppercutOrigin;
	PlayVfxCues(HitCues, UppercutOrigin, UppercutFacing, Config.UppercutRadius);
	for (AActor* Target : Targets->FindActorTargets(Query))
	{
		const bool bEffectsApplied = UASCombatTargetSubsystem::ApplyEffectSpecToActor(Damage, Target, Impact) > 0;
		if (!IsValid(Target))
		{
			continue;
		}

		const auto* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
		const bool bInvulnerable = TargetASC && TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable);
		bool bKnockbackApplied = false;
		if (auto* Player = Cast<AASPlayerCharacter>(Target); Player && Player->GetCharacterMovement())
		{
			bKnockbackApplied = Player->ApplyChargeKnockback(UppercutFacing, bEffectsApplied, Config.UppercutKnockbackDistance, Config.UppercutLaunchHeight, Config.UppercutHangTime, true);
		}
		else if (auto* Character = Cast<ACharacter>(Target); Character && bEffectsApplied && !bInvulnerable)
		{
			Character->LaunchCharacter(UppercutFacing * 150 + FVector(0, 0, Config.UppercutLaunchSpeed), true, true);
		}

		if (bEffectsApplied || bKnockbackApplied)
		{
			UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] Uppercut Hit=1 Player=%s Invulnerable=%d"), *GetNameSafe(Target), bInvulnerable);
		}
	}
}

void UASHumanoidBossChargeAbility::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicate, bool bCancelled)
{
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(UppercutTimer);
		GetWorld()->GetTimerManager().ClearTimer(ChargeDustTimer);
		GetWorld()->GetTimerManager().ClearTimer(SwingTrailStartTimer);
		GetWorld()->GetTimerManager().ClearTimer(SwingTrailEndTimer);
	}
	if (auto* Indicator = UppercutIndicator.Get()) Indicator->Destroy(); UppercutIndicator.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicate, bCancelled);
	RequestedTarget.Reset(); ContactTarget.Reset();
}

void UASHumanoidBossChargeAbility::PlayVfxCues(const TArray<FASHumanoidBossVfxCue>& Cues,
	const FVector& BaseLocation, const FVector& Direction, float DefaultMagnitude)
{
	if (!HasSkillAuthority()) return;
	const AActor* Owner = GetAvatarActorFromActorInfo();
	const FRotator Rotation = Owner ? Owner->GetActorRotation() : FRotator::ZeroRotator;
	for (const FASHumanoidBossVfxCue& Cue : Cues)
	{
		if (!Cue.CueTag.IsValid()) continue;
		FGameplayCueParameters Parameters;
		Parameters.Location = BaseLocation + Rotation.RotateVector(Cue.LocalOffset);
		Parameters.Normal = Direction;
		Parameters.RawMagnitude = Cue.Magnitude > 0.0f ? Cue.Magnitude : DefaultMagnitude;
		ExecutePresentationCue(Cue.CueTag, Parameters);
	}
}

void UASHumanoidBossChargeAbility::PlaySwingTrail(float TimeUntilHit)
{
	if (!HasSkillAuthority() || !SwingTrailCueTag.IsValid() || SwingTrailDuration <= 0.0f || !GetWorld()) return;
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(SwingTrailStartTimer);
	Timers.ClearTimer(SwingTrailEndTimer);
	RemovePresentationCue(SwingTrailCueTag);
	const float StartDelay = FMath::Max(0.0f, TimeUntilHit - SwingTrailLeadTime);
	if (StartDelay <= 0.0f) StartSwingTrail();
	else Timers.SetTimer(SwingTrailStartTimer, this, &ThisClass::StartSwingTrail, StartDelay, false);
}

void UASHumanoidBossChargeAbility::StartSwingTrail()
{
	if (!IsActive() || !HasSkillAuthority() || !SwingTrailCueTag.IsValid() || SwingTrailDuration <= 0.0f) return;
	FGameplayCueParameters Parameters;
	AddPresentationCue(SwingTrailCueTag, Parameters);
	if (GetWorld()) GetWorld()->GetTimerManager().SetTimer(SwingTrailEndTimer, this, &ThisClass::EndSwingTrail, SwingTrailDuration, false);
}

void UASHumanoidBossChargeAbility::EndSwingTrail()
{
	RemovePresentationCue(SwingTrailCueTag);
}
