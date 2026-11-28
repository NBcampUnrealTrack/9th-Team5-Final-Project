#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Items/Equipment/ASItemEquipmentInterface.h"
#include "ASEquipmentComponent.generated.h"

class UASItemDefinition;
class UASItemInstance;
class UAnimMontage;
class UAbilitySystemComponent;

/**
 * 캐릭터 몸에 무기를 다는 컴포넌트. 플레이어 캐릭터에 붙는다.
 *
 * 인벤토리(컨트롤러)는 "무엇을 들기로 했는가"만 알고, 실제로 액터를 소켓에 붙이는
 * 일은 여기서 한다. 공격 어빌리티는 캐릭터 기본 세트가 한 번만 부여한다.
 * 인벤토리는 IASItemEquipmentInterface 로 이 컴포넌트를 찾아 부른다.
 *
 * 캐릭터에 두는 이유는 수명이다. 장착 액터는 메시에 붙어 캐릭터와 함께 사라지고,
 * 공격 어빌리티는 PlayerState 의 ASC 에 계속 남는다. 무엇을 들고 있었는지는
 * PlayerState 에 적어 두고, 리스폰한 캐릭터가 그걸 보고 다시 단다.
 *
 * 모든 변경은 서버에서만 한다. 장착 액터는 복제되는 액터라 클라이언트에도 보인다.
 */
