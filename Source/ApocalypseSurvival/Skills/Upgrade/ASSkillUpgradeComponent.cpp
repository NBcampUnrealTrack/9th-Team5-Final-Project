#include "Skills/Upgrade/ASSkillUpgradeComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Blueprint/UserWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "TimerManager.h"
#include "Characters/Player/Components/ASProgressionComponent.h"
#include "Characters/Player/Data/ASProgressionData.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Net/UnrealNetwork.h"
#include "Skills/ASSkillAbility.h"
#include "Skills/Data/ASSkillData.h"

namespace ASSkillUpgradePrivate
{
	//Add 전부 더한 뒤 Multiply 전부 곱함
	float ApplyModifiers(float BaseValue, const TArray<const FASSkillStatModifier*>& Modifiers)
	{
		float AddSum = 0.0f;
		float MulProduct = 1.0f;
		for (const FASSkillStatModifier* Modifier : Modifiers)
		{
			if (Modifier->Op == EASStatModOp::Multiply)
			{
				MulProduct *= Modifier->Value;
			}
			else
			{
				AddSum += Modifier->Value;
			}
		}
		return (BaseValue + AddSum) * MulProduct;
	}
}

UASSkillUpgradeComponent::UASSkillUpgradeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);

	//[임시] 토글 위젯 기본 경로 (MVVM 전환 시 삭제)
	TempToggleWidgetClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(
		TEXT("/Game/ApocalypseSurvival/Core/UI/SkillUpgrade/WBP_SkillUpgradeToggle.WBP_SkillUpgradeToggle_C")));
}

void UASSkillUpgradeComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	//선택지는 본인만 보면 됨, 장부는 다른 사람 UI에서도 쓸 수 있게 전체 복제
	DOREPLIFETIME_CONDITION(UASSkillUpgradeComponent, PendingChoices, COND_OwnerOnly);
	DOREPLIFETIME(UASSkillUpgradeComponent, ChosenUpgrades);
}

void UASSkillUpgradeComponent::BeginPlay()
{
	Super::BeginPlay();

	//[임시] 로컬 플레이어면 토글 UI 열기 (서버·클라이언트 공통, MVVM 전환 시 삭제)
	TryOpenTempToggleUI();

	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (UASProgressionComponent* Progression = GetProgressionComponent())
	{
		Progression->OnSkillUpgradeUnlocked.AddUniqueDynamic(this, &ThisClass::HandleSkillUpgradeUnlocked);
		SyncWithProgression();
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] %s 에 ProgressionComponent 가 없어 강화 단계를 받을 수 없음"), *GetNameSafe(GetOwner()));
	}
}

void UASSkillUpgradeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TempToggleUITimerHandle);
	}

	if (UASProgressionComponent* Progression = GetProgressionComponent())
	{
		Progression->OnSkillUpgradeUnlocked.RemoveDynamic(this, &ThisClass::HandleSkillUpgradeUnlocked);
	}

	Super::EndPlay(EndPlayReason);
}

// ---------- 선택지 만들기 (서버) ----------

