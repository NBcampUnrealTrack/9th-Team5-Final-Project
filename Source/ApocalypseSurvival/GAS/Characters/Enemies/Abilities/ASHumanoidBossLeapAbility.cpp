#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossLeapAbility.h"

#include "AbilitySystemComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "AIController.h"
#include "Animation/AnimMontage.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossAudioTags.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

bool FASHumanoidBossLeapConfig::IsValid() const
{
	return RequiredPhase >= 1 && RequiredPhase <= 2 && ChargeBegin && ChargeLoop && Attack && JumpPath && DamageEffect
		&& FMath::IsFinite(MinChargeTime) && MinChargeTime > ChargeBegin->GetPlayLength()
		&& FMath::IsFinite(MaxChargeTime) && MaxChargeTime >= MinChargeTime && FMath::IsFinite(AttackPlayRate) && AttackPlayRate > 0
		&& FMath::IsFinite(FlightDuration) && FlightDuration > 0 && FlightDuration < MinChargeTime - ChargeBegin->GetPlayLength()
		&& FMath::IsFinite(Radius) && Radius > 0 && FMath::IsFinite(MaxRadius) && MaxRadius >= Radius
		&& FMath::IsFinite(MaxJumpDistance) && MaxJumpDistance > 0
		&& FMath::IsFinite(Damage) && Damage >= 0;
}

float FASHumanoidBossLeapConfig::GetChargeTime(float HealthPercent) const
{
	return FMath::Lerp(MinChargeTime, MaxChargeTime, FMath::Clamp((1 - HealthPercent) / (1.0f - 0.6f), 0.0f, 1.0f));
}

float FASHumanoidBossLeapConfig::GetRadiusForHealth(float HealthPercent) const
{
	return FMath::Lerp(Radius, MaxRadius, FMath::Clamp((1 - HealthPercent) / (1.0f - 0.6f), 0.0f, 1.0f));
}

bool UASHumanoidBossLeapAbility::LoadConfig()
{
	const auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const auto* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const auto* Spec = GetCurrentAbilitySpec();
	if (!Definition || !Definition->PatternSet || !Spec) return false;
	for (const auto& Tag : Spec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Entry;
		if (!Definition->PatternSet->ResolvePatternConfig(Tag, Entry)) continue;
		const auto* Value = Entry.RuntimeConfig.GetPtr<FASHumanoidBossLeapConfig>();
		const auto* Phase = Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>();
		if (Value && Value->IsValid() && Phase && Phase->AllowsPattern(Entry))
		{
			Config = *Value;
			// Landing (the hit) happens at the Attack montage's hit notify.
			if (const TArray<float> HitTimes = GetMontageHitTimes(Config.Attack); HitTimes.Num() > 0)
			{
				const float Flight = HitTimes[0] / Config.AttackPlayRate;
				if (Flight > 0 && Flight < Config.MinChargeTime - Config.ChargeBegin->GetPlayLength()) Config.FlightDuration = Flight;
			}
			return true;
		}
	}
	return false;
}

void UASHumanoidBossLeapAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	SetCurrentActorInfo(Handle, ActorInfo);
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!HasSkillAuthority() || !LoadConfig()) { EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	auto* Target = Monster->GetCombatComponent()->GetRequestedPatternTarget();
	if (!IsValid(Target)) { EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>()->FaceTarget(Target);
	Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>()->ReportLeapStarted();
	Facing = Monster->GetActorForwardVector();
	if (auto* AI = Cast<AAIController>(Monster->GetController())) AI->StopMovement();
	Monster->GetCharacterMovement()->StopMovementImmediately();
	const FVector Start = Monster->GetActorLocation();
	const auto* TargetCharacter = Cast<ACharacter>(Target);
	const float TargetRadius = TargetCharacter ? TargetCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 50;
	const FVector Destination = Target->GetActorLocation() - Facing * (Monster->GetCapsuleComponent()->GetScaledCapsuleRadius() + TargetRadius + 20);
	const FVector Desired = Start + (Destination - Start).GetClampedToMaxSize2D(Config.MaxJumpDistance);
	FHitResult Hit; FCollisionQueryParams Params(SCENE_QUERY_STAT(GiantLeapLanding), false, Monster);
	Params.AddIgnoredActor(Target);
	FCollisionObjectQueryParams Geometry; Geometry.AddObjectTypesToQuery(ECC_WorldStatic); Geometry.AddObjectTypesToQuery(ECC_WorldDynamic);
	if (!GetWorld()->LineTraceSingleByObjectType(Hit, Desired + FVector(0, 0, 1200), Desired - FVector(0, 0, 1800), Geometry, Params))
	{ EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	// 착지 자리는 걸을 수 있는 땅(내비메시) 위여야 한다. 밖이면 대상과의 간격을 지키는 가장 가까운 내비메시 위 자리로 옮기고,
	// 그런 자리가 없으면 이번 도약은 하지 않는다. 내비메시 밖에 내려앉은 보스는 길찾기를 시작하지 못한다.
	FVector LandingGround = Hit.ImpactPoint;
	const FVector TargetLocation = Target->GetActorLocation();
	if (!UASCharacterMovementComponent::FindNavigableSpot(*Monster, Hit.ImpactPoint,
		UASCharacterMovementComponent::NavLandingSearchRadius, LandingGround,
		&TargetLocation, Monster->GetCapsuleComponent()->GetScaledCapsuleRadius() + TargetRadius))
	{ EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	Landing = LandingGround + FVector(0, 0, Monster->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2);
	const float ChargeTime = Config.GetChargeTime(Monster->GetCombatComponent()->GetHealthPercent());
	WindupScale = Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>()->GetAttackWindupScale();
	WindupDuration = ChargeTime * WindupScale - Config.FlightDuration;
	ChargedRadius = Config.GetRadiusForHealth(Monster->GetCombatComponent()->GetHealthPercent());
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, Event);
}

bool UASHumanoidBossLeapAbility::GetWindupTelegraph(FASHumanoidBossTelegraph& Out) const
{
	Out.Shape = EASMonsterAttackIndicatorShape::Circle; Out.Origin = Landing; Out.Direction = Facing; Out.Radius = ChargedRadius;
	return true;
}

void UASHumanoidBossLeapAbility::StartWindupPresentation()
{
	GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>()->StopForAttackWindup();
	PlayVfxCues(WindupCues, GetOwnerCharacter()->GetActorLocation(), Facing, 0.0f);
	StartPresentationAudioLoop(ASHumanoidBossAudioTags::Leap_WindupVoice);
	if (!PlayPresentationMontage(Config.ChargeBegin, 1 / WindupScale)) { FinishPattern(true); return; }
	GetWorld()->GetTimerManager().SetTimer(LoopTimer, this, &ThisClass::StartLoop, Config.ChargeBegin->GetPlayLength() * WindupScale, false);
}

void UASHumanoidBossLeapAbility::StartLoop()
{
	if (IsActive() && !PlayPresentationMontage(Config.ChargeLoop, 1 / WindupScale)) FinishPattern(true);
}

bool UASHumanoidBossLeapAbility::ExecuteTelegraphedPattern()
{
	const float Duration = Config.FlightDuration;
	FASHumanoidBossTelegraph Area; GetWindupTelegraph(Area);
	if (!ShowTelegraph(Area, Duration)) { FinishPattern(true); return false; }
	auto* Character = GetOwnerCharacter(); auto* Movement = Character->GetCharacterMovement();
	PlayVfxCues(ActionStartCues, Character->GetActorLocation(), Facing, 0.0f);
	SavedMovementMode = Movement->MovementMode; SavedCustomMode = Movement->CustomMovementMode;
	bMovementChanged = true; Movement->StopMovementImmediately(); Movement->SetMovementMode(MOVE_Flying);
	auto Motion = MakeShared<FRootMotionSource_MoveToForce>();
	Motion->InstanceName = TEXT("GiantChargedLeap"); Motion->Priority = 600; Motion->AccumulateMode = ERootMotionAccumulateMode::Override;
	Motion->StartLocation = Character->GetActorLocation(); Motion->TargetLocation = Landing; Motion->Duration = Duration; Motion->PathOffsetCurve = Config.JumpPath;
	Motion->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity; Motion->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	const uint16 Id = Movement->ApplyRootMotionSource(Motion);
	if (Id == static_cast<uint16>(ERootMotionSourceID::Invalid)) { FinishPattern(true); return false; }
	MotionId = Id;
	if (!PlayPresentationMontage(Config.Attack, Config.AttackPlayRate)) { FinishPattern(true); return false; }
	StopPresentationAudioLoop(ASHumanoidBossAudioTags::Leap_WindupVoice);
	PlayPresentationAudio(ASHumanoidBossAudioTags::Leap_LaunchVoice);
	PlayPresentationAudio(ASHumanoidBossAudioTags::Leap_Launch);
	GetWorld()->GetTimerManager().SetTimer(LandingTimer, this, &ThisClass::Land, Duration, false);
	bLandingCuesPlayed = false;
	if (HitCueLeadTime > 0.0f && Duration > HitCueLeadTime)
		GetWorld()->GetTimerManager().SetTimer(LandingCueTimer, this, &ThisClass::PlayEarlyLandingCues, Duration - HitCueLeadTime, false);
	return false;
}

void UASHumanoidBossLeapAbility::PlayLandingCues(const FVector& Origin)
{
	if (bLandingCuesPlayed) return;
	bLandingCuesPlayed = true;
	PlayVfxCues(HitCues, Origin, Facing, ChargedRadius);
}

void UASHumanoidBossLeapAbility::PlayEarlyLandingCues()
{
	// The boss is still in the air, so the effect plays at the telegraphed landing point.
	if (IsActive()) PlayLandingCues(Landing);
}

void UASHumanoidBossLeapAbility::Land()
{
	DestroyWindupIndicator();
	GetAbilitySystemComponentFromActorInfo()->CurrentMontageSetPlayRate(1.0f);
	auto* Character = GetOwnerCharacter();
	if (FVector::Dist2D(Character->GetActorLocation(), Landing) > 120) { FinishPattern(true); return; }
	if (MotionId.IsSet()) Character->GetCharacterMovement()->RemoveRootMotionSourceByID(MotionId.GetValue());
	MotionId.Reset();
	Character->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(SavedMovementMode), SavedCustomMode); bMovementChanged = false;
	auto Damage = MakeOutgoingGameplayEffectSpec(Config.DamageEffect, GetAbilityLevel());
	if (!Damage.IsValid()) { FinishPattern(true); return; }
	const float Power = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
	Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -(Config.Damage + Power));
	// Damage uses the telegraphed landing point; the boss may settle up to the tolerance above away from it.
	const FVector ImpactOrigin = FVector(Landing.X, Landing.Y, Character->GetActorLocation().Z);
	PlayPresentationAudio(ASHumanoidBossAudioTags::Leap_Land, ImpactOrigin, ChargedRadius);
	FASCombatTargetQuery Query; Query.Shape = EASCombatTargetShape::Radius; Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.Instigator = Character; Query.bCanHitPlayers = true; Query.SearchOrigin = ImpactOrigin; Query.SearchRadius = ChargedRadius;
	Query.bBroadphaseFromInstigatorFeet = true;
	FASCombatImpactContext Impact; Impact.Preset = EASImpactPreset::Heavy; Impact.HitDirection = Facing; Impact.HitLocation = ImpactOrigin;
	const TArray<FGameplayEffectSpecHandle> Effects{Damage};
	PlayLandingCues(ImpactOrigin);
	if (auto* Targets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>()) Targets->ResolveAndApply(Query, MakeArrayView(Effects), Impact);
	const float Recovery = Config.Attack->GetPlayLength() - Config.FlightDuration * Config.AttackPlayRate;
	GetWorld()->GetTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery, Recovery, false);
}

void UASHumanoidBossLeapAbility::FinishRecovery() { FinishPattern(false); }

void UASHumanoidBossLeapAbility::EndPattern(bool bCancelled)
{
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(LoopTimer); GetWorld()->GetTimerManager().ClearTimer(LandingTimer); GetWorld()->GetTimerManager().ClearTimer(RecoveryTimer); GetWorld()->GetTimerManager().ClearTimer(LandingCueTimer);
	}
	if (auto* Character = GetOwnerCharacter())
	{
		if (MotionId.IsSet()) Character->GetCharacterMovement()->RemoveRootMotionSourceByID(MotionId.GetValue());
		if (bMovementChanged) Character->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(SavedMovementMode), SavedCustomMode);
	}
	MotionId.Reset(); bMovementChanged = false;
}
