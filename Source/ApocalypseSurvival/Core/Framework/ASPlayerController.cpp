#include "Core/Framework/ASPlayerController.h"

#include <Core/Input/ASInputTags.h>

#include "AbilitySystemGlobals.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "ApocalypseSurvival.h"
#include "Blueprint/AIBlueprintHelperLibrary.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Characters/Player/ASOverheadActivityComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Components/ASPlayerAttackMoveComponent.h"
#include "Core/Cheats/ASCheatManager.h"
#include "Core/Cheats/ASDeveloperAccess.h"
#include "Core/Combat/ASCombatDiagnostics.h"
#include "Core/Combat/ASElementTags.h"
#include "Engine/StreamableManager.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASClickMoveGoal.h"
#include "Core/Framework/ASClickMovePathFollowingComponent.h"
#include "Core/Framework/ASMoveCursorIndicator.h"
#include "Core/Framework/ASBossEncounter.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Input/ASInputConfig.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/UI/ASInGameMenuWidget.h"
#include "Core/Encyclopedia/ASEncyclopediaDiscoverySubsystem.h"
#include "Core/Encyclopedia/ASEncyclopediaWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "InputCoreTypes.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "Components/CapsuleComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "InputKeyEventArgs.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Abilities/ASGameplayAbility_CharacterPrimaryAttack.h"
#include "Skills/ASSkillTags.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "Items/Crafting/ASCraftingComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "MapSystem/Debug/ASZoneEventDebug.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "NavigationSystem.h"
#include "NiagaraSystem.h"
#include "Components/DecalComponent.h"
#include "Kismet/GameplayStatics.h"
#include "GAS/ASAbilityTags.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/UI/ViewModels/ASPlayerMenuTypes.h"
#include "Interaction/ASInteractable.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 MaxDamageNumbersPerBatch = 24;
}

void AASPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AmmoImpactVisualLoad) AmmoImpactVisualLoad->CancelHandle();
	AmmoImpactVisualLoad.Reset();
	ResetAmmoShortcut();
	ResetDamageNumberBatch();
	if (UASLocalSettingsSubsystem* Settings = DamageNumberSettings.Get())
	{
		Settings->OnDamageNumberModeChanged.RemoveAll(this);
	}
	DamageNumberSettings.Reset();
	ReleaseInGameMenuPause();
	if (ULocalPlayer* Local = GetLocalPlayer(); Local && Local->GetPlayerController(GetWorld()) == this)
	{
		if (UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>())
		{
			UI->CloseAllScreens(false);
			UI->CloseAllHUDs();
		}
	}
	if (IsLocalController())
	{
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Widgets, UUserWidget::StaticClass(), true);
		for (UUserWidget* Widget : Widgets)
		{
			if (Widget->GetOwningPlayer() == this) Widget->RemoveFromParent();
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AASPlayerController::PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel)
{
	ResetAmmoShortcut();
	ResetDamageNumberBatch();
	ReleaseInGameMenuPause();
	if (ULocalPlayer* Local = GetLocalPlayer(); Local && Local->GetPlayerController(GetWorld()) == this)
	{
		if (UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>())
		{
			UI->CloseAllScreens(false);
			UI->CloseAllHUDs();
		}
	}
	Super::PreClientTravel(PendingURL, TravelType, bIsSeamlessTravel);
}

void AASPlayerController::PostSeamlessTravel()
{
	ResetDamageNumberBatch();
	Super::PostSeamlessTravel();
}

AASPlayerController::AASPlayerController()
{
	PathFollowingComponent = CreateDefaultSubobject<UASClickMovePathFollowingComponent>(TEXT("PathFollowingComponent"));
	ItemInteractionComponent = CreateDefaultSubobject<UASItemInteractionComponent>(TEXT("ItemInteractionComponent"));
	InventoryComponent = CreateDefaultSubobject<UASInventoryComponent>(TEXT("InventoryComponent"));
	CraftingComponent = CreateDefaultSubobject<UASCraftingComponent>(TEXT("CraftingComponent"));
	AttackMoveComponent = CreateDefaultSubobject<UASPlayerAttackMoveComponent>(TEXT("AttackMoveComponent"));
	PlayerCameraManagerClass = AASPlayerCameraManager::StaticClass();
	InGameMenuWidgetClass = UASInGameMenuWidget::StaticClass();
	CheatClass = UASCheatManager::StaticClass();
	InGameMenuWidgetClass = UASInGameMenuWidget::StaticClass();

	bShowMouseCursor = true;
	DefaultMouseCursor = EMouseCursor::Default;
	QuickSlotActions.SetNum(UASInventoryComponent::QuickSlotCount);
}

void AASPlayerController::ToggleCrafting()
{
	if (bBossIntroInputBlocked || IsResultPhase() || IsInGameMenuOpen()) return;
	if (!CraftingComponent->IsCraftingOpen())
	{
		OnStop();
		OnMoveCompleted();
		ItemInteractionComponent->CloseLoot();
	}
	ItemInteractionComponent->CloseInventoryQuietly();
	CraftingComponent->ToggleCrafting();
}

bool AASPlayerController::PrepareForModuleMenu()
{
	if (!IsLocalController() || bBossIntroInputBlocked || IsResultPhase() || IsInGameMenuOpen()) return false;
	ResetGameplayInputForMenu();
	FlushPressedKeys();
	return true;
}

void AASPlayerController::ResetGameplayInputForMenu()
{
	ItemInteractionComponent->CloseInventory();
	CraftingComponent->CloseCrafting();
	ItemInteractionComponent->CloseLoot();
	OnMoveCompleted();
	OnStop();
	OnCameraCenterCompleted();
	bHasPendingAttackMoveRequest = false;
	if (UASAbilitySystemComponent* Abilities = GetPawnAbilitySystemComponent())
	{
		if (Abilities->HasMatchingGameplayTag(ASGameplayTags::State_Targeting)) Abilities->LocalInputCancel();
		if (AbilityInputConfig)
			for (const FASInputTagAction& Entry : AbilityInputConfig->AbilityInputActions)
				Abilities->AbilityInputTagReleased(Entry.InputTag);
	}
}

void AASPlayerController::ToggleInventory()
{
	if (bBossIntroInputBlocked || IsResultPhase() || IsInGameMenuOpen()) return;
	OnMoveCompleted();
	ItemInteractionComponent->ToggleInventory();
}

void AASPlayerController::ToggleQuestJournal()
{
	if (!IsLocalController() || bBossIntroInputBlocked || IsResultPhase() || IsInGameMenuOpen()) return;
	if (const ULocalPlayer* Local = GetLocalPlayer())
		if (const UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>(); UI && UI->HasOpenScreens()) return;
	OnMoveCompleted();
	if (ItemInteractionComponent->IsQuestJournalOpen()) ItemInteractionComponent->CloseInventory();
	else ItemInteractionComponent->OpenInventoryMenuTab(EASPlayerMenuTab::Quest);
}

void AASPlayerController::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	AttackMoveComponent->OnAttackRequested.AddUObject(this, &AASPlayerController::HandleAttackMoveRequest);

	// BeginPlay 가 아니라 여기서 연결한다. 클라이언트에서는 폰이 첫 복제 묶음에
	// 실려 와서 BeginPlay 보다 먼저 알림이 나갈 수 있기 때문이다.
	OnPossessedPawnChanged.AddDynamic(this, &AASPlayerController::HandlePossessedPawnChanged);
}

void AASPlayerController::HandlePossessedPawnChanged(APawn* PreviousPawn, APawn* NewPawn)
{
	ResetAmmoShortcut();
	OnMoveCompleted();
	PathFollowingComponent->AbortClickMove();
	ItemInteractionComponent->CloseInventory();
	CraftingComponent->CloseCrafting();
	AttackMoveComponent->CancelAttackMove();
	ItemInteractionComponent->CancelPendingInteraction();
	ItemInteractionComponent->CloseLoot();
	// 길찾기 컴포넌트는 자기가 움직일 폰의 이동 컴포넌트를 기억해 둬야 한다.
	// 엔진은 그 계기가 되는 알림(OnNewPawn)을 서버의 Possess 에서만 보낸다.
	// 클라이언트는 폰을 복제로 받기 때문에 알림이 오지 않고, 그대로 두면
	// "SimpleMove failed: movement not allowed" 로 이동이 전부 실패한다.
	// 이 알림은 서버와 클라이언트 양쪽에서 오므로 여기서 다시 찾게 한다.
	PathFollowingComponent->UpdateCachedComponents();

	// HUD 는 로컬 플레이어에게만 있다. 리슨 서버의 원격 플레이어 컨트롤러는 알리지 않는다.
	if (IsLocalController())
	{
		OnLocalPawnChanged.Broadcast(NewPawn);
	}
}

void AASPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	ASCombatDiagnostics::Record(this, TEXT("Input.Setup"));

	// 입력은 화면 앞에 사람이 있는 컨트롤러에만 건다.
	// 리슨 서버에는 다른 플레이어의 컨트롤러도 존재한다.
	if (!IsLocalPlayerController())
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		UASLocalSettingsSubsystem* Settings = GetLocalPlayer()->GetSubsystem<UASLocalSettingsSubsystem>();
		Subsystem->AddMappingContext(Settings ? Settings->GetRuntimeMappingContext(DefaultMappingContext) : DefaultMappingContext.Get(), 0);
	}

	UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(InputComponent);
	if (!IsValid(EnhancedInputComponent))
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("'%s' has no EnhancedInputComponent. Input will not be bound."), *GetNameSafe(this));
		return;
	}

	// Started 는 누른 순간 한 번, Triggered 는 누르고 있는 동안 매 프레임 온다.
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Started, this, &AASPlayerController::OnMoveStarted);
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AASPlayerController::OnMoveHeld);
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Completed, this, &AASPlayerController::OnMoveCompleted);
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Canceled, this, &AASPlayerController::OnMoveCompleted);
	EnhancedInputComponent->BindAction(StopAction, ETriggerEvent::Started, this, &AASPlayerController::OnStop);

	EnhancedInputComponent->BindAction(CameraLockToggleAction, ETriggerEvent::Started, this, &AASPlayerController::OnCameraLockToggled);
	EnhancedInputComponent->BindAction(CameraCenterAction, ETriggerEvent::Started, this, &AASPlayerController::OnCameraCenterStarted);
	EnhancedInputComponent->BindAction(CameraCenterAction, ETriggerEvent::Completed, this, &AASPlayerController::OnCameraCenterCompleted);
	EnhancedInputComponent->BindAction(CameraCenterAction, ETriggerEvent::Canceled, this, &AASPlayerController::OnCameraCenterCompleted);
	EnhancedInputComponent->BindAction(CameraZoomAction, ETriggerEvent::Triggered, this, &AASPlayerController::OnCameraZoom);
	if (ToggleMapAction)
	{
		EnhancedInputComponent->BindAction(ToggleMapAction, ETriggerEvent::Started, this, &AASPlayerController::OnToggleMap);
	}

	if (ToggleInventoryAction)
		EnhancedInputComponent->BindAction(ToggleInventoryAction, ETriggerEvent::Started, this, &ThisClass::ToggleInventory);
	if (ToggleItemNamesAction)
		EnhancedInputComponent->BindAction(ToggleItemNamesAction, ETriggerEvent::Started, this, &ThisClass::OnToggleItemNames);
	for (int32 Index = 0; Index < FMath::Min(QuickSlotActions.Num(), UASInventoryComponent::QuickSlotCount); ++Index)
	{
		if (QuickSlotActions[Index])
			EnhancedInputComponent->BindAction(QuickSlotActions[Index], ETriggerEvent::Started, this, &ThisClass::OnQuickSlotPressed, Index);
	}
	for (int32 Index = 0; Index < TeamViewActions.Num(); ++Index)
	{
		if (TeamViewActions[Index])
			EnhancedInputComponent->BindAction(TeamViewActions[Index], ETriggerEvent::Started, this, &ThisClass::OnTeamViewPressed, Index);
	}

	// 어빌리티 입력은 목록을 돌며 건다. 키마다 함수를 만들지 않고, 태그를 인자로 같이 넘긴다.
	// Started 는 누른 순간 한 번이라 "한 번 누름 = 한 번 발동"이 된다.
	if (IsValid(AbilityInputConfig))
	{
		for (const FASInputTagAction& Entry : AbilityInputConfig->AbilityInputActions)
		{
			if (!IsValid(Entry.InputAction) || !Entry.InputTag.IsValid())
			{
				continue;
			}

			EnhancedInputComponent->BindAction(Entry.InputAction, ETriggerEvent::Started, this, &AASPlayerController::OnAbilityInputPressed, Entry.InputTag);
			EnhancedInputComponent->BindAction(Entry.InputAction, ETriggerEvent::Completed, this, &AASPlayerController::OnAbilityInputReleased, Entry.InputTag);
			EnhancedInputComponent->BindAction(Entry.InputAction, ETriggerEvent::Canceled, this, &AASPlayerController::OnAbilityInputReleased, Entry.InputTag);
		}
	}
}

