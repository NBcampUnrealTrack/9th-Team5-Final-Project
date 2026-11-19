#include "Modules/UI/ViewModels/ASModuleMenuViewModel.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "Modules/ASModuleComponent.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Engine/LocalPlayer.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "AbilitySystemGlobals.h"

namespace
{
bool SameModuleType(const FASModuleInstanceData& Left,const FASModuleInstanceData& Right)
{
 if(Left.IsEmpty() || Right.IsEmpty())return false;
 const auto* Settings=GetDefault<UASModuleSettings>();
 FString Reason;
 const auto* A=Settings->FindModule(Left.ModuleId,Reason);
 const auto* B=Settings->FindModule(Right.ModuleId,Reason);
 return A && B && A->GetCoreEffectIdentity()==B->GetCoreEffectIdentity();
}
}
void UASModuleMenuViewModel::Initialize(APlayerController* Player)
{
 Shutdown(); OwnerController=Player;
 InputSettings = Player && Player->GetLocalPlayer() ? Player->GetLocalPlayer()->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
 if (InputSettings.IsValid()) InputSettings->OnKeyMappingsChanged.AddUObject(this, &ThisClass::Refresh);
 ObserveSources(); Refresh();
}
UWorld* UASModuleMenuViewModel::GetWorld() const { return OwnerController.IsValid()?OwnerController->GetWorld():nullptr; }
void UASModuleMenuViewModel::Shutdown()
{
 if (InputSettings.IsValid()) InputSettings->OnKeyMappingsChanged.RemoveAll(this);
 InputSettings.Reset();
 if (Collection.IsValid()) Collection->OnCollectionChanged.RemoveDynamic(this,&ThisClass::Refresh);
 if (Modules.IsValid()) Modules->OnLoadoutChanged.RemoveDynamic(this,&ThisClass::Refresh);
 if (Lobby.IsValid()) Lobby->OnLobbyStateChanged.RemoveDynamic(this,&ThisClass::Refresh);
 if (Profile.IsValid()) Profile->OnProfileChanged.RemoveDynamic(this,&ThisClass::Refresh);
 Collection.Reset(); Modules.Reset(); Lobby.Reset(); Profile.Reset(); OwnerController.Reset();
}
void UASModuleMenuViewModel::Refresh()
{
 bCurrentEditable=UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer());
 CachedEquipped=GetDisplayedLoadout();
 auto Available=bCurrentEditable && Collection.IsValid()?Collection->GetOwnedModules():CachedEquipped;
 Available.RemoveAll([](const auto& Item){return Item.IsEmpty();});
 const bool bListChanged=Available!=CachedAvailable;
 CachedAvailable=MoveTemp(Available);
 if (!CachedAvailable.ContainsByPredicate([this](const auto& Item){return Item.InstanceId==SelectedModuleId;}))
  SelectedModuleId=CachedAvailable.IsEmpty()?FGuid():CachedAvailable[0].InstanceId;
 SelectedSlot=FMath::Clamp(SelectedSlot,0,GetDefault<UASModuleSettings>()->GetSlotCount()-1);
 if (bListChanged || InventoryEntries.Num()!=CachedAvailable.Num())
 {
  InventoryEntries.Reset();
  for (const auto& Item:CachedAvailable)
  {
   auto* Entry=NewObject<UASModuleEntryViewModel>(this);
   Entry->OnSelect.BindWeakLambda(this,[this,Id=Item.InstanceId](){SelectModule(Id);});
   InventoryEntries.Add(Entry);
  }
 }
 if(!EmptySelection) EmptySelection=NewObject<UASModuleEntryViewModel>(this);
 EmptySelection->SetModule(FASModuleInstanceData(),false,false,false);
 SelectedEntry=EmptySelection;
 UAbilitySystemComponent* OptionASC=OwnerController.IsValid()?UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(OwnerController->PlayerState):nullptr;
 for (int32 Index=0;Index<InventoryEntries.Num();++Index)
 {
  const auto& Item=CachedAvailable[Index];
  const bool bEquipped=CachedEquipped.ContainsByPredicate([&Item](const auto& Equipped){return Item.InstanceId==Equipped.InstanceId;});
  InventoryEntries[Index]->SetOptionAbilitySystem(OptionASC);
  InventoryEntries[Index]->SetModule(Item,Item.InstanceId==SelectedModuleId,bEquipped,true);
  if (Item.InstanceId==SelectedModuleId) SelectedEntry=InventoryEntries[Index];
 }
 const FText Reason=GetSelectedEquipBlockReason();
 Presentation.bCanEquip=Reason.IsEmpty(); Presentation.bCanUnequip=CanUnequipSelectedSlot();
 Presentation.EditVisibility=bCurrentEditable?ESlateVisibility::Visible:ESlateVisibility::Collapsed;
 const int32 TargetSlot=GetEquipTargetSlot();
 const bool bReplacing=CachedEquipped.IsValidIndex(TargetSlot) && !CachedEquipped[TargetSlot].IsEmpty();
 const auto* Defaults = GetDefault<UASFrontendSettings>();
 const FText ActionKey = (InputSettings.IsValid() ? InputSettings->GetMenuShortcutKey(EASMenuShortcut::ActivateModule) : Defaults->ModuleActionKey).GetDisplayName();
 const FText MenuKey = (InputSettings.IsValid() ? InputSettings->GetMenuShortcutKey(EASMenuShortcut::ToggleModules) : Defaults->ModuleMenuKey).GetDisplayName();
 Presentation.EquipLabel=Presentation.bCanEquip?(IsInspectingEquippedSlot()
  ? FText::Format(NSLOCTEXT("Modules","UnequipMappedShortcut","[{0}] 장착 해제"),ActionKey) : FText::Format(bReplacing
  ? NSLOCTEXT("Modules","ReplaceMappedShortcut","[{0}] 슬롯 {1} 교체")
  : NSLOCTEXT("Modules","EquipMappedShortcut","[{0}] 슬롯 {1}에 장착"),ActionKey,FText::AsNumber(TargetSlot+1))):Reason;
 Presentation.Subtitle=bCurrentEditable?NSLOCTEXT("Modules","LayoutSubtitle","장착 슬롯과 보유 모듈을 비교해 출격을 준비하세요."):NSLOCTEXT("Modules","LayoutLockedSubtitle","이번 출격에 적용된 모듈과 효과를 확인하세요.");
 Presentation.InventoryTitle=bCurrentEditable?NSLOCTEXT("Modules","OwnedGrid","보유 모듈"):NSLOCTEXT("Modules","RunGrid","이번 출격 모듈");
 Presentation.Count=FText::Format(NSLOCTEXT("Modules","OwnedCount","{0}개"),FText::AsNumber(InventoryEntries.Num()));
 Presentation.Status=!Error.IsEmpty()?Error:bCurrentEditable && Profile.IsValid()?Profile->GetModuleSyncMessage():FText::GetEmpty();
 Presentation.Controls=bCurrentEditable
  ? FText::Format(NSLOCTEXT("Modules","MappedControls","슬롯 선택 → 보유 모듈 선택 → {0} 장착 / 장착 슬롯의 모듈 선택 → {0} 해제       {1} / Esc · 닫기"),ActionKey,MenuKey)
  : FText::Format(NSLOCTEXT("Modules","MappedReadOnly","장착 변경은 로비에서만 가능합니다.       {0} / Esc · 닫기"),MenuKey);
 UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Presentation);
 OnChanged.Broadcast();
}
void UASModuleMenuViewModel::ObserveSources()
{
	const APlayerController* Player = GetOwningPlayer();
	UASModuleCollectionSubsystem* NewCollection = UASModuleCollectionSubsystem::Get(Player);
	UASModuleComponent* NewModules = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASModuleComponent>() : nullptr;
	AASLobbyGameState* NewLobby = GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	UASPlayerProfileComponent* NewProfile = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASPlayerProfileComponent>() : nullptr;
	bool bChanged = false;
	if (Profile.Get() != NewProfile)
	{
		if (Profile.IsValid()) Profile->OnProfileChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Profile = NewProfile;
		if (NewProfile) NewProfile->OnProfileChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
	if (Collection.Get() != NewCollection)
	{
		if (Collection.IsValid()) Collection->OnCollectionChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Collection = NewCollection;
		if (NewCollection) NewCollection->OnCollectionChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
	if (Modules.Get() != NewModules)
	{
		if (Modules.IsValid()) Modules->OnLoadoutChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Modules = NewModules;
		if (NewModules) NewModules->OnLoadoutChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
	if (Lobby.Get() != NewLobby)
	{
		if (Lobby.IsValid()) Lobby->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Lobby = NewLobby;
		if (NewLobby) NewLobby->OnLobbyStateChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
	if (bChanged) Refresh();
}

TArray<FASModuleInstanceData> UASModuleMenuViewModel::GetDisplayedLoadout() const
{
	if (UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()) && Collection.IsValid())
	{
		if (Profile.IsValid() && Profile->GetModuleSyncState() == EASModuleLoadoutSyncState::Failed)
			return Profile->GetLobbyDisplayModules();
		return Collection->GetEquippedModules();
	}
	return Modules.IsValid() ? Modules->GetDisplayModules() : TArray<FASModuleInstanceData>();
}

void UASModuleMenuViewModel::SelectModule(FGuid InstanceId)
{
	if (!CachedAvailable.ContainsByPredicate([InstanceId](const auto& Item) { return Item.InstanceId == InstanceId; })) return;
	SelectedModuleId = InstanceId;
	bSelectedFromLoadout = false;
	Error = FText();
	Refresh();
}

void UASModuleMenuViewModel::SelectSlot(int32 SlotIndex)
{
	if (SlotIndex < 0 || SlotIndex >= GetDefault<UASModuleSettings>()->GetSlotCount()) return;
	SelectedSlot = SlotIndex;
	bSelectedFromLoadout = CachedEquipped.IsValidIndex(SlotIndex) && !CachedEquipped[SlotIndex].IsEmpty();
	if (CachedEquipped.IsValidIndex(SlotIndex) && !CachedEquipped[SlotIndex].IsEmpty()) SelectedModuleId = CachedEquipped[SlotIndex].InstanceId;
	Error = FText();
	bCanUnequip = CanUnequipSelectedSlot();
	Refresh();
}

int32 UASModuleMenuViewModel::GetEquipTargetSlot() const
{
 if(!SelectedModuleId.IsValid())return SelectedSlot;
 const auto* Settings=GetDefault<UASModuleSettings>();
 const auto IsEmpty=[this](int32 Index){return !CachedEquipped.IsValidIndex(Index) || CachedEquipped[Index].IsEmpty();};
 // Empty selection always stays selected; duplicates elsewhere must be rejected, never redirected.
 if(IsEmpty(SelectedSlot))return SelectedSlot;
 const auto* Selected=CachedAvailable.FindByPredicate([this](const auto& Item){return Item.InstanceId==SelectedModuleId;});
 // A same-type module replaces only the selected slot, even when other slots are empty.
 if(Selected && SameModuleType(*Selected,CachedEquipped[SelectedSlot]))return SelectedSlot;
 for(int32 Index=0;Index<Settings->GetSlotCount();++Index)if(IsEmpty(Index))return Index;
 // Different type and no empty slots: replace the selection after validating all remaining slots.
 return SelectedSlot;
}

bool UASModuleMenuViewModel::IsInspectingEquippedSlot() const
{
 return bSelectedFromLoadout && CachedEquipped.IsValidIndex(SelectedSlot) && !CachedEquipped[SelectedSlot].IsEmpty()
  && CachedEquipped[SelectedSlot].InstanceId==SelectedModuleId;
}

FText UASModuleMenuViewModel::GetSelectedEquipBlockReason() const
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()))
		return NSLOCTEXT("Modules", "ReadOnlyLoadout", "모듈은 게임 시작 전 로비에서만 변경할 수 있습니다.");
	if (!SelectedModuleId.IsValid()) return NSLOCTEXT("Modules", "SelectAnItem", "장착할 모듈을 선택하세요.");
	if (!Profile.IsValid()) return NSLOCTEXT("Modules", "ProfileNotReady", "프로필을 준비 중입니다.");
	FString Reason;
	if (IsInspectingEquippedSlot())
		return Profile->CanEquipModule(SelectedSlot, FGuid(), Reason) ? FText::GetEmpty() : FText::FromString(Reason);
	if (Profile->GetModuleSyncState() != EASModuleLoadoutSyncState::Failed
		&& CachedEquipped.ContainsByPredicate([this](const auto& Item) { return Item.InstanceId == SelectedModuleId; }))
		return NSLOCTEXT("Modules", "AlreadyEquipped", "이미 장착 중");
	const int32 Target=GetEquipTargetSlot();
	const auto* Selected=CachedAvailable.FindByPredicate([this](const auto& Item){return Item.InstanceId==SelectedModuleId;});
	if (Selected) for (int32 Index=0;Index<CachedEquipped.Num();++Index)
		if (Index!=Target && SameModuleType(*Selected,CachedEquipped[Index]))
			return NSLOCTEXT("Modules","DuplicateTypeInOtherSlot","같은 종류의 모듈이 다른 슬롯에 장착되어 있습니다.");
	return Profile->CanEquipModule(Target, SelectedModuleId, Reason) ? FText::GetEmpty() : FText::FromString(Reason);
}

