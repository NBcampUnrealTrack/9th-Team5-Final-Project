#include "Core/UI/ViewModels/ASBossHealthBarViewModel.h"

#include "AbilitySystemComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"

void UASBossHealthBarViewModel::BindBoss(AASMonsterCharacter* InBoss)
{
	if (IsBoundTo(InBoss)) return;
	UnbindBoss();
	if (!IsValid(InBoss)) return;

	Boss = InBoss;
	if (UASHumanoidBossPhaseComponent* Phase = InBoss->FindComponentByClass<UASHumanoidBossPhaseComponent>())
	{
		HumanoidBossPhase = Phase;
		UE_MVVM_SET_PROPERTY_VALUE(PhaseMarkerFill, Phase->GetTwoHandHealthThreshold());
		UE_MVVM_SET_PROPERTY_VALUE(bShowPhaseMarker, true);
	}
	InBoss->OnMonsterDisplayNameChanged.AddUniqueDynamic(this, &ThisClass::HandleDisplayNameChanged);
	HandleDisplayNameChanged(InBoss->GetMonsterDisplayName());

	if (UAbilitySystemComponent* ASC = InBoss->GetAbilitySystemComponent())
	{
		AbilitySystemComponent = ASC;
		HealthChangedHandle = ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
			.AddUObject(this, &ThisClass::HandleHealthChanged);
		MaxHealthChangedHandle = ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetMaxHealthAttribute())
			.AddUObject(this, &ThisClass::HandleHealthChanged);
	}
}

void UASBossHealthBarViewModel::UnbindBoss()
{
	DisconnectSources();
	bCombatActive = false;
	bHealthDirty = false;
	SampledHealth = 0.0f;
	SampledMaxHealth = 0.0f;
	SnapHealthFill(0.0f);
	UE_MVVM_SET_PROPERTY_VALUE(BossName, FText::GetEmpty());
	UE_MVVM_SET_PROPERTY_VALUE(PhaseMarkerFill, 0.0f);
	UE_MVVM_SET_PROPERTY_VALUE(bShowPhaseMarker, false);
	HumanoidBossPhase.Reset();
	RefreshGuardBand();
}

bool UASBossHealthBarViewModel::IsBoundTo(const AASMonsterCharacter* InBoss) const
{
	return InBoss && Boss.Get() == InBoss;
}

void UASBossHealthBarViewModel::SetIntroFill(float InFill)
{
	if (!bCombatActive)
	{
		SnapHealthFill(FMath::Clamp(InFill, 0.0f, 1.0f));
	}
}

void UASBossHealthBarViewModel::BeginCombat()
{
	bCombatActive = true;
	RefreshCombatHealth(false);
}

void UASBossHealthBarViewModel::SetDamageTrailTiming(float HoldSeconds, float CatchUpSeconds)
{
	TrailHoldSeconds = FMath::IsFinite(HoldSeconds) ? FMath::Max(0.0f, HoldSeconds) : 0.18f;
	TrailCatchUpSeconds = FMath::IsFinite(CatchUpSeconds) ? FMath::Max(0.0f, CatchUpSeconds) : 0.30f;
}

void UASBossHealthBarViewModel::Advance(double DeltaSeconds)
{
	RefreshGuardBand();
	if (!bCombatActive) return;

	const bool bWasTrailing = bTrailActive;
	if (bHealthDirty)
	{
		RefreshCombatHealth(true);
	}
	if (!bTrailActive || !bWasTrailing || DeltaSeconds <= 0.0) return;

	TrailElapsedSeconds += DeltaSeconds;
	if (TrailElapsedSeconds < 0.0) return;

	const float Alpha = TrailCatchUpSeconds > 0.0f
		? static_cast<float>(FMath::Clamp(TrailElapsedSeconds / TrailCatchUpSeconds, 0.0, 1.0))
		: 1.0f;
	UE_MVVM_SET_PROPERTY_VALUE(DamageTrailFill, FMath::LerpStable(TrailStartFill, HealthFill, Alpha));
	if (Alpha >= 1.0f)
	{
		bTrailActive = false;
	}
}

void UASBossHealthBarViewModel::BeginDestroy()
{
	DisconnectSources();
	Super::BeginDestroy();
}

