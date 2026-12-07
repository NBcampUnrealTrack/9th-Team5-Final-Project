#pragma once

#include "CoreMinimal.h"
#include "Characters/ASCharacterBase.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "Mass/Monster/Targeting/ASMonsterTargetable.h"
#include "Engine/StreamableManager.h"
#include "ASPlayerCharacter.generated.h"

class UASAbilitySet;
class UASEquipmentComponent;
class UASOverheadActivityComponent;
class UASOverheadHealthBarComponent;
class UASMonsterTargetableComponent;
class UASCharacterDefinition;
class UASCharacterRoster;
class UNiagaraSystem;
class USoundBase;
class UUserWidget;
struct FOnAttributeChangeData;
class UInputAction;
class UInputMappingContext;
class UGameplayAbility;
class USkeletalMesh;
class USkeletalMeshComponent;
class UAnimInstance;
class UDecalComponent;
class UCameraShakeBase;
class UAnimMontage;
class UASItemDefinition;
class AASBossSpiderWebTrap;
class AASZombieBruteCharacter;
struct FGameplayEventData;

struct FASKnockdownTiming
{
	float FallDuration = 0.f; // 쓰러짐 단계 길이
	float LyingDuration = 0.f; // 누워있음 단계 길이
	float GetUpDuration = 0.f; // 일어남 단계 길이
	float ControlLockDuration = 0.f; // 전체 조작 잠금 시간
};

