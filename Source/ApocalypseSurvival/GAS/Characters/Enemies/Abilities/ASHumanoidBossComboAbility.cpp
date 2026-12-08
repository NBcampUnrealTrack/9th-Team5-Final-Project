#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossComboAbility.h"

#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Curves/CurveVector.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossAudioTags.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "NativeGameplayTags.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace ASHumanoidBossTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Charge1H, "Ability.Monster.Attack.HumanoidBoss.Charge1H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Charge2H, "Ability.Monster.Attack.HumanoidBoss.Charge2H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Approach1H, "Ability.Monster.Attack.HumanoidBoss.Approach1H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Slam1H, "Ability.Monster.Attack.HumanoidBoss.Slam1H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Spin1H, "Ability.Monster.Attack.HumanoidBoss.Spin1H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Kick2H, "Ability.Monster.Attack.HumanoidBoss.Kick2H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Combo2H, "Ability.Monster.Attack.HumanoidBoss.Combo2H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Slam2H, "Ability.Monster.Attack.HumanoidBoss.Slam2H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Guard2H, "Ability.Monster.Attack.HumanoidBoss.Guard2H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Dodge1H, "Ability.Monster.Attack.HumanoidBoss.Dodge1H");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GuardReduction, "Data.HumanoidBoss.GuardReduction");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GuardSpeed, "Data.HumanoidBoss.GuardSpeed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(DamageReductionBuff, "Buff.Defense.DamageReduction");
	FGameplayTag GetSpecialPatternTag(FName Name)
	{
		return FGameplayTag::RequestGameplayTag(FName(*(TEXT("Ability.Monster.Attack.HumanoidBoss.") + Name.ToString())), false);
	}
}

bool FASHumanoidBossComboStep::IsValid() const
{
	return Montage && FMath::IsFinite(Duration) && Duration > 0 && FMath::IsFinite(Windup) && Windup > 0 && Windup < Duration
		&& FMath::IsFinite(RecoveryTimeScale) && RecoveryTimeScale > 0 && FMath::IsFinite(WindupTimeScale) && WindupTimeScale > 0
		&& FMath::IsFinite(Radius) && Radius > 0 && FMath::IsFinite(Angle) && Angle > 0 && Angle <= 360
		&& FMath::IsFinite(Damage) && Damage >= 0 && FMath::IsFinite(TravelDistance) && TravelDistance >= 0
		&& FMath::IsFinite(LaunchHeight) && LaunchHeight >= 0
		&& FMath::IsFinite(SecondHitDelay) && SecondHitDelay >= 0
		&& FMath::IsFinite(HitKnockbackDistance) && HitKnockbackDistance >= 0
		&& FMath::IsFinite(HitGroggyDuration) && HitGroggyDuration >= 0
		&& FMath::IsFinite(EnragedDamageMultiplier) && EnragedDamageMultiplier >= 0;
}

bool FASHumanoidBossComboConfig::IsValid() const
{
	if (RequiredPhase < 1 || RequiredPhase > 2) return false;
	if (Mode == EASHumanoidBossComboMode::Dodge)
		return DodgeMontages.Num() == 4 && !DodgeMontages.Contains(nullptr)
			&& FMath::IsFinite(DodgeDuration) && DodgeDuration > 0 && FMath::IsFinite(DodgeDistance) && DodgeDistance > 0;
	if (!DamageEffectClass || Steps.IsEmpty()) return false;
	for (const auto& Item : Steps) if (!Item.IsValid()) return false;
	if (Mode == EASHumanoidBossComboMode::Guard)
		return GuardBegin && GuardEnd && GuardBreak && StunLoop && StunEnd && JumpBegin && JumpLoop
			&& FMath::IsFinite(GuardDuration) && GuardDuration > 0 && FMath::IsFinite(GuardReduction) && GuardReduction >= 0 && GuardReduction <= 0.9f
			&& FMath::IsFinite(GuardBreakHealthFraction) && GuardBreakHealthFraction > 0 && GuardBreakHealthFraction <= 1
			&& FMath::IsFinite(StunDuration) && StunDuration > 0 && FMath::IsFinite(JumpDuration) && JumpDuration > 0.5f
			&& FMath::IsFinite(GuardWalkSpeedMultiplier) && GuardWalkSpeedMultiplier > 0
			&& FMath::IsFinite(GuardJogSpeedMultiplier) && GuardJogSpeedMultiplier >= GuardWalkSpeedMultiplier
			&& FMath::IsFinite(GuardJogExitDistance) && GuardJogExitDistance > 0 && FMath::IsFinite(GuardJogEnterDistance) && GuardJogEnterDistance > GuardJogExitDistance
			&& FMath::IsFinite(GuardKeepMinDistance) && GuardKeepMinDistance > 0 && FMath::IsFinite(GuardKeepMaxDistance) && GuardKeepMaxDistance > GuardKeepMinDistance
			&& FMath::IsFinite(GuardFlinchHealthFraction) && GuardFlinchHealthFraction > 0 && GuardFlinchHealthFraction <= 1
			&& FMath::IsFinite(GuardFlinchCooldown) && GuardFlinchCooldown >= 0
			&& FMath::IsFinite(JumpTrackFraction) && JumpTrackFraction > 0 && JumpTrackFraction < 1 && FMath::IsFinite(JumpMaxDistance) && JumpMaxDistance > 0
			&& JumpPathCurve;
	return true;
}

UASHumanoidBossGuardEffect::UASHumanoidBossGuardEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	auto& Modifier = Modifiers.AddDefaulted_GetRef();
	Modifier.Attribute = UASHealthAttributeSet::GetDamageReductionAttribute();
	Modifier.ModifierOp = EGameplayModOp::Additive;
	FSetByCallerFloat Value; Value.DataTag = ASHumanoidBossTags::GuardReduction;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Value);
}

