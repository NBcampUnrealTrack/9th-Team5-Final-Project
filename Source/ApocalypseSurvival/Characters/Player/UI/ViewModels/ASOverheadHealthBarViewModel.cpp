#include "Characters/Player/UI/ViewModels/ASOverheadHealthBarViewModel.h"

void UASOverheadHealthBarViewModel::SetHealth(const float Health, const float InMaxHealth)
{
	const float SafeMaxHealth = FMath::Max(0.f, InMaxHealth);
	const float SafeHealth = FMath::Clamp(Health, 0.f, SafeMaxHealth);
	const float NewPercent = SafeMaxHealth > UE_SMALL_NUMBER ? SafeHealth / SafeMaxHealth : 0.f;
	const bool bTargetChanged = !FMath::IsNearlyEqual(NewPercent, HealthPercent);
	UE_MVVM_SET_PROPERTY_VALUE(CurrentHealth, SafeHealth);
	UE_MVVM_SET_PROPERTY_VALUE(MaxHealth, SafeMaxHealth);
	UE_MVVM_SET_PROPERTY_VALUE(HealthPercent, NewPercent);
	if (bTargetChanged)
	{
		AnimationStartPercent = DisplayHealthPercent;
		AnimationElapsed = 0.f;
	}
	if (AnimationDuration <= 0.f)
	{
		UE_MVVM_SET_PROPERTY_VALUE(DisplayHealthPercent, NewPercent);
	}
}

void UASOverheadHealthBarViewModel::SetStatusColor(const FLinearColor& Color)
{
	UE_MVVM_SET_PROPERTY_VALUE(FillColor, Color);
}

void UASOverheadHealthBarViewModel::SetBaseColor(const FLinearColor& Color)
{
	SetStatusColor(Color);
}

void UASOverheadHealthBarViewModel::SetHealthAnimationDuration(const float Duration)
{
	AnimationDuration = FMath::Max(Duration, 0.f);
	if (AnimationDuration <= 0.f)
	{
		AnimationStartPercent = HealthPercent;
		AnimationElapsed = 0.f;
		UE_MVVM_SET_PROPERTY_VALUE(DisplayHealthPercent, HealthPercent);
	}
}

void UASOverheadHealthBarViewModel::AdvanceHealthAnimation(const float DeltaSeconds)
{
	if (FMath::IsNearlyEqual(DisplayHealthPercent, HealthPercent)) return;
	if (AnimationDuration <= 0.f)
	{
		UE_MVVM_SET_PROPERTY_VALUE(DisplayHealthPercent, HealthPercent);
		return;
	}
	AnimationElapsed = FMath::Min(AnimationElapsed + FMath::Max(DeltaSeconds, 0.f), AnimationDuration);
	const float Alpha = AnimationElapsed / AnimationDuration;
	UE_MVVM_SET_PROPERTY_VALUE(DisplayHealthPercent, FMath::Lerp(AnimationStartPercent, HealthPercent, Alpha));
	if (AnimationElapsed >= AnimationDuration)
	{
		UE_MVVM_SET_PROPERTY_VALUE(DisplayHealthPercent, HealthPercent);
	}
}

void UASOverheadHealthBarViewModel::SetVisible(const bool bVisible)
{
	UE_MVVM_SET_PROPERTY_VALUE(bIsVisible, bVisible);
}

void UASOverheadHealthBarViewModel::SetPlayerName(const FText& Name)
{
	if (!PlayerName.EqualTo(Name))
	{
		UE_MVVM_SET_PROPERTY_VALUE(PlayerName, Name);
	}
}
