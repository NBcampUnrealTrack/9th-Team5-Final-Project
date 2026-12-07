#pragma once

#include "CoreMinimal.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "Engine/TimerHandle.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "ASPlayerController.generated.h"

class STextBlock;
class UAbilitySystemComponent;
struct FGameplayEffectSpec;
struct FActiveGameplayEffect;
struct FActiveGameplayEffectHandle;
enum class EASMenuShortcut : uint8;
enum class EASOverheadActivity : uint8;
class SWidget;
class AASPlayerCameraManager;
class FViewport;
class AASBossEncounter;
class UASAbilitySystemComponent;
class UASPlayerAttackMoveComponent;
class UASInputConfig;
class UASInventoryComponent;
class UASCraftingComponent;
class UASLocalSettingsSubsystem;
class UInputAction;
class UInputMappingContext;
class UNiagaraSystem;
class UASClickMovePathFollowingComponent;
class UASItemInteractionComponent;
class AActor;
class APlayerState;
class UASInGameMenuWidget;
class UASSettingsWidget;
class UMaterialInterface;
class UDecalComponent;
struct FInputActionValue;
struct FStreamableHandle;
struct FASPrimaryAttackRequest;
namespace ASClickMove { struct FGoal; }

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FASLocalPawnChangedSignature, APawn*, NewPawn);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FASLocalViewTargetChangedSignature, AActor*, NewViewTarget);
DECLARE_MULTICAST_DELEGATE_OneParam(FASDamageNumberBatchSignature, const TArray<FASDamageNumberEntry>&);
DECLARE_MULTICAST_DELEGATE_OneParam(FASDebugZoneEventResultSignature, const FText&);

/** 관전 중인 파티원의 스킬 쿨타임 하나. 서버가 관전자에게만 보내고, 관전자 HUD 가 진행률을 계산한다. */
struct FASSpectateCooldown
{
	FGameplayTagContainer CooldownTags;
	double StartServerTime = 0.0;
	float Duration = 0.0f;
};