bool AASPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
#if !UE_BUILD_SHIPPING
	if (IsLocalController() && Params.Event == IE_Pressed && (Params.Key == EKeys::Zero || Params.Key == EKeys::NumPadZero))
	{
		UpdateHumanoidDistance(true);
	}
#endif
	if (bBossIntroInputBlocked)
	{
		ResetAmmoShortcut();
		return true;
	}
	const UASAmmoCatalog* AmmoSettings = InventoryComponent ? InventoryComponent->GetAmmoCatalog() : nullptr;
	if (IsLocalController() && AmmoSettings && AmmoSettings->ShortcutKey.IsValid()
		&& Params.Key == AmmoSettings->ShortcutKey && (AmmoKeyPressedAt >= 0 || CanUseAmmoShortcut()))
	{
		if (Params.Event == IE_Pressed && AmmoKeyPressedAt < 0) AmmoKeyPressedAt = FPlatformTime::Seconds();
		if (Params.Event == IE_Released && AmmoKeyPressedAt >= 0)
		{
			const bool bCycle = !bAmmoHoldProcessed && FPlatformTime::Seconds() - AmmoKeyPressedAt < AmmoSettings->HoldSeconds && CanUseAmmoShortcut();
			if (bAmmoHoldProcessed && CanUseAmmoShortcut()) ItemInteractionComponent->ConfirmAmmoWheel();
			ResetAmmoShortcut();
			if (bCycle) ItemInteractionComponent->RequestCycleAmmo();
		}
		return true;
	}
	if (ItemInteractionComponent && ItemInteractionComponent->IsAmmoWheelOpen())
	{
		if (Params.Key == EKeys::Escape && Params.Event == IE_Pressed) ItemInteractionComponent->CloseAmmoWheel();
		return true;
	}
	if (ULocalPlayer* Local = GetLocalPlayer(); Local && IsLocalController() && IsMenuShortcutKey(EASMenuShortcut::ToggleEncyclopedia, Params.Key))
	{
		if (Params.Event == IE_Pressed && !IsResultPhase())
		{
			auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
			if (UI && !UI->HasOpenScreens())
			{
				const auto Class = GetDefault<UASFrontendSettings>()->EncyclopediaWidgetClass.LoadSynchronous();
				if (Class)
				{
					ResetGameplayInputForMenu();
					FlushPressedKeys();
					UI->OpenScreen(UASEncyclopediaWidget::ScreenName, Class);
				}
			}
		}
		return true;
	}
	if (IsLocalController() && IsMenuShortcutKey(EASMenuShortcut::ToggleQuestJournal, Params.Key))
	{
		if (Params.Event == IE_Pressed) ToggleQuestJournal();
		return true;
	}
	if (IsLocalController() && IsCraftingToggleKey(Params.Key))
	{
		if (Params.Event == IE_Pressed) ToggleCrafting();
		return true;
	}
	if (IsLocalController() && Params.Key == EKeys::Escape && Params.Event == IE_Pressed && !IsResultPhase())
	{
		if (ItemInteractionComponent->IsLootOpen())
		{
			ItemInteractionComponent->CloseLoot();
			return true;
		}
		if (ItemInteractionComponent->IsInventoryOpen())
		{
			ItemInteractionComponent->CloseInventory();
			return true;
		}
		if (CraftingComponent->IsCraftingOpen())
		{
			CraftingComponent->CloseCrafting();
			return true;
		}
		ToggleInGameMenu();
		return true;
	}
	return Super::InputKey(Params);
}

bool AASPlayerController::CanUseAmmoShortcut() const
{
	if (!ItemInteractionComponent || !CraftingComponent || bBossIntroInputBlocked || IsResultPhase()
		|| IsInGameMenuOpen() || IsPawnCombatControlBlocked() || ItemInteractionComponent->IsInventoryOpen()
		|| ItemInteractionComponent->IsLootOpen() || CraftingComponent->IsCraftingOpen()
		|| !ItemInteractionComponent->HasSelectableRangedWeapon()) return false;
	const ULocalPlayer* Local = GetLocalPlayer();
	const auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	return Local && (!UI || !UI->HasOpenScreens());
}

void AASPlayerController::ResetAmmoShortcut()
{
	AmmoKeyPressedAt = -1;
	bAmmoHoldProcessed = false;
	if (ItemInteractionComponent) ItemInteractionComponent->CloseAmmoWheel();
}

void AASPlayerController::UpdateAmmoShortcut()
{
	if (AmmoKeyPressedAt < 0) return;
	const UASAmmoCatalog* AmmoSettings = InventoryComponent ? InventoryComponent->GetAmmoCatalog() : nullptr;
	if (!AmmoSettings || !CanUseAmmoShortcut() || (FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsActive()))
	{
		ResetAmmoShortcut();
		return;
	}
	if (!bAmmoHoldProcessed && FPlatformTime::Seconds() - AmmoKeyPressedAt >= AmmoSettings->HoldSeconds)
	{
		bAmmoHoldProcessed = true;
		if (ItemInteractionComponent->OpenAmmoWheel())
		{
			bHasBufferedPrimaryAttack = false;
			ResetGameplayInputForMenu();
		}
	}
}

TArray<FKey> AASPlayerController::GetMappedActionKeys(const UInputAction* Action) const
{
	TArray<FKey> Keys;
	if (!Action || !DefaultMappingContext) return Keys;
	const UASLocalSettingsSubsystem* Settings = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	const TArray<FEnhancedActionKeyMapping>& Mappings = DefaultMappingContext->GetMappings();
	for (int32 Index = 0; Index < Mappings.Num(); ++Index)
	{
		if (Mappings[Index].Action == Action)
			Keys.AddUnique(Settings ? Settings->GetMappedKey(DefaultMappingContext, Index) : Mappings[Index].Key);
	}
	return Keys;
}

FKey AASPlayerController::GetAbilityInputKey(FGameplayTag InputTag) const
{
	if (AbilityInputConfig)
		for (const auto& Entry : AbilityInputConfig->AbilityInputActions)
			if (Entry.InputTag == InputTag)
				for (const FKey& Key : GetMappedActionKeys(Entry.InputAction))
					if (Key.IsValid() && !Key.IsGamepadKey()) return Key;
	return FKey();
}

bool AASPlayerController::IsInventoryToggleKey(FKey Key) const
{
	return GetMappedActionKeys(ToggleInventoryAction).Contains(Key);
}

bool AASPlayerController::IsMoveInputKeyMapped(FKey Key) const
{
	return GetMappedActionKeys(MoveAction).Contains(Key);
}

bool AASPlayerController::IsCraftingToggleKey(FKey Key) const
{
	return IsMenuShortcutKey(EASMenuShortcut::ToggleCrafting, Key);
}

bool AASPlayerController::IsMenuShortcutKey(EASMenuShortcut ShortcutId, FKey Key) const
{
	const auto* Local = GetLocalPlayer();
	const auto* Settings = Local ? Local->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	const FKey Shortcut = Settings ? Settings->GetMenuShortcutKey(ShortcutId)
		: GetDefault<UASFrontendSettings>()->GetShortcutDefault(ShortcutId);
	return Key.IsValid() && Key == Shortcut;
}

FKey AASPlayerController::GetQuickSlotKey(int32 SlotIndex) const
{
	if (!QuickSlotActions.IsValidIndex(SlotIndex)) return FKey();
	for (const FKey& Key : GetMappedActionKeys(QuickSlotActions[SlotIndex]))
		if (Key.IsValid() && !Key.IsGamepadKey()) return Key;
	return FKey();
}

void AASPlayerController::OnQuickSlotPressed(int32 SlotIndex)
{
	if (bBossIntroInputBlocked || IsResultPhase() || IsInGameMenuOpen()
		|| CraftingComponent->IsCraftingOpen() || IsPawnCombatControlBlocked()) return;
	ItemInteractionComponent->ActivateSlotFromKey(SlotIndex);
}

void AASPlayerController::OnToggleItemNames()
{
	if (bBossIntroInputBlocked || IsResultPhase() || IsInGameMenuOpen()) return;
	ItemInteractionComponent->ToggleDroppedItemNames();
}

void AASPlayerController::OnAbilityInputPressed(const FGameplayTag InputTag)
{
	if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) return;
	if (CraftingComponent->IsCraftingOpen() || ItemInteractionComponent->IsInventoryOpen()) return;
	if (bBossIntroInputBlocked || IsResultPhase()) return;
	if (IsInGameMenuOpen()) return;
	if (IsPawnCombatControlBlocked()) return;
	// 현재 Ability Set에 장착된 일반 공격 GA 하나만 A 입력을 받는다.
	// Attack Move GA만 컴포넌트를 무장하며, Directional Attack은 이동·타깃 탐색을 전혀 시작하지 않는다.
	if (InputTag.MatchesTagExact(ASGameplayTags::InputTag_Attack_Prepare))
	{
		if (UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent())
		{
			const bool bWasTargeting = AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Targeting);
			if (bWasTargeting)
			{
				// 준비 입력을 다시 누르면 현재 어느 종류의 조준이든 취소한다.
				AttackMoveComponent->CancelAttackMove();
				AbilitySystemComponent->LocalInputCancel();
				return;
			}
			
			if (!IsPrimaryAttackReady())
			{
				// 공격 간격 중 A 입력: 곧 가능해지면 무장만 해 두고, 이어지는 좌클릭을 공격 명령으로 받는다.
				if (CanBufferPrimaryAttack() && HasAttackMovePrimaryAttack())
				{
					AttackMoveComponent->ArmAttackMove();
					ShowBufferedAttackIndicator();
				}
				return;
			}

			AbilitySystemComponent->AbilityInputTagPressed(InputTag);

			if (AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Targeting)
				&& !AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Targeting_DirectionalAttack))
			{
				// Attack Move GA가 실제로 조준 상태에 들어간 경우에만 이동 컴포넌트를 무장한다.
				AttackMoveComponent->ArmAttackMove();
			}
		}
		return;
	}

	// 좌클릭은 조준 확정이다. A를 누른 상태라면 이동 입력이 아니라 여기서
	// 공격 이동 대상 또는 투사체 방향을 기록한 뒤 기존 GAS 확정 흐름으로 넘긴다.
	if (InputTag.MatchesTagExact(ASGameplayTags::InputTag_Attack_Primary) && AttackMoveComponent->IsArmed())
	{
		UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent();

		// 맵 밖처럼 바닥이 없는 곳을 찍어도 어택땅(적 탐색)으로 처리한다.
		FVector AttackDestination;
		if (!GetCursorWorldLocation(AttackDestination) && !GetCursorPlaneLocation(AttackDestination))
		{
			AttackMoveComponent->CancelAttackMove();
			if (AbilitySystemComponent)
			{
				AbilitySystemComponent->LocalInputCancel();
			}
			return;
		}

		AttackMoveComponent->ConfirmAttackMove(AttackDestination);

		// 적을 아직 찾지 못한 공격 이동은 좌클릭 확정을 보류한다.
		// 컴포넌트가 이동 중 사거리 안의 적을 찾았을 때만 확정한다.
		if (AttackMoveComponent->HasActiveCommand())
		{
			// A 조준은 이번 좌클릭으로 끝난다. 적이 없어서 이동만 시작하더라도
			// 사거리 인디케이터를 남겨 두지 않는다.
			if (AbilitySystemComponent)
			{
				AbilitySystemComponent->LocalInputCancel();
			}
			return;
		}

		// 바로 공격할 대상이 정해지지 않았으면(자기 자신 클릭 등 제자리 도착) 허공 공격으로 넘기지 않는다.
		if (!bHasPendingAttackMoveRequest)
		{
			if (AbilitySystemComponent)
			{
				AbilitySystemComponent->LocalInputCancel();
			}
			return;
		}
	}
	else if (InputTag.MatchesTagExact(ASGameplayTags::InputTag_Attack_Primary)
		&& AttackMoveComponent->HasActiveCommand())
	{
		// 진행 중인 공격 이동에 다시 좌클릭하면 허공 공격으로 새지 않고 명령을 취소한다.
		AttackMoveComponent->CancelAttackMove();
		return;
	}

	if (UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent())
	{
		AbilitySystemComponent->AbilityInputTagPressed(InputTag);
	}
}