UASHumanoidBossGuardSpeedEffect::UASHumanoidBossGuardSpeedEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	auto& Modifier = Modifiers.AddDefaulted_GetRef();
	Modifier.Attribute = UASCombatAttributeSet::GetMoveSpeedAttribute();
	Modifier.ModifierOp = EGameplayModOp::Multiplicitive;
	FSetByCallerFloat Value; Value.DataTag = ASHumanoidBossTags::GuardSpeed;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Value);
}

float UASHumanoidBossComboAbility::Now() const { return GetWorld()->GetTimeSeconds(); }

bool UASHumanoidBossComboAbility::ResolveConfig()
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const auto* Spec = GetCurrentAbilitySpec();
	const auto* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (!Definition || !Definition->PatternSet || !Spec) return false;
	for (const auto& Tag : Spec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Entry;
		if (!Definition->PatternSet->ResolvePatternConfig(Tag, Entry)) continue;
		if (const auto* Value = Entry.RuntimeConfig.GetPtr<FASHumanoidBossComboConfig>(); Value && Value->IsValid())
		{
			if (const auto* Phase = Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>(); !Phase || !Phase->AllowsPattern(Entry)) return false;
			Config = *Value; return true;
		}
	}
	return false;
}

void UASHumanoidBossComboAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	SetCurrentActorInfo(Handle, ActorInfo);
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!HasSkillAuthority() || !Monster || !ResolveConfig()) { EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	Target = Monster->GetCombatComponent()->GetRequestedPatternTarget();
	if (!Target.IsValid()) { EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>()->FaceTarget(Target.Get());
	Facing = Monster->GetActorForwardVector();
	WindupScale = Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>()->GetAttackWindupScale();
	if (auto* AI = Cast<AAIController>(Monster->GetController())) AI->StopMovement();
	StepIndex = 0; bPreviousHit = false; GuardDamage = 0; bJogging = false; bJumpLoop = false; bLandingLocked = false;
	bInitialEffectStarted = false; Step = FASHumanoidBossComboStep();
	Execution = Config.Mode == EASHumanoidBossComboMode::Guard ? EExecution::Guard : Config.Mode == EASHumanoidBossComboMode::Dodge ? EExecution::Dodge : EExecution::Steps;
	if (Config.Mode == EASHumanoidBossComboMode::Attacks)
	{
		if (!StartStep(0, true)) { EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
		WindupDuration = Step.Windup;
	}
	else WindupDuration = 0.1f * WindupScale;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, Event);
}

bool UASHumanoidBossComboAbility::NeedsInitialDamageTelegraph() const { return Config.Mode == EASHumanoidBossComboMode::Attacks; }

bool UASHumanoidBossComboAbility::GetWindupTelegraph(FASHumanoidBossTelegraph& Out) const
{
	const ACharacter* Owner = GetOwnerCharacter();
	if (!Owner) return false;
	Out.Origin = LockedStepOrigin; Out.Direction = Facing;
	Out.Radius = Step.Radius; Out.AngleDegrees = Step.Angle;
	Out.Shape = Step.Angle >= 360 ? EASMonsterAttackIndicatorShape::Circle : EASMonsterAttackIndicatorShape::Sector;
	if (Step.BoxLength > 0 && Step.BoxWidth > 0)
	{
		Out.Shape = EASMonsterAttackIndicatorShape::Rectangle; Out.Length = Step.BoxLength; Out.Width = Step.BoxWidth;
		Out.Origin += Facing * Step.BoxLength * 0.5f;
	}
	return true;
}

bool UASHumanoidBossComboAbility::StartStep(int32 Index, bool bFirst)
{
	if (!Config.Steps.IsValidIndex(Index) || !Target.IsValid()) return false;
	if (Config.Steps[Index].bRequirePreviousHit && !bPreviousHit) return false;
	GetWorld()->GetTimerManager().ClearTimer(SecondHitTimer);
	StepIndex = Index; Step = Config.Steps[Index]; StepDamageScale = 1;
	if (const auto* Phase = GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>(); Phase
		&& Phase->GetStage() == EASHumanoidBossStage::OneHandEnraged && Step.EnragedMontage)
	{
		Step.Montage = Step.EnragedMontage;
		if (Step.EnragedWindup > 0) Step.Windup = Step.EnragedWindup;
		if (Step.EnragedDuration > 0) Step.Duration = Step.EnragedDuration;
	}
	// A hit notify overrides the hand-entered timing so the hit follows the animation when play rates change.
	if (const TArray<float> HitTimes = GetMontageHitTimes(Step.Montage); HitTimes.Num() > 0 && Step.Montage->GetPlayLength() > 0)
	{
		const float SecondsPerMontageSecond = Step.Duration / Step.Montage->GetPlayLength();
		Step.Windup = HitTimes[0] * SecondsPerMontageSecond;
		if (Step.SecondHitDelay > 0 && HitTimes.Num() > 1)
			Step.SecondHitDelay = (HitTimes[1] - HitTimes[0]) * SecondsPerMontageSecond * Step.RecoveryTimeScale;
	}
	OriginalStepDuration = Step.Duration;
	Step.Duration = (Step.Duration - Step.Windup) * Step.RecoveryTimeScale + Step.Windup * WindupScale * Step.WindupTimeScale;
	Step.Windup *= WindupScale * Step.WindupTimeScale;
	if (const auto* Phase = GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>(); Phase && Phase->GetStage() == EASHumanoidBossStage::OneHandEnraged)
	{
		if (Step.EnragedBoxLength > 0) Step.BoxLength = Step.EnragedBoxLength;
		if (Step.EnragedBoxWidth > 0) Step.BoxWidth = Step.EnragedBoxWidth;
		StepDamageScale = Step.EnragedDamageMultiplier;
	}
	if (Step.bAimAtTargetOnStart)
	{
		// 단계마다 대상 방향으로 다시 조준해 시전한다.
		const FVector ToTarget = (Target->GetActorLocation() - GetOwnerCharacter()->GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero()) Facing = ToTarget;
	}
	LockedStepOrigin = GetOwnerCharacter()->GetActorLocation();
	GetOwnerCharacter()->SetActorRotation(Facing.Rotation());
	HitActors.Reset(); bStepHit = false; bPreviousHit = false; Execution = EExecution::Steps;
	if (!bFirst)
	{
		FASHumanoidBossTelegraph Area;
		if (!GetWindupTelegraph(Area) || !ShowTelegraph(Area, Step.Windup)) return false;
		StartWindupPresentation();
	}
	PlaySwingTrail(Step.Windup);
	PlayPresentationAudio(ASHumanoidBossAudioTags::Combo_Swing);
	return true;
}

void UASHumanoidBossComboAbility::StartWindupPresentation()
{
	GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>()->StopForAttackWindup();
	if (StepIndex == 0)
	{
		PlayVfxCues(WindupCues, GetOwnerCharacter()->GetActorLocation(), Facing, 0.0f);
		PlayPresentationAudio(ASHumanoidBossAudioTags::Combo_WindupVoice);
	}
	if (Config.Mode != EASHumanoidBossComboMode::Attacks && Execution != EExecution::Steps) return;
	if (Config.Mode == EASHumanoidBossComboMode::Attacks || (Config.Mode == EASHumanoidBossComboMode::Guard && Execution == EExecution::Steps && Step.Montage))
	{
		StartTime = Now();
		if (!PlayPresentationMontage(Step.Montage, Step.Montage->GetPlayLength() / OriginalStepDuration / WindupScale / Step.WindupTimeScale)) { FinishPattern(true); return; }
		PreviousLocation = GetOwnerCharacter()->GetActorLocation();
		if (Step.bMoveUntilHit && Step.TravelDistance > 0)
		{
			// Root motion starts on the next movement tick; finish before the hit timer can remove it.
			const float MoveTime = FMath::Max(0.005f, Step.Windup - GetWorld()->GetDeltaSeconds());
			StartMove(Facing, Step.TravelDistance, MoveTime);
		}
		else if (Step.bStopMoveAtSecondHit && Step.bMovingDamage && Step.SecondHitDelay > 0 && Step.TravelDistance > 0)
		{
			// 애니메이션 시작부터 2타 판정 시점까지 끊기지 않고 계속 이동한다.
			StartMove(Facing, Step.TravelDistance, Step.Windup + Step.SecondHitDelay);
		}
		GetWorld()->GetTimerManager().SetTimer(ExecutionTimer, this, &ThisClass::TickExecution, 0.03f, true);
	}
}

bool UASHumanoidBossComboAbility::ExecuteTelegraphedPattern()
{
	if (!IsActive()) return false;
	bInitialEffectStarted = true;
	if (Config.Mode == EASHumanoidBossComboMode::Guard)
	{
		StartGuard(); return false;
	}
	if (Config.Mode == EASHumanoidBossComboMode::Dodge)
	{
		const FVector Forward = Facing;
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
		const FVector Directions[] = {-Right, Right, (-Forward - Right).GetSafeNormal(), (-Forward + Right).GetSafeNormal()};
		const int32 First = FMath::RandRange(0, 3);
		bool bMoved = false;
		for (int32 Offset = 0; Offset < 4; ++Offset)
		{
			const int32 Index = (First + Offset) % 4;
			if (!StartMove(Directions[Index], Config.DodgeDistance, Config.DodgeDuration)) continue;
			bMoved = PlayPresentationMontage(Config.DodgeMontages[Index], Config.DodgeMontages[Index]->GetPlayLength() / Config.DodgeDuration);
			break;
		}
		if (!bMoved) { FinishPattern(true); return false; }
		Execution = EExecution::Dodge; StartTime = Now();
		GetWorld()->GetTimerManager().SetTimer(ExecutionTimer, this, &ThisClass::TickExecution, 0.03f, true);
		return false;
	}
	if (!bStepHit) HitStep();
	return false;
}

void UASHumanoidBossComboAbility::HitStep()
{
	// 이동을 애니메이션 전체에 걸쳐 이어 가는 단계는 1타에서 이동을 끊지 않는다.
	const bool bContinuousMove = Step.bStopMoveAtSecondHit && Step.bMovingDamage && Step.SecondHitDelay > 0 && Step.TravelDistance > 0;
	bStepHit = true; DestroyWindupIndicator();
	if (!bContinuousMove) StopMove();
	GetAbilitySystemComponentFromActorInfo()->CurrentMontageSetPlayRate(Step.Montage->GetPlayLength() / OriginalStepDuration / Step.RecoveryTimeScale);
	PreviousLocation = GetOwnerCharacter()->GetActorLocation();
	if (Step.bMovingDamage)
	{
		PlayVfxCues(HitCues, PreviousLocation, Facing, Step.Radius);
		if (Step.SecondHitDelay <= 0.0f)
		{
			PlayPresentationAudio(ASHumanoidBossAudioTags::Combo_Impact, PreviousLocation);
			if (StepHitAudioTags.IsValidIndex(StepIndex) && StepHitAudioTags[StepIndex].IsValid())
				PlayPresentationAudio(StepHitAudioTags[StepIndex], PreviousLocation);
		}
		FASHumanoidBossTelegraph Area; GetWindupTelegraph(Area);
		if (Step.SecondHitDelay > 0)
		{
			ApplyHit(PreviousLocation, PreviousLocation, false);
			if (!ShowTelegraph(Area, Step.SecondHitDelay)) { FinishPattern(true); return; }
			GetWorld()->GetTimerManager().SetTimer(SecondHitTimer, this, &ThisClass::HitSecondPulse, Step.SecondHitDelay, false);
		}
		else if (!ShowTelegraph(Area, Step.Duration - Step.Windup)) { FinishPattern(true); return; }
		if (!bContinuousMove) StartMove(Facing, Step.TravelDistance, Step.Duration - Step.Windup);
	}
	else
	{
		const FVector Origin = Step.TravelDistance > 0 ? PreviousLocation : LockedStepOrigin;
		ApplyHit(Origin, Origin, false);
		if (!Step.bMoveUntilHit && Step.TravelDistance > 0)
		{
			const bool bNextMoveEndsOnHit = Config.Steps.IsValidIndex(StepIndex + 1) && Config.Steps[StepIndex + 1].bMoveUntilHit;
			const float MoveTime = Step.Duration - Step.Windup - (bNextMoveEndsOnHit ? GetWorld()->GetDeltaSeconds() : 0);
			StartMove(Facing, Step.TravelDistance, FMath::Max(0.005f, MoveTime));
		}
	}
}

void UASHumanoidBossComboAbility::HitSecondPulse()
{
	if (!IsActive() || Execution != EExecution::Steps || !bStepHit) return;
	DestroyWindupIndicator(); HitActors.Reset();
	const FVector Origin = GetOwnerCharacter()->GetActorLocation();
	ApplyHit(Origin, Origin, false);
}

void UASHumanoidBossComboAbility::ApplyHit(const FVector& Start, const FVector& End, bool bMoving)
{
	if (!Step.bMovingDamage) PlayVfxCues(HitCues, Start, Facing, Step.Radius);
	if (!bMoving)
	{
		PlayPresentationAudio(ASHumanoidBossAudioTags::Combo_Impact, Start);
		if (StepHitAudioTags.IsValidIndex(StepIndex) && StepHitAudioTags[StepIndex].IsValid())
			PlayPresentationAudio(StepHitAudioTags[StepIndex], Start);
	}
	auto* Subsystem = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	if (!Subsystem) return;
	FGameplayEffectSpecHandle Damage = MakeOutgoingGameplayEffectSpec(Config.DamageEffectClass, GetAbilityLevel());
	if (!Damage.IsValid()) return;
	const float Power = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
	Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -((Step.Damage + Power) * StepDamageScale));
	FASCombatTargetQuery Query;
	Query.Instigator = GetOwnerCharacter(); Query.bCanHitPlayers = true; Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bBroadphaseFromInstigatorFeet = true;
	Query.SearchOrigin = Start; Query.EndLocation = End; Query.Direction = Facing; Query.SearchRadius = Step.Radius; Query.AngleDegrees = Step.Angle;
	Query.Shape = bMoving ? EASCombatTargetShape::Segment : Step.Angle >= 360 ? EASCombatTargetShape::Radius : EASCombatTargetShape::Cone;
	if (!bMoving && Step.BoxLength > 0 && Step.BoxWidth > 0)
	{
		Query.Shape = EASCombatTargetShape::Box; Query.SearchOrigin = Start + Facing * Step.BoxLength * 0.5f;
		Query.BoxHalfExtent = FVector(Step.BoxLength * 0.5f, Step.BoxWidth * 0.5f, 200);
	}
	if (Step.bRequirePreviousHit) Query.ExplicitActor = Target.Get();
	if (Config.Steps.IsValidIndex(StepIndex + 1) && Config.Steps[StepIndex + 1].bRequirePreviousHit) Query.MaxTargets = 1;
	FASCombatImpactContext Impact; Impact.Preset = EASImpactPreset::Heavy; Impact.HitDirection = Facing; Impact.HitLocation = End;
	const bool bApplyGroggyAfterKnockback = !Step.bReleaseGroggyOnHit && Step.HitGroggyDuration > 0.0f;
	if (Step.bReleaseGroggyOnHit || bApplyGroggyAfterKnockback)
	{
		Impact.Preset = EASImpactPreset::None;
	}
	// Each swing may hit a player once, including when the boss crosses them over many frames.
	const auto Candidates = Subsystem->FindActorTargets(Query);
	for (AActor* Actor : Candidates)
	{
		if (HitActors.Contains(Actor)) continue;
		FASCombatTargetQuery Single = Query; Single.ExplicitActor = Actor;
		const TArray<FGameplayEffectSpecHandle> Effects{Damage};
		const auto Result = Subsystem->ResolveAndApply(Single, MakeArrayView(Effects), Impact);
		// The candidate already passed the swing geometry; immunity does not turn contact into a miss.
		HitActors.Add(Actor); bPreviousHit = true;
		if (Config.Steps.IsValidIndex(StepIndex + 1) && Config.Steps[StepIndex + 1].bRequirePreviousHit) Target = Actor;
		if (auto* Player = Cast<AASPlayerCharacter>(Actor))
		{
			if (Step.HitKnockbackDistance > 0.0f)
				Player->ApplyChargeKnockback(Facing, Result.HasAnyHit(), Step.HitKnockbackDistance);
			if (Step.bReleaseGroggyOnHit)
				Player->ReleaseGroggy();
			else if (bApplyGroggyAfterKnockback && Result.HasAnyHit())
			{
				FASCombatImpactContext GroggyImpact;
				GroggyImpact.Preset = EASImpactPreset::Knockdown;
				GroggyImpact.PlayerGroggyDuration = Step.HitGroggyDuration;
				Player->ApplyImpactReaction(GroggyImpact);
			}
		}
		if (Result.HasAnyHit() && Step.LaunchHeight > 0)
			if (auto* Character = Cast<ACharacter>(Actor)) Character->LaunchCharacter(Facing * 150 + FVector(0, 0, Step.LaunchHeight), true, true);
	}
}

