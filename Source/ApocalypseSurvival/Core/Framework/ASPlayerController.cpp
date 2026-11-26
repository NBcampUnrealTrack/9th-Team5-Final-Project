#include "Core/Framework/ASPlayerController.h"

#include <Core/Input/ASInputTags.h>

#include "AbilitySystemGlobals.h"
#include "ApocalypseSurvival.h"
#include "Blueprint/AIBlueprintHelperLibrary.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Components/ASPlayerAttackMoveComponent.h"
#include "Core/Cheats/ASCheatManager.h"
#include "Core/Combat/ASCombatDiagnostics.h"
#include "Core/Combat/ASElementTags.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASPlayerGroundMoveNavigation.h"
#include "Core/Framework/ASPlayerGroundPathFollowingComponent.h"
#include "Core/Framework/ASBossEncounter.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Input/ASInputConfig.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/Framework/ASGameState.h"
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
#include "Components/CapsuleComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "InputKeyEventArgs.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Abilities/ASGameplayAbility_CharacterPrimaryAttack.h"
#include "Skills/ASSkillTags.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Crafting/ASCraftingComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "NavigationSystem.h"
#include "NiagaraFunctionLibrary.h"
#include "GAS/ASAbilityTags.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/UI/ViewModels/ASPlayerMenuTypes.h"
#include "Interaction/ASInteractable.h"

void AASPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseInGameMenuPause();
	if (HumanoidDistanceOverlay && GetLocalPlayer() && GetWorld()->GetGameViewport())
		GetWorld()->GetGameViewport()->RemoveViewportWidgetForPlayer(GetLocalPlayer(), HumanoidDistanceOverlay.ToSharedRef());
	HumanoidDistanceText.Reset();
	HumanoidDistanceOverlay.Reset();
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

AASPlayerController::AASPlayerController()
{
	PathFollowingComponent = CreateDefaultSubobject<UASPlayerGroundPathFollowingComponent>(TEXT("PathFollowingComponent"));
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
	ItemInteractionComponent->CloseInventory();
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

bool AASPlayerController::ShouldPostponePathUpdates() const
{
	return (PathFollowingComponent && PathFollowingComponent->IsTraversingGroundMoveLink())
		|| Super::ShouldPostponePathUpdates();
}

void AASPlayerController::HandlePossessedPawnChanged(APawn* PreviousPawn, APawn* NewPawn)
{
	OnMoveCompleted();
	PathFollowingComponent->AbortGroundMove();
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
	if (bBossIntroInputBlocked) return true;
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
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_WebBound)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_ItemUseLocked)
			|| AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::Debuff_Element_Frozen));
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

void AASPlayerController::CancelMovementForCommittedAbility()
{
	// 이 컨트롤러가 실제로 움직임을 지시한 로컬 폰에서만 기존 명령을 정리한다.
	// 원격 플레이어의 서버 컨트롤러까지 멈추게 하면 클라이언트 예측 이동과 경쟁할 수 있다.
	if (!IsLocalController())
	{
		return;
	}

	AttackMoveComponent->CancelAttackMove();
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

	if (!IsLocalController() || !IsValid(GetLocalPlayer()))
	{
		return;
	}

#if !UE_BUILD_SHIPPING
	// 클라이언트에도 콘솔 명령 진입점을 만든다. 실제 상태 변경은 서버 RPC가 맡는다.
	EnableCheats();
#endif

	// 커서가 보이는 채로 플레이하고, 커서는 창 밖으로 나가면 안 된다.
	// 가장자리 스크롤은 커서가 테두리에서 멈춰야 동작하고,
	// 전투 중에 다른 창을 클릭하면 게임이 포커스를 잃는다.
	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);
}

void AASPlayerController::ServerDebugGod_Implementation()
{
#if !UE_BUILD_SHIPPING
	if (AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(GetPawn()))
	{
		PlayerCharacter->ToggleDebugInvulnerability();
	}
	else
	{
		ClientMessage(TEXT("[DebugGod] No player character is possessed."));
	}
#endif
}

