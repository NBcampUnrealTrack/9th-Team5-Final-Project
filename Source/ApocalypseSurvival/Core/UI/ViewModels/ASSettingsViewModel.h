#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "ASSettingsViewModel.generated.h"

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
	int32 SmartCastIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	ECheckBoxState VSyncState = ECheckBoxState::Unchecked;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	ECheckBoxState RightClickAttackState = ECheckBoxState::Unchecked;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float MasterVolume = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float BGMVolume = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float SFXVolume = 1.0f;
	/** 화면 스크롤 속도 배율. 1 이 기본 속도다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float CameraScrollSpeed = 1.0f;
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASSettingsViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void RefreshValues(const FASSettingsValues& Values, bool bForceNotify = false);
	void SetStatusText(const FText& Text);
	const FASSettingsValues& GetSettingsValues() const { return SettingsValues; }
	const FText& GetMasterVolumeText() const { return MasterVolumeText; }
	const FText& GetBGMVolumeText() const { return BGMVolumeText; }
	const FText& GetSFXVolumeText() const { return SFXVolumeText; }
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
	FText CameraScrollSpeedText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText StatusText;
};
