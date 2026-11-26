#include "Core/UI/ViewModels/ASSkillUpgradeViewModel.h"

#include "Core/UI/ViewModels/ASSkillUpgradeCardViewModel.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Skills/Data/ASSkillData.h"
#include "Skills/Data/ASSkillUpgradeTypes.h"
#include "Skills/Upgrade/ASSkillUpgradeComponent.h"
#include "TimerManager.h"

namespace ASSkillUpgradeViewModelPrivate
{
	constexpr float BindRetryInterval = 0.2f;

	//InputTag.Skill.Q -> "Q"
	FText GetSlotLetter(const FGameplayTag& SlotTag)
	{
		FString TagString = SlotTag.ToString();
		int32 DotIndex = INDEX_NONE;
		if (TagString.FindLastChar(TEXT('.'), DotIndex))
		{
			TagString.RightChopInline(DotIndex + 1);
		}
		return FText::FromString(TagString);
	}
}

void UASSkillUpgradeViewModel::InitializeForPlayer(APlayerController* InOwningPlayer)
{
	//다시 불려도 안전하도록 이전 구독부터 정리
	Deinitialize();
	EnsureCards();

	if (!IsValid(InOwningPlayer))
	{
		return;
	}

	OwningPlayer = InOwningPlayer;
	TryBindComponent();
}

void UASSkillUpgradeViewModel::Deinitialize()
{
	if (APlayerController* PC = OwningPlayer.Get())
	{
		if (UWorld* World = PC->GetWorld())
		{
			World->GetTimerManager().ClearTimer(BindRetryTimerHandle);
		}
	}

	if (UASSkillUpgradeComponent* Component = UpgradeComponent.Get())
	{
		Component->OnChoicesChanged.RemoveDynamic(this, &ThisClass::HandleChoicesChanged);
	}

	UpgradeComponent.Reset();
	OwningPlayer.Reset();
}

void UASSkillUpgradeViewModel::BeginDestroy()
{
	Deinitialize();
	Super::BeginDestroy();
}

void UASSkillUpgradeViewModel::ChooseCard(int32 CardIndex)
{
	if (UASSkillUpgradeComponent* Component = UpgradeComponent.Get())
	{
		Component->ChooseUpgrade(CardIndex);
	}
}

void UASSkillUpgradeViewModel::TryBindComponent()
{
	APlayerController* PC = OwningPlayer.Get();
	if (!PC)
	{
		return;
	}

	//PlayerState는 클라이언트에 늦게 복제될 수 있음
	const APlayerState* PlayerState = PC->PlayerState.Get();
	UASSkillUpgradeComponent* Component = PlayerState ? PlayerState->FindComponentByClass<UASSkillUpgradeComponent>() : nullptr;
	if (!Component)
	{
		if (UWorld* World = PC->GetWorld())
		{
			World->GetTimerManager().SetTimer(BindRetryTimerHandle, this, &ThisClass::TryBindComponent,
				ASSkillUpgradeViewModelPrivate::BindRetryInterval, false);
		}
		Refresh();
		return;
	}

	UpgradeComponent = Component;
	Component->OnChoicesChanged.AddUniqueDynamic(this, &ThisClass::HandleChoicesChanged);
	Refresh();
}

void UASSkillUpgradeViewModel::HandleChoicesChanged()
{
	Refresh();
}

void UASSkillUpgradeViewModel::EnsureCards()
{
	if (Card0 && Card1 && Card2)
	{
		return;
	}

	UE_MVVM_SET_PROPERTY_VALUE(Card0, NewObject<UASSkillUpgradeCardViewModel>(this));
	UE_MVVM_SET_PROPERTY_VALUE(Card1, NewObject<UASSkillUpgradeCardViewModel>(this));
	UE_MVVM_SET_PROPERTY_VALUE(Card2, NewObject<UASSkillUpgradeCardViewModel>(this));
}

void UASSkillUpgradeViewModel::Refresh()
{
	EnsureCards();

	FASSkillUpgradeChoice Choice;
	TArray<FASSkillUpgradeRow> Rows;
	const UASSkillUpgradeComponent* Component = UpgradeComponent.Get();
	const bool bHasChoice = Component && Component->GetCurrentChoice(Choice, Rows);

	if (bHasPendingChoice != bHasChoice)
	{
		UE_MVVM_SET_PROPERTY_VALUE(bHasPendingChoice, bHasChoice);
	}

	const ESlateVisibility NewToggleVisibility = bHasChoice ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
	if (ToggleVisibility != NewToggleVisibility)
	{
		UE_MVVM_SET_PROPERTY_VALUE(ToggleVisibility, NewToggleVisibility);
	}

	//패널 자체는 클릭을 통과시키고 안의 버튼만 눌리게
	const ESlateVisibility NewPanelVisibility = bHasChoice ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
	if (PanelVisibility != NewPanelVisibility)
	{
		UE_MVVM_SET_PROPERTY_VALUE(PanelVisibility, NewPanelVisibility);
	}

	FText NewCountText;
	FText NewTitleText;
	if (bHasChoice)
	{
		NewCountText = FText::Format(NSLOCTEXT("ASSkillUpgrade", "PendingCount", "강화 가능 ({0})"),
			FText::AsNumber(Component->GetPendingChoiceCount()));

		const FText SlotLetter = ASSkillUpgradeViewModelPrivate::GetSlotLetter(Choice.SkillSlotTag);
		const FText SkillName = Choice.SkillData ? Choice.SkillData->DisplayName : FText::GetEmpty();
		NewTitleText = SkillName.IsEmpty()
			? FText::Format(NSLOCTEXT("ASSkillUpgrade", "TitleSlotOnly", "{0} 스킬 강화"), SlotLetter)
			: FText::Format(NSLOCTEXT("ASSkillUpgrade", "Title", "{0} · {1} 강화"), SlotLetter, SkillName);
	}

	if (!PendingCountText.EqualTo(NewCountText))
	{
		UE_MVVM_SET_PROPERTY_VALUE(PendingCountText, NewCountText);
	}

	if (!TitleText.EqualTo(NewTitleText))
	{
		UE_MVVM_SET_PROPERTY_VALUE(TitleText, NewTitleText);
	}

	UASSkillUpgradeCardViewModel* const Cards[] = { Card0, Card1, Card2 };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cards); ++Index)
	{
		if (bHasChoice && Rows.IsValidIndex(Index))
		{
			Cards[Index]->SetFromRow(Rows[Index]);
		}
		else
		{
			Cards[Index]->Clear();
		}
	}
}