/**
 * 클릭 이동 방식의 플레이어 컨트롤러.
 *
 * 이동 명령은 명령을 내린 머신(호스트 또는 본인 클라이언트)에서 길을 찾아 따라간다.
 * 서버 응답을 기다리지 않으므로 클릭에 바로 반응한다. 클라이언트에서도 길을 찾아야
 * 하므로 DefaultEngine.ini 의 bAllowClientSideNavigation 이 켜져 있어야 한다.
 *
 * 시점은 AASPlayerCameraManager 가 만든다. 캐릭터와 따로 움직이는 자유 카메라이고,
 * 이 컨트롤러가 화면 가장자리 스크롤과 휠 입력을 넘겨 준다.
 *
 * 어빌리티 입력(공격, 회피, QWER)은 키마다 함수를 두지 않는다. UASInputConfig 에 적힌
 * "키 → 입력 태그" 대로 핸들러를 걸고, 눌리면 태그만 폰의 ASC 에 넘긴다.
 *
 * 인벤토리도 여기에 붙는다. 캐릭터가 죽어도 남고, 본인에게만 복제되기 때문이다. Lyra 와 같다.
 */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API AASPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AASPlayerController();
	UFUNCTION(Server, Reliable)
	void ServerAcknowledgeBossIntro(AASBossEncounter* Encounter);
	void SetBossIntroInputBlocked(bool bBlocked);
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel) override;
	virtual void PostSeamlessTravel() override;
	virtual void StopMovement() override;

	EASDamageNumberMode GetDamageNumberModeForDelivery() const { return DamageNumberModeForDelivery; }
	void QueueDamageNumber(const FASDamageNumberEntry& Entry);
	FASDamageNumberBatchSignature OnDamageNumberBatch;

	UFUNCTION(BlueprintCallable, Category = "Menu")
	void ToggleInGameMenu();
	UFUNCTION(BlueprintCallable, Category = "Menu")
	void CloseInGameMenu();
	/** 인게임 메뉴가 건 일시정지를 풀어 준다. 방 나가기처럼 월드 틱이 필요한 흐름 전에 호출한다. */
	void ReleaseInGameMenuPause();
	UFUNCTION(BlueprintPure, Category = "Menu")
	bool IsInGameMenuOpen() const;
	/** Releases held gameplay input before the module modal takes keyboard focus. */
	bool PrepareForModuleMenu();
	TSubclassOf<UASSettingsWidget> GetInGameSettingsWidgetClass() const { return InGameSettingsWidgetClass; }

	/**
	 * 커서가 놓인 자리의 땅 위치를 돌려준다. 광선이 지나는 건물과 소품은 지나치고 땅에 닿은 곳을 쓴다
	 * (조준, 스킬 표시, 어택땅이 쓴다). 닿은 곳이 없으면 false.
	 */
	UFUNCTION(BlueprintCallable, Category = "Input")
	bool GetCursorWorldLocation(FVector& OutLocation) const;

	/**
	 * 커서 대신 광선 하나(Origin 에서 Direction 쪽)가 닿는 땅을 GetCursorWorldLocation 과 같은 규칙으로 찾는다.
	 * 커서가 없는 자리(자동 검사 등)에서 같은 판정을 쓰기 위한 것이다. 닿은 곳이 없으면 false.
	 * bPassMarkedGround: 바닥 표시가 된 면에서 멈추지 않고 가장 안쪽에 닿은 곳을 돌려준다(예전 판정).
	 */
	UFUNCTION(BlueprintCallable, Category = "Input")
	bool GetGroundLocationOnRay(const FVector& Origin, const FVector& Direction, FVector& OutLocation,
		bool bPassMarkedGround = false) const;

	/** 자동 검사용: 광선 하나를 우클릭 이동으로 처리했을 때의 클릭 지점과 실제로 걸어갈 곳. 우클릭 이동과 같은 판정을 쓴다. */
	UFUNCTION(BlueprintCallable, Category = "Input|Debug")
	bool DebugResolveMoveOnRay(const FVector& Origin, const FVector& Direction, FVector& OutClick, FVector& OutGoal) const;

	/** 커서가 바닥을 맞히지 못했을 때(맵 밖 등) 캐릭터 높이의 수평면에 커서를 투영한 위치 */
	bool GetCursorPlaneLocation(FVector& OutLocation) const;

	/** UI에서 월드 지면으로 넘긴 클릭 한 번을 처리한다. */
	void RequestCursorGroundMove();
	bool IsMoveInputKeyMapped(FKey Key) const;

	/** 조종 중인 폰을 Destination 에서 가장 가까운 이동 가능 지점으로 걸어가게 한다. */
	UFUNCTION(BlueprintCallable, Category = "Movement")
	void RequestMoveTo(const FVector& Destination);
	/** Nameplates use the same approach-and-interact path as clicking an NPC in the world. */
	bool RequestNpcInteraction(AActor* Npc);

	AASPlayerCameraManager* GetASPlayerCameraManager() const;
	bool CanFocusCameraOnPlayer(const APlayerState* Target) const;
	bool FocusCameraOnPlayer(const APlayerState* Target);

	UFUNCTION(BlueprintPure, Category = "Item")
	UASItemInteractionComponent* GetItemInteractionComponent() const { return ItemInteractionComponent; }

	UFUNCTION(BlueprintPure, Category = "Item")
	UASInventoryComponent* GetInventoryComponent() const { return InventoryComponent; }

	UFUNCTION(BlueprintPure, Category = "Crafting")
	UASCraftingComponent* GetCraftingComponent() const { return CraftingComponent; }

	/** Also callable from the console while testing without an input asset. */
	UFUNCTION(BlueprintCallable, Exec, Category = "Crafting")
	void ToggleCrafting();

	UFUNCTION(BlueprintCallable, Exec, Category = "Inventory")
	void ToggleInventory();

	UFUNCTION(BlueprintCallable, Exec, Category = "Quest")
	void ToggleQuestJournal();

	/** UI closes with the same remapped action key used to open it. */
	bool IsInventoryToggleKey(FKey Key) const;
	bool IsCraftingToggleKey(FKey Key) const;
	bool IsMenuShortcutKey(EASMenuShortcut Shortcut, FKey Key) const;
	FKey GetQuickSlotKey(int32 SlotIndex) const;
	UFUNCTION(BlueprintPure, Category="Input") FKey GetAbilityInputKey(FGameplayTag InputTag) const;

	UFUNCTION(BlueprintPure, Category = "Combat")
	UASPlayerAttackMoveComponent* GetAttackMoveComponent() const { return AttackMoveComponent; }

	/**
	* 기존 클릭 이동·공격 이동을 멈춘다. 시전이 확정된 어빌리티와 경직·넉백·빙결에서 쓴다.
	* bKeepHeldMove 면 우클릭 홀드는 유지해서, 막힘이 풀리면 홀드한 방향으로 다시 움직인다.
	*/
	void CancelMovementForCommittedAbility(bool bKeepHeldMove = false);

	/** 공격 이동이 준비한 요청을 Primary Attack Ability가 한 번 소비한다. */
	bool ConsumeAttackMoveRequest(AActor*& OutTarget, FVector& OutTargetLocation,
		uint32& OutMassTargetNetworkId);

	/** Attack Move와 Directional Attack이 공유하는 일반 공격 간격 게이트다. */
	bool IsPrimaryAttackReady() const;
	void StartPrimaryAttackCooldown(float AttackInterval);

	/**
	 * 로컬 플레이어가 조종하는 폰이 바뀌었을 때. 이 머신의 화면을 가진 컨트롤러에서만 방송한다.
	 * HUD 가 새 폰의 ASC 로 다시 연결할 때 쓴다. 빙의가 풀리면 NewPawn 은 null 이다.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Pawn")
	FASLocalPawnChangedSignature OnLocalPawnChanged;
	
	/**
	 * 로컬 화면이 비추는 대상(뷰 타깃)이 바뀌었을 때. 살아 있으면 내 폰, 관전 중이면 보고 있는 파티원이다.
	 * HUD 가 관전 대상의 정보로 다시 연결할 때 쓴다. 이 머신의 화면을 가진 컨트롤러에서만 방송한다.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Pawn")
	FASLocalViewTargetChangedSignature OnLocalViewTargetChanged;
	
	/** 서버 전용. 관전 대상을 정할 때 GameMode 가 부른다. 그 대상의 스킬 쿨타임을 이 관전자에게만 보내기 시작한다. */
	void WatchSpectateTargetCooldowns(AActor* Target);

	/** 로컬 관전 HUD 용. 보고 있는 파티원의 쿨타임 남은 비율 (1 = 방금 사용, 0 = 끝). 정보가 없으면 0. */
	float GetSpectateCooldownPercent(const FGameplayTagContainer& CooldownTags) const;

	/**
	 * 디버그. 장착 UI 가 생기기 전까지 콘솔로 장착을 시험한다.
	 * 인벤토리의 첫 번째 무기를 장착한다. 클라이언트에서 쳐도 서버 RPC 로 전달된다.
	 */
	UFUNCTION(Exec)
	void DebugEquipWeapon();

	UFUNCTION(Exec)
	void DebugUnequipWeapon();

	/** CheatManager의 무적 명령을 서버에서 실행한다. */
	UFUNCTION(Server, Reliable)
	void ServerDebugGod();

	UFUNCTION(Server, Reliable)
	void ServerDebugSkipPhase();

	UFUNCTION(Server, Reliable)
	void ServerDebugKillBoss();

	UFUNCTION(Server, Reliable)
	void ServerDebugStartZoneEvent(FName EventId);

	UFUNCTION(Server, Reliable)
	void ServerDebugStopZoneEvents();

	UFUNCTION(Server, Reliable)
	void ServerDebugSetZoneDanger(int32 DangerLevel);

	UFUNCTION(Client, Reliable)
	void ClientDebugZoneEventResult(const FText& Message);

	FASDebugZoneEventResultSignature OnDebugZoneEventResult;

	UFUNCTION(Server, Reliable)
	void ServerDebugNoDamage();

	UFUNCTION(Server, Reliable)
	void ServerDebugBossPattern(FName Pattern, FName BossActorName);

	UFUNCTION(Server, Reliable)
	void ServerDebugDayNightTimer(FName Mode);

	/** CheatManager가 요청한 무기 1개를 서버에서 검증 후 지급한다. */
	UFUNCTION(Server, Reliable)
	void ServerDebugGiveWeapon(FName WeaponName);

	UFUNCTION(Server, Reliable)
	void ServerDebugGiveItem(FName ItemName, int32 Quantity);

	/** CheatManager의 유물 명령(Equip/Unequip/Slots/List/Status)을 서버에서 실행한다. */
	UFUNCTION(Server, Reliable)
	void ServerDebugRelic(FName Action, FName RelicId, int32 Value);

	/** CheatManager의 스킬 명령(UpgradeUnlock/NoCost/NoCooldown)을 서버에서 실행한다. */
	UFUNCTION(Server, Reliable)
	void ServerDebugSkill(FName Action, int32 Value);
	
	/** 테스트용: 콘솔에서 우클릭 공격 설정을 바꾼다. 예) DebugSetRightClickAttack 0 */
	UFUNCTION(Exec)
	void DebugSetRightClickAttack(bool bEnabled);

	/** Local camera only. 1 unlocks zoom, 0 restores the configured limits. */
	UFUNCTION(Exec)
	void DebugUnlockZoom(bool bEnabled);

	UFUNCTION(Client, Unreliable)
	void ClientPlayAmmoImpact(EASElement Element, FVector_NetQuantize Location, float SplashRadius);

