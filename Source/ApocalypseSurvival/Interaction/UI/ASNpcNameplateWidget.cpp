#include "Interaction/UI/ASNpcNameplateWidget.h"
#include "Components/TextBlock.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Quests/ASQuestComponent.h"
#include "Quests/Dialogue/ASQuestNpc.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

void UASNpcNameplateWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Visible);
	SetCursor(EMouseCursor::Hand);
	BindLocalQuests();
}

void UASNpcNameplateWidget::NativeDestruct()
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(BindRetryTimer);
	if (LocalQuests.IsValid()) LocalQuests->OnQuestsChanged.RemoveDynamic(this, &ThisClass::RefreshQuestIndicator);
	LocalQuests.Reset();
	Super::NativeDestruct();
}

void UASNpcNameplateWidget::SetNpcActor(AActor* Npc)
{
	NpcActor = Npc;
	BindLocalQuests();
}

void UASNpcNameplateWidget::BindLocalQuests()
{
	const auto* Npc = Cast<AASQuestNpc>(NpcActor.Get());
	const APlayerController* Player = GetOwningPlayer();
	if (!Player && GetWorld())
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			if (It->Get() && It->Get()->IsLocalController()) { Player = It->Get(); break; }
	auto* Quests = Npc && Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASQuestComponent>() : nullptr;
	if (LocalQuests.Get() != Quests)
	{
		if (LocalQuests.IsValid()) LocalQuests->OnQuestsChanged.RemoveDynamic(this, &ThisClass::RefreshQuestIndicator);
		LocalQuests = Quests;
		if (Quests) Quests->OnQuestsChanged.AddUniqueDynamic(this, &ThisClass::RefreshQuestIndicator);
	}
	RefreshQuestIndicator();
	if (!GetWorld()) return;
	// Only retry until the local PlayerState arrives; ordinary updates use its personal quest event.
	if (Npc && !Quests)
	{
		if (!GetWorld()->GetTimerManager().IsTimerActive(BindRetryTimer))
			GetWorld()->GetTimerManager().SetTimer(BindRetryTimer, this, &ThisClass::BindLocalQuests, .25f, true);
	}
	else GetWorld()->GetTimerManager().ClearTimer(BindRetryTimer);
}

void UASNpcNameplateWidget::RefreshQuestIndicator()
{
	const auto* Npc = Cast<AASQuestNpc>(NpcActor.Get());
	QuestIndicator = Npc && LocalQuests.IsValid() ? LocalQuests->GetNpcQuestIndicator(Npc->GetNpcId()) : EASQuestNpcIndicator::None;
	if (QuestIndicatorText)
	{
		QuestIndicatorText->SetText(FText::FromString(QuestIndicator == EASQuestNpcIndicator::ReadyToTurnIn ? TEXT("?")
			: QuestIndicator == EASQuestNpcIndicator::Available ? TEXT("!") : TEXT("")));
		QuestIndicatorText->SetVisibility(QuestIndicator == EASQuestNpcIndicator::None ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

FReply UASNpcNameplateWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton || Event.GetEffectingButton() == EKeys::RightMouseButton)
	{
		APlayerController* Player = GetOwningPlayer();
		if (!Player && GetWorld()) Player = GetWorld()->GetFirstPlayerController();
		if (auto* Controller = Cast<AASPlayerController>(Player)) Controller->RequestNpcInteraction(NpcActor.Get());
		// Consume even a blocked request so the same click cannot move or attack behind the label.
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, Event);
}

FReply UASNpcNameplateWidget::NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return NativeOnMouseButtonDown(Geometry, Event);
}

void UASNpcNameplateWidget::SetNpcText(const FText& Name, const FText& Role)
{
	const FText Title = Name.IsEmpty() ? Role : Name;
	NameText->SetText(Title);
	RoleText->SetText(Role);
	RoleText->SetVisibility(Role.IsEmpty() || Role.EqualTo(Title) ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}
