#pragma once

#include "CoreMinimal.h"
#include "Core/Framework/ASGameTypes.h"
#include "Engine/DataAsset.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "NativeGameplayTags.h"
#include "ASZoneEffectDefinition.generated.h"

class AASZoneStrikeMarker;
class APawn;
class UGameplayEffect;
class UNiagaraSystem;
class USoundBase;
class UTexture2D;

namespace ASZoneEffectTags
{
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RadiationGainTag);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RadiationDamageTag);
}

/** 구역 효과를 적용할 대상. */
UENUM(BlueprintType)
enum class EASZoneEffectTarget : uint8
{
	All,      // 모든 대상
	Players,  // 플레이어
	Monsters  // 몬스터
};

/** 구역 효과가 적용되는 게임 단계. */
UENUM(BlueprintType)
enum class EASZoneEffectPhase : uint8
{
	Any,
	Day,
	Night
};

/** 서버와 HUD가 구역 효과를 판정할 때 사용하는 게임 단계와 진행 중인 구역 이벤트. */
struct FASZoneEffectContext
{
	EGamePhase Phase = EGamePhase::Ready;
	TArray<FName, TInlineAllocator<2>> ActiveEvents;
};

static_assert(ASMap::MaxDangerLevel == 5 && ASMap::MinDangerLevel == 1,
	"Zone effect level columns must match the danger level range.");

/** 같은 (ZoneId, Target, Effect)의 행을 모아 하나의 GE로 적용한다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEffectRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 레벨의 AASMapZone::ZoneId. 비어 있으면(None) 모든 구역에 적용하는 기본 행이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	FName ZoneId;

	/** 정확한 대상 행이 없으면 All 행을 대체 규칙으로 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	EASZoneEffectTarget Target = EASZoneEffectTarget::All;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	TSubclassOf<UGameplayEffect> Effect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	EASZoneEffectPhase Phase = EASZoneEffectPhase::Any;

	/** 지정한 이벤트가 현재 구역에서 진행 중일 때만 적용한다. None이면 이벤트 조건이 없다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	FName RequiredEvent;

	/** SetByCaller 태그. 그룹의 유일한 행이면 비워서 수치 없이 GE만 적용할 수 있다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect", meta = (Categories = "Data"))
	FGameplayTag DataTag;

	/** 위험도 1의 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	float Level1 = 1.0f;

	/** 위험도 2의 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	float Level2 = 1.0f;

	/** 위험도 3의 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	float Level3 = 1.0f;

	/** 위험도 4의 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	float Level4 = 1.0f;

	/** 위험도 5의 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	float Level5 = 1.0f;

	/** 범위를 벗어나거나 유한하지 않은 값이면 false를 반환한다. */
	bool GetValueForLevel(int32 DangerLevel, float& OutValue) const;

	bool MatchesConditions(const FASZoneEffectContext& Context) const;
};

using FASZoneEffectGroup = TArray<const FASZoneEffectRow*>;

