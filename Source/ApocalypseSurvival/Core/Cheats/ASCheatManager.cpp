#include "Core/Cheats/ASCheatManager.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Core/Framework/ASPlayerState.h"
#include "Relics/ASRelicComponent.h"
#include "Relics/ASRelicTags.h"
#include "Relics/Data/ASRelicDefinition.h"
#include "UObject/Package.h"

#if !UE_BUILD_SHIPPING
namespace ASCheatManagerPrivate
{
	struct FWeaponEntry
	{
		const TCHAR* Name;
		const TCHAR* AssetPath;
	};

	// 서버가 허용한 무기만 지급한다. 클라이언트가 임의 자산 경로를 지정할 수 없다.
	const FWeaponEntry Weapons[] =
	{
		{TEXT("Dagger"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Dagger.PDA_Item_Dagger")},
		{TEXT("Axe"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Axe.PDA_Item_Axe")},
		{TEXT("LongSword"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_LongSword.PDA_Item_LongSword")},
		{TEXT("Scythe"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Scythe.PDA_Item_Scythe")},
		{TEXT("Pistol"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Pistol.PDA_Item_Pistol")},
		{TEXT("Shotgun"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Shotgun.PDA_Item_Shotgun")},
		{TEXT("AssaultRifle"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_AssaultRifle.PDA_Item_AssaultRifle")},
		{TEXT("SniperRifle"), TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_SniperRifle.PDA_Item_SniperRifle")}
	};

	void Report(AASPlayerController* PlayerController, const FString& Message)
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %s"), *GetNameSafe(PlayerController), *Message);
		PlayerController->ClientMessage(Message);
	}
}
#endif

void UASCheatManager::DebugGiveRandomModule(int32 Quantity)
{
#if !UE_BUILD_SHIPPING
	APlayerController* Player = Cast<APlayerController>(GetOuter());
	FString Message;
	GiveRandomModulesToPlayer(Player, Quantity, Message);
	UE_LOG(LogTemp, Log, TEXT("[DebugGiveRandomModule] %s"), *Message);
	if (Player) Player->ClientMessage(TEXT("[DebugGiveRandomModule] ") + Message);
#endif
}

bool UASCheatManager::GiveRandomModulesToPlayer(APlayerController* PlayerController, int32 Quantity, FString& OutMessage)
{
	OutMessage.Reset();
#if !UE_BUILD_SHIPPING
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
#else
	OutMessage = TEXT("Shipping 빌드에서는 사용할 수 없습니다.");
	return false;
#endif
}

void UASCheatManager::DebugGiveItem(FName ItemName, int32 Quantity)
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugGiveItem(ItemName, Quantity);
	}
#endif
}

void UASCheatManager::GiveItemToPlayer(AASPlayerController* PlayerController, FName ItemName, int32 Quantity)
{
#if !UE_BUILD_SHIPPING
	using namespace ASCheatManagerPrivate;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()) return;

	// Resolve only known definition names, never an arbitrary client-supplied asset path.
	static const FName ItemNames[] = {
		TEXT("Medkit"), TEXT("ManaPotion"), TEXT("Grenade"), TEXT("Ammo"), TEXT("Barricade"),
		TEXT("Cloth"), TEXT("Gunpowder"), TEXT("Herbs"), TEXT("Polymer"), TEXT("ScrapMetal"), TEXT("WeaponParts")
	};
	FName SelectedName = NAME_None;
	TArray<FString> SupportedNames;
	for (const FName Name : ItemNames)
	{
		SupportedNames.Add(Name.ToString());
		if (Name == ItemName) SelectedName = Name;
	}
	if (SelectedName.IsNone())
	{
		Report(PlayerController, FString::Printf(TEXT("[DebugGiveItem] Usage: DebugGiveItem <Name> <Quantity>. Items: %s"),
			*FString::Join(SupportedNames, TEXT(", "))));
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
	const FString AssetPath = FString::Printf(TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_%s.PDA_Item_%s"),
		*SelectedName.ToString(), *SelectedName.ToString());
	UASItemDefinition* Definition = LoadObject<UASItemDefinition>(nullptr, *AssetPath);
	if (!IsValid(Definition) || Definition->ItemType == EASItemType::Weapon)
	{
		Report(PlayerController, TEXT("[DebugGiveItem] Could not load the item. Nothing was granted."));
		return;
	}
	// AddItem also fills existing stacks when every inventory slot is occupied.
	const int32 Added = Inventory->AddItem(Definition, Quantity);
	Report(PlayerController, FString::Printf(TEXT("[DebugGiveItem] Granted %s x%d (requested %d)."),
		*SelectedName.ToString(), Added, Quantity));
#endif
}

void UASCheatManager::DebugGod()
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugGod();
	}
#endif
}

void UASCheatManager::DebugNoDamage()
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugNoDamage();
	}
#endif
}

void UASCheatManager::DebugBossPattern(FName Pattern, FName BossActorName)
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugBossPattern(Pattern, BossActorName);
	}
#endif
}

void UASCheatManager::HandleBossPatternCommand(AASPlayerController* PlayerController, FName Pattern, FName BossActorName)
{
#if !UE_BUILD_SHIPPING
	using ASCheatManagerPrivate::Report;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()) return;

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
#endif
}

void UASCheatManager::DebugDayNightTimer(FName Mode)
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugDayNightTimer(Mode);
	}
#endif
}

void UASCheatManager::HandleDayNightTimerCommand(AASPlayerController* PlayerController, FName Mode)
{
#if !UE_BUILD_SHIPPING
	using ASCheatManagerPrivate::Report;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority()) return;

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
#endif
}

void UASCheatManager::DebugGiveWeapon(FName WeaponName)
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugGiveWeapon(WeaponName);
	}
#endif
}