bool UASModuleMenuViewModel::CanEquipSelectedModule() const
{
	return GetSelectedEquipBlockReason().IsEmpty();
}

void UASModuleMenuViewModel::EquipSelectedModule()
{
	if (!IsInspectingEquippedSlot() && CanEquipSelectedModule())
	{
		SelectedSlot=GetEquipTargetSlot();
		Equip(SelectedModuleId);
	}
}

void UASModuleMenuViewModel::ActivateSelection()
{
	if (IsInspectingEquippedSlot())
	{
		if (CanUnequipSelectedSlot()) Unequip();
	}
	else EquipSelectedModule();
}

bool UASModuleMenuViewModel::CanUnequipSelectedSlot() const
{
	FString Reason;
	return bCurrentEditable && Profile.IsValid() && CachedEquipped.IsValidIndex(SelectedSlot) && !CachedEquipped[SelectedSlot].IsEmpty()
		&& Profile->CanEquipModule(SelectedSlot, FGuid(), Reason);
}

void UASModuleMenuViewModel::Equip(FGuid InstanceId)
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()) || !Profile.IsValid()) { Refresh(); return; }
	FString Message;
	Error = FText();
	if (!Profile->RequestEquipModule(SelectedSlot, InstanceId, Message)) Error = FText::FromString(Message);
	Refresh();
}