void UASSkillUpgradeComponent::HandleSkillUpgradeUnlocked(int32 TierIndex, FGameplayTag SkillSlotTag, int32 ChoiceCount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || TierIndex < 0 || IsTierKnown(TierIndex))
	{
		return;
	}

	UASSkillData* SkillData = FindSkillDataForSlot(SkillSlotTag);
	if (!SkillData)
	{
		//스킬이 아직 부여되지 않았거나 SkillData 가 비어 있음. 다음 SyncWithProgression 때 다시 시도됨
		UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] 단계 %d: %s 슬롯 스킬(SkillData)을 찾지 못함"), TierIndex, *SkillSlotTag.ToString());
		return;
	}

	//고를 수 있는 후보 (행이 있고 아직 안 고른 것)
	TArray<int32> Candidates;
	for (int32 OptionIndex = 0; OptionIndex < SkillData->UpgradeOptions.Num(); ++OptionIndex)
	{
		if (FindOptionRow(SkillData, OptionIndex) && !IsOptionChosen(SkillData, OptionIndex))
		{
			Candidates.Add(OptionIndex);
		}
	}

	if (Candidates.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] 단계 %d: %s 에 고를 강화가 없음 (DA 의 UpgradeOptions 확인)"), TierIndex, *GetNameSafe(SkillData));
		return;
	}

	//섞어서 ChoiceCount 개만 남기고, 카드는 DT 순서대로 보이게 다시 정렬
	for (int32 Index = Candidates.Num() - 1; Index > 0; --Index)
	{
		Candidates.Swap(Index, FMath::RandRange(0, Index));
	}
	Candidates.SetNum(FMath::Clamp(ChoiceCount, 1, Candidates.Num()));
	Candidates.Sort();

	FASSkillUpgradeChoice& Choice = PendingChoices.AddDefaulted_GetRef();
	Choice.TierIndex = TierIndex;
	Choice.SkillSlotTag = SkillSlotTag;
	Choice.SkillData = SkillData;
	Choice.OptionIndices = MoveTemp(Candidates);

	UE_LOG(LogTemp, Log, TEXT("[SkillUpgrade] 단계 %d: %s 선택지 %d개 준비 (대기 %d)"), TierIndex, *GetNameSafe(SkillData), Choice.OptionIndices.Num(), PendingChoices.Num());

	GetOwner()->ForceNetUpdate();
	OnChoicesChanged.Broadcast();
}

void UASSkillUpgradeComponent::SyncWithProgression()
{
	const UASProgressionComponent* Progression = GetProgressionComponent();
	if (!Progression)
	{
		return;
	}

	for (int32 TierIndex = 0; TierIndex < Progression->GetUnlockedSkillUpgradeTierCount(); ++TierIndex)
	{
		FASSkillUpgradeTier Tier;
		if (Progression->GetSkillUpgradeTier(TierIndex, Tier))
		{
			HandleSkillUpgradeUnlocked(TierIndex, Tier.SkillSlotTag, Tier.ChoiceCount);
		}
	}
}

void UASSkillUpgradeComponent::DebugUnlockTier(int32 TierIndex)
{
	const UASProgressionComponent* Progression = GetProgressionComponent();
	FASSkillUpgradeTier Tier;
	if (!Progression || !Progression->GetSkillUpgradeTier(TierIndex, Tier))
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] 단계 %d 가 성장 데이터에 없음"), TierIndex);
		return;
	}
	HandleSkillUpgradeUnlocked(TierIndex, Tier.SkillSlotTag, Tier.ChoiceCount);
}

// ---------- 고르기 ----------

void UASSkillUpgradeComponent::ChooseUpgrade(int32 ChoiceIndex)
{
	if (PendingChoices.Num() == 0)
	{
		return;
	}

	//단계 번호를 같이 보내서, 연속 클릭으로 다음 단계가 잘못 골라지는 것을 막는다
	ServerChooseUpgrade(PendingChoices[0].TierIndex, ChoiceIndex);
}

