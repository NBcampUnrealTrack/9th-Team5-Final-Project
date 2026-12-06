#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "Items/Data/ASItemTypes.h"
#include "ASMapTypes.generated.h"

class APlayerState;

namespace ASMap
{
	constexpr int32 MinDangerLevel = 1;
	constexpr int32 MaxDangerLevel = 5;
}

/** 게임 하루의 낮/밤 구분. GameMode가 시계를 소유하고 맵은 반응만 한다. */
UENUM(BlueprintType)
enum class EASDayPhase : uint8
{
	Day,
	Night
};

/** GameMode가 결정해 맵 매니저에 전달하는 단계 정보. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASMapPhaseContext
{
	GENERATED_BODY()

	/** 1부터 시작하는 게임 날짜. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	int32 Day = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	EASDayPhase DayPhase = EASDayPhase::Day;

	/** 이번 단계의 고유 키. 중복 제거와 시드 생성에 사용한다. */
	FName GetPhaseKey() const;

	bool operator==(const FASMapPhaseContext& Other) const
	{
		return Day == Other.Day && DayPhase == Other.DayPhase;
	}

	bool operator!=(const FASMapPhaseContext& Other) const { return !(*this == Other); }
};

/** 단일 구역의 현재 공유 상태. UASMapStateComponent를 통해 복제된다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneRuntimeState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FName ZoneId;

	/** 구역 위험도 (1..5). */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	int32 DangerLevel = ASMap::MinDangerLevel;

	/** 다음 낮 시작에 위험도가 1 오를 구역. 밤 시작에 추첨한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	bool bDangerRisePending = false;

	/** 다음 낮 시작에 위험도가 1 내려갈 구역. 밤 시작에 추첨한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	bool bDangerDropPending = false;

	int32 GetPendingDangerDelta() const
	{
		return static_cast<int32>(bDangerRisePending) - static_cast<int32>(bDangerDropPending);
	}

	bool operator==(const FASZoneRuntimeState& Other) const
	{
		return ZoneId == Other.ZoneId
			&& DangerLevel == Other.DangerLevel
			&& bDangerRisePending == Other.bDangerRisePending
			&& bDangerDropPending == Other.bDangerDropPending;
	}

	bool operator!=(const FASZoneRuntimeState& Other) const { return !(*this == Other); }
};

/** 클라이언트가 맵 UI를 재구성하는 데 필요한 모든 정보. 단일 프로퍼티로 복제된다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASMapStateSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	TArray<FASZoneRuntimeState> Zones;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FASMapPhaseContext CurrentPhase;

	/** StartMap마다 증가하여 클라이언트가 새 매치를 식별할 수 있다. */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	int32 MatchId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	bool bMapReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	bool bMapRunning = false;

	const FASZoneRuntimeState* FindZone(FName ZoneId) const;

	bool operator==(const FASMapStateSnapshot& Other) const
	{
		return Zones == Other.Zones && CurrentPhase == Other.CurrentPhase && MatchId == Other.MatchId
			&& bMapReady == Other.bMapReady && bMapRunning == Other.bMapRunning;
	}

	bool operator!=(const FASMapStateSnapshot& Other) const { return !(*this == Other); }
};

/** 맵에 표시할 캠프 하나의 상태. 서버가 쓰고 클라이언트는 발견한 캠프만 그린다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASCampMarkerState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FName ZoneId;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	int32 CampId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FVector Location = FVector::ZeroVector;

	/** 전멸한 캠프가 다시 나올 예상 서버 시각(GameState 서버 월드 시간, 밤 대기 포함). 0이면 캠프가 살아 있다. */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	float RespawnServerTime = 0.0f;

	/** 밤에 플레이어 반경에 들어와 깨어나 추격 중인 캠프. 낮이 시작되면 꺼진다. */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	bool bAwakened = false;

	bool operator==(const FASCampMarkerState& Other) const
	{
		return ZoneId == Other.ZoneId && CampId == Other.CampId && Location == Other.Location
			&& RespawnServerTime == Other.RespawnServerTime && bAwakened == Other.bAwakened;
	}
};

/** 맵에 표시할 상자 하나. 서버가 쓰고 클라이언트는 발견한 상자만 그린다. 상자가 사라지면 목록에서도 빠진다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASLootChestMarkerState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	int32 ChestId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FVector_NetQuantize Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	bool bOpened = false;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	EASLootRarity Rarity = EASLootRarity::Uncommon;

	bool operator==(const FASLootChestMarkerState& Other) const
	{
		return ChestId == Other.ChestId && Location == Other.Location && bOpened == Other.bOpened
			&& Rarity == Other.Rarity;
	}
};

/** 죽은 플레이어의 사망 위치. 서버가 사망 태그를 보고 쓰며, 폰이 사라져도 지도 마커를 유지한다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASDeathMarkerState
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APlayerState> PlayerState;

	UPROPERTY()
	FVector_NetQuantize Location = FVector::ZeroVector;

	bool operator==(const FASDeathMarkerState& Other) const
	{
		return PlayerState == Other.PlayerState && Location == Other.Location;
	}
};

/** 구역별 이벤트 일정. 모든 시각은 GameState의 서버 월드 시간을 기준으로 한다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASZoneEventState
{
	GENERATED_BODY()

	UPROPERTY()
	FName EventId;

	UPROPERTY()
	FName ZoneId;

	UPROPERTY()
	double WarningStartServerTime = 0.0;

	UPROPERTY()
	double StartServerTime = 0.0;

	UPROPERTY()
	double EndServerTime = 0.0;

	bool operator==(const FASZoneEventState& Other) const
	{
		return EventId == Other.EventId && ZoneId == Other.ZoneId
			&& WarningStartServerTime == Other.WarningStartServerTime
			&& StartServerTime == Other.StartServerTime && EndServerTime == Other.EndServerTime;
	}
};

/** 구역에서 경고 또는 진행 중인 이벤트. */
struct FASZoneEventStatus
{
	FName EventId;
	FName ZoneId;
	bool bWarning = false;
	bool bActive = false;
	double SecondsLeft = 0.0;
	double StartServerTime = 0.0;
};

/** HUD 위젯을 위한 특정 위치의 간편 정보. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneHudInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	bool bInZone = false;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FName ZoneId;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	int32 DangerLevel = ASMap::MinDangerLevel;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FLinearColor DangerColor = FLinearColor::White;

	bool operator==(const FASZoneHudInfo& Other) const
	{
		return bInZone == Other.bInZone
			&& ZoneId == Other.ZoneId
			&& DangerLevel == Other.DangerLevel
			&& DisplayName.EqualTo(Other.DisplayName)
			&& DangerColor == Other.DangerColor;
	}

	bool operator!=(const FASZoneHudInfo& Other) const { return !(*this == Other); }
};
