#include "Core/UI/ASKeyBindingsWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/InputKeySelector.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "InputMappingContext.h"
#include "InputAction.h"

void UASKeyBindingRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>();
	WidgetTree->RootWidget = Root;
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
	Root->AddChildToVerticalBox(Line);
	ActionLabel = WidgetTree->ConstructWidget<UTextBlock>();
	Line->AddChildToHorizontalBox(ActionLabel)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	KeySelector = WidgetTree->ConstructWidget<UInputKeySelector>();
	KeySelector->SetAllowModifierKeys(false);
	KeySelector->SetAllowGamepadKeys(false);
	Line->AddChildToHorizontalBox(KeySelector)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	KeySelector->OnKeySelected.AddUniqueDynamic(this, &ThisClass::HandleKeySelected);
	ErrorLabel = WidgetTree->ConstructWidget<UTextBlock>();
	Root->AddChildToVerticalBox(ErrorLabel);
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
	ActionLabel->SetText(Mapping.GetDisplayName().IsEmpty() ? FText::FromString(Label) : Mapping.GetDisplayName());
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
	switch (Shortcut)
	{
	case EASMenuShortcut::ToggleModules: ActionLabel->SetText(NSLOCTEXT("MenuInput", "ToggleModules", "모듈창 열기 / 닫기")); break;
	case EASMenuShortcut::ActivateModule: ActionLabel->SetText(NSLOCTEXT("MenuInput", "ActivateModule", "모듈 장착 / 해제")); break;
	case EASMenuShortcut::ToggleCrafting: ActionLabel->SetText(NSLOCTEXT("MenuInput", "ToggleCrafting", "제작창 열기 / 닫기")); break;
	}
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
	ErrorLabel->SetText(Error);
	if (bMenuShortcut) SetMenuShortcut(MenuShortcut);
	else SetMapping(MappingContext, MappingIndex);
}

void UASKeyBindingsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(FLinearColor(0.02f, 0.02f, 0.02f, 0.98f));
	Background->SetPadding(FMargin(40.0f));
	WidgetTree->RootWidget = Background;
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	Background->SetContent(Layout);
	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>();
	Title->SetText(FText::FromString(TEXT("키 바인딩 - 변경 즉시 저장됩니다.")));
	Layout->AddChildToVerticalBox(Title);
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	Layout->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Rows = WidgetTree->ConstructWidget<UVerticalBox>();
	Scroll->AddChild(Rows);
	UButton* Reset = WidgetTree->ConstructWidget<UButton>();
	UTextBlock* ResetText = WidgetTree->ConstructWidget<UTextBlock>();
	ResetText->SetText(FText::FromString(TEXT("기본 키로 복원")));
	Reset->SetContent(ResetText);
	Reset->OnClicked.AddUniqueDynamic(this, &ThisClass::ResetKeys);
	Layout->AddChildToVerticalBox(Reset);
	UButton* Close = WidgetTree->ConstructWidget<UButton>();
	UTextBlock* CloseText = WidgetTree->ConstructWidget<UTextBlock>();
	CloseText->SetText(FText::FromString(TEXT("뒤로 가기")));
	Close->SetContent(CloseText);
	Close->OnClicked.AddUniqueDynamic(this, &ThisClass::ClosePanel);
	Layout->AddChildToVerticalBox(Close);
}

void UASKeyBindingsWidget::SetMappingContext(UInputMappingContext* Context)
{
	MappingContext = Context;
	RebuildRows();
}

void UASKeyBindingsWidget::RebuildRows()
{
	if (!Rows) return;
	Rows->ClearChildren();
	for (int32 Index = 0; MappingContext && Index < MappingContext->GetMappings().Num(); ++Index)
	{
		const FEnhancedActionKeyMapping& Mapping = MappingContext->GetMappings()[Index];
		if (!Mapping.Action || !Mapping.Key.IsValid() || Mapping.Key.IsGamepadKey() || Mapping.Key.IsAnalog()) continue;
		UASKeyBindingRowWidget* Row = CreateWidget<UASKeyBindingRowWidget>(GetOwningPlayer());
		if (!Row) continue;
		Row->SetMapping(MappingContext, Index);
		Rows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.0f, 6.0f));
	}
	for (const auto Shortcut : {EASMenuShortcut::ToggleModules, EASMenuShortcut::ActivateModule, EASMenuShortcut::ToggleCrafting})
	{
		if (auto* Row = CreateWidget<UASKeyBindingRowWidget>(GetOwningPlayer()))
		{
			Row->SetMenuShortcut(Shortcut);
			Rows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.0f, 6.0f));
		}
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