bool UASHumanoidBossComboAbility::StartMove(const FVector& Direction, float Distance, float Duration)
{
	StopMove();
	auto* Character = GetOwnerCharacter(); auto* Movement = Character->GetCharacterMovement();
	const auto* Capsule = Character->GetCapsuleComponent();
	const FVector Start = Character->GetActorLocation();
	FVector End = Start + Direction * Distance;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(GiantMotion), false, Character);
	FCollisionObjectQueryParams Geometry;
	Geometry.AddObjectTypesToQuery(ECC_WorldStatic);
	Geometry.AddObjectTypesToQuery(ECC_WorldDynamic);
	FHitResult Hit;
	// Keep a grounded capsule's floor contact out of the horizontal obstacle sweep.
	const FVector ProbeOffset(0, 0, 5);
	if (GetWorld()->SweepSingleByObjectType(Hit, Start + ProbeOffset, End + ProbeOffset, FQuat::Identity, Geometry,
		FCollisionShape::MakeCapsule(FMath::Max(1.0f, Capsule->GetScaledCapsuleRadius() - 2), FMath::Max(1.0f, Capsule->GetScaledCapsuleHalfHeight() - 2)), Params))
		End = Start + Direction * FMath::Max(0.0f, Distance * Hit.Time - 20.0f);
	if (FVector::Dist2D(Start, End) < 40) return false;
	const float Travel = FVector::Dist2D(Start, End);
	FVector SafeEnd = Start;
	for (float DistanceAlong = FMath::Min(Travel, 50.0f); ; DistanceAlong = FMath::Min(Travel, DistanceAlong + 100.0f))
	{
		const FVector Point = Start + Direction * DistanceAlong;
		if (!GetWorld()->LineTraceSingleByObjectType(Hit, Point + FVector(0, 0, 100), Point - FVector(0, 0, Capsule->GetScaledCapsuleHalfHeight() + 100), Geometry, Params)
			|| FMath::Abs(Hit.ImpactPoint.Z + Capsule->GetScaledCapsuleHalfHeight() - Start.Z) > 80) break;
		SafeEnd = Point;
		if (DistanceAlong >= Travel) break;
	}
	End = SafeEnd;
	if (FVector::Dist2D(Start, End) < 40) return false;
	auto Motion = MakeShared<FRootMotionSource_MoveToForce>();
	Motion->InstanceName = TEXT("GiantPatternMove"); Motion->Priority = 600;
	Motion->AccumulateMode = ERootMotionAccumulateMode::Override;
	Motion->StartLocation = Start; Motion->TargetLocation = End; Motion->Duration = Duration;
	Motion->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Motion->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	Movement->StopMovementImmediately();
	const uint16 Id = Movement->ApplyRootMotionSource(Motion);
	if (Id == static_cast<uint16>(ERootMotionSourceID::Invalid)) return false;
	MotionId = Id;
	if (Execution == EExecution::Steps) PlayPresentationAudio(ASHumanoidBossAudioTags::Combo_Move);
	return true;
}

