#include "Core/UI/ASStatusEffectIconListWidget.h"

#include "Components/HorizontalBox.h"
#include "Core/UI/ASStatusEffectIconWidget.h"
#include "Core/UI/ViewModels/ASStatusEffectListViewModel.h"

void UASStatusEffectIconListWidget::SetViewModel(UASStatusEffectListViewModel* Model)
{
	UnbindViewModel();
	ViewModel = Model;
	if (ViewModel)
	{
		using FFields = UASStatusEffectListViewModel::FFieldNotificationClassDescriptor;
		ActiveEffectsChangedHandle = ViewModel->AddFieldValueChangedDelegate(FFields::ActiveEffects,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { RefreshIcons(); }));
	}
	RefreshIcons();
}

void UASStatusEffectIconListWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetViewModel(ViewModel);
}

void UASStatusEffectIconListWidget::NativeDestruct()
{
	UnbindViewModel();
	Super::NativeDestruct();
}

void UASStatusEffectIconListWidget::UnbindViewModel()
{
	if (ViewModel && ActiveEffectsChangedHandle.IsValid())
	{
		using FFields = UASStatusEffectListViewModel::FFieldNotificationClassDescriptor;
		ViewModel->RemoveFieldValueChangedDelegate(FFields::ActiveEffects, ActiveEffectsChangedHandle);
		ActiveEffectsChangedHandle.Reset();
	}
}

void UASStatusEffectIconListWidget::RefreshIcons()
{
	if (!IconsPanel)
	{
		return;
	}

	TArray<UASStatusEffectIconWidget*> OrderedIcons;
	TMap<FGameplayTag, TObjectPtr<UASStatusEffectIconWidget>> UpdatedIconsByTag;
	if (ViewModel && IconWidgetClass)
	{
		const TArray<FASActiveStatusEffect>& Effects = ViewModel->GetActiveEffects();
		OrderedIcons.Reserve(Effects.Num());
		UpdatedIconsByTag.Reserve(Effects.Num());
		for (const FASActiveStatusEffect& Effect : Effects)
		{
			const FGameplayTag Tag = Effect.Definition.EffectTag;
			UASStatusEffectIconWidget* Icon = IconsByTag.FindRef(Tag);
			if (!Icon)
			{
				Icon = CreateWidget<UASStatusEffectIconWidget>(this, IconWidgetClass);
			}
			if (Icon)
			{
				Icon->SetEffect(Effect.Definition, Effect.StackCount);
				OrderedIcons.Add(Icon);
				UpdatedIconsByTag.Add(Tag, Icon);
			}
		}
	}
	IconsByTag = MoveTemp(UpdatedIconsByTag);

	bool bOrderChanged = IconsPanel->GetChildrenCount() != OrderedIcons.Num();
	for (int32 Index = 0; !bOrderChanged && Index < OrderedIcons.Num(); ++Index)
	{
		bOrderChanged = IconsPanel->GetChildAt(Index) != OrderedIcons[Index];
	}
	if (bOrderChanged)
	{
		IconsPanel->ClearChildren();
		for (UASStatusEffectIconWidget* Icon : OrderedIcons)
		{
			IconsPanel->AddChildToHorizontalBox(Icon);
		}
	}
	SetVisibility(OrderedIcons.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}
