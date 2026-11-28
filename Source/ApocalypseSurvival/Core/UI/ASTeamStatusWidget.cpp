#include "Core/UI/ASTeamStatusWidget.h"

#include "Components/Button.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/UI/ViewModels/ASTeamStatusViewModel.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

void UASTeamMemberWidget::SetViewModel(UASTeamMemberViewModel* Model)
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	ViewModel = Model;
	if (ViewModel)
	{
		const auto Changed = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RefreshView(); });
		using FFields = UASTeamMemberViewModel::FFieldNotificationClassDescriptor;
		ViewModel->AddFieldValueChangedDelegate(FFields::PlayerNameText, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::HealthText, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::HealthPercent, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::StatusText, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::StatusColor, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::bCanFocusCamera, Changed);
	}
	RefreshView();
}

void UASTeamMemberWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (FocusButton) FocusButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleFocusClicked);
	SetViewModel(ViewModel);
}

void UASTeamMemberWidget::NativeDestruct()
{
	if (FocusButton) FocusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleFocusClicked);
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UASTeamMemberWidget::HandleFocusClicked()
{
	if (ViewModel) ViewModel->FocusCamera();
}

void UASTeamMemberWidget::RefreshView()
{
	if (FocusButton)
	{
		FocusButton->SetVisibility(ViewModel && ViewModel->CanFocusCamera()
			? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	}
	if (!ViewModel) return;
	if (PlayerNameText) PlayerNameText->SetText(ViewModel->GetPlayerNameText());
	if (HealthText) HealthText->SetText(ViewModel->GetHealthText());
	if (HealthBar) HealthBar->SetPercent(ViewModel->GetHealthPercent());
	if (StatusText)
	{
		StatusText->SetText(ViewModel->GetStatusText());
		StatusText->SetColorAndOpacity(ViewModel->GetStatusColor());
	}
}

void UASTeamStatusWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ViewModel = NewObject<UASTeamStatusViewModel>(this);
	ViewModel->AddFieldValueChangedDelegate(UASTeamStatusViewModel::FFieldNotificationClassDescriptor::Members,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RebuildRows(); }));
	RefreshRoster();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RefreshTimer, this, &ThisClass::RefreshRoster, 0.2f, true);
	}
}

void UASTeamStatusWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(RefreshTimer);
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (TeamList) TeamList->ClearChildren();
	ViewModel = nullptr;
	Super::NativeDestruct();
}

void UASTeamStatusWidget::RefreshRoster()
{
	const APlayerController* Player = GetOwningPlayer();
	const UWorld* World = GetWorld();
	if (ViewModel) ViewModel->Refresh(World ? World->GetGameState<AASGameState>() : nullptr,
		Player ? Player->GetPlayerState<AASPlayerState>() : nullptr);
	SetVisibility(ViewModel && !ViewModel->GetMembers().IsEmpty() ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UASTeamStatusWidget::RebuildRows()
{
	if (!TeamList || !ViewModel || !MemberWidgetClass) return;
	TeamList->ClearChildren();
	for (UASTeamMemberViewModel* Member : ViewModel->GetMembers())
	{
		UASTeamMemberWidget* Row = CreateWidget<UASTeamMemberWidget>(GetOwningPlayer(), MemberWidgetClass);
		if (!Row) continue;
		Row->SetViewModel(Member);
		TeamList->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
	}
}
