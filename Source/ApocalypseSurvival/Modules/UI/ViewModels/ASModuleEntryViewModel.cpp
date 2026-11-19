#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Modules/UI/ASModulePresentation.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Engine/Texture2D.h"
#include "AbilitySystemComponent.h"
void UASModuleEntryViewModel::SetOptionAbilitySystem(UAbilitySystemComponent* ASC)
{
 OptionAbilitySystem = ASC;
}
void UASModuleEntryViewModel::SetModule(const FASModuleInstanceData& Module, bool bSelected, bool bEquipped, bool bCanSelect, int32 Slot)
{
 const auto Text = ASModulePresentation::BuildWithAbilitySystem(Module, OptionAbilitySystem.Get());
 if(bHasData && CachedModule==Module && CachedSlot==Slot
  && (Presentation.SelectionVisibility!=ESlateVisibility::Collapsed)==bSelected
  && (Presentation.EquippedVisibility!=ESlateVisibility::Collapsed)==bEquipped
  && Presentation.bCanSelect==bCanSelect && Presentation.Effects.EqualTo(Text.Effects)) return;
 bHasData=true; CachedModule=Module; CachedSlot=Slot;
 InstanceId = Module.InstanceId;
 Presentation.Name = Text.Name; Presentation.Description = Text.Description;
 Presentation.Effects = Text.Effects; Presentation.Category = Text.Category; Presentation.Tooltip = Text.Tooltip;
 Presentation.SlotLabel = Slot == INDEX_NONE ? FText::GetEmpty() : FText::Format(NSLOCTEXT("Modules","Slot","슬롯 {0}"), FText::AsNumber(Slot+1));
 Presentation.SelectionVisibility = bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
 Presentation.EquippedVisibility = bEquipped ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
 Presentation.bCanSelect = bCanSelect;
 FString Error;
 const auto* Row = GetDefault<UASModuleSettings>()->FindModule(Module.ModuleId, Error);
 Presentation.Icon = Row ? Row->Icon.LoadSynchronous() : nullptr;
 Presentation.IconBrush.SetResourceObject(Presentation.Icon);
 Presentation.IconBrush.ImageSize=FVector2D(64);
 Presentation.IconBrush.DrawAs=ESlateBrushDrawType::Image;
 Presentation.IconVisibility = Presentation.Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
 Presentation.FallbackVisibility = Presentation.Icon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
 UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Presentation);
}