/** 구역 이벤트가 예고하고 적용할 낙뢰를 설정한다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneStrikeSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	bool bEnabled = false;

	/** 위험도 1의 표식 간격. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (Units = "s"))
	float MarkIntervalSeconds = 3.0f;

	/** 위험도가 한 단계 오를 때 줄어드는 표식 간격. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (Units = "s", ClampMin = "0"))
	float MarkIntervalStepSeconds = 0.0f;

	/** 위험도에 따라 줄어드는 표식 간격의 하한. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (Units = "s"))
	float MinMarkIntervalSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (Units = "s"))
	float StrikeDelaySeconds = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (Units = "cm"))
	float StrikeRadius = 175.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (ClampMin = "0"))
	float Level1 = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (ClampMin = "0"))
	float Level2 = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (ClampMin = "0"))
	float Level3 = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (ClampMin = "0"))
	float Level4 = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (ClampMin = "0"))
	float Level5 = 18.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	TSubclassOf<UGameplayEffect> DamageEffect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	TSubclassOf<AASZoneStrikeMarker> MarkerClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	TSoftObjectPtr<UNiagaraSystem> StrikeVFX;

	/** 낙뢰가 떨어질 때 각 클라이언트가 하나를 골라 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	TArray<TSoftObjectPtr<USoundBase>> StrikeSounds;

	/** StrikeSounds와 같은 순서의 재생 시작 위치. 천천히 커지는 앞부분을 건너뛴다. 없는 항목은 처음부터 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	TArray<float> StrikeSoundStartSeconds;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (ClampMin = "0", ClampMax = "1"))
	float StrikeVolume = 0.8f;

	/** 낙뢰 피해를 받은 플레이어의 위치에서 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	TSoftObjectPtr<USoundBase> PlayerHitSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike", meta = (ClampMin = "0", ClampMax = "1"))
	float PlayerHitVolume = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	float StrikeVFXScale = 1.0f;

	float GetMarkIntervalForLevel(int32 DangerLevel) const;
	float GetDamageForLevel(int32 DangerLevel) const;
};

/** 로컬 시점이 구역 안에 있을 때 재생하는 구역 이벤트 사운드. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEventAudioSettings
{
	GENERATED_BODY()

	/** 반복 재생으로 설정한 사운드. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio")
	TSoftObjectPtr<USoundBase> AmbientLoop;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio", meta = (ClampMin = "0", ClampMax = "1"))
	float AmbientVolume = 0.3f;

	/** 같은 이벤트에서 AmbientLoop와 함께 재생할 수 있는 반복 사운드. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio")
	TSoftObjectPtr<USoundBase> ExtraAmbientLoop;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio", meta = (ClampMin = "0", ClampMax = "1"))
	float ExtraAmbientVolume = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio")
	TSoftObjectPtr<USoundBase> StartSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio", meta = (ClampMin = "0", ClampMax = "1"))
	float StartVolume = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio")
	TSoftObjectPtr<USoundBase> WarningSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio", meta = (ClampMin = "0", ClampMax = "1"))
	float WarningVolume = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio", meta = (ClampMin = "0", Units = "s"))
	float FadeInSeconds = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio", meta = (ClampMin = "0", Units = "s"))
	float FadeOutSeconds = 2.5f;
};

/** 바람이 있는 이벤트에서 화면 먼지와 기본 루프음이 함께 사용하는 설정. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEventWindSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind")
	bool bEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0.01", EditCondition = "bEnabled"))
	float MinSpeed = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0.01", EditCondition = "bEnabled"))
	float MaxSpeed = 1.8f;

	/** 풍속이 바뀌는 시점 사이의 간격. 방향은 시작 때 정한 값으로 고정된다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0.1", Units = "s", EditCondition = "bEnabled"))
	float MinGustIntervalSeconds = 6.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0.1", Units = "s", EditCondition = "bEnabled"))
	float MaxGustIntervalSeconds = 10.0f;

	/** 새 풍속으로 바뀌는 데 걸리는 시간. MinGustIntervalSeconds보다 길 수 없다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0.01", Units = "s", EditCondition = "bEnabled"))
	float MinGustChangeSeconds = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0.01", Units = "s", EditCondition = "bEnabled"))
	float MaxGustChangeSeconds = 1.5f;

	/** 최저풍속에서 Audio.AmbientVolume에 곱하는 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0", EditCondition = "bEnabled"))
	float MinSpeedAmbientVolumeScale = 0.8f;

	/** 최고풍속에서 Audio.AmbientVolume에 곱하는 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind", meta = (ClampMin = "0", EditCondition = "bEnabled"))
	float MaxSpeedAmbientVolumeScale = 1.2f;

	bool IsValid() const;
};

/** 구역 이벤트의 예약 시간과 안개·화면·사운드 설정. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEventSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event")
	FName EventId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event")
	FText Description;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event")
	TArray<FName> ZoneIds;

	/** 사용하지 않음. 구역 이벤트는 단계마다 한 번 예약한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event", meta = (Units = "s"))
	float MinIntervalSeconds = 90.0f;

	/** 사용하지 않음. 구역 이벤트는 단계마다 한 번 예약한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event", meta = (Units = "s"))
	float MaxIntervalSeconds = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event", meta = (Units = "s"))
	float DurationSeconds = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event", meta = (Units = "s"))
	float WarningSeconds = 5.0f;

	/** 흰색과 알파로 만든 지도 무늬. 비워 두면 단색으로 채운다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Map")
	TObjectPtr<UTexture2D> MapPatternTexture;

	/** 무늬 색과 불투명도. 알파가 0이면 지도에 표시하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Map")
	FLinearColor MapPatternColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.5f);

	/** 지도 UV 방향으로 초당 이동하는 타일 수. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Map")
	FVector2D MapPatternScroll = FVector2D::ZeroVector;

	/** 지도 무늬가 주기적으로 커지고 작아지는 정도. 0이면 크기가 고정된다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Map", meta = (ClampMin = "0", ClampMax = "0.35"))
	float MapPatternPulseAmplitude = 0.0f;

	/** 지도 무늬의 일부가 서로 다른 시점에 어두워지는 정도. 0이면 깜빡임이 없다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Map", meta = (ClampMin = "0", ClampMax = "1"))
	float MapPatternFlickerAmount = 0.0f;

	/** 무늬 한 장이 덮는 월드 길이. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Map", meta = (ClampMin = "100", Units = "cm"))
	float MapPatternTileSize = 3000.0f;

	/** 진행 중 안개 강도. 경고 중에는 절반만 적용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Fog", meta = (ClampMin = "0", ClampMax = "1"))
	float FogAlpha = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Fog")
	FLinearColor FogColor = FLinearColor(0.42f, 0.27f, 0.12f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Fog", meta = (ClampMin = "0", ClampMax = "1"))
	float FogHaze = 0.18f;

	/** 진행 중 화면 전체를 어둡게 하는 정도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen", meta = (ClampMin = "0", ClampMax = "1"))
	float ScreenDarkness = 0.0f;

	/** 시야 중심에서 가장자리로 갈수록 더 어둡게 하는 정도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen", meta = (ClampMin = "0", ClampMax = "1"))
	float ScreenVignette = 0.0f;

	/** 밤에 화면 어둡기·비네트·먼지에 곱하는 배율. 밤 화면은 이미 어두우므로 1보다 작게 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen", meta = (ClampMin = "0", ClampMax = "1"))
	float ScreenNightScale = 1.0f;

	/** 진행 중 화면에 내리는 빗줄기 세기. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen", meta = (ClampMin = "0", ClampMax = "1"))
	float ScreenRain = 0.0f;

	/** 진행 중 화면에 날리는 모래 먼지 세기. 밤에는 ScreenNightScale을 곱한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen", meta = (ClampMin = "0", ClampMax = "1"))
	float ScreenDust = 0.0f;

	/** 화면에 넣는 전파 잡음(주사선·지지직) 세기. 전파 방해를 받는 동안 보이고, bScreenFlicker면 경고 중에도 깜빡여 미리 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen", meta = (ClampMin = "0", ClampMax = "1"))
	float ScreenGlitch = 0.0f;

	/** 전파 방해 이벤트. 경고 중 지도 잡음 미리보기와 화면 전파 잡음을 이 이벤트로 판단한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen")
	bool bJamsSignal = false;

	/** 경고 중 깜빡이고, 시작·종료 때 전등이 깜빡이듯 전환한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Screen")
	bool bScreenFlicker = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Strike")
	FASZoneStrikeSettings Strike;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Audio")
	FASZoneEventAudioSettings Audio;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Event|Wind")
	FASZoneEventWindSettings Wind;
};

/** 방사능 감소율과 피폭 피해 설정. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneRadiationSettings
{
	GENERATED_BODY()

	/** 방사능을 받지 않을 때 초당 줄어드는 양. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Radiation", meta = (ClampMin = "0"))
	float DecayPerSecond = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Radiation")
	TSubclassOf<UGameplayEffect> DamageEffect;

	/** 피폭 시 매초 피해 = DamagePerTick x max(1, 방사능/100) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Radiation", meta = (ClampMin = "0"))
	float DamagePerTick = 3.0f;

	float GetDamagePerTick(float Radiation) const;
};

/** 구역 효과 HUD에 수치 태그를 보여 주는 방법. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEffectDisplay
{
	GENERATED_BODY()

	/** 예: "이동 속도". 비우면 태그의 마지막 이름을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	FText Label;

	/** 퍼센트 표시에서 참이면 더하는 수치(0.03 → 3%), 거짓이면 배율(0.9 → -10%)이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	bool bAdditive = false;

	/** 참이면 부호를 뒤집어 보여 준다. 예: 피해 감소 0.03을 "받는 피해 -3%"로. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	bool bInvertSign = false;

	/** 표시 수치가 클수록 플레이어에게 이로운지. 색을 정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	bool bHigherIsBetter = true;

	/** 원래 값을 합산해 소수점 한 자리까지 표시한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	bool bFlat = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone Effect")
	FText Suffix;
};

/** HUD에 그릴 구역 효과 한 줄. */
struct FASZoneEffectDisplayLine
{
	FGameplayTag DataTag;
	FText Text;
	/** 반올림한 백분율 또는 원래 단위의 합계. */
	double DisplayValue = 0.0;
	bool bBeneficial = false;
};

