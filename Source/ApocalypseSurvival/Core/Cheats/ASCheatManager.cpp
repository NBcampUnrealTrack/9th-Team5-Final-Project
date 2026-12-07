#include "Core/Cheats/ASCheatManager.h"

#include "AbilitySystemComponent.h"
#include "Core/Input/ASInputTags.h"
#include "Skills/ASSkillTags.h"
#include "Skills/Upgrade/ASSkillUpgradeComponent.h"

#include "Core/Cheats/ASDeveloperAccess.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/ARFilter.h"
#include "Core/Framework/ASPlayerState.h"
#include "Relics/ASRelicComponent.h"
#include "Relics/ASRelicTags.h"
#include "Relics/Data/ASRelicDefinition.h"
#include "UObject/Package.h"

namespace ASCheatManagerPrivate
{
	TArray<FAssetData> GetItemAssets()
	{
		FARFilter Filter;
		Filter.PackagePaths.Add(TEXT("/Game/ApocalypseSurvival/Items/Definitions"));
		// 유물 아이템(DA_Item_Relic_*)은 별도 폴더에 있다.
		Filter.PackagePaths.Add(TEXT("/Game/ApocalypseSurvival/Items/Relics/Relic_Item"));
		Filter.ClassPaths.Add(UASItemDefinition::StaticClass()->GetClassPathName());
		Filter.bRecursiveClasses = true;

		TArray<FAssetData> Assets;
		IAssetRegistry::GetChecked().GetAssets(Filter, Assets);
		return Assets;
	}

	FName GetItemCommandName(const FAssetData& Asset)
	{
		FString Name = Asset.AssetName.ToString();
		// 일반 아이템은 PDA_Item_, 유물 아이템은 DA_Item_ 접두사(예: DA_Item_Relic_ThirdHitBonus -> Relic_ThirdHitBonus).
		if (!Name.RemoveFromStart(TEXT("PDA_Item_"))) Name.RemoveFromStart(TEXT("DA_Item_"));
		return FName(*Name);
	}

	bool MatchesItemCategory(const UASItemDefinition* Definition, bool bWeapons)
	{
		return IsValid(Definition) && Definition->ItemType != EASItemType::Quest
			&& (Definition->ItemType == EASItemType::Weapon) == bWeapons;
	}

	UASItemDefinition* ResolveGrantableItem(FName Name, bool bWeapons)
	{
		if (!Name.IsNone())
		{
			// Resolve the command name against the server's registry, never a client-supplied path.
			for (const FAssetData& Asset : GetItemAssets())
			{
				if (GetItemCommandName(Asset) != Name) continue;
				UASItemDefinition* Definition = Cast<UASItemDefinition>(Asset.GetAsset());
				if (MatchesItemCategory(Definition, bWeapons)) return Definition;
			}
		}
		return nullptr;
	}

	FString GetSupportedItemNames(bool bWeapons)
	{
		TArray<FString> Names;
		for (const FASCheatItem& Item : UASCheatManager::GetGrantableItems(bWeapons))
		{
			Names.Add(Item.Name.ToString());
		}
		return FString::Join(Names, TEXT(", "));
	}

	void Report(AASPlayerController* PlayerController, const FString& Message)
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %s"), *GetNameSafe(PlayerController), *Message);
		PlayerController->ClientMessage(Message);
	}
}

TArray<FASCheatItem> UASCheatManager::GetGrantableItems(bool bWeapons)
{
	TArray<FASCheatItem> Items;
	using namespace ASCheatManagerPrivate;
	for (const FAssetData& Asset : GetItemAssets())
	{
		const UASItemDefinition* Definition = Cast<UASItemDefinition>(Asset.GetAsset());
		if (!MatchesItemCategory(Definition, bWeapons)) continue;

		const FName Name = GetItemCommandName(Asset);
		Items.Add({Name, Definition->DisplayName.IsEmpty() ? FText::FromName(Name) : Definition->DisplayName});
	}
	Items.Sort([](const FASCheatItem& A, const FASCheatItem& B) { return A.Name.LexicalLess(B.Name); });
	return Items;
}

