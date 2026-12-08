#include "Core/UI/ASResultWidget.h"

#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/UI/ASGameHUDWidget.h"
#include "Core/UI/ASRunModuleRewardWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ViewModels/ASRunResultViewModel.h"
#include "Engine/LocalPlayer.h"

void UASResultWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.Clear();
		MainMenuButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ReturnToLobby);
	}
	if (RetrySaveButton) RetrySaveButton->OnClicked.AddUniqueDynamic(this, &ThisClass::RetrySave);
	RenderedModules.Reset();

	ViewModel = NewObject<UASRunResultViewModel>(this);
	ViewModel->AddFieldValueChangedDelegate(UASRunResultViewModel::FFieldNotificationClassDescriptor::Presentation,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { Render(); }));
	ViewModel->AddFieldValueChangedDelegate(UASRunResultViewModel::FFieldNotificationClassDescriptor::WipeIntroOpacity,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderWipeOpacity(); }));
	ViewModel->Initialize(GetOwningPlayer(), RunResultSubtitle ? RunResultSubtitle->GetText() : FText::GetEmpty(),
		RunResultsBackdrop && WipeIntroOverlay ? WipeIntroSeconds : 0.0f, WipeFadeSeconds);
}

void UASResultWidget::NativeDestruct()
{
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel->Shutdown();
		ViewModel = nullptr;
	}
	if (MainMenuButton) MainMenuButton->OnClicked.RemoveDynamic(this, &ThisClass::ReturnToLobby);
	if (RetrySaveButton) RetrySaveButton->OnClicked.RemoveDynamic(this, &ThisClass::RetrySave);
	Super::NativeDestruct();
}

void UASResultWidget::Render()
{
	const FASRunResultPresentation& Data = ViewModel->Presentation;
	if (RunResultsBackdrop)
	{
		RunResultsBackdrop->SetVisibility(Data.bHasResult && !Data.bShowingWipeIntro ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (WipeIntroOverlay)
	{
		WipeIntroOverlay->SetVisibility(Data.bShowingWipeIntro ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Data.bShowingWipeIntro)
	{
		RenderWipeOpacity();
		return;
	}
	if (Data.bHideDownedStatus)
	{
		const ULocalPlayer* Local = GetOwningLocalPlayer();
		const auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
		if (auto* HUD = UI ? Cast<UASGameHUDWidget>(UI->GetHUD(TEXT("GameHUD"))) : nullptr)
		{
			HUD->HideDownedStatus();
		}
	}

	if (ResultTitleText) ResultTitleText->SetText(Data.Title);
	if (RunResultSubtitle)
	{
		RunResultSubtitle->SetText(Data.Subtitle);
		RunResultSubtitle->SetVisibility(Data.Subtitle.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
	if (PlayTimeText) PlayTimeText->SetText(Data.PlayTime);
	if (TeamScoreText) TeamScoreText->SetText(Data.TeamScore);
	if (RewardStatusText) RewardStatusText->SetText(Data.RewardStatus);
	if (RetrySaveButton)
	{
		RetrySaveButton->SetVisibility(Data.bCanRetrySave ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (MainMenuButton)
	{
		MainMenuButton->SetIsEnabled(Data.bCanReturn);
		if (auto* Label = Cast<UTextBlock>(MainMenuButton->GetContent())) Label->SetText(Data.ReturnLabel);
	}

	TArray<FGuid> Ids;
	for (const auto& Module : Data.Modules) Ids.Add(Module.InstanceId);
	if (!RewardListPanel || Ids == RenderedModules) return;
	const auto Class = GetDefault<UASFrontendSettings>()->ResultModuleEntryClass.LoadSynchronous();
	if (!Class) return;
	RewardListPanel->ClearChildren();
	for (const auto& Module : Data.Modules)
	{
		if (auto* Entry = CreateWidget<UASRunModuleRewardWidget>(GetOwningPlayer(), Class))
		{
			Entry->SetReward(Module);
			RewardListPanel->AddChild(Entry);
		}
	}
	RenderedModules = MoveTemp(Ids);
}

void UASResultWidget::RenderWipeOpacity()
{
	if (WipeIntroOverlay) WipeIntroOverlay->SetRenderOpacity(ViewModel->WipeIntroOpacity);
}

void UASResultWidget::RetrySave()
{
	if (ViewModel) ViewModel->RetrySave();
}

void UASResultWidget::ReturnToLobby()
{
	if (ViewModel) ViewModel->ReturnToLobby();
}
