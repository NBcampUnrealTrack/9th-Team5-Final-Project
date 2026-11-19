#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "ASSkillUpgradeTypes.generated.h"

class UTexture2D;
class UASSkillData;

//수치 강화 계산 방식 (같은 칸에 여러 개면 Add를 전부 더한 뒤 Multiply를 전부 곱함)
UENUM(BlueprintType)
enum class EASStatModOp : uint8
{
	//기본값 + Value
	Add,
	//기본값 × Value (0.8 = 20% 감소)
	Multiply
};

/*
 * 수치 강화 하나
 * StatName = FASSkillStatsRow 칸 이름 (BaseDamage, Cooldown, PierceCount ...) 이면 DT 수치에 자동 적용
 * 그 외 이름 (SpreadCount 등 스킬 전용 값) 은 스킬 코드가 GetUpgradedValue 로 직접 읽음
 */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASSkillStatModifier
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrade")
	FName StatName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrade")
	EASStatModOp Op = EASStatModOp::Add;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrade")
	float Value = 0.0f;
};

/*
 * DT_SkillUpgrades_* 한 행 = 강화 선택지 하나 (카드 한 장)
 * 수치 강화는 StatModifiers, 동작이 바뀌는 강화는 UpgradeTag (스킬 코드가 HasSkillUpgrade 로 분기)
 */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASSkillUpgradeRow : public FTableRowBase
{
	GENERATED_BODY()

	//카드 제목
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Display")
	FText DisplayName;

	//카드 설명
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Display", meta = (MultiLine = true))
	FText Description;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Display")
	TObjectPtr<UTexture2D> Icon;

	//수치 강화 (비워도 됨)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrade")
	TArray<FASSkillStatModifier> StatModifiers;

	//동작 강화 태그 (비워도 됨). 고르면 ASC에 붙음
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrade", meta = (Categories = "Upgrade"))
	FGameplayTag UpgradeTag;
};

/*
 * 아직 고르지 않은 강화 단계 하나 (UI 카드 묶음)
 * OptionIndices = SkillData->UpgradeOptions 의 번호
 */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASSkillUpgradeChoice
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	int32 TierIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	FGameplayTag SkillSlotTag;

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	TObjectPtr<UASSkillData> SkillData;

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	TArray<int32> OptionIndices;
};

//고른 강화 기록 하나 (장부)
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASChosenSkillUpgrade
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	int32 TierIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	FGameplayTag SkillSlotTag;

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	TObjectPtr<UASSkillData> SkillData;

	//SkillData->UpgradeOptions 의 번호
	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	int32 OptionIndex = INDEX_NONE;
};
