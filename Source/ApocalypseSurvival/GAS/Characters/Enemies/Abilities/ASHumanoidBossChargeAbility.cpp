#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossChargeAbility.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

bool FASHumanoidBossChargeConfig::IsValid() const
{
	return RequiredPhase >= 1 && RequiredPhase <= 2 && WindupMontage && ActionMontage && UppercutMontage && DamageEffectClass && IndicatorClass
		&& FMath::IsFinite(WindupTime) && WindupTime > 0 && FMath::IsFinite(MoveSpeed) && MoveSpeed > 0
		&& FMath::IsFinite(MinTravelDistance) && MinTravelDistance > 0 && FMath::IsFinite(MaxTravelDistance) && MaxTravelDistance >= MinTravelDistance
		&& FMath::IsFinite(UppercutPlayRate) && UppercutPlayRate > 0 && FMath::IsFinite(UppercutHitFraction) && UppercutHitFraction > 0 && UppercutHitFraction < 1
		&& FMath::IsFinite(UppercutRadius) && UppercutRadius > 0 && FMath::IsFinite(UppercutAngle) && UppercutAngle > 0 && UppercutAngle <= 360
		&& FMath::IsFinite(UppercutDamage) && UppercutDamage >= 0 && FMath::IsFinite(UppercutLaunchSpeed) && UppercutLaunchSpeed >= 0
		&& FMath::IsFinite(MissRecoveryTime) && MissRecoveryTime >= 0;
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
			Config = *Value; Config.HitPadding = 0; WindupScale = Phase->GetAttackWindupScale(); Config.WindupTime *= WindupScale; return true;
		}
	}
	return false;
}

void UASHumanoidBossChargeAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	SetCurrentActorInfo(Handle, ActorInfo);
	bUppercutStarted = false; ContactTarget.Reset(); RequestedTarget.Reset();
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
	PlayPresentationMontage(Config.WindupMontage, Config.WindupMontage->GetPlayLength() / Config.WindupTime);
}

void UASHumanoidBossChargeAbility::StartActionPresentation()
{
	const float Duration = GetResolvedChargeDistance() / Config.MoveSpeed + Config.MovementStartDelay + Config.StepInterval * 2;
	PlayPresentationMontage(Config.ActionMontage, Config.ActionMontage->GetPlayLength() / FMath::Max(0.05f, Duration));
}

void UASHumanoidBossChargeAbility::OnChargeContact(AActor* Target)
{
	if (ContactTarget.IsValid()) return;
	ContactTarget = Target;
	BeginRecovery();
}

bool UASHumanoidBossChargeAbility::MoveChargeStep(AASMonsterCharacter& Monster, const FVector& Start, const FVector& End)
{
	if (ContactTarget.IsValid()) return false;
	const auto& ChargeConfig = Config;
	const auto* Capsule = Monster.GetCapsuleComponent();
	TArray<FHitResult> Hits;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(GiantChargeContact), false, &Monster);
	TArray<FHitResult> Walls;
	FCollisionObjectQueryParams Geometry;
	Geometry.AddObjectTypesToQuery(ECC_WorldStatic);
	Geometry.AddObjectTypesToQuery(ECC_WorldDynamic);
	const auto Body = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
	GetWorld()->SweepMultiByObjectType(Walls, Start, End, FQuat::Identity, Geometry, Body, Params);
	Walls.Sort([](const FHitResult& A, const FHitResult& B) { return A.Time < B.Time; });
	const FHitResult* Wall = Walls.FindByPredicate([](const FHitResult& Hit)
	{
		const auto* Component = Hit.GetComponent();
		return Component && !Cast<AASPlayerCharacter>(Hit.GetActor()) && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
	});
	GetWorld()->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity,
		FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), Params);
	Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Time < B.Time; });
	for (const auto& Hit : Hits)
	{
		if (Wall && Hit.Time >= Wall->Time) break;
		auto* Player = Cast<AASPlayerCharacter>(Hit.GetActor());
		if (!Player || Hit.GetComponent() != Player->GetCapsuleComponent()
			|| !UASCombatTargetSubsystem::IsValidActorTarget(Player, &Monster, true)) continue;
		auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
		if (!ASC || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead) || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)) continue;
		auto Damage = MakeOutgoingGameplayEffectSpec(ChargeConfig.DamageEffectClass, GetAbilityLevel());
		if (!Damage.IsValid()) return false;
		const float Power = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
		Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -(ChargeConfig.BaseDamage + Power * ChargeConfig.AttackPowerScale));
		FASCombatImpactContext Impact; Impact.Preset = ChargeConfig.ImpactPreset;
		Impact.HitLocation = Hit.ImpactPoint; Impact.HitDirection = (End - Hit.TraceStart).GetSafeNormal2D();
		Monster.SetActorLocation(Hit.Location, false, nullptr, ETeleportType::TeleportPhysics);
		UASCombatTargetSubsystem::ApplyEffectSpecToActor(Damage, Player, Impact);
		// Geometric contact triggers the follow-up; immunity only suppresses the damage.
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] BodyContact Hit=1 Boss=%s Player=%s Invulnerable=%d -> Uppercut"),
			*Monster.GetName(), *Player->GetName(), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable));
		OnChargeContact(Player);
		return false;
	}
	if (Wall)
	{
		Monster.SetActorLocation(Wall->Location, false, nullptr, ETeleportType::TeleportPhysics);
		BeginRecovery();
		return false;
	}
	Monster.SetActorLocation(End, false, nullptr, ETeleportType::TeleportPhysics);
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
	return Config.MissRecoveryMontage ? Config.MissRecoveryMontage->GetPlayLength() + 0.05f : Config.MissRecoveryTime;
}

