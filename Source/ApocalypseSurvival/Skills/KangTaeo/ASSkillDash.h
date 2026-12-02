#pragma once

#include "CoreMinimal.h"
#include "Skills/ASSkillAbility.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/EngineTypes.h"
#include "ASSkillDash.generated.h"

class UAbilityTask_ApplyRootMotionMoveToForce;

/*
 * 강태오 Q 브레이크러시: 조준 방향으로 돌진하며 적을 뚫고 지나감
 * 경로에 있던 적 모두에게 피해 (한 적은 한 번만), 벽에 막히거나 거리 끝에 도착하면 정지
 * 돌진 중에는 Pawn 충돌을 꺼서 Actor 몬스터 몸을 통과 (Mass 몸체는 루트모션 중 원래 무시됨)
 * 무적은 돌진 중에만 (사용 후 무적 없음)
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASSkillDash : public UASSkillAbility
{
	GENERATED_BODY()
	
public:
	UASSkillDash();
	
	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility,
		bool bWasCancelled) override;
	
protected:
	virtual void OnSkillEffect_Implementation() override;
	virtual void ApplySkillStats(const FASSkillStatsRow& Stats) override;
	virtual FASSkillIndicatorSettings GetIndicatorSettings_Implementation() const override;

	//End 섹션 재생이 끝나면 스킬 종료
	virtual void OnMontageCompleted() override;
	
	//돌진 거리
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Dash", meta=(ClampMin="0.0", Units="cm"))
	float DashDistance = 600.0f;
	
	//돌진에 걸리는 시간
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Dash", meta=(ClampMin="0.0", Units="s"))
	float DashDuration = 0.25f;
	
	//충돌 판정 반경
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Dash", meta=(ClampMin="0.0", Units="cm"))
	float DashHitRadius = 60.0f;
	
	//돌진하는 동안만 무적 (멈추는 순간 해제, 착지 동작 중에는 무적 아님)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Dash")
	bool bInvulnerableWhileDashing = true;

	//돌진 연출 GE (Has Duration + Gameplay Cue 태그, 예: GE_Taeo_BreakRush_FX). 돌진 시작에 서버에서 자신에게 적용
	//큐(GC_Taeo_BreakRush)가 GE 동안 트레일을 붙였다가 GE가 끝나면 끔 (오버클록 잔상과 같은 방식). 비우면 없음
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Dash|FX")
	TSubclassOf<UGameplayEffect> DashCueEffect;

	//돌진이 멈추면 이 몽타주 섹션(착지 동작)으로 점프 (섹션이 없으면 바로 종료)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Dash|Animation")
	FName DashEndSection = TEXT("End");
private:
	//돌진 도착 또는 시간 초과
	UFUNCTION()
	void OnDashFinished();

	//돌진 중 일정 간격으로 지나온 구간의 적에게 피해 (서버만, 멈추지 않고 관통)
	void ApplyDashPathDamage();
	
	//돌진 정지 후 스킬 종료
	void StopDash();
	
	UPROPERTY()
	TObjectPtr<UAbilityTask_ApplyRootMotionMoveToForce> DashTask;
	
	FTimerHandle DashHitTimerHandle;
	
	FVector LastSweepLocation = FVector::ZeroVector;
	
	bool bDashStopped = false;

	//End 섹션 재생 중 (끝나면 스킬 종료)
	bool bPlayingEndSection = false;

	//End 섹션으로 점프 성공하면 true
	bool TryPlayEndSection();

	//돌진·착지 동안 이동 방향으로 몸이 돌지 않게 잠금 (우클릭 이동 명령 무시), 스킬 끝나면 복구
	void LockRotation();
	void UnlockRotation();

	bool bRotationLocked = false;
	bool bSavedOrientRotationToMovement = false;
	bool bSavedUseControllerDesiredRotation = false;

	//돌진 동안 캡슐이 Pawn(몬스터·플레이어 몸)을 막지 않게 함, 정지하면 복구
	void IgnorePawnCollision();
	void RestorePawnCollision();

	bool bPawnCollisionIgnored = false;
	TEnumAsByte<ECollisionResponse> SavedPawnResponse = ECR_Block;

	//돌진 중 무적 태그 (State.Invulnerable.Dodge, 서버·내 화면 모두 로컬로 붙였다 뗌)
	void AddDashInvulnerability();
	void RemoveDashInvulnerability();

	bool bDashInvulnerable = false;
	
	FASCombatTargetHitSet DashHitTargets;
};
