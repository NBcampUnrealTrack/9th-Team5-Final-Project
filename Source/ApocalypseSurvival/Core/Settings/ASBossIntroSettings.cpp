#include "Core/Settings/ASBossIntroSettings.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"

UASBossIntroSettings::UASBossIntroSettings()
{
	// 기본값을 코드에 두어 DefaultGame.ini에 항목을 추가하지 않아도 동작한다. Project Settings에서 바꾸면 그때 ini에 기록된다.
	LandingMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Animations/MT_AM_GiantIntro_Attack.MT_AM_GiantIntro_Attack")));
}

FASBossIntroProfile UASBossIntroSettings::GetDefaultProfile() const
{
	FASBossIntroProfile Profile;
	Profile.IntroDuration = IntroDuration;
	Profile.FlightDuration = FlightDuration;
	Profile.FlightStartHeight = FlightStartHeight;
	Profile.FlightStartDistance = FlightStartDistance;
	Profile.FlightArcHeight = FlightArcHeight;
	Profile.FlightApproachYawOffset = FlightApproachYawOffset;
	Profile.FlightMontage = FlightMontage;
	Profile.FlightMontagePlayRate = FlightMontagePlayRate;
	Profile.LandingMontage = LandingMontage;
	Profile.LandingMontageStartTime = LandingMontageStartTime;
	Profile.LandingMontageImpactTime = LandingMontageImpactTime;
	Profile.LandingMontagePlayRate = LandingMontagePlayRate;
	Profile.LandingMontageSlowdownTime = LandingMontageSlowdownTime;
	Profile.LandingMontageSlowRate = LandingMontageSlowRate;
	Profile.SheatheMontage = SheatheMontage;
	Profile.SheatheMontagePlayRate = SheatheMontagePlayRate;
	Profile.RoarMontage = RoarMontage;
	Profile.RoarStartDelay = RoarStartDelay;
	Profile.RoarPlayRate = RoarPlayRate;
	Profile.RoarSound = RoarSound;
	Profile.RoarSoundVolumeMultiplier = RoarSoundVolumeMultiplier;
	Profile.LandingSound = LandingSound;
	Profile.CameraShakeAmplitude = CameraShakeAmplitude;
	Profile.CameraShakeFrequency = CameraShakeFrequency;
	Profile.CameraShakeDuration = CameraShakeDuration;
	Profile.bFallbackToPhaseTransitionMontage = bFallbackToPhaseTransitionMontage;
	return Profile;
}

FASBossIntroProfile UASBossIntroSettings::GetStationaryProfile() const
{
	// 날아오는 연출이 없는 보스용: 제자리에 선 채 카메라만 보여 주고(기존 4.5초) 연출 몽타주·사운드·흔들림 없이 끝난다.
	FASBossIntroProfile Profile;
	Profile.IntroDuration = 4.5f;
	Profile.FlightDuration = 0.1f;
	Profile.FlightStartHeight = 0.0f;
	Profile.FlightStartDistance = 0.0f;
	Profile.FlightArcHeight = 0.0f;
	Profile.LandingMontageStartTime = 0.0f;
	Profile.LandingMontageImpactTime = 0.0f;
	Profile.LandingMontageSlowdownTime = 0.0f;
	Profile.LandingMontageSlowRate = 1.0f;
	Profile.CameraShakeAmplitude = 0.0f;
	return Profile;
}

FASBossIntroProfile UASBossIntroSettings::ResolveProfile(const AASMonsterCharacter* Boss) const
{
	// 날아와 착지하는 연출은 대검 거인(위상 컴포넌트를 가진 보스)에만 쓴다. 보스가 없으면 기본 프로필로 폴백한다.
	if (!IsValid(Boss) || Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>()) return GetDefaultProfile();
	return GetStationaryProfile();
}
