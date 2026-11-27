#include "Core/Encyclopedia/ASEncyclopediaViewModel.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterStatDefinition.h"
#include "Core/Encyclopedia/ASEncyclopediaDiscoverySubsystem.h"
#include "Core/Encyclopedia/ASEncyclopediaMonsterCatalog.h"
#include "Core/Rewards/ASRunRewardSettings.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Items/Data/ASItemDefinition.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Quests/Data/ASQuestCatalog.h"
#include "Quests/Data/ASQuestDefinition.h"
#include "Quests/Data/ASQuestSettings.h"
#include "Relics/ASRelicTags.h"
#include "Relics/Data/ASRelicDefinition.h"

#define LOCTEXT_NAMESPACE "ASEncyclopedia"

namespace
{
template <typename Definition, typename Visitor>
void VisitDefinitions(TArray<FName> Paths, Visitor&& Visit)
{
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FARFilter Filter;
	Filter.PackagePaths = MoveTemp(Paths);
	Filter.ClassPaths.Add(Definition::StaticClass()->GetClassPathName());
	Filter.bRecursivePaths = true;
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	Assets.Sort([](const FAssetData& A, const FAssetData& B) { return A.PackageName.LexicalLess(B.PackageName); });
	for (const FAssetData& Asset : Assets)
	{
		if (const auto* Data = Cast<Definition>(Asset.GetAsset())) Visit(*Data);
	}
}

FText NameOrId(const FText& Name, FName Id)
{
	return Name.IsEmpty() ? FText::FromName(Id) : Name;
}

int32 ItemGroup(EASItemType Type)
{
	switch (Type)
	{
	case EASItemType::Bag: return 1;
	case EASItemType::Weapon: return 2;
	case EASItemType::Consumable: return 3;
	case EASItemType::CraftingMaterial: return 4;
	case EASItemType::Ammo: return 5;
	case EASItemType::Quest: return 6;
	default: return 0;
	}
}

FText ItemRarity(EASLootRarity Rarity)
{
	switch (Rarity)
	{
	case EASLootRarity::Uncommon: return LOCTEXT("Uncommon", "고급");
	case EASLootRarity::Rare: return LOCTEXT("Rare", "희귀");
	case EASLootRarity::Epic: return LOCTEXT("Epic", "영웅");
	case EASLootRarity::Legendary: return LOCTEXT("Legendary", "전설");
	default: return FText::GetEmpty();
	}
}

int32 RelicGroup(FName Id)
{
	using namespace ASRelicIds;
	if (Id == DodgeRestoreMana) return 2;
	if (Id == TakeDamageAoE) return 3;
	if (Id == RandomStatOnKill) return 4;
	if (Id == LowManaSkillDamage || Id == ThirdHitBonus || Id == ContinuousMoveDamage || Id == MultiKillBuff
		|| Id == NoKillBonusDamage || Id == FarDistanceDamage || Id == CloseDistanceDamage) return 1;
	return 5;
}

FText UnlockQuestName(FName QuestId)
{
	const auto* Catalog = GetDefault<UASQuestSettings>()->Catalog.LoadSynchronous();
	if (Catalog)
	{
		for (const UASQuestDefinition* Quest : Catalog->Quests)
			if (Quest && Quest->QuestId == QuestId && !Quest->DisplayName.IsEmpty()) return Quest->DisplayName;
	}
	return FText::FromName(QuestId);
}
}

void UASEncyclopediaViewModel::Initialize(APlayerController* Player)
{
	Collection = UASModuleCollectionSubsystem::Get(Player);
	if (Collection.IsValid())
		Collection->OnCollectionChanged.AddUniqueDynamic(this, &ThisClass::RefreshModules);
	const ULocalPlayer* Local = Player ? Player->GetLocalPlayer() : nullptr;
	Discoveries = Local ? Local->GetSubsystem<UASEncyclopediaDiscoverySubsystem>() : nullptr;
	if (Discoveries.IsValid())
		Discoveries->OnDiscoveriesChanged.AddUObject(this, &ThisClass::RefreshDiscoveries);
	LoadActiveTab();
}

void UASEncyclopediaViewModel::Shutdown()
{
	if (Collection.IsValid()) Collection->OnCollectionChanged.RemoveDynamic(this, &ThisClass::RefreshModules);
	if (Discoveries.IsValid()) Discoveries->OnDiscoveriesChanged.RemoveAll(this);
}

void UASEncyclopediaViewModel::SelectTab(EASEncyclopediaTab Tab)
{
	if (ActiveTab == Tab) return;
	ActiveTab = Tab;
	FilterIndex = 0;
	SelectedEntry = {};
	LoadActiveTab();
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ActiveTab);
}

void UASEncyclopediaViewModel::SelectFilter(int32 OptionIndex)
{
	if (FilterIndex == OptionIndex || !FilterOptions.IsValidIndex(OptionIndex)) return;
	FilterIndex = OptionIndex;
	ApplyFilter();
}