void AASPlayerController::ServerDebugNoDamage_Implementation()
{
#if !UE_BUILD_SHIPPING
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
#endif
}

void AASPlayerController::ServerDebugBossPattern_Implementation(FName Pattern, FName BossActorName)
{
#if !UE_BUILD_SHIPPING
	UASCheatManager::HandleBossPatternCommand(this, Pattern, BossActorName);
#endif
}

void AASPlayerController::ServerDebugSkipPhase_Implementation()
{
#if !UE_BUILD_SHIPPING
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->DebugSkipPhase();
	}
#endif
}

void AASPlayerController::ServerDebugKillBoss_Implementation()
{
#if !UE_BUILD_SHIPPING
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->DebugKillBoss();
	}
#endif
}

void AASPlayerController::ServerDebugDayNightTimer_Implementation(FName Mode)
{
#if !UE_BUILD_SHIPPING
	UASCheatManager::HandleDayNightTimerCommand(this, Mode);
#endif
}

void AASPlayerController::ServerDebugGiveWeapon_Implementation(FName WeaponName)
{
#if !UE_BUILD_SHIPPING
	UASCheatManager::GiveWeaponToPlayer(this, WeaponName);
#endif
}

void AASPlayerController::ServerDebugGiveItem_Implementation(FName ItemName, int32 Quantity)
{
#if !UE_BUILD_SHIPPING
	UASCheatManager::GiveItemToPlayer(this, ItemName, Quantity);
#endif
}

void AASPlayerController::ServerDebugRelic_Implementation(FName Action, FName RelicId, int32 Value)
{
#if !UE_BUILD_SHIPPING
	UASCheatManager::HandleRelicCommand(this, Action, RelicId, Value);
#endif
}

void AASPlayerController::PlayerTick(const float DeltaTime)
{
	if (const ULocalPlayer* Local = GetLocalPlayer(); Local && IsValid(GetPawn()) && !IsInState(NAME_Spectating))
	{
		if (auto* Discoveries = Local->GetSubsystem<UASEncyclopediaDiscoverySubsystem>())
			Discoveries->UpdateEncounters(*GetPawn(), DeltaTime);
	}
	if (bBossIntroInputBlocked) return;
	Super::PlayerTick(DeltaTime);
	PathFollowingComponent->TickGroundMove();

	// 공격 간격 중에 저장해 둔 공격을 가능해지는 순간 실행한다.
	if (bHasBufferedPrimaryAttack && IsPrimaryAttackReady())
	{
		bHasBufferedPrimaryAttack = false;
		TryActivatePrimaryAttack();
	}
#if !UE_BUILD_SHIPPING
	if (IsLocalController())
	{
		HumanoidDistanceRefresh -= DeltaTime;
		if (HumanoidDistanceRefresh <= 0) { HumanoidDistanceRefresh = 0.1f; UpdateHumanoidDistance(false); }
	}
#endif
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
	if (IsInGameMenuOpen())
	{
		CloseInGameMenu();
		return;
	}
	if (IsResultPhase() || !InGameMenuWidgetClass) return;
	ULocalPlayer* Local = GetLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	ResetGameplayInputForMenu();
	UI->OpenScreen(TEXT("InGameMenu"), InGameMenuWidgetClass, 20);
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

namespace ASPlayerControllerPrivate
{
	constexpr float HeldGroundMoveDistance = 30.0f;
	constexpr float HeldGroundSurfaceChange = 35.0f;
	constexpr float CursorSurfaceSearchRadius = 50.0f;
	constexpr float CursorSurfaceSearchHeight = 45.0f;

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
}

/**
 * 커서 광선에 걸리는 것을 가까운 것부터 차례로 Visit 에 넘긴다.
 * Visit 가 true 를 돌려주거나 가릴 수 없는 땅에 닿으면 탐색을 멈춘다.
 */
bool AASPlayerController::ForEachCursorHit(TFunctionRef<bool(const FHitResult&)> Visit,
	TOptional<double> GroundMoveFloorMaxZ) const
{
	const UWorld* World = GetWorld();
	FVector Origin;
	FVector Direction;
	if (!World || !DeprojectMousePositionToWorld(Origin, Direction))
	{
		return false;
	}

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
		if (!HitComponent || (bStopAtLargeHit && ASPlayerControllerPrivate::IsGroundSized(HitComponent)))
		{
			return false;
		}
		Params.AddIgnoredComponent(HitComponent);
	}
	return false;
}