void UASSkillUpgradeComponent::ServerChooseUpgrade_Implementation(int32 TierIndex, int32 ChoiceIndex)
{
	if (PendingChoices.Num() == 0)
	{
		return;
	}

	const FASSkillUpgradeChoice Current = PendingChoices[0];
	if (Current.TierIndex != TierIndex || !Current.OptionIndices.IsValidIndex(ChoiceIndex))
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] 잘못된 선택 (단계 %d / 현재 %d, 번호 %d)"), TierIndex, Current.TierIndex, ChoiceIndex);
		return;
	}

	const int32 OptionIndex = Current.OptionIndices[ChoiceIndex];
	const FASSkillUpgradeRow* Row = FindOptionRow(Current.SkillData, OptionIndex);
	if (!Row)
	{
		return;
	}

	FASChosenSkillUpgrade& Chosen = ChosenUpgrades.AddDefaulted_GetRef();
	Chosen.TierIndex = Current.TierIndex;
	Chosen.SkillSlotTag = Current.SkillSlotTag;
	Chosen.SkillData = Current.SkillData;
	Chosen.OptionIndex = OptionIndex;

	PendingChoices.RemoveAt(0);

	//동작 강화 태그 (스킬 코드·GE 조건에서 사용)
	if (Row->UpgradeTag.IsValid())
	{
		if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
		{
			ASC->AddLooseGameplayTag(Row->UpgradeTag, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[SkillUpgrade] 단계 %d: %s - %s 선택"), Current.TierIndex, *GetNameSafe(Current.SkillData), *Row->DisplayName.ToString());

	GetOwner()->ForceNetUpdate();
	OnChoicesChanged.Broadcast();
	OnUpgradeChosen.Broadcast(Current.SkillSlotTag, *Row);
}

bool UASSkillUpgradeComponent::GetCurrentChoice(FASSkillUpgradeChoice& OutChoice, TArray<FASSkillUpgradeRow>& OutRows) const
{
	OutRows.Reset();
	if (PendingChoices.Num() == 0)
	{
		return false;
	}

	OutChoice = PendingChoices[0];
	for (const int32 OptionIndex : OutChoice.OptionIndices)
	{
		const FASSkillUpgradeRow* Row = FindOptionRow(OutChoice.SkillData, OptionIndex);
		OutRows.Add(Row ? *Row : FASSkillUpgradeRow());
	}
	return true;
}

// ---------- 스킬에서 사용 ----------

bool UASSkillUpgradeComponent::HasUpgradesFor(const UASSkillData* SkillData) const
{
	return SkillData && ChosenUpgrades.ContainsByPredicate([SkillData](const FASChosenSkillUpgrade& Chosen)
	{
		return Chosen.SkillData == SkillData;
	});
}

bool UASSkillUpgradeComponent::ApplyStatModifiers(const UASSkillData* SkillData, FASSkillStatsRow& InOutStats) const
{
	TArray<const FASSkillStatModifier*> AllModifiers;
	GatherModifiers(SkillData, NAME_None, AllModifiers);
	if (AllModifiers.Num() == 0)
	{
		return false;
	}

	TSet<FName> StatNames;
	for (const FASSkillStatModifier* Modifier : AllModifiers)
	{
		StatNames.Add(Modifier->StatName);
	}

	const UScriptStruct* StatsStruct = FASSkillStatsRow::StaticStruct();
	bool bChanged = false;

	for (const FName& StatName : StatNames)
	{
		//DT 에 없는 이름은 스킬 전용 값 (GetModifiedValue 로 읽음)
		const FProperty* Property = StatsStruct->FindPropertyByName(StatName);
		if (!Property)
		{
			continue;
		}

		const TArray<const FASSkillStatModifier*> Modifiers = AllModifiers.FilterByPredicate([&StatName](const FASSkillStatModifier* Modifier)
		{
			return Modifier->StatName == StatName;
		});

		if (const FFloatProperty* FloatProperty = CastField<FFloatProperty>(Property))
		{
			float* Value = FloatProperty->ContainerPtrToValuePtr<float>(&InOutStats);
			*Value = ASSkillUpgradePrivate::ApplyModifiers(*Value, Modifiers);
			bChanged = true;
		}
		else if (const FIntProperty* IntProperty = CastField<FIntProperty>(Property))
		{
			int32* Value = IntProperty->ContainerPtrToValuePtr<int32>(&InOutStats);
			//PierceCount -1(무한 관통) 같은 특수값은 건드리지 않음
			if (*Value >= 0)
			{
				*Value = FMath::RoundToInt(ASSkillUpgradePrivate::ApplyModifiers(static_cast<float>(*Value), Modifiers));
				bChanged = true;
			}
		}
	}

	return bChanged;
}

float UASSkillUpgradeComponent::GetModifiedValue(const UASSkillData* SkillData, FName StatName, float BaseValue) const
{
	TArray<const FASSkillStatModifier*> Modifiers;
	GatherModifiers(SkillData, StatName, Modifiers);
	return Modifiers.Num() > 0 ? ASSkillUpgradePrivate::ApplyModifiers(BaseValue, Modifiers) : BaseValue;
}

bool UASSkillUpgradeComponent::HasUpgradeTag(FGameplayTag UpgradeTag) const
{
	if (!UpgradeTag.IsValid())
	{
		return false;
	}

	for (const FASChosenSkillUpgrade& Chosen : ChosenUpgrades)
	{
		const FASSkillUpgradeRow* Row = FindOptionRow(Chosen.SkillData, Chosen.OptionIndex);
		if (Row && Row->UpgradeTag.MatchesTagExact(UpgradeTag))
		{
			return true;
		}
	}
	return false;
}

void UASSkillUpgradeComponent::GatherModifiers(const UASSkillData* SkillData, FName StatName, TArray<const FASSkillStatModifier*>& OutModifiers) const
{
	if (!SkillData)
	{
		return;
	}

	for (const FASChosenSkillUpgrade& Chosen : ChosenUpgrades)
	{
		if (Chosen.SkillData != SkillData)
		{
			continue;
		}

		const FASSkillUpgradeRow* Row = FindOptionRow(Chosen.SkillData, Chosen.OptionIndex);
		if (!Row)
		{
			continue;
		}

		for (const FASSkillStatModifier& Modifier : Row->StatModifiers)
		{
			if (!Modifier.StatName.IsNone() && (StatName.IsNone() || Modifier.StatName == StatName))
			{
				OutModifiers.Add(&Modifier);
			}
		}
	}
}

// ---------- 리셋 ----------

void UASSkillUpgradeComponent::ResetForNewMatch()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		for (const FASChosenSkillUpgrade& Chosen : ChosenUpgrades)
		{
			const FASSkillUpgradeRow* Row = FindOptionRow(Chosen.SkillData, Chosen.OptionIndex);
			if (Row && Row->UpgradeTag.IsValid())
			{
				ASC->SetLooseGameplayTagCount(Row->UpgradeTag, 0, EGameplayTagReplicationState::TagAndCountToAll);
			}
		}
	}

	PendingChoices.Reset();
	ChosenUpgrades.Reset();
	GetOwner()->ForceNetUpdate();
	OnChoicesChanged.Broadcast();
}

