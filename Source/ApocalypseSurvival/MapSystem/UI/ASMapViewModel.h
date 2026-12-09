#pragma once

#include "CoreMinimal.h"
#include "Components/SlateWrapperTypes.h"
#include "InputCoreTypes.h"
#include "Items/Data/ASItemTypes.h"
#include "MVVMViewModelBase.h"
#include "ASMapViewModel.generated.h"

class UASMapStateComponent;
class UASZoneEffectDefinition;
class UTexture2D;

UENUM(BlueprintType)
enum class EASZoneEventPanelState : uint8
{
	Idle,
	Warning,
	Active
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEventPanelEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FText Description;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FText Status;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	EASZoneEventPanelState State = EASZoneEventPanelState::Idle;
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEventLegendEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FName EventId;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	TObjectPtr<UTexture2D> PatternTexture;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FLinearColor PatternColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FVector2D PatternScroll = FVector2D::ZeroVector;
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneEventMapEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FName ZoneId;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FName EventId;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	bool bActive = false;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	float RemainingRatio = 0.0f;
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASLootChestMapMarker
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	bool bOpened = false;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Map")
	EASLootRarity Rarity = EASLootRarity::Uncommon;

	bool operator==(const FASLootChestMapMarker& Other) const
	{
		return Location == Other.Location && bOpened == Other.bOpened && Rarity == Other.Rarity;
	}
};

/**
 * 전역 뷰모델 컬렉션에 "Map"으로 등록되는 로컬 맵 UI 상태.
 * 확장 맵의 Visibility를 GetExpandedMapVisibility에 바인딩한다.
 */
UCLASS(BlueprintType, DisplayName = "AS Map Viewmodel")
class APOCALYPSESURVIVAL_API UASMapViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	static const FName GlobalName;

	bool IsExpandedMapOpen() const { return bExpandedMapOpen; }
	void SetExpandedMapOpen(bool bOpen);

	UFUNCTION(BlueprintCallable, Category = "AS|Map")
	void ToggleExpandedMap() { SetExpandedMapOpen(!bExpandedMapOpen); }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "AS|Map")
	ESlateVisibility GetExpandedMapVisibility() const;

	// 확장 지도가 열려 있고 그려진 콘텐츠가 있을 때만 패널을 표시한다.
	UFUNCTION(BlueprintPure, FieldNotify, Category = "AS|Map")
	ESlateVisibility GetMapSidePanelVisibility() const;

	float GetExpandedMapContentWidth() const { return ExpandedMapContentWidth; }
	float GetExpandedMapContentHeight() const { return ExpandedMapContentHeight; }
	void SetExpandedMapContentSize(const FVector2D& InSize);

	const FText& GetToggleMapKeyText() const { return ToggleMapKeyText; }
	FKey GetToggleMapKey() const { return ToggleMapKey; }
	void SetToggleMapKey(const FKey& InKey);

	bool IsLocalJammed() const { return bLocalJammed; }
	void SetLocalJammed(bool bJammed);

	bool IsLocalJamWarning() const { return bLocalJamWarning; }
	void SetLocalJamWarning(bool bWarning);

	bool IsNightWaveActive() const { return bNightWaveActive; }
	int32 GetNightWaveSpawned() const { return NightWaveSpawned; }
	int32 GetNightWaveKilled() const { return NightWaveKilled; }
	int32 GetNightWaveCamp() const { return NightWaveCamp; }
	void SetNightWave(bool bActive, int32 Spawned, int32 Killed, int32 Camp);

	UFUNCTION(BlueprintPure, FieldNotify, Category = "AS|Map")
	ESlateVisibility GetNightWaveVisibility() const;

	UFUNCTION(BlueprintPure, FieldNotify, Category = "AS|Map")
	int32 GetNightWaveRemaining() const;

	int32 GetTeamRevivesRemaining() const { return TeamRevivesRemaining; }
	int32 GetDiscoveredCampCount() const { return DiscoveredCampCount; }
	int32 GetRespawningCampCount() const { return RespawningCampCount; }
	int32 GetKnownChestCount() const { return KnownChestCount; }
	const TArray<FASLootChestMapMarker>& GetLootChestMarkers() const { return LootChestMarkers; }
	void SetLootChestMarkers(TArray<FASLootChestMapMarker> InMarkers);
	void SetMapStatus(int32 TeamRevives, int32 DiscoveredCamps, int32 RespawningCamps, int32 KnownChests);

	static TArray<FASZoneEventLegendEntry> BuildZoneEventLegend(const UASZoneEffectDefinition* Effects);
	const TArray<FASZoneEventLegendEntry>& GetZoneEventLegend() const { return ZoneEventLegend; }
	void SetZoneEventLegend(TArray<FASZoneEventLegendEntry> InEntries);

	static TArray<FASZoneEventMapEntry> BuildZoneEventMapEntries(const UASMapStateComponent& MapState, double ServerTime);
	const TArray<FASZoneEventMapEntry>& GetZoneEventMapEntries() const { return ZoneEventMapEntries; }
	void SetZoneEventMapEntries(TArray<FASZoneEventMapEntry> InEntries);

	const FText& GetZoneEventTitle() const { return ZoneEventTitle; }
	const TArray<FASZoneEventPanelEntry>& GetZoneEvents() const { return ZoneEvents; }
	void SetZoneEvents(const FText& InTitle, TArray<FASZoneEventPanelEntry> InEvents);

	UFUNCTION(BlueprintPure, FieldNotify, Category = "AS|Map")
	ESlateVisibility GetZoneEventSectionVisibility() const;

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	TArray<FASLootChestMapMarker> LootChestMarkers;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	TArray<FASZoneEventMapEntry> ZoneEventMapEntries;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	TArray<FASZoneEventLegendEntry> ZoneEventLegend;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	FText ZoneEventTitle;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	TArray<FASZoneEventPanelEntry> ZoneEvents;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Getter = "IsExpandedMapOpen", Setter = "SetExpandedMapOpen", Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	bool bExpandedMapOpen = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	float ExpandedMapContentWidth = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	float ExpandedMapContentHeight = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	FText ToggleMapKeyText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	FKey ToggleMapKey;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter = "IsLocalJammed", Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	bool bLocalJammed = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter = "IsLocalJamWarning", Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	bool bLocalJamWarning = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter = "IsNightWaveActive", Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	bool bNightWaveActive = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	int32 NightWaveSpawned = 0;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	int32 NightWaveKilled = 0;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	int32 NightWaveCamp = 0;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	int32 TeamRevivesRemaining = 0;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	int32 DiscoveredCampCount = 0;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	int32 RespawningCampCount = 0;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	int32 KnownChestCount = 0;
};
