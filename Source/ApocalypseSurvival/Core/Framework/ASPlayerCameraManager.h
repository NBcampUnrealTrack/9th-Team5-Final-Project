#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "ASPlayerCameraManager.generated.h"

/** 0은 최대 줌인, 1은 최대 줌아웃이다. 실제 화면에 적용된 보간 값을 전달한다. */
DECLARE_MULTICAST_DELEGATE_OneParam(FASCameraZoomChangedSignature, float);

/**
 * 폰에 붙어 있지 않은 탑다운 카메라.
 *
 * 카메라는 바닥의 한 점(포커스)을 내려다본다. 포커스는 자유롭게 움직이거나,
 * 고정(Y)·복귀(스페이스) 상태일 때 폰을 따라간다.
 *
 * 시야각을 좁히고(40도) 카메라를 멀리 둔다. 넓은 시야각으로 가까이서 보면 화면
 * 가장자리의 캐릭터와 건물이 기울고 늘어져 보여서 거리와 범위를 재기 어렵다.
 *
 * 여기 있는 값은 전부 보는 사람의 화면에만 쓰인다. 복제하지 않는다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API AASPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:
	AASPlayerCameraManager();

	/** 로컬 화면에 적용된 줌이 바뀔 때만 방송한다. */
	FASCameraZoomChangedSignature OnCameraZoomChanged;

	/**
	 * 포커스를 바닥을 따라 민다.
	 * @param Direction   화면 기준 방향. X 가 오른쪽, Y 가 위쪽이다.
	 * @param SpeedScale  PanSpeed 에 곱하는 배율 (플레이어 설정의 스크롤 속도).
	 */
	void AddPanInput(const FVector2D& Direction, float DeltaTime, float SpeedScale = 1.0f);

	/** 월드 XY를 비추며 폰을 다시 따라갈 때까지 거리 제한을 푼다. */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	bool SetFreeFocusLocation(const FVector& WorldLocation);

	UFUNCTION(BlueprintPure, Category = "Camera")
	FVector GetFocusLocation() const { return FocusLocation; }

	/** 고정 상태에서는 카메라가 폰을 계속 따라가고 AddPanInput 을 무시한다. */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void SetLockedToPawn(bool bInLocked) { bLockedToPawn = bInLocked; }

	UFUNCTION(BlueprintPure, Category = "Camera")
	bool IsLockedToPawn() const { return bLockedToPawn; }

	/** 켜져 있는 동안만 폰을 따라간다. 고정 상태는 바꾸지 않는다. */
	void SetCentering(bool bInCentering) { bCentering = bInCentering; }

	/**
	 * 카메라를 포커스 쪽으로 당기거나 민다.
	 * @param AxisValue  마우스 휠 칸 수. 양수가 확대다.
	 */
	void AddZoomInput(float AxisValue);
	void SetDebugZoomUnlocked(bool bEnabled);

	/** 0은 MinCameraDistance, 1은 MaxCameraDistance다. */
	float GetZoomAlpha() const;
	void BeginBossIntro(const FVector& BossLocation);
	void SetBossIntroBlend(float Alpha);
	void EndBossIntro();

protected:
	virtual void PostInitializeComponents() override;

	/** 매 프레임 시점(위치·회전·시야각)을 계산한다. 엔진이 이 결과로 화면을 그린다. */
	virtual void UpdateViewTargetInternal(FTViewTarget& OutVT, float DeltaTime) override;