void UASBossHealthBarViewModel::DisconnectSources()
{
	if (AASMonsterCharacter* BoundBoss = Boss.Get())
	{
		BoundBoss->OnMonsterDisplayNameChanged.RemoveDynamic(this, &ThisClass::HandleDisplayNameChanged);
	}
	if (UAbilitySystemComponent* ASC = AbilitySystemComponent.Get())
	{
		ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).Remove(HealthChangedHandle);
		ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetMaxHealthAttribute()).Remove(MaxHealthChangedHandle);
	}
	Boss.Reset();
	AbilitySystemComponent.Reset();
	HealthChangedHandle.Reset();
	MaxHealthChangedHandle.Reset();
}

void UASBossHealthBarViewModel::HandleDisplayNameChanged(FText NewDisplayName)
{
	const FText DisplayName = NewDisplayName.IsEmpty()
		? NSLOCTEXT("BossHealthBar", "FallbackName", "보스")
		: MoveTemp(NewDisplayName);
	if (!BossName.EqualTo(DisplayName))
	{
		UE_MVVM_SET_PROPERTY_VALUE(BossName, DisplayName);
	}
}

void UASBossHealthBarViewModel::HandleHealthChanged(const FOnAttributeChangeData&)
{
	// A batch may replicate Health and MaxHealth in either order. Read the pair after both notifications settle.
	bHealthDirty = true;
}

void UASBossHealthBarViewModel::RefreshCombatHealth(bool bAnimateDamage)
{
	bHealthDirty = false;
	const UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	const float CurrentMax = ASC ? ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute()) : 0.0f;
	const float CurrentHealth = ASC ? ASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) : 0.0f;
	const float MaxHealth = FMath::IsFinite(CurrentMax) ? FMath::Max(0.0f, CurrentMax) : 0.0f;
	const float Health = FMath::IsFinite(CurrentHealth) ? FMath::Clamp(CurrentHealth, 0.0f, MaxHealth) : 0.0f;
	const bool bSameCapacity = MaxHealth > 0.0f && MaxHealth == SampledMaxHealth;
	const float PreviousHealth = SampledHealth;
	SampledHealth = Health;
	SampledMaxHealth = MaxHealth;
	if (bAnimateDamage && bSameCapacity && Health == PreviousHealth) return;

	const float NewFill = MaxHealth > 0.0f ? Health / MaxHealth : 0.0f;
	const bool bShowTrail = bAnimateDamage && bSameCapacity && Health < PreviousHealth
		&& NewFill < HealthFill && (TrailHoldSeconds > 0.0f || TrailCatchUpSeconds > 0.0f);
	if (!bShowTrail)
	{
		SnapHealthFill(NewFill);
		return;
	}

	if (!bTrailActive || TrailElapsedSeconds > 0.0)
	{
		// Retarget the falling trail from its current position without restarting a hold.
		TrailStartFill = DamageTrailFill;
		TrailElapsedSeconds = bTrailActive ? 0.0 : -TrailHoldSeconds;
	}
	bTrailActive = true;
	UE_MVVM_SET_PROPERTY_VALUE(HealthFill, NewFill);
	RefreshGuardBand();
}

bool UASBossHealthBarViewModel::ComputeGuardBand(bool bGuarding, float BreakFill, float HealthFill, float& OutStart, float& OutEnd)
{
	OutStart = 0.0f;
	OutEnd = 0.0f;
	if (!bGuarding || !FMath::IsFinite(BreakFill) || !FMath::IsFinite(HealthFill)) return false;
	const float Start = BreakFill;
	const float End = HealthFill;
	if (End <= Start) return false;
	OutStart = Start;
	OutEnd = End;
	return true;
}

void UASBossHealthBarViewModel::RefreshGuardBand()
{
	float Start = 0.0f;
	float End = 0.0f;
	const UASHumanoidBossPhaseComponent* Phase = HumanoidBossPhase.Get();
	const bool bShow = Phase && ComputeGuardBand(Phase->IsGuarding(), Phase->GetGuardBreakHealthFill(), HealthFill, Start, End);
	UE_MVVM_SET_PROPERTY_VALUE(GuardBandStart, bShow ? Start : 0.0f);
	UE_MVVM_SET_PROPERTY_VALUE(GuardBandEnd, bShow ? End : 0.0f);
	UE_MVVM_SET_PROPERTY_VALUE(bShowGuardBand, bShow);
}

void UASBossHealthBarViewModel::SnapHealthFill(float InFill)
{
	bTrailActive = false;
	UE_MVVM_SET_PROPERTY_VALUE(HealthFill, InFill);
	UE_MVVM_SET_PROPERTY_VALUE(DamageTrailFill, InFill);
	RefreshGuardBand();
}