void UASCheatManager::DebugGiveRandomModule(int32 Quantity)
{
	APlayerController* Player = Cast<APlayerController>(GetOuter());
	FString Message;
	GiveRandomModulesToPlayer(Player, Quantity, Message);
	UE_LOG(LogTemp, Log, TEXT("[DebugGiveRandomModule] %s"), *Message);
	if (Player) Player->ClientMessage(TEXT("[DebugGiveRandomModule] ") + Message);
}

bool UASCheatManager::GiveRandomModulesToPlayer(APlayerController* PlayerController, int32 Quantity, FString& OutMessage)
{
	OutMessage.Reset();
	if (!ASDeveloperAccess::CanUseGameplayCommands(PlayerController)) return false;
	if (!IsValid(PlayerController) || !PlayerController->IsLocalController())
	{
		OutMessage = TEXT("본인 로컬 플레이어의 모듈 목록에만 지급할 수 있습니다.");
		return false;
	}
	if (Quantity < 1 || Quantity > 100)
	{
		OutMessage = TEXT("사용법: DebugGiveRandomModule [1~100]. 수량을 생략하면 1개 지급합니다.");
		return false;
	}
	UASModuleCollectionSubsystem* Collection = UASModuleCollectionSubsystem::Get(PlayerController);
	if (!Collection || !Collection->IsProfileLoaded())
	{
		OutMessage = TEXT("모듈 프로필이 준비되지 않아 지급하지 않았습니다.");
		return false;
	}
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	const UDataTable* Table = Settings->ModuleBalanceTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FASModuleBalanceRow::StaticStruct())
	{
		OutMessage = TEXT("모듈 데이터 테이블 설정을 확인해 주세요.");
		return false;
	}
	FRandomStream Random(FMath::Rand());
	TArray<FName> Candidates;
	for (FName Id : Table->GetRowNames())
	{
		FASModuleInstanceData Probe;
		FString Error;
		if (Settings->GenerateInstanceFromConfiguredWeights(Id, Random, Probe, Error)) Candidates.Add(Id);
	}
	if (Candidates.IsEmpty())
	{
		OutMessage = TEXT("지급 가능한 모듈이 없습니다. 모듈 정의와 옵션 가중치 설정을 확인해 주세요.");
		return false;
	}
	Candidates.Sort(FNameLexicalLess());
	TArray<FString> Names;
	for (int32 Index = 0; Index < Quantity; ++Index)
	{
		const FName Id = Candidates[Random.RandRange(0, Candidates.Num() - 1)];
		FASModuleInstanceData Reward;
		FString Error;
		if (!Settings->GenerateInstanceFromConfiguredWeights(Id, Random, Reward, Error)
			|| !Collection->GrantModuleInstance(Reward, Error))
		{
			OutMessage = FString::Printf(TEXT("%d/%d개 지급 후 중단: %s"), Index, Quantity, *Error);
			return false;
		}
		const FASModuleBalanceRow* Row = Settings->FindModule(Id, Error);
		Names.Add(Row ? Row->DisplayName.ToString() : Id.ToString());
	}
	OutMessage = FString::Printf(TEXT("랜덤 모듈 %d개 지급 및 저장 완료: %s. 로비에서 U를 눌러 장착하세요."),
		Quantity, *FString::Join(Names, TEXT(", ")));
	return true;
}

void UASCheatManager::DebugGiveItem(FName ItemName, int32 Quantity)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugGiveItem(ItemName, Quantity);
	}
}

