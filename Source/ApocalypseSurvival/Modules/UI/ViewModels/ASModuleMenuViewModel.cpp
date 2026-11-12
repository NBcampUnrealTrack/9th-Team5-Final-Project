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
void UASModuleMenuViewModel::Initialize(APlayerController* Player)
{
 Shutdown(); OwnerController=Player; ObserveSources(); Refresh();
}
UWorld* UASModuleMenuViewModel::GetWorld() const { return OwnerController.IsValid()?OwnerController->GetWorld():nullptr; }
void UASModuleMenuViewModel::Shutdown()
{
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
 for (int32 Index=0;Index<InventoryEntries.Num();++Index)
 {
  const auto& Item=CachedAvailable[Index];
  const bool bEquipped=CachedEquipped.ContainsByPredicate([&Item](const auto& Equipped){return Item.InstanceId==Equipped.InstanceId;});
  InventoryEntries[Index]->SetModule(Item,Item.InstanceId==SelectedModuleId,bEquipped,true);
  if (Item.InstanceId==SelectedModuleId) SelectedEntry=InventoryEntries[Index];
 }
 const FText Reason=GetSelectedEquipBlockReason();
 Presentation.bCanEquip=Reason.IsEmpty(); Presentation.bCanUnequip=CanUnequipSelectedSlot();
 Presentation.EditVisibility=bCurrentEditable?ESlateVisibility::Visible:ESlateVisibility::Collapsed;
 Presentation.EquipLabel=Presentation.bCanEquip?FText::Format(NSLOCTEXT("Modules","EquipSelectedShortcut","[F] 슬롯 {0}에 장착"),FText::AsNumber(SelectedSlot+1)):Reason;
 Presentation.Subtitle=bCurrentEditable?NSLOCTEXT("Modules","LayoutSubtitle","장착 슬롯과 보유 모듈을 비교해 출격을 준비하세요."):NSLOCTEXT("Modules","LayoutLockedSubtitle","이번 출격에 적용된 모듈과 효과를 확인하세요.");
 Presentation.InventoryTitle=bCurrentEditable?NSLOCTEXT("Modules","OwnedGrid","보유 모듈"):NSLOCTEXT("Modules","RunGrid","이번 출격 모듈");
 Presentation.Count=FText::Format(NSLOCTEXT("Modules","OwnedCount","{0}개"),FText::AsNumber(InventoryEntries.Num()));
 Presentation.Status=!Error.IsEmpty()?Error:bCurrentEditable && Profile.IsValid()?Profile->GetModuleSyncMessage():FText::GetEmpty();
 Presentation.Controls=bCurrentEditable?NSLOCTEXT("Modules","CardControls","왼쪽 모듈칸 선택  →  모듈 선택  →  F 장착       U / Esc · 닫기"):NSLOCTEXT("Modules","LayoutReadOnly","장착 변경은 로비에서만 가능합니다.       U / Esc · 닫기");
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
	return Modules.IsValid() ? Modules->GetEquippedModules() : TArray<FASModuleInstanceData>();
}

void UASModuleMenuViewModel::SelectModule(FGuid InstanceId)
{
	if (!CachedAvailable.ContainsByPredicate([InstanceId](const auto& Item) { return Item.InstanceId == InstanceId; })) return;
	SelectedModuleId = InstanceId;
	Error = FText();
	Refresh();
}

void UASModuleMenuViewModel::SelectSlot(int32 SlotIndex)
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer())
		|| SlotIndex < 0 || SlotIndex >= GetDefault<UASModuleSettings>()->GetSlotCount()) return;
	SelectedSlot = SlotIndex;
	if (CachedEquipped.IsValidIndex(SlotIndex) && !CachedEquipped[SlotIndex].IsEmpty()) SelectedModuleId = CachedEquipped[SlotIndex].InstanceId;
	Error = FText();
	bCanUnequip = CanUnequipSelectedSlot();
	Refresh();
}

FText UASModuleMenuViewModel::GetSelectedEquipBlockReason() const
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()))
		return NSLOCTEXT("Modules", "ReadOnlyLoadout", "모듈은 게임 시작 전 로비에서만 변경할 수 있습니다.");
	if (!SelectedModuleId.IsValid()) return NSLOCTEXT("Modules", "SelectAnItem", "장착할 모듈을 선택하세요.");
	if (!Profile.IsValid()) return NSLOCTEXT("Modules", "ProfileNotReady", "프로필을 준비 중입니다.");
	if (Profile->GetModuleSyncState() != EASModuleLoadoutSyncState::Failed
		&& CachedEquipped.ContainsByPredicate([this](const auto& Item) { return Item.InstanceId == SelectedModuleId; }))
		return NSLOCTEXT("Modules", "AlreadyEquipped", "이미 장착 중");
	FString Reason;
	return Profile->CanEquipModule(SelectedSlot, SelectedModuleId, Reason) ? FText::GetEmpty() : FText::FromString(Reason);
}

bool UASModuleMenuViewModel::CanEquipSelectedModule() const
{
	return GetSelectedEquipBlockReason().IsEmpty();
}

void UASModuleMenuViewModel::EquipSelectedModule()
{
	if (CanEquipSelectedModule()) Equip(SelectedModuleId);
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