/**
 * 플레이어가 조종하는 캐릭터.
 *
 * 이동은 클릭 방식이다. AASPlayerController 가 명령을 내린 머신에서 길을 찾아 따라가고,
 * 그 결과는 일반 이동 입력처럼 이동 컴포넌트가 서버로 보낸다.
 *
 * 카메라는 이 캐릭터에 없다. 화면이 캐릭터와 따로 움직여야 해서
 * AASPlayerCameraManager 가 시점을 담당한다.
 *
 * 사망은 Lyra 방식이다. 서버가 체력 0 을 보면 ASC 에 사망 이벤트를 보내고, 사망 어빌리티
 * (UASGameplayAbility_Death)가 StartDeath → 몽타주 → FinishDeath 를 진행한다. StartDeath 가
 * 붙이는 State.Dead 태그는 모든 머신에 복제되므로 각 머신이 태그를 보고 자기 몫(이동 정지, 연출)을
 * 한다. 리스폰은 FinishDeath 가 AASGameMode 에 알린 뒤 게임모드가 맡는다.
 */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API AASPlayerCharacter : public AASCharacterBase, public IASMonsterTargetable
{
	GENERATED_BODY()

public:
	AASPlayerCharacter();
	void ClearLocalHitVignette();
	/** True after the local appearance and animation have been applied to the visible mesh. */
	bool IsVisualReady() const;
	const TSoftObjectPtr<USkeletalMesh>& GetVisualMeshAsset() const { return VisualMeshAsset; }
	const TSoftClassPtr<UAnimInstance>& GetVisualAnimClass() const { return VisualAnimClass; }
	
	virtual void Tick(float DeltaSeconds) override;
	
	/** 돌진 넉백으로 자동차 같은 물체 위에 착지하면 옆 바닥으로 내려놓는다. */
	virtual void Landed(const FHitResult& Hit) override;

	/** 지정한 방향으로 몸을 부드럽게 돌린다 (공격 방향 전환용, 판정 방향과는 별개인 보이는 회전) */
	void TurnToYaw(float TargetYaw);	
	
	/** 본인 클라이언트에서 정한 회전을 서버에도 적용한다. 다른 화면에도 보이게 하려는 것 (짧은 클릭 회전용) */
	UFUNCTION(Server, Unreliable)
	void ServerTurnToYaw(float TargetYaw);
	
	/** 서버: 빙의되는 시점에는 PlayerState 가 이미 있다. 기본 어빌리티도 여기서 부여한다. */
	virtual void PossessedBy(AController* NewController) override;
	
	/** 컨트롤러가 바뀔 때 (서버·클라이언트 모두). 발밑 원 표시를 갱신한다. */
	virtual void NotifyControllerChanged() override;

	/** 내 클라이언트에서 폰이 준비될 때. 발밑 원 표시를 갱신한다. */
	virtual void PawnClientRestart() override;

	/** 클라이언트: PlayerState 는 복제로 도착한다. */
	virtual void OnRep_PlayerState() override;

	/** 죽어 있는가. 모든 머신에서 같은 답을 준다. */
	UFUNCTION(BlueprintPure, Category = "Death")
	bool IsDead() const;

	virtual bool IsMonsterTargetable_Implementation() const override;
	virtual FVector GetMonsterTargetLocation_Implementation() const override;
	virtual float GetMonsterTargetRadius_Implementation() const override;
	virtual EASMonsterTargetCapability GetMonsterTargetCapabilities_Implementation() const override;
	virtual float GetMonsterTargetBaseScore_Implementation() const override;

	/**
	 * 사망 1단계. 서버 전용. 사망 어빌리티가 부른다.
	 * 복제되는 State.Dead 태그를 붙이고, 그 태그를 받은 각 머신이 이동 정지·충돌 해제·연출을 한다.
	 */
	void StartDeath();

	/**
	 * 사망 2단계. 서버 전용. 연출(몽타주)이 끝난 뒤 사망 어빌리티가 부른다.
	 * 게임모드에 알려 데스카운트와 리스폰을 맡긴다. 게임모드가 이 캐릭터를 파괴하고 새로 만든다.
	 */
	void FinishDeath();
	
	/* 쓰러져서 부활을 기다리는 중인가 (멀티 전용). 모든 머신에서 같은 답을 준다. */
	UFUNCTION(BlueprintPure, Category = "Downed")
	bool IsDowned() const;
	
	/** 쓰러진 자세(바닥에 누움)인가. 쓰러질 때 켜지고 부활할 때만 꺼진다. 쓰러진 채 죽으면 켜진 채 유지 (모든 머신) */
	UFUNCTION(BlueprintPure, Category = "Downed")
	bool IsLyingDown() const { return bLyingDown; }

	/** 피격 경직 또는 넉다운으로 조작이 잠시 제한되어 있는가. */
	UFUNCTION(BlueprintPure, Category = "Combat|Impact")
	bool IsStaggered() const;

	/** 거미줄 등 특수 기믹에 완전히 속박되어 있는가. */
	UFUNCTION(BlueprintPure, Category = "Combat|Status")
	bool IsWebBound() const;

	bool CanBeZombieGrabbed() const;
	bool IsZombieGrabControlLocked() const;
	/** Pass nullptr for Mass attacks, and the resolved owning monster for actor attacks. */
	bool ShouldBlockZombieGrabDamage(const AActor* MonsterSource) const;
	bool BeginZombieGrab(AASZombieBruteCharacter& Grabber, const FVector& FeetOffset);
	void BeginZombieGrabLift(const AActor& Grabber, float HeightDelta, float Duration);
	void PlayZombieGrabHeldPose(UAnimMontage* Montage, float Duration);
	void PlayZombieGrabStruggle(UAnimMontage* Montage);
	void EndZombieGrab(const AActor& Grabber, float ImmunityDuration);
	void BeginZombieThrow(const AActor& Grabber, float ImmunityDuration, const FVector& Direction, float Distance,
		float Height, float FlightDuration, const FGameplayEffectSpecHandle& LandingEffect, float KnockdownDuration,
		UAnimMontage* ThrownMontage, float VisualPitchDegrees, UAnimMontage* GetUpMontage = nullptr, float RecoveryTail = 0.0f);
	bool BeginZombieGrabSlamDescent(const AASZombieBruteCharacter& Grabber, float Duration);
	bool UpdateZombieGrabSlamDescent(const AASZombieBruteCharacter& Grabber, float Progress);
	bool IsZombieGrabSlamDescending() const { return bLocalZombieSlamDescending; }
	float GetZombieSlamPresentationOffset() const;
	bool SlamZombieGrab(const AASZombieBruteCharacter& Grabber, float ImmunityDuration,
		const FGameplayEffectSpecHandle& LandingEffect, float LyingDuration, float RecoveryTail, FVector& OutImpactLocation);
	void ApplyZombieGrabKnockdown(float Duration, float RecoveryTail = 0.0f);
	
	/**
	* 아이템 사용 연출. 몽타주를 재생하고, 끝날 때까지 무기를 숨기고 평타를 막는다. GameplayCue에서 모든 머신이 각자 부른다.
	* bLockMovement면 줍기처럼 제자리 동작: 이동을 멈추고 이동·공격·스킬·퀵슬롯 입력을 막는다.
	*/
	UFUNCTION(BlueprintCallable, Category = "Item")
	void PlayItemUseMontage(UAnimMontage* Montage, bool bLockMovement = false);

	/** 아이템 사용 연출 중인가 (State.UsingItem). ABP가 무기 자세를 Unarmed로 보고 왼손 IK를 끌 때 쓴다. */
	UFUNCTION(BlueprintPure, Category = "Item")
	bool IsUsingItem() const;


	/** 거미줄 Trap이 서버에서 속박을 적용할 때 현재 탈출 입력의 검증 주체를 연결한다. */
	void SetActiveWebTrap(AASBossSpiderWebTrap* InTrap);
	void ClearActiveWebTrap(AASBossSpiderWebTrap* ExpectedTrap);

	/** 서버 전용. 피해가 정상 적용된 뒤, ImpactPreset에 따라 제어 반응을 적용한다. */
	void ApplyImpactReaction(const FASCombatImpactContext& ImpactContext);

	/** 서버 전용. 돌진 피격 시 짧은 공중 넉백을 적용한다. */
	bool ApplyChargeKnockback(const FVector& Direction, bool bEffectsApplied,
		float Distance = 160.0f, float Height = 60.0f, float Duration = 0.35f, bool bUncappedLaunch = false);
	/** 서버 전용. 착지 피격 시 초기 캡슐 이격을 포함해 지정된 수평 거리만큼 밀어낸다. */
	bool ApplyLandingKnockback(const FVector& Direction, float Distance, float Height, float Duration,
		float InitialSeparationDistance);
	/** 서버 전용. 그로기 상태이면 남은 시간을 기다리지 않고 즉시 해제한다. 그로기가 아니면 아무것도 하지 않는다. */
	void ReleaseGroggy();
	/** 넉다운 단계 길이와 전체 조작 잠금 시간을 계산한다. */
	static FASKnockdownTiming ComputeKnockdownTiming(float DownTime, float FallDuration, float GetUpDuration, bool bLockDuringGetUp);
	/** 복제된 단계 태그에서 현재 넉다운 단계를 반환한다. */
	UFUNCTION(BlueprintPure, Category = "Knockdown")
	EASKnockdownPhase GetKnockdownPhase() const;
	/** 설정된 Fall 섹션의 재생 시간을 반환한다. */
	float GetKnockdownFallDuration() const;
	
	/* 서버 전용. 멀티 규칙에서 체력이 0이 되면 사망 대신 쓰러진다. */
	void EnterDowned();
	
	/** 서버 전용. 쓰러진 시간이 다 되면 사망으로 넘어간다. */
	void BleedOut();
	
	/** 서버 전용. 부활 완료. 체력을 일부 채우고 일어난다. */
	void Revive();
	
	/**
     * 서버에서 호출, 모든 머신에서 실행. 멀티에서 사망 후 시체를 숨긴다.
	 * 파괴하지 않는 이유: 관전 입력(좌클릭)을 이 캐릭터가 받으므로 빙의를 유지해야 한다.
	 * 숨기기만 하면 틱·충돌·애니메이션은 계속 돌기 때문에 같이 끈다. 이 설정들은 복제되지 않아서 Multicast 로 각 머신이 직접 끈다.
	 */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastHideCorpse();

	/** 누군가 부활시키는 중인가 (UI용, 모든 머신) */
	UFUNCTION(BlueprintPure, Category = "Downed")
	bool IsBeingRevived() const { return bBeingRevived; }

	/** 쓰러진 뒤 사망까지 남은 시간(초). 부활받는 중에는 멈춘 값. 쓰러지지 않았으면 0 (UI용, 모든 머신) */
	UFUNCTION(BlueprintPure, Category = "Downed")
	float GetDownedTimeRemaining() const;

	/** 부활 진행률 0~1. 부활받는 중이 아니면 0 (UI용, 모든 머신) */
	UFUNCTION(BlueprintPure, Category = "Downed")
	float GetReviveProgress() const;
	
	/** 내가 지금 부활시키고 있는 파티원. 없으면 None (UI용, 모든 머신) */
	UFUNCTION(BlueprintPure, Category = "Downed")
	AASPlayerCharacter* GetCurrentReviveTarget() const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnRep_AttachmentReplication() override;
	
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	UFUNCTION(BlueprintPure, Category = "Equipment")
	UASEquipmentComponent* GetEquipmentComponent() const { return EquipmentComponent; }
	
	/** 이 캐릭터가 처음부터 갖는 어빌리티 세트(회피 등). 관전 HUD가 아이콘을 찾을 때 쓴다. */
	const UASAbilitySet* GetDefaultAbilitySet() const { return DefaultAbilitySet; }

	UFUNCTION(BlueprintPure, Category = "UI")
	UASOverheadActivityComponent* GetOverheadActivityComponent() const { return OverheadActivityComponent; }

	UFUNCTION(BlueprintPure, Category = "UI")
	UASOverheadHealthBarComponent* GetOverheadHealthBarComponent() const { return OverheadHealthBarComponent; }

	UFUNCTION(BlueprintPure, Category = "Mass|Monster|Targeting")
	UASMonsterTargetableComponent* GetMonsterTargetableComponent() const { return MonsterTargetableComponent; }
	
	/** 현재 시야 반경(낮·밤 반영). 시야 정보가 없으면 -1 (모든 머신에서 같은 값) */
	UFUNCTION(BlueprintPure, Category = "Vision")
	float GetCurrentVisionRadius() const;

	/**
	 * 어택땅 탐색, 서버 검증, 공격 실행이 모두 이 값을 써야 서로 어긋나지 않는다.
	 */
	static float ResolveAttackRange(const AActor* Avatar, const UASItemDefinition* Definition);

	/** 서버가 확인한 근접 명중의 로컬 공격자 몽타주만 잠시 멈춘다. 게임플레이 시간에는 영향을 주지 않는다. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayMeleeHitStop(float Duration);
	
	UFUNCTION(Exec)
	void DebugAddExp(int32 Amount);
	
	// 클라이언트에서 입력한 DebugAddExp를 서버에서 실행
	UFUNCTION(Server, Reliable)
	void ServerDebugAddExp(int32 Amount);
	
	// 자기 캐릭터 체력을 0으로 (멀티면 쓰러짐, 싱글이면 사망). 클라이언트에서 입력해도 서버에서 처리
	UFUNCTION(Exec)
	void DebugKillSelf();
	
	UFUNCTION(Server, Reliable)
	void ServerDebugKillSelf();

	/** 서버에서 개발자 모드 접근을 확인한 뒤 무적 상태를 변경한다. */
	void ToggleDebugInvulnerability();

	bool ToggleDebugNoDamage();
	bool IsDebugNoDamageEnabled() const;

	/** 체력 변화 없이 적중했을 때 Blueprint 피격 애니메이션을 재생한다. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDebugNoDamageHitReact(float AttemptedDamage);

	// 캐릭터 선택 테스트 (선택 화면 나오기 전까지). Index 는 DebugCharacterRoster 순서
	UFUNCTION(Exec)
	void DebugSelectCharacter(int32 Index);
	
	UFUNCTION(Exec)
	void DebugShowSelectedCharacter();

	/** 이 캐릭터 외형에서 해당 소켓에 붙는 무기의 크기 배율. 지정이 없으면 1.0 */
	float GetEquippedWeaponScale(const FName SocketName) const
	{
		const float* Found = EquippedWeaponScaleBySocket.Find(SocketName);
		return Found ? *Found : 1.0f;
	}

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** ASC 연결이 끝난 뒤. 체력과 사망 태그 구독을 여기서 건다. */
	virtual void OnAbilitySystemInitialized() override;

	/**
	 * 사망 연출을 시작할 때 모든 머신에서 불린다. 래그돌, 몽타주 같은 보이는 것은 BP 에서 붙인다.
	 * 이동 정지와 충돌 해제는 C++ 이 먼저 해 둔다.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "Death")
	void OnDeathStarted();
	
	/** 쓰러지거나 일어날 때 모든 머신에서 불린다. 쓰러진 자세, 남은 시간 UI 같은 보이는 것은 BP에서 붙인다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Downed")
	void OnDownedChanged(bool bDowned);

	/** 피격 경직 시작/종료 시 모든 머신에서 호출된다. 넉다운 여부는 IsStaggered와 State.KnockedDown 태그로 확인한다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Combat|Impact")
	void OnStaggerChanged(bool bStaggered);
	
	/** 속성 상태이상(화상·빙결·표식·약화)이 붙거나 떨어질 때 모든 머신에서 호출된다. 머리 위 아이콘 표시용. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Combat|Element")
	void OnElementStatusChanged(FGameplayTag StatusTag, bool bActive);
	
	/**
	* 체력이 줄었을 때 모든 머신에서 불린다. 히트 플래시, 추가형 움찔 모션 같은 보이는 것만 BP에서 붙인다.
	* 조작은 막지 않는다. 경직·넉다운은 OnStaggerChanged가 따로 처리한다.
	*/
	UFUNCTION(BlueprintImplementableEvent, Category = "Combat|HitReact")
	void OnHitReact(float DamageAmount);
	
	/** 무적 상태가 바뀔 때 모든 머신에서 불린다. 리스폰 보호 깜빡임 같은 보이는 것만 BP에서 붙인다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Combat|Invulnerable")
	void OnInvulnerableChanged(bool bInvulnerable);

	/** 거미줄 속박 시작/종료 시 모든 머신에서 호출된다. 탈출 입력 UI와 구속 연출은 BP에서 붙인다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Combat|Status")
	void OnWebBoundChanged(bool bWebBound);

	/** 쓰러진 뒤 사망까지 걸리는 시간 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Downed", meta = (ClampMin = "1.0", Units = "s"))
	float DownedDuration = 30.f;
	
	/** 쓰러질 때 재생할 몽타주. Auto Blend Out 을 끄고 마지막 누운 자세를 유지한다 (임시: 사망 몽타주와 같은 것) */
	UPROPERTY(EditDefaultsOnly, Category = "Downed")
	TObjectPtr<UAnimMontage> DownedMontage;

	/** Fall, Lie, GetUp 섹션을 가진 넉다운 연출 몽타주. */
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown") TObjectPtr<UAnimMontage> KnockdownMontage;
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown") FName KnockdownFallSection = "Fall";
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown") FName KnockdownLieSection = "Lie";
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown") FName KnockdownGetUpSection = "GetUp";
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown", meta = (ClampMin = "0.1")) float KnockdownFallPlayRate = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown", meta = (ClampMin = "0.1")) float KnockdownGetUpPlayRate = 1.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown") bool bLockControlDuringGetUp = true;
	/** 그로기(머리를 잡고 휘청이는) 연출 몽타주. 비워 두면 연출 없이 행동불가만 적용한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown") TObjectPtr<UAnimMontage> GroggyMontage;
	/** 서버가 정한 쓰러지는 방향(Yaw). Falling/Lying 동안 모든 머신에 적용한다. */
	UPROPERTY(ReplicatedUsing = OnRep_KnockdownFacingYaw)
	float KnockdownFacingYaw = 0.0f;
	UFUNCTION()
	void OnRep_KnockdownFacingYaw();
	/** 이번 넉다운에서 공중에 떠 있는 시간(초). 0이면 일반 쓰러짐. 서버가 정하고 복제한다. */
	UPROPERTY(Replicated) float KnockdownAirHangTime = 0.0f;
	/** 체공 뒤 착지해서 누워 있는 시간(초). 0보다 크면 누운 구간(Lie)을 이 시간에 맞춰 한 번 재생하고 일어나기로 자연스럽게 이어 간다. */
	UPROPERTY(Replicated) float KnockdownLandingLie = 0.0f;
	/** 넉다운이 새로 적용될 때마다 올라가는 번호. 이미 쓰러진 중에 다시 맞아도 모든 머신이 연출을 처음부터 다시 시작한다. */
	UPROPERTY(ReplicatedUsing = OnRep_KnockdownSerial) uint8 KnockdownSerial = 0;
	UFUNCTION()
	void OnRep_KnockdownSerial();
	/** 서버가 정한 쓰러지는 방향을 조종하는 클라이언트에 바로 적용한다. 멈춰 선 플레이어는 서버 회전이 복제되지 않아 방향이 안 바뀔 수 있다. */
	UFUNCTION(Client, Reliable) void ClientSetKnockdownFacing(float Yaw);
	/** 공중 체공 중 쓰러짐 몽타주를 멈추는 지점. Fall 섹션 길이의 비율(1이면 Fall 끝, 즉 완전히 누운 자세. 0.5면 반쯤 누운 자세). */
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown", meta = (ClampMin = "0.0", ClampMax = "1.0")) float KnockdownAirHoldFraction = 1.0f;
	/** 넉다운 단계가 바뀔 때 모든 머신에서 호출한다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Knockdown") void OnKnockdownPhaseChanged(EASKnockdownPhase Phase);

	/** 부활 시 쓰러짐 몽타주를 거꾸로 재생하는 속도 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Downed", meta = (ClampMin = "0.1"))
	float StandUpPlayRate = 1.5f;
	
	/** 공격 방향으로 도는 속도 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "90.0", Units = "deg/s"))
	float AttackTurnRate = 1440.0f;
	
	// 회전 시작 직후 남은 가속도로 회전이 취소되지 않도록 검사를 미루는 시간 (임시)
	UPROPERTY(EditDefaultsOnly, Category="Movement")
	float TurnCancelGraceTime = 0.15f;

	/**
	 * 캐릭터 외형별 장착 무기 크기 배율. 키는 무기 소켓 이름(아이템 정의의 EquippedSocketName).
	 * 지정이 없으면 1.0. 무기 BP 크기에 곱해진다. 체격이 다른 외형에서 무기가 몸을 뚫을 때 줄이는 용도 (임시값)
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Equipment")
	TMap<FName, float> EquippedWeaponScaleBySocket;
	
	/**
	 * 외형 메시(EquipmentAttach 태그 메시)에 넣을 메시. Soft 참조라 로스터가 로드돼도 같이 로드되지 않는다.
	 * 비어 있으면 BP 컴포넌트에 지정된 메시를 그대로 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<USkeletalMesh> VisualMeshAsset;

	/** 외형 메시에 넣을 애님 BP (리타겟 ABP). 애님 BP도 리타게터 → IK Rig → 미리보기 메시로 외형을 끌고 오므로 Soft로 둔다. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftClassPtr<UAnimInstance> VisualAnimClass;
	
	/** 부활에 걸리는 시간 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Downed", meta = (ClampMin = "0.1", Units = "s"))
	float ReviveDuration = 5.f;

	/** 부활 시 회복하는 체력 비율 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Downed", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float ReviveHealthRatio = 0.3f;

	/** 부활을 시작하고 유지할 수 있는 거리 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Downed", meta = (ClampMin = "50.0", Units = "cm"))
	float ReviveRange = 250.f;
	
	/** F 일괄 줍기 반경. 기본값은 회피 거리(400)의 2.5배를 지름으로 하는 원 */
	UPROPERTY(EditDefaultsOnly, Category = "Item", meta = (ClampMin = "0.0", Units = "cm"))
	float BulkPickupRadius = 500.f;

	/** 부활이 시작되거나 끝날 때(완료/취소) 모든 머신에서 불린다. 진행 바 같은 UI는 BP에서 붙인다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Downed")
	void OnBeingRevivedChanged(bool bRevivedNow);
	
	/** 캐릭터 전용 입력 매핑 (부활 F키). 공용 IMC_Default 와 별도로 추가한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> CharacterMappingContext;

	/** 부활 입력 */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> ReviveAction;
	
	/* 관전 중 다음 파티원 화면으로 넘기기 (좌클릭) */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> SpectateNextAction;

	/** WebBound 상태일 때만 직접 서버 RPC로 전달하는 탈출 입력이다. 일반 GAS 입력에는 넣지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> BreakFreeAction;

	/** IA_BreakFree를 포함한 별도 Mapping Context다. 일반 전투 입력과 분리한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> BreakFreeMappingContext;
	
	/** 이 값보다 작은 피해는 피격 연출을 생략한다 (도트 피해 등으로 매 틱 깜빡이지 않게, 임시) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitReact", meta = (ClampMin = "0.0"))
	float HitReactMinDamage = 1.0f;

	/** 피격 연출 최소 간격(초). 여러 마리에게 동시에 맞아도 과하게 반복되지 않게 (임시) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitReact", meta = (ClampMin = "0.0", Units = "s"))
	float HitReactCooldown = 0.15f;
	
	/** 맞은 본인 화면 가장자리에 띄우는 붉은 효과 위젯. 비워 두면 효과 없음 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback")
	TSubclassOf<UUserWidget> HitVignetteWidgetClass;
	
	/** 맞았을 때 본인에게만 들리는 피격음. 비워 두면 소리 없음 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback")
	TObjectPtr<USoundBase> HitSound;
	
	/** 도트 피해(화상 등 주기 피해)일 때 피격음. 비어 있으면 HitSound를 쓴다. 우선순위를 일반 피격음과 따로 조절하려고 분리 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback")
	TObjectPtr<USoundBase> DotHitSound;

	/** 도트 피해(화상 등 주기 피해)일 때 피격음 볼륨 배율 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DotHitSoundVolume = 0.4f;
	
	/** 보스한테 맞았을 때 맞은 본인 화면에 재생할 카메라 쉐이크. 비워 두면 생략 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback")
	TSubclassOf<UCameraShakeBase> BossHitCameraShake;
	
	/** 강경직 이상(Heavy, Knockdown)에 맞았을 때 입력을 전부 막는 시간 (임시값). 0이면 막지 않음 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", Units = "s"))
	float BossHitLockDuration = 0.3f;
	
	/** 잡몹한테 맞았을 때 공격·스킬을 막는 시간 (임시값). 이동·회피는 막지 않는다. 0이면 막지 않음 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", Units = "s"))
	float MobHitAttackLockDuration = 0.1f;

	/** 붉은 효과가 완전히 사라질 때까지 걸리는 시간 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.05", Units = "s"))
	float HitVignetteDuration = 0.4f;
	
	/** 최대 체력 대비 이 비율 이하 피해는 가장 약한 효과 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HitFeedbackSmallDamageRatio = 0.03f;

	/** 최대 체력 대비 이 비율 이상 피해는 가장 강한 효과 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HitFeedbackLargeDamageRatio = 0.3f;

	/** 가장 약한 피해일 때 붉은 테두리 투명도 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HitVignetteMinOpacity = 0.25f;

	/** 도트 피해일 때 붉은 테두리 투명도. 0이면 띄우지 않는다 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DotHitVignetteOpacity = 0.0f;

	/** 가장 약한 보스 피격일 때 흔들림 세기 배율. 가장 강하면 1 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BossHitShakeMinScale = 0.4f;
	
	/** 보스 피격으로 화면이 흔들리는 동안 모션 블러를 끄는 시간 (임시값). 쉐이크 길이와 맞춘다 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", Units = "s"))
	float HitShakeBlurOffDuration = 0.25f;
	
	/** 강경직 이상(Heavy, Knockdown)에 맞았을 때 내 캐릭터 애니메이션을 멈추는 시간 (임시값). 0이면 멈추지 않음 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|HitFeedback", meta = (ClampMin = "0.0", Units = "s"))
	float ImpactHitStopDuration = 0.08f;
	
	// 레벨업 순간 호출 (서버, 클라 모두). 화면 문구 같은 보이는 것은 BP에서 붙인다.
	UFUNCTION(BlueprintImplementableEvent, Category = "Progression")
	void OnLevelUp(int32 NewLevel);

private:
	bool bTurningToYaw = false;
	float TurnTargetYaw = 0.0f;
	float TurnStartTime = 0.0f;
	
	/** 서버에서 이 캐릭터가 추가한 무적 태그 한 개만 추적한다. */
	bool bDebugGodEnabled = false;

	bool bDebugNoDamageEnabled = false;

	void InitAbilitySystemFromPlayerState();
	void UnbindDeathDelegates();
	
	/** 외형 메시와 애님 BP를 비동기로 불러온다. 모든 머신에서 각자 부른다. */
	void LoadVisualMeshAsync();

	/** 비동기 로드가 끝나면 외형 메시에 적용한다. 서버는 먼저 붙은 무기를 외형 손으로 옮긴다. */
	void OnVisualMeshLoaded();

	/** 로드 중인 외형 에셋 핸들. 캐릭터가 사라질 때 취소한다. */
	TSharedPtr<FStreamableHandle> VisualMeshLoadHandle;

	/**
	 * 서버 전용. 체력이 0 이 되면 ASC 에 GameplayEvent.Death 를 보낸다. Lyra 와 같다.
	 * 이벤트를 받은 사망 어빌리티가 StartDeath → 연출 → FinishDeath 를 진행한다.
	 * 어빌리티가 부여돼 있지 않으면 연출 없이 두 단계를 바로 실행한다.
	 */
	void HandleHealthChanged(const FOnAttributeChangeData& Data);
	
	/** 모든 머신에서 체력 감소를 보고 피격 연출을 트리거한다. */
	void HandleHealthChangedForHitReact(const FOnAttributeChangeData& Data);
	bool TryConsumeHitReactCooldown(float HitStrength);

	FDelegateHandle HitReactHealthHandle;
	double LastHitReactTime = -1.0;
	
	/** 본인 화면에 피격 가장자리 효과를 켠다 (로컬 플레이어 전용) */
	void PlayLocalHitVignette(float Opacity);
	/** 피격 가장자리 효과를 서서히 투명하게 만든다 */
	void TickHitVignetteFade();
	
	/** 피격음을 본인 화면에서만 재생한다. bPeriodic 이면 도트 피해라 작게 낸다. */
	void PlayLocalHitSound(bool bPeriodic);

	/** 맞은 본인 화면에서만 피격음·붉은 테두리·보스 흔들림을 낸다. Strength는 피해 크기(0~1) */
	void PlayLocalHitFeedback(bool bPeriodic, float Strength, bool bBossHit);

	/** 서버 → 맞은 본인 클라이언트. 도트 여부·피해 크기·보스 여부는 서버만 알 수 있어서 서버가 정해 보낸다. */
	UFUNCTION(Client, Unreliable)
	void ClientPlayHitFeedback(bool bPeriodic, float Strength, bool bBossHit);

	/** 서버 전용. 맞은 본인에게 피격 피드백을 보낸다. 본인이 서버(리슨 호스트)면 바로 재생한다. */
	void SendHitFeedback(bool bPeriodic, float Strength, bool bBossHit);
	
	/** 서버 → 맞은 본인 클라이언트. 강경직 이상 피격일 때 내 캐릭터 애니메이션만 잠깐 멈춘다. */
	UFUNCTION(Client, Unreliable)
	void ClientPlayImpactHitStop(float Duration);

	/** 서버 전용. 피해량을 최대 체력 대비 비율로 바꿔 0~1 강도로 만든다. */
	float ComputeHitFeedbackStrength(float Damage) const;
	
	/** 서버 전용. 이번 체력 감소가 보스(StaggerResistance = Boss) 공격인지 */
	bool IsHitFromBoss(const FOnAttributeChangeData& Data) const;
	
	/** 서버 전용. 보스 피격 입력 제한을 걸거나 시간을 다시 시작한다. */
	void ApplyBossHitLock();

	/** 서버 전용. 보스 피격 입력 제한을 푼다. */
	void ClearBossHitLock();

	FTimerHandle BossHitLockTimerHandle;
	bool bBossHitLocked = false;
	
	/** 서버 전용. 잡몹 피격 공격 제한을 건다. 이미 걸려 있으면 시간을 늘리지 않는다. */
	void ApplyMobHitAttackLock();

	/** 서버 전용. 잡몹 피격 공격 제한을 푼다. */
	void ClearMobHitAttackLock();

	FTimerHandle MobHitAttackLockTimerHandle;
	bool bMobHitAttackLocked = false;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> HitVignetteWidget;
	FTimerHandle HitVignetteTimerHandle;
	double HitVignetteStartTime = 0.0;
	/** 이번 붉은 테두리가 시작한 투명도. 여기서 0까지 서서히 줄어든다 */
	float HitVignetteStartOpacity = 1.0f;

	/** 사망 태그가 붙거나 떨어졌을 때. 모든 머신에서 불린다. */
	void HandleDeadTagChanged(const FGameplayTag Tag, int32 NewCount);

	/** 이 머신에서 보이는 사망 처리. 서 있던 자리에 멈추고 더는 부딪히지 않는다. */
	void ApplyLocalDeath();

	/** ApplyLocalDeath 를 되돌린다. 사망 태그가 새 몸에 잘못 걸렸다가 떨어질 때 쓴다. */
	void RestoreFromDeath();

	/** 죽은 몸을 발밑 경사에 맞춰 기울인다. 죽는 동작은 수평 바닥에 눕게 만들어져 있어 비탈에서는 오르막 쪽 몸이 땅에 묻힌다.
	 *  죽는 순간 발 둘레 바닥 높이를 한 번 재서 평면을 맞추고, 쓰러지는 동안 메시를 그 평면 쪽으로 기울인다.
	 *  보이는 것만 바꾸므로 각 머신이 따로 계산하고 데디케이티드 서버는 하지 않는다. 끄기: as.Player.DeathSlopeAlign 0 */
	void StartDeathSlopeAlign();
	void TickDeathSlopeAlign();
	/** 기울이던 것을 멈추고 메시를 죽기 전 자리로 되돌린다. */
	void StopDeathSlopeAlign();

	FTimerHandle DeathSlopeAlignTimerHandle;
	FTransform DeathSlopeMeshFrom = FTransform::Identity;
	FTransform DeathSlopeMeshTo = FTransform::Identity;
	double DeathSlopeAlignStartTime = 0.0;
	float DeathSlopeAlignDelay = 0.f;
	float DeathSlopeAlignDuration = 0.f;
	bool bDeathSlopeMeshMoved = false;
	
	/** 서버 전용. 사망 이벤트로 사망 어빌리티를 켠다. 어빌리티가 없으면 연출 없이 바로 사망 처리한다. */
	void RequestDeath(const FGameplayEventData& Payload);

	/** 쓰러짐 태그가 붙거나 떨어졌을 때. 모든 머신에서 불린다. */
	void HandleDownedTagChanged(const FGameplayTag Tag, int32 NewCount);

	/** 피격 경직 태그가 붙거나 떨어졌을 때. 모든 머신에서 이동과 연출을 맞춘다. */
	void HandleStaggeredTagChanged(const FGameplayTag Tag, int32 NewCount);
	
	/** 보스 피격 입력 제한 태그가 붙거나 떨어졌을 때. 붙는 순간 진행 중인 이동을 멈춘다. */
	void HandleHitLockedTagChanged(const FGameplayTag Tag, int32 NewCount);
	
	/** 진행 중인 이동만 멈추고, 우클릭 홀드는 살려 둔다. 막힘이 풀리면 홀드한 방향으로 다시 움직인다. */
	void StopMovementKeepHeldMove();
	bool StartKnockback(const FVector& Direction, float Distance, float Height, float Duration,
		float InitialSeparationDistance, bool bReplaceActiveKnockback, FName ReplacementSourceName = NAME_None);

	void ApplyImpactReactionInternal(const FASCombatImpactContext& ImpactContext, bool bForcedGrabKnockdown,
		float ForcedLyingDuration = 0.0f);
	void BindZombieGrabEvents(UAbilitySystemComponent& ASC);
	void UnbindZombieGrabEvents(UAbilitySystemComponent& ASC);
	void HandleZombieGrabbedChanged(FGameplayTag Tag, int32 Count);
	void HandleZombieThrownChanged(FGameplayTag Tag, int32 Count);
	void ClearZombieGrabImmunity();
	void ClearZombieGrabState();
	void FinishZombieGrab(float ImmunityDuration);
	void StartZombieGrabRecovery(float RecoveryTail);
	void FinishZombieGrabRecovery();
	void ClearZombieGrabRecovery();
	void TickZombieGrabLift();
	void ClearZombieThrow();
	void ResolveZombieThrowLanding();
	void PlayZombieThrowGetUp();

	void StopZombieGrabStruggle();
	float PlaySynchronizedZombieMontage(UAnimMontage* Montage, float Rate, float StartServerTime);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayZombieGrabStruggle(UAnimMontage* Montage, float StartServerTime);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayZombieGrabHeldPose(UAnimMontage* Montage, float Rate, float StartServerTime);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayZombieGrabSlamDescent(float Duration, float StartServerTime, FVector FloorPoint,
		FVector FloorNormal, float TorsoDepth);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastReleaseZombieGrab(bool bThrown, UAnimMontage* Montage, float Rate, float StartServerTime,
		float FacingYaw, float VisualPitchDegrees, bool bSlammed);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastClearZombieThrowPresentation();

	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayZombieThrowGetUp(UAnimMontage* Montage, float Duration, float StartServerTime);

	void SetZombieThrowMeshRotation(const FRotator& Rotation);

	FDelegateHandle ZombieGrabbedChangedHandle;
	FDelegateHandle ZombieThrownChangedHandle;
	FTimerHandle ZombieGrabImmunityTimer;
	FTimerHandle ZombieGrabRecoveryTimer;
	FTimerHandle ZombieGrabLiftTimer;
	TWeakObjectPtr<AActor> ZombieGrabSource;
	TWeakObjectPtr<UAnimMontage> LocalZombieGrabMontage;
	FVector ZombieSlamStartOffset = FVector::ZeroVector;
	FVector ZombieSlamLandingOffset = FVector::ZeroVector;
	FVector ZombieSlamImpactPoint = FVector::ZeroVector;
	FVector ZombieSlamSurfaceNormal = FVector::UpVector;
	float ZombieSlamTorsoDepth = 0.0f;
	float ZombieSlamStartServerTime = 0.0f;
	float ZombieSlamDescentDuration = 0.0f;
	double ZombieSlamStartPelvisHeight = 0.0;
	bool bLocalZombieSlamDescending = false;
	bool bApplyingZombieSlamDamage = false;
	bool bZombieGrabReleaseGrounded = false;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PendingZombieThrowGetUpMontage;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> LocalZombieThrowGetUpMontage;
	TOptional<FRotator> SavedZombieThrowMeshRotation;
	FGameplayEffectSpecHandle ZombieThrowLandingEffect;
	FVector ZombieThrowOrigin = FVector::ZeroVector;
	FVector ZombieThrowDirection = FVector::ZeroVector;
	float ZombieThrowKnockdownDuration = 0.0f;
	float PendingZombieThrowRecoveryTail = 0.0f;
	float ZombieGrabRecoveryTail = 0.0f;
	FVector ZombieGrabLiftStart = FVector::ZeroVector;
	FVector ZombieGrabLiftOffset = FVector::ZeroVector;
	double ZombieGrabLiftStartTime = 0.0;
	float ZombieGrabLiftDuration = 0.0f;
	TOptional<ECollisionEnabled::Type> SavedZombieGrabCollision;
	bool bZombieGrabImmunityActive = false;
	bool bZombieGrabRecoveryActive = false;
	
	void HandleKnockdownPhaseTagChanged(const FGameplayTag Tag, int32 NewCount);
	void HandleKnockdownPhaseTransition();
	void ClearKnockdownPhase(bool bRemoveReactionTags, bool bStopMontage);
	float GetKnockdownSectionDuration(FName SectionName, float PlayRate) const;
	void UpdateKnockdownPresentation();

	/** 무적 태그가 붙거나 떨어졌을 때. 모든 머신에서 불린다. 치트 무적은 제외한다. */
	void HandleInvulnerableTagChanged(const FGameplayTag Tag, int32 NewCount);
	
	/** 거미줄 속박 태그가 붙거나 떨어졌을 때. 모든 머신에서 이동과 연출을 맞춘다. */
	void HandleWebBoundTagChanged(const FGameplayTag Tag, int32 NewCount);
	
	/** 빙결 태그가 붙거나 떨어졌을 때. 모든 머신에서 이동을 멈추고 애니메이션을 정지한다. */
	void HandleFrozenTagChanged(const FGameplayTag Tag, int32 NewCount);
	
	/** 속성 상태이상 태그(화상·빙결·표식·약화)가 붙거나 떨어졌을 때. OnElementStatusChanged를 부른다. */
	void HandleElementStatusTagChanged(const FGameplayTag Tag, int32 NewCount);
	void OnBreakFreePressed();

	UFUNCTION(Server, Reliable)
	void ServerSubmitBreakFreeInput();

	/** 서버 전용. 경직/넉다운 태그를 제거한다. */
	void ClearImpactReaction();

	/** 서버 전용. 연속 경직 보호 태그를 제거한다. */
	void ClearStaggerProtection();

	/** 로컬 타격 정지 타이머가 끝나면 멈췄던 공격 몽타주만 다시 재생한다. */
	void ResumeMeleeHitStop();
	
	/** 로컬 전용. 피격 히트스탑 타이머가 끝나면 멈췄던 메시 애니메이션을 다시 재생한다. */
	void ResumeImpactHitStop();

	/** 서버에서만 Monster Target Registry 등록 상태를 사망/쓰러짐 상태와 맞춘다. */
	void RefreshMonsterTargetingRegistration();

	FDelegateHandle DownedTagChangedHandle;
	FDelegateHandle StaggeredTagChangedHandle;
	FDelegateHandle HitLockedTagChangedHandle;
	FDelegateHandle KnockdownFallingTagChangedHandle;
	FDelegateHandle KnockdownLyingTagChangedHandle;
	FDelegateHandle KnockdownGettingUpTagChangedHandle;
	FDelegateHandle KnockdownGroggyTagChangedHandle;
	FDelegateHandle InvulnerableTagChangedHandle;
	FDelegateHandle WebBoundTagChangedHandle;
	FDelegateHandle FrozenTagChangedHandle;
	TMap<FGameplayTag, FDelegateHandle> ElementStatusTagHandles;
	FTimerHandle BleedOutTimerHandle;
	FTimerHandle ImpactReactionTimerHandle;
	FTimerHandle KnockdownPhaseTimerHandle;
	FTimerHandle KnockdownAirHoldTimerHandle;
	FTimerHandle KnockdownAirResumeTimerHandle;
	EASKnockdownPhase LocalKnockdownPhase = EASKnockdownPhase::None;
	FASKnockdownTiming ActiveKnockdownTiming;
	FTimerHandle StaggerProtectionTimerHandle;
	FTimerHandle MeleeHitStopTimerHandle;
	FTimerHandle ImpactHitStopTimerHandle;
	/** 로컬 전용. 피격 히트스탑으로 메시 애니메이션을 멈춰 둔 상태인지 */
	bool bImpactHitStopActive = false;
	TWeakObjectPtr<AASBossSpiderWebTrap> ActiveWebTrap;
	TWeakObjectPtr<UAnimInstance> HitStopAnimInstance;
	TWeakObjectPtr<UAnimMontage> HitStopMontage;
	
	/** 아이템 사용 몽타주가 끝나거나 끊겼을 때 */
	void HandleItemUseMontageEnded(UAnimMontage* Montage, bool bInterrupted);

	/** 아이템 사용 상태 해제: 태그 제거, 무기 다시 보이기 */
	void FinishItemUse();

	/** 장착 무기를 이 머신 화면에서만 숨기거나 보인다. 장비 데이터는 건드리지 않는다. */
	void SetEquippedWeaponVisible(bool bVisible);

	/** 지금 재생 중인 아이템 사용 몽타주 */
	TWeakObjectPtr<UAnimMontage> ActiveItemUseMontage;
	
	/** 이번 아이템 동작이 이동을 잠갔는가 (State.ItemUseLocked) */
	bool bItemUseLocksMovement = false;
	
	/** 돌진 넉백 착지 때 물체 위에 올라갔는지 검사할지. 서버 전용 */
	bool bCheckKnockbackLanding = false;

	/** 돌진 넉백을 시작한 순간의 발 위치 */
	FVector KnockbackStartFeet = FVector::ZeroVector;

	/** 서버 전용. 부활 시작 / 취소 / 진행 확인 */
