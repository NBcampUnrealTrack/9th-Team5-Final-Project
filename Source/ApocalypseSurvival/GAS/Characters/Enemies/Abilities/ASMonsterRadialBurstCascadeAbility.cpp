#include "GAS/Characters/Enemies/Abilities/ASMonsterRadialBurstCascadeAbility.h"

#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
	FVector ResolveComboOrigin(const FGameplayEventData* TriggerEventData, const FVector& FallbackOrigin)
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

UASMonsterRadialBurstCascadeAbility::UASMonsterRadialBurstCascadeAbility()
{
	bCanHitPlayers = true;
	bAimAtCursor = false;
	bFaceAimDirection = false;
	ImpactPreset = EASImpactPreset::Standard;
	BaseDamage = 0.0f;
	AttackPowerScale = 1.0f;
	AttackPowerAttribute = UASCombatAttributeSet::GetAttackPowerAttribute();
	IndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	CompletionEventTag = ASGameplayTags::Event_Monster_ComboStep_RadialBurstCascadeFinished;

	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack);
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack_RadialBurstCascade);
	SetAssetTags(AssetTagsToSet);
}

void UASMonsterRadialBurstCascadeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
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
	CascadeOrigin = ResolveComboOrigin(TriggerEventData, Character->GetActorLocation());
	CurrentGroupIndex = 0;
	CurrentStageIndex = 0;
	const float DirectionSpacing = 360.0f / FMath::Max(1, DirectionCount);
	StartAngleDegrees = bRandomStartAngle ? FMath::FRandRange(0.0f, DirectionSpacing) : 0.0f;
	HitTargetsThisGroup.Reset();
	DestroyCurrentGroupIndicators();
	BeginCurrentGroup();
}

void UASMonsterRadialBurstCascadeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicatedEndAbility, bool bWasCancelled)
{
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().ClearTimer(TelegraphTimerHandle);
		Character->GetWorldTimerManager().ClearTimer(NextStageTimerHandle);
	}

	DestroyCurrentGroupIndicators();
	HitTargetsThisGroup.Reset();
	CurrentGroupIndex = 0;
	CurrentStageIndex = 0;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASMonsterRadialBurstCascadeAbility::BeginCurrentGroup()
{
	if (!IsActive())
	{
		return;
	}

	CurrentStageIndex = 0;
	HitTargetsThisGroup.Reset();
	SpawnCurrentGroupIndicators();

	if (ACharacter* Character = GetOwnerCharacter())
	{
		const float CurrentTelegraphDuration = CurrentGroupIndex == 0
			? TelegraphDuration
			: FollowupTelegraphDuration;
		// The warning ends when the first burst of this group goes off.
		PlayPresentationAudio(ASMonsterAudioTags::Attack_FissureTelegraph, CascadeOrigin,
			FMath::Max(0.05f, CurrentTelegraphDuration));
		Character->GetWorldTimerManager().SetTimer(TelegraphTimerHandle, this,
			&ThisClass::BeginCurrentStage, FMath::Max(0.05f, CurrentTelegraphDuration), false);
	}
	else
	{
		FinishComboStep(true);
	}
}

void UASMonsterRadialBurstCascadeAbility::BeginCurrentStage()
{
	if (!IsActive())
	{
		return;
	}

	if (CurrentStageIndex == 0)
	{
		DestroyCurrentGroupIndicators();
	}

	// One sound per step for all directions; the pitch steps down as the bursts move outward.
	PlayPresentationAudio(ASMonsterAudioTags::Attack_FissureBurst, CascadeOrigin, 0.0f, CurrentStageIndex);
	ApplyCurrentStageDamage();
	++CurrentStageIndex;

	if (CurrentStageIndex >= FMath::Max(1, BurstStageCount))
	{
		++CurrentGroupIndex;
		if (CurrentGroupIndex >= FMath::Clamp(SweepGroupCount, 1, FMath::Max(1, DirectionCount)))
		{
			FinishComboStep(false);
			return;
		}

		if (GroupDelay <= 0.0f)
		{
			BeginCurrentGroup();
			return;
		}

		if (ACharacter* Character = GetOwnerCharacter())
		{
			Character->GetWorldTimerManager().SetTimer(NextStageTimerHandle, this,
				&ThisClass::BeginCurrentGroup, GroupDelay, false);
		}
		else
		{
			FinishComboStep(true);
		}
		return;
	}

	if (StageDelay <= 0.0f)
	{
		BeginCurrentStage();
		return;
	}

	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().SetTimer(NextStageTimerHandle, this,
			&ThisClass::BeginCurrentStage, StageDelay, false);
	}
	else
	{
		FinishComboStep(true);
	}
}

