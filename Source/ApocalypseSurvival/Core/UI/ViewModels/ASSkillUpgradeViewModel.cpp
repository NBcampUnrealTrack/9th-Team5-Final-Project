#include "Core/UI/ViewModels/ASSkillUpgradeViewModel.h"

#include "Core/UI/ViewModels/ASSkillUpgradeCardViewModel.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Skills/Data/ASSkillData.h"
#include "Skills/Data/ASSkillUpgradeTypes.h"
#include "Skills/Upgrade/ASSkillUpgradeComponent.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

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

	//소수점 자리를 정해 숫자를 글자로 (쉼표 없음)
	FText FormatNumber(double Value, int32 MinFractionalDigits, int32 MaxFractionalDigits)
	{
		FNumberFormattingOptions Options;
		Options.UseGrouping = false;
		Options.MinimumFractionalDigits = MinFractionalDigits;
		Options.MaximumFractionalDigits = MaxFractionalDigits;
		return FText::AsNumber(Value, &Options);
	}

	//FASSkillStatsRow 칸 하나를 이름으로 읽기 (없는 칸이면 false)
	bool ReadStat(const FASSkillStatsRow& Stats, FName StatName, double& OutValue)
	{
		const FProperty* Property = FASSkillStatsRow::StaticStruct()->FindPropertyByName(StatName);
		if (const FFloatProperty* FloatProperty = CastField<FFloatProperty>(Property))
		{
			OutValue = FloatProperty->GetPropertyValue_InContainer(&Stats);
			return true;
		}
		if (const FIntProperty* IntProperty = CastField<FIntProperty>(Property))
		{
			OutValue = IntProperty->GetPropertyValue_InContainer(&Stats);
			return true;
		}
		return false;
	}

	//칸마다 표시 이름·단위·소수점 자리
	struct FStatDisplay
	{
		FText Label;
		FText Unit;
		int32 MinFractionalDigits = 0;
		int32 MaxFractionalDigits = 1;
		//0이면 GE 값을 쓰는 칸 (쿨타임·코스트). UI가 원래 값을 몰라서 변화량만 보여 줌
		bool bZeroUsesEffect = false;
	};

	FStatDisplay GetStatDisplay(FName StatName)
	{
		const FText Seconds = NSLOCTEXT("ASSkillUpgrade", "UnitSeconds", "초");
		FStatDisplay Display;
		Display.Label = FText::FromName(StatName);

		const auto Set = [&Display](const FText& Label, const FText& Unit, int32 MinDigits, int32 MaxDigits, bool bZeroUsesEffect = false)
		{
			Display.Label = Label;
			Display.Unit = Unit;
			Display.MinFractionalDigits = MinDigits;
			Display.MaxFractionalDigits = MaxDigits;
			Display.bZeroUsesEffect = bZeroUsesEffect;
		};

		//시간은 소수점 첫째 자리까지 고정 (8.0초)
		if (StatName == TEXT("Cooldown")) Set(NSLOCTEXT("ASSkillUpgrade", "StatCooldown", "쿨타임"), Seconds, 1, 1, true);
		else if (StatName == TEXT("ManaCost")) Set(NSLOCTEXT("ASSkillUpgrade", "StatManaCost", "마나 소모량"), FText::GetEmpty(), 0, 1, true);
		else if (StatName == TEXT("StaminaCost")) Set(NSLOCTEXT("ASSkillUpgrade", "StatStaminaCost", "스태미나 소모량"), FText::GetEmpty(), 0, 1, true);
		else if (StatName == TEXT("Duration")) Set(NSLOCTEXT("ASSkillUpgrade", "StatDuration", "지속시간"), Seconds, 1, 1);
		else if (StatName == TEXT("TickInterval")) Set(NSLOCTEXT("ASSkillUpgrade", "StatTickInterval", "타격 간격"), Seconds, 1, 1);
		else if (StatName == TEXT("DashDuration")) Set(NSLOCTEXT("ASSkillUpgrade", "StatDashDuration", "돌진 시간"), Seconds, 1, 1);
		else if (StatName == TEXT("BuffDuration")) Set(NSLOCTEXT("ASSkillUpgrade", "StatBuffDuration", "버프 지속시간"), Seconds, 1, 1);
		else if (StatName == TEXT("MaxCastRange") || StatName == TEXT("MaxRange")) Set(NSLOCTEXT("ASSkillUpgrade", "StatRange", "사거리"), FText::GetEmpty(), 0, 0);
		else if (StatName == TEXT("MeleeRadius") || StatName == TEXT("AreaRadius")) Set(NSLOCTEXT("ASSkillUpgrade", "StatRadius", "범위"), FText::GetEmpty(), 0, 0);
		else if (StatName == TEXT("Angle")) Set(NSLOCTEXT("ASSkillUpgrade", "StatAngle", "각도"), NSLOCTEXT("ASSkillUpgrade", "UnitDegree", "°"), 0, 0);
		else if (StatName == TEXT("ForwardOffset")) Set(NSLOCTEXT("ASSkillUpgrade", "StatForwardOffset", "전방 거리"), FText::GetEmpty(), 0, 0);
		else if (StatName == TEXT("Speed")) Set(NSLOCTEXT("ASSkillUpgrade", "StatSpeed", "투사체 속도"), FText::GetEmpty(), 0, 0);
		else if (StatName == TEXT("PierceCount")) Set(NSLOCTEXT("ASSkillUpgrade", "StatPierce", "관통"), FText::GetEmpty(), 0, 0);
		else if (StatName == TEXT("DashDistance")) Set(NSLOCTEXT("ASSkillUpgrade", "StatDashDistance", "돌진 거리"), FText::GetEmpty(), 0, 0);
		else if (StatName == TEXT("DashHitRadius")) Set(NSLOCTEXT("ASSkillUpgrade", "StatDashHitRadius", "돌진 판정 범위"), FText::GetEmpty(), 0, 0);
		return Display;
	}

	FText FormatStatValue(FName StatName, double Value, const FStatDisplay& Display)
	{
		if (StatName == TEXT("PierceCount") && Value < 0.0)
		{
			return NSLOCTEXT("ASSkillUpgrade", "PierceInfinite", "무한");
		}
		return FText::Format(NSLOCTEXT("ASSkillUpgrade", "StatValue", "{0}{1}"),
			FormatNumber(Value, Display.MinFractionalDigits, Display.MaxFractionalDigits), Display.Unit);
	}

	//지금 공격력·모듈 보너스 (못 찾으면 bValid false -> 실제 값 없이 공식만 표시)
	struct FDamageContext
	{
		bool bValid = false;
		float AttackPower = 0.0f;
		float BaseDamageBonus = 0.0f;
	};

	//"50 + 추가 공격력의 15%(30)" - 괄호 안은 지금 공격력으로 계산한 추가 데미지
	//기본 데미지에는 모듈 보너스가 곱해진 실제 값을 보여 줌 (CalculateDamage 와 같은 식)
	FText FormatDamage(const FASSkillStatsRow& Stats, const FDamageContext& Context)
	{
		const FText Percent = FormatNumber(Stats.AttackPowerScale * 100.0, 0, 1);
		if (!Context.bValid)
		{
			return FText::Format(NSLOCTEXT("ASSkillUpgrade", "DamageFormula", "{0} + 추가 공격력의 {1}%"),
				FormatNumber(Stats.BaseDamage, 0, 1), Percent);
		}

		const double BaseDamage = Stats.BaseDamage * (1.0 + Context.BaseDamageBonus);
		const double BonusDamage = Context.AttackPower * Stats.AttackPowerScale;
		return FText::Format(NSLOCTEXT("ASSkillUpgrade", "DamageFormulaValue", "{0} + 추가 공격력의 {1}%({2})"),
			FormatNumber(BaseDamage, 0, 1), Percent, FormatNumber(BonusDamage, 0, 1));
	}

	FText WithSign(double Value, const FText& Number)
	{
		return FText::Format(NSLOCTEXT("ASSkillUpgrade", "SignedValue", "{0}{1}"),
			FText::FromString(Value >= 0.0 ? TEXT("+") : TEXT("-")), Number);
	}

	//원래 값을 모르는 칸 (0 = GE 값 사용): 이 카드의 변화량만 "쿨타임 -20%"
	FText FormatDelta(FName StatName, const FASSkillUpgradeRow& Row, const FStatDisplay& Display)
	{
		double AddSum = 0.0;
		double MulProduct = 1.0;
		for (const FASSkillStatModifier& Modifier : Row.StatModifiers)
		{
			if (Modifier.StatName != StatName)
			{
				continue;
			}
			if (Modifier.Op == EASStatModOp::Multiply)
			{
				MulProduct *= Modifier.Value;
			}
			else
			{
				AddSum += Modifier.Value;
			}
		}

		TArray<FText> Parts;
		if (!FMath::IsNearlyZero(AddSum))
		{
			Parts.Add(FText::Format(NSLOCTEXT("ASSkillUpgrade", "DeltaAdd", "{0}{1}"),
				WithSign(AddSum, FormatNumber(FMath::Abs(AddSum), Display.MinFractionalDigits, Display.MaxFractionalDigits)), Display.Unit));
		}
		if (!FMath::IsNearlyEqual(MulProduct, 1.0))
		{
			const double Percent = (MulProduct - 1.0) * 100.0;
			Parts.Add(FText::Format(NSLOCTEXT("ASSkillUpgrade", "DeltaPercent", "{0}%"),
				WithSign(Percent, FormatNumber(FMath::Abs(Percent), 0, 1))));
		}
		if (Parts.IsEmpty())
		{
			return FText::GetEmpty();
		}
		return FText::Format(NSLOCTEXT("ASSkillUpgrade", "DeltaLine", "{0} {1}"), Display.Label, FText::Join(FText::FromString(TEXT(" ")), Parts));
	}

	/*
	 * 카드 한 장의 강화 전후 수치
	 * 데미지:  "50 + 추가 공격력의 15%(30)\n→ 50 + 추가 공격력의 35%(70)"
	 * 그 외:   "쿨타임 8.0초 → 6.4초"
	 * DT에 없는 스킬 전용 값과 태그(동작) 강화는 표시하지 않음
	 */
	FText BuildStatText(const UASSkillUpgradeComponent* Component, const UASSkillData* SkillData, const FGameplayTag& SlotTag,
		const FASSkillUpgradeRow& Row)
	{
		FASSkillStatsRow Before;
		FASSkillStatsRow After;
		if (!Component || !Component->PreviewStatModifiers(SkillData, Row, Before, After))
		{
			return FText::GetEmpty();
		}

		TArray<FName> StatNames;
		for (const FASSkillStatModifier& Modifier : Row.StatModifiers)
		{
			if (!Modifier.StatName.IsNone())
			{
				StatNames.AddUnique(Modifier.StatName);
			}
		}

		FDamageContext DamageContext;
		DamageContext.bValid = Component->GetDamageContext(SlotTag, DamageContext.AttackPower, DamageContext.BaseDamageBonus);

		const FText Arrow = NSLOCTEXT("ASSkillUpgrade", "StatArrow", "{0} → {1}");
		TArray<FText> Lines;
		bool bDamageShown = false;
		for (const FName StatName : StatNames)
		{
			if (StatName == TEXT("BaseDamage") || StatName == TEXT("AttackPowerScale"))
			{
				if (!bDamageShown)
				{
					bDamageShown = true;
					Lines.Add(FText::Format(NSLOCTEXT("ASSkillUpgrade", "DamageArrow", "{0}\n→ {1}"), FormatDamage(Before, DamageContext), FormatDamage(After, DamageContext)));
				}
				continue;
			}

			double BeforeValue = 0.0;
			double AfterValue = 0.0;
			if (!ReadStat(Before, StatName, BeforeValue) || !ReadStat(After, StatName, AfterValue))
			{
				continue;
			}

			const FStatDisplay Display = GetStatDisplay(StatName);
			if (Display.bZeroUsesEffect && FMath::IsNearlyZero(BeforeValue))
			{
				const FText Delta = FormatDelta(StatName, Row, Display);
				if (!Delta.IsEmpty())
				{
					Lines.Add(Delta);
				}
				continue;
			}

			if (FMath::IsNearlyEqual(BeforeValue, AfterValue))
			{
				continue;
			}

			Lines.Add(FText::Format(NSLOCTEXT("ASSkillUpgrade", "StatLine", "{0} {1}"), Display.Label,
				FText::Format(Arrow, FormatStatValue(StatName, BeforeValue, Display), FormatStatValue(StatName, AfterValue, Display))));
		}

		return FText::Join(FText::FromString(TEXT("\n")), Lines);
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
	FText NewSlotKeyText;
	FText NewSkillNameText;
	UTexture2D* NewSkillIcon = nullptr;
	if (bHasChoice)
	{
		NewSlotKeyText = ASSkillUpgradeViewModelPrivate::GetSlotLetter(Choice.SkillSlotTag);
		NewSkillNameText = Choice.SkillData ? Choice.SkillData->DisplayName : FText::GetEmpty();
		NewSkillIcon = Choice.SkillData ? Choice.SkillData->Icon.Get() : nullptr;

		NewCountText = FText::Format(NSLOCTEXT("ASSkillUpgrade", "PendingCount", "{0} 강화 가능 ({1})"),
			NewSlotKeyText, FText::AsNumber(Component->GetPendingChoiceCount()));

		NewTitleText = NewSkillNameText.IsEmpty()
			? FText::Format(NSLOCTEXT("ASSkillUpgrade", "TitleSlotOnly", "{0} 스킬 강화"), NewSlotKeyText)
			: FText::Format(NSLOCTEXT("ASSkillUpgrade", "Title", "{0} · {1} 강화"), NewSlotKeyText, NewSkillNameText);
	}

	if (!SlotKeyText.EqualTo(NewSlotKeyText))
	{
		UE_MVVM_SET_PROPERTY_VALUE(SlotKeyText, NewSlotKeyText);
	}

	if (!SkillNameText.EqualTo(NewSkillNameText))
	{
		UE_MVVM_SET_PROPERTY_VALUE(SkillNameText, NewSkillNameText);
	}

	if (SkillIcon != NewSkillIcon)
	{
		UE_MVVM_SET_PROPERTY_VALUE(SkillIcon, NewSkillIcon);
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
			Cards[Index]->SetFromRow(Rows[Index],
				ASSkillUpgradeViewModelPrivate::BuildStatText(Component, Choice.SkillData, Choice.SkillSlotTag, Rows[Index]));
		}
		else
		{
			Cards[Index]->Clear();
		}
	}
}