/** 서버가 구역 안의 ASC에 적용할 대상별 위험도 효과와 구역별 추가 효과 설정. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASZoneEffectDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UASZoneEffectDefinition();

	/**
	 * (ZoneId, Target, Effect)별로 같은 GE에 태그별 수치를 설정한다. 정확한 대상 행이 없으면 All을 사용한다.
	 * 기본(None) 그룹과 현재 구역 그룹을 현재 위험도로 함께 적용한다. 빈 테이블은 효과를 적용하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneEffectRow"))
	TObjectPtr<UDataTable> ZoneEffectTable;

	/** 하나라도 보유하면 기존 구역 효과를 제거하고 새 효과를 적용하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules")
	FGameplayTagContainer BlockedTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules", meta = (ClampMin = "0.05", Units = "s"))
	float UpdateInterval = 0.25f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules")
	TArray<FASZoneEventSettings> Events;

	/** 사용하지 않음. 구역 이벤트는 단계마다 한 번 예약한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules", meta = (ClampMin = "0", Units = "s"))
	float ZoneEventGapSeconds = 30.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules")
	FASZoneRadiationSettings Radiation;

	/** 구역 효과 HUD가 수치 태그를 보여 주는 방법. 설정에 없는 태그는 마지막 이름과 배율로 보여 준다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Display", meta = (Categories = "Data"))
	TMap<FGameplayTag, FASZoneEffectDisplay> Displays;

	const FASZoneEventSettings* FindEvent(FName EventId) const;

	/** 정확한 대상 행이 있으면 그 행만, 없으면 All 행을 GE별로 모은다. 기본 그룹의 ZoneId는 None이다. */
	bool FindRows(FName ZoneId, EASZoneEffectTarget Target, TArray<FASZoneEffectGroup>& OutGroups) const;

	/** 현재 단계와 구역 이벤트에 맞는 기본·구역 효과를 태그별로 합산한다. */
	void BuildDisplayLines(FName ZoneId, int32 DangerLevel, EASZoneEffectTarget Target,
		const FASZoneEffectContext& Context, TArray<FASZoneEffectDisplayLine>& OutLines) const;

	/** 플레이어/몬스터 외의 팀은 All 그룹만 사용한다. */
	static EASZoneEffectTarget GetTargetForTeam(uint8 TeamId);
	static EASZoneEffectTarget GetTargetForPawn(const APawn* Pawn);

	bool UsesRadiation() const;

	bool ValidateDefinition(TArray<FString>& OutErrors, bool bIncludePresentation = true) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
