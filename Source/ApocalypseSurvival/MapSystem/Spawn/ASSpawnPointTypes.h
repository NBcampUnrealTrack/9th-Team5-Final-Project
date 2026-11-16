#pragma once

#include "CoreMinimal.h"
// FASMassMonsterHomeSettings가 이 헤더에 있다. Mass 쪽 타입 헤더로 옮기면 의존을 더 줄일 수 있다(팀원 협의 필요).
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "ASSpawnPointTypes.generated.h"

/** 구역 액터에 배치하는 스폰 지점 데이터. 캠프·밤 웨이브 규칙 타입은 ASSpawnTypes.h에 있다. */

/** 공통 상대 지점. 양수 CampId는 구역 안에서 고유하며 0은 일반 지점이다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneSpawnPointEntry
{
	GENERATED_BODY()

	/** 구역 액터 기준 상대 변환. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (MakeEditWidget))
	FTransform Transform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	int32 CampId = 0;
};

/** 구역 액터 기준 상자 스폰 지점. 같은 GroupId 지점 중에서 무작위로 골라 상자를 놓는다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneChestPointEntry
{
	GENERATED_BODY()

	/** 구역 액터 기준 상대 변환. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (MakeEditWidget))
	FTransform Transform = FTransform::Identity;

	/** 같은 GroupId의 ChestTable 행 중에서 선택한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 GroupId = 1;
};

/** 구역 안에서 공유하는 분산 배치와 낮 몬스터 귀환 설정. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneSpawnSettings
{
	GENERATED_BODY()

	FASZoneSpawnSettings();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "cm"))
	float ScatterRadius = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "cm"))
	float MinSpawnSpacing = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	FASMassMonsterHomeSettings Home;
};