bool AASPlayerController::GetCursorWorldLocation(FVector& OutLocation) const
{
	// 커서가 놓인 자리의 땅. 광선이 지나는 건물, 지붕, 소품은 모두 지나치고 가장 안쪽에 닿은 곳을 쓴다.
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

void AASPlayerController::MoveTowardCursor(bool bInitialClick, uint32 DebugClickId)
{
	using namespace ASPlayerControllerPrivate;
	using namespace ASPlayerGroundMoveNavigation;
	if (bInitialClick && DebugClickId == 0)
	{
		DebugClickId = BeginDebugClick();
	}
	const UWorld* World = GetWorld();
	ACharacter* ControlledCharacter = GetCharacter();
	if (!World || !IsLocalController() || !IsValid(ControlledCharacter) || bBossIntroInputBlocked || IsResultPhase()
		|| IsPawnCombatControlBlocked())
	{
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u intent_rejected pawn=%s world=%s local=%d intro=%d result=%d combatBlocked=%d"),
				DebugClickId, *GetNameSafe(ControlledCharacter), *GetNameSafe(World), IsLocalController(),
				bBossIntroInputBlocked, IsResultPhase(), IsPawnCombatControlBlocked());
		}
		return;
	}

	const double Now = World->GetTimeSeconds();
	if (!bInitialClick && Now < NextGroundMoveUpdateTime)
	{
		return;
	}
	NextGroundMoveUpdateTime = Now + HeldMoveInterval;

	FContext Context(*ControlledCharacter, *this, DebugClickId);
	const bool bHasNavigationContext = Context.IsValid();
	const UCharacterMovementComponent* Movement = ControlledCharacter->GetCharacterMovement();
	if (!Movement)
	{
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u intent_rejected reason=no_character_movement pawn=%s"),
				DebugClickId, *GetNameSafe(ControlledCharacter));
		}
		return;
	}

	FGroundMoveCursorIntent Intent;
	bool bHitAnything = false;
	int32 CursorHits = 0;
	FHitResult LastCursorHit;
	TOptional<FHitResult> WalkableHit;
	FNavLocation CursorProjection;
	const bool bFoundPreferredSurface = ForEachCursorHit([&](const FHitResult& Hit)
	{
		Intent.Location = Hit.ImpactPoint;
		Intent.SurfaceReferenceHeight = Hit.ImpactPoint.Z;
		bHitAnything = true;
		LastCursorHit = Hit;
		++CursorHits;
		const bool bWalkableHit = Movement->IsWalkable(Hit);
		if (bWalkableHit) WalkableHit = Hit;
		const bool bProjected = bWalkableHit && bHasNavigationContext && ProjectGround(Context, Intent.Location,
			CursorProjection, CursorSurfaceSearchRadius, CursorSurfaceSearchHeight);
		if (DebugClickId && CursorHits <= 8)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u cursor_hit index=%d actor=%s component=%s impact=%s normal=%s walkable=%d navProjected=%d"),
				DebugClickId, CursorHits, *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()),
				*Hit.ImpactPoint.ToCompactString(), *Hit.ImpactNormal.ToCompactString(), bWalkableHit, bProjected);
		}
		if (!bWalkableHit || (bHasNavigationContext && !bProjected))
		{
			return false;
		}
		Intent.WalkableNormal = Hit.ImpactNormal;
		return true;
	}, Movement->GetFeetLocation().Z + CursorSurfaceSearchHeight);
	if (!bFoundPreferredSurface && WalkableHit.IsSet())
	{
		LastCursorHit = WalkableHit.GetValue();
		Intent.Location = LastCursorHit.ImpactPoint;
		Intent.SurfaceReferenceHeight = Intent.Location.Z;
		Intent.WalkableNormal = LastCursorHit.ImpactNormal;
	}
	const bool bHasWalkableSurface = WalkableHit.IsSet();
	const bool bHasIntent = bHitAnything || GetCursorPlaneLocation(Intent.Location);
	if (!bHitAnything)
	{
		Intent.SurfaceReferenceHeight = Movement->GetFeetLocation().Z;
	}

	const auto IsWithinTurnDistance = [&](const FVector& Point)
	{
		return FVector::DistSquared2D(Point, Context.FeetLocation) < FMath::Square(MinMoveDistance);
	};
	if (!bInitialClick)
	{
		if (!bHasIntent) return;
		if (LastGroundMoveIntent.IsSet())
		{
			const FVector Delta = Intent.Location - LastGroundMoveIntent->Location;
			const double SurfaceOffset = LastGroundMoveIntent->WalkableNormal.IsZero()
				? Intent.Location.Z - LastGroundMoveIntent->SurfaceReferenceHeight
				: FVector::DotProduct(Delta, LastGroundMoveIntent->WalkableNormal);
			const bool bChangedSurface = bHasWalkableSurface && FMath::Abs(SurfaceOffset) >= HeldGroundSurfaceChange;
			const bool bCrossedTurnDistance = IsWithinTurnDistance(Intent.Location)
				!= IsWithinTurnDistance(LastGroundMoveIntent->Location);
			if (Delta.SizeSquared2D() < FMath::Square(HeldGroundMoveDistance) && !bChangedSurface && !bCrossedTurnDistance)
			{
				return;
			}
		}
	}
	if (DebugClickId == 0 && !bInitialClick)
	{
		DebugClickId = BeginDebugClick();
		Context.DebugClickId = DebugClickId;
	}
	if (DebugClickId)
	{
		const FNavAgentProperties& Agent = ControlledCharacter->GetNavAgentPropertiesRef();
		const UCapsuleComponent* Capsule = ControlledCharacter->GetCapsuleComponent();
		const FAIRequestID OldID = PathFollowingComponent->GetCurrentRequestId();
		UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u intent world=%s netMode=%d source=%s pawn=%s feet=%s cursor=%s hasIntent=%d traceHits=%d actor=%s component=%s walkableSurface=%d navData=%s agentRadius=%.1f agentHeight=%.1f capsuleRadius=%.1f capsuleHalfHeight=%.1f moveMode=%d previousRequest=%u previousStatus=%d"),
			DebugClickId, *World->GetMapName(), static_cast<int32>(World->GetNetMode()),
			bInitialClick ? TEXT("press") : TEXT("held_retarget"), *GetNameSafe(ControlledCharacter),
			*Movement->GetFeetLocation().ToCompactString(), *Intent.Location.ToCompactString(), bHasIntent, CursorHits,
			*GetNameSafe(LastCursorHit.GetActor()), *GetNameSafe(LastCursorHit.GetComponent()), bHasWalkableSurface,
			*GetNameSafe(Context.NavData), Agent.AgentRadius, Agent.AgentHeight, Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f,
			Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.0f, static_cast<int32>(Movement->MovementMode.GetValue()),
			OldID.GetID(), static_cast<int32>(PathFollowingComponent->GetStatus()));
	}

	const FAIRequestID PreviousRequest = PathFollowingComponent->GetCurrentRequestId();
	// RequestMove replaces the current request while keeping its movement input.
	// Abort explicitly only when this intent cannot submit a replacement.
	const auto CancelPrevious = [&]()
	{
		if (PreviousRequest.IsValid() && PreviousRequest == PathFollowingComponent->GetCurrentRequestId())
		{
			PathFollowingComponent->AbortMove(*this, FPathFollowingResultFlags::NewRequest | FPathFollowingResultFlags::ForcedScript,
				PreviousRequest, EPathFollowingVelocityMode::Keep);
		}
	};
	if (!bHasIntent)
	{
		CancelPrevious();
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u intent_rejected reason=cursor_ray_and_plane_missed"), DebugClickId);
		}
		return;
	}
	LastGroundMoveIntent = Intent;

	// The fallback plane supplies the cursor's XY. Search the pawn's floor height for nearby ground first.
	FVector SearchLocation = Intent.Location;
	if (!bHitAnything) SearchLocation.Z = Intent.SurfaceReferenceHeight;

	const auto RecordAcceptedGoal = [&](const FVector& Goal, const FNavLocation* NavGoal)
	{
		if (NavGoal && NavGoal->NodeRef != INVALID_NAVNODEREF)
		{
			LastGroundMoveDestination = *NavGoal;
		}
		else
		{
			LastGroundMoveDestination.Reset();
		}
		if (!bHasWalkableSurface && LastGroundMoveIntent.IsSet())
		{
			LastGroundMoveIntent->SurfaceReferenceHeight = Goal.Z;
		}
		if (bInitialClick && IsValid(MoveCursorFX))
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, MoveCursorFX, Goal);
		}
	};
	const auto TryTurnInPlace = [&](const FVector& Goal)
	{
		// 다른 층이나 먼 장애물 클릭의 우회 목표가 가까이 잡혀도 원래 이동 의도를 유지한다.
		if (!Movement->IsMovingOnGround() || !IsWithinTurnDistance(SearchLocation) || !IsWithinTurnDistance(Goal)
			|| FMath::Abs(SearchLocation.Z - Context.FeetLocation.Z) > CursorSurfaceSearchHeight
			|| FMath::Abs(Goal.Z - Context.FeetLocation.Z) > CursorSurfaceSearchHeight)
		{
			return false;
		}
		AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(ControlledCharacter);
		if (!PlayerCharacter)
		{
			return false;
		}

		// 경로만 멈춰 우클릭을 누른 상태에서 먼 지점으로 다시 이동할 수 있게 한다.
		Super::StopMovement();
		const FVector TurnDirection = (SearchLocation - Context.FeetLocation).GetSafeNormal2D();
		if (!TurnDirection.IsNearlyZero())
		{
			const float TargetYaw = TurnDirection.Rotation().Yaw;
			PlayerCharacter->TurnToYaw(TargetYaw);
			if (!HasAuthority())
			{
				PlayerCharacter->ServerTurnToYaw(TargetYaw);
			}
		}
		RecordAcceptedGoal(Goal, nullptr);
		return true;
	};
	const auto KeepHeldGoal = [&](const FVector& Target, bool bDirect)
	{
		if (bInitialClick || !PathFollowingComponent->IsFollowingGroundGoal(Target, bDirect))
		{
			return false;
		}
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u held_goal_unchanged request=%u target=%s direct=%d"),
				DebugClickId, PathFollowingComponent->GetCurrentRequestId().GetID(), *Target.ToCompactString(), bDirect);
		}
		return true;
	};
	const auto SubmitDirect = [&](const TArray<FVector>& Points, const TCHAR* Reason)
	{
		const FVector& ApprovedGoal = Points.Last();
		if (KeepHeldGoal(ApprovedGoal, true))
		{
			return true;
		}
		const FAIRequestID ID = PathFollowingComponent->RequestDirectGroundMove(Points, DebugClickId, !bInitialClick);
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u direct_dispatch reason=%s target=%s accepted=%d request=%u routePoints=%d"),
				DebugClickId, Reason, *ApprovedGoal.ToCompactString(), ID.IsValid(), ID.GetID(), Points.Num());
			if (ID.IsValid())
			{
				for (int32 Index = 0; Index < Points.Num(); ++Index)
				{
					UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u direct_route_point request=%u index=%d location=%s"),
						DebugClickId, ID.GetID(), Index, *Points[Index].ToCompactString());
				}
			}
		}
		if (ID.IsValid())
		{
			RecordAcceptedGoal(ApprovedGoal, nullptr);
		}
		return ID.IsValid();
	};
	const auto FindAndSubmitDirect = [&](const FVector& Target, const TCHAR* Reason)
	{
		TArray<FVector> Points;
		if (FindDirectRoute(Context, Target, Points))
		{
			return TryTurnInPlace(Points.Last()) || SubmitDirect(Points, Reason);
		}
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u direct_rejected reason=no_safe_direct_route fallback=%s target=%s"),
				DebugClickId, Reason, *Target.ToCompactString());
		}
		return false;
	};
	if (!PathFollowingComponent->IsPathFollowingAllowed())
	{
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u direct_rejected reason=path_following_not_allowed target=%s"),
				DebugClickId, *SearchLocation.ToCompactString());
		}
		CancelPrevious();
		return;
	}
	FDestination Destination;
	const FNavLocation* Previous = LastGroundMoveDestination.IsSet() ? &LastGroundMoveDestination.GetValue() : nullptr;
	if (!FindDestination(Context, SearchLocation, bHasWalkableSurface, Destination, Previous))
	{
		if (!FindAndSubmitDirect(SearchLocation, bHasNavigationContext ? TEXT("no_valid_nav_destination") : TEXT("missing_nav_context")))
		{
			CancelPrevious();
		}
		return;
	}
	const FVector Goal = Destination.Location.Location;
	if (TryTurnInPlace(Goal))
	{
		return;
	}
	if (!Destination.DirectPoints.IsEmpty())
	{
		if (!SubmitDirect(Destination.DirectPoints, TEXT("exact_ground_route"))) CancelPrevious();
		return;
	}

	if (Destination.Path.IsValid())
	{
		if (KeepHeldGoal(Goal, false))
		{
			return;
		}
		FAIMoveRequest Request(Goal);
		Request.SetAcceptanceRadius(AcceptanceRadius);
		Request.SetReachTestIncludesAgentRadius(false);
		Request.SetReachTestIncludesGoalRadius(false);
		Request.SetAllowPartialPath(false);
		Request.SetProjectGoalLocation(false);
		if (PathFollowingComponent->RequestGroundMove(Request, Destination.Path, Destination.Location, DebugClickId, !bInitialClick).IsValid())
		{
			RecordAcceptedGoal(Goal, &Destination.Location);
			return;
		}
	}
	else
	{
		// A nearby click still drives input up to the standing point.
		const FVector DirectTarget = FVector::DistSquared2D(Goal, Movement->GetFeetLocation()) <= UE_SMALL_NUMBER
			? SearchLocation : Goal;
		if (FindAndSubmitDirect(DirectTarget, TEXT("nearby_standing_point")))
		{
			return;
		}
	}
	if (!FindAndSubmitDirect(SearchLocation, TEXT("validated_path_request_rejected")))
	{
		CancelPrevious();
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

	bool FindNearestNavLocation(const UNavigationSystemV1& NavSys, const FVector& Point, const FVector& NearExtent,
		FNavLocation& OutLocation)
	{
		if (NavSys.ProjectPointToNavigation(Point, OutLocation, NearExtent))
		{
			return true;
		}

		// 1) 범위를 넓혀 가며 찾는다. 대부분은 이것으로 가장 가까운 지점이 나온다.
		double BestDistSq = TNumericLimits<double>::Max();
		bool bFound = false;
		for (const float Radius : WideNavSearchRadii)
		{
			if (NavSys.ProjectPointToNavigation(Point, OutLocation, FVector(Radius, Radius, WideNavSearchHalfHeight)))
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
					if (!NavSys.ProjectPointToNavigation(CellCenter, Candidate, CellExtent))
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
			if (NavSys.ProjectPointToNavigation(Toward, Candidate, CellExtent)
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
	if (bBossIntroInputBlocked || IsResultPhase() || IsPawnCombatControlBlocked()) return;
	if (!IsValid(GetPawn()))
	{
		return;
	}

	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!IsValid(NavSys))
	{
		return;
	}

	// 벽이나 이동할 수 없는 곳을 클릭해도 무시하지 않고,
	// 갈 수 있는 가장 가까운 지점까지 가게 한다.
	FNavLocation NavLocation;
	if (!ASPlayerControllerPrivate::FindNearestNavLocation(*NavSys, Destination, NavProjectExtent, NavLocation))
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
	const uint32 DebugClickId = ASPlayerGroundMoveNavigation::BeginDebugClick();
	const auto LogInputOutcome = [DebugClickId](const TCHAR* Outcome)
	{
		if (DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u input_outcome=%s"), DebugClickId, Outcome);
		}
	};
	if (DebugClickId)
	{
		float MouseX = 0.0f;
		float MouseY = 0.0f;
		const bool bHasMousePosition = GetMousePosition(MouseX, MouseY);
		UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u input=move_started controller=%s mouseValid=%d mouse=(%.1f,%.1f)"),
			DebugClickId, *GetNameSafe(this), bHasMousePosition, MouseX, MouseY);
	}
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
	LastGroundMoveIntent.Reset();
	LastGroundMoveDestination.Reset();
	bInteractionClickHeld = false;
	if (IsPawnCombatControlBlocked())
	{
		LogInputOutcome(TEXT("combat_control_blocked"));
		return;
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
	bool bRightClickAttackEnabled = true;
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

	MoveTowardCursor(true, DebugClickId);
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
	MoveTowardCursor(false);
}

void AASPlayerController::OnMoveCompleted()
{
	bMoveInputHeld = false;
	bGroundMoveHoldStopped = false;
	LastGroundMoveIntent.Reset();
	LastGroundMoveDestination.Reset();
	bInteractionClickHeld = false;
}

void AASPlayerController::StopMovement()
{
	if (bMoveInputHeld && LastGroundMoveIntent.IsSet()) bGroundMoveHoldStopped = true;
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
	if (ItemInteractionComponent->IsInventoryOpen() || ItemInteractionComponent->IsLootOpen()
		|| CraftingComponent->IsCraftingOpen() || IsInGameMenuOpen()) return;

	if (AASPlayerCameraManager* CameraManager = GetASPlayerCameraManager())
	{
		CameraManager->AddZoomInput(Value.Get<float>());
	}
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
	if (!HumanoidDistanceText && GetLocalPlayer() && GetWorld()->GetGameViewport())
	{
		HumanoidDistanceOverlay = SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(20, 180))
			[SAssignNew(HumanoidDistanceText, STextBlock).ColorAndOpacity(FLinearColor::White)];
		HumanoidDistanceOverlay->SetVisibility(EVisibility::HitTestInvisible);
		GetWorld()->GetGameViewport()->AddViewportWidgetForPlayer(GetLocalPlayer(), HumanoidDistanceOverlay.ToSharedRef(), 100);
	}
	if (HumanoidDistanceText)
	{
		HumanoidDistanceText->SetText(FText::FromString(Message + TEXT("  [0: record]")));
		HumanoidDistanceOverlay->SetVisibility(Boss ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	}
	if (bRecord)
	{
		UE_LOG(LogApocalypseSurvival, Display, TEXT("%s"), *Message);
		if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 100.0f, FColor::Yellow, Message);
	}
#endif
}