void UASHumanoidBossChargeAbility::StartRecoveryPresentation()
{
	StopPresentationMontage();
	if (!ContactTarget.IsValid())
	{
		if (Config.MissRecoveryMontage) PlayPresentationMontage(Config.MissRecoveryMontage);
		return;
	}
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!Monster) return;
	UppercutOrigin = Monster->GetActorLocation();
	UppercutFacing = ChargeFacing;
	const float Delay = Config.UppercutMontage->GetPlayLength() * Config.UppercutHitFraction / Config.UppercutPlayRate * WindupScale;
	auto* Indicator = GetWorld()->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(Config.IndicatorClass,
		FTransform(UppercutFacing.Rotation(), UppercutOrigin), Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Indicator) return;
	Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Circle, Config.UppercutRadius, 0, 0, Delay, Config.UppercutAngle);
	Indicator->FinishSpawning(FTransform(UppercutFacing.Rotation(), UppercutOrigin)); UppercutIndicator = Indicator;
	if (!PlayPresentationMontage(Config.UppercutMontage, Config.UppercutPlayRate / WindupScale)) { Indicator->Destroy(); UppercutIndicator.Reset(); return; }
	bUppercutStarted = true; ApplyLockedFacing();
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] UppercutStarted Boss=%s Player=%s Montage=%s"), *Monster->GetName(), *GetNameSafe(ContactTarget.Get()), *GetNameSafe(Config.UppercutMontage));
	GetWorld()->GetTimerManager().SetTimer(UppercutTimer, this, &ThisClass::HitUppercut, Delay, false);
}

void UASHumanoidBossChargeAbility::HitUppercut()
{
	GetAbilitySystemComponentFromActorInfo()->CurrentMontageSetPlayRate(Config.UppercutPlayRate);
	if (auto* Indicator = UppercutIndicator.Get()) Indicator->Destroy(); UppercutIndicator.Reset();
	if (!IsActive() || !ContactTarget.IsValid()) return;
	auto* Target = Cast<AASPlayerCharacter>(ContactTarget.Get());
	if (!UASCombatTargetSubsystem::IsValidActorTarget(Target, GetOwnerCharacter(), true)) return;
	auto* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
	if (!TargetASC || TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
		|| TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)) return;
	auto Damage = MakeOutgoingGameplayEffectSpec(Config.DamageEffectClass, GetAbilityLevel());
	if (!Damage.IsValid()) return;
	const float Power = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
	Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -(Config.UppercutDamage + Power));
	FASCombatImpactContext Impact; Impact.Preset = EASImpactPreset::Heavy;
	Impact.HitDirection = UppercutFacing; Impact.HitLocation = Target->GetActorLocation();
	const bool bApplied = UASCombatTargetSubsystem::ApplyEffectSpecToActor(Damage, Target, Impact) > 0;
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] Uppercut Hit=1 Player=%s EffectApplied=%d Invulnerable=%d"),
		*Target->GetName(), bApplied, TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable));
	if (const UCharacterMovementComponent* Movement = Target->GetCharacterMovement())
	{
		const float Gravity = FMath::Max(1.0f, -Movement->GetGravityZ());
		const float Height = FMath::Square(Config.UppercutLaunchSpeed) / (2.0f * Gravity);
		Target->ApplyChargeKnockback(UppercutFacing, bApplied, 140.0f, Height, 0.40f);
	}
}

void UASHumanoidBossChargeAbility::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicate, bool bCancelled)
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(UppercutTimer);
	if (auto* Indicator = UppercutIndicator.Get()) Indicator->Destroy(); UppercutIndicator.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicate, bCancelled);
	RequestedTarget.Reset(); ContactTarget.Reset();
}