void UASCheatManager::GiveItemToPlayer(AASPlayerController* PlayerController, FName ItemName, int32 Quantity)
{
	using namespace ASCheatManagerPrivate;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()
		|| !ASDeveloperAccess::CanUseGameplayCommands(PlayerController)) return;

	UASItemDefinition* Definition = ResolveGrantableItem(ItemName, false);
	if (!Definition)
	{
		Report(PlayerController, FString::Printf(TEXT("[DebugGiveItem] Usage: DebugGiveItem <Name> <Quantity>. Items: %s"),
			*GetSupportedItemNames(false)));
		return;
	}
	if (Quantity <= 0)
	{
		Report(PlayerController, TEXT("[DebugGiveItem] Quantity must be greater than zero. Nothing was granted."));
		return;
	}
	UASInventoryComponent* Inventory = PlayerController->GetInventoryComponent();
	if (!IsValid(Inventory))
	{
		Report(PlayerController, TEXT("[DebugGiveItem] Inventory is not ready. Nothing was granted."));
		return;
	}
	// AddItem also fills existing stacks when every inventory slot is occupied.
	const int32 Added = Inventory->AddItem(Definition, Quantity);
	Report(PlayerController, FString::Printf(TEXT("[DebugGiveItem] Granted %s x%d (requested %d)."),
		*ItemName.ToString(), Added, Quantity));
}

void UASCheatManager::DebugGod()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugGod();
	}
}

void UASCheatManager::DebugAddExp(int32 Amount)
{
	if (AASPlayerCharacter* Character = Cast<AASPlayerCharacter>(GetPlayerController()->GetPawn()))
	{
		Character->DebugAddExp(Amount);
	}
}

void UASCheatManager::DebugKillSelf()
{
	if (AASPlayerCharacter* Character = Cast<AASPlayerCharacter>(GetPlayerController()->GetPawn()))
	{
		Character->DebugKillSelf();
	}
}

void UASCheatManager::DebugSkipPhase()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugSkipPhase();
	}
}

void UASCheatManager::DebugKillBoss()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugKillBoss();
	}
}

void UASCheatManager::DebugNoDamage()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugNoDamage();
	}
}

void UASCheatManager::DebugBossPattern(FName Pattern, FName BossActorName)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugBossPattern(Pattern, BossActorName);
	}
}

void UASCheatManager::HandleBossPatternCommand(AASPlayerController* PlayerController, FName Pattern, FName BossActorName)
{
	using ASCheatManagerPrivate::Report;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()
		|| !ASDeveloperAccess::CanUseGameplayCommands(PlayerController)) return;

	AASMonsterCharacter* Boss = nullptr;
	double ClosestDistanceSq = TNumericLimits<double>::Max();
	const FVector PlayerLocation = PlayerController->GetFocalLocation();
	for (TActorIterator<AASMonsterCharacter> It(PlayerController->GetWorld()); It; ++It)
	{
		AASMonsterCharacter* Monster = *It;
		const UASMonsterDefinition* Definition = Monster->GetMonsterDefinition();
		if (!Definition || !Definition->PatternSet || !Definition->PatternSet->IsA<UASBossSpiderPatternSet>()
			|| !Monster->IsMonsterInitialized() || Monster->IsDead()
			|| (!BossActorName.IsNone() && Monster->GetFName() != BossActorName))
		{
			continue;
		}

		const double DistanceSq = FVector::DistSquared(PlayerLocation, Monster->GetActorLocation());
		if (DistanceSq < ClosestDistanceSq)
		{
			Boss = Monster;
			ClosestDistanceSq = DistanceSq;
		}
	}
	UASMonsterCombatComponent* Combat = Boss ? Boss->GetCombatComponent() : nullptr;
	if (!Combat)
	{
		Report(PlayerController, TEXT("[DebugBossPattern] 대상 거미 보스를 찾지 못했습니다."));
		return;
	}

	if (Pattern == FName(TEXT("Reset")))
	{
		Combat->SetDebugLockedPatternId(FGameplayTag());
		Report(PlayerController, FString::Printf(TEXT("[DebugBossPattern] %s 일반 패턴 선택 복구"), *Boss->GetName()));
		return;
	}

	const TArray<FGameplayTag> PatternIds = Combat->GetDebugAvailablePatternIds();
	if (Pattern.IsNone() || Pattern == FName(TEXT("List")))
	{
		const FGameplayTag LockedPattern = Combat->GetDebugLockedPatternId();
		Report(PlayerController, FString::Printf(TEXT("[DebugBossPattern] %s | 현재 패턴: %s"), *Boss->GetName(),
			LockedPattern.IsValid() ? *LockedPattern.ToString() : TEXT("Auto")));
		Report(PlayerController, TEXT("[DebugBossPattern] DebugBossPattern <PatternId|Reset> [BossActorName]"));
		for (const FGameplayTag Id : PatternIds)
		{
			Report(PlayerController, FString::Printf(TEXT("  %s"), *Id.ToString()));
		}
		return;
	}

	const FGameplayTag PatternId = FGameplayTag::RequestGameplayTag(Pattern, false);
	if (!PatternIds.Contains(PatternId))
	{
		Report(PlayerController, TEXT("[DebugBossPattern] 패턴을 찾지 못했습니다. DebugBossPattern List에서 전체 PatternId를 확인하세요."));
		return;
	}
	Combat->SetDebugLockedPatternId(PatternId);
	Report(PlayerController, FString::Printf(TEXT("[DebugBossPattern] %s 패턴 고정: %s"),
		*Boss->GetName(), *PatternId.ToString()));
}

