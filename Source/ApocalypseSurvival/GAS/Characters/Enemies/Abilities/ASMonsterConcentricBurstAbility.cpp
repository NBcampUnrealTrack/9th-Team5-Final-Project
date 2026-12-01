#include "GAS/Characters/Enemies/Abilities/ASMonsterConcentricBurstAbility.h"

#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderStoneRupture.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
	FVector ResolveConcentricOrigin(const FGameplayEventData* TriggerEventData, const FVector& FallbackOrigin)
	{
		if (!TriggerEventData || TriggerEventData->TargetData.Num() == 0)
		{
			return FallbackOrigin;
		}

		const FGameplayAbilityTargetData* TargetData = TriggerEventData->TargetData.Get(0);
		if (!TargetData || TargetData->GetScriptStruct() != FGameplayAbilityTargetData_LocationInfo::StaticStruct()
			|| !TargetData->HasEndPoint())
		{
			return FallbackOrigin;
		}

		const FVector ContextOrigin = TargetData->GetEndPointTransform().GetLocation();
		return ContextOrigin.ContainsNaN() ? FallbackOrigin : ContextOrigin;
	}
}

UASMonsterConcentricBurstAbility::UASMonsterConcentricBurstAbility()
{
	bCanHitPlayers = true;
	bAimAtCursor = false;
	bFaceAimDirection = false;
	ImpactPreset = EASImpactPreset::Heavy;
	BaseDamage = 0.0f;
	AttackPowerScale = 1.0f;
	AttackPowerAttribute = UASCombatAttributeSet::GetAttackPowerAttribute();
	IndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	CompletionEventTag = ASGameplayTags::Event_Monster_ComboStep_ConcentricBurstFinished;

	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack);
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack_ConcentricBurst);
	SetAssetTags(AssetTagsToSet);
}

void UASMonsterConcentricBurstAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!HasSkillAuthority() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		FinishComboStep(true);
		return;
	}

	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!Character || !World)
	{
		FinishComboStep(true);
		return;
	}

	Character->GetCharacterMovement()->StopMovementImmediately();
	BurstOrigin = ResolveConcentricOrigin(TriggerEventData, Character->GetActorLocation());
	CurrentRingIndex = 0;
	DestroyCurrentRingIndicator();
	BeginCurrentRing();
}

void UASMonsterConcentricBurstAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicatedEndAbility, bool bWasCancelled)
{
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().ClearTimer(TelegraphTimerHandle);
		Character->GetWorldTimerManager().ClearTimer(NextRingTimerHandle);
	}

	DestroyCurrentRingIndicator();
	CurrentRingIndex = 0;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASMonsterConcentricBurstAbility::BeginCurrentRing()
{
	if (!IsActive())
	{
		return;
	}

	SpawnCurrentRingIndicator();
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().SetTimer(TelegraphTimerHandle, this,
			&ThisClass::ExplodeCurrentRing, FMath::Max(0.05f, TelegraphDuration), false);
	}
	else
	{
		FinishComboStep(true);
	}
}

void UASMonsterConcentricBurstAbility::ExplodeCurrentRing()
{
	if (!IsActive())
	{
		return;
	}

	DestroyCurrentRingIndicator();
	// One sound per ring at the center, whatever the ring presentation is (stone rupture or ground cues).
	PlayPresentationAudio(ASMonsterAudioTags::Attack_RingBurst, BurstOrigin, GetCurrentRingRadius(), CurrentRingIndex);
	ApplyCurrentRingDamage();
	++CurrentRingIndex;
	if (CurrentRingIndex >= FMath::Max(1, RingCount))
	{
		FinishComboStep(false);
		return;
	}

	const float Delay = FMath::Max(0.0f, RingStartInterval - TelegraphDuration);
	if (Delay <= KINDA_SMALL_NUMBER)
	{
		BeginCurrentRing();
		return;
	}

	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().SetTimer(NextRingTimerHandle, this,
			&ThisClass::BeginCurrentRing, Delay, false);
	}
	else
	{
		FinishComboStep(true);
	}
}

void UASMonsterConcentricBurstAbility::SpawnCurrentRingIndicator()
{
	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!Character || !World || !IndicatorClass)
	{
		return;
	}

	const float OuterRadius = GetCurrentRingRadius() + RingWidth * 0.5f;
	const float InnerRadius = FMath::Max(0.0f, GetCurrentRingRadius() - RingWidth * 0.5f);
	const FTransform SpawnTransform(FRotator::ZeroRotator, BurstOrigin);
	AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
		IndicatorClass, SpawnTransform, Character, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Indicator)
	{
		return;
	}

	// Match the telegraph annulus exactly to the damage query below.
	Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Ring, OuterRadius, 0.0f, RingWidth,
		TelegraphDuration, 0.0f, InnerRadius);
	Indicator->FinishSpawning(SpawnTransform);
	ActiveIndicator = Indicator;
}