void UASHumanoidBossComboAbility::StopMove()
{
	if (auto* Character = GetOwnerCharacter(); Character && MotionId.IsSet())
	{
		Character->GetCharacterMovement()->RemoveRootMotionSourceByID(MotionId.GetValue());
		Character->GetCharacterMovement()->StopMovementImmediately();
	}
	MotionId.Reset();
}

void UASHumanoidBossComboAbility::TickExecution()
{
	if (!IsActive()) return;
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!Monster || Monster->IsDead() || !Target.IsValid()) { FinishPattern(true); return; }
	const float Elapsed = Now() - StartTime;
	if (Execution == EExecution::Guard && Now() >= ResumePursuit)
	{
		const FVector Direction = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
		if (!Direction.IsNearlyZero())
			Facing = FMath::RInterpConstantTo(Facing.Rotation(), Direction.Rotation(), 0.03f, 360.0f).Vector();
	}
	Monster->SetActorRotation(Facing.Rotation());
	if (Execution == EExecution::Dodge) { if (Elapsed >= Config.DodgeDuration) FinishPattern(false); return; }
	if (Execution == EExecution::Jump) { TickJump(Elapsed); return; }
	if (Execution == EExecution::GuardRelease)
	{
		// Start the jump while the release is still on screen so it cross-fades straight into the take-off
		// instead of blending out to the two-hand idle first.
		if (Config.bChargeAfterGuard)
		{
			// 낙하 공격 대신, 가드 해제 동작이 끝나가는 시점에 패턴을 마치고 다음 패턴으로 돌진을 우선 선택하게 한다.
			// 해제 동작을 끊지 않고 블렌드 아웃 구간만큼 겹쳐서, 돌진 준비 동작이 기본 자세를 거치지 않고 이어진다.
			// 패턴 사이 대기 시간은 위상 컴포넌트가 이 경우에만 0으로 만든다(GetPostAttackRecovery).
			if (Elapsed >= FMath::Max(0.0f, Config.GuardEnd->GetPlayLength() - Config.GuardEnd->BlendOut.GetBlendTime()))
			{
				if (auto* Phase = GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>())
					Phase->QueueChargeFollowUp(Config.ChargeFollowUpWindow, Config.ChargeWindupScale);
				FinishPattern(false);
			}
			return;
		}
		const float Overlap = FMath::Max(Config.GuardEnd->BlendOut.GetBlendTime(), Config.JumpBegin->BlendIn.GetBlendTime());
		if (Elapsed >= FMath::Max(0.0f, Config.GuardEnd->GetPlayLength() - Overlap)) StartJump();
		return;
	}
	if (Execution == EExecution::Break)
	{
		// 브레이크 몽타주의 블렌드 아웃 구간에 그로기 루프를 겹쳐 시작해, 기본 아이들 자세를 거치지 않고 바로 이어지게 한다.
		const float Overlap = Config.StunLoop ? FMath::Max(Config.GuardBreak->BlendOut.GetBlendTime(), Config.StunLoop->BlendIn.GetBlendTime()) : 0.0f;
		if (Elapsed >= FMath::Max(0.0f, Config.GuardBreak->GetPlayLength() - Overlap))
		{
			Execution = EExecution::Stun; StartTime = Now();
			PlayPresentationMontage(Config.StunLoop);
		}
		return;
	}
	if (Execution == EExecution::Stun)
	{
		if (Elapsed >= Config.StunDuration) { Execution = EExecution::StunEnd; StartTime = Now(); PlayPresentationMontage(Config.StunEnd); }
		else
		{
			const UAnimInstance* Anim = GetOwnerCharacter()->GetMesh() ? GetOwnerCharacter()->GetMesh()->GetAnimInstance() : nullptr;
			if (!Anim) { FinishPattern(true); return; }
			if (!Anim->Montage_IsPlaying(Config.StunLoop)) PlayPresentationMontage(Config.StunLoop);
		}
		return;
	}
	if (Execution == EExecution::StunEnd) { if (Elapsed >= Config.StunEnd->GetPlayLength()) FinishPattern(false); return; }
	if (Execution == EExecution::Guard)
	{
		if (Elapsed >= Config.GuardDuration) { RemoveGuard(); Execution = EExecution::GuardRelease; StartTime = Now(); PlayPresentationMontage(Config.GuardEnd); return; }
		if (Now() < ResumePursuit) return;
		if (Now() - LastPursuit >= 0.25f)
		{
			LastPursuit = Now();
			UpdateGuardSpacing(Monster);
		}
		return;
	}
	Monster->SetActorRotation(Facing.Rotation());
	const FVector Location = Monster->GetActorLocation();
	if (Step.bMovingDamage || Step.TravelDistance > 0) MoveTelegraph(Location, Facing);
	if (!bStepHit && bInitialEffectStarted && Elapsed >= Step.Windup) HitStep();
	if (!IsActive()) return;
	if (Step.bMovingDamage && Step.SecondHitDelay <= 0 && bStepHit) ApplyHit(PreviousLocation, Location, true);
	PreviousLocation = Location;
	const bool bChainToNext = Step.bChainWithoutIdle && (bPreviousHit || Step.bChainOnMiss) && Config.Steps.IsValidIndex(StepIndex + 1);
	const float ChainOverlap = bChainToNext
		? FMath::Max(Step.Montage->BlendOut.GetBlendTime(), Config.Steps[StepIndex + 1].Montage->BlendIn.GetBlendTime())
		: 0.0f;
	// 적중 연계 시 몽타주 후딜을 기다리지 않고 타격 후 ChainDelayAfterHit 뒤에 다음 단계로 넘어간다.
	const float ChainStart = (bChainToNext && Step.ChainDelayAfterHit > 0.0f)
		? FMath::Min(Step.Duration - ChainOverlap, Step.Windup + Step.ChainDelayAfterHit)
		: Step.Duration - ChainOverlap;
	if (Elapsed >= FMath::Max(0.0f, ChainStart))
	{
		StopMove(); DestroyWindupIndicator();
		if (!StartStep(StepIndex + 1)) FinishPattern(false);
	}
}

