#include "MapSystem/UI/ASRadiationGaugeViewModel.h"

#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"

const FName UASRadiationGaugeViewModel::GlobalName(TEXT("RadiationGauge"));

void UASRadiationGaugeViewModel::SetRadiation(float Value, bool bInDamaging)
{
	const float Clamped = FMath::Clamp(Value, 0.0f, UASRadiationAttributeSet::MaxRadiation);
	const float Rounded = FMath::RoundToFloat(Clamped * 10.0f) / 10.0f;
	const bool bRadiationChanged = Radiation != Rounded;
	const bool bDamagingChanged = bDamaging != bInDamaging;
	const ESlateVisibility OldVisibility = GetGaugeVisibility();

	// 알림에서 두 값이 모두 최신 상태로 읽히도록 먼저 갱신한다.
	Radiation = Rounded;
	bDamaging = bInDamaging;

	if (bRadiationChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Radiation);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetRadiationPercent);
	}
	if (bDamagingChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bDamaging);
	}
	if (OldVisibility != GetGaugeVisibility())
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetGaugeVisibility);
	}
}

float UASRadiationGaugeViewModel::GetRadiationPercent() const
{
	return Radiation / UASRadiationAttributeSet::MaxRadiation;
}

ESlateVisibility UASRadiationGaugeViewModel::GetGaugeVisibility() const
{
	return Radiation > 0.0f || bDamaging ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}