UCLASS(ClassGroup = (AS), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASEquipmentComponent : public UActorComponent, public IASItemEquipmentInterface
{
	GENERATED_BODY()

public:
	UASEquipmentComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/**
	* 서버 전용. 무기 아이템을 몸에 단다. 들고 있던 것은 먼저 뗀다.
	* 에셋을 못 읽거나 소켓에 못 붙이면 false 를 돌려주고, 그때는 이전 장착이 그대로 남는다.
	* 교체 동작 중(State.WeaponSwapping)에도 false 를 돌려준다.
	* bInstant: 리스폰 장착. 몽타주·잠금 없이 바로 든다.
	*/
	bool EquipItem(UASItemInstance* Item, bool bInstant = false);

	/** 서버 전용. 장착 액터를 없애고 리스폰 기록도 지운다. 교체 동작 중이면 false. */
	bool UnequipItem();

	/** 서버에서만 유효하다. 아이템 인스턴스는 인벤토리가 본인에게만 복제하므로 다른 클라이언트는 알 수 없다. */
	UFUNCTION(BlueprintPure, Category = "Equipment")
	UASItemInstance* GetEquippedItem() const { return EquippedItem; }

	/** 몸에 붙어 있는 무기 액터. 모든 머신에서 볼 수 있다. */
	UFUNCTION(BlueprintPure, Category = "Equipment")
	AActor* GetEquippedActor() const { return EquippedActor; }
	
	/** 무기를 바꾸거나 해제하는 중이라 손을 내리고 있는가. 모든 머신에서 볼 수 있다. */
	UFUNCTION(BlueprintPure, Category = "Equipment")
	bool IsWeaponLowered() const { return bWeaponLowered; }
	
	/** 서버 전용. 교체 동작을 즉시 끝낸다. 사망·다운 때 부른다. */
	void CancelWeaponSwap();

	// ── IASItemEquipmentInterface. 인벤토리가 부르는 입구다. 검증은 인벤토리가 끝내고 넘긴다. ──
	virtual bool EquipInventoryItem_Implementation(UASInventoryComponent* Inventory, UASItemInstance* Item, APawn* Avatar) override;
	virtual bool UnequipInventoryItem_Implementation(UASInventoryComponent* Inventory, APawn* Avatar) override;
	virtual UASItemInstance* GetEquippedInventoryItem_Implementation(const UASInventoryComponent* Inventory) const override;
	virtual AActor* GetEquippedInventoryActor_Implementation(const UASInventoryComponent* Inventory) const override;

protected:
	/** 캐릭터가 사라질 때 몸에서 떼기만 한다. 리스폰 기록은 남겨 새 캐릭터가 다시 달 수 있게 한다. */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	
	/** 무기를 바꾸거나 해제할 때 기존 무기를 든 채 내리는 시간. 지나면 새 무기로 바뀐다. 0이면 즉시 바꾼다. */
	UPROPERTY(EditDefaultsOnly, Category = "Equipment", meta = (ClampMin = "0.0", Units = "s"))
	float WeaponSwapLowerTime = 0.2f;
	
	/** 근접 무기를 꺼낼 때 재생하는 몽타주. 비우면 재생 안 함 */
	UPROPERTY(EditDefaultsOnly, Category = "Equipment|Montage")
	TObjectPtr<UAnimMontage> MeleeEquipMontage;

private:
	/** 액터 파괴와 장착 상태 초기화. 명시적 해제와 캐릭터 파괴가 공유한다. */
	void ClearEquipment();

	/** 정의에 적힌 액터를 스폰해 메시 소켓에 붙인다. 액터 클래스가 비어 있으면 null 을 돌려주고 성공으로 본다. */
	AActor* SpawnEquippedActor(const UASItemDefinition& Definition, bool& bOutFailed) const;

	/** 리스폰 기록을 적어 둘 곳. 캐릭터보다 오래 사는 PlayerState 다. */
	void SaveEquippedItemRecord(UASItemInstance* Item) const;

	UPROPERTY(Transient, Replicated)
	TObjectPtr<UASItemInstance> EquippedItem;

	UPROPERTY(Transient, Replicated)
	TObjectPtr<AActor> EquippedActor;

	/** 서버 전용. 내리기가 끝나면 기존 무기를 없애고 숨겨 둔 새 무기를 보인다. */
	void FinishWeaponSwap();

	/** 기존 무기를 내리는 동안 숨겨 둔 새 무기. 해제 중이거나 액터 없는 무기면 비어 있다. */
	UPROPERTY(Transient)
	TObjectPtr<AActor> PendingEquippedActor;

	/** 무기 교체·해제로 손을 내리는 중. 모든 머신에 복제되어 ABP가 맨손 자세로 본다. */
	UPROPERTY(Transient, Replicated)
	bool bWeaponLowered = false;

	FTimerHandle WeaponSwapTimerHandle;
	
	/** 공격 프로필이 근접인 무기인가 */
	static bool IsMeleeDefinition(const UASItemDefinition* Definition);

	/** 서버 전용. 손 내리기 시작. WeaponSwapLowerTime 뒤 FinishWeaponSwap 이 불린다 */
	void StartWeaponLowering();

	/** 모든 머신에서 캐릭터에 장착·해제 몽타주를 재생한다 */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayEquipMontage(UAnimMontage* Montage);

	/** 서버 전용. 지금 보이는 무기 / 대기 중인 새 무기가 근접인가 */
	bool bEquippedActorIsMelee = false;
	bool bPendingIsMelee = false;
	
	/** 서버 전용. 기존 무기를 없애고 대기 중인 새 무기를 보이게 한다. 몽타주·잠금은 건드리지 않는다. */
	void ApplyPendingWeapon();

	/** 서버 전용. 근접 꺼내기 몽타주를 재생하고, 끝날 때까지 교체 잠금을 유지한다. */
	void PlayMeleeEquipAndLock();

	/** 서버 전용. 교체 잠금(State.WeaponSwapping)을 건다. 풀기 타이머는 취소한다. */
	void BeginWeaponSwapLock();

	/** 서버 전용. Delay 뒤에 잠금을 푼다. 0 이하면 바로 푼다. */
	void EndWeaponSwapLockAfter(float Delay);

	/** 서버 전용. 잠금을 바로 푼다. */
	void EndWeaponSwapLock();

	/** 모든 머신에서 꺼내기 몽타주를 멈춘다 (교체 중 사망) */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastStopEquipMontage(UAnimMontage* Montage);

	/** 서버 전용. 교체 잠금 중인가 */
	bool bWeaponSwapLocked = false;
	FTimerHandle WeaponSwapLockTimerHandle;

	/** 태그를 붙인 ASC. 캐릭터가 사라질 때도 확실히 떼기 위해 기억한다. */
	TWeakObjectPtr<UAbilitySystemComponent> SwapLockASC;
};