// ---------- 도우미 ----------

bool UASSkillUpgradeComponent::IsTierKnown(int32 TierIndex) const
{
	const auto SameTier = [TierIndex](const auto& Entry) { return Entry.TierIndex == TierIndex; };
	return PendingChoices.ContainsByPredicate(SameTier) || ChosenUpgrades.ContainsByPredicate(SameTier);
}

bool UASSkillUpgradeComponent::IsOptionChosen(const UASSkillData* SkillData, int32 OptionIndex) const
{
	return ChosenUpgrades.ContainsByPredicate([SkillData, OptionIndex](const FASChosenSkillUpgrade& Chosen)
	{
		return Chosen.SkillData == SkillData && Chosen.OptionIndex == OptionIndex;
	});
}

UASSkillData* UASSkillUpgradeComponent::FindSkillDataForSlot(const FGameplayTag& SlotTag) const
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC || !SlotTag.IsValid())
	{
		return nullptr;
	}

	//ASAbilitySet 이 입력 태그를 스펙의 DynamicSpecSourceTags 에 붙여 둠
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (!Spec.GetDynamicSpecSourceTags().HasTagExact(SlotTag))
		{
			continue;
		}

		//SkillData 는 BP 기본값이라 CDO 에서 읽어도 됨
		if (const UASSkillAbility* Skill = Cast<UASSkillAbility>(Spec.Ability))
		{
			if (UASSkillData* Data = Skill->GetSkillData())
			{
				return Data;
			}
		}
	}
	return nullptr;
}

