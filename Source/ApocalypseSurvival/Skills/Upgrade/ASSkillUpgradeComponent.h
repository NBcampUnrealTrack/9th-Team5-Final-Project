#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Skills/Data/ASSkillUpgradeTypes.h"
#include "ASSkillUpgradeComponent.generated.h"

class UAbilitySystemComponent;
class UASProgressionComponent;
class UASSkillData;
struct FASSkillStatsRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASOnSkillUpgradeChoicesChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FASOnSkillUpgradeChosen, FGameplayTag, SkillSlotTag, const FASSkillUpgradeRow&, Upgrade);

/*
 * 스킬 강화 (히오스식). PlayerState에 붙어서 리스폰해도 유지된다.
 *
 * 1. Progression 이 강화 단계를 열면 (서버) 슬롯 태그로 스킬을 찾고, 그 스킬 DA 의 UpgradeOptions 에서 선택지를 뽑아 PendingChoices 에 넣는다.
 * 2. UI (UASSkillUpgradeViewModel) 는 OnChoicesChanged 를 듣고 GetCurrentChoice 로 카드를 그린 뒤 ChooseUpgrade 를 부른다.
 *    화면 열기/닫기는 UASSkillUpgradeUISubsystem 이 UI 매니저로 처리한다. 이 컴포넌트는 UI 를 모른다.
 * 3. 서버가 검증하고 ChosenUpgrades (장부) 에 기록, UpgradeTag 를 ASC 에 붙인다.
 * 4. 스킬은 FindSkillStats 에서 DT 원본을 복사한 뒤 ApplyStatModifiers 로 장부 수치를 더한다. (DA/DT 원본은 절대 수정하지 않음)
 *
 * 장부가 클라이언트에도 복제되므로 클라이언트 예측(쿨타임·코스트 확인)도 같은 값을 쓴다.
 */
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASSkillUpgradeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASSkillUpgradeComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---------- UI ----------

	//고를 선택지가 남아 있는가
	UFUNCTION(BlueprintPure, Category = "SkillUpgrade")
	bool HasPendingChoice() const { return PendingChoices.Num() > 0; }

	//밀려 있는 단계 수 (연속 레벨업 시 2 이상)
	UFUNCTION(BlueprintPure, Category = "SkillUpgrade")
	int32 GetPendingChoiceCount() const { return PendingChoices.Num(); }

	//지금 고를 단계와 카드 내용 (없으면 false). OutRows 번호 = ChooseUpgrade 에 넘길 번호
	UFUNCTION(BlueprintPure, Category = "SkillUpgrade")
	bool GetCurrentChoice(FASSkillUpgradeChoice& OutChoice, TArray<FASSkillUpgradeRow>& OutRows) const;

	//카드 선택 (클라이언트·호스트 어디서나 호출 가능, 서버로 전달됨)
	UFUNCTION(BlueprintCallable, Category = "SkillUpgrade")
	void ChooseUpgrade(int32 ChoiceIndex);

	//고른 기록 전체
	UFUNCTION(BlueprintPure, Category = "SkillUpgrade")
	TArray<FASChosenSkillUpgrade> GetChosenUpgrades() const { return ChosenUpgrades; }

	// ---------- 스킬에서 사용 ----------

	//이 스킬에 고른 강화가 하나라도 있는가
	bool HasUpgradesFor(const UASSkillData* SkillData) const;

	//DT 행 복사본에 수치 강화를 적용 (FASSkillStatsRow 에 있는 칸만). 하나라도 바뀌면 true
	bool ApplyStatModifiers(const UASSkillData* SkillData, FASSkillStatsRow& InOutStats) const;

	//UI 미리보기. OutBefore = 지금 수치, OutAfter = ExtraUpgrade 까지 고른 뒤 수치 (DT 행이 없으면 false)
	bool PreviewStatModifiers(const UASSkillData* SkillData, const FASSkillUpgradeRow& ExtraUpgrade,
		FASSkillStatsRow& OutBefore, FASSkillStatsRow& OutAfter) const;

	//UI 미리보기. 이 슬롯 스킬의 지금 공격력과 모듈 보너스 비율 (BaseDamage 에 곱해짐). 스킬이나 공격력 속성을 못 찾으면 false
	bool GetDamageContext(const FGameplayTag& SlotTag, float& OutAttackPower) const;

	//DT 에 없는 스킬 전용 값에 강화 적용 (강화가 없으면 BaseValue 그대로)
	UFUNCTION(BlueprintPure, Category = "SkillUpgrade")
	float GetModifiedValue(const UASSkillData* SkillData, FName StatName, float BaseValue) const;

	//이 강화 태그를 골랐는가
	UFUNCTION(BlueprintPure, Category = "SkillUpgrade")
	bool HasUpgradeTag(FGameplayTag UpgradeTag) const;

	// ---------- 기타 ----------

	//서버 전용. 로비 복귀 시 PlayerState 가 호출. 기록과 태그를 지운다
	void ResetForNewMatch();

	//서버 전용. 테스트용으로 강화 단계를 강제로 연다 (콘솔 AS.SkillUpgrade.Unlock, 치트 DebugSkillUpgradeUnlock)
	//TierIndex < 0 이면 아직 안 연 가장 앞 단계 (SlotTag 를 주면 그 스킬 슬롯의 단계 중에서).
	//연 단계 번호를 돌려주고, 못 열었으면 INDEX_NONE (이유는 OutMessage)
	int32 DebugUnlockTier(int32 TierIndex, FString& OutMessage, FGameplayTag SlotTag = FGameplayTag());

	//서버 전용. 아직 안 연 단계를 전부 연다. 연 단계 수를 돌려준다
	int32 DebugUnlockAllTiers(FString& OutMessage);

	//선택지가 생기거나 사라질 때 (서버는 바로, 클라이언트는 복제 도착 시)
	UPROPERTY(BlueprintAssignable, Category = "SkillUpgrade")
	FASOnSkillUpgradeChoicesChanged OnChoicesChanged;

	//강화를 골랐을 때 (연출·로그용)
	UPROPERTY(BlueprintAssignable, Category = "SkillUpgrade")
	FASOnSkillUpgradeChosen OnUpgradeChosen;

