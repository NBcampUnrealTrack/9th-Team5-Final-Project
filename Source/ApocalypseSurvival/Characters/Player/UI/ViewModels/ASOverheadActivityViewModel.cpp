#include "Characters/Player/UI/ViewModels/ASOverheadActivityViewModel.h"

#include "Engine/Texture2D.h"

void UASOverheadActivityViewModel::SetActivity(const EASOverheadActivity NewActivity, UTexture2D* NewIcon, const float InFadeTime)
{
	const bool bHasActivity = NewActivity != EASOverheadActivity::None;
	FadeTime = FMath::Max(InFadeTime, 0.f);
	if (bHasActivity)
	{
		Activity = NewActivity;
		SetDisplayedActivity(NewActivity);
		UE_MVVM_SET_PROPERTY_VALUE(Icon, NewIcon);
		UE_MVVM_SET_PROPERTY_VALUE(bIsVisible, true);
	}
	else if (NewActivity == EASOverheadActivity::None && FadeTime > 0.f && IsValid(Icon))
	{
		Activity = EASOverheadActivity::None;
	}
	else
	{
		Activity = EASOverheadActivity::None;
		SetDisplayedActivity(EASOverheadActivity::None);
		UE_MVVM_SET_PROPERTY_VALUE(Icon, nullptr);
		UE_MVVM_SET_PROPERTY_VALUE(Alpha, 0.f);
		UE_MVVM_SET_PROPERTY_VALUE(bIsVisible, false);
	}
}

void UASOverheadActivityViewModel::SetDisplayedActivity(const EASOverheadActivity NewActivity)
{
	UE_MVVM_SET_PROPERTY_VALUE(DisplayedActivity, NewActivity);
	UE_MVVM_SET_PROPERTY_VALUE(bShowInventory, NewActivity == EASOverheadActivity::Inventory);
	UE_MVVM_SET_PROPERTY_VALUE(bShowCrafting, NewActivity == EASOverheadActivity::Crafting);
}

void UASOverheadActivityViewModel::AdvanceFade(const float DeltaSeconds)
{
	const float TargetAlpha = Activity == EASOverheadActivity::None ? 0.f : 1.f;
	const float NewAlpha = FadeTime <= 0.f ? TargetAlpha
		: FMath::FInterpConstantTo(Alpha, TargetAlpha, DeltaSeconds, 1.f / FadeTime);
	UE_MVVM_SET_PROPERTY_VALUE(Alpha, NewAlpha);
	if (TargetAlpha <= 0.f && NewAlpha <= 0.f)
	{
		SetDisplayedActivity(EASOverheadActivity::None);
		UE_MVVM_SET_PROPERTY_VALUE(bIsVisible, false);
	}
}
