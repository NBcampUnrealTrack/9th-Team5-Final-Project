#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Framework/Commands/InputChord.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "ASKeyBindingsWidget.generated.h"

class UInputMappingContext;
class UInputKeySelector;
class UASKeyBindingRowWidget;
class UBorder;
class UButton;
class UImage;
class UPanelWidget;
class UTextBlock;
class UTexture2D;

DECLARE_MULTICAST_DELEGATE_OneParam(FASKeyBindingRowFocused, UASKeyBindingRowWidget*);

/** 키 바인딩 한 줄. 배치와 글꼴은 WBP의 Designer에서 편집한다. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASKeyBindingRowWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetMapping(UInputMappingContext* Context, int32 Index);
	void SetMenuShortcut(EASMenuShortcut Shortcut);
	FText GetActionLabel() const;
	FASKeyBindingRowFocused OnRowFocused;
protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& Event) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& Event) override;
	/** 동작 이름. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidget))
	TObjectPtr<UTextBlock> ActionLabel;
	/** 키 입력 대기와 현재 키 표시. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidget))
	TObjectPtr<UInputKeySelector> KeySelector;
	/** 지정하면 선택기 위에 현재 키 이름을 표시한다. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> KeyText;
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UImage> KeyIcon;
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> KeyChip;
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResetButton;
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RowBackground;
	UPROPERTY(EditDefaultsOnly, Category = "KeyBindings")
	TMap<FKey, TSoftObjectPtr<UTexture2D>> KeyIcons;
	UPROPERTY(EditDefaultsOnly, Category = "KeyBindings|Style")
	FLinearColor NormalColor = FLinearColor::Transparent;
	UPROPERTY(EditDefaultsOnly, Category = "KeyBindings|Style")
	FLinearColor HoverColor = FLinearColor::Transparent;
	UPROPERTY(EditDefaultsOnly, Category = "KeyBindings|Style", meta = (ClampMin = "0", ClampMax = "1"))
	float ResetDisabledOpacity = 0.3f;
	/** 중복 키 경고나 오류 문구. 없어도 동작한다. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MessageLabel;
private:
	UFUNCTION()
	void HandleKeySelected(FInputChord Key);
	UFUNCTION()
	void HandleSelectingKeyChanged();
	UFUNCTION()
	void HandleResetKey();
	void SetCapturing(bool bCapturing);
	void SetDisplayedKey(const FKey& Key);
	void RefreshKeyText();
	void RefreshRowBackground();
	FKey GetDefaultKey() const;
	void SetMessage(const FText& Text);
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MappingContext;
	int32 MappingIndex = INDEX_NONE;
	bool bUpdatingKey = false;
	bool bMenuShortcut = false;
	bool bRowHovered = false;
	bool bRowFocused = false;
	EASMenuShortcut MenuShortcut = EASMenuShortcut::ToggleModules;
};

/** 키 바인딩 목록 화면. 행 클래스는 EntryWidgetClass, 없으면 Frontend 설정을 쓴다. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASKeyBindingsWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetMappingContext(UInputMappingContext* Context);
	UASKeyBindingRowWidget* GetFirstKeyRow() const;
	FASKeyBindingRowFocused OnKeyRowFocused;
	UFUNCTION()
	void ResetKeys();
protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	/** 행이 들어가는 컨테이너(예: ScrollBox 안의 VerticalBox). */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidget))
	TObjectPtr<UPanelWidget> Rows;
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResetButton;
	/** 팝업으로 열렸을 때 닫는 버튼. 탭 안에서는 없어도 된다. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UButton> BackButton;
	UPROPERTY(EditDefaultsOnly, Category = "KeyBindings")
	TSubclassOf<UASKeyBindingRowWidget> EntryWidgetClass;
	/** 행 사이 위아래 간격. */
	UPROPERTY(EditDefaultsOnly, Category = "KeyBindings")
	float RowPadding = 2.0f;
private:
	void RebuildRows();
	void AddRow(TFunctionRef<void(UASKeyBindingRowWidget*)> Setup);
	void HandleRowFocused(UASKeyBindingRowWidget* Row);
	UFUNCTION()
	void ClosePanel();
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MappingContext;
};