void AASPlayerController::OnAbilityInputReleased(const FGameplayTag InputTag)
{
	if (UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent())
	{
		AbilitySystemComponent->AbilityInputTagReleased(InputTag);
	}
}

void AASPlayerController::DebugEquipWeapon()
{
	for (const UASItemInstance* Item : InventoryComponent->GetItemInstances())
	{
		const UASItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
		if (IsValid(Definition) && Definition->ItemType == EASItemType::Weapon)
		{
			UE_LOG(LogTemp, Log, TEXT("[Equip] %s 장착 요청"), *Definition->DisplayName.ToString());
			ItemInteractionComponent->RequestEquipItem(Item->GetInstanceId());
			return;
		}
	}

	UE_LOG(LogTemp, Warning, TEXT("[Equip] 인벤토리에 무기가 없다. 상자에서 먼저 주워야 한다."));
}

void AASPlayerController::DebugUnequipWeapon()
{
	ItemInteractionComponent->RequestUnequipItem();
}

bool AASPlayerController::IsPawnDead() const
{
	const AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(GetPawn());
	return IsValid(PlayerCharacter) && PlayerCharacter->IsDead();
}

bool AASPlayerController::IsPawnCombatControlBlocked() const
{
	const UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent();
	return AbilitySystemComponent
		&& (AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Staggered)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_GrabThrown)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_WebBound)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_ItemUseLocked)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_HitLocked)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::Debuff_Element_Frozen));
}

bool AASPlayerController::IsMoveLockedByAttack() const
{
	if (!bLockMoveDuringAttack)
	{
		return false;
	}

	const UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent();
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Attacking);
}

bool AASPlayerController::IsAttackCancelableByMove() const
{
	if (!bLockMoveDuringAttack)
	{
		return false;
	}

	const UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent();
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_AttackCancelable);
}

namespace
{
	/** 지금 실행 중인 평타 어빌리티 인스턴스. 방향 공격(자식 클래스)도 포함한다. */
	UASGameplayAbility_CharacterPrimaryAttack* FindActivePrimaryAttack(UAbilitySystemComponent* AbilitySystemComponent)
	{
		if (!AbilitySystemComponent)
		{
			return nullptr;
		}

		for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
		{
			if (!Spec.IsActive())
			{
				continue;
			}

			UASGameplayAbility_CharacterPrimaryAttack* PrimaryAttack =
				Cast<UASGameplayAbility_CharacterPrimaryAttack>(Spec.GetPrimaryInstance());
			if (PrimaryAttack && PrimaryAttack->IsActive())
			{
				return PrimaryAttack;
			}
		}
		return nullptr;
	}
}

void AASPlayerController::CancelPrimaryAttackForMove()
{
	if (UASGameplayAbility_CharacterPrimaryAttack* PrimaryAttack = FindActivePrimaryAttack(GetPawnAbilitySystemComponent()))
	{
		PrimaryAttack->CancelForMove();
	}

	// 클라이언트는 자기 화면만 끝냈다. 서버 쪽 공격도 끝내야 다른 화면의 모션이 끊긴다.
	if (!HasAuthority())
	{
		ServerCancelPrimaryAttackForMove();
	}
}

void AASPlayerController::ServerCancelPrimaryAttackForMove_Implementation()
{
	if (UASGameplayAbility_CharacterPrimaryAttack* PrimaryAttack = FindActivePrimaryAttack(GetPawnAbilitySystemComponent()))
	{
		PrimaryAttack->CancelForMove();
	}
}

UASAbilitySystemComponent* AASPlayerController::GetPawnAbilitySystemComponent() const
{
	return Cast<UASAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetPawn()));
}

bool AASPlayerController::IsPrimaryAttackReady() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return true;
	}
	// 서버가 원격 클라이언트의 공격을 판단할 때만 네트워크 지연만큼 여유를 준다.
	const double Tolerance = (HasAuthority() && !IsLocalController()) ? ServerAttackIntervalTolerance : 0.0;
	return World->GetTimeSeconds() + Tolerance >= NextPrimaryAttackTime;
}

void AASPlayerController::StartPrimaryAttackCooldown(const float AttackInterval)
{
	if (const UWorld* World = GetWorld())
	{
		NextPrimaryAttackTime = World->GetTimeSeconds() + FMath::Max(0.01f, AttackInterval);
	}
}

bool AASPlayerController::CanBufferPrimaryAttack() const
{
	const UWorld* World = GetWorld();
	return World && NextPrimaryAttackTime - World->GetTimeSeconds() <= PrimaryAttackInputBufferTime;
}

void AASPlayerController::ClearBufferedPrimaryAttack()
{
	bHasBufferedPrimaryAttack = false;
	PendingAttackMoveTarget.Reset();
	PendingAttackMoveTargetLocation = FVector::ZeroVector;
	PendingAttackMoveMassTargetNetworkId = 0;
	bHasPendingAttackMoveRequest = false;
}

bool AASPlayerController::HasAttackMovePrimaryAttack() const
{
	const UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent();
	if (!AbilitySystemComponent)
	{
		return false;
	}
	for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
	{
		const UASGameplayAbility_CharacterPrimaryAttack* PrimaryAttack =
			Cast<UASGameplayAbility_CharacterPrimaryAttack>(Spec.Ability);
		if (PrimaryAttack && PrimaryAttack->IsAttackMoveAbility())
		{
			return true;
		}
	}
	return false;
}

void AASPlayerController::ShowBufferedAttackIndicator()
{
	HideBufferedAttackIndicator();

	APawn* ControlledPawn = GetPawn();
	const UASItemInstance* Weapon = InventoryComponent ? InventoryComponent->GetEquippedItem() : nullptr;
	const UASItemDefinition* Definition = Weapon ? Weapon->GetItemDefinition() : nullptr;
	if (!IsLocalController() || !IsValid(ControlledPawn) || !BufferedAttackIndicatorMaterial || !Definition)
	{
		return;
	}

	const float Range = AASPlayerCharacter::ResolveAttackRange(ControlledPawn, Definition);
	if (Range <= 0.0f)
	{
		return;
	}

	// 데칼은 X축 방향으로 투영한다. 아래를 보게 돌리고 Y·Z 반 크기를 사거리로 둬서 사거리 원이 되게 한다.
	BufferedAttackIndicator = UGameplayStatics::SpawnDecalAttached(
		BufferedAttackIndicatorMaterial,
		FVector(BufferedAttackIndicatorDepth, Range, Range),
		ControlledPawn->GetRootComponent(),
		NAME_None,
		FVector::ZeroVector,
		FRotator(-90.0f, 0.0f, 0.0f),
		EAttachLocation::KeepRelativeOffset);
}

void AASPlayerController::HideBufferedAttackIndicator()
{
	if (IsValid(BufferedAttackIndicator))
	{
		BufferedAttackIndicator->DestroyComponent();
	}
	BufferedAttackIndicator = nullptr;
}

void AASPlayerController::CancelMovementForCommittedAbility(const bool bKeepHeldMove)
{
	// 이 컨트롤러가 실제로 움직임을 지시한 로컬 폰에서만 기존 명령을 정리한다.
	// 원격 플레이어의 서버 컨트롤러까지 멈추게 하면 클라이언트 예측 이동과 경쟁할 수 있다.
	if (!IsLocalController())
	{
		return;
	}

	AttackMoveComponent->CancelAttackMove();
	if (bKeepHeldMove)
	{
		// 경로만 멈추고 우클릭 홀드는 살려 둔다. 커서 기록을 지워야 끝난 뒤 같은 자리라도 다시 길을 찾는다.
		Super::StopMovement();
		LastClickMoveCursor.Reset();
		return;
	}
	StopMovement();
}

void AASPlayerController::HandleAttackMoveRequest(const FASPrimaryAttackRequest& Request)
{
	if (IsPawnCombatControlBlocked())
	{
		return;
	}

	PendingAttackMoveTarget = Request.Target;
	PendingAttackMoveTargetLocation = Request.TargetLocation;
	PendingAttackMoveMassTargetNetworkId = Request.MassTargetNetworkId;
	bHasPendingAttackMoveRequest = true;
	if (!IsPrimaryAttackReady())
	{
		// 공격 간격 중이면 곧 가능해질 때만 저장했다가 PlayerTick에서 실행한다. 너무 이르면 명령을 버린다.
		if (CanBufferPrimaryAttack())
		{
			bHasBufferedPrimaryAttack = true;
		}
		else
		{
			ClearBufferedPrimaryAttack();
			AttackMoveComponent->CancelAttackMove();
		}
		return;
	}
	TryActivatePrimaryAttack();
}

bool AASPlayerController::ConsumeAttackMoveRequest(AActor*& OutTarget, FVector& OutTargetLocation,
	uint32& OutMassTargetNetworkId)
{
	if (!bHasPendingAttackMoveRequest)
	{
		return false;
	}

	OutTarget = PendingAttackMoveTarget.Get();
	OutTargetLocation = PendingAttackMoveTargetLocation;
	OutMassTargetNetworkId = PendingAttackMoveMassTargetNetworkId;
	PendingAttackMoveTarget.Reset();
	PendingAttackMoveTargetLocation = FVector::ZeroVector;
	PendingAttackMoveMassTargetNetworkId = 0;
	bHasPendingAttackMoveRequest = false;
	return true;
}

void AASPlayerController::TryActivatePrimaryAttack()
{
	if (IsPawnCombatControlBlocked())
	{
		return;
	}

	UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent();
	if (!AbilitySystemComponent)
	{
		return;
	}

	for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
	{
		const UASGameplayAbility_CharacterPrimaryAttack* PrimaryAttack =
			Cast<UASGameplayAbility_CharacterPrimaryAttack>(Spec.Ability);
		if (!Spec.IsActive() && PrimaryAttack && PrimaryAttack->IsAttackMoveAbility())
		{
			AbilitySystemComponent->TryActivateAbility(Spec.Handle);
			return;
		}
	}
}

void AASPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!IsLocalController() || !IsValid(LocalPlayer))
	{
		return;
	}

	PreloadAmmoImpactVisuals();
	if (UASLocalSettingsSubsystem* PreviousSettings = DamageNumberSettings.Get())
	{
		PreviousSettings->OnDamageNumberModeChanged.RemoveAll(this);
	}
	DamageNumberSettings = LocalPlayer->GetSubsystem<UASLocalSettingsSubsystem>();
	if (UASLocalSettingsSubsystem* Settings = DamageNumberSettings.Get())
	{
		Settings->OnDamageNumberModeChanged.AddUObject(this, &ThisClass::HandleLocalDamageNumberModeChanged);
		HandleLocalDamageNumberModeChanged(Settings->GetDamageNumberMode());
	}

