#include "Items/Crafting/ASCraftingComponent.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Core/Audio/ASUISoundSettings.h"
#include "Core/Settings/ASFrontendSettings.h"

#include "AbilitySystemComponent.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GAS/ASAbilityTags.h"
#include "Items/Crafting/ASCraftingRecipeDefinition.h"
#include "Items/Crafting/ASCraftingCatalog.h"
#include "Items/GAS/ASItemAbilityLibrary.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Inventory/ASInventoryMutationPlan.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/UI/ASCraftingWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Core/Framework/ASPlayerController.h"

namespace
{
	EASCraftingResult ToCraftingResult(EASInventoryExchangeResult Result)
	{
		switch (Result)
		{
		case EASInventoryExchangeResult::Success: return EASCraftingResult::Success;
		case EASInventoryExchangeResult::MissingMaterials: return EASCraftingResult::MissingMaterials;
		case EASInventoryExchangeResult::InventoryFull: return EASCraftingResult::InventoryFull;
		case EASInventoryExchangeResult::NoAuthority: return EASCraftingResult::InvalidPlayer;
		default: return EASCraftingResult::InvalidRecipe;
		}
	}
}

UASCraftingComponent::UASCraftingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UASInventoryComponent* UASCraftingComponent::GetInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UASInventoryComponent>() : nullptr;
}

UASCraftingRecipeDefinition* UASCraftingComponent::FindRecipe(FName RecipeId) const
{
	return IsValid(Catalog) ? Catalog->FindRecipe(RecipeId) : nullptr;
}

TArray<UASCraftingRecipeDefinition*> UASCraftingComponent::GetAvailableRecipes() const
{
	return IsValid(Catalog) ? Catalog->GetAvailableRecipes() : TArray<UASCraftingRecipeDefinition*>();
}

bool UASCraftingComponent::CanPlayerCraft() const
{
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	UASInventoryComponent* Inventory = GetInventory();
	if (!Controller || !Controller->GetPawn() || !Inventory || !GetWorld() || GetWorld()->bIsTearingDown) return false;
	if (const AASGameState* State = GetWorld()->GetGameState<AASGameState>(); State && State->IsGameEnded()) return false;
	const UAbilitySystemComponent* ASC = UASItemAbilityLibrary::ResolveInventoryAbilitySystem(Inventory, Controller->GetPawn());
	return ASC && !ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead);
}

EASCraftingResult UASCraftingComponent::CanCraft(FName RecipeId) const
{
	const UASCraftingRecipeDefinition* Recipe = FindRecipe(RecipeId);
	if (!Recipe) return EASCraftingResult::UnknownRecipe;
	FString Error;
	if (!Recipe->ValidateRecipe(Error)) return EASCraftingResult::InvalidRecipe;
	if (!CanPlayerCraft()) return EASCraftingResult::InvalidPlayer;
	return ToCraftingResult(GetInventory()->CanExchangeItems(Recipe->Ingredients, {Recipe->Result}));
}

FASCraftingPreview UASCraftingComponent::BuildPreview() const
{
	FASCraftingPreview Preview;
	const UASInventoryComponent* Inventory = GetInventory();
	const FASInventorySnapshot Snapshot = Inventory
		? FASInventorySnapshot::Capture(Inventory->GetItemInstances(), Inventory->GetMaxSlots(), Inventory->GetQuickSlotCount()) : FASInventorySnapshot();
	Preview.OwnedCounts = Snapshot.OwnedCounts;
	const bool bPlayerCanCraft = CanPlayerCraft();
	for (const UASCraftingRecipeDefinition* Recipe : GetAvailableRecipes())
	{
		FString Error;
		FASInventoryMutationPlan Plan;
		const EASCraftingResult Result = !Recipe->ValidateRecipe(Error) ? EASCraftingResult::InvalidRecipe
			: !bPlayerCanCraft ? EASCraftingResult::InvalidPlayer
			: ToCraftingResult(Snapshot.BuildPlan(Recipe->Ingredients, {Recipe->Result}, Plan));
		Preview.Results.Add(Recipe->RecipeId, Result);
	}
	return Preview;
}
void UASCraftingComponent::RequestCraft(FName RecipeId)
{
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	if (Controller && Controller->IsLocalController()) ServerCraft(RecipeId);
}