void UASCheatManager::DebugDayNightTimer(FName Mode)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugDayNightTimer(Mode);
	}
}

void UASCheatManager::HandleDayNightTimerCommand(AASPlayerController* PlayerController, FName Mode)
{
	using ASCheatManagerPrivate::Report;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()
		|| !ASDeveloperAccess::CanUseGameplayCommands(PlayerController)) return;

	const bool bPause = Mode == FName(TEXT("Pause"));
	if (!bPause && Mode != FName(TEXT("Resume")))
	{
		Report(PlayerController, TEXT("[DebugDayNightTimer] DebugDayNightTimer <Pause|Resume>"));
		return;
	}

	AASGameMode* GameMode = PlayerController->GetWorld()->GetAuthGameMode<AASGameMode>();
	if (!GameMode || !GameMode->SetDebugDayNightTimerPaused(bPause))
	{
		Report(PlayerController, TEXT("[DebugDayNightTimer] 현재 매치에서 낮·밤 타이머를 변경할 수 없습니다."));
		return;
	}
	Report(PlayerController, bPause ? TEXT("[DebugDayNightTimer] 낮·밤 자동 전환 타이머 정지")
		: TEXT("[DebugDayNightTimer] 낮·밤 자동 전환 타이머 재개"));
}

void UASCheatManager::DebugGiveWeapon(FName WeaponName)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugGiveWeapon(WeaponName);
	}
}

void UASCheatManager::GiveWeaponToPlayer(AASPlayerController* PlayerController, FName WeaponName)
{
	using namespace ASCheatManagerPrivate;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()
		|| !ASDeveloperAccess::CanUseGameplayCommands(PlayerController))
	{
		return;
	}

	UASItemDefinition* Definition = ResolveGrantableItem(WeaponName, true);
	if (!Definition)
	{
		Report(PlayerController, FString::Printf(TEXT("[DebugGiveWeapon] Usage: DebugGiveWeapon <Name>. Weapons: %s"),
			*GetSupportedItemNames(true)));
		return;
	}

	UASInventoryComponent* Inventory = PlayerController->GetInventoryComponent();
	if (!IsValid(Inventory))
	{
		Report(PlayerController, TEXT("[DebugGiveWeapon] Inventory is not ready. Nothing was granted."));
		return;
	}

	const int32 SlotLimit = Inventory->GetMaxSlots() > 0
		? Inventory->GetMaxSlots() : UASInventoryComponent::PlayerSlotCount;
	if (Inventory->GetUsedSlotCount() >= SlotLimit)
	{
		Report(PlayerController, TEXT("[DebugGiveWeapon] Inventory is full. Nothing was granted."));
		return;
	}

	if (Inventory->AddItem(Definition, 1) != 1)
	{
		Report(PlayerController, TEXT("[DebugGiveWeapon] Could not add the weapon. Nothing was granted."));
		return;
	}

	Report(PlayerController, FString::Printf(TEXT("[DebugGiveWeapon] Granted %s x1."),
		*WeaponName.ToString()));
}

// ─────────────────────────────────────────────────────────────
// 유물 디버그 명령
// ─────────────────────────────────────────────────────────────