const FASSkillUpgradeRow* UASSkillUpgradeComponent::FindOptionRow(const UASSkillData* SkillData, int32 OptionIndex)
{
	if (!SkillData || !SkillData->UpgradeOptions.IsValidIndex(OptionIndex))
	{
		return nullptr;
	}

	const FDataTableRowHandle& Handle = SkillData->UpgradeOptions[OptionIndex];
	return Handle.IsNull() ? nullptr : Handle.GetRow<FASSkillUpgradeRow>(TEXT("ASSkillUpgrade"));
}

UAbilitySystemComponent* UASSkillUpgradeComponent::GetAbilitySystemComponent() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
}

UASProgressionComponent* UASSkillUpgradeComponent::GetProgressionComponent() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UASProgressionComponent>() : nullptr;
}

// ---------- [임시] 토글 UI 자동 열기 ----------
// TODO(SkillUpgrade): MVVM/정식 HUD로 옮기면 이 함수와 헤더의 TempUI 블록, BeginPlay·EndPlay·생성자의 [임시] 줄을 삭제

void UASSkillUpgradeComponent::TryOpenTempToggleUI()
{
	constexpr float RetryInterval = 0.2f;
	constexpr int32 MaxRetryCount = 50;

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || TempToggleWidgetClass.IsNull())
	{
		return;
	}

	//이 PlayerState 주인 컨트롤러가 이 화면의 플레이어인지 확인 (다른 플레이어 것은 무시)
	//GetFirstPlayerController는 리슨 서버에서 원격 클라이언트 컨트롤러를 돌려줄 수 있어서 쓰지 않음
	const APlayerState* OwnerPlayerState = Cast<APlayerState>(GetOwner());
	APlayerController* LocalPC = OwnerPlayerState ? OwnerPlayerState->GetPlayerController() : nullptr;
	if (!LocalPC || LocalPC->PlayerState != OwnerPlayerState)
	{
		//컨트롤러·PlayerState 연결이 늦을 수 있어 잠시 후 다시 확인 (다른 플레이어 것은 클라이언트에서 끝까지 비어 있음)
		if (++TempToggleUIRetryCount <= MaxRetryCount)
		{
			World->GetTimerManager().SetTimer(TempToggleUITimerHandle, this, &ThisClass::TryOpenTempToggleUI, RetryInterval, false);
		}
		return;
	}

	if (!LocalPC->IsLocalController())
	{
		return;
	}

	ULocalPlayer* LocalPlayer = LocalPC->GetLocalPlayer();
	UASUIManagerSubsystem* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	UClass* WidgetClass = TempToggleWidgetClass.LoadSynchronous();
	if (!UI || !WidgetClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] 임시 토글 UI를 열 수 없음 (UI 매니저 또는 위젯 클래스 없음: %s)"), *TempToggleWidgetClass.ToString());
		return;
	}

	//같은 이름이면 UI 매니저가 기존 것을 돌려주므로 중복 생성 없음
	UI->OpenHUD(TEXT("SkillUpgradeToggle"), WidgetClass, 10);
}

// ---------- 복제 ----------

void UASSkillUpgradeComponent::OnRep_PendingChoices()
{
	OnChoicesChanged.Broadcast();
}

void UASSkillUpgradeComponent::OnRep_ChosenUpgrades(const TArray<FASChosenSkillUpgrade>& OldChosenUpgrades)
{
	for (int32 Index = OldChosenUpgrades.Num(); Index < ChosenUpgrades.Num(); ++Index)
	{
		const FASChosenSkillUpgrade& Chosen = ChosenUpgrades[Index];
		if (const FASSkillUpgradeRow* Row = FindOptionRow(Chosen.SkillData, Chosen.OptionIndex))
		{
			OnUpgradeChosen.Broadcast(Chosen.SkillSlotTag, *Row);
		}
	}
}

// ---------- 테스트용 콘솔 명령 ----------