void UASHumanoidBossComboAbility::SetGuardSpeed(bool bJog)
{
	auto* ASC = GetAbilitySystemComponentFromActorInfo();
	if (GuardSpeedEffect.IsValid() && bJog == bJogging) return;
	if (GuardSpeedEffect.IsValid()) ASC->RemoveActiveGameplayEffect(GuardSpeedEffect);
	bJogging = bJog;
	auto Spec = MakeOutgoingGameplayEffectSpec(UASHumanoidBossGuardSpeedEffect::StaticClass());
	Spec.Data->SetSetByCallerMagnitude(ASHumanoidBossTags::GuardSpeed, bJog ? Config.GuardJogSpeedMultiplier : Config.GuardWalkSpeedMultiplier);
	GuardSpeedEffect = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
}

FVector UASHumanoidBossComboAbility::GetGuardDestination(const FVector& BossLocation, const FVector& TargetLocation, int32 Side) const
{
	FVector Away = (BossLocation - TargetLocation).GetSafeNormal2D();
	if (Away.IsNearlyZero()) Away = -Facing.GetSafeNormal2D();
	const float Distance = FVector::Dist2D(BossLocation, TargetLocation);
	// 항상 같은 거리로 다가가지 않고, 가드 중 뽑아 둔 무작위 목표 거리로 이동한다.
	const float KeepDistance = GuardKeepGoal > 0.0f ? GuardKeepGoal : (Config.GuardKeepMinDistance + Config.GuardKeepMaxDistance) * 0.5f;
	const FVector Ground(TargetLocation.X, TargetLocation.Y, BossLocation.Z);
	// Straight in or straight back reads as the guard forward/backward walk; inside the band it sidesteps.
	if (Distance > Config.GuardKeepMaxDistance || Distance < Config.GuardKeepMinDistance) return Ground + Away * KeepDistance;
	constexpr float ArcLength = 300.0f;
	const float Angle = FMath::Min(0.6f, ArcLength / FMath::Max(Distance, 1.0f)) * (Side < 0 ? -1.0f : 1.0f);
	return Ground + Away.RotateAngleAxisRad(Angle, FVector::UpVector) * Distance;
}

