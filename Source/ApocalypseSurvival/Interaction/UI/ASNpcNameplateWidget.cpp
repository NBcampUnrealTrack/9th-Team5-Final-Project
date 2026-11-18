#include "Interaction/UI/ASNpcNameplateWidget.h"
#include "Components/TextBlock.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"

void UASNpcNameplateWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Visible);
	SetCursor(EMouseCursor::Hand);
}

void UASNpcNameplateWidget::SetNpcActor(AActor* Npc)
{
	NpcActor = Npc;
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
