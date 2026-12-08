#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASBossHitFeelSettings.generated.h"

class UAnimMontage;

/** A weighted additive montage that presents a boss hit on a selected body region. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASBossHitFlickerEntry
{
	GENERATED_BODY()

	/** Editor label used to distinguish body regions. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ToolTip = "Label for this hit montage, such as Head or UpperBody."))
	FName Label;

	/** Additive montage played when this entry is selected. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ToolTip = "Additive hit montage. Its slots and curves choose the affected bones."))
	TSoftObjectPtr<UAnimMontage> Montage;

	/** Relative chance to select this entry. Zero disables it. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ClampMin = "0.0", ToolTip = "Relative selection weight. Zero disables this entry."))
	float Weight = 1.0f;
};

/** Editor-tunable local hit presentation for monsters with boss stagger resistance. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Boss Hit Feel"))
class APOCALYPSESURVIVAL_API UASBossHitFeelSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Whether boss hit presentation is active. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (ToolTip = "Enables local boss hit presentation."))
	bool bEnabled = true;

	/** Damage below this amount does not trigger a presentation. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (ClampMin = "0.0", ToolTip = "Ignore health losses smaller than this amount."))
	float MinDamage = 1.0f;

	/** Minimum interval between accepted boss hit events. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Minimum interval between hit presentation triggers."))
	float MinTriggerInterval = 0.08f;

	/** Enables boss-only local time dilation on hit. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop", meta = (ToolTip = "Briefly slows only the boss actor when it takes damage."))
	bool bHitStopEnabled = true;

	/** Duration of one hit stop. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop", meta = (ClampMin = "0.0", ClampMax = "0.3", Units = "s", ToolTip = "Duration of the boss hit stop."))
	float HitStopDuration = 0.05f;

	/** Custom time dilation applied while the hit stop is active. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop", meta = (ClampMin = "0.01", ClampMax = "1.0", Units = "multiplier", ToolTip = "Boss CustomTimeDilation while hit stop is active."))
	float HitStopTimeDilation = 0.05f;

	/** Minimum interval between hit stops. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Minimum interval between hit stops."))
	float HitStopMinInterval = 0.5f;

	/** Maximum total time from the first hit stop when later hits extend it. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Maximum hit stop duration after extensions."))
	float HitStopMaxDuration = 0.1f;

	/** Enables local additive hit montages. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ToolTip = "Plays a weighted additive hit montage on the boss."))
	bool bFlickerEnabled = true;

	/** Weighted additive hit montages, commonly split between head and upper body. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ToolTip = "Weighted additive hit montages. Empty entries disable flicker playback."))
	TArray<FASBossHitFlickerEntry> FlickerEntries;

	/** Base montage playback rate. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ClampMin = "0.1", ClampMax = "4.0", Units = "multiplier", ToolTip = "Montage playback rate. Higher values make the reaction faster."))
	float FlickerPlayRate = 1.0f;

	/** Blend-in time for the hit montage. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Montage blend-in time."))
	float FlickerBlendInTime = 0.03f;

	/** Blend-out time for the hit montage. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Montage blend-out time."))
	float FlickerBlendOutTime = 0.1f;

	/** Minimum interval between flicker montage plays. */
	UPROPERTY(Config, EditAnywhere, Category = "Flicker", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Minimum interval between flicker montage plays."))
	float FlickerMinInterval = 0.15f;

	/** Playback rate scale while the monster attack tag is active. */
	UPROPERTY(Config, EditAnywhere, Category = "Attacking", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Scales hit stop duration during monster attacks. Zero skips hit stop."))
	float AttackingHitStopScale = 0.0f;

	/** Montage playback rate scale while the monster attack tag is active. */
	UPROPERTY(Config, EditAnywhere, Category = "Attacking", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Scales flicker playback rate during monster attacks. Zero skips flicker."))
	float AttackingFlickerScale = 0.5f;

	/** Applies the attacking scales when the super armor tag is active. */
	UPROPERTY(Config, EditAnywhere, Category = "Attacking", meta = (ToolTip = "Apply the attacking scales while the boss has State_SuperArmor."))
	bool bApplyDuringSuperArmor = true;

	/** Enables a damage flash that always plays together with a boss hit stop. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop Flash", meta = (ToolTip = "Flash the existing hit presentation when hit stop starts."))
	bool bHitStopFlashEnabled = true;

	/** Duration of the hit stop flash. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop Flash", meta = (ClampMin = "0.01", ClampMax = "1.0", Units = "s", ToolTip = "How long the hit stop flash remains visible."))
	float HitStopFlashDuration = 0.12f;

	/** Intensity multiplier for the hit stop flash. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop Flash", meta = (ClampMin = "0.0", ClampMax = "5.0", Units = "multiplier", ToolTip = "Scales the hit outline emissive strength."))
	float HitStopFlashIntensity = 1.5f;

	/** Intensity scale while attacking or in super armor. */
	UPROPERTY(Config, EditAnywhere, Category = "Hit Stop Flash", meta = (ClampMin = "0.0", ClampMax = "1.0", Units = "multiplier", ToolTip = "Scales the flash intensity during attacks or super armor. Zero skips the flash."))
	float AttackingFlashScale = 0.5f;

	/** Checks the minimum damage and general trigger interval. */
	bool ShouldTrigger(float Damage, double Now, double LastTriggerTime) const;

	/** Returns the hit stop duration, including the attacking scale. */
	float ResolveHitStopDuration(bool bAttackingOrSuperArmor) const;

	/** Returns the flicker playback rate, including the attacking scale. */
	float ResolveFlickerPlayRate(bool bAttackingOrSuperArmor) const;

	/** Returns the hit flash intensity, including the attacking scale. */
	float ResolveFlashIntensity(bool bAttackingOrSuperArmor) const;

	/** Selects a positive-weight entry using a normalized random value. */
	static int32 PickFlickerEntry(const TArray<FASBossHitFlickerEntry>& Entries, float Random01);
};
