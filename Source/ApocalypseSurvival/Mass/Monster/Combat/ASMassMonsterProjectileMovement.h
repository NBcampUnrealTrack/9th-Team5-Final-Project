#pragma once

#include "CoreMinimal.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ASMassMonsterProjectileMovement.generated.h"

CSV_DECLARE_CATEGORY_EXTERN(MassMonsterProjectile);

/**
 * Mass 원거리 몬스터 독 공의 이동.
 * 지도 위 방향(수평 직선)은 발사 때 그대로 두고, 높이만 발사 때의 "땅 위 높이"를 유지하며 땅을 따라간다.
 * 둑과 비탈은 MaxSlopeDegrees 까지 타고 넘고, 그보다 가파른 벽이나 건물에는 그대로 부딪혀 멈춘다.
 * 옆으로 비켜선 캐릭터는 여전히 피할 수 있다(유도 없음).
 * 땅 높이는 공이 수평으로 SampleStep 만큼 갈 때마다 아래로 한 번만 재고, 그 사이는 보간한다.
 * 서버(권한)에서만 계산하며, 다른 화면은 서버가 보내는 위치를 그대로 받는다.
 * 끄기: 콘솔 as.Mass.VenomGroundFollow 0 (예전처럼 발사 방향 그대로 직선 비행).
 */
UCLASS(ClassGroup = Movement, meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASMassMonsterProjectileMovement : public UProjectileMovementComponent
{
	GENERATED_BODY()

public:
	UASMassMonsterProjectileMovement();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 발사 속도를 정한 뒤 서버에서 호출. 첫 틱에 발사 지점의 땅 높이를 재고 따라가기를 시작한다. */
	void RequestGroundFollow();

	/** 서버: 이 공이 땅을 따라 날 것인가(요청됨 + as.Mass.VenomGroundFollow 1). 클라이언트 예측에 알릴 때 쓴다. */
	bool WillFollowGround() const;

	/** 클라이언트 예측: 서버와 같은 출발점과 발사 속도로 땅 따라가기를 준비한다. 발밑 땅을 못 찾으면 false(직선 예측). */
	bool BeginPredictedGroundFollow(const FVector& Origin, const FVector& LaunchVelocity);

	/** 클라이언트 예측: 발사 후 Age 초의 위치. 수평은 직선, 높이는 서버와 같은 땅 측정과 경사 제한으로 계산한다.
	 *  Age 는 줄어들지 않는다고 본다(더 작은 값은 직전 값으로 본다). */
	FVector PredictGroundFollowLocation(double Age);

	/** 땅 위 높이의 하한. 공 반지름 + 15 cm 보다 낮아지지는 않는다. */
	UPROPERTY(EditDefaultsOnly, Category = "Ground Follow", meta = (ClampMin = "0", Units = "cm"))
	float MinHoverHeight = 30.0f;

	/** 땅 위 높이의 상한(높은 곳에서 쏜 공은 이 높이까지 내려온다). */
	UPROPERTY(EditDefaultsOnly, Category = "Ground Follow", meta = (ClampMin = "0", Units = "cm"))
	float MaxHoverHeight = 150.0f;

	/** 공이 타고 오르내릴 수 있는 가장 가파른 경사. 이보다 가파르면 벽으로 보고 부딪힌다. */
	UPROPERTY(EditDefaultsOnly, Category = "Ground Follow", meta = (ClampMin = "5", ClampMax = "80", Units = "deg"))
	float MaxSlopeDegrees = 50.0f;

	/** 땅을 찾는 아래쪽 거리. 이 안에 땅이 없으면 직전 높이를 유지한다. */
	UPROPERTY(EditDefaultsOnly, Category = "Ground Follow", meta = (ClampMin = "100", Units = "cm"))
	float GroundTraceDepth = 1000.0f;

private:
	bool BeginGroundFollow(const FVector& Location, const FVector& LaunchVelocity);
	/** 측정 지점을 수평 위치 Horizontal 까지 앞으로 옮기고, 그 자리의 바닥 높이(물 높이 아래로는 안 감)를 돌려준다. */
	float AdvanceSamplesTo(const FVector2D& Horizontal, int32 MaxSteps);
	void UpdateGroundFollow(float DeltaTime);

	/** Point 의 땅 높이. ReferenceZ 보다 MaxRise 이상 높은 곳(벽, 건물)과 찾지 못한 경우는 false. */
	bool SampleGround(const FVector2D& Point, float ReferenceZ, float MaxRise, float& OutZ) const;

	bool bGroundFollowRequested = false;
	bool bGroundFollowActive = false;
	float HoverHeight = 0.0f;
	float HorizontalSpeed = 0.0f;
	float StepLength = 50.0f;
	float TanMaxSlope = 1.0f;
	FVector2D Direction2D = FVector2D::ZeroVector;
	/** 마지막으로 지나간 측정 지점(수평). */
	FVector2D SampleOrigin = FVector2D::ZeroVector;
	/** SampleOrigin 의 땅 높이(물 높이로 자르기 전 값). */
	float GroundAtOrigin = 0.0f;
	/** SampleOrigin + Direction2D * StepLength 의 땅 높이. */
	float GroundAhead = 0.0f;

	/** 클라이언트 예측 상태: 출발점(수평), 마지막 높이와 시각. */
	FVector2D PredictedOrigin2D = FVector2D::ZeroVector;
	float PredictedZ = 0.0f;
	double PredictedAge = 0.0;
};
