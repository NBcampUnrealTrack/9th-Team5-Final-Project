#include "Core/UI/ASSkillTooltipWidget.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Core/UI/ViewModels/ASSkillSlotViewModel.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"

namespace ASSkillTooltipWidgetPrivate
{
	//플레이어마다 툴팁 하나 (PIE 여러 창도 각자 따로)
	TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<UASSkillTooltipWidget>> ActiveTooltips;

	UASSkillTooltipWidget* FindTooltip(APlayerController* Player)
	{
		for (auto It = ActiveTooltips.CreateIterator(); It; ++It)
		{
			//사라진 플레이어·위젯은 정리
			if (!It.Key().IsValid() || !It.Value().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		const TWeakObjectPtr<UASSkillTooltipWidget>* Found = ActiveTooltips.Find(Player);
		return Found ? Found->Get() : nullptr;
	}

	//빈 글은 숨기고 있으면 표시
	void SetOptionalText(UTextBlock* TextBlock, const FText& Text)
	{
		if (!TextBlock)
		{
			return;
		}
		TextBlock->SetText(Text);
		TextBlock->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UASSkillTooltipWidget::ShowSkillTooltip(UUserWidget* Requester, TSubclassOf<UASSkillTooltipWidget> TooltipClass,
	const UASSkillSlotViewModel* SlotViewModel)
{
	using namespace ASSkillTooltipWidgetPrivate;

	APlayerController* Player = Requester ? Requester->GetOwningPlayer() : nullptr;
	if (!Player || !TooltipClass)
	{
		return;
	}

	//처음이거나 다른 툴팁 클래스로 바뀌었으면 새로 만들어 화면에 올림
	UASSkillTooltipWidget* Tooltip = FindTooltip(Player);
	if (!Tooltip || !Tooltip->IsA(TooltipClass) || !Tooltip->IsInViewport())
	{
		if (Tooltip)
		{
			Tooltip->RemoveFromParent();
		}
		Tooltip = CreateWidget<UASSkillTooltipWidget>(Player, TooltipClass);
		if (!Tooltip)
		{
			return;
		}
		Tooltip->AddToViewportAtPlacement();
		ActiveTooltips.Add(Player, Tooltip);
	}

	Tooltip->ShownBy = Requester;
	const bool bHasSkill = Tooltip->SetFromSlot(SlotViewModel);
	Tooltip->SetVisibility(bHasSkill ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UASSkillTooltipWidget::HideSkillTooltip(UUserWidget* Requester)
{
	using namespace ASSkillTooltipWidgetPrivate;

	APlayerController* Player = Requester ? Requester->GetOwningPlayer() : nullptr;
	UASSkillTooltipWidget* Tooltip = Player ? FindTooltip(Player) : nullptr;
	if (!Tooltip || Tooltip->ShownBy.Get() != Requester)
	{
		return;
	}

	Tooltip->ShownBy.Reset();
	Tooltip->SetVisibility(ESlateVisibility::Collapsed);
}

void UASSkillTooltipWidget::AddToViewportAtPlacement()
{
	AddToViewport(ViewportZOrder);
	// SetPositionInViewport resets the viewport anchors to (0,0), so it must run before SetAnchorsInViewport.
	SetPositionInViewport(ViewportOffset, false);
	SetAnchorsInViewport(FAnchors(ViewportAnchor.X, ViewportAnchor.Y));
	SetAlignmentInViewport(ViewportAlignment);
	SetVisibility(ESlateVisibility::Collapsed);
}

bool UASSkillTooltipWidget::SetFromSlot(const UASSkillSlotViewModel* SlotViewModel)
{
	if (!SlotViewModel)
	{
		return false;
	}

	const FASSkillTooltipData Data = SlotViewModel->GetTooltipData();
	SetTooltipData(Data, SlotViewModel->GetKeyBindText());
	return Data.bValid;
}

void UASSkillTooltipWidget::SetTooltipData(const FASSkillTooltipData& Data, const FText& InKeyText)
{
	using namespace ASSkillTooltipWidgetPrivate;

	//툴팁이 마우스를 가로채지 않게
	SetIsFocusable(false);
	SetVisibility(ESlateVisibility::HitTestInvisible);

	SetOptionalText(SkillNameText, Data.Name);
	SetOptionalText(KeyText, InKeyText);
	SetOptionalText(DescriptionText, Data.Description);
	SetOptionalText(CooldownText, Data.CooldownText);
	
	if (Data.CostText.IsEmpty())
	{
		SetOptionalText(CostText, FText::FromString(TEXT("소모값 없음")));
	}
	else
	{
		SetOptionalText(CostText, Data.CostText);	
	}

	if (SkillIcon)
	{
		SkillIcon->SetBrushFromTexture(Data.Icon);
		SkillIcon->SetVisibility(Data.Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}