void UASHumanoidBossComboAbility::UpdateGuardSpacing(AASMonsterCharacter* Monster)
{
	auto* AI = Cast<AAIController>(Monster->GetController());
	if (!AI) return;
	const FVector BossLocation = Monster->GetActorLocation(), TargetLocation = Target->GetActorLocation();
	const float Distance = FVector::Dist2D(BossLocation, TargetLocation);
	// Jog only to close a large gap; spacing inside or just outside the band uses the guard walk.
	SetGuardSpeed(Distance > Config.GuardKeepMaxDistance && (bJogging ? Distance > Config.GuardJogExitDistance : Distance > Config.GuardJogEnterDistance));
	if (Now() >= NextStrafeFlip)
	{
		StrafeSide = FMath::RandBool() ? 1 : -1; NextStrafeFlip = Now() + FMath::FRandRange(1.5f, 3.0f);
		GuardKeepGoal = FMath::FRandRange(Config.GuardKeepMinDistance, Config.GuardKeepMaxDistance);
	}
	AI->SetFocus(Target.Get());
	// bCanStrafe keeps the boss facing the target so the directional guard blend picks side/back walks.
	// The giant's capsule center sits far above the navmesh, beyond the default projection extent; project with its height.
	auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const FVector Extent(200, 200, Monster->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 300);
	auto Move = [&](int32 Side) -> EPathFollowingRequestResult::Type
	{
		FNavLocation Point;
		if (!Nav || !Nav->ProjectPointToNavigation(GetGuardDestination(BossLocation, TargetLocation, Side), Point, Extent)) return EPathFollowingRequestResult::Failed;
		return AI->MoveToLocation(Point.Location, 30, false, true, false, true);
	};
	if (Move(StrafeSide) == EPathFollowingRequestResult::Failed)
	{
		// Blocked (wall behind or beside): try the other side, which also turns a blocked back-off into a sidestep.
		StrafeSide = -StrafeSide;
		if (Move(StrafeSide) == EPathFollowingRequestResult::Failed) AI->StopMovement();
	}
}

