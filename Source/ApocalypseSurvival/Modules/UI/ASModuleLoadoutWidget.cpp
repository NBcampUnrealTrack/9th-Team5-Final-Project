#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Modules/UI/ViewModels/ASModuleLoadoutViewModel.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Items/UI/ASMenuStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

void UASModuleLoadoutWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	WidgetTree->RootWidget = Scroll;
	Rows = WidgetTree->ConstructWidget<UVerticalBox>();
	Scroll->AddChild(Rows);
}

void UASModuleLoadoutWidget::NativeConstruct()
{
	if (!ViewModel) ViewModel = NewObject<UASModuleLoadoutViewModel>(this);
	ViewModel->Initialize(GetOwningPlayer());
	if (PreviewLoadout.IsSet()) ViewModel->SetPreviewLoadout(PreviewLoadout.GetValue());
	Super::NativeConstruct();
	ASItemViewBinding::Set(this, TEXT("ModuleLoadoutVM"), ViewModel);
	ViewModel->RemoveAllFieldValueChangedDelegates(this);
	ViewModel->AddFieldValueChangedDelegate(UASModuleLoadoutViewModel::FFieldNotificationClassDescriptor::Presentation,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this, [this](UObject*, UE::FieldNotification::FFieldId) { Refresh(); }));
	Refresh();
}

void UASModuleLoadoutWidget::NativeDestruct()
{
	if (ViewModel) { ViewModel->RemoveAllFieldValueChangedDelegates(this); ViewModel->Shutdown(); }
	Super::NativeDestruct();
}

void UASModuleLoadoutWidget::ShowLobbyLoadout(const TArray<FASModuleInstanceData>& Instances)
{
	PreviewLoadout = Instances;
	if (ViewModel) ViewModel->SetPreviewLoadout(Instances);
	Refresh();
}

void UASModuleLoadoutWidget::ShowAppliedLoadout()
{
	PreviewLoadout.Reset();
	if (ViewModel) ViewModel->ClearPreviewLoadout();
	Refresh();
}

void UASModuleLoadoutWidget::SetSidebarLayout(bool bEnabled, int32 InHighlightedSlot)
{
	if (bSidebarLayout == bEnabled && HighlightedSlot == InHighlightedSlot) return;
	bSidebarLayout = bEnabled;
	HighlightedSlot = InHighlightedSlot;
	Refresh();
}

void UASModuleLoadoutWidget::Refresh()
{
	if (!Rows) return;
	SlotCards.Reset();
	Rows->ClearChildren();
	auto Text = [&](UVerticalBox* Parent, const FText& Value, int32 Size, FLinearColor Color, bool bBold = false)
	{
		UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>();
		Block->SetText(Value); Block->SetAutoWrapText(true);
		ASMenuStyle::StyleText(Block, Size, Color, bBold);
		Parent->AddChildToVerticalBox(Block)->SetPadding(FMargin(0.f, 0.f, 0.f, bSidebarLayout ? 6.f : 12.f));
	};
	Text(Rows, NSLOCTEXT("Modules", "EquipmentTitle", "장착 모듈"), 24, ASMenuStyle::Text, true);
	Text(Rows, PreviewLoadout.IsSet()
		? NSLOCTEXT("Modules", "PreviewEquipmentHint", "다음 출격에 사용할 모듈입니다.")
		: NSLOCTEXT("Modules", "LobbyEquipmentHint", "이번 출격에 적용된 모듈입니다. 교체는 로비에서 할 수 있습니다."), 13, ASMenuStyle::Muted);
	UHorizontalBox* Slots = bSidebarLayout ? nullptr : WidgetTree->ConstructWidget<UHorizontalBox>();
	if (Slots) Rows->AddChildToVerticalBox(Slots)->SetPadding(FMargin(0.f, 20.f, 0.f, 0.f));
	if (!ViewModel) return;
	int32 SlotIndex = 0;
	for (const FASModuleSlotPresentation& Module : ViewModel->Presentation.Slots)
	{
		UBorder* Socket = WidgetTree->ConstructWidget<UBorder>();
		SlotCards.Add(Socket);
		Socket->SetVisibility(ESlateVisibility::Visible);
		if (bSidebarLayout && HighlightedSlot != INDEX_NONE)
			Socket->SetToolTipText(NSLOCTEXT("Modules", "SelectSlotHint", "클릭하여 교체할 슬롯 선택"));
		Socket->SetBrushColor(bSidebarLayout && SlotIndex == HighlightedSlot ? FLinearColor(.09f, .085f, .055f) : ASMenuStyle::Surface);
		Socket->SetPadding(bSidebarLayout ? FMargin(16.f, 12.f) : FMargin(20.f, 24.f));
		if (bSidebarLayout) Rows->AddChildToVerticalBox(Socket)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
		else
		{
			UHorizontalBoxSlot* SocketSlot = Slots->AddChildToHorizontalBox(Socket);
			SocketSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); SocketSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
		}
		UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>(); Socket->SetContent(Body);
		Text(Body, Module.SlotLabel, 12, ASMenuStyle::Accent);
		Text(Body, Module.Name, bSidebarLayout ? 18 : 20, Module.bEquipped ? ASMenuStyle::Text : ASMenuStyle::Muted, true);
		if (!Module.Description.IsEmpty()) Text(Body, Module.Description, 14, ASMenuStyle::Muted);
		if (!Module.Effects.IsEmpty()) Text(Body, Module.Effects, 13, ASMenuStyle::Text);
		++SlotIndex;
	}
}

FReply UASModuleLoadoutWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (bSidebarLayout && HighlightedSlot != INDEX_NONE && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		for (int32 Index = 0; Index < SlotCards.Num(); ++Index)
		{
			if (SlotCards[Index]->GetCachedGeometry().IsUnderLocation(MouseEvent.GetScreenSpacePosition()))
			{
				OnSlotSelected.ExecuteIfBound(Index);
				return FReply::Handled();
			}
		}
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}