private:
	friend class FASDebugZoomLimitsTest;
	friend class FASBossCameraRestoreTest;
	friend class FASCameraPanLeashTest;
	bool bDebugZoomUnlocked = false;
	bool IsFollowingPawn() const { return bLockedToPawn || bCentering; }
	
	/* 관전 중 대상을 계속 따라간다 */
	bool IsSpectating() const;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "-89.0", ClampMax = "-10.0", Units = "deg"))
	float CameraPitch = -55.0f;

	/**
	 * 맵을 대각선으로 본다. 0 이면 +X 를 정면으로 보고, 양수면 오른쪽(+Y)으로 돈다.
	 * 45도에서는 축에 나란한 건물의 두 면이 같은 크기로 보인다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (Units = "deg"))
	float CameraYaw = 45.0f;

	/**
	 * 플레이 시작 시 포커스에서 카메라까지의 거리.
	 *
	 * 시야각과 한 쌍으로 정한 값이다. 화면에 담기는 바닥의 폭은
	 * 2 × 거리 × tan(시야각 / 2) 이므로, 시야각을 바꾸면 거리도 같이 바꿔야
	 * 캐릭터가 같은 크기로 보인다. 40도에 3850 은 약 28m 폭이다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraDistance = 3850.0f;

	// ── 확대·축소 ─────────────────────────────────────────

	/** 가장 가까이 당겼을 때의 거리. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0.0", Units = "cm"))
	float MinCameraDistance = 1925.0f;

	/** 가장 멀리 밀었을 때의 거리. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxCameraDistance = 3850.0f;

	/** 마우스 휠 한 칸에 움직이는 거리. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0.0", Units = "cm"))
	float ZoomStep = 385.0f;

	/** 요청한 확대 단계에 도달하는 빠르기. 0 이면 즉시 바뀐다. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0.0"))
	float ZoomInterpSpeed = 10.0f;

	// ── 이동 ──────────────────────────────────────────────

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm/s"))
	float PanSpeed = 3000.0f;

	/** 자유 이동 중에 화면이 포커스를 따라잡는 빠르기. 0 이면 그대로 붙어 다닌다. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float FocusInterpSpeed = 20.0f;

	/**
	 * 자유 이동 중 포커스가 폰에서 떨어질 수 있는 최대 수평 거리. 0 이면 제한하지 않는다.
	 *
	 * 맵 끝 너머를 들여다보지 못하게 하려는 값이다. 이 거리에 닿으면 더 밀리지 않고,
	 * 폰이 걸어서 멀어지면 포커스가 그만큼 끌려간다.
	 * 참고로 최대 줌(3850)에서 화면에 담기는 바닥은 포커스 기준 좌우 약 14m,
	 * 아래쪽 약 8m, 위쪽 약 11m 다.
	 * 기본값 3000(30m)은 이 화면 범위보다 훨씬 멀리까지 포커스를 옮길 수 있는 거리다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxPanDistanceFromPawn = 3000.0f;

	/** Focus 를 Center 에서 MaxPanDistanceFromPawn 안으로 당긴다. 수평(XY)만 보고 높이는 그대로 둔다. */
	FVector ClampFocusAround(const FVector& Focus, const FVector& Center) const;

	// ── 실행 중 상태 ──────────────────────────────────────
	// "가려는 값"과 "지금 화면에 쓰는 값"을 따로 둔다. 뒤쪽이 앞쪽을 부드럽게 따라간다.

	bool bLockedToPawn = false;
	bool bCentering = false;
	bool bFocusUnleashed = false;

	/** 카메라가 가려는 바닥 지점. */
	FVector FocusLocation = FVector::ZeroVector;

	/** FocusLocation 을 부드럽게 따라가는 값. 실제로 카메라가 바라보는 지점이다. */
	FVector ViewFocusLocation = FVector::ZeroVector;

	/** 플레이어가 요청한 확대 단계. */
	float TargetCameraDistance = 0.0f;

	/** TargetCameraDistance 를 부드럽게 따라가는 값. 실제 시점을 만들 때 쓰는 거리다. */
	float ViewCameraDistance = 0.0f;

	/** 뷰 타깃이 바뀌었는지(첫 생성, 리스폰) 알아내려고 기억해 둔다. */
	TWeakObjectPtr<AActor> LastViewTarget;

	/** 줌 보간 중 실제 값이 달라진 프레임에만 이벤트를 보내기 위한 마지막 값. */
	float LastBroadcastZoomAlpha = -1.0f;
	bool bBossIntroActive = false;
	FMinimalViewInfo SavedBossIntroView;
	FMinimalViewInfo BossIntroView;
	FVector BossIntroCameraLocation = FVector::ZeroVector;
};
