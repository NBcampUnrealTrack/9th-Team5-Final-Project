#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CheatManager.h"
#include "ASCheatManager.generated.h"

class AASPlayerController;
class APlayerController;

struct FASCheatItem
{
	FName Name;
	FText DisplayName;
};

/** 테스트용 콘솔 명령의 진입점. 서버 실행 요청은 소유 PlayerController가 전달한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASCheatManager : public UCheatManager
{
	GENERATED_BODY()

public:
	/** 자신이 조종하는 플레이어의 피해 무적을 켜거나 끈다. */
	UFUNCTION(Exec)
	void DebugGod();

	/** 피격 반응과 상태이상을 받으면서 체력 피해만 차단한다. 다시 입력하면 해제한다. */
	UFUNCTION(Exec)
	void DebugNoDamage();

	// These two commands also have existing console entry points on the pawn.
	void DebugAddExp(int32 Amount);
	void DebugKillSelf();

	UFUNCTION(Exec)
	void DebugSkipPhase();

	UFUNCTION(Exec)
	void DebugKillBoss();

	/** 거미 보스의 패턴 목록을 표시하거나 한 패턴으로 고정한다. Reset으로 해제한다. */
	UFUNCTION(Exec)
	void DebugBossPattern(FName Pattern = NAME_None, FName BossActorName = NAME_None);

	/** Pause 또는 Resume으로 낮·밤의 자동 전환 타이머를 제어한다. */
	UFUNCTION(Exec)
	void DebugDayNightTimer(FName Mode = NAME_None);

	static void HandleBossPatternCommand(AASPlayerController* PlayerController, FName Pattern, FName BossActorName);
	static void HandleDayNightTimerCommand(AASPlayerController* PlayerController, FName Mode);

	/** 지정한 무기 1개를 가방에 지급한다. 이름을 생략하면 지원하는 무기 목록을 표시한다. */
	UFUNCTION(Exec)
	void DebugGiveWeapon(FName WeaponName = NAME_None);

	/** 지정한 일반 아이템을 지급한다. 이름을 생략하면 지원 목록을 표시한다. */
	UFUNCTION(Exec)
	void DebugGiveItem(FName ItemName = NAME_None, int32 Quantity = 1);

	static TArray<FASCheatItem> GetGrantableItems(bool bWeapons);

	/** Grants random rolled modules to this local player's persistent collection; never auto-equips. */
	UFUNCTION(Exec)
	void DebugGiveRandomModule(int32 Quantity = 1);

	static bool GiveRandomModulesToPlayer(APlayerController* PlayerController, int32 Quantity, FString& OutMessage);

	static void GiveItemToPlayer(AASPlayerController* PlayerController, FName ItemName, int32 Quantity);

	/** PlayerController의 RPC가 호출하는 서버 전용 지급 처리. */
	static void GiveWeaponToPlayer(AASPlayerController* PlayerController, FName WeaponName);

	// ───────── 유물 ─────────

	/** 유물 장착. 예) DebugRelicEquip ThirdHitBonus / DebugRelicEquip All (슬롯 제한 무시) */
	UFUNCTION(Exec)
	void DebugRelicEquip(FName RelicId = NAME_None);

	/** 유물 해제. 예) DebugRelicUnequip ThirdHitBonus / DebugRelicUnequip All */
	UFUNCTION(Exec)
	void DebugRelicUnequip(FName RelicId = NAME_None);

	/** 유물 슬롯 수 변경 (2~3). 예) DebugRelicSlots 3 */
	UFUNCTION(Exec)
	void DebugRelicSlots(int32 SlotCount = 3);

	/** 사용 가능한 RelicId 목록과 현재 장착 상태를 출력한다. */
	UFUNCTION(Exec)
	void DebugRelicList();

	/** 장착 유물의 런타임 상태(스택, 타이머, 배율)를 출력한다. */
	UFUNCTION(Exec)
	void DebugRelicStatus();

	/** ServerDebugRelic RPC 가 호출하는 서버 전용 처리. */
	static void HandleRelicCommand(AASPlayerController* PlayerController, FName Action, FName RelicId, int32 Value);

	// ───────── 스킬 ─────────

	/** 레벨업 없이 스킬 강화 단계를 연다. 번호를 생략하면 아직 안 연 가장 앞 단계. 예) DebugSkillUpgradeUnlock / DebugSkillUpgradeUnlock 2 */
	UFUNCTION(Exec)
	void DebugSkillUpgradeUnlock(int32 TierIndex = -1);

	/** 지정한 스킬 슬롯(Q/W/E/R)의 다음 강화 단계를 연다. 예) DebugSkillUpgradeUnlockSlot R */
	UFUNCTION(Exec)
	void DebugSkillUpgradeUnlockSlot(FName Slot = NAME_None);

	/** 아직 안 연 스킬 강화 단계를 전부 연다. */
	UFUNCTION(Exec)
	void DebugSkillUpgradeUnlockAll();

	/** 스킬 마나·스태미나 소모 없음 ON/OFF. */
	UFUNCTION(Exec)
	void DebugSkillNoCost();

	/** 스킬 쿨타임 없음 ON/OFF. 켤 때 남아 있는 스킬 쿨타임도 지운다. */
	UFUNCTION(Exec)
	void DebugSkillNoCooldown();

	/** ServerDebugSkill RPC 가 호출하는 서버 전용 처리. */
	static void HandleSkillCommand(AASPlayerController* PlayerController, FName Action, int32 Value);
};