namespace ASCheatManagerRelicPrivate
{
	const FName AllRelicIds[] =
	{
		ASRelicIds::LowManaSkillDamage, ASRelicIds::ThirdHitBonus, ASRelicIds::DodgeRestoreMana,
		ASRelicIds::ContinuousMoveDamage, ASRelicIds::MultiKillBuff, ASRelicIds::NoKillBonusDamage,
		ASRelicIds::TakeDamageAoE, ASRelicIds::FarDistanceDamage, ASRelicIds::CloseDistanceDamage,
		ASRelicIds::RandomStatOnKill
	};

	bool IsKnownRelicId(const FName RelicId)
	{
		for (const FName& Id : AllRelicIds)
		{
			if (Id == RelicId) return true;
		}
		return false;
	}

	FString JoinRelicIds()
	{
		TArray<FString> Names;
		for (const FName& Id : AllRelicIds) Names.Add(Id.ToString());
		return FString::Join(Names, TEXT(", "));
	}

	/** 프로젝트의 UASRelicDefinition 에셋 중 RelicId 가 같은 것을 찾는다. 없으면 임시 정의를 만든다. */
	UASRelicDefinition* FindOrCreateRelicDefinition(const FName RelicId, bool& bOutTemporary)
	{
		bOutTemporary = false;
		TArray<FAssetData> Assets;
		IAssetRegistry::GetChecked().GetAssetsByClass(UASRelicDefinition::StaticClass()->GetClassPathName(), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			UASRelicDefinition* Definition = Cast<UASRelicDefinition>(Asset.GetAsset());
			if (Definition && Definition->RelicId == RelicId)
			{
				return Definition;
			}
		}

		// DA 가 아직 없어도 C++ 로직은 시험할 수 있게 임시 정의를 만든다 (서버 전용, UI 에는 안 보일 수 있음).
		// 장착 중에는 RelicComponent 의 UPROPERTY 가 참조하므로 GC 되지 않는다.
		bOutTemporary = true;
		const FString TempName = TEXT("TempRelic_") + RelicId.ToString();
		if (UASRelicDefinition* Existing = FindObject<UASRelicDefinition>(GetTransientPackage(), *TempName))
		{
			return Existing;
		}
		UASRelicDefinition* Temp = NewObject<UASRelicDefinition>(GetTransientPackage(), FName(*TempName));
		Temp->RelicId = RelicId;
		Temp->DisplayName = FText::FromName(RelicId);
		return Temp;
	}
}

void UASCheatManager::DebugRelicEquip(FName RelicId)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Equip"), RelicId, 0);
	}
}

void UASCheatManager::DebugRelicUnequip(FName RelicId)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Unequip"), RelicId, 0);
	}
}

void UASCheatManager::DebugRelicSlots(int32 SlotCount)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Slots"), NAME_None, SlotCount);
	}
}

void UASCheatManager::DebugRelicList()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("List"), NAME_None, 0);
	}
}

void UASCheatManager::DebugRelicStatus()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Status"), NAME_None, 0);
	}
}

