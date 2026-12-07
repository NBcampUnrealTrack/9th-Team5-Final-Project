#include "Core/Settings/ASFrontendSettings.h"

FText UASFrontendSettings::FindKeyBindingLabel(const FName Action) const
{
 const FASKeyBindingLabel* Found = KeyBindingLabels.FindByPredicate([Action](const FASKeyBindingLabel& Entry) { return Entry.Action == Action; });
 return Found ? Found->Label : FText::GetEmpty();
}

TConstArrayView<FASMenuShortcutDefinition> UASFrontendSettings::GetMenuShortcuts()
{
 static const FASMenuShortcutDefinition Shortcuts[] = {
  {EASMenuShortcut::ToggleEncyclopedia, TEXT("Menu.ToggleEncyclopedia"), NSLOCTEXT("MenuInput", "ToggleEncyclopedia", "도감 열기 / 닫기")},
  {EASMenuShortcut::ToggleModules, TEXT("Menu.ToggleModules"), NSLOCTEXT("MenuInput", "ToggleModules", "모듈창 열기 / 닫기")},
  {EASMenuShortcut::ActivateModule, TEXT("Menu.ActivateModule"), NSLOCTEXT("MenuInput", "ActivateModule", "모듈 장착 / 해제")},
  {EASMenuShortcut::ToggleCrafting, TEXT("Menu.ToggleCrafting"), NSLOCTEXT("MenuInput", "ToggleCrafting", "제작 창 열기 / 닫기")},
  {EASMenuShortcut::ToggleQuestJournal, TEXT("Menu.ToggleQuestJournal"), NSLOCTEXT("MenuInput", "ToggleQuestJournal", "퀘스트창 열기 / 닫기")},
  {EASMenuShortcut::CraftSelectedRecipe, TEXT("Menu.CraftSelectedRecipe"), NSLOCTEXT("MenuInput", "CraftSelectedRecipe", "선택한 아이템 제작")}
 };
 return Shortcuts;
}

bool UASFrontendSettings::ShortcutsConflict(EASMenuShortcut A, EASMenuShortcut B)
{
 if (A == B) return false;
 // These commands are consumed by different screens and intentionally default to F.
 return !((A == EASMenuShortcut::ActivateModule && B == EASMenuShortcut::CraftSelectedRecipe)
  || (B == EASMenuShortcut::ActivateModule && A == EASMenuShortcut::CraftSelectedRecipe));
}