#if !UE_BUILD_SHIPPING
	// 클라이언트에도 콘솔 명령 진입점을 만든다. 실제 상태 변경은 서버 RPC가 맡는다.
	EnableCheats();
#else
	ASDeveloperAccess::InitializeShippingCheats(*this);
#endif

	// 커서가 보이는 채로 플레이하고, 커서는 창 밖으로 나가면 안 된다.
	// 가장자리 스크롤은 커서가 테두리에서 멈춰야 동작하고,
	// 전투 중에 다른 창을 클릭하면 게임이 포커스를 잃는다.
	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);
}

void AASPlayerController::HandleLocalDamageNumberModeChanged(EASDamageNumberMode Mode)
{
	ServerSetDamageNumberMode(Mode);
}

void AASPlayerController::ServerSetDamageNumberMode_Implementation(EASDamageNumberMode Mode)
{
	if (!IsValidDamageNumberMode(Mode) || Mode == DamageNumberModeForDelivery)
	{
		return;
	}

	DamageNumberModeForDelivery = Mode;
	PendingDamageNumbers.RemoveAll([Mode](const FASDamageNumberEntry& Entry)
	{
		return !ShouldShowDamageNumber(Mode, Entry.bOwnDamage, Entry.bEnvironmental);
	});
}

void AASPlayerController::QueueDamageNumber(const FASDamageNumberEntry& Entry)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !ShouldShowDamageNumber(DamageNumberModeForDelivery, Entry.bOwnDamage, Entry.bEnvironmental))
	{
		return;
	}

	if (DamageNumberBatchTimer.IsValid() && DamageNumberBatchWorld.Get() != World)
	{
		ResetDamageNumberBatch();
	}

	PendingDamageNumbers.Add(Entry);
	if (!DamageNumberBatchTimer.IsValid())
	{
		DamageNumberBatchWorld = World;
		DamageNumberBatchTimer = World->GetTimerManager().SetTimerForNextTick(this, &ThisClass::FlushDamageNumberBatch);
	}
}

void AASPlayerController::FlushDamageNumberBatch()
{
	DamageNumberBatchTimer.Invalidate();
	const bool bSameWorld = DamageNumberBatchWorld.Get() == GetWorld();
	DamageNumberBatchWorld.Reset();

	TArray<FASDamageNumberEntry> Entries = MoveTemp(PendingDamageNumbers);
	if (!bSameWorld || Entries.IsEmpty())
	{
		return;
	}

	if (GetLocalPlayer())
	{
		ClientReceiveDamageNumbers_Implementation(Entries);
	}
	else if (GetNetConnection())
	{
		if (Entries.Num() <= MaxDamageNumbersPerBatch)
		{
			ClientReceiveDamageNumbers(Entries);
			return;
		}

		TArray<FASDamageNumberEntry> Batch;
		Batch.Reserve(MaxDamageNumbersPerBatch);
		for (int32 StartIndex = 0; StartIndex < Entries.Num();)
		{
			const int32 Count = FMath::Min(MaxDamageNumbersPerBatch, Entries.Num() - StartIndex);
			Batch.Reset();
			Batch.Append(Entries.GetData() + StartIndex, Count);
			ClientReceiveDamageNumbers(Batch);
			StartIndex += Count;
		}
	}
}

void AASPlayerController::ResetDamageNumberBatch()
{
	UWorld* World = DamageNumberBatchWorld.Get();
	if (!World)
	{
		World = GetWorld();
	}
	if (World && DamageNumberBatchTimer.IsValid())
	{
		World->GetTimerManager().ClearTimer(DamageNumberBatchTimer);
	}
	DamageNumberBatchTimer.Invalidate();
	DamageNumberBatchWorld.Reset();
	PendingDamageNumbers.Reset();
}

void AASPlayerController::ClientReceiveDamageNumbers_Implementation(const TArray<FASDamageNumberEntry>& Entries)
{
	if (!GetLocalPlayer() || !OnDamageNumberBatch.IsBound())
	{
		return;
	}

	const UASLocalSettingsSubsystem* Settings = DamageNumberSettings.Get();
	const EASDamageNumberMode Mode = Settings ? Settings->GetDamageNumberMode() : EASDamageNumberMode::OwnOnly;
	const TArray<FASDamageNumberEntry> VisibleEntries = Entries.FilterByPredicate([Mode](const FASDamageNumberEntry& Entry)
	{
		return ShouldShowDamageNumber(Mode, Entry.bOwnDamage, Entry.bEnvironmental);
	});
	if (!VisibleEntries.IsEmpty())
	{
		OnDamageNumberBatch.Broadcast(VisibleEntries);
	}
}

void AASPlayerController::ServerDebugGod_Implementation()
{
	if (!ASDeveloperAccess::CanUseGameplayCommands(this)) return;
	if (AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(GetPawn()))
	{
		PlayerCharacter->ToggleDebugInvulnerability();
	}
	else
	{
		ClientMessage(TEXT("[DebugGod] No player character is possessed."));
	}
}

void AASPlayerController::ServerDebugNoDamage_Implementation()
{
	if (!ASDeveloperAccess::CanUseGameplayCommands(this)) return;
	AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(GetPawn());
	if (!PlayerCharacter || !PlayerCharacter->GetAbilitySystemComponent())
	{
		ClientMessage(TEXT("[DebugNoDamage] Player character or AbilitySystemComponent is not ready."));
		return;
	}

	const bool bEnabled = PlayerCharacter->ToggleDebugNoDamage();
	const FString Message = bEnabled ? TEXT("[DebugNoDamage] ON") : TEXT("[DebugNoDamage] OFF");
	UE_LOG(LogTemp, Log, TEXT("%s: %s"), *GetNameSafe(PlayerCharacter), *Message);
	ClientMessage(Message);
}

void AASPlayerController::ServerDebugBossPattern_Implementation(FName Pattern, FName BossActorName)
{
	UASCheatManager::HandleBossPatternCommand(this, Pattern, BossActorName);
}

void AASPlayerController::ServerDebugSkipPhase_Implementation()
{
	if (!ASDeveloperAccess::CanUseGameplayCommands(this)) return;
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->DebugSkipPhase();
	}
}

void AASPlayerController::ServerDebugKillBoss_Implementation()
{
	if (!ASDeveloperAccess::CanUseGameplayCommands(this)) return;
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->DebugKillBoss();
	}
}

void AASPlayerController::ServerDebugStartZoneEvent_Implementation(FName EventId)
{
#if !UE_BUILD_SHIPPING
	if (!ASDeveloperAccess::CanUseGameplayCommands(this)) return;
	ClientDebugZoneEventResult(ASZoneEventDebug::StartInPlayerZone(*this, EventId));
#endif
}

void AASPlayerController::ServerDebugStopZoneEvents_Implementation()
{
#if !UE_BUILD_SHIPPING
	if (!ASDeveloperAccess::CanUseGameplayCommands(this)) return;
	ClientDebugZoneEventResult(ASZoneEventDebug::StopInPlayerZone(*this));
#endif
}

void AASPlayerController::ServerDebugSetZoneDanger_Implementation(int32 DangerLevel)
{
#if !UE_BUILD_SHIPPING
	if (!ASDeveloperAccess::CanUseGameplayCommands(this)) return;
	ClientDebugZoneEventResult(ASZoneEventDebug::SetDangerInPlayerZone(*this, DangerLevel));
#endif
}

void AASPlayerController::ClientDebugZoneEventResult_Implementation(const FText& Message)
{
#if !UE_BUILD_SHIPPING
	OnDebugZoneEventResult.Broadcast(Message);
	ClientMessage(Message.ToString());
#endif
}

void AASPlayerController::ServerDebugDayNightTimer_Implementation(FName Mode)
{
	UASCheatManager::HandleDayNightTimerCommand(this, Mode);
}

void AASPlayerController::ServerDebugGiveWeapon_Implementation(FName WeaponName)
{
	UASCheatManager::GiveWeaponToPlayer(this, WeaponName);
}

void AASPlayerController::ServerDebugGiveItem_Implementation(FName ItemName, int32 Quantity)
{
	UASCheatManager::GiveItemToPlayer(this, ItemName, Quantity);
}

void AASPlayerController::ServerDebugRelic_Implementation(FName Action, FName RelicId, int32 Value)
{
	UASCheatManager::HandleRelicCommand(this, Action, RelicId, Value);
}

void AASPlayerController::ServerDebugSkill_Implementation(FName Action, int32 Value)
{
	UASCheatManager::HandleSkillCommand(this, Action, Value);
}

void AASPlayerController::PlayerTick(const float DeltaTime)
{
	UpdateAmmoShortcut();
	UpdateOverheadActivity();
	UpdateLocalViewTarget();
	if (const ULocalPlayer* Local = GetLocalPlayer(); Local && IsValid(GetPawn()) && !IsInState(NAME_Spectating))
	{
		if (auto* Discoveries = Local->GetSubsystem<UASEncyclopediaDiscoverySubsystem>())
			Discoveries->UpdateEncounters(*GetPawn(), DeltaTime);
	}
	if (bBossIntroInputBlocked) return;
	Super::PlayerTick(DeltaTime);
	if (ItemInteractionComponent && ItemInteractionComponent->IsAmmoWheelOpen()) return;

	// 공격 간격 중에 저장해 둔 공격을 가능해지는 순간 실행한다.
	if (bHasBufferedPrimaryAttack && IsPrimaryAttackReady())
	{
		bHasBufferedPrimaryAttack = false;
		TryActivatePrimaryAttack();
	}
	// 선입력 사거리 표시는 무장이 끝나면(좌클릭 확정·취소·공격 시작) 지운다.
	if (BufferedAttackIndicator && !AttackMoveComponent->IsArmed())
	{
		HideBufferedAttackIndicator();
	}
	if (const ULocalPlayer* Local = GetLocalPlayer())
		if (const auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>(); UI && UI->HasOpenScreens()) return;
	if (IsResultPhase())
	{
		ItemInteractionComponent->CloseInventory();
		CraftingComponent->CloseCrafting();
		if (IsInGameMenuOpen()) CloseInGameMenu();
		return;
	}
	if (IsInGameMenuOpen())
	{
		return;
	}

	if (!CraftingComponent->IsCraftingOpen() && !ItemInteractionComponent->IsInventoryOpen()) UpdateCameraEdgeScroll(DeltaTime);
}

void AASPlayerController::ServerRequestSpectatePlayer_Implementation(APlayerState* Target)
{
	if (AASGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AASGameMode>() : nullptr)
	{
		GameMode->SpectatePlayer(this, Target);
	}
}

void AASPlayerController::WatchSpectateTargetCooldowns(AActor* Target)
{
	if (!HasAuthority()) return;
	StopWatchingSpectateCooldowns();
	ClientClearSpectateCooldowns();

	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target);
	if (!TargetASC) return;

	// 관전 대상이 가진 어빌리티들의 쿨타임 태그만 모은다. 서버에는 스펙이 모두 있다.
	for (const FGameplayAbilitySpec& Spec : TargetASC->GetActivatableAbilities())
	{
		if (const FGameplayTagContainer* AbilityCooldownTags = Spec.Ability ? Spec.Ability->GetCooldownTags() : nullptr)
		{
			WatchedCooldownTags.AppendTags(*AbilityCooldownTags);
		}
	}
	if (WatchedCooldownTags.IsEmpty()) return;

	WatchedCooldownASC = TargetASC;
	WatchedEffectAddedHandle = TargetASC->OnActiveGameplayEffectAddedDelegateToSelf.AddUObject(this, &ThisClass::HandleWatchedEffectAdded);
	WatchedEffectRemovedHandle = TargetASC->OnAnyGameplayEffectRemovedDelegate().AddUObject(this, &ThisClass::HandleWatchedEffectRemoved);

	// 이미 돌고 있는 쿨타임을 한 번에 보낸다
	const float Now = GetWorld()->GetTimeSeconds();
	const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(WatchedCooldownTags);
	for (const FActiveGameplayEffectHandle& Handle : TargetASC->GetActiveEffects(Query))
	{
		const FActiveGameplayEffect* Effect = TargetASC->GetActiveGameplayEffect(Handle);
		if (!Effect || Effect->GetDuration() <= 0.0f) continue;
		FGameplayTagContainer Granted;
		Effect->Spec.GetAllGrantedTags(Granted);
		const float Elapsed = Effect->GetDuration() - Effect->GetTimeRemaining(Now);
		ClientSetSpectateCooldown(Granted.Filter(WatchedCooldownTags), Now - Elapsed, Effect->GetDuration());
	}
}