protected:
	virtual void PostInitializeComponents() override;
	virtual void SetupInputComponent() override;
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;
	virtual void ReceivedPlayer() override;
	virtual void PlayerTick(float DeltaTime) override;
	
private:
	TSharedPtr<FStreamableHandle> AmmoImpactVisualLoad;
	void PreloadAmmoImpactVisuals();

	UFUNCTION(Server, Reliable)
	void ServerSetDamageNumberMode(EASDamageNumberMode Mode);

	UFUNCTION(Client, Unreliable)
	void ClientReceiveDamageNumbers(const TArray<FASDamageNumberEntry>& Entries);

	void HandleLocalDamageNumberModeChanged(EASDamageNumberMode Mode);
	void FlushDamageNumberBatch();
	void ResetDamageNumberBatch();

	EASDamageNumberMode DamageNumberModeForDelivery = EASDamageNumberMode::OwnOnly;
	TWeakObjectPtr<UASLocalSettingsSubsystem> DamageNumberSettings;
	TWeakObjectPtr<UWorld> DamageNumberBatchWorld;
	FTimerHandle DamageNumberBatchTimer;
	TArray<FASDamageNumberEntry> PendingDamageNumbers;

	void ResetGameplayInputForMenu();
	bool CanUseAmmoShortcut() const;
	void ResetAmmoShortcut();
	void UpdateAmmoShortcut();
	double AmmoKeyPressedAt = -1;
	bool bAmmoHoldProcessed = false;
	void UpdateHumanoidDistance(bool bRecord);
	void UpdateOverheadActivity();
	TWeakObjectPtr<APawn> LastOverheadActivityPawn;
	EASOverheadActivity LastOverheadActivity{};
	
	/** 로컬 뷰 타깃이 바뀌었는지 확인하고 바뀌면 OnLocalViewTargetChanged 를 방송한다. */
	void UpdateLocalViewTarget();
	TWeakObjectPtr<AActor> LastLocalViewTarget;
	
	/** 관전 대상의 쿨타임 하나를 관전자에게 보낸다. Duration 이 0 이면 그 쿨타임이 끝났다는 뜻이다. */
	UFUNCTION(Client, Reliable)
	void ClientSetSpectateCooldown(const FGameplayTagContainer& CooldownTags, double StartServerTime, float CooldownDuration);

	/** 관전 대상이 바뀔 때 받아 둔 쿨타임을 모두 지운다. */
	UFUNCTION(Client, Reliable)
	void ClientClearSpectateCooldowns();
	
	/** 관전 중 F1~F3 으로 관전 대상을 고를 때. 서버가 GameMode 에 넘겨 검증한다. */
	UFUNCTION(Server, Reliable)
	void ServerRequestSpectatePlayer(APlayerState* Target);

	// 서버: 지금 쿨타임을 지켜보는 관전 대상의 ASC와 구독 핸들
	void StopWatchingSpectateCooldowns();
	void HandleWatchedEffectAdded(UAbilitySystemComponent* TargetASC, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle);
	void HandleWatchedEffectRemoved(const FActiveGameplayEffect& Effect);
	TWeakObjectPtr<UAbilitySystemComponent> WatchedCooldownASC;
	FGameplayTagContainer WatchedCooldownTags;
	FDelegateHandle WatchedEffectAddedHandle;
	FDelegateHandle WatchedEffectRemovedHandle;

	// 클라이언트: 관전 대상의 쿨타임 목록
	TArray<FASSpectateCooldown> SpectateCooldowns;
	bool bBossIntroInputBlocked = false;

	/** 솔로 플레이에서 인게임 메뉴를 열며 월드를 일시정지했는지. 메뉴를 닫거나 컨트롤러가 사라질 때 해제한다. */
	bool bPausedByInGameMenu = false;

	/** 접속자가 이 로컬 플레이어(호스트) 한 명뿐이라 월드를 멈춰도 되는지. */
	bool CanPauseForInGameMenu() const;
	bool bFullTickBeforeBossIntro = false;
	bool bTickWhenPausedBeforeBossIntro = false;
	bool IsResultPhase() const;
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UASInGameMenuWidget> InGameMenuWidgetClass;
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UASSettingsWidget> InGameSettingsWidgetClass;
	/**
	 * 조종하는 폰이 바뀌었을 때. 서버와 클라이언트 양쪽에서 불린다.
	 * 다이나믹 델리게이트에 연결하려면 UFUNCTION 이어야 한다.
	 */
	UFUNCTION()
	void HandlePossessedPawnChanged(APawn* PreviousPawn, APawn* NewPawn);

	void OnMoveStarted();
	void OnMoveHeld();
	void OnMoveCompleted();
	void OnStop();
	void MoveTowardCursor(bool bInitialClick);
	bool ForEachCursorHit(TFunctionRef<bool(const FHitResult&)> Visit, TOptional<double> GroundMoveFloorMaxZ = {},
		bool bPassMarkedGround = false) const;
	bool ForEachRayHit(const FVector& Origin, const FVector& Direction, TFunctionRef<bool(const FHitResult&)> Visit,
		TOptional<double> GroundMoveFloorMaxZ = {}, bool bPassMarkedGround = false) const;
	bool ResolveMoveGoal(const ACharacter& MovingCharacter, const FVector& Click, TFunctionRef<bool(FVector&)> GetInnermost,
		ASClickMove::FGoal& OutGoal) const;
	void OnCameraLockToggled();
	void OnCameraCenterStarted();
	void OnCameraCenterCompleted();
	void OnCameraZoom(const FInputActionValue& Value);
	void OnTeamViewPressed(int32 Index);
	bool IsCameraInputBlockedByUI() const;
	void OnToggleMap();
	void OnQuickSlotPressed(int32 SlotIndex);
	void OnToggleItemNames();
	TArray<FKey> GetMappedActionKeys(const UInputAction* Action) const;

	/** 어빌리티 입력. 태그는 AbilityInputConfig 의 항목에서 바인딩할 때 같이 넘어온다. */
	void OnAbilityInputPressed(FGameplayTag InputTag);
	void OnAbilityInputReleased(FGameplayTag InputTag);

	/** 조종 중인 폰이 쓰는 ASC. 플레이어는 PlayerState 의 것이다. 폰이 없으면 null. */
	UASAbilitySystemComponent* GetPawnAbilitySystemComponent() const;
	void HandleAttackMoveRequest(const FASPrimaryAttackRequest& Request);
	void TryActivatePrimaryAttack();
	
	/** 남은 공격 간격이 선입력 시간 안인가. 이 안이면 입력을 버리지 않고 저장한다. */
	bool CanBufferPrimaryAttack() const;

	/** 저장된 선입력과 대기 중인 공격 요청을 모두 지운다. 이동 명령이 들어오면 부른다. */
	void ClearBufferedPrimaryAttack();

	/** 지금 장착된 일반 공격이 공격 이동(A+클릭) 방식인가. 방향 공격이면 선입력 무장을 하지 않는다. */
	bool HasAttackMovePrimaryAttack() const;

	/** 조종 중인 폰이 죽어 있는가. 죽은 동안은 클릭 이동과 상호작용을 받지 않는다. 어빌리티 입력은 ASC 가 막는다. */
	bool IsPawnDead() const;

	/** 경직·넉다운·속박처럼 전투 상태가 플레이어 조작을 막고 있는가. */
	bool IsPawnCombatControlBlocked() const;
	
	/** 평타 몽타주가 재생 중이라 이동 입력을 받지 않는가. bLockMoveDuringAttack 이 꺼져 있으면 항상 false. */
	bool IsMoveLockedByAttack() const;

	/** true면 평타 몽타주가 도는 동안 우클릭 이동을 무시한다. (테스트용, 팀 논의 후 확정) */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Attack")
	bool bLockMoveDuringAttack = true;
	
	/** 평타 타격(발사)이 끝나 이동 입력으로 공격을 끊을 수 있는가. bLockMoveDuringAttack 이 꺼져 있으면 항상 false. */
	bool IsAttackCancelableByMove() const;

	/** 평캔. 본인 쪽 평타를 끝내고 서버에도 취소를 요청한다. */
	void CancelPrimaryAttackForMove();

	UFUNCTION(Server, Reliable)
	void ServerCancelPrimaryAttackForMove();

	/**
	 * 커서가 뷰포트 가장자리에 있거나 방향키를 누르는 동안 카메라를 그 방향으로 민다.
	 * 속도는 플레이어 설정의 스크롤 속도 배율을 따른다.
	 */
	void UpdateCameraEdgeScroll(float DeltaTime);

	/** 커서가 가장자리에 있으면 그 화면 방향(X 오른쪽, Y 위쪽), 아니면 0. */
	FVector2D GetEdgeScrollDirection(const FViewport& Viewport) const;

	/** 조종 중인 폰이 내비메시 경로를 따라가게 한다. 클릭 이동의 몬스터 회피도 여기서 한다. */
	UPROPERTY(VisibleDefaultsOnly, Category = "AI")
	TObjectPtr<UASClickMovePathFollowingComponent> PathFollowingComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Item", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASItemInteractionComponent> ItemInteractionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Item", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASInventoryComponent> InventoryComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Crafting", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASCraftingComponent> CraftingComponent;

	/** A + 클릭 명령을 해석한다. 공격 피해·비용은 GAS가 계속 담당한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASPlayerAttackMoveComponent> AttackMoveComponent;

	/** GA를 바꿔 공격 간격을 우회하지 않기 위한 로컬/서버 공통 기준 시각이다. */
	double NextPrimaryAttackTime = 0.0;

	// ── 입력 ──────────────────────────────────────────────
	// C++ 에서 에셋을 직접 참조하지 않는다. BP 자식에서 지정한다.

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	/** 어빌리티용 키 목록. 이동·카메라 입력은 아래 액션들이 따로 맡는다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UASInputConfig> AbilityInputConfig;

	/** 커서 위치로 이동. 누르고 있으면 커서를 계속 따라간다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	/** 진행 중인 이동 명령을 취소한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> StopAction;

	/** 자유 카메라와 폰을 따라가는 카메라를 전환한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> CameraLockToggleAction;

	/** 누르고 있는 동안 카메라가 폰을 비춘다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> CameraCenterAction;

	/** 카메라 확대·축소. 1D 축 입력이고 양수가 확대다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> CameraZoomAction;

	/** 확장 맵을 열고 닫는다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> ToggleMapAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Inventory")
	TObjectPtr<UInputAction> ToggleInventoryAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Inventory")
	TObjectPtr<UInputAction> ToggleItemNamesAction;

	/** Ordered by inventory slot index; keys are assigned in the mapping context. */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Inventory", meta = (EditFixedSize))
	TArray<TObjectPtr<UInputAction>> QuickSlotActions;

	/** 인덱스 0은 내 캐릭터, 1부터는 팀 HUD 순서대로 팀원. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TArray<TObjectPtr<UInputAction>> TeamViewActions;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TEnumAsByte<ECollisionChannel> CursorTraceChannel = ECC_Visibility;

	/** 이동 키를 누르고 있을 때 이동 명령을 다시 내리는 간격(초). */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0.0", Units = "s"))
	float HeldMoveInterval = 0.1f;

	/** 이동 클릭 표시의 원형 Niagara 이펙트. 비우면 기본 지면 링을 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UNiagaraSystem> MoveCursorFX;

	// ── 카메라 ────────────────────────────────────────────

	/** 가장자리 스크롤이 시작되는 뷰포트 테두리 폭(픽셀). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float EdgeScrollMargin = 20.0f;

	/** 커서가 뷰포트 밖으로 이만큼(픽셀) 나가 있어도 가장자리에 있는 것으로 본다. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float EdgeScrollOvershoot = 8.0f;

	// ── 이동 ──────────────────────────────────────────────

	/** 클릭한 지점이 내비메시에서 이만큼 떨어져 있어도 근처 지점을 찾아 걸어간다. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement")
	FVector NavProjectExtent = FVector(400.0f, 400.0f, 500.0f);
	
	/** 캐릭터에서 이 거리 안의 지면을 우클릭하면 이동 대신 클릭한 방향으로 몸을 돌린다. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0.0", Units = "cm"))
	float MinMoveDistance = 80.0f;

	/** 마지막으로 이동 명령을 낸 커서 위치. 누르고 있을 때 커서가 충분히 움직였는지 비교한다. */
	TOptional<FVector> LastClickMoveCursor;
	double NextGroundMoveUpdateTime = 0.0;
	bool bMoveInputHeld = false;
	bool bGroundMoveHoldStopped = false;
	bool bInteractionClickHeld = false;
	TWeakObjectPtr<AActor> PendingAttackMoveTarget;
	FVector PendingAttackMoveTargetLocation = FVector::ZeroVector;
	uint32 PendingAttackMoveMassTargetNetworkId = 0;
	bool bHasPendingAttackMoveRequest = false;
	
	/** 공격이 가능해지기 이 시간 안에 들어온 평타 입력은 버리지 않고 저장했다가, 가능해지는 순간 실행한다 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0.0", Units = "s"))
	float PrimaryAttackInputBufferTime = 0.3f;

	/** 서버는 네트워크 지연만큼 늦게 공격 간격을 시작한다. 원격 클라이언트의 선입력 공격이 거부되지 않게 주는 여유 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0.0", Units = "s"))
	float ServerAttackIntervalTolerance = 0.1f;

	/** 공격 간격 중에 들어와 저장된 공격 요청이 있다. PlayerTick에서 가능해지면 실행한다. */
	bool bHasBufferedPrimaryAttack = false;
	
	/** 선입력(공격 간격 중 A) 동안 보여 줄 평타 사거리 표시 머티리얼. GA_CharacterPrimaryAttack과 같은 MI_SkillIndicator_Range를 지정한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Indicator")
	TObjectPtr<UMaterialInterface> BufferedAttackIndicatorMaterial;

	/** 사거리 표시 데칼의 투영 깊이(반 크기). 바닥까지 닿을 만큼이면 된다. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Indicator", meta = (ClampMin = "1.0", Units = "cm"))
	float BufferedAttackIndicatorDepth = 200.0f;

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> BufferedAttackIndicator;

	/** 선입력 무장 때 평타 사거리 원을 띄운다. 어빌리티가 아직 공격 중이라 조준(GA 인디케이터)에 못 들어갈 때 대신 보여 준다. */
	void ShowBufferedAttackIndicator();
	void HideBufferedAttackIndicator();
};
