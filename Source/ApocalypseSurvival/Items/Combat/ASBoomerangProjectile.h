#pragma once

#include "CoreMinimal.h"
#include "Skills/Projectile/ASSkillProjectileActor.h"
#include "ASBoomerangProjectile.generated.h"

class USceneComponent;

/**
 * 도끼 던지기용 부메랑 투사체.
 * OutDistance만큼 앞으로 날아간 뒤 던진 사람에게 돌아온다. 갈 때와 올 때 지나가는 적을 각각 한 번씩 맞힌다.
 * 이동·판정은 서버가 하고, 클라이언트는 복제된 속도로 따라 난다.
 * 보이는 것(Niagara 등)은 BP 자식에서 SpinPivot 아래에 붙인다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASBoomerangProjectile : public AASSkillProjectileActor
{
	GENERATED_BODY()

public:
	AASBoomerangProjectile();
	virtual void Tick(float DeltaSeconds) override;

	/** 서버 전용. InitProjectile 다음, FinishSpawning 전에 호출한다. */
	void SetOutDistance(float InOutDistance);

protected:
	virtual void BeginPlay() override;
	
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 보이는 것을 붙이는 회전 축. 모든 화면에서 계속 돈다 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SpinPivot;

	/** 초당 회전 각도 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Boomerang", meta = (Units = "deg"))
	float SpinDegreesPerSecond = 1080.0f;

	/** 던진 사람과 이 거리 안에 들어오면 받은 것으로 보고 사라진다 (임시값) */
	UPROPERTY(EditDefaultsOnly, Category = "Boomerang", meta = (ClampMin = "0.0", Units = "cm"))
	float CatchDistance = 80.0f;

private:
	/** 서버 전용. 돌아오기 시작한다. 올 때 다시 맞힐 수 있게 맞힌 기록을 비운다. */
	void StartReturn();

	float OutDistance = 800.0f;
	bool bReturning = false;
	FTimerHandle ReturnTimerHandle;
	
	/** 모든 화면. 던진 사람의 손 무기를 숨긴다. */
	void HideThrowerWeapon();

	/** 모든 화면. 같은 사람의 다른 부메랑이 없으면 숨긴 손 무기를 다시 보이게 한다. */
	void RestoreThrowerWeapon();

	/** 이 부메랑이 숨긴 손 무기 */
	TWeakObjectPtr<AActor> HiddenWeaponActor;
};