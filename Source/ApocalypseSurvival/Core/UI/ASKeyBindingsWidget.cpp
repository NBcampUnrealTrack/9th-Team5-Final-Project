#include "Core/UI/ASKeyBindingsWidget.h"

#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/InputKeySelector.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "InputMappingContext.h"
#include "InputAction.h"

void UASKeyBindingRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	KeySelector->SetAllowModifierKeys(false);
	KeySelector->SetAllowGamepadKeys(false);
	KeySelector->OnKeySelected.AddUniqueDynamic(this, &ThisClass::HandleKeySelected);
	KeySelector->OnIsSelectingKeyChanged.AddUniqueDynamic(this, &ThisClass::HandleSelectingKeyChanged);
	// Esc 는 키 지정을 취소하고 기존 키(저장한 키, 없으면 기본 키)를 그대로 둔다.
	KeySelector->EscapeKeys = { EKeys::Escape };
}

void UASKeyBindingRowWidget::NativeDestruct()
{
	if (KeySelector)
	{
		KeySelector->OnKeySelected.RemoveDynamic(this, &ThisClass::HandleKeySelected);
		KeySelector->OnIsSelectingKeyChanged.RemoveDynamic(this, &ThisClass::HandleSelectingKeyChanged);
	}
	SetCapturing(false);
	Super::NativeDestruct();
}

void UASKeyBindingRowWidget::SetCapturing(const bool bCapturing)
{
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UASLocalSettingsSubsystem* Settings = Player->GetSubsystem<UASLocalSettingsSubsystem>()) Settings->SetCapturingKey(bCapturing);
	}
}

void UASKeyBindingRowWidget::HandleSelectingKeyChanged()
{
	SetCapturing(KeySelector && KeySelector->GetIsSelectingKey());
}

void UASKeyBindingRowWidget::SetMessage(const FText& Text)
{
	if (!MessageLabel) return;
	MessageLabel->SetText(Text);
	// 메시지가 없으면 줄 높이를 차지하지 않게 접는다.
	MessageLabel->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
}

void UASKeyBindingRowWidget::SetMapping(UInputMappingContext* Context, const int32 Index)
{
	bMenuShortcut = false;
	MappingContext = Context;
	MappingIndex = Index;
	if (!Context || !Context->GetMappings().IsValidIndex(Index)) return;
	const FEnhancedActionKeyMapping& Mapping = Context->GetMappings()[Index];
	FString Label = GetNameSafe(Mapping.Action);
	Label.RemoveFromStart(TEXT("IA_"));
	// 표시 이름 우선순위: Frontend 설정 > 매핑의 표시 이름 > 에셋 이름.
	FText Text = GetDefault<UASFrontendSettings>()->FindKeyBindingLabel(FName(*Label));
	if (Text.IsEmpty()) Text = Mapping.GetDisplayName();
	ActionLabel->SetText(Text.IsEmpty() ? FText::FromString(Label) : Text);
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (const UASLocalSettingsSubsystem* Settings = Player->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			bUpdatingKey = true;
			KeySelector->SetSelectedKey(FInputChord(Settings->GetMappedKey(Context, Index)));
			bUpdatingKey = false;
		}
	}
}

void UASKeyBindingRowWidget::SetMenuShortcut(EASMenuShortcut Shortcut)
{
	bMenuShortcut = true;
	MenuShortcut = Shortcut;
	for (const auto& Definition : UASFrontendSettings::GetMenuShortcuts())
		if (Definition.Shortcut == Shortcut) { ActionLabel->SetText(Definition.Label); break; }
	if (const auto* Player = GetOwningLocalPlayer())
		if (const auto* Settings = Player->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			bUpdatingKey = true;
			KeySelector->SetSelectedKey(FInputChord(Settings->GetMenuShortcutKey(Shortcut)));
			bUpdatingKey = false;
		}
}

