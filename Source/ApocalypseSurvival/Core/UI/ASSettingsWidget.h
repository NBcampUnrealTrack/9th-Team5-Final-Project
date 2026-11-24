#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ComboBoxString.h"
#include "ASSettingsWidget.generated.h"

class UButton;
class UCheckBox;
class USlider;
class UTextBlock;
class UWidgetSwitcher;
class UInputMappingContext;
class UASKeyBindingsWidget;
class UASVideoModeConfirmationWidget;
class UASSettingsViewModel;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void RefreshSettings();
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void ApplyGameSettings();
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void OpenKeyBindings();
	void CloseKeyBindings();
	void AddDeveloperModeOption();
	FSimpleDelegate OnBackRequested;

protected:
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Settings|MVVM")
	TObjectPtr<UASSettingsViewModel> SettingsViewModel;
	// Enable after configuring the widget's View Bindings.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|MVVM")
	bool bUseViewModelBindings = false;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Input")
	TObjectPtr<UInputMappingContext> KeyMappingContext;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> WindowModeComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> ResolutionComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> MaxFPSComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> QualityComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> ShadowQualityComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> TextureQualityComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> EffectsQualityComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> AntiAliasingQualityComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> SmartCastComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> VSyncCheckBox;
	/** 몬스터 우클릭 공격 켜기/끄기. WBP에 같은 이름의 체크박스가 있을 때만 사용한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> RightClickAttackCheckBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<USlider> MasterVolumeSlider;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MasterVolumePercentage;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<USlider> BGMVolumeSlider;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> BGMPercentage;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<USlider> SFXVolumeSlider;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SFXVolumePercentage;
	/** 화면 스크롤 속도. WBP에 같은 이름의 슬라이더가 있을 때만 사용한다. 범위는 코드가 정한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<USlider> CameraScrollSpeedSlider;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CameraScrollSpeedPercentage;
	/** 화면 밝기. 범위는 코드가 정한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<USlider> BrightnessSlider;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> BrightnessPercentage;
	/** 게임 창이 포커스를 잃으면 소리를 끈다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> MuteWhenUnfocusedCheckBox;
	/** 사거리 밖 지정 시 걸어가서 시전. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> WalkToCastCheckBox;
	/** 탭 페이지 전환기. 페이지 순서는 화면, 사운드, 조작, 키 바인딩이다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Tabs", meta = (BindWidgetOptional))
	TObjectPtr<UWidgetSwitcher> SettingsTabSwitcher;
	/** 키 바인딩 탭 안에 배치한 목록. 없으면 키 바인딩 버튼이 별도 팝업을 연다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Tabs", meta = (BindWidgetOptional))
	TObjectPtr<UASKeyBindingsWidget> KeyBindingsPanel;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Tabs", meta = (BindWidgetOptional))
	TObjectPtr<UButton> DisplayTabButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Tabs", meta = (BindWidgetOptional))
	TObjectPtr<UButton> AudioTabButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Tabs", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ControlsTabButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Tabs", meta = (BindWidgetOptional))
	TObjectPtr<UButton> KeyBindingsTabButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ApplyButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> KeyBindingsButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> BackButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SettingsStatusText;

private:
	UFUNCTION()
	void HandleDeveloperModeChanged(bool bChecked);
	void CaptureSettingsValues();
	void RefreshLegacyDisplay();
	void SetStatusText(const FText& Text);
	UFUNCTION()
	void HandleSettingsSelectionChanged(FString Item, ESelectInfo::Type SelectionType);
	UFUNCTION()
	void HandleCheckStateChanged(bool bChecked);
	UFUNCTION()
	void HandleBackRequested();
	UFUNCTION()
	void HandleOverallQualityChanged(FString Item, ESelectInfo::Type SelectionType);
	UFUNCTION()
	void HandleIndividualQualityChanged(FString Item, ESelectInfo::Type SelectionType);
	UFUNCTION()
	void HandleVolumeChanged(float Value);
	UFUNCTION()
	void HandleBGMVolumeChanged(float Value);
	UFUNCTION()
	void HandleSFXVolumeChanged(float Value);
	UFUNCTION()
	void HandleCameraScrollSpeedChanged(float Value);
	UFUNCTION()
	void HandleBrightnessChanged(float Value);
	UFUNCTION()
	void HandleDisplayTab();
	UFUNCTION()
	void HandleAudioTab();
	UFUNCTION()
	void HandleControlsTab();
	UFUNCTION()
	void HandleKeyBindingsTab();
	void ShowTab(int32 TabIndex);
	void PopulateOptions();
	TArray<FIntPoint> Resolutions;
	TArray<float> FrameRates;
	bool bUpdatingUI = false;
	int32 PendingOverallQuality = INDEX_NONE;
	UPROPERTY(Transient)
	TObjectPtr<UASKeyBindingsWidget> KeyBindingsWidget;
	UPROPERTY(Transient)
	TObjectPtr<UASVideoModeConfirmationWidget> VideoConfirmation;
};
