#include "MapSystem/Zone/Effects/ASZoneEventWind.h"

#include "MapSystem/Zone/ASMapTypes.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "Math/RandomStream.h"
#include "Misc/Crc.h"

namespace
{
	uint32 HashNameText(FName Name)
	{
		TCHAR NameText[FName::StringBufferSize];
		Name.ToString(NameText);
		return FCrc::StrCrc32(FCString::Strupr(NameText));
	}

	int32 GetWindSeed(const FASZoneEventStatus& Event)
	{
		return static_cast<int32>(HashCombine(HashNameText(Event.EventId),
			HashCombine(HashNameText(Event.ZoneId), GetTypeHash(Event.StartServerTime))));
	}
}

ASZoneEventWind::FSample ASZoneEventWind::Sample(
	const FASZoneEventWindSettings& Settings, const FASZoneEventStatus& Event, double ServerTime)
{
	const double Elapsed = FMath::Max(0.0, ServerTime - Event.StartServerTime);
	if (!Settings.bEnabled || !Settings.IsValid() || !FMath::IsFinite(Elapsed))
	{
		return {};
	}

	// 방향은 이벤트마다 시작 때 한 번 정하고 끝까지 유지한다. 늦게 본 클라이언트도 같은 값을 얻는다.
	const FRandomStream Random(GetWindSeed(Event));
	const float Angle = Random.FRandRange(0.0f, 360.0f);
	// 풍속은 구간마다 느린 쪽(아래 절반)과 빠른 쪽(위 절반)을 번갈아 무작위로 고르고,
	// 구간 시작에서 ChangeSeconds 동안 바뀐 뒤 다음 구간까지 유지한다.
	const float MidSpeed = 0.5f * (Settings.MinSpeed + Settings.MaxSpeed);
	bool bFast = false;
	float FromSpeed = Random.FRandRange(Settings.MinSpeed, MidSpeed);
	float ToSpeed = FromSpeed;
	double ChangeSeconds = 0.0;
	double SegmentStart = 0.0;
	double SegmentEnd = Random.FRandRange(Settings.MinGustIntervalSeconds, Settings.MaxGustIntervalSeconds);
	while (Elapsed >= SegmentEnd)
	{
		bFast = !bFast;
		FromSpeed = ToSpeed;
		ToSpeed = bFast ? Random.FRandRange(MidSpeed, Settings.MaxSpeed) : Random.FRandRange(Settings.MinSpeed, MidSpeed);
		ChangeSeconds = Random.FRandRange(Settings.MinGustChangeSeconds, Settings.MaxGustChangeSeconds);
		SegmentStart = SegmentEnd;
		SegmentEnd += Random.FRandRange(Settings.MinGustIntervalSeconds, Settings.MaxGustIntervalSeconds);
	}

	const float ChangeAlpha = ChangeSeconds > 0.0
		? static_cast<float>(FMath::SmoothStep(0.0, ChangeSeconds, Elapsed - SegmentStart)) : 1.0f;
	const float Speed = FMath::Lerp(FromSpeed, ToSpeed, ChangeAlpha);
	const float SpeedAlpha = Settings.MinSpeed < Settings.MaxSpeed
		? (Speed - Settings.MinSpeed) / (Settings.MaxSpeed - Settings.MinSpeed) : 0.0f;
	return {
		Angle,
		Speed,
		FMath::Lerp(Settings.MinSpeedAmbientVolumeScale, Settings.MaxSpeedAmbientVolumeScale, SpeedAlpha)
	};
}

ASZoneEventWind::FSample ASZoneEventWind::SampleLegacyDust(
	const FASZoneEventStatus& Event, double LocalRealTime)
{
	const FRandomStream Random(GetWindSeed(Event));
	const float BaseAngle = static_cast<float>(Random.FRandRange(0.0, UE_DOUBLE_TWO_PI));
	const float SpeedNoise = FMath::PerlinNoise1D(static_cast<float>(LocalRealTime * 0.15f));
	return {
		FMath::RadiansToDegrees(BaseAngle),
		FMath::Lerp(0.78f, 0.936f, FMath::Clamp(0.5f + 0.5f * SpeedNoise, 0.0f, 1.0f)),
		1.0f
	};
}