void AASPlayerController::StopWatchingSpectateCooldowns()
{
	if (UAbilitySystemComponent* ASC = WatchedCooldownASC.Get())
	{
		ASC->OnActiveGameplayEffectAddedDelegateToSelf.Remove(WatchedEffectAddedHandle);
		ASC->OnAnyGameplayEffectRemovedDelegate().Remove(WatchedEffectRemovedHandle);
	}
	WatchedCooldownASC.Reset();
	WatchedCooldownTags.Reset();
	WatchedEffectAddedHandle.Reset();
	WatchedEffectRemovedHandle.Reset();
}

void AASPlayerController::HandleWatchedEffectAdded(UAbilitySystemComponent* TargetASC, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	FGameplayTagContainer Granted;
	Spec.GetAllGrantedTags(Granted);
	const FGameplayTagContainer CooldownTags = Granted.Filter(WatchedCooldownTags);
	// 쿨감은 GE 를 만들 때 지속시간에 이미 반영되어 있다
	if (CooldownTags.IsEmpty() || Spec.GetDuration() <= 0.0f) return;
	ClientSetSpectateCooldown(CooldownTags, GetWorld()->GetTimeSeconds(), Spec.GetDuration());
}

void AASPlayerController::HandleWatchedEffectRemoved(const FActiveGameplayEffect& Effect)
{
	FGameplayTagContainer Granted;
	Effect.Spec.GetAllGrantedTags(Granted);
	const FGameplayTagContainer CooldownTags = Granted.Filter(WatchedCooldownTags);
	if (!CooldownTags.IsEmpty()) ClientSetSpectateCooldown(CooldownTags, 0.0, 0.0f);
}

void AASPlayerController::ClientSetSpectateCooldown_Implementation(const FGameplayTagContainer& CooldownTags, double StartServerTime, float CooldownDuration)
{
	SpectateCooldowns.RemoveAll([&CooldownTags](const FASSpectateCooldown& Entry)
	{
		return Entry.CooldownTags.HasAny(CooldownTags);
	});
	if (CooldownDuration > 0.0f)
	{
		SpectateCooldowns.Add({CooldownTags, StartServerTime, CooldownDuration});
	}
}

void AASPlayerController::ClientClearSpectateCooldowns_Implementation()
{
	SpectateCooldowns.Reset();
}

float AASPlayerController::GetSpectateCooldownPercent(const FGameplayTagContainer& CooldownTags) const
{
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!GameState) return 0.0f;
	// 서버와 같은 시계로 계산해야 본인 HUD 와 같은 진행률이 나온다
	const double Now = GameState->GetServerWorldTimeSeconds();
	float Percent = 0.0f;
	for (const FASSpectateCooldown& Entry : SpectateCooldowns)
	{
		if (!Entry.CooldownTags.HasAny(CooldownTags)) continue;
		const double Remaining = Entry.StartServerTime + Entry.Duration - Now;
		Percent = FMath::Max(Percent, static_cast<float>(FMath::Clamp(Remaining / Entry.Duration, 0.0, 1.0)));
	}
	return Percent;
}

void AASPlayerController::UpdateLocalViewTarget()
{
	if (!IsLocalController()) return;
	// 빙의 전에는 뷰 타깃이 컨트롤러 자신이라 알리지 않는다.
	AActor* ViewTarget = GetViewTarget();
	if (!IsValid(ViewTarget) || ViewTarget == this || ViewTarget == LastLocalViewTarget.Get()) return;
	LastLocalViewTarget = ViewTarget;
	OnLocalViewTargetChanged.Broadcast(ViewTarget);
}

void AASPlayerController::UpdateOverheadActivity()
{
	if (!IsLocalController()) return;
	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn))
	{
		LastOverheadActivityPawn.Reset();
		LastOverheadActivity = EASOverheadActivity::None;
		return;
	}

	const EASOverheadActivity CurrentActivity = ItemInteractionComponent && ItemInteractionComponent->IsInventoryOpen()
		? EASOverheadActivity::Inventory
		: CraftingComponent && CraftingComponent->IsCraftingOpen()
			? EASOverheadActivity::Crafting : EASOverheadActivity::None;
	const bool bPawnChanged = LastOverheadActivityPawn.Get() != ControlledPawn;
	if (!bPawnChanged && LastOverheadActivity == CurrentActivity) return;

	if (AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(ControlledPawn))
		if (UASOverheadActivityComponent* Activity = PlayerCharacter->GetOverheadActivityComponent())
			Activity->ServerSetActivity(CurrentActivity);
	LastOverheadActivityPawn = ControlledPawn;
	LastOverheadActivity = CurrentActivity;
}

bool AASPlayerController::IsInGameMenuOpen() const
{
	const ULocalPlayer* Local = GetLocalPlayer();
	const UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	return UI && UI->GetScreen(TEXT("InGameMenu"));
}

bool AASPlayerController::IsResultPhase() const
{
	const AASGameState* State = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	return State && (State->GetCurrentPhase() == EGamePhase::Victory || State->GetCurrentPhase() == EGamePhase::Defeat);
}

void AASPlayerController::ToggleInGameMenu()
{
	if (bBossIntroInputBlocked) return;
	if (!IsLocalController()) return;
	ULocalPlayer* Local = GetLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	if (UASInGameMenuWidget* Menu = Cast<UASInGameMenuWidget>(UI->GetScreen(TEXT("InGameMenu"))))
	{
		Menu->HandleEscape();
		return;
	}
	if (IsResultPhase() || !InGameMenuWidgetClass) return;
	ResetGameplayInputForMenu();
	UASInGameMenuWidget* Menu = Cast<UASInGameMenuWidget>(UI->OpenScreen(TEXT("InGameMenu"), InGameMenuWidgetClass, 20));
	if (!Menu) return;
	Menu->FocusCurrentPage();
	// 솔로일 때만 실제로 멈춘다. 이미 다른 이유(보스 연출 등)로 멈춰 있으면 건드리지 않는다.
	if (CanPauseForInGameMenu() && !IsPaused())
	{
		bPausedByInGameMenu = SetPause(true);
	}
}

bool AASPlayerController::CanPauseForInGameMenu() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client && World->GetNumPlayerControllers() == 1;
}

void AASPlayerController::ReleaseInGameMenuPause()
{
	if (!bPausedByInGameMenu) return;
	bPausedByInGameMenu = false;
	SetPause(false);
}

void AASPlayerController::CloseInGameMenu()
{
	if (!IsLocalController()) return;
	ReleaseInGameMenuPause();
	if (ULocalPlayer* Local = GetLocalPlayer())
	{
		// The result screen owns focus once the match has ended.
		if (UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>())
		{
			UI->CloseScreen(TEXT("InGameMenu"), !IsResultPhase());
		}
	}
}

AASPlayerCameraManager* AASPlayerController::GetASPlayerCameraManager() const
{
	return Cast<AASPlayerCameraManager>(PlayerCameraManager);
}

bool AASPlayerController::CanFocusCameraOnPlayer(const APlayerState* Target) const
{
	const AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager();
	return IsValid(Target) && IsValid(Target->GetPawn()) && !IsCameraInputBlockedByUI()
		&& IsValid(CameraManager) && CameraManager->CanSetFreeFocus();
}

bool AASPlayerController::FocusCameraOnPlayer(const APlayerState* Target)
{
	if (!CanFocusCameraOnPlayer(Target))
	{
		return false;
	}
	return GetASPlayerCameraManager()->SetFreeFocusLocation(Target->GetPawn()->GetActorLocation());
}

namespace ASPlayerControllerPrivate
{
	// 이동 키를 누르고 있을 때, 커서가 마지막 명령 지점에서 이만큼(cm) 이상 움직여야 새 목적지로 바꾼다.
	constexpr float HeldRetargetDistance = 30.0f;
	// 목적지가 발에서 이만큼(cm) 안이면 걸어갈 필요 없이 그쪽을 보기만 한다.
	constexpr float AlreadyThereDistance = 10.0f;

	// 커서 광선 하나가 지나칠 수 있는 부품 수. 건물 하나가 벽, 창, 지붕 부품 여러 개라서 넉넉히 둔다.
	constexpr int32 MaxCursorHits = 64;
	// 가로와 세로가 모두 이만큼(반 크기, cm)을 넘는 충돌체는 땅으로 본다(지면 충돌 판, 랜드스케이프 조각).
	constexpr double GroundMinHalfSize = 2500.0;

	bool IsGroundSized(const UPrimitiveComponent* Component)
	{
		if (!Component)
		{
			return false;
		}
		const FVector Extent = Component->Bounds.BoxExtent;
		return Extent.X >= GroundMinHalfSize && Extent.Y >= GroundMinHalfSize;
	}

	// 1(기본): 커서 광선이 바닥으로 표시된 면에 닿으면 거기서 멈춘다. 0: 큰 충돌체에서만 멈추는 예전 규칙만 쓴다(비교 검사, 문제 시 되돌리기).
	TAutoConsoleVariable<int32> CVarCursorStopAtMarkedGround(
		TEXT("as.Cursor.StopAtMarkedGround"), 1,
		TEXT("1: the cursor ray stops at marked ground (landscape, surfaces that block the TelegraphGround channel). 0: only at ground-sized colliders."));

	/**
	 * 바닥으로 표시된 면인가: 랜드스케이프, 또는 바닥 채널(TelegraphGround)을 막는 면(WalkableGround 프리셋)의 윗면.
	 * 지붕과 벽은 표시가 없으므로 지금처럼 지나친다. 예고선의 바닥 메시 목록(GroundMeshPackagePrefixes)은 쓰지 않는다:
	 * 그 목록에는 2층 바닥으로도 쓰인 메시가 있어, 거기서 멈추면 건물 위를 찍었을 때 땅으로 내려가지 못한다.
	 * 이 규칙이 없으면 랜드스케이프 조각이 50 m 보다 작은 맵(Map_Ruins3: 약 46 m)에서 광선이 땅을 뚫고 내려가
	 * 땅 밑에 묻힌 충돌체나, 다리·단 위 바닥 아래의 땅을 가리킨다(조준점과 클릭 지점이 화면의 커서에서 밀린다).
	 */
	bool IsMarkedGround(const FHitResult& Hit)
	{
		const UPrimitiveComponent* Component = Hit.GetComponent();
		if (!Component)
		{
			return false;
		}
		// 랜드스케이프는 가파른 면도 땅이다(뚫고 내려가지 않는다).
		if (Component->IsA<ULandscapeHeightfieldCollisionComponent>())
		{
			return true;
		}
		return Hit.ImpactNormal.Z > 0.5
			&& Component->GetCollisionResponseToChannel(FASMonsterIndicatorGroundProjection::GroundTraceChannel) == ECR_Block;
	}
}

/**
 * 커서 광선에 걸리는 것을 가까운 것부터 차례로 Visit 에 넘긴다.
 * Visit 가 true 를 돌려주거나 가릴 수 없는 땅에 닿으면 탐색을 멈춘다.
 */
bool AASPlayerController::ForEachCursorHit(TFunctionRef<bool(const FHitResult&)> Visit,
	TOptional<double> GroundMoveFloorMaxZ, const bool bPassMarkedGround) const
{
	FVector Origin;
	FVector Direction;
	return DeprojectMousePositionToWorld(Origin, Direction)
		&& ForEachRayHit(Origin, Direction, Visit, GroundMoveFloorMaxZ, bPassMarkedGround);
}