void UASCheatManager::HandleRelicCommand(AASPlayerController* PlayerController, FName Action, FName RelicId, int32 Value)
{
	using namespace ASCheatManagerPrivate;
	using namespace ASCheatManagerRelicPrivate;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()
		|| !ASDeveloperAccess::CanUseGameplayCommands(PlayerController))
	{
		return;
	}

	AASPlayerState* PlayerState = PlayerController->GetPlayerState<AASPlayerState>();
	UASRelicComponent* Relics = PlayerState ? PlayerState->GetRelicComponent() : nullptr;
	if (!Relics)
	{
		Report(PlayerController, TEXT("[Relic] PlayerState 또는 RelicComponent 가 없습니다."));
		return;
	}

	auto EquipOne = [PlayerController, Relics](const FName Id)
	{
		bool bTemporary = false;
		UASRelicDefinition* Definition = FindOrCreateRelicDefinition(Id, bTemporary);
		FString Error;
		if (Relics->EquipRelic(Definition, Error))
		{
			Report(PlayerController, FString::Printf(TEXT("[Relic] 장착: %s%s"), *Id.ToString(),
				bTemporary ? TEXT(" (DA 없음 - 임시 정의 사용)") : TEXT("")));
		}
		else
		{
			Report(PlayerController, FString::Printf(TEXT("[Relic] 장착 실패 %s: %s"), *Id.ToString(), *Error));
		}
	};

	if (Action == FName(TEXT("Equip")))
	{
		if (RelicId == FName(TEXT("All")))
		{
			Relics->SetDebugIgnoreSlotLimit(true);
			for (const FName& Id : AllRelicIds)
			{
				if (!Relics->HasRelic(Id)) EquipOne(Id);
			}
			return;
		}
		if (!IsKnownRelicId(RelicId))
		{
			Report(PlayerController, FString::Printf(TEXT("[Relic] 사용법: DebugRelicEquip <RelicId|All>. RelicId: %s"), *JoinRelicIds()));
			return;
		}
		EquipOne(RelicId);
	}
	else if (Action == FName(TEXT("Unequip")))
	{
		if (RelicId == FName(TEXT("All")))
		{
			for (const FName& Id : AllRelicIds)
			{
				Relics->UnequipRelic(Id);
			}
			Relics->SetDebugIgnoreSlotLimit(false);
			Report(PlayerController, TEXT("[Relic] 모든 유물을 해제했습니다."));
			return;
		}
		Report(PlayerController, Relics->UnequipRelic(RelicId)
			? FString::Printf(TEXT("[Relic] 해제: %s"), *RelicId.ToString())
			: FString::Printf(TEXT("[Relic] 해제 실패: %s 는 장착되어 있지 않습니다. 사용법: DebugRelicUnequip <RelicId|All>"), *RelicId.ToString()));
	}
	else if (Action == FName(TEXT("Slots")))
	{
		Report(PlayerController, Relics->SetSlotCount(Value)
			? FString::Printf(TEXT("[Relic] 슬롯 수: %d"), Relics->GetSlotCount())
			: FString::Printf(TEXT("[Relic] 슬롯 변경 실패 (허용 %d~%d, 장착 수보다 작게 줄일 수 없음)"),
				UASRelicComponent::DefaultSlotCount, UASRelicComponent::MaximumSlotCount));
	}
	else if (Action == FName(TEXT("List")))
	{
		TArray<FString> Lines;
		for (const FName& Id : AllRelicIds)
		{
			Lines.Add(FString::Printf(TEXT("%s%s"), *Id.ToString(), Relics->HasRelic(Id) ? TEXT(" [장착]") : TEXT("")));
		}
		Report(PlayerController, FString::Printf(TEXT("[Relic] 슬롯 %d | %s"), Relics->GetSlotCount(), *FString::Join(Lines, TEXT(", "))));
	}
	else if (Action == FName(TEXT("Status")))
	{
		Report(PlayerController, TEXT("[Relic] ") + Relics->GetDebugStatusString());
	}
}

void UASCheatManager::DebugSkillUpgradeUnlock(int32 TierIndex)
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugSkill(TEXT("UpgradeUnlock"), TierIndex);
	}
}

void UASCheatManager::DebugSkillUpgradeUnlockSlot(FName Slot)
{
	AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter());
	if (!PlayerController)
	{
		return;
	}

	//슬롯 번호 0~3 = Q/W/E/R (서버에서 입력 태그로 바꿈)
	static const TCHAR* SlotNames[] = { TEXT("Q"), TEXT("W"), TEXT("E"), TEXT("R") };
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(SlotNames)); ++Index)
	{
		if (Slot.ToString().Equals(SlotNames[Index], ESearchCase::IgnoreCase))
		{
			PlayerController->ServerDebugSkill(TEXT("UpgradeUnlockSlot"), Index);
			return;
		}
	}
	PlayerController->ClientMessage(TEXT("[DebugSkillUpgradeUnlockSlot] 사용법: DebugSkillUpgradeUnlockSlot <Q|W|E|R>"));
}

void UASCheatManager::DebugSkillUpgradeUnlockAll()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugSkill(TEXT("UpgradeUnlockAll"), 0);
	}
}

