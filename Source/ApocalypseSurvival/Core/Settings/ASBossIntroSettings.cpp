#include "Core/Settings/ASBossIntroSettings.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Particles/ParticleSystem.h"

UASBossIntroSettings::UASBossIntroSettings()
{
	// 기본값을 코드에 두어 DefaultGame.ini에 항목을 추가하지 않아도 동작한다. Project Settings에서 바꾸면 그때 ini에 기록된다.
	LandingEffect = TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/GroundAttacks/Fx/Earth/P_EarthGroundAttack.P_EarthGroundAttack")));
	LandingMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Animations/MT_AM_GiantIntro_Attack.MT_AM_GiantIntro_Attack")));

	// 거미 보스(임시): 거인과 같은 비행에 천장 내려찍기 착지 몽타주를 그대로 쓴다. 착지 몽타주의 최저점(착지 순간)은 약 0.067초.
	SpiderBossClass = TSoftClassPtr<AASMonsterCharacter>(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Spider/BP_BossSpider.BP_BossSpider_C")));
	SpiderProfile = GetDefaultProfile();
	SpiderProfile.LandingEffect = nullptr;
	SpiderProfile.IntroDuration = 4.0f;
	SpiderProfile.LandingMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Spider/Animations/AM_BossSpider_CeilingSlam_Landing.AM_BossSpider_CeilingSlam_Landing")));
	SpiderProfile.LandingMontageStartTime = 0.0f;
	SpiderProfile.LandingMontageImpactTime = 0.066667f;
	SpiderProfile.LandingMontagePlayRate = 1.0f;
	SpiderProfile.LandingMontageSlowdownTime = 0.0f;
	SpiderProfile.LandingMontageSlowRate = 1.0f;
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
	Profile.LandingEffect = LandingEffect;
	Profile.LandingEffectScale = LandingEffectScale;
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
	if (IsValid(Boss))
	{
		const UClass* SpiderClass = SpiderBossClass.LoadSynchronous();
		if (SpiderClass && Boss->IsA(SpiderClass)) return SpiderProfile;
	}
	// 날아와 착지하는 연출은 대검 거인(위상 컴포넌트를 가진 보스)에만 쓴다. 보스가 없으면 기본 프로필로 폴백한다.
	if (!IsValid(Boss) || Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>()) return GetDefaultProfile();
	return GetStationaryProfile();
}