bool AASPlayerController::ForEachRayHit(const FVector& Origin, const FVector& Direction,
	TFunctionRef<bool(const FHitResult&)> Visit, TOptional<double> GroundMoveFloorMaxZ, const bool bPassMarkedGround) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const bool bStopAtMarkedGround = !bPassMarkedGround
		&& ASPlayerControllerPrivate::CVarCursorStopAtMarkedGround.GetValueOnGameThread() != 0;
	const FVector End = Origin + Direction * HitResultTraceDistance;
	FCollisionQueryParams Params(FName(TEXT("ASCursorTrace")), true);
	for (int32 Index = 0; Index < ASPlayerControllerPrivate::MaxCursorHits; ++Index)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Origin, End, CursorTraceChannel, Params))
		{
			return false;
		}
		if (Visit(Hit))
		{
			return true;
		}
		const UPrimitiveComponent* HitComponent = Hit.GetComponent();
		// A large roof can occlude ground. Ground movement has already tested the hit for a walkable surface.
		const bool bStopAtLargeHit = !GroundMoveFloorMaxZ.IsSet()
			|| (Hit.ImpactNormal.Z > 0.5 && Hit.ImpactPoint.Z <= GroundMoveFloorMaxZ.GetValue());
		if (!HitComponent || (bStopAtLargeHit && ASPlayerControllerPrivate::IsGroundSized(HitComponent))
			|| (bStopAtMarkedGround && ASPlayerControllerPrivate::IsMarkedGround(Hit)))
		{
			return false;
		}
		Params.AddIgnoredComponent(HitComponent);
	}
	return false;
}

bool AASPlayerController::GetCursorWorldLocation(FVector& OutLocation) const
{
	// 커서가 놓인 자리의 땅. 광선이 지나는 건물, 지붕, 소품은 모두 지나치고 땅(바닥 표시가 된 면, 큰 지면)에 닿은 곳을 쓴다.
	// 그래서 조준점과 스킬 표시가 화면의 커서 바로 아래 땅에 놓인다(건물 벽을 찍어도 벽 높이만큼 밀리지 않는다).
	bool bHit = false;
	ForEachCursorHit([&](const FHitResult& Hit)
	{
		OutLocation = Hit.Location;
		bHit = true;
		return false;
	});
	return bHit;
}

bool AASPlayerController::GetGroundLocationOnRay(const FVector& Origin, const FVector& Direction, FVector& OutLocation,
	const bool bPassMarkedGround) const
{
	bool bHit = false;
	ForEachRayHit(Origin, Direction.GetSafeNormal(), [&](const FHitResult& Hit)
	{
		OutLocation = Hit.Location;
		bHit = true;
		return false;
	}, {}, bPassMarkedGround);
	return bHit;
}

/**
 * 클릭 지점을 우클릭 이동의 목적지로 바꾼다. Click 은 바닥 표시에서 멈춘 지점이다.
 * 그 면이 걸을 수 없는 곳(들어갈 수 없는 건물의 단 위 바닥, 가파른 비탈)이고 걷는 땅과 높이 차가 크면 ResolveGoal 이
 * 근처의 걸을 수 있는 곳을 찾지 못한다(수직 범위가 좁다). 그때는 광선이 가장 안쪽에 닿은 곳(GetInnermost: 표시된 바닥에서
 * 멈추지 않는 예전 판정)으로 한 번 더 찾는다. 그래서 건물 위를 찍으면 전과 같이 그 건물에서 가장 가까운 걸을 수 있는 곳으로 간다.
 */
bool AASPlayerController::ResolveMoveGoal(const ACharacter& MovingCharacter, const FVector& Click,
	TFunctionRef<bool(FVector&)> GetInnermost, ASClickMove::FGoal& OutGoal) const
{
	if (ASClickMove::ResolveGoal(MovingCharacter, *this, Click, OutGoal))
	{
		return true;
	}
	FVector Innermost;
	return GetInnermost(Innermost) && !Innermost.Equals(Click, 1.0)
		&& ASClickMove::ResolveGoal(MovingCharacter, *this, Innermost, OutGoal);
}

bool AASPlayerController::DebugResolveMoveOnRay(const FVector& Origin, const FVector& Direction, FVector& OutClick,
	FVector& OutGoal) const
{
	const ACharacter* ControlledCharacter = GetCharacter();
	ASClickMove::FGoal Goal;
	if (!ControlledCharacter || !GetGroundLocationOnRay(Origin, Direction, OutClick)
		|| !ResolveMoveGoal(*ControlledCharacter, OutClick, [&](FVector& Innermost)
		{
			return GetGroundLocationOnRay(Origin, Direction, Innermost, true);
		}, Goal))
	{
		return false;
	}
	OutGoal = Goal.Location;
	return true;
}

/**
 * 커서 위치로 클릭 이동한다. (롤·스타크래프트 방식)
 *
 *  - 목적지는 ASClickMove::ResolveGoal 이 정한다: 클릭 지점, 걸을 수 없으면 가장 가까운 걸을 수 있는 곳,
 *    길이 없으면 갈 수 있는 곳 중 클릭에 가장 가까운 곳.
 *  - 이동과 몬스터 회피는 UASClickMovePathFollowingComponent 가 한다.
 *  - 캐릭터 가까이(MinMoveDistance)를 찍으면 걷지 않고 그쪽으로 몸만 돌린다.
 *  - 누르고 있으면 HeldMoveInterval 마다 커서를 다시 보고, 커서가 충분히 움직였을 때만 목적지를 바꾼다.
 *  - 갈 곳을 찾지 못한 클릭은 무시한다(진행 중인 이동은 그대로).
 */
void AASPlayerController::MoveTowardCursor(bool bInitialClick)
{
	using namespace ASPlayerControllerPrivate;
	UWorld* World = GetWorld();
	ACharacter* ControlledCharacter = GetCharacter();
	if (!World || !IsLocalController() || !IsValid(ControlledCharacter) || bBossIntroInputBlocked || IsResultPhase()
	|| IsPawnCombatControlBlocked() || IsMoveLockedByAttack())
	{
		return;
	}
	UCharacterMovementComponent* Movement = ControlledCharacter->GetCharacterMovement();
	if (!Movement)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	if (!bInitialClick && Now < NextGroundMoveUpdateTime)
	{
		return;
	}
	NextGroundMoveUpdateTime = Now + HeldMoveInterval;

	// 커서 아래 땅. 건물·지붕은 지나치고 바닥을 찾는다. 바닥이 없으면(맵 밖) 캐릭터 높이 평면을 쓴다.
	FVector Cursor;
	if (!GetCursorWorldLocation(Cursor) && !GetCursorPlaneLocation(Cursor))
	{
		return;
	}

	// 누르고 있는 중이면, 커서가 거의 그대로일 때 진행 중인 명령을 유지한다.
	if (!bInitialClick && LastClickMoveCursor.IsSet()
		&& FVector::DistSquared2D(Cursor, LastClickMoveCursor.GetValue()) < FMath::Square(HeldRetargetDistance))
	{
		return;
	}
	LastClickMoveCursor = Cursor;

	const FVector Feet = ControlledCharacter->GetNavAgentLocation();
	const auto TurnToward = [&](const FVector& Point)
	{
		AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(ControlledCharacter);
		const FVector Direction = (Point - Feet).GetSafeNormal2D();
		if (!PlayerCharacter || Direction.IsNearlyZero() || !Movement->IsMovingOnGround())
		{
			return;
		}
		// 경로만 멈춘다(우리 StopMovement 는 홀드까지 멈추므로 부모 것을 부른다).
		Super::StopMovement();
		const float TargetYaw = Direction.Rotation().Yaw;
		PlayerCharacter->TurnToYaw(TargetYaw);
		if (!HasAuthority())
		{
			PlayerCharacter->ServerTurnToYaw(TargetYaw);
		}
	};

	// 캐릭터 바로 옆 클릭: 걷지 않고 몸만 돌린다.
	if (FVector::DistSquared2D(Cursor, Feet) < FMath::Square(MinMoveDistance))
	{
		TurnToward(Cursor);
		return;
	}

	ASClickMove::FGoal Goal;
	if (!PathFollowingComponent->IsPathFollowingAllowed()
		|| !ResolveMoveGoal(*ControlledCharacter, Cursor, [this](FVector& Innermost)
		{
			bool bHit = false;
			ForEachCursorHit([&](const FHitResult& Hit)
			{
				Innermost = Hit.Location;
				bHit = true;
				return false;
			}, {}, true);
			return bHit;
		}, Goal))
	{
		return;
	}

	// 벽 바로 앞에서 벽을 찍은 경우처럼 갈 곳이 이미 발밑이면, 그쪽을 보기만 한다.
	if (FVector::DistSquared2D(Goal.Location, Feet) < FMath::Square(AlreadyThereDistance))
	{
		TurnToward(Cursor);
		return;
	}

	if (PathFollowingComponent->RequestClickMove(Goal).IsValid() && bInitialClick)
	{
		// 표시는 실제로 가는 곳에 띄운다(벽을 찍었으면 벽 앞).
		AASMoveCursorIndicator::Spawn(*this, Goal.Location, MoveCursorFX);
	}
}

bool AASPlayerController::GetCursorPlaneLocation(FVector& OutLocation) const
{
	const APawn* ControlledPawn = GetPawn();
	FVector WorldOrigin;
	FVector WorldDirection;
	if (!ControlledPawn || !DeprojectMousePositionToWorld(WorldOrigin, WorldDirection)
		|| FMath::IsNearlyZero(WorldDirection.Z))
	{
		return false;
	}

	// 캐릭터 높이의 수평면과 커서 광선이 만나는 점
	const float PlaneZ = ControlledPawn->GetActorLocation().Z;
	const float Distance = (PlaneZ - WorldOrigin.Z) / WorldDirection.Z;
	if (Distance <= 0.0f)
	{
		return false;
	}

	OutLocation = WorldOrigin + WorldDirection * Distance;
	return true;
}

namespace ASPlayerControllerPrivate
{
	// 클릭한 곳 가까이에 내비메시가 없을 때 넓혀 가며 찾는 수평 범위(cm).
	// 건물 지붕 한가운데, 큰 바위 위, 맵 바깥처럼 걸을 수 있는 땅이 멀리 있는 곳을 찍어도
	// 거기서 가장 가까운 걸을 수 있는 지점으로 가게 한다.
	constexpr float WideNavSearchRadii[] = { 800.0f, 1600.0f, 3200.0f, 6400.0f };
	// 넓혀 찾을 때는 높이를 보지 않는다. 지붕을 찍으면 맞은 점이 지붕 높이에 있기 때문이다(고층은 60 m 를 넘는다).
	constexpr float WideNavSearchHalfHeight = 20000.0f;
	// 넓게 찾은 결과를 확인할 때 쓰는 칸의 반 크기(cm)와 고리 수. 칸 한 변 8 m, 고리 8개면 약 68 m 까지 본다.
	constexpr float NavSearchCellHalfSize = 400.0f;
	constexpr int32 NavSearchMaxRings = 8;
	// 가까운 범위(NearExtent)를 한 번에 보기 전에 먼저 보는 좁은 수평 범위(cm). 첫 값은 "찍은 그 자리"다.
	// 엔진은 범위 안의 내비 면을 128개까지만 보므로, 면이 잘게 나뉜 곳에서는 넓은 범위 한 번으로 찾으면
	// 걸을 수 있는 자리를 찍었어도 옆의 다른 지점을 고를 수 있다(측정: 최대 2 m). 오른쪽 클릭 이동(ASClickMoveGoal)과 같은 순서다.
	constexpr float NearNavSearchRadii[] = { 25.0f, 100.0f, 200.0f };

