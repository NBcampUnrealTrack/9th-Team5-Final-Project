#include "Quests/UI/ASQuestEntryWidget.h"

#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Quests/UI/ViewModels/ASQuestEntryViewModel.h"

void UASQuestItemRowWidget::SetItem(const FASQuestItemPresentation& Item)
{
	UTexture2D* Texture = Item.Icon.IsNull() ? nullptr : Item.Icon.LoadSynchronous();
	ItemIcon->SetBrushFromTexture(Texture, true);
	ItemIconFrame->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ItemName->SetText(Item.Name);
	ItemAcquisition->SetText(Item.Acquisition);
}

void UASQuestEntryWidget::SetViewModel(UASQuestEntryViewModel* Model)
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	ViewModel = Model;
	BindViewModel();
}

void UASQuestEntryWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BindViewModel();
}

void UASQuestEntryWidget::NativeDestruct()
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UASQuestEntryWidget::BindViewModel()
{
	ASItemViewBinding::Set(this, TEXT("QuestEntryVM"), ViewModel);
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel->AddFieldValueChangedDelegate(UASQuestEntryViewModel::FFieldNotificationClassDescriptor::Presentation,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { RefreshItemRows(); }));
	}
	RefreshItemRows();
}

void UASQuestEntryWidget::RefreshItemRows()
{
	if (!QuestItemRows || !QuestItems || !ItemRowClass) return;
	QuestItemRows->ClearChildren();
	if (ViewModel)
	{
		for (const FASQuestItemPresentation& Item : ViewModel->Presentation.Items)
		{
			auto* Row = CreateWidget<UASQuestItemRowWidget>(this, ItemRowClass);
			if (!Row) continue;
			Row->SetItem(Item);
			QuestItemRows->AddChild(Row);
		}
	}
	QuestItems->SetVisibility(QuestItemRows->GetChildrenCount() == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
