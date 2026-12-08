#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "ASSettingsViewModel.generated.h"

class UASLocalSettingsSubsystem;

UENUM(BlueprintType)
enum class EASSettingsTab : uint8
{
	Display,
	Graphics,
	Audio,
	Gameplay,
	KeyBindings,
	Developer
};

UENUM(BlueprintType)
enum class EASSettingsConfirm : uint8
{
	None,
	UnsavedClose,
	ResetTab
};

enum class EASQualityGroup : uint8
{
	Texture,
	Effects,
	Shadow,
	AntiAliasing,
	GlobalIllumination,
	Reflection
};

struct FASSettingsConfirmText
{
	FText Title;
	FText Body;
	FText Primary;
	FText Secondary;
};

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
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	bool bDeveloperModeEnabled = false;
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASSettingsViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void RefreshValues(const FASSettingsValues& Values, bool bForceNotify = false);
	void SetAppliedValues(const FASSettingsValues& Values, bool bResetDraft = false);
	const FASSettingsValues& GetAppliedValues() const { return AppliedValues; }
	bool HasPendingChanges() const { return bHasPendingChanges; }
	static bool HasDeferredDifference(const FASSettingsValues& A, const FASSettingsValues& B);

	static const TArray<FText>& GetQualityLevelOptions(bool bLowestIsOff);
	static bool IsLowestQualityOff(EASQualityGroup Group);
	static const TArray<FText>& GetWindowModeOptions();
	static const TArray<FText>& GetSmartCastOptions();
	static const TArray<FText>& GetDamageNumberModeOptions();
	static FText GetSmartCastDescription(int32 Index);
	static FText GetFooterHint(EASSettingsTab Tab);
	static FText GetCustomQualityDescription();
	static FText GetLegacyCustomQualityOption();
	static FText GetUnlimitedFrameRateText();
	static FText GetResolutionOptionText(FIntPoint Resolution);
	static FText GetFrameRateOptionText(float FrameRate);
	static FText GetSettingsAppliedText();
	static FText GetMissingKeyMappingText();
	static FText GetMissingKeyBindingsWidgetText();
	static const FASSettingsConfirmText& GetConfirmText(EASSettingsConfirm Confirm);

	void SelectDamageNumberMode(int32 OptionIndex);
	void ApplyDamageNumberMode(UASLocalSettingsSubsystem& LocalSettings) const;
	void SetStatusText(const FText& Text);
	void SetActiveTab(EASSettingsTab Tab);
	EASSettingsTab GetActiveTab() const { return ActiveTab; }
	bool IsDeveloperTabVisible() const { return bDeveloperTabVisible; }
	void SetActiveConfirm(EASSettingsConfirm Confirm);
	EASSettingsConfirm GetActiveConfirm() const { return ActiveConfirm; }
	bool CanResetActiveTab() const { return bCanResetActiveTab; }
	const FText& GetFooterHintText() const { return FooterHintText; }

	const FText& GetBrightnessText() const { return BrightnessText; }
	const FASSettingsValues& GetSettingsValues() const { return SettingsValues; }
	const FText& GetMasterVolumeText() const { return MasterVolumeText; }
	const FText& GetBGMVolumeText() const { return BGMVolumeText; }
	const FText& GetSFXVolumeText() const { return SFXVolumeText; }
	const FText& GetAmbientVolumeText() const { return AmbientVolumeText; }
	const FText& GetCameraScrollSpeedText() const { return CameraScrollSpeedText; }
	const FText& GetStatusText() const { return StatusText; }

private:
	FASSettingsValues AppliedValues;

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
	EASSettingsTab ActiveTab = EASSettingsTab::Display;
	/** Compatibility field for the preserved settings Blueprints. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	bool bDeveloperTabVisible = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	bool bHasPendingChanges = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	EASSettingsConfirm ActiveConfirm = EASSettingsConfirm::None;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	bool bCanResetActiveTab = true;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText FooterHintText = GetFooterHint(EASSettingsTab::Display);
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Settings", meta = (AllowPrivateAccess = "true"))
	FText StatusText;
};