void UASKeyBindingRowWidget::HandleKeySelected(const FInputChord Key)
{
	if (bUpdatingKey) return;
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UASLocalSettingsSubsystem* Settings = Player ? Player->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	if (!Settings) return;
	FText Error;
	if (Key.bCtrl || Key.bAlt || Key.bShift || Key.bCmd)
	{
		Error = FText::FromString(TEXT("보조키 조합 없이 키 하나를 선택해 주세요."));
	}
	else if (bMenuShortcut)
	{
		Settings->SetMenuShortcutKey(MenuShortcut, Key.Key, Error);
	}
	else
	{
		if (Settings->SetMappedKey(MappingContext, MappingIndex, Key.Key, Error))
		{
			const auto& Mappings = MappingContext->GetMappings();
			for (int32 Index = 0; Index < Mappings.Num(); ++Index)
			{
				if (Index != MappingIndex && Mappings[Index].Action != Mappings[MappingIndex].Action
					&& Settings->GetMappedKey(MappingContext, Index) == Key.Key)
				{
					Error = FText::FromString(TEXT("저장했습니다. 다른 동작과 같은 키를 사용합니다. 의도한 중복인지 확인해 주세요."));
					break;
				}
			}
		}
	}
	SetMessage(Error);
	if (bMenuShortcut) SetMenuShortcut(MenuShortcut);
	else SetMapping(MappingContext, MappingIndex);
}

void UASKeyBindingsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ResetButton) ResetButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ResetKeys);
	if (BackButton) BackButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ClosePanel);
}

void UASKeyBindingsWidget::NativeDestruct()
{
	if (ResetButton) ResetButton->OnClicked.RemoveDynamic(this, &ThisClass::ResetKeys);
	if (BackButton) BackButton->OnClicked.RemoveDynamic(this, &ThisClass::ClosePanel);
	Super::NativeDestruct();
}

void UASKeyBindingsWidget::SetMappingContext(UInputMappingContext* Context)
{
	MappingContext = Context;
	RebuildRows();
}

void UASKeyBindingsWidget::AddRow(TFunctionRef<void(UASKeyBindingRowWidget*)> Setup)
{
	TSubclassOf<UASKeyBindingRowWidget> Class = EntryWidgetClass;
	if (!Class) Class = GetDefault<UASFrontendSettings>()->KeyBindingRowWidgetClass.LoadSynchronous();
	if (!Class)
	{
		UE_LOG(LogTemp, Warning, TEXT("[KeyBindings] Set EntryWidgetClass or Frontend > KeyBindingRowWidgetClass."));
		return;
	}
	UASKeyBindingRowWidget* Row = CreateWidget<UASKeyBindingRowWidget>(GetOwningPlayer(), Class);
	if (!Row) return;
	Setup(Row);
	if (UVerticalBoxSlot* BoxSlot = Cast<UVerticalBoxSlot>(Rows->AddChild(Row))) BoxSlot->SetPadding(FMargin(0.0f, RowPadding));
}

void UASKeyBindingsWidget::RebuildRows()
{
	if (!Rows) return;
	Rows->ClearChildren();
	for (int32 Index = 0; MappingContext && Index < MappingContext->GetMappings().Num(); ++Index)
	{
		const FEnhancedActionKeyMapping& Mapping = MappingContext->GetMappings()[Index];
		if (!Mapping.Action || !Mapping.Key.IsValid() || Mapping.Key.IsGamepadKey() || Mapping.Key.IsAnalog()) continue;
		AddRow([this, Index](UASKeyBindingRowWidget* Row) { Row->SetMapping(MappingContext, Index); });
	}
	for (const auto& Definition : UASFrontendSettings::GetMenuShortcuts())
	{
		AddRow([&Definition](UASKeyBindingRowWidget* Row) { Row->SetMenuShortcut(Definition.Shortcut); });
	}
}

void UASKeyBindingsWidget::ResetKeys()
{
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UASLocalSettingsSubsystem* Settings = Player->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			Settings->ResetMappedKeys(MappingContext);
			Settings->ResetMenuShortcutKeys();
		}
	}
	RebuildRows();
}

void UASKeyBindingsWidget::ClosePanel()
{
	RemoveFromParent();
}
