#include "MapSystem/UI/ASRadiationGaugeViewModel.h"

#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"

const FName UASRadiationGaugeViewModel::GlobalName(TEXT("RadiationGauge"));

void UASRadiationGaugeViewModel::SetRadiation(float Value, bool bInDamaging)
{
	const float Clamped = FMath::Clamp(Value, 0.0f, UASRadiationAttributeSet::MaxRadiation);
	const float Rounded = FMath::RoundToFloat(Clamped * 10.0f) / 10.0f;
	const bool bRadiationChanged = Radiation != Rounded;
	const bool bDamagingChanged = bDamaging != bInDamaging;
	const float OldGaugeRange = GetGaugeRange();
	const ESlateVisibility OldVisibility = GetGaugeVisibility();
	const EASRadiationGaugeState OldState = GetGaugeState();
	const EASRadiationTrend OldTrend = Trend;

	// 알림 전에 이전 수치와 비교하고 모든 값을 갱신한다.
	if (Rounded == 0.0f)
	{
		Trend = EASRadiationTrend::Steady;
	}
	else if (bRadiationChanged)
	{
		Trend = Rounded > Radiation ? EASRadiationTrend::Rising : EASRadiationTrend::Falling;
	}
	Radiation = Rounded;
	bDamaging = bInDamaging;

	if (bRadiationChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Radiation);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetRadiationPercent);
		if (OldGaugeRange != GetGaugeRange())
		{
			UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetExposurePercent);
		}
	}
	if (bDamagingChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bDamaging);
	}
	if (OldState != GetGaugeState())
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetGaugeState);
	}
	if (OldTrend != Trend)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Trend);
	}
	if (OldVisibility != GetGaugeVisibility())
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetGaugeVisibility);
	}
}

float UASRadiationGaugeViewModel::GetRadiationPercent() const
{
	return Radiation / GetGaugeRange();
}

float UASRadiationGaugeViewModel::GetExposurePercent() const
{
	return UASRadiationAttributeSet::ExposureRadiation / GetGaugeRange();
}

float UASRadiationGaugeViewModel::GetGaugeRange() const
{
	return FMath::Clamp(Radiation + GaugeHeadroom, MinimumGaugeRange, UASRadiationAttributeSet::MaxRadiation);
}

ESlateVisibility UASRadiationGaugeViewModel::GetGaugeVisibility() const
{
	return Radiation > 0.0f || bDamaging ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}

EASRadiationGaugeState UASRadiationGaugeViewModel::GetGaugeState() const
{
	if (bDamaging)
	{
		return EASRadiationGaugeState::Damaging;
	}
	if (Radiation >= WarningRadiation && Trend == EASRadiationTrend::Rising)
	{
		return EASRadiationGaugeState::Warning;
	}
	return Radiation >= HighRadiation ? EASRadiationGaugeState::High : EASRadiationGaugeState::Normal;
}
