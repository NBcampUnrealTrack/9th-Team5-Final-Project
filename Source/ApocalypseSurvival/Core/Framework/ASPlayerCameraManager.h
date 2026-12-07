#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "ASPlayerCameraManager.generated.h"

class UASMapWorldSubsystem;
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
 *
 * 소리의 거리 감쇠도 같은 포커스를 기준으로 한다(로컬 컨트롤러만). 좌우 방향은 카메라 기준 그대로다.
 */
UCLASS(Config = Game)
class APOCALYPSESURVIVAL_API AASPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:
	AASPlayerCameraManager();

	/** 로컬 화면에 적용된 줌이 바뀔 때만 방송한다. */
	FASCameraZoomChangedSignature OnCameraZoomChanged;

	/**
	 * 포커스를 플레이 영역 안에서 바닥을 따라 민다.
	 * @param Direction   화면 기준 방향. X 가 오른쪽, Y 가 위쪽이다.
	 * @param SpeedScale  PanSpeed 에 곱하는 배율 (플레이어 설정의 스크롤 속도).
	 */
	void AddPanInput(const FVector2D& Direction, float DeltaTime, float SpeedScale = 1.0f);

	bool CanSetFreeFocus() const;

	/** 폰 고정을 풀고 플레이 영역 안에서 요청한 월드 XY 쪽을 비춘다. */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	bool SetFreeFocusLocation(const FVector& WorldLocation);

	UFUNCTION(BlueprintPure, Category = "Camera")
	FVector GetFocusLocation() const { return FocusLocation; }

	/** The interpolated focus used to frame the view. */
	FVector GetViewFocusLocation() const { return ViewFocusLocation; }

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
	/** 소리 거리 감쇠의 기준점. 카메라가 실제로 바라보는 지점이며 높이는 폰 높이를 따른다. */
	UFUNCTION(BlueprintPure, Category = "Camera|Audio")
	FVector GetAudioFocusLocation() const { return AudioFocusLocation; }

	/** 시점에서 바라보는 방향으로 카메라 거리만큼 나아간 지점. 모든 카메라 상태에 공통인 식이다. */
	static FVector ComputeViewFocus(const FMinimalViewInfo& View, float InCameraDistance);

	void BeginBossIntro(const FVector& BossLocation);
	void SetBossIntroBlend(float Alpha);
	void SetBossIntroFocus(const FVector& BossLocation);
	void SetBossIntroShake(const FVector& Offset);
	void EndBossIntro();
	
	/** Duration 초 동안 모션 블러를 끈다. 화면이 흔들릴 때 화면 전체가 번지지 않게 한다. */
	void SuppressMotionBlur(float SuppressSeconds);

protected:
	virtual void PostInitializeComponents() override;

	/** 시점을 갱신한 뒤 소리 거리 감쇠 기준점을 포커스로 옮긴다. */
	virtual void UpdateCamera(float DeltaTime) override;

	/** 매 프레임 시점(위치·회전·시야각)을 계산한다. 엔진이 이 결과로 화면을 그린다. */
	virtual void UpdateViewTargetInternal(FTViewTarget& OutVT, float DeltaTime) override;
	
	/** 카메라 쉐이크 등을 적용한 뒤, 모션 블러를 끄는 중이면 후처리를 덧씌운다. */
	virtual void ApplyCameraModifiers(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

private:
	friend class FASDebugZoomLimitsTest;
	friend class FASBossCameraRestoreTest;
	friend class FASCameraPanSpeedTest;
	friend class FASCameraAudioFocusTest;
	bool bDebugZoomUnlocked = false;
	bool IsFollowingPawn() const { return bLockedToPawn || bCentering; }
	
	/** 이 시각(월드 시간)까지 모션 블러를 끈다 */
	double MotionBlurSuppressedUntil = 0.0;
	
	/* 관전 중 대상을 계속 따라간다 */
	bool IsSpectating() const;
	void ClampFocusWithoutPlayArea(const AActor* Target, const UASMapWorldSubsystem* Subsystem);

	/** 지금 화면 상태에서 카메라가 바라보는 지점. 보스 인트로 중에는 인트로 시점에서 구한다. */
	FVector ComputeAudioFocusLocation() const;

	/** 로컬 컨트롤러일 때만 ApplyAudioListenerFocus를 부른다. 서버의 원격 플레이어 카메라는 건드리지 않는다. */
	void UpdateAudioListenerFocus();

	/** 컨트롤러의 리스너 감쇠 위치를 포커스로 맞추거나, 설정이 꺼져 있으면 되돌린다. 로컬 여부는 보지 않는다. */
	void ApplyAudioListenerFocus();

	/**
	 * 켜면 소리의 거리 감쇠를 카메라 위치가 아니라 카메라가 보는 바닥 지점에서 잰다.
	 * 카메라가 높이 떠 있어서 카메라 기준으로는 가까운 소리와 먼 소리의 차이가 거의 없다.
	 */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Camera|Audio")
	bool bUseFocusAsAudioListener = true;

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

	/**
	 * 구역이 없는 레벨(로비 등)에서 자유 카메라 포커스가 폰에서 떨어질 수 있는 최대 수평 거리. 0이면 제한하지 않는다.
	 * 30m -> 10m (2026-12-05): 로비 숲은 이 거리에서 보이는 곳까지만 남겨 두었으므로, 값을 늘리면 숲 가장자리가 보인다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxPanDistanceWithoutPlayArea = 1000.0f;

	/** 자유 이동 중에 화면이 포커스를 따라잡는 빠르기. 0 이면 그대로 붙어 다닌다. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float FocusInterpSpeed = 20.0f;

	// ── 실행 중 상태 ──────────────────────────────────────
	// "가려는 값"과 "지금 화면에 쓰는 값"을 따로 둔다. 뒤쪽이 앞쪽을 부드럽게 따라간다.

	bool bLockedToPawn = false;
	bool bCentering = false;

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
	/** 마지막으로 리스너 감쇠 위치에 넣은 지점. */
	FVector AudioFocusLocation = FVector::ZeroVector;

	/** 이 카메라가 컨트롤러의 리스너 감쇠 위치를 바꿔 둔 상태인지. 끌 때 한 번만 되돌린다. */
	bool bAudioListenerOverrideApplied = false;

	bool bBossIntroActive = false;
	FMinimalViewInfo SavedBossIntroView;
	FMinimalViewInfo BossIntroView;
	FVector BossIntroCameraLocation = FVector::ZeroVector;
	FVector BossIntroShakeOffset = FVector::ZeroVector;
	float BossIntroBlendAlpha = 0.0f;
};