void UASHumanoidBossComboAbility::StartGuard()
{
	PlayPresentationAudio(ASHumanoidBossAudioTags::Guard_Start);
	StrafeSide = FMath::RandBool() ? 1 : -1; NextStrafeFlip = Now() + FMath::FRandRange(1.5f, 3.0f);
	GuardKeepGoal = FMath::FRandRange(Config.GuardKeepMinDistance, Config.GuardKeepMaxDistance);
	Execution = EExecution::Guard; StartTime = Now(); LastPursuit = Now(); NextFlinch = Now(); ResumePursuit = Now() + Config.GuardBegin->GetPlayLength();
	auto* ASC = GetAbilitySystemComponentFromActorInfo();
	auto Spec = MakeOutgoingGameplayEffectSpec(UASHumanoidBossGuardEffect::StaticClass());
	Spec.Data->SetSetByCallerMagnitude(ASHumanoidBossTags::GuardReduction, Config.GuardReduction);
	if (Config.GuardReduction > 0.0f)
	{
		Spec.Data->DynamicGrantedTags.AddTag(ASHumanoidBossTags::DamageReductionBuff);
	}
	GuardEffect = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
	DamageDelegate = ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).AddUObject(this, &ThisClass::OnGuardDamage);
	SetGuardSpeed(false);
	const float MaxHealth = ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute());
	const float Health = ASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
	if (UASHumanoidBossPhaseComponent* Phase = GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>())
	{
		if (MaxHealth > 0.0f)
		{
			const float BreakFill = FMath::Max(0.0f, (Health - MaxHealth * Config.GuardBreakHealthFraction) / MaxHealth);
			Phase->SetGuarding(true, BreakFill);		}
		else
		{
			Phase->SetGuarding(true);
		}
	}
	PlayPresentationMontage(Config.GuardBegin);
	GetWorld()->GetTimerManager().SetTimer(ExecutionTimer, this, &ThisClass::TickExecution, 0.03f, true);
}

void UASHumanoidBossComboAbility::RemoveGuard()
{
	if (auto* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (DamageDelegate.IsValid()) ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).Remove(DamageDelegate);
		if (GuardEffect.IsValid()) ASC->RemoveActiveGameplayEffect(GuardEffect);
		if (GuardSpeedEffect.IsValid()) ASC->RemoveActiveGameplayEffect(GuardSpeedEffect);
	}
	DamageDelegate.Reset(); GuardEffect.Invalidate(); GuardSpeedEffect.Invalidate();
	if (auto* Owner = GetOwnerCharacter())
		if (auto* Phase = Owner->FindComponentByClass<UASHumanoidBossPhaseComponent>()) Phase->SetGuarding(false);
	if (auto* Owner = GetOwnerCharacter())
		if (auto* AI = Cast<AAIController>(Owner->GetController())) AI->StopMovement();
}

void UASHumanoidBossComboAbility::OnGuardDamage(const FOnAttributeChangeData& Data)
{
	if (Execution != EExecution::Guard || Data.NewValue <= 0) return;
	const float Damage = FMath::Max(0.0f, Data.OldValue - Data.NewValue);
	if (Damage > 0.0f) PlayPresentationAudio(ASHumanoidBossAudioTags::Guard_Hit);
	GuardDamage += Damage;
	const float MaxHealth = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute());
	if (GuardDamage >= MaxHealth * Config.GuardBreakHealthFraction)
	{
		PlayPresentationAudio(ASHumanoidBossAudioTags::Guard_Break);
		RemoveGuard(); Execution = EExecution::Break; StartTime = Now(); PlayPresentationMontage(Config.GuardBreak);
	}
	else if (Config.GuardHit && Damage >= MaxHealth * Config.GuardFlinchHealthFraction && Now() >= NextFlinch)
	{
		NextFlinch = Now() + Config.GuardFlinchCooldown; ResumePursuit = Now() + Config.GuardHit->GetPlayLength();
		if (auto* AI = Cast<AAIController>(GetOwnerCharacter()->GetController())) AI->StopMovement();
		PlayPresentationMontage(Config.GuardHit);
	}
}

