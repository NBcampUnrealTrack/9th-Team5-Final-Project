#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Skills/Indicator/ASSkillIndicatorTypes.h"
#include "ASSkillRangeIndicatorActor.generated.h"

class APawn;
class UPostProcessComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * 스킬 조준 중 바닥에 범위를 표시하는 로컬 전용 액터 (복제 안 함)
 * 포스트 프로세스 머티리얼(M_PP_SkillIndicator) 하나로 사거리 원과 실제 범위(원·부채꼴·직선)를 함께 그림
 * 데칼과 달리 높이 차이에 끊기지 않고, 캐릭터(커스텀 스텐실)와 벽(노멀)은 머티리얼에서 제외함
 * 본인 화면에서만 생성하고 매 프레임 시전자와 커서를 따라감
 * 색·투명도는 BP 자식에 지정한 머티리얼 인스턴스에서 정함
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASSkillRangeIndicatorActor : public AActor
{
	GENERATED_BODY()

public:
	AASSkillRangeIndicatorActor();

	virtual void Tick(float DeltaSeconds) override;

	//표시 시작. 스폰 직후 한 번 호출
	void InitIndicator(APawn* InCaster, const FASSkillIndicatorSettings& InSettings);

	//현재 조준 방향 (2D)
	UFUNCTION(BlueprintPure, Category = "AS|Skill|Indicator")
	FVector GetAimDirection() const { return AimDirection; }

	//현재 목표 지점 (위치형: 사거리 안으로 제한된 커서 위치)
	UFUNCTION(BlueprintPure, Category = "AS|Skill|Indicator")
	FVector GetAimTargetLocation() const { return TargetLocation; }

	//커서 아래 바닥 위치 (로컬 플레이어만 성공)
	static bool GetCursorWorldLocation(const APawn* Caster, FVector& OutLocation);

	//목표 지점을 사거리 안으로 제한하고 바닥 높이에 맞춤 (스킬·인디케이터 공용)
	static FVector ResolveTargetLocation(const AActor* Caster, const FVector& DesiredLocation, float MaxCastRange);

	//커서 근처에서 달라붙을 Actor 적 (스킬·인디케이터 공용, Mass 제외). bRequireInRange면 사거리 밖 적은 제외
	static AActor* FindSnapActor(const AActor* Caster, const FVector& CursorLocation, float SnapRadius,
		float MaxCastRange, bool bRequireInRange, bool bCanHitPlayers);

	//지금 효과 원이 달라붙어 있는 적 (없으면 nullptr)
	UFUNCTION(BlueprintPure, Category = "AS|Skill|Indicator")
	AActor* GetSnapTarget() const { return SnapTarget.Get(); }

protected:
	//초기화 직후 호출. BP에서 IndicatorMID 파라미터 추가 설정
	UFUNCTION(BlueprintImplementableEvent, Category = "AS|Skill|Indicator")
	void BP_OnIndicatorInitialized();

	//달라붙는 적이 바뀔 때 호출 (nullptr = 바닥). BP에서 IndicatorMID 색 바꾸기 등
	UFUNCTION(BlueprintImplementableEvent, Category = "AS|Skill|Indicator")
	void BP_OnSnapTargetChanged(AActor* NewSnapTarget);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	//인디케이터를 그리는 포스트 프로세스 (본인 화면에만 생성되므로 화면 전체에 적용)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UPostProcessComponent> PostProcess;

	//포스트 프로세스 머티리얼 (M_PP_SkillIndicator 또는 그 인스턴스)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator")
	TObjectPtr<UMaterialInterface> IndicatorMaterial;

	//인디케이터 편의성을 위한 라인 범위 조정
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator")
	float LineWidthDisplayScale = 0.95f;

	//인디케이터 편의성을 위한 라인 거리 조정
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator")
	float LineRadiusDisplayScale = 0.95f;

	//인디케이터 편의성을 위한 부채꼴 범위 조정
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator")
	float ConeAngleDisplayScale = 0.95f;

	//인디케이터 편의성을 위한 부채꼴 거리 조정
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator")
	float ConeRadiusDisplayScale = 0.95f;

	//인디케이터 편의성을 위한 원 범위 조정
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator")
	float CircleRadiusDisplayScale = 0.95f;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Skill|Indicator")
	FASSkillIndicatorSettings Settings;

	//실행 중 파라미터를 넣는 머티리얼 인스턴스
	UPROPERTY(BlueprintReadOnly, Transient, Category = "AS|Skill|Indicator")
	TObjectPtr<UMaterialInstanceDynamic> IndicatorMID;

private:
	//시전자·커서 위치로 목표 지점과 방향을 계산하고 머티리얼에 넘김
	void UpdateIndicator();

	//모양·크기 파라미터를 머티리얼에 넘김 (초기화 때 한 번)
	void ApplyShapeParameters();

	TWeakObjectPtr<APawn> Caster;

	FVector AimDirection = FVector::ForwardVector;
	FVector TargetLocation = FVector::ZeroVector;

	//커서가 UI 위 등으로 안 잡힐 때 쓰는 마지막 위치
	FVector LastCursorLocation = FVector::ZeroVector;

	TWeakObjectPtr<AActor> SnapTarget;
	bool bHasCursorLocation = false;
};