void UASCheatManager::DebugSkillNoCost()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugSkill(TEXT("NoCost"), 0);
	}
}

void UASCheatManager::DebugSkillNoCooldown()
{
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugSkill(TEXT("NoCooldown"), 0);
	}
}

void UASCheatManager::HandleSkillCommand(AASPlayerController* PlayerController, FName Action, int32 Value)
{
	using namespace ASCheatManagerPrivate;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()
		|| !ASDeveloperAccess::CanUseGameplayCommands(PlayerController))
	{
		return;
	}

	AASPlayerState* PlayerState = PlayerController->GetPlayerState<AASPlayerState>();
	if (!PlayerState)
	{
		Report(PlayerController, TEXT("[DebugSkill] PlayerState 가 없습니다."));
		return;
	}

	if (Action == FName(TEXT("UpgradeUnlock")))
	{
		UASSkillUpgradeComponent* Upgrades = PlayerState->FindComponentByClass<UASSkillUpgradeComponent>();
		if (!Upgrades)
		{
			Report(PlayerController, TEXT("[DebugSkillUpgradeUnlock] SkillUpgradeComponent 가 없습니다."));
			return;
		}

		FString Message;
		Upgrades->DebugUnlockTier(Value, Message);
		Report(PlayerController, Message);
		return;
	}

	if (Action == FName(TEXT("UpgradeUnlockSlot")) || Action == FName(TEXT("UpgradeUnlockAll")))
	{
		UASSkillUpgradeComponent* Upgrades = PlayerState->FindComponentByClass<UASSkillUpgradeComponent>();
		if (!Upgrades)
		{
			Report(PlayerController, TEXT("[DebugSkillUpgradeUnlock] SkillUpgradeComponent 가 없습니다."));
			return;
		}

		FString Message;
		if (Action == FName(TEXT("UpgradeUnlockAll")))
		{
			Upgrades->DebugUnlockAllTiers(Message);
		}
		else
		{
			const FGameplayTag SlotTags[] = { ASGameplayTags::InputTag_Skill_Q, ASGameplayTags::InputTag_Skill_W,
				ASGameplayTags::InputTag_Skill_E, ASGameplayTags::InputTag_Skill_R };
			if (Value < 0 || Value >= static_cast<int32>(UE_ARRAY_COUNT(SlotTags)))
			{
				return;
			}
			Upgrades->DebugUnlockTier(INDEX_NONE, Message, SlotTags[Value]);
		}
		Report(PlayerController, Message);
		return;
	}

	UAbilitySystemComponent* ASC = PlayerState->GetAbilitySystemComponent();
	if (!ASC)
	{
		Report(PlayerController, TEXT("[DebugSkill] AbilitySystemComponent 가 없습니다."));
		return;
	}

	const bool bNoCost = Action == FName(TEXT("NoCost"));
	if (!bNoCost && Action != FName(TEXT("NoCooldown")))
	{
		return;
	}

	//서버에서 붙이고 TagOnly로 클라이언트에도 복제 -> 클라이언트 예측(코스트·쿨타임 확인)도 같게 통과
	const FGameplayTag& CheatTag = bNoCost ? ASGameplayTags::Cheat_Skill_NoCost : ASGameplayTags::Cheat_Skill_NoCooldown;
	const bool bEnable = !ASC->HasMatchingGameplayTag(CheatTag);
	ASC->SetLooseGameplayTagCount(CheatTag, bEnable ? 1 : 0, EGameplayTagReplicationState::TagOnly);

	if (bEnable && !bNoCost)
	{
		//켜는 순간 이미 돌고 있는 스킬 쿨타임도 지움 (Cooldown.Skill.* 를 붙인 GE)
		const FGameplayTag CooldownRoot = FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Skill"), false);
		if (CooldownRoot.IsValid())
		{
			ASC->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(CooldownRoot));
		}
	}

	Report(PlayerController, FString::Printf(TEXT("[%s] %s"),
		bNoCost ? TEXT("DebugSkillNoCost") : TEXT("DebugSkillNoCooldown"), bEnable ? TEXT("ON") : TEXT("OFF")));
}