#if !UE_BUILD_SHIPPING
namespace ASSkillUpgradePrivate
{
	UASSkillUpgradeComponent* FindLocalComponent(const UWorld* World)
	{
		//리슨 서버에서도 이 화면의 플레이어 컨트롤러
		const APlayerController* PC = World && GEngine ? GEngine->GetFirstLocalPlayerController(World) : nullptr;
		const APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
		return PS ? PS->FindComponentByClass<UASSkillUpgradeComponent>() : nullptr;
	}

	void Print(const FString& Message)
	{
		UE_LOG(LogTemp, Log, TEXT("%s"), *Message);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 6.0f, FColor::Cyan, Message);
		}
	}

	//AS.SkillUpgrade.List : 지금 고를 카드 출력
	FAutoConsoleCommandWithWorldAndArgs ListCommand(
		TEXT("AS.SkillUpgrade.List"),
		TEXT("지금 고를 스킬 강화 선택지를 출력"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			const UASSkillUpgradeComponent* Component = FindLocalComponent(World);
			FASSkillUpgradeChoice Choice;
			TArray<FASSkillUpgradeRow> Rows;
			if (!Component || !Component->GetCurrentChoice(Choice, Rows))
			{
				Print(TEXT("[SkillUpgrade] 고를 선택지 없음"));
				return;
			}

			Print(FString::Printf(TEXT("[SkillUpgrade] 단계 %d %s (대기 %d)"), Choice.TierIndex, *Choice.SkillSlotTag.ToString(), Component->GetPendingChoiceCount()));
			for (int32 Index = 0; Index < Rows.Num(); ++Index)
			{
				Print(FString::Printf(TEXT("  [%d] %s"), Index, *Rows[Index].DisplayName.ToString()));
			}
		}));

	//AS.SkillUpgrade.Choose 번호 : 카드 고르기
	FAutoConsoleCommandWithWorldAndArgs ChooseCommand(
		TEXT("AS.SkillUpgrade.Choose"),
		TEXT("스킬 강화 선택지 고르기. 예) AS.SkillUpgrade.Choose 0"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UASSkillUpgradeComponent* Component = FindLocalComponent(World))
			{
				Component->ChooseUpgrade(Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0);
			}
		}));

	//AS.SkillUpgrade.Unlock 단계 : 레벨업 없이 강화 단계 열기 (서버·호스트 창에서만)
	FAutoConsoleCommandWithWorldAndArgs UnlockCommand(
		TEXT("AS.SkillUpgrade.Unlock"),
		TEXT("레벨업 없이 스킬 강화 단계 열기 (서버 전용). 예) AS.SkillUpgrade.Unlock 0"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UASSkillUpgradeComponent* Component = FindLocalComponent(World);
			if (!Component || !Component->GetOwner() || !Component->GetOwner()->HasAuthority())
			{
				Print(TEXT("[SkillUpgrade] 서버(호스트) 창에서만 사용 가능"));
				return;
			}
			Component->DebugUnlockTier(Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0);
		}));

	//AS.SkillUpgrade.Chosen : 고른 기록 출력
	FAutoConsoleCommandWithWorldAndArgs ChosenCommand(
		TEXT("AS.SkillUpgrade.Chosen"),
		TEXT("고른 스킬 강화 기록 출력"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			const UASSkillUpgradeComponent* Component = FindLocalComponent(World);
			if (!Component || Component->GetChosenUpgrades().Num() == 0)
			{
				Print(TEXT("[SkillUpgrade] 고른 강화 없음"));
				return;
			}

			for (const FASChosenSkillUpgrade& Chosen : Component->GetChosenUpgrades())
			{
				const FDataTableRowHandle* Handle = Chosen.SkillData && Chosen.SkillData->UpgradeOptions.IsValidIndex(Chosen.OptionIndex)
					? &Chosen.SkillData->UpgradeOptions[Chosen.OptionIndex] : nullptr;
				Print(FString::Printf(TEXT("  단계 %d %s : %s / %s"), Chosen.TierIndex, *Chosen.SkillSlotTag.ToString(),
					*GetNameSafe(Chosen.SkillData), Handle ? *Handle->RowName.ToString() : TEXT("?")));
			}
		}));
}
#endif
