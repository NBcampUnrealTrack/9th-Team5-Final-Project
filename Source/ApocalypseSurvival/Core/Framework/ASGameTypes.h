#pragma once

#include "CoreMinimal.h"
#include "ASGameTypes.generated.h"

UENUM(BlueprintType)
enum class EGamePhase : uint8 { Ready, Day, Night, Victory, Defeat };

UENUM(BlueprintType)
enum class EASRunFailureReason : uint8 { None, BossTimeout, PartyWipe, DeathLimit };

USTRUCT(BlueprintType)
struct FWaveResult
{
	GENERATED_BODY()
	
	UPROPERTY(BlueprintReadOnly) int32 Day = 0;
	UPROPERTY(BlueprintReadOnly) int32 SpawnedCount = 0;
	UPROPERTY(BlueprintReadOnly) int32 KilledCount = 0;
	UPROPERTY(BlueprintReadOnly) bool bAllCleared = false;
};

/** 현재 일차의 낮밤 길이와 보스 밤 여부. 서버가 낮 시작 시 채우고 클라이언트 HUD가 읽는다. */
USTRUCT(BlueprintType)
struct FASDayNightCycleInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) float DayDuration = 0.f;
	UPROPERTY(BlueprintReadOnly) float NightDuration = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bBossNight = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPhaseChanged, EGamePhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWaveEnded, const FWaveResult&, Result);

// 밤 시작: 몬스터 AI가 구독해서 공격상태로 전환 (bBossNight면 보스 스폰용)
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnNightStarted, int32 /*Day*/, bool /*bBossNight*/);

// 밤 종료
DECLARE_MULTICAST_DELEGATE_OneParam(FOnNightEnded, int32 /*Day*/);