void UASEncyclopediaViewModel::SelectEntry(FName Id)
{
	const FASEncyclopediaEntry* Entry = VisibleEntries.FindByPredicate([Id](const FASEncyclopediaEntry& Candidate)
		{ return Candidate.Id == Id; });
	if (!Entry || SelectedEntry.Id == Id) return;
	SelectedEntry = *Entry;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SelectedEntry);
}

void UASEncyclopediaViewModel::LoadActiveTab()
{
	Entries.Reset();
	FilterOptions = {LOCTEXT("All", "전체")};
	switch (ActiveTab)
	{
	case EASEncyclopediaTab::Items: LoadItems(); break;
	case EASEncyclopediaTab::Modules: LoadModules(); break;
	case EASEncyclopediaTab::Relics: LoadRelics(); break;
	case EASEncyclopediaTab::Monsters: LoadMonsters(); break;
	}
	Entries.StableSort([](const FASEncyclopediaEntry& A, const FASEncyclopediaEntry& B)
	{
		if (A.Group != B.Group) return A.Group < B.Group;
		if (A.bLocked != B.bLocked) return !A.bLocked;
		const int32 Order = A.Name.CompareTo(B.Name);
		return Order != 0 ? Order < 0 : A.Id.LexicalLess(B.Id);
	});
	ApplyFilter();
}

void UASEncyclopediaViewModel::ApplyFilter()
{
	VisibleEntries = Entries.FilterByPredicate([this](const FASEncyclopediaEntry& Entry)
		{ return FilterIndex == 0 || Entry.Group == FilterIndex; });
	const FASEncyclopediaEntry* Selection = VisibleEntries.FindByPredicate([this](const FASEncyclopediaEntry& Entry)
		{ return Entry.Id == SelectedEntry.Id; });
	SelectedEntry = Selection ? *Selection : FASEncyclopediaEntry();
	EmptyMessage = ActiveTab == EASEncyclopediaTab::Monsters && Entries.IsEmpty()
		? LOCTEXT("NoEncounters", "아직 조우한 몬스터가 없습니다.")
		: LOCTEXT("NoEntries", "이 분류에 표시할 항목이 없습니다.");
	CountText = FText::Format(LOCTEXT("EntryCount", "{0}개"), FText::AsNumber(VisibleEntries.Num()));
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(VisibleEntries);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SelectedEntry);
}

void UASEncyclopediaViewModel::LoadItems()
{
	FilterOptions.Append({LOCTEXT("Bag", "가방"), LOCTEXT("Weapon", "무기"), LOCTEXT("Consumable", "소모품"),
		LOCTEXT("Material", "재료"), LOCTEXT("Ammo", "탄약"), LOCTEXT("QuestItem", "퀘스트 아이템")});
	TSet<FName> Seen;
	VisitDefinitions<UASItemDefinition>({TEXT("/Game/ApocalypseSurvival/Items/Definitions"),
		TEXT("/Game/ApocalypseSurvival/Quests/Items")}, [&](const UASItemDefinition& Data)
	{
		if (Data.ItemId.IsNone() || Seen.Contains(Data.ItemId)) return;
		Seen.Add(Data.ItemId);
		auto& Entry = Entries.AddDefaulted_GetRef();
		Entry.Id = Data.ItemId;
		Entry.Name = NameOrId(Data.DisplayName, Entry.Id);
		Entry.Group = ItemGroup(Data.ItemType);
		Entry.Category = FilterOptions[Entry.Group];
		Entry.Status = ItemRarity(Data.Rarity);
		Entry.Rarity = Data.Rarity;
		Entry.Description = Data.Description;
		Entry.Icon = Data.Icon;
	});
}

void UASEncyclopediaViewModel::LoadModules()
{
	FilterOptions.Append({LOCTEXT("Attack", "공격"), LOCTEXT("Skill", "스킬"),
		LOCTEXT("Survival", "생존"), LOCTEXT("Utility", "지원")});
	const auto* Settings = GetDefault<UASModuleSettings>();
	const auto* Rewards = GetDefault<UASRunRewardSettings>();
	const UDataTable* Table = Settings->ModuleBalanceTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FASModuleBalanceRow::StaticStruct()) return;

	int32 MaxTier = 1;
	if (const auto* Profile = Collection.Get())
	{
		for (const FASQuestSaveRecord& Quest : Profile->GetSavedQuestProgress().Quests)
		{
			if (Quest.Status != EASQuestStatus::RewardClaimed) continue;
			for (int32 Tier = MaxTier + 1; Tier <= 4; ++Tier)
				if (Quest.QuestId == UASRunRewardSettings::GetModuleTierUnlockQuest(Tier)) MaxTier = Tier;
		}
	}

	for (const FName Id : Table->GetRowNames())
	{
		if (Settings->ResolveModuleId(Id) != Id) continue;
		FString LookupError;
		const auto* Data = Settings->FindModule(Id, LookupError);
		if (!Data) continue;
		const bool bStoryLocked = Data->PerformanceTier > MaxTier;
		const bool bPersonalLocked = Rewards->bUnlockedModulesOnly
			&& (!Collection.IsValid() || !Collection->IsModuleUnlocked(Id));
		auto& Entry = Entries.AddDefaulted_GetRef();
		Entry.Id = Id;
		Entry.Name = NameOrId(Data->DisplayName, Id);
		Entry.Group = FMath::Clamp(static_cast<int32>(Data->Category) + 1, 1, FilterOptions.Num() - 1);
		Entry.Category = FilterOptions[Entry.Group];
		Entry.Description = Data->Description;
		Entry.Icon = Data->Icon;
		Entry.bLocked = bStoryLocked || bPersonalLocked;
		Entry.Status = Entry.bLocked ? LOCTEXT("Locked", "미해금") : LOCTEXT("Unlocked", "해금");
		if (bStoryLocked)
			Entry.UnlockCondition = FText::Format(LOCTEXT("ClaimQuestReward", "메인 퀘스트 ‘{0}’의 보상을 받으세요."),
				UnlockQuestName(UASRunRewardSettings::GetModuleTierUnlockQuest(Data->PerformanceTier)));
		if (bPersonalLocked)
		{
			const FText Personal = LOCTEXT("PersonalUnlock", "개인 프로필에서 이 모듈을 해금해야 합니다.");
			Entry.UnlockCondition = bStoryLocked
				? FText::Format(LOCTEXT("CombinedUnlockConditions", "{0}\n{1}"), Entry.UnlockCondition, Personal)
				: Personal;
		}
	}
}

