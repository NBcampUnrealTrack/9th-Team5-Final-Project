#include "Modules/UI/ViewModels/ASModuleLoadoutViewModel.h"
#include "Modules/ASModuleComponent.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Modules/UI/ASModulePresentation.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Core/Framework/ASPlayerController.h"
#include "GameFramework/PlayerState.h"
#include "AbilitySystemGlobals.h"

void UASModuleLoadoutViewModel::Initialize(APlayerController* Controller)
{
	Shutdown(); Player = Controller;
	ObservedController = Cast<AASPlayerController>(Controller);
	if (ObservedController.IsValid()) ObservedController->OnLocalPawnChanged.AddUniqueDynamic(this, &ThisClass::HandlePawnChanged);
	Refresh();
}

void UASModuleLoadoutViewModel::Shutdown()
{
	if (Modules.IsValid()) Modules->OnLoadoutChanged.RemoveDynamic(this, &ThisClass::Refresh);
	if (ObservedController.IsValid()) ObservedController->OnLocalPawnChanged.RemoveDynamic(this, &ThisClass::HandlePawnChanged);
	Modules.Reset(); ObservedController.Reset(); Player.Reset();
	PreviewLoadout.Reset();
}

void UASModuleLoadoutViewModel::SetPreviewLoadout(const TArray<FASModuleInstanceData>& Instances)
{
	if (PreviewLoadout.IsSet() && PreviewLoadout.GetValue() == Instances) return;
	PreviewLoadout = Instances;
	Refresh();
}

void UASModuleLoadoutViewModel::ClearPreviewLoadout()
{
	if (!PreviewLoadout.IsSet()) return;
	PreviewLoadout.Reset();
	Refresh();
}

void UASModuleLoadoutViewModel::BeginDestroy() { Shutdown(); Super::BeginDestroy(); }
void UASModuleLoadoutViewModel::HandlePawnChanged(APawn* Pawn) { Refresh(); }

void UASModuleLoadoutViewModel::Refresh()
{
	APlayerState* State = Player.IsValid() ? Player->PlayerState.Get() : nullptr;
	UASModuleComponent* Source = State ? State->FindComponentByClass<UASModuleComponent>() : nullptr;
	if (Modules.Get() != Source)
	{
		if (Modules.IsValid()) Modules->OnLoadoutChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Modules = Source;
		if (Modules.IsValid()) Modules->OnLoadoutChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
	}
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	const auto Equipped = PreviewLoadout.IsSet() ? PreviewLoadout.GetValue()
		: Source ? Source->GetDisplayModules() : TArray<FASModuleInstanceData>();
	FASModuleLoadoutPresentation Value;
	for (int32 Index = 0; Index < Settings->GetSlotCount(); ++Index)
	{
		FASModuleSlotPresentation& SlotData = Value.Slots.AddDefaulted_GetRef();
		SlotData.SlotLabel = FText::Format(NSLOCTEXT("Modules", "Slot", "슬롯 {0}"), FText::AsNumber(Index + 1));
		SlotData.bEquipped = Equipped.IsValidIndex(Index) && !Equipped[Index].IsEmpty();
		const auto Display = ASModulePresentation::BuildWithAbilitySystem(SlotData.bEquipped ? Equipped[Index] : FASModuleInstanceData(), UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(State));
		SlotData.Name = Display.Name;
		SlotData.Description = Display.Description;
		SlotData.Effects = Display.Effects;
	}
	DisplayedInstances=Equipped;
	UpdateEntries();
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
}

void UASModuleLoadoutViewModel::SetHighlightedSlot(int32 SlotIndex)
{
 if(HighlightedSlot==SlotIndex)return;
 HighlightedSlot=SlotIndex;UpdateEntries();
}
void UASModuleLoadoutViewModel::SetSlotSelectionEnabled(bool bEnabled)
{
 if(bCanSelectSlots==bEnabled)return;
 bCanSelectSlots=bEnabled;UpdateEntries();
}
void UASModuleLoadoutViewModel::UpdateEntries()
{
 const int32 Count=GetDefault<UASModuleSettings>()->GetSlotCount();
 if(EntryModels.Num()!=Count)
 {
  EntryModels.Reset();
  for(int32 Index=0;Index<Count;++Index)
  {
   auto* Entry=NewObject<UASModuleEntryViewModel>(this);
   Entry->OnSelect.BindWeakLambda(this,[this,Index](){OnSlotSelected.ExecuteIfBound(Index);});
   EntryModels.Add(Entry);
  }
 }
 for(int32 Index=0;Index<Count;++Index)
 {
  EntryModels[Index]->SetOptionAbilitySystem(Player.IsValid()?UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player->PlayerState):nullptr);
  EntryModels[Index]->SetModule(DisplayedInstances.IsValidIndex(Index)?DisplayedInstances[Index]:FASModuleInstanceData(),
   Index==HighlightedSlot,DisplayedInstances.IsValidIndex(Index)&&!DisplayedInstances[Index].IsEmpty(),
   bCanSelectSlots || (DisplayedInstances.IsValidIndex(Index)&&!DisplayedInstances[Index].IsEmpty()),Index);
 }
}