	bool FindNearestNavLocation(const UNavigationSystemV1& NavSys, const ANavigationData& NavData,
		const FVector& Point, const FVector& NearExtent, FNavLocation& OutLocation)
	{
		// 0) 좁은 범위부터 넓혀 가며 찾는다. 높이 범위는 NearExtent 그대로 쓴다.
		const FVector::FReal NearHorizontal = FMath::Min(NearExtent.X, NearExtent.Y);
		for (const float NearRadius : NearNavSearchRadii)
		{
			if (NearRadius < NearHorizontal
				&& NavSys.ProjectPointToNavigation(Point, OutLocation, FVector(NearRadius, NearRadius, NearExtent.Z), &NavData))
			{
				return true;
			}
		}
		if (NavSys.ProjectPointToNavigation(Point, OutLocation, NearExtent, &NavData))
		{
			return true;
		}

		// 1) 범위를 넓혀 가며 찾는다. 대부분은 이것으로 가장 가까운 지점이 나온다.
		double BestDistSq = TNumericLimits<double>::Max();
		bool bFound = false;
		for (const float Radius : WideNavSearchRadii)
		{
			if (NavSys.ProjectPointToNavigation(Point, OutLocation, FVector(Radius, Radius, WideNavSearchHalfHeight), &NavData))
			{
				BestDistSq = FVector::DistSquared2D(OutLocation.Location, Point);
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			return false;
		}

		// 2) 엔진은 범위 안의 내비 면을 128개까지만, 그것도 범위 모서리 쪽 타일부터 본다. 면이 많은 곳에서는
		//    1)이 고른 곳이 가장 가까운 곳이 아닐 수 있다(측정: 최대 14 m 더 먼 곳).
		//    그래서 작은 칸으로 나눠 가까운 고리부터 훑어, 더 가까운 곳이 있으면 그쪽으로 바꾼다.
		const double CellSize = NavSearchCellHalfSize * 2.0;
		const FVector CellExtent(NavSearchCellHalfSize, NavSearchCellHalfSize, WideNavSearchHalfHeight);
		FIntPoint BestCell(0, 0);
		bool bFromCell = false;
		for (int32 Ring = 0; Ring <= NavSearchMaxRings; ++Ring)
		{
			// 이 고리의 안쪽 가장자리보다 가까운 곳을 이미 찾았으면 더 볼 필요가 없다.
			const double RingInner = FMath::Max(0.0, (2.0 * Ring - 1.0) * NavSearchCellHalfSize);
			if (BestDistSq <= FMath::Square(RingInner))
			{
				break;
			}
			for (int32 X = -Ring; X <= Ring; ++X)
			{
				for (int32 Y = -Ring; Y <= Ring; ++Y)
				{
					if (FMath::Max(FMath::Abs(X), FMath::Abs(Y)) != Ring)
					{
						continue;
					}
					FNavLocation Candidate;
					const FVector CellCenter(Point.X + X * CellSize, Point.Y + Y * CellSize, Point.Z);
					if (!NavSys.ProjectPointToNavigation(CellCenter, Candidate, CellExtent, &NavData))
					{
						continue;
					}
					const double DistSq = FVector::DistSquared2D(Candidate.Location, Point);
					if (DistSq < BestDistSq)
					{
						BestDistSq = DistSq;
						OutLocation = Candidate;
						BestCell = FIntPoint(X, Y);
						bFromCell = true;
					}
				}
			}
		}

		// 3) 칸으로 찾으면 "칸 가운데에서 가까운 점"이 나온다. 그 칸에서 클릭한 곳에 가장 가까운 자리를 중심으로 한 번 더 찾아 다듬는다.
		if (bFromCell)
		{
			const FVector CellCenter(Point.X + BestCell.X * CellSize, Point.Y + BestCell.Y * CellSize, Point.Z);
			const FVector Toward(
				FMath::Clamp(Point.X, CellCenter.X - NavSearchCellHalfSize, CellCenter.X + NavSearchCellHalfSize),
				FMath::Clamp(Point.Y, CellCenter.Y - NavSearchCellHalfSize, CellCenter.Y + NavSearchCellHalfSize),
				Point.Z);
			FNavLocation Candidate;
			if (NavSys.ProjectPointToNavigation(Toward, Candidate, CellExtent, &NavData)
				&& FVector::DistSquared2D(Candidate.Location, Point) < BestDistSq)
			{
				OutLocation = Candidate;
			}
		}
		return true;
	}
}

void AASPlayerController::RequestMoveTo(const FVector& Destination)
{
	if (bBossIntroInputBlocked || IsResultPhase() || IsPawnCombatControlBlocked() || IsMoveLockedByAttack()) return;
	if (!IsValid(GetPawn()))
	{
		return;
	}

	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!IsValid(NavSys))
	{
		return;
	}

	// SimpleMoveToLocation이 경로를 찾는 것과 같은 내비 데이터에서 목적지를 투영한다.
	const ANavigationData* NavData = NavSys->GetNavDataForProps(GetNavAgentPropertiesRef(), GetNavAgentLocation());
	FNavLocation NavLocation;
	if (!NavData
		|| !ASPlayerControllerPrivate::FindNearestNavLocation(*NavSys, *NavData, Destination, NavProjectExtent, NavLocation))
	{
		return;
	}

	UAIBlueprintHelperLibrary::SimpleMoveToLocation(this, NavLocation.Location);
	NextGroundMoveUpdateTime = GetWorld()->GetTimeSeconds() + HeldMoveInterval;
}

void AASPlayerController::RequestCursorGroundMove()
{
	if (!IsLocalController() || bBossIntroInputBlocked || IsResultPhase() || IsInGameMenuOpen()
		|| CraftingComponent->IsCraftingOpen() || IsPawnCombatControlBlocked())
	{
		return;
	}
	AttackMoveComponent->NotifyExternalMoveRequested();
	ItemInteractionComponent->CancelPendingInteraction();
	MoveTowardCursor(true);
}

void AASPlayerController::ServerAcknowledgeBossIntro_Implementation(AASBossEncounter* Encounter)
{
	if (IsValid(Encounter) && Encounter->GetWorld() == GetWorld())
	{
		Encounter->AcknowledgePlayer(this);
	}
}

void AASPlayerController::SetBossIntroInputBlocked(bool bBlocked)
{
	if (bBossIntroInputBlocked == bBlocked) return;
	if (bBlocked && GetLocalPlayer())
		if (UASUIManagerSubsystem* UI = GetLocalPlayer()->GetSubsystem<UASUIManagerSubsystem>()) UI->CloseScreen(TEXT("ModuleMenu"), false);
	if (bBlocked) { CraftingComponent->CloseCrafting(); ItemInteractionComponent->CloseInventory(); }
	if (bBlocked)
	{
		OnMoveCompleted();
		bFullTickBeforeBossIntro = bShouldPerformFullTickWhenPaused;
		bTickWhenPausedBeforeBossIntro = PrimaryActorTick.bTickEvenWhenPaused;
	}
	// Camera-manager updates still need the controller's full paused tick; PlayerTick blocks gameplay input separately.
	bShouldPerformFullTickWhenPaused = bBlocked ? true : bFullTickBeforeBossIntro;
	PrimaryActorTick.bTickEvenWhenPaused = bBlocked ? true : bTickWhenPausedBeforeBossIntro;
	// Releases that occur while the overlay owns focus must not leave gameplay keys held down.
	FlushPressedKeys();
	bBossIntroInputBlocked = bBlocked;
}

bool AASPlayerController::RequestNpcInteraction(AActor* Npc)
{
	if (!IsLocalController() || !IsValid(Npc) || Npc->GetWorld() != GetWorld()
		|| !Npc->Implements<UASInteractable>() || !IsValid(GetPawn())
		|| bBossIntroInputBlocked || IsResultPhase() || IsPawnCombatControlBlocked()
		|| CraftingComponent->IsCraftingOpen() || ItemInteractionComponent->IsInventoryOpen()
		|| ItemInteractionComponent->IsLootOpen()) return false;
	if (const ULocalPlayer* Local = GetLocalPlayer())
		if (const auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>(); UI && UI->HasOpenScreens()) return false;
	if (UASAbilitySystemComponent* Abilities = GetPawnAbilitySystemComponent();
		Abilities && Abilities->HasMatchingGameplayTag(ASGameplayTags::State_Targeting)) Abilities->LocalInputCancel();
	AttackMoveComponent->NotifyExternalMoveRequested();
	return ItemInteractionComponent->TryInteractWith(Npc);
}

void AASPlayerController::OnMoveStarted()
{
	// 우클릭이 무엇으로 처리됐는지(UI, 상호작용, 공격, 이동) 남긴다. -LogCmds="LogASClickMove Verbose" 로 본다.
	const auto LogInputOutcome = [](const TCHAR* Outcome)
	{
		UE_LOG(LogASClickMove, Verbose, TEXT("Move input consumed by: %s"), Outcome);
	};
	if (CraftingComponent->IsCraftingOpen() || ItemInteractionComponent->IsInventoryOpen()
		|| ItemInteractionComponent->IsCursorOverInventory())
	{
		LogInputOutcome(TEXT("inventory_or_crafting"));
		return;
	}
	if (IsInGameMenuOpen() || bBossIntroInputBlocked || IsResultPhase())
	{
		LogInputOutcome(TEXT("menu_intro_or_result"));
		return;
	}
	if (ItemInteractionComponent->IsLootOpen())
	{
		LogInputOutcome(TEXT("loot_input"));
		if (WasInputKeyJustPressed(EKeys::RightMouseButton)) ItemInteractionComponent->HandleWorldRightClick();
		return;
	}
	bMoveInputHeld = true;
	bGroundMoveHoldStopped = false;
	LastClickMoveCursor.Reset();
	bInteractionClickHeld = false;
	if (IsPawnCombatControlBlocked())
	{
		LogInputOutcome(TEXT("combat_control_blocked"));
		return;
	}
	// 타격 전에는 이동을 받지 않는다(선입력만 버린다). 타격 후에는 공격 모션을 끊고 새 명령을 처리한다(평캔).
	if (IsMoveLockedByAttack())
	{
		LogInputOutcome(TEXT("attack_move_locked"));
		ClearBufferedPrimaryAttack();
		return;
	}
	if (IsAttackCancelableByMove())
	{
		CancelPrimaryAttackForMove();
	}

	// MoveAction은 우클릭 기본 이동 전용이다. 조준 상태와 무관하게 항상 이동한다.
	if (UASAbilitySystemComponent* AbilitySystemComponent = GetPawnAbilitySystemComponent();
		AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Targeting))
	{
		AbilitySystemComponent->LocalInputCancel();
	}
	AttackMoveComponent->NotifyExternalMoveRequested();
	// 이동이든 몬스터 우클릭이든 새 명령이므로 저장된 선입력은 버린다. 몬스터 우클릭은 아래에서 새로 시작한다.
	ClearBufferedPrimaryAttack();
	// 상호작용 대상은 광선이 지나는 것 가운데 가장 가까운 것을 고른다. 건물에 가려 있어도 커서 자리에 있으면 잡힌다.
	if (ForEachCursorHit([this](const FHitResult& Hit)
		{
			return ItemInteractionComponent->TryInteractWith(Hit.GetActor());
		}))
	{
		LogInputOutcome(TEXT("interaction_selected"));
		bInteractionClickHeld = true;
		return;
	}
	ItemInteractionComponent->CancelPendingInteraction();

	// 설정에서 켜져 있을 때만, 몬스터를 우클릭하면 그 몬스터를 1회 공격한다 (사거리 밖이면 다가감). 상호작용이 우선이다.
	bool bRightClickAttackEnabled = false;
	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (const UASLocalSettingsSubsystem* LocalSettings = LocalPlayer->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			bRightClickAttackEnabled = LocalSettings->IsRightClickAttackEnabled();
		}
	}
	FVector AttackDestination;
	if (bRightClickAttackEnabled && !AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())
		&& (GetCursorWorldLocation(AttackDestination) || GetCursorPlaneLocation(AttackDestination))
		&& AttackMoveComponent->StartTargetAttack(AttackDestination))
	{
		LogInputOutcome(TEXT("right_click_attack_selected"));
		return;
	}

	MoveTowardCursor(true);
}

void AASPlayerController::DebugSetRightClickAttack(const bool bEnabled)
{
	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UASLocalSettingsSubsystem* LocalSettings = LocalPlayer->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			LocalSettings->SetRightClickAttackEnabled(bEnabled);
			UE_LOG(LogTemp, Log, TEXT("[Settings] 우클릭 공격: %s"), bEnabled ? TEXT("켬") : TEXT("끔"));
		}
	}
}

