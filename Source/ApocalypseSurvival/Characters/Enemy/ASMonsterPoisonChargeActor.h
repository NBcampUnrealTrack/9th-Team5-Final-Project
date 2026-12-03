#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ASMonsterPoisonChargeActor.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class USceneComponent;
class USkeletalMeshComponent;

USTRUCT()
struct FASMonsterPoisonChargePresentation
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> System;

	UPROPERTY()
	float StartServerTime = 0.0f;

	UPROPERTY()
	float Duration = 0.0f;
	UPROPERTY()
	FName SocketName = NAME_None;
	/** 소켓 로컬 축/메시 배율이 아닌 몬스터 정면 기준 월드 cm. */
	UPROPERTY()
	float ForwardClearance = 0.0f;

	UPROPERTY()
	bool bReleased = false;
	UPROPERTY()
	bool bBeamSource = false;
	UPROPERTY()
	FVector BeamSourceLocation = FVector::ZeroVector;
	UPROPERTY()
	FVector BeamSourceDirection = FVector::ForwardVector;
	UPROPERTY()
	float BeamSourceStartServerTime = 0.0f;
	UPROPERTY()
	float BeamSourceDuration = 0.0f;
};

/** 입 소켓을 따라 자라는 독액. 피해와 발사 시점은 Ability가 관리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API AASMonsterPoisonChargeActor : public AActor
{
	GENERATED_BODY()

public:
	AASMonsterPoisonChargeActor();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	void InitializeCharge(USkeletalMeshComponent& Mesh, FName SocketName,
		UNiagaraSystem* System, float Duration, float ForwardClearance = 0.0f);
	void ReleaseToProjectile(AActor& Projectile);
	/** 모인 독액 인스턴스를 그대로 발사 원점에 남겨 물기둥의 구체 노즐로 사용한다. */
	void ReleaseAsBeamSource(const FVector& SourceLocation, const FVector& Direction, float Duration);
	/** 입에서 독액이 맺혀 커지는 엘리트 빔 충전 곡선. Progress 0~1, 결과는 월드 스케일(X = 분사 방향). */
	static FVector ComputeChargeScale3D(float Progress);
	/** 발사 원점으로 남은 구체를 분사 방향(X)으로 늘리는 배율. NS_VenomSpider_BeamCharge가 X/Y 비율로 물기둥 목 모양을 만든다. */
	static constexpr float BeamSourceNeckStretch = 1.65f;
	static FVector ResolveMouthLocation(const USkeletalMeshComponent& Mesh,
		FName SocketName, float ForwardClearance);

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void OnRep_Presentation();
	void UpdatePresentation();
	void UpdateSourceTransform();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UNiagaraComponent> Poison;

	UPROPERTY(ReplicatedUsing = OnRep_Presentation)
	FASMonsterPoisonChargePresentation Presentation;

	TWeakObjectPtr<USkeletalMeshComponent> MouthMesh;
};