void UASMonsterConcentricBurstAbility::DestroyCurrentRingIndicator()
{
	if (AASMonsterAttackIndicatorActor* Indicator = ActiveIndicator.Get())
	{
		Indicator->Destroy();
	}
	ActiveIndicator.Reset();
}

void UASMonsterConcentricBurstAbility::ApplyCurrentRingDamage()
{
	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (!Character || !CombatTargets)
	{
		return;
	}

	const float RingRadius = GetCurrentRingRadius();
	const float InnerRadius = FMath::Max(0.0f, RingRadius - RingWidth * 0.5f);
	const float OuterRadius = RingRadius + RingWidth * 0.5f;
	PlayCurrentRingPresentation(*Character, RingRadius);

	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Radius;
	Query.SearchOrigin = BurstOrigin;
	Query.SearchRadius = OuterRadius;
	Query.Instigator = Character;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = bCanHitPlayers;

	FASCombatImpactContext ImpactContext;
	ImpactContext.Preset = ImpactPreset;
	ImpactContext.HitLocation = BurstOrigin;
	ImpactContext.HitDirection = FVector::UpVector;
	const FGameplayEffectSpecHandle DamageSpec = MakeScaledDamageSpec();
	if (!DamageSpec.IsValid())
	{
		return;
	}

	for (AActor* Target : CombatTargets->FindActorTargets(Query))
	{
		const float TargetRadius = Target ? Target->GetSimpleCollisionRadius() : 0.0f;
		const float Distance = FVector::Dist2D(BurstOrigin, Target->GetActorLocation());
		if (Distance + FMath::Max(0.0f, TargetRadius) < InnerRadius)
		{
			continue;
		}

		FASCombatImpactContext TargetImpactContext = ImpactContext;
		TargetImpactContext.HitDirection = (Target->GetActorLocation() - BurstOrigin).GetSafeNormal2D();
		UASCombatTargetSubsystem::ApplyEffectSpecToActor(DamageSpec, Target, TargetImpactContext);
	}
}

void UASMonsterConcentricBurstAbility::PlayCurrentRingPresentation(ACharacter& Character, float RingRadius)
{
	if (StoneRuptureClass)
	{
		AASBossSpiderStoneRupture::Spawn(StoneRuptureClass, Character, BurstOrigin, RingRadius, RingWidth, false);
		return;
	}

	// Custom cue tags retain the per-eruption payload used by existing subclasses.
	const float SafeSpacing = FMath::Max(50.0f, GroundBurstSpacing);
	const int32 MaxBurstCountForRing = FMath::Clamp(8 + CurrentRingIndex * 2, 8, 12);
	const int32 GroundBurstCount = FMath::Clamp(
		FMath::CeilToInt((2.0f * PI * RingRadius) / SafeSpacing), 8, MaxBurstCountForRing);
	FRandomStream BurstRandom(HashCombine(GetTypeHash(BurstOrigin), GetTypeHash(CurrentRingIndex)));
	FGameplayCueParameters CueParameters;
	CueParameters.Normal = FVector::UpVector;
	CueParameters.RawMagnitude = RingRadius;
	CueParameters.NormalizedMagnitude = FMath::Max(0.0f, RingWidth);
	CueParameters.GameplayEffectLevel = CurrentRingIndex + 1;
	for (int32 BurstIndex = 0; BurstIndex < GroundBurstCount; ++BurstIndex)
	{
		const float Angle = (2.0f * PI * BurstIndex) / GroundBurstCount
			+ FMath::DegreesToRadians(BurstRandom.FRandRange(-8.0f, 8.0f));
		const float Radius = FMath::Max(0.0f, RingRadius + BurstRandom.FRandRange(-RingWidth * 0.15f, RingWidth * 0.15f));
		CueParameters.Location = BurstOrigin + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f) * Radius;
		ExecutePresentationCue(BurstCueTag, CueParameters);
	}
}

FGameplayEffectSpecHandle UASMonsterConcentricBurstAbility::MakeScaledDamageSpec() const
{
	FGameplayEffectSpecHandle DamageSpec = MakeDamageSpec();
	if (DamageSpec.IsValid())
	{
		DamageSpec.Data->SetSetByCallerMagnitude(
			ASGameplayTags::Data_Damage,
			-CalculateDamage() * FMath::Max(0.0f, DamageScale));
	}
	return DamageSpec;
}

float UASMonsterConcentricBurstAbility::GetCurrentRingRadius() const
{
	return FMath::Max(0.0f, FirstRingRadius) + FMath::Max(0.0f, RingRadiusStep) * CurrentRingIndex;
}
