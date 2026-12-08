#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ComboBoxString.h"
#include "GenericPlatform/GenericApplication.h"
#include "InputCoreTypes.h"
#include "Styling/SlateColor.h"
#include "ASSettingsWidget.generated.h"

class UButton;
class UCheckBox;
class USlider;
class UTextBlock;
class UWidgetSwitcher;
class UInputMappingContext;
class UASKeyBindingsWidget;
class UASKeyBindingRowWidget;
class UASVideoModeConfirmationWidget;
class UASSettingsViewModel;
class UASLocalSettingsSubsystem;
class UGameUserSettings;
class UASSettingRowWidget;
class UASSettingChoiceRow;
class UASSettingSliderRow;
class UASSettingToggleRow;
class UASSettingsTabButton;
enum class EASSettingsTab : uint8;
struct FASSettingsValues;
namespace UE::FieldNotification { struct FFieldId; }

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
	void SetGameActionsVisible(bool bInGame);
	bool RequestClose();
	bool FocusForShortcuts();
	static FASSettingsValues GetDefaultValues(int32 MonitorIndex, int32 ResolutionIndex, int32 UnlimitedFPSIndex);
	static int32 GetSteppedPresetIndex(const FASSettingsValues& Values, int32 Direction, int32 PresetCount);
	static EASSettingsTab GetAdjacentTab(EASSettingsTab Tab, int32 Direction);
	FSimpleDelegate OnBackRequested;
	FSimpleDelegate OnLeaveRoomRequested;
	FSimpleDelegate OnDeveloperMenuRequested;

protected:
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Settings|MVVM")
	TObjectPtr<UASSettingsViewModel> SettingsViewModel;
	// Enable after configuring the widget's View Bindings.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|MVVM")
	bool bUseViewModelBindings = false;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Input")
	bool bUseSettingsShortcuts = false;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Input")
	FKey PrevTabKey = EKeys::Q;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Input")
	FKey NextTabKey = EKeys::E;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Input")
	FKey ResetTabKey = EKeys::R;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Input")
	FKey ApplyKey = EKeys::Enter;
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
	TObjectPtr<UComboBoxString> GlobalIlluminationQualityComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> ReflectionQualityComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> SmartCastComboBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> VSyncCheckBox;
	/** 몬스터 우클릭 공격 켜기/끄기. WBP에 같은 이름의 체크박스가 있을 때만 사용한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> RightClickAttackCheckBox;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> DamageNumberModeCombo;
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
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<USlider> AmbientVolumeSlider;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AmbientVolumePercentage;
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
	/** 게임 창을 띄울 모니터. 모니터가 하나뿐이면 비활성화된다. WBP에 같은 이름의 콤보박스가 있을 때만 사용한다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> MonitorComboBox;
	/** 창 모드에서 다른 모니터로 옮길 때 모니터 좌상단에서 안쪽으로 들이는 거리(픽셀). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "0"))
	int32 WindowedMonitorInset = 60;
	/** 게임 창이 포커스를 잃으면 소리를 끈다. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> MuteWhenUnfocusedCheckBox;
	/** 사거리 밖 지정 시 걸어가서 시전. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> WalkToCastCheckBox;
	/** 새 패널은 EASSettingsTab 순서로, 구 패널은 화면, 사운드, 조작, 키 바인딩 순서로 배치한다. */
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
	TObjectPtr<UTextBlock> ApplyButtonText;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Appearance")
	FSlateColor ApplyTextColor;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Appearance")
	FSlateColor DisabledApplyTextColor;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> KeyBindingsButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> BackButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Game Actions", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> GameActionsPanel;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Game Actions", meta = (BindWidgetOptional))
	TObjectPtr<UButton> LeaveRoomButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Game Actions", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LeaveRoomText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings|Game Actions", meta = (BindWidgetOptional))
	TObjectPtr<UButton> DeveloperMenuButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SettingsStatusText;

	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingsTabButton> DisplayTab;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingsTabButton> GraphicsTab;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingsTabButton> AudioTab;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingsTabButton> GameplayTab;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingsTabButton> KeyBindingsTab;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingsTabButton> DeveloperTab;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> MonitorRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> WindowModeRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> ResolutionRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> MaxFPSRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingToggleRow> VSyncRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingSliderRow> BrightnessRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> QualityRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> TextureQualityRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> EffectsQualityRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> ShadowQualityRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> AntiAliasingQualityRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> GlobalIlluminationQualityRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> ReflectionQualityRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingSliderRow> MasterVolumeRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingSliderRow> BGMVolumeRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingSliderRow> SFXVolumeRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingSliderRow> AmbientVolumeRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingToggleRow> MuteWhenUnfocusedRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> SmartCastRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingToggleRow> WalkToCastRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingToggleRow> RightClickAttackRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingSliderRow> CameraScrollSpeedRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingChoiceRow> DamageNumberModeRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UASSettingToggleRow> DeveloperModeRow;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> CloseButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResetTabButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PendingIndicator;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FooterHintText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> InfoTitleText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> InfoDescriptionText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> InfoNoteText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> ConfirmPanel;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ConfirmTitleText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ConfirmBodyText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ConfirmPrimaryButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ConfirmSecondaryButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ConfirmCancelButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ConfirmPrimaryText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ConfirmSecondaryText;