void UASCraftingComponent::ServerCraft_Implementation(FName RecipeId)
{
	EASCraftingResult Result = CanCraft(RecipeId);
	if (Result == EASCraftingResult::Success)
	{
		const UASCraftingRecipeDefinition* Recipe = FindRecipe(RecipeId);
		Result = ToCraftingResult(GetInventory()->TryExchangeItems(Recipe->Ingredients, {Recipe->Result}));
	}
	ClientCraftFinished(RecipeId, Result);
}

void UASCraftingComponent::ClientCraftFinished_Implementation(FName RecipeId, EASCraftingResult Result)
{
	if (Result == EASCraftingResult::Success)
		UASSoundSubsystem::PlayUISoundVariation(this, GetDefault<UASUISoundSettings>()->CraftingSuccess);
	OnCraftingFinished.Broadcast(RecipeId, Result);
}

void UASCraftingComponent::ToggleCrafting()
{
	APlayerController* Controller = Cast<APlayerController>(GetOwner());
	if (!Controller || !Controller->IsLocalController()) return;
	if (CraftingWidget && CraftingWidget->IsInViewport()) { CloseCrafting(); return; }
	if (!CraftingWidget) CraftingWidget = CreateWidget<UASCraftingWidget>(Controller, CraftingWidgetClass ? CraftingWidgetClass.Get() : GetDefault<UASFrontendSettings>()->CraftingWidgetClass.LoadSynchronous());
	if (CraftingWidget)
	{
		CraftingWidget->AddToViewport(15);
		UASSoundSubsystem::PlayUISoundVariation(this, GetDefault<UASUISoundSettings>()->CraftingOpen);
		FInputModeGameAndUI Mode;
		Mode.SetWidgetToFocus(CraftingWidget->TakeWidget());
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
		Mode.SetHideCursorDuringCapture(false);
		Controller->SetInputMode(Mode);
	}
}

void UASCraftingComponent::CloseCrafting()
{
	CloseCraftingInternal(true);
}

void UASCraftingComponent::CloseCraftingQuietly()
{
	CloseCraftingInternal(false);
}

void UASCraftingComponent::CloseCraftingInternal(const bool bPlaySound)
{
	if (!IsCraftingOpen()) return;
	CraftingWidget->RemoveFromParent();
	if (bPlaySound && GetWorld() && !GetWorld()->bIsTearingDown)
		UASSoundSubsystem::PlayUISoundVariation(this, GetDefault<UASUISoundSettings>()->CraftingClose);
	AASPlayerController* Controller = Cast<AASPlayerController>(GetOwner());
	if (!Controller || !GetWorld() || GetWorld()->bIsTearingDown || Controller->IsInGameMenuOpen()) return;
	if (const AASGameState* State = GetWorld()->GetGameState<AASGameState>(); State && State->IsGameEnded()) return;
	UWidgetBlueprintLibrary::SetFocusToGameViewport();
}

bool UASCraftingComponent::IsCraftingOpen() const
{
	return CraftingWidget && CraftingWidget->IsInViewport();
}

void UASCraftingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseCrafting();
	Super::EndPlay(EndPlayReason);
}

FText UASCraftingComponent::GetResultText(EASCraftingResult Result)
{
	switch (Result)
	{
	case EASCraftingResult::Success: return NSLOCTEXT("ASCrafting", "ItemsCreated", "제작 완료! 아이템이 인벤토리에 추가되었습니다.");
	case EASCraftingResult::MissingMaterials: return NSLOCTEXT("ASCrafting", "Materials", "재료가 부족합니다.");
	case EASCraftingResult::InventoryFull: return NSLOCTEXT("ASCrafting", "ResultInventoryFull", "제작 결과를 보관할 인벤토리 공간이 부족합니다.");
	case EASCraftingResult::InvalidPlayer: return NSLOCTEXT("ASCrafting", "Player", "현재 제작할 수 없는 상태입니다.");
	case EASCraftingResult::UnknownRecipe: return NSLOCTEXT("ASCrafting", "Unknown", "등록된 레시피를 선택해 주세요.");
	default: return NSLOCTEXT("ASCrafting", "Invalid", "레시피 설정을 확인해 주세요.");
	}
}