void AASPlayerController::OnMoveHeld()
{
	if (!bMoveInputHeld || bGroundMoveHoldStopped) return;
	if (CraftingComponent->IsCraftingOpen() || ItemInteractionComponent->IsInventoryOpen()) return;
	if (IsInGameMenuOpen()) return;
	if (AttackMoveComponent->HasActiveCommand()) return;
	if (IsPawnCombatControlBlocked() || bInteractionClickHeld
		|| ItemInteractionComponent->HasPendingInteraction() || ItemInteractionComponent->IsLootOpen()) return;
	if (IsMoveLockedByAttack()) return;
	// 회피 중에는 루트 모션이 이동을 맡는다. 홀드는 유지하고 회피가 끝나면 이어서 이동한다.
	if (const UASAbilitySystemComponent* Abilities = GetPawnAbilitySystemComponent();
		Abilities && Abilities->HasMatchingGameplayTag(ASGameplayTags::State_Dodging)) return;
	// 우클릭을 누르고 있으면 타격이 끝나는 순간 공격을 끊고 이어서 이동한다.
	if (IsAttackCancelableByMove())
	{
		CancelPrimaryAttackForMove();
		// 커서가 그대로여도 이동 명령을 다시 내리도록 직전 커서 기록을 지운다.
		LastClickMoveCursor.Reset();
	}
	MoveTowardCursor(false);
}

void AASPlayerController::OnMoveCompleted()
{
	bMoveInputHeld = false;
	bGroundMoveHoldStopped = false;
	LastClickMoveCursor.Reset();
	bInteractionClickHeld = false;
}

void AASPlayerController::StopMovement()
{
	if (bMoveInputHeld && LastClickMoveCursor.IsSet()) bGroundMoveHoldStopped = true;
	Super::StopMovement();
}

void AASPlayerController::OnStop()
{
	bGroundMoveHoldStopped = bMoveInputHeld;
	// 경직/넉다운 중 입력 해제 이벤트가 Root Motion 넉백까지 중단하면 안 된다.
	if (IsPawnCombatControlBlocked())
	{
		return;
	}

	AttackMoveComponent->CancelAttackMove();
	ItemInteractionComponent->CancelPendingInteraction();
	StopMovement();
}

void AASPlayerController::OnCameraLockToggled()
{
	if (AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager())
	{
		CameraManager->SetLockedToPawn(!CameraManager->IsLockedToPawn());
	}
}

void AASPlayerController::OnCameraCenterStarted()
{
	if (AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager())
	{
		CameraManager->SetCentering(true);
	}
}

void AASPlayerController::OnCameraCenterCompleted()
{
	if (AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager())
	{
		CameraManager->SetCentering(false);
	}
}

void AASPlayerController::DebugUnlockZoom(bool bEnabled)
{
#if !UE_BUILD_SHIPPING
	if (IsLocalController())
	{
		if (AASPlayerCameraManager* CameraManager = Cast<AASPlayerCameraManager>(PlayerCameraManager))
		{
			CameraManager->SetDebugZoomUnlocked(bEnabled);
			ClientMessage(bEnabled ? TEXT("[DebugUnlockZoom] Zoom limits disabled.") : TEXT("[DebugUnlockZoom] Zoom limits restored."));
		}
	}
#endif
}

void AASPlayerController::OnCameraZoom(const FInputActionValue& Value)
{
	// GameAndUI can forward unhandled wheel input from the UI to gameplay.
	if (IsCameraInputBlockedByUI()) return;

	if (AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager())
	{
		CameraManager->AddZoomInput(Value.Get<float>());
	}
}

void AASPlayerController::OnTeamViewPressed(int32 Index)
{
	if (Index < 0) return;

	const APlayerState* LocalPlayerState = GetPlayerState<APlayerState>();
	if (!IsValid(LocalPlayerState)) return;
	// 사망(관전) 중이면 카메라 이동 대신 관전 대상을 바꾼다. 0 = 내 시체, 1부터 팀 HUD 순서의 팀원
	if (IsPawnDead())
	{
		APlayerState* SpectateTarget = const_cast<APlayerState*>(LocalPlayerState);
		if (Index > 0)
		{
			const AASGameState* TeamState = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
			TArray<AASPlayerState*> HudTeammates;
			if (TeamState) TeamState->GetTeammatesInHudOrder(LocalPlayerState, HudTeammates);
			SpectateTarget = HudTeammates.IsValidIndex(Index - 1) ? HudTeammates[Index - 1] : nullptr;
		}
		if (SpectateTarget) ServerRequestSpectatePlayer(SpectateTarget);
		return;
	}
	if (Index == 0)
	{
		if (const AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager();
			IsValid(CameraManager) && !CameraManager->IsLockedToPawn())
		{
			FocusCameraOnPlayer(LocalPlayerState);
		}
		return;
	}

	const AASGameState* State = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	if (!State) return;

	TArray<AASPlayerState*> Teammates;
	State->GetTeammatesInHudOrder(LocalPlayerState, Teammates);
	if (Teammates.IsValidIndex(Index - 1))
	{
		FocusCameraOnPlayer(Teammates[Index - 1]);
	}
}

bool AASPlayerController::IsCameraInputBlockedByUI() const
{
	return ItemInteractionComponent->IsInventoryOpen() || ItemInteractionComponent->IsLootOpen()
		|| CraftingComponent->IsCraftingOpen() || IsInGameMenuOpen();
}

void AASPlayerController::OnToggleMap()
{
	if (UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this))
	{
		if (UASMapViewModel* ViewModel = Subsystem->GetMapViewModel())
		{
			ViewModel->ToggleExpandedMap();
		}
	}
}

void AASPlayerController::UpdateCameraEdgeScroll(const float DeltaTime)
{
	if (ItemInteractionComponent->IsLootOpen()) return;
	AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager();
	if (!IsValid(CameraManager))
	{
		return;
	}

	// 게임 창이 활성 상태가 아니면(Alt+Tab 등) 스크롤하지 않는다.
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const FViewport* Viewport = IsValid(LocalPlayer) && IsValid(LocalPlayer->ViewportClient) ? LocalPlayer->ViewportClient->Viewport : nullptr;
	if (Viewport == nullptr || !FSlateApplication::Get().IsActive())
	{
		return;
	}

	// 방향키: 화면 기준 방향을 그대로 쓴다 (위 = 화면 위쪽). 커서 위치와 상관없이 동작한다.
	// 글 입력칸이나 메뉴가 키를 가져가면 여기까지 오지 않는다.
	const FVector2D KeyDirection(
		(IsInputKeyDown(EKeys::Right) ? 1.0 : 0.0) - (IsInputKeyDown(EKeys::Left) ? 1.0 : 0.0),
		(IsInputKeyDown(EKeys::Up) ? 1.0 : 0.0) - (IsInputKeyDown(EKeys::Down) ? 1.0 : 0.0));

	float SpeedScale = 1.0f;
	if (const UASLocalSettingsSubsystem* LocalSettings = LocalPlayer->GetSubsystem<UASLocalSettingsSubsystem>())
	{
		SpeedScale = LocalSettings->GetCameraScrollSpeed();
	}

	const FVector2D EdgeDirection = GetEdgeScrollDirection(*Viewport);
	const FVector2D PanDirection(
		FMath::Clamp(KeyDirection.X + EdgeDirection.X, -1.0, 1.0),
		FMath::Clamp(KeyDirection.Y + EdgeDirection.Y, -1.0, 1.0));
	CameraManager->AddPanInput(PanDirection, DeltaTime, SpeedScale);
}

FVector2D AASPlayerController::GetEdgeScrollDirection(const FViewport& Viewport) const
{
	const FIntPoint ViewportSize = Viewport.GetSizeXY();
	if (ViewportSize.X <= 0 || ViewportSize.Y <= 0)
	{
		return FVector2D::ZeroVector;
	}

	// GetMousePosition 이 아니라 하드웨어 커서 위치를 직접 읽는다.
	// 뷰포트는 커서가 밖으로 나갔다는 알림을 받으면 기억해 둔 커서 위치를 지우고,
	// 다음에 마우스가 움직일 때에야 되살린다. 이 알림은 화면 가장자리에서 나는데,
	// 가장자리에 붙은 커서는 더 움직이지 않는다. 그래서 GetMousePosition 을 쓰면
	// 플레이어가 마우스를 흔들 때까지 스크롤이 멈춘다.
	const FVector2D CursorPos = FSlateApplication::Get().GetCursorPos();
	const FVector2D Normalized = Viewport.VirtualDesktopPixelToViewport(FIntPoint(FMath::RoundToInt32(CursorPos.X), FMath::RoundToInt32(CursorPos.Y)));
	const double MouseX = Normalized.X * ViewportSize.X;
	const double MouseY = Normalized.Y * ViewportSize.Y;

	// 커서는 뷰포트에 갇혀 있어서 밖으로 나가도 몇 픽셀 수준이다.
	// 그보다 멀리 있으면 잠금이 풀린 것이고(PIE 의 Shift+F1 등),
	// 플레이어가 다른 일을 하고 있다는 뜻이다.
	if (MouseX < -EdgeScrollOvershoot || MouseX > ViewportSize.X + EdgeScrollOvershoot
		|| MouseY < -EdgeScrollOvershoot || MouseY > ViewportSize.Y + EdgeScrollOvershoot)
	{
		return FVector2D::ZeroVector;
	}

	FVector2D PanDirection = FVector2D::ZeroVector;
	if (MouseX <= EdgeScrollMargin)
	{
		PanDirection.X = -1.0;
	}
	else if (MouseX >= ViewportSize.X - EdgeScrollMargin)
	{
		PanDirection.X = 1.0;
	}

	// 뷰포트의 Y 는 아래로 갈수록 커진다. 화면 위쪽이 +Y 가 되도록 뒤집는다.
	if (MouseY <= EdgeScrollMargin)
	{
		PanDirection.Y = 1.0;
	}
	else if (MouseY >= ViewportSize.Y - EdgeScrollMargin)
	{
		PanDirection.Y = -1.0;
	}

	return PanDirection;
}

void AASPlayerController::UpdateHumanoidDistance(bool bRecord)
{
#if !UE_BUILD_SHIPPING
	const auto* CharacterPawn = Cast<ACharacter>(GetPawn());
	const auto* Capsule = CharacterPawn ? CharacterPawn->GetCapsuleComponent() : nullptr;
	AASMonsterCharacter* Boss = nullptr;
	float Nearest = TNumericLimits<float>::Max();
	if (Capsule)
	{
		for (TActorIterator<AASMonsterCharacter> It(GetWorld()); It; ++It)
		{
			const auto* Phase = It->FindComponentByClass<UASHumanoidBossPhaseComponent>();
			if (!Phase || Phase->GetStage() == EASHumanoidBossStage::Dead) continue;
			const float Squared = FVector::DistSquared2D(Capsule->GetComponentLocation(), It->GetCapsuleComponent()->GetComponentLocation());
			if (Squared < Nearest) { Nearest = Squared; Boss = *It; }
		}
	}
	FString Message;
	if (Boss)
	{
		const FVector From = Capsule->GetComponentLocation();
		const FVector To = Boss->GetCapsuleComponent()->GetComponentLocation();
		Message = FString::Printf(TEXT("[BossDistance] Boss=%s Player=%s XY=%.2f m  3D=%.2f m"),
			*Boss->GetName(), *CharacterPawn->GetName(), FVector::Dist2D(From, To) / 100, FVector::Dist(From, To) / 100);
	}
	else Message = TEXT("[BossDistance] No humanoid boss or player");
	// 화면 표시는 없앴다. 0 키를 누르면 거리를 Output Log에만 남긴다.
	if (bRecord)
	{
		UE_LOG(LogApocalypseSurvival, Display, TEXT("%s"), *Message);
	}
#endif
}
