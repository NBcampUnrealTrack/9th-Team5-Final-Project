#include "Core/UI/ASKeyBindingsWidget.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/InputKeySelector.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/Settings/ASKeyDisplayNames.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "InputMappingContext.h"
#include "InputAction.h"

void UASKeyBindingRowWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	RefreshKeyText();
	RefreshRowBackground();
}

void UASKeyBindingRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	KeySelector->SetAllowModifierKeys(false);
	KeySelector->SetAllowGamepadKeys(false);
	KeySelector->OnKeySelected.AddUniqueDynamic(this, &ThisClass::HandleKeySelected);
	KeySelector->OnIsSelectingKeyChanged.AddUniqueDynamic(this, &ThisClass::HandleSelectingKeyChanged);
	// Esc 는 키 지정을 취소하고 기존 키(저장한 키, 없으면 기본 키)를 그대로 둔다.
	KeySelector->SetEscapeKeys({ EKeys::Escape });
	if (ResetButton) ResetButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleResetKey);
}

void UASKeyBindingRowWidget::NativeDestruct()
{
	if (KeySelector)
	{
		KeySelector->OnKeySelected.RemoveDynamic(this, &ThisClass::HandleKeySelected);
		KeySelector->OnIsSelectingKeyChanged.RemoveDynamic(this, &ThisClass::HandleSelectingKeyChanged);
	}
	if (ResetButton) ResetButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleResetKey);
	bRowHovered = false;
	bRowFocused = false;
	SetCapturing(false);
	Super::NativeDestruct();
}

void UASKeyBindingRowWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Super::NativeOnMouseEnter(Geometry, Event);
	bRowHovered = true;
	RefreshRowBackground();
	OnRowFocused.Broadcast(this);
}

void UASKeyBindingRowWidget::NativeOnMouseLeave(const FPointerEvent& Event)
{
	Super::NativeOnMouseLeave(Event);
	bRowHovered = false;
	RefreshRowBackground();
}

void UASKeyBindingRowWidget::NativeOnAddedToFocusPath(const FFocusEvent& Event)
{
	Super::NativeOnAddedToFocusPath(Event);
	bRowFocused = true;
	RefreshRowBackground();
	OnRowFocused.Broadcast(this);
}

void UASKeyBindingRowWidget::NativeOnRemovedFromFocusPath(const FFocusEvent& Event)
{
	Super::NativeOnRemovedFromFocusPath(Event);
	bRowFocused = false;
	RefreshRowBackground();
}

void UASKeyBindingRowWidget::RefreshRowBackground()
{
	if (RowBackground) RowBackground->SetBrushColor(bRowHovered || bRowFocused ? HoverColor : NormalColor);
}

FText UASKeyBindingRowWidget::GetActionLabel() const
{
	return ActionLabel ? ActionLabel->GetText() : FText::GetEmpty();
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
	RefreshKeyText();
}

void UASKeyBindingRowWidget::SetDisplayedKey(const FKey& Key)
{
	const TGuardValue<bool> Updating(bUpdatingKey, true);
	KeySelector->SetSelectedKey(FInputChord(Key));
	RefreshKeyText();
}

void UASKeyBindingRowWidget::RefreshKeyText()
{
	if (!KeySelector) return;
	const bool bSelecting = KeySelector->GetIsSelectingKey();
	const FKey Key = KeySelector->GetSelectedKey().Key;
	UTexture2D* Icon = nullptr;
	if (KeyIcon && !bSelecting)
	{
		if (const TSoftObjectPtr<UTexture2D>* Texture = KeyIcons.Find(Key)) Icon = Texture->LoadSynchronous();
	}
	if (KeyIcon)
	{
		KeyIcon->SetBrushFromTexture(Icon);
		KeyIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (KeyChip) KeyChip->SetVisibility(KeyText && !Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (KeyText || KeyIcon)
	{
		KeySelector->SetTextBlockVisibility(KeyText || Icon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (KeyText)
	{
		KeyText->SetVisibility(Icon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		KeyText->SetText(bSelecting ? NSLOCTEXT("ASKeyBindings", "SelectingKey", "키를 누르세요")
			: Key.IsValid() ? FASKeyDisplayNames::GetKeyDisplayName(Key) : KeySelector->GetNoKeySpecifiedText());
	}
	if (ResetButton)
	{
		const FKey DefaultKey = GetDefaultKey();
		const bool bEnabled = !bSelecting && DefaultKey.IsValid() && Key != DefaultKey;
		ResetButton->SetIsEnabled(bEnabled);
		ResetButton->SetRenderOpacity(bEnabled ? 1.0f : ResetDisabledOpacity);
	}
}

FKey UASKeyBindingRowWidget::GetDefaultKey() const
{
	if (bMenuShortcut) return GetDefault<UASFrontendSettings>()->GetShortcutDefault(MenuShortcut);
	if (MappingContext && MappingContext->GetMappings().IsValidIndex(MappingIndex)) return MappingContext->GetMappings()[MappingIndex].Key;
	return FKey();
}

void UASKeyBindingRowWidget::HandleResetKey()
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UASLocalSettingsSubsystem* Settings = Player ? Player->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	if (!Settings || !ResetButton || !ResetButton->GetIsEnabled()) return;
	if (bMenuShortcut)
	{
		Settings->ResetMenuShortcutKey(MenuShortcut);
		SetDisplayedKey(Settings->GetMenuShortcutKey(MenuShortcut));
	}
	else
	{
		Settings->ResetMappedKey(MappingContext, MappingIndex);
		SetDisplayedKey(Settings->GetMappedKey(MappingContext, MappingIndex));
	}
	SetMessage(FText::GetEmpty());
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
			SetDisplayedKey(Settings->GetMappedKey(Context, Index));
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
			SetDisplayedKey(Settings->GetMenuShortcutKey(Shortcut));
		}
}

void UASKeyBindingRowWidget::HandleKeySelected(const FInputChord Key)
{
	if (bUpdatingKey) return;
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UASLocalSettingsSubsystem* Settings = Player ? Player->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	if (!Settings)
	{
		RefreshKeyText();
		return;
	}
	FText Error;
	if (Key.bCtrl || Key.bAlt || Key.bShift || Key.bCmd)
	{
		Error = NSLOCTEXT("ASKeyBindings", "SingleKeyRequired", "보조키 조합 없이 키 하나를 선택해 주세요.");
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
					Error = NSLOCTEXT("ASKeyBindings", "DuplicateKeySaved", "저장했습니다. 다른 동작과 같은 키를 사용합니다. 의도한 중복인지 확인해 주세요.");
					break;
				}
			}
		}
	}
	SetMessage(Error);
	if (bMenuShortcut) SetMenuShortcut(MenuShortcut);
	else SetMapping(MappingContext, MappingIndex);
}

void UASKeyBindingsWidget::NativeConstruct()
{
	Super::NativeConstruct();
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

UASKeyBindingRowWidget* UASKeyBindingsWidget::GetFirstKeyRow() const
{
	return Rows ? Cast<UASKeyBindingRowWidget>(Rows->GetChildAt(0)) : nullptr;
}

void UASKeyBindingsWidget::HandleRowFocused(UASKeyBindingRowWidget* Row)
{
	OnKeyRowFocused.Broadcast(Row);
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
	Row->OnRowFocused.AddUObject(this, &ThisClass::HandleRowFocused);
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
