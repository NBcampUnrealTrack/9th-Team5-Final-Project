#include "Characters/Player/ASOverheadHealthBarSettings.h"

#include "Core/Combat/ASElementTags.h"

UASOverheadHealthBarSettings::UASOverheadHealthBarSettings()
{
	WidgetClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Core/UI/World/WBP_OverheadHealthBar.WBP_OverheadHealthBar_C"));
	FASOverheadHealthStatusColor& BurnColor = StatusColors.AddDefaulted_GetRef();
	BurnColor.StatusTag = ASGameplayTags::Debuff_Element_Burn;
	BurnColor.Color = FLinearColor(1.f, 0.35f, 0.05f, 1.f);
	BurnColor.Priority = 10;
	FASOverheadHealthStatusColor& PoisonColor = StatusColors.AddDefaulted_GetRef();
	PoisonColor.StatusTag = ASGameplayTags::Debuff_Poison;
	PoisonColor.Color = FLinearColor(0.02f, 0.3f, 0.05f, 1.f);
	PoisonColor.Priority = 5;
}