void StartRevive(AASPlayerCharacter* Reviver);
	void CancelRevive();
	void TickRevive();

	UFUNCTION()
	void OnRep_BeingRevived();

	UPROPERTY(ReplicatedUsing = OnRep_BeingRevived)
	bool bBeingRevived = false;

	/** 서버 전용. 지금 부활시키는 중인 파티원 */
	TWeakObjectPtr<AASPlayerCharacter> ActiveReviver;

	FTimerHandle ReviveTickTimerHandle;

	/** 사망 예정 서버 시각. 쓰러질 때와 부활 취소로 타이머가 다시 돌 때 서버가 정한다 */
	UPROPERTY(Replicated)
	float BleedOutEndServerTime = 0.f;

	/** 부활받는 동안 멈춘 남은 시간. 0 이상이면 멈춘 상태, -1 이면 진행 중 */
	UPROPERTY(Replicated)
	float BleedOutPausedRemaining = -1.f;

	/** 부활 시작 서버 시각 (진행률 계산용) */
	UPROPERTY(Replicated)
	float ReviveStartServerTime = 0.f;

	UPROPERTY(Replicated)
	float ActiveReviveDuration = 0.f;
	
	/** 지금 나를 부활시키는 파티원 (UI용으로 복제). 서버 판정은 ActiveReviver를 쓴다 */
	UPROPERTY(Replicated)
	TObjectPtr<AASPlayerCharacter> ReplicatedReviver;
	
	/** 모든 머신. 부활 동작을 재생 중인 부활자. 취소 시 ReplicatedReviver가 먼저 비워져서 따로 기억한다 */
	TWeakObjectPtr<AASPlayerCharacter> ReviverAnimTarget;
	
	/** 서버 전용. Revive()가 OnRep_BeingRevived를 부르는 동안만 true (완료/취소 구분용) */
	bool bReviveCompleting = false;

	/** 모든 머신. 부활 시작·종료에 맞춰 부활자의 몽타주를 재생하거나 일어나기 섹션으로 넘긴다 */
	void UpdateReviverAnimation();
	
	/** 누운 자세. 서버가 정하고 복제한다 */
	UPROPERTY(ReplicatedUsing = OnRep_LyingDown)
	bool bLyingDown = false;

	/** 누운 자세가 바뀌면 모든 머신에서 쓰러짐/일어서기 애니메이션을 처리한다 */
	UFUNCTION()
	void OnRep_LyingDown();

	/** 일어서기(거꾸로 재생)가 끝나면 쓰러짐 몽타주를 정리한다 */
	void FinishStandUp();

	FTimerHandle StandUpTimerHandle;

	/** 서버와 맞춘 현재 시각. 클라이언트도 서버 기준으로 계산하기 위해 쓴다 */
	float GetServerTimeSeconds() const;
	
	/** 로컬: F키. 가까운 쓰러진 파티원을 찾아 서버에 부활을 요청한다. */
	void OnRevivePressed();
	AASPlayerCharacter* FindReviveTarget() const;

	UFUNCTION(Server, Reliable)
	void ServerRequestRevive(AASPlayerCharacter* Target);
	
	/** F 키에서 부활 대상이 없을 때. 주변 일반(Uncommon) 등급 드롭 아이템을 한 번에 줍는다. 무기는 제외한다. */
	UFUNCTION(Server, Reliable)
	void ServerPickupNearbyUncommonItems();

	/** 서버 전용. 부활시키는 사람이 어빌리티를 쓰면 부활 취소 */
	void HandleReviverAbilityActivated(UGameplayAbility* Ability);

	/** 서버 전용. 부활시키는 사람 정보와 구독을 정리한다. */
	void ClearReviver();

	TWeakObjectPtr<UAbilitySystemComponent> ReviverAbilitySystem;
	FDelegateHandle ReviverAbilityActivatedHandle;
	
	/* 로컬: 좌클릭. 사망(관전) 중이면 서버에 다음 파티원 관전을 요청한다. */
	void OnSpectateNextPressed();
	
	UFUNCTION(Server, Reliable)
	void ServerRequestSpectateNext();
	
	// 성장 컴포넌트(PlayerState) 레벨업 이벤트 구독. ASC 연결 때 걸고 EndPlay에서 푼다
	void BindProgressionDelegates();
	void UnbindProgressionDelegates();
	
	UFUNCTION()
	void HandleLevelChanged(int32 NewLevel);

	FDelegateHandle HealthChangedHandle;
	FDelegateHandle DeadTagChangedHandle;

	/** FinishDeath 가 두 번 불려도 게임모드에 한 번만 알리기 위한 표시. 서버만 쓴다. */
	bool bDeathFinished = false;

	/**
	 * 무기를 몸에 다는 컴포넌트. 인벤토리(컨트롤러)가 인터페이스로 이 컴포넌트를 찾아 장착을 맡긴다.
	 * 이 컴포넌트는 장착 상태와 액터 부착만 맡고, 공격 어빌리티는 기본 AbilitySet이 소유한다.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASEquipmentComponent> EquipmentComponent;
	
	/** 내 캐릭터 발밑 원. 내가 조종하는 캐릭터일 때만 보인다. 머티리얼·크기는 BP에서 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDecalComponent> FootRingDecal;

	/** 내가 조종하는 캐릭터면 발밑 원을 켜고, 아니면 끈다 */
	void UpdateFootRingVisibility();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASOverheadActivityComponent> OverheadActivityComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASOverheadHealthBarComponent> OverheadHealthBarComponent;

	/** 서버 Target Registry에 이 Pawn을 범용 몬스터 Primary 타깃으로 등록한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mass|Monster|Targeting", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASMonsterTargetableComponent> MonsterTargetableComponent;

	/**
	 * 이 캐릭터가 처음부터 갖는 어빌리티(회피, 스킬). BP 자식에서 지정한다.
	 * 부여는 PlayerState 가 한 번만 하므로 리스폰해도 중복되지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "GAS")
	TObjectPtr<const UASAbilitySet> DefaultAbilitySet;
	
	/*
	 * 이 캐릭터의 기본 스탯, 성장 데이터. BP 자식에서 지정한다.
	 * 캐릭터 선택 기능이 생기면 게임모드가 PlayerState에 먼저 정해 주고, 이 값은 대체값이 된다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Character")
	TObjectPtr<const UASCharacterDefinition> CharacterDefinition;
	
	// DebugSelectCharacter가 쓰는 캐릭터 목록 (테스트용)
	UPROPERTY(EditDefaultsOnly, Category = "Character|Debug")
	TObjectPtr<const UASCharacterRoster> DebugCharacterRoster;
	
	// 레벨업 이펙트, 사운드 (리소스 나오면 BP에서 지정, 비어있으면 생략)
	UPROPERTY(EditDefaultsOnly, Category = "Progression|LevelUp")
	TObjectPtr<UNiagaraSystem> LevelUpEffect;
	
	UPROPERTY(EditDefaultsOnly, Category = "Progression|LevelUp")
	TObjectPtr<USoundBase> LevelUpSound;
	
	// 부활해서 일어설 때 이펙트. 비어 있으면 생략
	UPROPERTY(EditDefaultsOnly, Category = "Downed")
	TObjectPtr<UNiagaraSystem> ReviveEffect;
	
	/** 부활해서 일어설 때 소리. 비어 있으면 생략 */
	UPROPERTY(EditDefaultsOnly, Category = "Downed")
	TObjectPtr<USoundBase> ReviveSound;
	
	/** 부활시키는 쪽 동작 몽타주. 섹션 Kneel → Loop(반복) → Stand. 비어 있으면 생략 */
	UPROPERTY(EditDefaultsOnly, Category = "Downed")
	TObjectPtr<UAnimMontage> ReviverMontage;

	/** 부활이 끝나거나 취소될 때 넘어갈 일어나기 섹션 이름 */
	UPROPERTY(EditDefaultsOnly, Category = "Downed")
	FName ReviverStandSection = TEXT("Stand");
};
