#include "Core/UI/ASLoadingScreenWidget.h"

#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Core/UI/ViewModels/ASLoadingScreenViewModel.h"

void UASLoadingMemberWidget::Render(const FASLoadingMemberPresentation& Member)
{
	PlayerNameText->SetText(Member.Name);
	LoadingFill->SetPercent(Member.Progress);
}

void UASLoadingScreenWidget::SetViewModel(UASLoadingScreenViewModel* InViewModel)
{
	ViewModel = InViewModel;
}

void UASLoadingScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();
	CancelButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleCancel);
	MenuButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleMenu);
	if (ViewModel)
	{
		ViewModel->AddFieldValueChangedDelegate(UASLoadingScreenViewModel::FFieldNotificationClassDescriptor::Presentation,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { Render(); }));
		Render();
	}
}

void UASLoadingScreenWidget::NativeDestruct()
{
	CancelButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleCancel);
	MenuButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleMenu);
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UASLoadingScreenWidget::Render()
{
	const FASLoadingScreenPresentation& Data = ViewModel->Presentation;
	TitleText->SetText(Data.Title);
	DetailText->SetText(Data.Detail);
	DetailText->SetVisibility(Data.Detail.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	BusyIndicator->SetVisibility(Data.bFailed ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	CancelButton->SetVisibility(Data.bCanCancel ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	MenuButton->SetVisibility(Data.bFailed ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	PartyPanel->SetVisibility(Data.Members.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	while (PartyRows->GetChildrenCount() > Data.Members.Num())
	{
		PartyRows->RemoveChildAt(PartyRows->GetChildrenCount() - 1);
	}
	for (int32 Index = 0; Index < Data.Members.Num(); ++Index)
	{
		auto* Row = Cast<UASLoadingMemberWidget>(PartyRows->GetChildAt(Index));
		if (!Row)
		{
			Row = CreateWidget<UASLoadingMemberWidget>(GetGameInstance(), PartyRowClass);
			if (!Row) break;
			PartyRows->AddChild(Row);
		}
		Row->Render(Data.Members[Index]);
	}
}

void UASLoadingScreenWidget::HandleCancel()
{
	if (ViewModel) ViewModel->Cancel();
}

void UASLoadingScreenWidget::HandleMenu()
{
	if (ViewModel) ViewModel->ReturnToMenu();
}
