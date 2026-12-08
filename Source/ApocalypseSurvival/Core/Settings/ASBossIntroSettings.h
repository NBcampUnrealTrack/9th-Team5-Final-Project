#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASBossIntroSettings.generated.h"

class AASMonsterCharacter;
class UAnimMontage;
class UParticleSystem;
class USoundBase;

/** One boss's locally presented introduction settings. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASBossIntroProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Timing", meta = (ClampMin = "1.0", Units = "s", ToolTip = "Total introduction time and server timeout. Keep this at least FlightDuration + RoarStartDelay + montage length / RoarPlayRate."))
	float IntroDuration = 5.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Flight", meta = (ClampMin = "0.1", Units = "s", ToolTip = "Time from departure to landing."))
	float FlightDuration = 1.4f;
	UPROPERTY(EditAnywhere, Config, Category = "Flight", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Height above the landing point at departure."))
	float FlightStartHeight = 3500.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Flight", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Horizontal distance from landing point to departure point."))
	float FlightStartDistance = 6000.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Flight", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Additional height at the flight arc peak."))
	float FlightArcHeight = 1500.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Flight", meta = (ClampMin = "-360.0", ClampMax = "360.0", Units = "deg", ToolTip = "Yaw offset from the direction opposite the boss forward vector."))
	float FlightApproachYawOffset = 0.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Flight", meta = (ToolTip = "Optional montage played during flight."))
	TSoftObjectPtr<UAnimMontage> FlightMontage;
	UPROPERTY(EditAnywhere, Config, Category = "Flight", meta = (ClampMin = "0.1", ToolTip = "Flight montage playback speed."))
	float FlightMontagePlayRate = 1.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ToolTip = "Optional montage played for landing."))
	TSoftObjectPtr<UAnimMontage> LandingMontage;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Montage position to hold before landing."))
	float LandingMontageStartTime = 0.5f;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Montage position that must coincide with touchdown."))
	float LandingMontageImpactTime = 0.666667f;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ClampMin = "-10.0", ToolTip = "Positive plays forward; negative plays in reverse."))
	float LandingMontagePlayRate = 1.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Montage position after which forward playback slows."))
	float LandingMontageSlowdownTime = 0.75f;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ClampMin = "0.1", ToolTip = "Speed multiplier after slowdown."))
	float LandingMontageSlowRate = 0.5f;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ToolTip = "Optional montage played as the landing clip blends out."))
	TSoftObjectPtr<UAnimMontage> SheatheMontage;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ClampMin = "0.1", ToolTip = "Sheathe montage playback speed."))
	float SheatheMontagePlayRate = 1.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Roar", meta = (ToolTip = "Optional follow-up montage after landing."))
	TSoftObjectPtr<UAnimMontage> RoarMontage;
	UPROPERTY(EditAnywhere, Config, Category = "Roar", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Delay after the preceding montage before the follow-up starts."))
	float RoarStartDelay = 0.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Roar", meta = (ClampMin = "0.1", ToolTip = "Follow-up montage playback speed."))
	float RoarPlayRate = 1.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Sound", meta = (ToolTip = "Optional follow-up sound."))
	TSoftObjectPtr<USoundBase> RoarSound;
	UPROPERTY(EditAnywhere, Config, Category = "Sound", meta = (ClampMin = "0.0", ClampMax = "2.0", ToolTip = "Follow-up sound volume."))
	float RoarSoundVolumeMultiplier = 1.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Sound", meta = (ToolTip = "Optional sound played at touchdown."))
	TSoftObjectPtr<USoundBase> LandingSound;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ToolTip = "Cascade effect spawned locally at touchdown. It keeps advancing while the world is paused. Empty disables it."))
	TSoftObjectPtr<UParticleSystem> LandingEffect;
	UPROPERTY(EditAnywhere, Config, Category = "Landing", meta = (ClampMin = "0.1", ToolTip = "Uniform scale of the landing effect."))
	float LandingEffectScale = 2.2f;
	UPROPERTY(EditAnywhere, Config, Category = "Shake", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Camera shake amplitude; zero disables shaking."))
	float CameraShakeAmplitude = 14.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Shake", meta = (ClampMin = "0.1", Units = "Hz", ToolTip = "Camera shake frequency."))
	float CameraShakeFrequency = 18.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Shake", meta = (ClampMin = "0.05", Units = "s", ToolTip = "Camera shake duration."))
	float CameraShakeDuration = 1.0f;
	UPROPERTY(EditAnywhere, Config, Category = "Roar", meta = (ToolTip = "Use the boss phase transition montage when RoarMontage is empty."))
	bool bFallbackToPhaseTransitionMontage = false;
};

/** Runtime tuning for the locally presented boss introduction. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Boss Intro"))
class APOCALYPSESURVIVAL_API UASBossIntroSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UASBossIntroSettings();
	FASBossIntroProfile GetDefaultProfile() const;
	FASBossIntroProfile GetStationaryProfile() const;
	FASBossIntroProfile ResolveProfile(const AASMonsterCharacter* Boss) const;

	UPROPERTY(Config, EditAnywhere, Category = "Spider", meta = (ToolTip = "Boss class that uses SpiderProfile. Empty or unloadable falls back to the stationary profile."))
	TSoftClassPtr<AASMonsterCharacter> SpiderBossClass;
	UPROPERTY(Config, EditAnywhere, Category = "Spider", meta = (ToolTip = "Introduction settings for the spider boss. Temporary: reuses the giant's flight with the ceiling-slam landing montage."))
	FASBossIntroProfile SpiderProfile;

	UPROPERTY(Config, EditAnywhere, Category = "Timing", meta = (ClampMin = "1.0", Units = "s", ToolTip = "Total introduction time and server timeout.")) float IntroDuration = 5.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Flight", meta = (ClampMin = "0.1", Units = "s", ToolTip = "Time from departure to landing.")) float FlightDuration = 1.4f;
	UPROPERTY(Config, EditAnywhere, Category = "Flight", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Height above the landing point.")) float FlightStartHeight = 3500.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Flight", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Horizontal departure distance.")) float FlightStartDistance = 6000.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Flight", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Additional flight arc height.")) float FlightArcHeight = 1500.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Flight", meta = (ClampMin = "-360.0", ClampMax = "360.0", Units = "deg", ToolTip = "Yaw offset from the direction opposite the boss forward vector.")) float FlightApproachYawOffset = 0.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Flight", meta = (ToolTip = "Optional flight montage.")) TSoftObjectPtr<UAnimMontage> FlightMontage;
	UPROPERTY(Config, EditAnywhere, Category = "Flight", meta = (ClampMin = "0.1", ToolTip = "Flight montage playback speed.")) float FlightMontagePlayRate = 1.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ToolTip = "Optional landing montage.")) TSoftObjectPtr<UAnimMontage> LandingMontage;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Montage time held before impact.")) float LandingMontageStartTime = 0.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Impact montage time.")) float LandingMontageImpactTime = 0.666667f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ClampMin = "-10.0", ToolTip = "Positive plays forward; negative plays in reverse.")) float LandingMontagePlayRate = 1.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Forward playback slowdown position.")) float LandingMontageSlowdownTime = 0.75f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ClampMin = "0.1", ToolTip = "Slowdown multiplier.")) float LandingMontageSlowRate = 0.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ToolTip = "Optional sheathe montage.")) TSoftObjectPtr<UAnimMontage> SheatheMontage;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ClampMin = "0.1", ToolTip = "Sheathe playback speed.")) float SheatheMontagePlayRate = 1.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Roar", meta = (ToolTip = "Optional follow-up montage.")) TSoftObjectPtr<UAnimMontage> RoarMontage;
	UPROPERTY(Config, EditAnywhere, Category = "Roar", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Follow-up montage delay.")) float RoarStartDelay = 0.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Roar", meta = (ClampMin = "0.1", ToolTip = "Follow-up montage playback speed.")) float RoarPlayRate = 1.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Sound", meta = (ToolTip = "Optional follow-up sound.")) TSoftObjectPtr<USoundBase> RoarSound;
	UPROPERTY(Config, EditAnywhere, Category = "Sound", meta = (ClampMin = "0.0", ClampMax = "2.0", ToolTip = "Follow-up sound volume.")) float RoarSoundVolumeMultiplier = 1.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Sound", meta = (ToolTip = "Optional landing sound.")) TSoftObjectPtr<USoundBase> LandingSound;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ToolTip = "Cascade effect spawned locally at touchdown; keeps advancing while the world is paused. Empty disables it.")) TSoftObjectPtr<UParticleSystem> LandingEffect;
	UPROPERTY(Config, EditAnywhere, Category = "Landing", meta = (ClampMin = "0.1", ToolTip = "Uniform scale of the landing effect.")) float LandingEffectScale = 2.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Shake", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "Camera shake amplitude.")) float CameraShakeAmplitude = 14.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Shake", meta = (ClampMin = "0.1", Units = "Hz", ToolTip = "Camera shake frequency.")) float CameraShakeFrequency = 18.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Shake", meta = (ClampMin = "0.05", Units = "s", ToolTip = "Camera shake duration.")) float CameraShakeDuration = 1.0f;
	UPROPERTY(Config, EditAnywhere, Category = "Roar", meta = (ToolTip = "Fallback to phase transition montage if no follow-up montage is set.")) bool bFallbackToPhaseTransitionMontage = false;
};