protected:
	UFUNCTION(Server, Reliable)
	void ServerChooseUpgrade(int32 TierIndex, int32 ChoiceIndex);

	//Progression 의 OnSkillUpgradeUnlocked (서버만 구독)
	UFUNCTION()
	void HandleSkillUpgradeUnlocked(int32 TierIndex, FGameplayTag SkillSlotTag, int32 ChoiceCount);

	//구독 전에 열린 단계를 따라잡는다
	void SyncWithProgression();

	//이미 선택지를 만들었거나 고른 단계인가
	bool IsTierKnown(int32 TierIndex) const;

	//이 스킬의 이 선택지를 이미 골랐는가
	bool IsOptionChosen(const UASSkillData* SkillData, int32 OptionIndex) const;

	//슬롯 태그 (InputTag.Skill.Q 등) 로 부여된 스킬을 찾아 DA 반환
	UASSkillData* FindSkillDataForSlot(const FGameplayTag& SlotTag) const;

	//고른 강화 중 이 스킬의 수치 강화 모으기 (StatName 이 None 이면 전부)
	void GatherModifiers(const UASSkillData* SkillData, FName StatName, TArray<const FASSkillStatModifier*>& OutModifiers) const;

	static const FASSkillUpgradeRow* FindOptionRow(const UASSkillData* SkillData, int32 OptionIndex);

	UAbilitySystemComponent* GetAbilitySystemComponent() const;
	UASProgressionComponent* GetProgressionComponent() const;

	UFUNCTION()
	void OnRep_PendingChoices();

	UFUNCTION()
	void OnRep_ChosenUpgrades(const TArray<FASChosenSkillUpgrade>& OldChosenUpgrades);

	//고를 선택지 대기열 ([0] 이 지금 고를 단계)
	UPROPERTY(ReplicatedUsing = OnRep_PendingChoices)
	TArray<FASSkillUpgradeChoice> PendingChoices;

	//고른 강화 장부
	UPROPERTY(ReplicatedUsing = OnRep_ChosenUpgrades)
	TArray<FASChosenSkillUpgrade> ChosenUpgrades;
};