bool UASHumanoidBossComboAbility::ResolveLanding(FVector& Out) const
{
	if (!Target.IsValid()) return false;
	const FVector Start = GetOwnerCharacter()->GetActorLocation();
	FVector Desired = Target->GetActorLocation();
	const float TargetRadius = Cast<ACharacter>(Target.Get()) ? CastChecked<ACharacter>(Target.Get())->GetCapsuleComponent()->GetScaledCapsuleRadius() : 50;
	const FVector Toward = (Desired - Start).GetSafeNormal2D();
	Desired -= Toward * (GetOwnerCharacter()->GetCapsuleComponent()->GetScaledCapsuleRadius() + TargetRadius + 40);
	const FVector Delta = (Desired - Start).GetClampedToMaxSize2D(Config.JumpMaxDistance);
	Desired = Start + FVector(Delta.X, Delta.Y, 0);
	FHitResult Hit; FCollisionQueryParams Params(SCENE_QUERY_STAT(GiantLanding), false, GetOwnerCharacter());
	// Floors may be WorldDynamic (e.g. BlockAllDynamic meshes), matching the obstacle query used by StartMove.
	FCollisionObjectQueryParams Ground; Ground.AddObjectTypesToQuery(ECC_WorldStatic); Ground.AddObjectTypesToQuery(ECC_WorldDynamic);
	if (!GetWorld()->LineTraceSingleByObjectType(Hit, Desired + FVector(0, 0, 1200), Desired - FVector(0, 0, 1800), Ground, Params)) return false;
	// 착지 자리는 걸을 수 있는 땅(내비메시) 위여야 한다. 밖이면 대상과의 간격을 지키는 가장 가까운 내비메시 위 자리로 옮기고,
	// 그런 자리가 없으면 착지 자리를 정하지 못한 것으로 한다. 내비메시 밖에 내려앉은 보스는 길찾기를 시작하지 못한다.
	FVector LandingGround = Hit.ImpactPoint;
	const FVector TargetLocation = Target->GetActorLocation();
	if (!UASCharacterMovementComponent::FindNavigableSpot(*GetOwnerCharacter(), Hit.ImpactPoint,
		UASCharacterMovementComponent::NavLandingSearchRadius, LandingGround,
		&TargetLocation, GetOwnerCharacter()->GetCapsuleComponent()->GetScaledCapsuleRadius() + TargetRadius)) return false;
	Out = LandingGround + FVector(0, 0, GetOwnerCharacter()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2);
	return true;
}

void UASHumanoidBossComboAbility::StartJump()
{
	if (!ResolveLanding(LockedLanding)) { FinishPattern(true); return; }
	PlayPresentationAudio(ASHumanoidBossAudioTags::Jump_Launch);
	Execution = EExecution::Jump; StartTime = Now(); bJumpLoop = false; bLandingLocked = false;
	auto* Character = GetOwnerCharacter();
	if (auto* AI = Cast<AAIController>(Character->GetController())) AI->StopMovement();
	auto* Movement = Character->GetCharacterMovement();
	bChangedMovementMode = true;
	Movement->StopMovementImmediately(); Movement->SetMovementMode(MOVE_Flying);
	auto Motion = MakeShared<FRootMotionSource_MoveToDynamicForce>();
	Motion->InstanceName = TEXT("GiantTrackingJump"); Motion->Priority = 600; Motion->AccumulateMode = ERootMotionAccumulateMode::Override;
	Motion->StartLocation = Character->GetActorLocation(); Motion->InitialTargetLocation = LockedLanding; Motion->TargetLocation = LockedLanding; Motion->Duration = Config.JumpDuration;
	Motion->PathOffsetCurve = Config.JumpPathCurve;
	Motion->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity; Motion->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	const uint16 Id = Movement->ApplyRootMotionSource(Motion);
	if (Id == static_cast<uint16>(ERootMotionSourceID::Invalid)) { FinishPattern(true); return; }
	MotionId = Id;
	PlayPresentationMontage(Config.JumpBegin);
}

void UASHumanoidBossComboAbility::TickJump(float Elapsed)
{
	auto* Character = GetOwnerCharacter();
	if (!bJumpLoop && Elapsed >= Config.JumpBegin->GetPlayLength()) { bJumpLoop = true; PlayPresentationMontage(Config.JumpLoop, Config.JumpLoop->GetPlayLength() / FMath::Max(0.1f, Config.JumpDuration - Elapsed)); }
	if (!bLandingLocked && Elapsed < Config.JumpDuration * Config.JumpTrackFraction)
	{
		FVector Desired;
		if (ResolveLanding(Desired)) LockedLanding = Desired;
		if (MotionId.IsSet())
			if (auto Motion = Character->GetCharacterMovement()->GetRootMotionSourceByID(MotionId.GetValue()))
				static_cast<FRootMotionSource_MoveToDynamicForce*>(Motion.Get())->SetTargetLocation(LockedLanding);
	}
	else if (!bLandingLocked)
	{
		bLandingLocked = true;
		FASHumanoidBossTelegraph Area; Area.Shape = EASMonsterAttackIndicatorShape::Circle; Area.Radius = Config.Steps[0].Radius;
		Area.Direction = Facing; Area.Origin = LockedLanding;
		if (!ShowTelegraph(Area, Config.JumpDuration - Elapsed + Config.Steps[0].Windup)) { FinishPattern(true); return; }
	}
	if (Elapsed >= Config.JumpDuration)
	{
		StopMove();
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling); bChangedMovementMode = false;
		if (FVector::Dist(Character->GetActorLocation(), LockedLanding) > 120) { FinishPattern(true); return; }
		PlayPresentationAudio(ASHumanoidBossAudioTags::Jump_Land, LockedLanding);
		if (!StartStep(0)) FinishPattern(true);
	}
}

void UASHumanoidBossComboAbility::EndPattern(bool bCancelled)
{
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(ExecutionTimer);
		GetWorld()->GetTimerManager().ClearTimer(SecondHitTimer);
	}
	StopMove(); RemoveGuard();
	if (auto* Character = GetOwnerCharacter(); Character && bChangedMovementMode)
	{
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling); bChangedMovementMode = false;
	}
	Target.Reset(); HitActors.Reset();
}
