#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "ASSettingsViewModel.generated.h"

class UASLocalSettingsSubsystem;

USTRUCT(BlueprintType)
struct FASSettingsValues
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 WindowModeIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 ResolutionIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 MaxFPSIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 OverallQualityIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 ShadowQualityIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 TextureQualityIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 EffectsQualityIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 AntiAliasingQualityIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 GlobalIlluminationQualityIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 ReflectionQualityIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 SmartCastIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	ECheckBoxState VSyncState = ECheckBoxState::Unchecked;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	ECheckBoxState RightClickAttackState = ECheckBoxState::Unchecked;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	EASDamageNumberMode DamageNumberMode = EASDamageNumberMode::OwnOnly;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float MasterVolume = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float BGMVolume = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float SFXVolume = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float AmbientVolume = 1.0f;
	/** 화면 스크롤 속도 배율. 1 이 기본 속도다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float CameraScrollSpeed = 1.0f;
	/** 화면 밝기 배율. 1 이 기본 밝기다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float Brightness = 1.0f;
	/** 게임 창이 놓인 모니터 번호(0부터). 알 수 없으면 INDEX_NONE. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	int32 MonitorIndex = INDEX_NONE;
	/** 게임 창이 포커스를 잃으면 소리를 끈다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	ECheckBoxState MuteWhenUnfocusedState = ECheckBoxState::Checked;
	/** 사거리 밖을 지정하면 걸어가서 시전한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	ECheckBoxState WalkToCastState = ECheckBoxState::Checked;
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASSettingsViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void RefreshValues(const FASSettingsValues& Values, bool bForceNotify = false);
	static const TArray<FText>& GetDamageNumberModeOptions();
	void SelectDamageNumberMode(int32 OptionIndex);
	void ApplyDamageNumberMode(UASLocalSettingsSubsystem& LocalSettings) const;
	void SetStatusText(const FText& Text);
	/** 설정창의 현재 탭(0 화면, 1 사운드, 2 조작, 3 키 바인딩). 범위 밖이면 무시한다. */
	void SetActiveTab(int32 TabIndex);
	int32 GetActiveTab() const { return ActiveTabIndex; }
	static constexpr int32 TabCount = 4;
	const FText& GetBrightnessText() const { return BrightnessText; }
	const FASSettingsValues& GetSettingsValues() const { return SettingsValues; }
	const FText& GetMasterVolumeText() const { return MasterVolumeText; }
	const FText& GetBGMVolumeText() const { return BGMVolumeText; }
	const FText& GetSFXVolumeText() const { return SFXVolumeText; }
	const FText& GetAmbientVolumeText() const { return AmbientVolumeText; }
	const FText& GetCameraScrollSpeedText() const { return CameraScrollSpeedText; }
	const FText& GetStatusText() const { return StatusText; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FASSettingsValues SettingsValues;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText MasterVolumeText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText BGMVolumeText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText SFXVolumeText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText AmbientVolumeText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText CameraScrollSpeedText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText BrightnessText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	int32 ActiveTabIndex = 0;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText StatusText;
};
