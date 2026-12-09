#include "MapSystem/UI/ASZoneEffectHudWidget.h"

#include "AbilitySystemComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogASZoneEffectHud, Log, All);

#define LOCTEXT_NAMESPACE "ASZoneEffectHud"

namespace ASZoneEffectHudWidgetPrivate
{
	// 구역 효과 컴포넌트의 갱신 주기(0.25초)보다 조금 짧게 다시 계산한다.
	constexpr float RefreshInterval = 0.2f;
}

void UASZoneEffectHudRowWidget::SetLine(const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Color)
{
	LineText->SetText(Text);
	LineText->SetFont(Font);
	LineText->SetColorAndOpacity(FSlateColor(Color));
}

UASZoneEffectHudWidget::UASZoneEffectHudWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Font = FCoreStyle::GetDefaultFontStyle("Bold", 14);
	Title = LOCTEXT("Title", "구역 효과");
	SetVisibility(ESlateVisibility::Collapsed);
}

TSharedRef<SWidget> UASZoneEffectHudWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		Panel = WidgetTree->ConstructWidget<UBorder>();
		Panel->SetBrush(FSlateRoundedBoxBrush(BackgroundColor, 8.0f));
		Panel->SetPadding(FMargin(6.0f, 3.0f));
		List = WidgetTree->ConstructWidget<UVerticalBox>();
		Panel->SetContent(List);
		WidgetTree->RootWidget = Panel;
	}
	else if (WidgetTree && !List)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		if (!bWarnedAboutMissingList)
		{
			bWarnedAboutMissingList = true;
			UE_LOG(LogASZoneEffectHud, Warning, TEXT("%s has a widget tree but no UVerticalBox named 'List'."),
				*GetClass()->GetPathName());
		}
	}
	return Super::RebuildWidget();
}

void UASZoneEffectHudWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (Panel && PanelBrush.DrawAs != ESlateBrushDrawType::NoDrawType)
	{
		Panel->SetBrush(PanelBrush);
	}
	if (TitleText)
	{
		TitleText->SetText(Title);
		TitleText->SetColorAndOpacity(FSlateColor(TitleColor));
	}
}

void UASZoneEffectHudWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UWorld* World = GetWorld();
	if (List && !IsDesignTime() && World && World->IsGameWorld())
	{
		ViewModel = NewObject<UASZoneEffectHudViewModel>(this);
		ViewModel->AddFieldValueChangedDelegate(UASZoneEffectHudViewModel::FFieldNotificationClassDescriptor::DisplayedLines,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { Render(); }));
		Render();
		ViewModel->Refresh(this);
		// 효과가 없어 접혀 있는 동안에도 새 효과를 감지한다.
		World->GetTimerManager().SetTimer(RefreshTimer, FTimerDelegate::CreateWeakLambda(this,
			[this]() { ViewModel->Refresh(this); }), ASZoneEffectHudWidgetPrivate::RefreshInterval, true);
	}
}

void UASZoneEffectHudWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefreshTimer);
	}
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel = nullptr;
	}
	Super::NativeDestruct();
}

