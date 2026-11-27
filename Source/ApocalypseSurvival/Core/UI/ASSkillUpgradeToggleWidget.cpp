#include "Core/UI/ASSkillUpgradeToggleWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Core/UI/ASSkillUpgradeUISubsystem.h"
#include "Core/UI/ViewModels/ASSkillUpgradeViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Items/UI/ASItemViewBinding.h"

const FName UASSkillUpgradeToggleWidget::ViewModelContextName(TEXT("SkillUpgradeVM"));

void UASSkillUpgradeToggleWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (Button_Toggle)
	{
		Button_Toggle->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleToggleClicked);
	}

	if (!ViewModel)
	{
		const ULocalPlayer* Local = GetOwningLocalPlayer();
		const UASSkillUpgradeUISubsystem* SkillUpgradeUI = Local ? Local->GetSubsystem<UASSkillUpgradeUISubsystem>() : nullptr;
		SetViewModel(SkillUpgradeUI ? SkillUpgradeUI->GetViewModel() : nullptr);
	}
	else
	{
		SetViewModel(ViewModel);
	}
}

void UASSkillUpgradeToggleWidget::NativeDestruct()
{
	if (Button_Toggle)
	{
		Button_Toggle->OnClicked.RemoveDynamic(this, &ThisClass::HandleToggleClicked);
	}

	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
	}

	Super::NativeDestruct();
}

void UASSkillUpgradeToggleWidget::SetViewModel(UASSkillUpgradeViewModel* InViewModel)
{
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
	}

	ViewModel = InViewModel;

	if (ViewModel)
	{
		const auto Changed = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RefreshView(); });
		using FFields = UASSkillUpgradeViewModel::FFieldNotificationClassDescriptor;
		ViewModel->AddFieldValueChangedDelegate(FFields::ToggleVisibility, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::PendingCountText, Changed);

		//WBP에서 MVVM 바인딩을 쓰는 경우 같은 ViewModel을 Manual 컨텍스트로 주입
		ASItemViewBinding::Set(this, ViewModelContextName, ViewModel);
	}

	RefreshView();
}

void UASSkillUpgradeToggleWidget::RefreshView()
{
	if (Button_Toggle)
	{
		Button_Toggle->SetVisibility(ViewModel ? ViewModel->GetToggleVisibility() : ESlateVisibility::Collapsed);
	}

	if (Button_Text)
	{
		Button_Text->SetText(ViewModel ? ViewModel->GetPendingCountText() : FText::GetEmpty());
	}
}

void UASSkillUpgradeToggleWidget::HandleToggleClicked()
{
	if (ULocalPlayer* Local = GetOwningLocalPlayer())
	{
		if (UASSkillUpgradeUISubsystem* SkillUpgradeUI = Local->GetSubsystem<UASSkillUpgradeUISubsystem>())
		{
			SkillUpgradeUI->TogglePanel();
		}
	}
}