void UASMonsterRadialBurstCascadeAbility::SpawnCurrentGroupIndicators()
{
	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!Character || !World || !IndicatorClass)
	{
		return;
	}

	const float MaxDistance = FMath::Max(0.0f, InitialBurstRadius)
		+ FMath::Max(1.0f, BurstStepDistance) * FMath::Max(1, BurstStageCount);
	for (int32 DirectionIndex = 0; DirectionIndex < FMath::Max(1, DirectionCount); ++DirectionIndex)
	{
		if (!IsDirectionActiveForCurrentGroup(DirectionIndex))
		{
			continue;
		}

		const FVector Direction = GetStageDirection(DirectionIndex);
		const FTransform SpawnTransform(Direction.Rotation(), CascadeOrigin);
		AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
			IndicatorClass, SpawnTransform, Character, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Indicator)
		{
			continue;
		}

		Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Sector, MaxDistance,
			0.0f, 0.0f, TelegraphDuration, SectorAngleDegrees);
		Indicator->FinishSpawning(SpawnTransform);
		ActiveIndicators.Add(Indicator);
	}
}

void UASMonsterRadialBurstCascadeAbility::DestroyCurrentGroupIndicators()
{
	for (TWeakObjectPtr<AASMonsterAttackIndicatorActor>& Indicator : ActiveIndicators)
	{
		if (AASMonsterAttackIndicatorActor* IndicatorActor = Indicator.Get())
		{
			IndicatorActor->Destroy();
		}
	}

	ActiveIndicators.Reset();
}

void UASMonsterRadialBurstCascadeAbility::ApplyCurrentStageDamage()
{
	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (!Character || !CombatTargets)
	{
		return;
	}

	const float OuterDistance = GetStageOuterDistance();
	const float FrontDepth = FMath::Max(1.0f, BurstStepDistance);
	const float HalfAngleRadians = FMath::DegreesToRadians(FMath::Clamp(SectorAngleDegrees, 1.0f, 179.0f) * 0.5f);
	const float FrontWidth = FMath::Max(1.0f, 2.0f * OuterDistance * FMath::Tan(HalfAngleRadians));
	const FGameplayEffectSpecHandle DamageSpec = MakeScaledDamageSpec();

	for (int32 DirectionIndex = 0; DirectionIndex < FMath::Max(1, DirectionCount); ++DirectionIndex)
	{
		if (!IsDirectionActiveForCurrentGroup(DirectionIndex))
		{
			continue;
		}

		const FVector Direction = GetStageDirection(DirectionIndex);
		FGameplayCueParameters CueParameters;
		CueParameters.Location = CascadeOrigin + Direction * OuterDistance;
		CueParameters.Normal = Direction;
		CueParameters.RawMagnitude = FrontDepth;
		CueParameters.NormalizedMagnitude = FrontWidth;
		CueParameters.GameplayEffectLevel = CurrentStageIndex + 1;
		ExecutePresentationCue(BurstCueTag, CueParameters);

		FASCombatTargetQuery Query;
		Query.Shape = EASCombatTargetShape::Cone;
		Query.SearchOrigin = CascadeOrigin;
		Query.Direction = Direction;
		Query.SearchRadius = OuterDistance;
		Query.AngleDegrees = FMath::Clamp(SectorAngleDegrees, 1.0f, 179.0f);
		Query.Instigator = Character;
		Query.Domain = EASCombatTargetDomain::ActorOnly;
		Query.bCanHitPlayers = bCanHitPlayers;

		FASCombatImpactContext ImpactContext;
		ImpactContext.Preset = ImpactPreset;
		ImpactContext.HitLocation = CueParameters.Location;
		ImpactContext.HitDirection = Direction;
		CombatTargets->ResolveAndApply(Query, MakeArrayView(&DamageSpec, 1),
			ImpactContext, &HitTargetsThisGroup);
	}
}

FGameplayEffectSpecHandle UASMonsterRadialBurstCascadeAbility::MakeScaledDamageSpec() const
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

bool UASMonsterRadialBurstCascadeAbility::IsDirectionActiveForCurrentGroup(const int32 DirectionIndex) const
{
	const int32 SafeGroupCount = FMath::Clamp(SweepGroupCount, 1, FMath::Max(1, DirectionCount));
	return DirectionIndex % SafeGroupCount == CurrentGroupIndex;
}

float UASMonsterRadialBurstCascadeAbility::GetStageOuterDistance() const
{
	return FMath::Max(0.0f, InitialBurstRadius)
		+ FMath::Max(1.0f, BurstStepDistance) * (CurrentStageIndex + 1);
}

FVector UASMonsterRadialBurstCascadeAbility::GetStageDirection(const int32 DirectionIndex) const
{
	const int32 SafeDirectionCount = FMath::Max(1, DirectionCount);
	const float AngleDegrees = StartAngleDegrees + 360.0f * DirectionIndex / SafeDirectionCount;
	return FRotator(0.0f, AngleDegrees, 0.0f).Vector();
}
