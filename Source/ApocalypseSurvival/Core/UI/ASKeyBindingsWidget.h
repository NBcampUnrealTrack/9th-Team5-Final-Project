#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Framework/Commands/InputChord.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "ASKeyBindingsWidget.generated.h"

class UInputMappingContext;
class UInputKeySelector;
class UButton;
class UPanelWidget;
class UTextBlock;

/** 키 바인딩 한 줄. 배치와 글꼴은 WBP의 Designer에서 편집한다. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASKeyBindingRowWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetMapping(UInputMappingContext* Context, int32 Index);
	void SetMenuShortcut(EASMenuShortcut Shortcut);
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	/** 동작 이름. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidget))
	TObjectPtr<UTextBlock> ActionLabel;
	/** 키 입력 대기와 현재 키 표시. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidget))
	TObjectPtr<UInputKeySelector> KeySelector;
	/** 중복 키 경고나 오류 문구. 없어도 동작한다. */
	UPROPERTY(BlueprintReadOnly, Category = "KeyBindings", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MessageLabel;
private:
	UFUNCTION()
	void HandleKeySelected(FInputChord Key);
	UFUNCTION()
	void HandleSelectingKeyChanged();
	void SetCapturing(bool bCapturing);
	void SetMessage(const FText& Text);
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MappingContext;
	int32 MappingIndex = INDEX_NONE;
	bool bUpdatingKey = false;
	bool bMenuShortcut = false;
	EASMenuShortcut MenuShortcut = EASMenuShortcut::ToggleModules;
};

/** 키 바인딩 목록 화면. 행 클래스는 EntryWidgetClass, 없으면 Frontend 설정을 쓴다. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASKeyBindingsWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetMappingContext(UInputMappingContext* Context);
protected:
	virtual void NativeOnInitialized() override;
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
	UFUNCTION()
	void ResetKeys();
	UFUNCTION()
	void ClosePanel();
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MappingContext;
};