void UASZoneEffectHudViewModel::Refresh(const UObject* WorldContextObject)
{
	// 구역 효과에는 서버의 UASZoneEffectComponent::UpdateEffects와 같은 조건을 적용한다.
	TArray<FASZoneEffectDisplayLine> Lines;
	const UWorld* World = WorldContextObject->GetWorld();
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(WorldContextObject);
	const UASMapDefinition* MapDefinition = MapState ? MapState->GetMapDefinition() : nullptr;
	const UASZoneEffectDefinition* Effects = MapDefinition ? MapDefinition->ZoneEffectDefinition.Get() : nullptr;
	if (ValidatedEffectDefinition.Get() != Effects)
	{
		ValidatedEffectDefinition = Effects;
		TArray<FString> Errors;
		// 화면 값 오류로 HUD 효과 표시가 꺼지지 않게 한다.
		bEffectDefinitionValid = Effects && Effects->ValidateDefinition(Errors, false);
	}
	const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
	const APawn* Pawn = UASMapFunctionLibrary::GetLocalViewPawn(WorldContextObject);
	const FASZoneHudInfo Info = Pawn ? UASMapFunctionLibrary::GetZoneHudInfoAtLocation(WorldContextObject, Pawn->GetActorLocation()) : FASZoneHudInfo();
	const UAbilitySystemComponent* AbilitySystem = Pawn ? ASMapAbilityUtils::FindAbilitySystemComponent(Pawn) : nullptr;
	const bool bInRunningZone = Info.bInZone && MapState && MapState->GetSnapshot().bMapReady
		&& MapState->GetSnapshot().bMapRunning && (!GameState || GameState->GetCurrentPhase() != EGamePhase::Ready);

	FASZoneEffectContext Context;
	Context.Phase = GameState ? GameState->GetCurrentPhase() : EGamePhase::Ready;
	TArray<FText> CountdownLines;
	if (bInRunningZone && GameState)
	{
		TArray<FASZoneEventStatus> EventStatuses;
		MapState->GetZoneEventStates(Info.ZoneId, GameState->GetServerWorldTimeSeconds(), EventStatuses);
		for (const FASZoneEventStatus& Status : EventStatuses)
		{
			if (Status.bActive)
			{
				Context.ActiveEvents.Add(Status.EventId);
			}

			const FASZoneEventSettings* Event = Effects ? Effects->FindEvent(Status.EventId) : nullptr;
			const FText Name = Event && !Event->DisplayName.IsEmpty() ? Event->DisplayName : FText::FromName(Status.EventId);
			const FText Seconds = FText::AsNumber(FMath::CeilToDouble(Status.SecondsLeft));
			CountdownLines.Add(Status.bWarning ? FText::Format(LOCTEXT("ZoneEventWarning", "{0} 접근 {1}초"), Name, Seconds)
				: FText::Format(LOCTEXT("ZoneEventActive", "{0} {1}초"), Name, Seconds));
		}
	}

	if (bInRunningZone && Effects && bEffectDefinitionValid && AbilitySystem && AbilitySystem->GetAvatarActor() == Pawn
		&& !AbilitySystem->HasAnyMatchingGameplayTags(Effects->BlockedTags))
	{
		Effects->BuildDisplayLines(Info.ZoneId, Info.DangerLevel, EASZoneEffectTarget::Players, Context, Lines);
	}

	// 구역을 벗어나도 피폭이 남아 있으면 틱 피해를 표시한다.
	if (Effects && AbilitySystem && ASMapAbilityUtils::HasIrradiatedTag(Pawn))
	{
		const float Radiation = AbilitySystem->GetNumericAttribute(UASRadiationAttributeSet::GetRadiationAttribute());
		const float Damage = Effects->Radiation.GetDamagePerTick(Radiation);
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 1;
		Format.MaximumFractionalDigits = 1;
		FASZoneEffectDisplayLine& Line = Lines.AddDefaulted_GetRef();
		Line.DataTag = ASZoneEffectTags::RadiationDamageTag;
		Line.Text = FText::Format(LOCTEXT("RadiationDamage", "피폭 체력 매초 -{0}"), FText::AsNumber(Damage, &Format));
		Line.DisplayValue = -Damage;
		Line.bBeneficial = false;
	}

	FString Signature;
	TArray<FString> TextLines;
	for (const FText& Line : CountdownLines)
	{
		const FString& Text = TextLines.Add_GetRef(Line.ToString());
		Signature.Appendf(TEXT("%d:%s!"), Text.Len(), *Text);
	}
	for (const FASZoneEffectDisplayLine& Line : Lines)
	{
		const FString& Text = TextLines.Add_GetRef(Line.Text.ToString());
		Signature.Appendf(TEXT("%d:%s%c"), Text.Len(), *Text, Line.bBeneficial ? TEXT('+') : TEXT('-'));
	}
	if (Signature == DisplayedSignature)
	{
		return;
	}
	DisplayedSignature = MoveTemp(Signature);
	DisplayedLines = MoveTemp(TextLines);
	EventLines = MoveTemp(CountdownLines);
	EffectLines = MoveTemp(Lines);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(DisplayedLines);
}

void UASZoneEffectHudWidget::Render()
{
	if (!List || !ViewModel)
	{
		return;
	}

	List->ClearChildren();
	const bool bHasLines = !ViewModel->GetDisplayedLines().IsEmpty();
	SetVisibility(bHasLines ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bHasLines)
	{
		return;
	}

	const auto AddText = [this](const FText& Text, const FLinearColor& Color)
	{
		if (RowClass)
		{
			if (UASZoneEffectHudRowWidget* Row = CreateWidget<UASZoneEffectHudRowWidget>(this, RowClass))
			{
				Row->SetLine(Text, Font, Color);
				List->AddChildToVerticalBox(Row);
				return;
			}
		}
		UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>();
		Block->SetText(Text);
		Block->SetFont(Font);
		Block->SetColorAndOpacity(FSlateColor(Color));
		List->AddChildToVerticalBox(Block);
	};
	if (!TitleText)
	{
		AddText(Title, TitleColor);
	}
	for (const FText& Line : ViewModel->GetEventLines())
	{
		AddText(Line, EventColor);
	}
	for (const FASZoneEffectDisplayLine& Line : ViewModel->GetEffectLines())
	{
		AddText(Line.Text, Line.bBeneficial ? BeneficialColor : HarmfulColor);
	}
}

#undef LOCTEXT_NAMESPACE
