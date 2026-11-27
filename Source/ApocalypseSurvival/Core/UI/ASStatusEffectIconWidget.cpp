#include "Core/UI/ASStatusEffectIconWidget.h"

#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Core/UI/ViewModels/ASStatusEffectListViewModel.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "Widgets/SWidget.h"

void UASStatusEffectIconWidget::SetEffect(const FASStatusEffectIconRow& Effect, int32 StackCount)
{
	if (StackCountText)
	{
		const bool bShowStackCount = StackCount > 1;
		StackCountText->SetText(bShowStackCount ? FText::AsNumber(StackCount) : FText::GetEmpty());
		StackCountText->SetVisibility(bShowStackCount ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (!EffectName.IdenticalTo(Effect.DisplayName))
	{
		EffectName = Effect.DisplayName;
		UpdateAccessibleName();
	}
	if (IconBacking)
	{
		IconBacking->SetBrushColor(Effect.Category == EASStatusEffectCategory::Buff
			? BuffBackgroundColor
			: DebuffBackgroundColor);
	}

	if (IconTexture == Effect.Icon && !IconTexture.IsNull())
	{
		return;
	}

	CancelIconLoad();
	IconTexture = Effect.Icon;
	UTexture2D* Texture = IconTexture.Get();
	UpdateIcon(Texture);
	if (Texture || IconTexture.IsNull())
	{
		return;
	}

	const TSoftObjectPtr<UTexture2D> RequestedIcon = IconTexture;
	IconLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		RequestedIcon.ToSoftObjectPath(), FStreamableDelegate::CreateWeakLambda(this, [this, RequestedIcon]()
		{
			if (IconTexture == RequestedIcon)
			{
				UpdateIcon(RequestedIcon.Get());
			}
		}));
}

void UASStatusEffectIconWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UpdateAccessibleName();
}

void UASStatusEffectIconWidget::BeginDestroy()
{
	CancelIconLoad();
	Super::BeginDestroy();
}

void UASStatusEffectIconWidget::UpdateIcon(UTexture2D* Texture)
{
	if (EffectIcon)
	{
		EffectIcon->SetBrushFromTexture(Texture, false);
	}
	SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UASStatusEffectIconWidget::CancelIconLoad()
{
	if (IconLoadHandle)
	{
		IconLoadHandle->CancelHandle();
		IconLoadHandle.Reset();
	}
}

void UASStatusEffectIconWidget::UpdateAccessibleName()
{
#if WITH_ACCESSIBILITY
	if (const TSharedPtr<SWidget> SlateWidget = GetAccessibleWidget())
	{
		SlateWidget->SetAccessibleBehavior(EAccessibleBehavior::Custom, EffectName);
		SlateWidget->SetAccessibleBehavior(EAccessibleBehavior::Custom, EffectName, EAccessibleType::Summary);
	}
#endif
}