void UASCheatManager::GiveWeaponToPlayer(AASPlayerController* PlayerController, FName WeaponName)
{
#if !UE_BUILD_SHIPPING
	using namespace ASCheatManagerPrivate;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority())
	{
		return;
	}

	const FWeaponEntry* SelectedWeapon = nullptr;
	TArray<FString> WeaponNames;
	for (const FWeaponEntry& Weapon : Weapons)
	{
		WeaponNames.Add(Weapon.Name);
		if (WeaponName == FName(Weapon.Name))
		{
			SelectedWeapon = &Weapon;
		}
	}
	if (!SelectedWeapon)
	{
		Report(PlayerController, FString::Printf(TEXT("[DebugGiveWeapon] Usage: DebugGiveWeapon <Name>. Weapons: %s"),
			*FString::Join(WeaponNames, TEXT(", "))));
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

	UASItemDefinition* Definition = LoadObject<UASItemDefinition>(nullptr, SelectedWeapon->AssetPath);
	if (!IsValid(Definition) || Definition->ItemType != EASItemType::Weapon)
	{
		Report(PlayerController, FString::Printf(TEXT("[DebugGiveWeapon] Could not load weapon '%s'. Nothing was granted."),
			SelectedWeapon->Name));
		return;
	}

	if (Inventory->AddItem(Definition, 1) != 1)
	{
		Report(PlayerController, TEXT("[DebugGiveWeapon] Could not add the weapon. Nothing was granted."));
		return;
	}

	Report(PlayerController, FString::Printf(TEXT("[DebugGiveWeapon] Granted %s x1."), SelectedWeapon->Name));
#endif
}

// ─────────────────────────────────────────────────────────────
// 유물 디버그 명령
// ─────────────────────────────────────────────────────────────

#if !UE_BUILD_SHIPPING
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
#endif

void UASCheatManager::DebugRelicEquip(FName RelicId)
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Equip"), RelicId, 0);
	}
#endif
}

void UASCheatManager::DebugRelicUnequip(FName RelicId)
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Unequip"), RelicId, 0);
	}
#endif
}

void UASCheatManager::DebugRelicSlots(int32 SlotCount)
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Slots"), NAME_None, SlotCount);
	}
#endif
}

void UASCheatManager::DebugRelicList()
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("List"), NAME_None, 0);
	}
#endif
}

void UASCheatManager::DebugRelicStatus()
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetOuter()))
	{
		PlayerController->ServerDebugRelic(TEXT("Status"), NAME_None, 0);
	}
#endif
}

void UASCheatManager::HandleRelicCommand(AASPlayerController* PlayerController, FName Action, FName RelicId, int32 Value)
{
#if !UE_BUILD_SHIPPING
	using namespace ASCheatManagerPrivate;
	using namespace ASCheatManagerRelicPrivate;
	if (!IsValid(PlayerController) || !PlayerController->HasAuthority())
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
#endif
}