void UASEncyclopediaViewModel::LoadRelics()
{
	FilterOptions.Append({LOCTEXT("DamageRelic", "피해 강화"), LOCTEXT("RecoveryRelic", "자원 회복"),
		LOCTEXT("CounterRelic", "반격"), LOCTEXT("StatRelic", "능력치 강화"), LOCTEXT("OtherRelic", "기타")});
	TSet<FName> Seen;
	VisitDefinitions<UASRelicDefinition>({TEXT("/Game/ApocalypseSurvival/Items/Relics/Definitions")},
		[&](const UASRelicDefinition& Data)
	{
		if (Data.RelicId.IsNone() || Seen.Contains(Data.RelicId)) return;
		Seen.Add(Data.RelicId);
		auto& Entry = Entries.AddDefaulted_GetRef();
		Entry.Id = Data.RelicId;
		Entry.Name = NameOrId(Data.DisplayName, Entry.Id);
		Entry.Group = RelicGroup(Entry.Id);
		Entry.Category = FilterOptions[Entry.Group];
		Entry.Description = Data.Description;
		Entry.Icon = Data.Icon;
	});
}

void UASEncyclopediaViewModel::LoadMonsters()
{
	FilterOptions.Append({LOCTEXT("Normal", "일반"), LOCTEXT("Elite", "정예"), LOCTEXT("Boss", "보스")});
	if (!Discoveries.IsValid()) return;

	const auto* Catalog = GetDefault<UASEncyclopediaSettings>()->MonsterCatalog.LoadSynchronous();
	TSet<FName> Seen;
	for (const FSoftObjectPath& Path : Discoveries->GetEncounteredMonsters())
	{
		const UObject* Asset = Path.TryLoad();
		const auto* Data = Cast<UASMonsterDefinition>(Asset);
		const auto* MassData = Cast<UASMonsterStatDefinition>(Asset);
		if (!Data && !MassData) continue;
		const FName Id(*Asset->GetPathName());
		if (Seen.Contains(Id)) continue;
		Seen.Add(Id);
		auto& Entry = Entries.AddDefaulted_GetRef();
		Entry.Id = Id;
		Entry.Name = FText::FromName(Asset->GetFName());
		Entry.Group = Data ? FMath::Clamp(static_cast<int32>(Data->RunRewardTier) + 1, 1, FilterOptions.Num() - 1) : 1;
		Entry.Category = FilterOptions[Entry.Group];
		if (Data)
		{
			Entry.Name = NameOrId(Data->DisplayName, Asset->GetFName());
			Entry.Description = Data->EncyclopediaDescription.IsEmpty()
				? FText::Format(LOCTEXT("MonsterExperience", "처치 경험치  {0}"), FText::AsNumber(Data->ExperienceReward))
				: Data->EncyclopediaDescription;
			Entry.Icon = Data->EncyclopediaIcon;
			if (Entry.Icon.IsNull() && Catalog)
				Entry.Icon = Catalog->ActorPortraits.FindRef(TSoftObjectPtr<UASMonsterDefinition>(FSoftObjectPath(Data)));
		}
		else if (const auto* Presentation = Catalog ? Catalog->FindPresentation(FSoftObjectPath(Asset)) : nullptr)
		{
			Entry.Name = NameOrId(Presentation->DisplayName, Asset->GetFName());
			Entry.Description = Presentation->Description;
			Entry.Icon = Presentation->Icon;
		}
	}
}

void UASEncyclopediaViewModel::RefreshDiscoveries()
{
	if (ActiveTab == EASEncyclopediaTab::Monsters) LoadActiveTab();
}

void UASEncyclopediaViewModel::RefreshModules()
{
	if (ActiveTab == EASEncyclopediaTab::Modules) LoadActiveTab();
}

#undef LOCTEXT_NAMESPACE