private:
	UASSettingsViewModel& GetOrCreateViewModel();
	bool HasSettingRows() const;
	bool IsConfirmActive() const;
	void BindRows();
	void UnbindRows();
	void HandleViewModelChanged(UObject*, UE::FieldNotification::FFieldId);
	void RefreshRows();
	void RefreshRowResets();
	bool HasInfoPanel() const;
	void RefreshInfoPanel();
	void FocusSettingRow(UASSettingRowWidget* Row);
	void FocusKeyRow(UASKeyBindingRowWidget* Row);
	bool CanHandleShortcuts() const;
	int32 ResolveDefaultResolutionIndex(bool bAddOption);
	FASSettingsValues GetAvailableDefaults(int32 DefaultResolutionIndex) const;
	template <typename FVisitor>
	void VisitSettingRows(const FVisitor& Visit) const;
	void RefreshTabs();
	void RefreshFooter();
	void RefreshConfirmPanel();
	void PopulateRowRanges();
	void UpdateDraft(TFunctionRef<void(FASSettingsValues&)> Update);
	void SelectOverallQuality(int32 PresetIndex);
	void StepFromCustomQuality(int32 Direction);
	void SelectIndividualQuality(int32 FASSettingsValues::* Field, int32 Index);
	void BindImmediateSlider(UASSettingSliderRow* Row, float FASSettingsValues::* Field,
		void (UASLocalSettingsSubsystem::* Setter)(float, bool));
	void CommitImmediateSliders();
	UASLocalSettingsSubsystem* GetLocalSettings() const;
	void ResetActiveTab();
	void CloseSettings();
	void HandleVideoConfirmationClosed();
	UFUNCTION()
	void HandleResetRequested();
	UFUNCTION()
	void HandleConfirmPrimary();
	UFUNCTION()
	void HandleConfirmSecondary();
	UFUNCTION()
	void HandleConfirmCancel();
	UFUNCTION()
	void HandleLeaveRoomRequested();
	UFUNCTION()
	void HandleDeveloperMenuRequested();

	TArray<UASSettingsTabButton*, TInlineAllocator<5>> GetTabButtons() const;
	TArray<UASSettingChoiceRow*, TInlineAllocator<6>> GetIndividualQualityRows() const;
	void CaptureSettingsValues();
	void RefreshLegacyDisplay();
	void SetStatusText(const FText& Text);
	UFUNCTION()
	void HandleSettingsSelectionChanged(FString Item, ESelectInfo::Type SelectionType);
	UFUNCTION()
	void HandleDamageNumberModeSelectionChanged(FString Item, ESelectInfo::Type SelectionType);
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
	void HandleAmbientVolumeChanged(float Value);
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
	void ShowTab(EASSettingsTab Tab);
	void PopulateOptions(FIntPoint CurrentResolution);
	void PopulateResolutionOptions();
	FIntPoint GetCurrentResolution(const UGameUserSettings& Settings) const;
	TArray<FIntPoint> Resolutions;
	FIntPoint DefaultResolution = FIntPoint::ZeroValue;
	/** PopulateOptions 가 읽은 모니터 목록. MonitorComboBox 옵션 순서와 같다. */
	TArray<FMonitorInfo> Monitors;
	/** 게임 창이 놓인 모니터 번호. 알 수 없으면 INDEX_NONE. */
	int32 FindCurrentMonitorIndex(UGameUserSettings* Settings) const;
	TArray<float> FrameRates;
	bool bUpdatingUI = false;
	bool bCloseAfterApply = false;
	bool bHasUnflushedSliderChanges = false;
	bool bHasRowResets = false;
	bool bGameActionsVisible = false;
	TWeakObjectPtr<UASSettingRowWidget> InfoRow;
	TWeakObjectPtr<UASKeyBindingRowWidget> InfoKeyRow;
	TOptional<EASSettingsTab> InfoTab;
	UPROPERTY(Transient)
	TObjectPtr<UASKeyBindingsWidget> KeyBindingsWidget;
	UPROPERTY(Transient)
	TObjectPtr<UASVideoModeConfirmationWidget> VideoConfirmation;
};
