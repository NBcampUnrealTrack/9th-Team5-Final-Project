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
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogASZoneEffectHud, Log, All);

#define LOCTEXT_NAMESPACE "ASZoneEffectHud"

namespace ASZoneEffectHudWidgetPrivate
{
	// 구역 효과 컴포넌트의 갱신 주기(0.25초)보다 조금 짧게 다시 계산한다.
	constexpr float RefreshInterval = 0.2f;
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
		UBorder* Panel = WidgetTree->ConstructWidget<UBorder>();
		Panel->SetBrush(FSlateColorBrush(BackgroundColor));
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

void UASZoneEffectHudWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UWorld* World = GetWorld();
	if (List && !IsDesignTime() && World && World->IsGameWorld())
	{
		Refresh();
		// 효과가 없어 접혀 있는 동안에도 새 효과를 감지한다.
		World->GetTimerManager().SetTimer(RefreshTimer, this, &UASZoneEffectHudWidget::Refresh,
			ASZoneEffectHudWidgetPrivate::RefreshInterval, true);
	}
}

void UASZoneEffectHudWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefreshTimer);
	}
	Super::NativeDestruct();
}

void UASZoneEffectHudWidget::Refresh()
{
	if (!List)
	{
		return;
	}

	// 서버의 UASZoneEffectComponent::UpdateEffects와 같은 조건에서만 효과를 보여 준다.
	TArray<FASZoneEffectDisplayLine> Lines;
	const UWorld* World = GetWorld();
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UASMapDefinition* MapDefinition = MapState ? MapState->GetMapDefinition() : nullptr;
	const UASZoneEffectDefinition* Effects = MapDefinition ? MapDefinition->ZoneEffectDefinition.Get() : nullptr;
	if (ValidatedEffectDefinition.Get() != Effects)
	{
		ValidatedEffectDefinition = Effects;
		TArray<FString> Errors;
		bEffectDefinitionValid = Effects && Effects->ValidateDefinition(Errors);
	}
	const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
	const APawn* Pawn = UASMapFunctionLibrary::GetLocalViewPawn(this);
	const FASZoneHudInfo Info = Pawn ? UASMapFunctionLibrary::GetZoneHudInfoAtLocation(this, Pawn->GetActorLocation()) : FASZoneHudInfo();
	const UAbilitySystemComponent* AbilitySystem = Pawn ? ASMapAbilityUtils::FindAbilitySystemComponent(Pawn) : nullptr;
	const bool bInRunningZone = Info.bInZone && MapState && MapState->GetSnapshot().bMapReady
		&& MapState->GetSnapshot().bMapRunning && (!GameState || GameState->GetCurrentPhase() != EGamePhase::Ready);

	FASZoneEffectContext Context;
	Context.Phase = GameState ? GameState->GetCurrentPhase() : EGamePhase::Ready;
	FText SandstormLine;
	if (bInRunningZone && GameState)
	{
		bool bWarning = false;
		double SecondsLeft = 0.0;
		if (MapState->GetSandstormState(Info.ZoneId, GameState->GetServerWorldTimeSeconds(),
			bWarning, Context.bSandstorm, SecondsLeft))
		{
			const FText Seconds = FText::AsNumber(FMath::CeilToDouble(SecondsLeft));
			SandstormLine = bWarning ? FText::Format(LOCTEXT("SandstormWarning", "모래폭풍 접근 {0}초"), Seconds)
				: FText::Format(LOCTEXT("SandstormActive", "모래폭풍 {0}초"), Seconds);
		}
	}

	if (bInRunningZone && Effects && bEffectDefinitionValid && AbilitySystem && AbilitySystem->GetAvatarActor() == Pawn
		&& !AbilitySystem->HasAnyMatchingGameplayTags(Effects->BlockedTags))
	{
		Effects->BuildDisplayLines(Info.ZoneId, Info.DangerLevel, EASZoneEffectTarget::Players, Context, Lines);
	}

	FString Signature;
	TArray<FString> TextLines;
	if (!SandstormLine.IsEmpty())
	{
		const FString& Text = TextLines.Add_GetRef(SandstormLine.ToString());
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
	List->ClearChildren();
	SetVisibility(DisplayedLines.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (DisplayedLines.IsEmpty())
	{
		return;
	}

	const auto AddText = [this](const FText& Text, const FLinearColor& Color)
	{
		UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>();
		Block->SetText(Text);
		Block->SetFont(Font);
		Block->SetColorAndOpacity(FSlateColor(Color));
		List->AddChildToVerticalBox(Block);
	};
	AddText(Title, TitleColor);
	if (!SandstormLine.IsEmpty())
	{
		AddText(SandstormLine, FLinearColor::Yellow);
	}
	for (const FASZoneEffectDisplayLine& Line : Lines)
	{
		AddText(Line.Text, Line.bBeneficial ? BeneficialColor : HarmfulColor);
	}
}

#undef LOCTEXT_NAMESPACE
