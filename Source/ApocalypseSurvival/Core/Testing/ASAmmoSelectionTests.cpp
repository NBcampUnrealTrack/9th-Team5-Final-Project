#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/UserWidget.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Items/ASItemInstance.h"
#include "Items/Combat/ASWeaponAttackExecution.h"
#include "Items/Combat/ASWeaponAttackProfile.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/UI/ASAmmoWheelWidget.h"
#include "Items/UI/ASInventoryBarWidget.h"
#include "Items/UI/ASInventorySlotWidget.h"
#include "Items/UI/ViewModels/ASAmmoWheelViewModel.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASAmmoSelectionTest, "ApocalypseSurvival.UI.AmmoSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASAmmoSelectionTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("AmmoSelectionTest")));
	UWorld* World = Instance->GetWorld();
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	World->InitializeActorsForPlay(FURL());
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	FString LocalPlayerError;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, LocalPlayerError, false);
	APlayerController* Player = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Test local player"), Local) || !TestNotNull(TEXT("Test player controller"), Player)) return false;
	Player->SetPlayer(Local);
	auto* Inventory = NewObject<UASInventoryComponent>(Player);
	Inventory->RegisterComponent();
	const auto& Choices = Inventory->GetAmmoChoices();
	if (!TestEqual(TEXT("The standard ammo family has five types"), Choices.Num(), 5)) return false;
	for (UASItemDefinition* Choice : Choices)
		if (!TestNotNull(TEXT("The configured ammo type loads"), Choice)) return false;
	TestEqual(TEXT("Standard ammo is selected initially"), Inventory->GetSelectedAmmo(), Choices[0].Get());
	TestFalse(TEXT("Empty special ammo cannot be selected"), Inventory->TrySelectAmmo(Choices[1]));
	TestEqual(TEXT("Standard ammo granted"), Inventory->AddItem(Choices[0], 5), 5);
	TestEqual(TEXT("Shock ammo granted"), Inventory->AddItem(Choices[2], 3), 3);
	Inventory->CycleAmmo();
	TestEqual(TEXT("Cycle skips the missing explosive ammo"), Inventory->GetSelectedAmmo(), Choices[2].Get());
	Inventory->CycleAmmo();
	TestEqual(TEXT("Cycle wraps back to standard ammo"), Inventory->GetSelectedAmmo(), Choices[0].Get());
	TestTrue(TEXT("A held special ammo type can be selected directly"), Inventory->TrySelectAmmo(Choices[2]));

	auto* RangedWeapon = NewObject<UASItemDefinition>(Inventory);
	RangedWeapon->ItemType = EASItemType::Weapon;
	RangedWeapon->WeaponType = EASWeaponType::Ranged;
	auto* Profile = NewObject<UASRangedAttackProfile>(Inventory);
	Profile->AmmoDefinition = Choices[0];
	Profile->AmmoPerShot = 3;
	FASWeaponAttackExecutionContext Attack;
	Attack.Inventory = Inventory;
	Attack.Definition = RangedWeapon;
	Attack.Profile = Profile;
	FASWeaponAttackExecutionContext FiredAttack = Attack;
	FiredAttack.Ammo = Inventory->GetSelectedAmmo();
	const auto* Execution = GetDefault<UASRangedAttackExecution>();
	TestTrue(TEXT("A burst consumes the selected type"), Execution->CommitCost(Attack));
	TestEqual(TEXT("The selected stack is exhausted"), Inventory->GetItemCount(Choices[2]), 0);
	TestEqual(TEXT("The standard stack still has five"), Inventory->GetItemCount(Choices[0]), 5);
	TestFalse(TEXT("A depleted selection cannot pay for another shot"), Execution->CanPayCost(Attack));

	auto* WheelModel = NewObject<UASAmmoWheelViewModel>();
	WheelModel->Initialize(Inventory, nullptr);
	ON_SCOPE_EXIT { WheelModel->Shutdown(); };
	TestEqual(TEXT("The wheel retains the selected depleted type"), WheelModel->Presentation.Selected, 2);
	TestFalse(TEXT("The wheel disables an empty sector"), WheelModel->Presentation.Options[2].bAvailable);
	TestEqual(TEXT("Shock ammo replenished"), Inventory->AddItem(Choices[2], 3), 3);
	TestTrue(TEXT("The current type can be highlighted after replenishment"), WheelModel->Presentation.Options[2].bAvailable);
	TestEqual(TEXT("The wheel initially focuses the current type"), WheelModel->Presentation.GetFocusedIndex(), 2);
	WheelModel->Hover(FVector2D(0, -.75));
	TestEqual(TEXT("The wheel shifts its single focus to the pointed type"), WheelModel->Presentation.GetFocusedIndex(), 0);
	TestEqual(TEXT("Pointing at another type preserves the current selection"), WheelModel->Presentation.Selected, 2);
	WheelModel->Hover(FVector2D::ZeroVector);
	TestEqual(TEXT("Returning to the center restores focus to the current type"), WheelModel->Presentation.GetFocusedIndex(), 2);
	for (int32 Index = 0; Index < Choices.Num(); ++Index)
	{
		const double Angle = FMath::DegreesToRadians(Index * 72.0);
		const FVector2D Position(FMath::Sin(Angle) * .72, -FMath::Cos(Angle) * .72);
		TestEqual(TEXT("The pointer finds each authored direction"), UASAmmoWheelViewModel::FindSector(Position, Choices.Num()), Index);
	}
	TestEqual(TEXT("Clicking the center cannot choose a type"), UASAmmoWheelViewModel::FindSector(FVector2D::ZeroVector, 5), INDEX_NONE);
	TestEqual(TEXT("Small movement stays in the dead zone"), UASAmmoWheelViewModel::FindSector(FVector2D(0, -.04), 5), INDEX_NONE);
	TestEqual(TEXT("Pointing inside the ring chooses its direction"), UASAmmoWheelViewModel::FindSector(FVector2D(0, -.25), 5), 0);
	TestEqual(TEXT("Pointing past the ring chooses its direction"), UASAmmoWheelViewModel::FindSector(FVector2D(1.2, 0), 5), 1);

	const UASAmmoCatalog* Catalog = Inventory->GetAmmoCatalog();
	if (!TestNotNull(TEXT("The configured ammo catalog loads"), Catalog)) return false;
	TestTrue(TEXT("The catalog has a usable ammo shortcut"), Catalog->ShortcutKey.IsValid());
	const auto WheelClass = Catalog->WheelClass.LoadSynchronous();
	if (!TestNotNull(TEXT("The runtime wheel Blueprint loads"), WheelClass)) return false;
	auto* Wheel = CreateWidget<UASAmmoWheelWidget>(World, WheelClass);
	if (!TestNotNull(TEXT("The wheel can be instantiated"), Wheel)) return false;
	Wheel->SetInventory(Inventory, nullptr);
	const TSharedRef<SWidget> SlateWheel = Wheel->TakeWidget();
	TestNotNull(TEXT("The wheel has an authored fifth sector"), Wheel->GetWidgetFromName(TEXT("Segment4")));
	const auto HudClass = LoadClass<UASInventoryBarWidget>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Items/UI/WBP_InventoryBar.WBP_InventoryBar_C"));
	if (!TestNotNull(TEXT("The updated HUD Blueprint loads"), HudClass)) return false;
	auto* Hud = CreateWidget<UASInventoryBarWidget>(Player, HudClass);
	if (!TestNotNull(TEXT("The HUD can be instantiated"), Hud)) return false;
	const auto* AmmoHint = Cast<UTextBlock>(Hud->GetWidgetFromName(TEXT("AmmoChangeHintText")));
	if (!TestNotNull(TEXT("The HUD has an authored shortcut hint"), AmmoHint)) return false;
	const UWidget* AmmoName = Hud->GetWidgetFromName(TEXT("AmmoNameText"));
	const UWidget* AmmoCount = Hud->GetWidgetFromName(TEXT("AmmoCountText"));
	const auto* AmmoIcon = Cast<UImage>(Hud->GetWidgetFromName(TEXT("AmmoIcon")));
	if (!TestNotNull(TEXT("The HUD has an authored selected ammo name"), AmmoName)
		|| !TestNotNull(TEXT("The HUD has an authored ammo count"), AmmoCount)
		|| !TestNotNull(TEXT("The HUD has an authored ammo icon"), AmmoIcon)) return false;
	const auto* AmmoContent = Cast<UVerticalBox>(AmmoIcon->GetParent());
	if (!TestNotNull(TEXT("The ammo readout uses a vertical layout"), AmmoContent)) return false;
	TestTrue(TEXT("The authored ammo icon is at least 32 units on each side"), AmmoIcon->GetBrush().GetImageSize().GetMin() >= 32.f);
	TestEqual(TEXT("The icon occupies the first row"), AmmoContent->GetChildIndex(AmmoIcon), 0);
	TestEqual(TEXT("The ammo name sits below the icon"), AmmoContent->GetChildIndex(AmmoName), 1);
	TestEqual(TEXT("The count sits below the name"), AmmoContent->GetChildIndex(AmmoCount), 2);
	UWidget* Slots = Hud->GetWidgetFromName(TEXT("SlotsPanel"));
	UWidget* AmmoArea = Hud->GetWidgetFromName(TEXT("AmmoArea"));
	const auto* AmmoPanel = Cast<UBorder>(Hud->GetWidgetFromName(TEXT("AmmoPanel")));
	const auto* HintPanel = Cast<UBorder>(Hud->GetWidgetFromName(TEXT("AmmoHintPanel")));
	if (!TestNotNull(TEXT("Quickslots retain their direct Canvas slot"), Slots ? Cast<UCanvasPanelSlot>(Slots->Slot) : nullptr)
		|| !TestNotNull(TEXT("Remaining ammo has its own panel"), AmmoPanel)
		|| !TestNotNull(TEXT("The T hint has a separate panel"), HintPanel)) return false;
	const auto* AmmoSlot = AmmoArea ? Cast<UUniformGridSlot>(AmmoArea->Slot) : nullptr;
	if (!TestNotNull(TEXT("The ammo display is attached to the quickslot grid"), AmmoSlot)) return false;
	TestEqual(TEXT("The ammo display is on the row below the weapon"), AmmoSlot->GetRow(), 1);
	TestEqual(TEXT("The ammo display shares the weapon column"), AmmoSlot->GetColumn(), 0);
	TestEqual(TEXT("The hint and remaining ammo are siblings"), HintPanel->GetParent(), AmmoPanel->GetParent());
	const auto* HintSlot = Cast<UCanvasPanelSlot>(HintPanel->Slot);
	const auto* CountSlot = Cast<UCanvasPanelSlot>(AmmoPanel->Slot);
	if (!TestNotNull(TEXT("The hint has a Canvas position"), HintSlot)
		|| !TestNotNull(TEXT("The ammo display has a Canvas position"), CountSlot)) return false;
	TestTrue(TEXT("The hint is positioned to the left of the ammo display"), HintSlot->GetPosition().X < CountSlot->GetPosition().X);
	const auto QuickSlotClass = GetDefault<UASFrontendSettings>()->InventorySlotWidgetClass.LoadSynchronous();
	if (!TestNotNull(TEXT("The quickslot Blueprint loads"), QuickSlotClass)) return false;
	const auto* QuickSlot = CreateWidget<UASInventorySlotWidget>(World, QuickSlotClass);
	const auto* SlotBorder = QuickSlot ? Cast<UBorder>(QuickSlot->GetWidgetFromName(TEXT("SlotBorder"))) : nullptr;
	if (!TestNotNull(TEXT("The quickslot provides an authored background"), SlotBorder)) return false;
	TestTrue(TEXT("The ammo panel uses the quickslot background"), AmmoPanel->Background == SlotBorder->Background);
	TestEqual(TEXT("The ammo panel uses the quickslot tint"), AmmoPanel->GetBrushColor(), SlotBorder->GetBrushColor());
	TestTrue(TEXT("The hint uses the quickslot background"), HintPanel->Background == SlotBorder->Background);
	TestEqual(TEXT("The hint uses the quickslot tint"), HintPanel->GetBrushColor(), SlotBorder->GetBrushColor());

	RangedWeapon->AttackProfile = Profile;
	if (!TestEqual(TEXT("The ranged weapon can be added"), Inventory->AddItem(RangedWeapon, 1), 1)) return false;
	const TArray<UASItemInstance*> Items = Inventory->GetItems();
	UASItemInstance* const* WeaponStack = Items.FindByPredicate([RangedWeapon](const UASItemInstance* Item)
	{
		return Item->GetItemDefinition() == RangedWeapon;
	});
	const auto* InventorySlot = FindFProperty<FIntProperty>(UASItemInstance::StaticClass(), TEXT("InventorySlot"));
	if (!TestTrue(TEXT("The weapon stack was added"), WeaponStack != nullptr)
		|| !TestTrue(TEXT("The replicated slot property is available"), InventorySlot != nullptr)) return false;
	// Seed the equipped slot that the HUD receives from inventory replication.
	InventorySlot->SetPropertyValue_InContainer(*WeaponStack, UASInventoryComponent::WeaponSlotIndex);
	UTexture2D* ShockIcon = Choices[2]->Icon.LoadSynchronous();
	UTexture2D* StandardIcon = Choices[0]->Icon.LoadSynchronous();
	if (!TestNotNull(TEXT("The shock icon loads"), ShockIcon) || !TestNotNull(TEXT("The standard icon loads"), StandardIcon)) return false;
	const FVector2D AuthoredIconSize = AmmoIcon->GetBrush().GetImageSize();
	Hud->SetInventory(Inventory);
	TestTrue(TEXT("The HUD displays the catalog's shortcut"),
		AmmoHint->GetText().ToString().Contains(Catalog->ShortcutKey.GetDisplayName().ToString()));
	TestTrue(TEXT("The HUD shows the current shock icon"), AmmoIcon->GetBrush().GetResourceObject() == ShockIcon);
	TestTrue(TEXT("Standard ammo can be selected again"), Inventory->TrySelectAmmo(Choices[0]));
	TestTrue(TEXT("Changing ammo updates the HUD icon"), AmmoIcon->GetBrush().GetResourceObject() == StandardIcon);
	TestEqual(TEXT("Changing ammo preserves the authored icon size"), FVector2D(AmmoIcon->GetBrush().GetImageSize()), AuthoredIconSize);
	TestTrue(TEXT("An attack retains its ammunition effect after a selection change"),
		FiredAttack.MakeBaseImpactContext().Element == EASElement::Light);
	TestTrue(TEXT("The recorded ammo can still be paid for"), Execution->CommitCost(FiredAttack));
	TestEqual(TEXT("The recorded ammo is consumed"), Inventory->GetItemCount(Choices[2]), 0);
	TestEqual(TEXT("The new selection is not consumed"), Inventory->GetItemCount(Choices[0]), 5);
	return true;
}

#endif
