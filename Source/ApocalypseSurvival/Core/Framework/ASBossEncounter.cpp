#include "Core/Framework/ASBossEncounter.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/UI/ASBossHealthBarWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ViewModels/ASBossHealthBarViewModel.h"
#include "Core/UI/ViewModels/ASStatusEffectListViewModel.h"
#include "Engine/DataTable.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Brushes/SlateColorBrush.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "MapSystem/Vision/ASFogDisplayComponent.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FName BossHealthBarHUDName(TEXT("BossHealthBar"));
	constexpr int32 BossHealthBarZOrder = 50;

	class SASBossIntroOverlay : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SASBossIntroOverlay) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const TSharedRef<SWidget>& Content) { ChildSlot[Content]; }
		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent&) override { return FReply::Handled(); }
		virtual FReply OnKeyUp(const FGeometry&, const FKeyEvent&) override { return FReply::Handled(); }
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	};
}

AASBossEncounter::AASBossEncounter()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
}

void AASBossEncounter::InitializeBoss(AASMonsterCharacter* InBoss)
{
	check(HasAuthority());
	Boss = InBoss;
	PreparationStartTime = FPlatformTime::Seconds();
	bBossWasAlwaysRelevant = Boss->bAlwaysRelevant;
	Boss->bAlwaysRelevant = true;
	Boss->ForceNetUpdate();
#if !UE_BUILD_SHIPPING
	if (const UASAbilitySystemComponent* Abilities = Boss->GetASAbilitySystemComponent())
	{
		UE_LOG(LogTemp, Log, TEXT("[BossDebug][Spawn] Boss=%s Class=%s Health=%.2f Max=%.2f"),
			*Boss->GetName(), *Boss->GetClass()->GetName(),
			Abilities->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()),
			Abilities->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute()));
	}
#endif
	ForceNetUpdate();
	OnRep_Boss();
}

void AASBossEncounter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASBossEncounter, Boss);
	DOREPLIFETIME(AASBossEncounter, IntroState);
	DOREPLIFETIME(AASBossEncounter, ReplicatedStatusEffectStacks);
}

void AASBossEncounter::OnRep_Boss()
{
	InitializeStatusEffectViewModel();
	AASPlayerController* Player = Cast<AASPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!IsValid(Boss) || !Player || !Player->IsLocalController() || !Player->PlayerState || bAcknowledged) return;
	LocalPlayer = Player;
	if (Player->GetLocalPlayer()) ResolveHealthBarClass();
	bAcknowledged = true;
	// Acknowledging the actor reference ensures the boss exists on this client before the pause.
	Player->ServerAcknowledgeBossIntro(this);
}

void AASBossEncounter::OnRep_IntroState()
{
	if (IntroState == 1 && !bIntroStarted && !bIntroFinished) MulticastBeginIntro_Implementation();
	else if (IntroState == 2 && !bIntroFinished) MulticastEndIntro_Implementation();
}

void AASBossEncounter::OnRep_StatusEffectStacks()
{
	if (StatusEffectViewModel)
	{
		StatusEffectViewModel->SetReplicatedStacks(ReplicatedStatusEffectStacks);
	}
}

void AASBossEncounter::AcknowledgePlayer(AASPlayerController* Player)
{
	if (HasAuthority() && !bIntroStarted && IsValid(Player) && Player->GetWorld() == GetWorld())
	{
		ReadyPlayers.Add(Player);
	}
}

bool AASBossEncounter::ArePlayersReady() const
{
	bool bHasPlayers = false;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const AASPlayerController* Player = Cast<AASPlayerController>(It->Get());
		if (!Player) continue;
		bHasPlayers = true;
		if (!ReadyPlayers.Contains(Player)) return false;
	}
	return bHasPlayers;
}

float AASBossEncounter::GetHealthFill(float Elapsed)
{
	return FMath::Clamp((Elapsed - 0.75f) / 2.0f, 0.0f, 1.0f);
}

float AASBossEncounter::GetCameraBlend(float Elapsed)
{
	return Elapsed < 3.75f ? FMath::Clamp(Elapsed / 0.75f, 0.0f, 1.0f)
		: FMath::Clamp((IntroDuration - Elapsed) / 0.75f, 0.0f, 1.0f);
}

void AASBossEncounter::MulticastBeginIntro_Implementation()
{
	if (bIntroStarted || bIntroFinished) return;
	IntroState = 1;
	if (HasAuthority()) ForceNetUpdate();
	bIntroStarted = true;
	IntroStartTime = FPlatformTime::Seconds();
	AWorldSettings* Settings = GetWorld()->GetWorldSettings();
	bPreviousCameraMoveableWhenPaused = GetWorld()->bIsCameraMoveableWhenPaused;
	bCameraPauseStateSaved = true;
	GetWorld()->bIsCameraMoveableWhenPaused = true;
	PreviousPauser = Settings->GetPauserPlayerState();
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	IntroPauser = Player ? Player->PlayerState : nullptr;
	Settings->SetPauserPlayerState(IntroPauser.Get());
	TryStartLocalIntro();
	EnsureHealthBar();
}

void AASBossEncounter::TryStartLocalIntro()
{
	if (bLocalIntroActive || !bIntroStarted || bIntroFinished || !IsValid(Boss)) return;
	AASPlayerController* Player = Cast<AASPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!Player || !Player->IsLocalController() || !Player->GetLocalPlayer() || !Player->GetASPlayerCameraManager()) return;
	LocalPlayer = Player;
	bLocalIntroActive = true;
	Player->SetBossIntroInputBlocked(true);
	Player->GetASPlayerCameraManager()->BeginBossIntro(Boss->GetActorLocation());
	if (UASVisibilityComponent* Visibility = Boss->FindComponentByClass<UASVisibilityComponent>())
	{
		Visibility->SetBossIntroVisible(true);
	}
	for (TActorIterator<AASFogOfWarManager> It(GetWorld()); It; ++It)
	{
		if (UASFogDisplayComponent* Fog = It->FindComponentByClass<UASFogDisplayComponent>())
		{
			Fog->SetBossIntroActive(true, Boss->GetActorLocation());
			FogDisplays.Add(Fog);
		}
	}
	CaptureHealthBarInput();
	UE_LOG(LogTemp, Log, TEXT("[Boss] Introduction started; world paused."));
}

void AASBossEncounter::ResolveHealthBarClass()
{
	if (bResolvedHealthBarClass) return;
	bResolvedHealthBarClass = true;
	const auto& WidgetAsset = GetDefault<UASFrontendSettings>()->BossHealthBarWidgetClass;
	HealthBarWidgetClass = WidgetAsset.Get();
	if (!HealthBarWidgetClass && !WidgetAsset.IsNull()
		&& FPackageName::DoesPackageExist(WidgetAsset.ToSoftObjectPath().GetLongPackageName()))
	{
		HealthBarWidgetClass = WidgetAsset.LoadSynchronous();
		if (!HealthBarWidgetClass)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Boss] Could not load boss HUD class %s"), *WidgetAsset.ToString());
		}
	}
}

void AASBossEncounter::InitializeHealthBarViewModel()
{
	if (!HealthBarViewModel)
	{
		HealthBarViewModel = NewObject<UASBossHealthBarViewModel>(this);
		HealthBarViewModel->BindBoss(Boss);
	}
	if (bIntroFinished) HealthBarViewModel->BeginCombat();
	else HealthBarViewModel->SetIntroFill(GetHealthFill(static_cast<float>(FPlatformTime::Seconds() - IntroStartTime)));
}

void AASBossEncounter::InitializeStatusEffectViewModel()
{
	if (!bIntroFinished || !IsValid(Boss) || StatusEffectViewModel) return;

	const TSoftObjectPtr<UDataTable>& TableAsset = GetDefault<UASFrontendSettings>()->StatusEffectIconTable;
	const UDataTable* Table = TableAsset.Get();
	if (!Table && !TableAsset.IsNull()
		&& FPackageName::DoesPackageExist(TableAsset.ToSoftObjectPath().GetLongPackageName()))
	{
		Table = TableAsset.LoadSynchronous();
	}

	StatusEffectViewModel = NewObject<UASStatusEffectListViewModel>(this);
	if (HasAuthority())
	{
		StatusEffectViewModel->Bind(Boss->GetAbilitySystemComponent(), Table);
		using FFields = UASStatusEffectListViewModel::FFieldNotificationClassDescriptor;
		StatusEffectViewModel->AddFieldValueChangedDelegate(FFields::ActiveEffects,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { RefreshReplicatedStatusEffectStacks(); }));
		RefreshReplicatedStatusEffectStacks();
	}
	else
	{
		StatusEffectViewModel->Bind(nullptr, Table);
		OnRep_StatusEffectStacks();
	}

	if (HealthBarWidget)
	{
		HealthBarWidget->SetStatusEffectViewModel(StatusEffectViewModel);
	}
}

void AASBossEncounter::RefreshReplicatedStatusEffectStacks()
{
	TArray<FASStatusEffectStack> NewStacks;
	const TArray<FASActiveStatusEffect>& Effects = StatusEffectViewModel->GetActiveEffects();
	NewStacks.Reserve(Effects.Num());
	for (const FASActiveStatusEffect& Effect : Effects)
	{
		FASStatusEffectStack& Stack = NewStacks.AddDefaulted_GetRef();
		Stack.EffectTag = Effect.Definition.EffectTag;
		Stack.StackCount = Effect.StackCount;
	}
	if (ReplicatedStatusEffectStacks != NewStacks)
	{
		ReplicatedStatusEffectStacks = MoveTemp(NewStacks);
		ForceNetUpdate();
	}
}

bool AASBossEncounter::EnsureHealthBar()
{
	if (!IsValid(Boss) || GetNetMode() == NM_DedicatedServer) return false;
	AASPlayerController* Player = Cast<AASPlayerController>(GetWorld()->GetFirstPlayerController());
	UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
	ULocalPlayer* OwningPlayer = Player ? Player->GetLocalPlayer() : nullptr;
	if (!Player || !Player->IsLocalController() || !OwningPlayer || !Viewport || !FSlateApplication::IsInitialized()) return false;
	InitializeStatusEffectViewModel();
	if (LegacyHealthBar) return true;

	ResolveHealthBarClass();
	if (HealthBarWidgetClass)
	{
		UASUIManagerSubsystem* UI = OwningPlayer->GetSubsystem<UASUIManagerSubsystem>();
		if (!UI) return false;
		if (const UUserWidget* Registered = UI->GetHUD(BossHealthBarHUDName))
		{
			return Registered == HealthBarWidget;
		}

		if (HealthBarWidget)
		{
			HealthBarWidget->SetStatusEffectViewModel(nullptr);
			HealthBarWidget->SetViewModel(nullptr);
		}
		HealthBarWidget = Cast<UASBossHealthBarWidget>(UI->OpenHUD(BossHealthBarHUDName, HealthBarWidgetClass, BossHealthBarZOrder));
		if (!HealthBarWidget) return false;
		HealthBarUI = UI;
		InitializeHealthBarViewModel();
		HealthBarWidget->SetViewModel(HealthBarViewModel);
		HealthBarWidget->SetStatusEffectViewModel(StatusEffectViewModel);
		HealthBarWidget->SetIntroInputCapture(false);
	}
	else
	{
		// Keep the existing display usable while the configured Widget Blueprint is absent.
		InitializeHealthBarViewModel();
		BuildLegacyHealthBar();
		LegacyHealthBar->SetVisibility(EVisibility::HitTestInvisible);
		Viewport->AddViewportWidgetContent(LegacyHealthBar.ToSharedRef(), BossHealthBarZOrder);
	}

	CaptureHealthBarInput();
	return true;
}

void AASBossEncounter::CaptureHealthBarInput()
{
	if (!bLocalIntroActive || bIntroFinished || !FSlateApplication::IsInitialized()) return;
	TSharedPtr<SWidget> InputWidget = LegacyHealthBar;
	if (HealthBarWidget)
	{
		HealthBarWidget->SetIntroInputCapture(true);
		InputWidget = HealthBarWidget->TakeWidget();
	}
	else if (LegacyHealthBar)
	{
		LegacyHealthBar->SetVisibility(EVisibility::Visible);
	}
	if (!InputWidget) return;
	FSlateApplication& Slate = FSlateApplication::Get();
	if (!bHealthBarInputCaptured)
	{
		PreviousKeyboardFocus = Slate.GetKeyboardFocusedWidget();
		bHealthBarInputCaptured = true;
	}
	Slate.SetKeyboardFocus(InputWidget);
}

void AASBossEncounter::BuildLegacyHealthBar()
{
	// Use runtime brushes instead of the application's editor-dependent progress bar style.
	static const FProgressBarStyle BossHealthStyle = FProgressBarStyle()
		.SetBackgroundImage(FSlateColorBrush(FLinearColor(0.08f, 0.08f, 0.08f, 1.0f)))
		.SetFillImage(FSlateColorBrush(FLinearColor::White));
	const TWeakObjectPtr<UASBossHealthBarViewModel> Model(HealthBarViewModel.Get());
	const TSharedRef<SWidget> Content = SNew(SVerticalBox)
	+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 35.0f)
	[
		SNew(SBox).WidthOverride(720.0f)
		[
			SNew(SBorder).Padding(12.0f).BorderBackgroundColor(FLinearColor(0.03f, 0.03f, 0.03f, 0.95f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 22)).ColorAndOpacity(FLinearColor::White)
					.Text_Lambda([Model] { return Model.IsValid() ? Model->GetBossName() : FText::GetEmpty(); }) ]
				+ SVerticalBox::Slot().AutoHeight()
				[ SNew(SBox).HeightOverride(22.0f)
					[ SNew(SProgressBar).Style(&BossHealthStyle).BarFillStyle(EProgressBarFillStyle::Scale)
						.Percent_Lambda([Model]() -> TOptional<float> { return Model.IsValid() ? Model->GetHealthFill() : 0.0f; })
						.FillColorAndOpacity(FLinearColor(0.65f, 0.015f, 0.02f)) ] ]
			]
		]
	];
	LegacyHealthBar = SNew(SASBossIntroOverlay, Content);
}

void AASBossEncounter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bAcknowledged) OnRep_Boss();
	if (bIntroStarted && !bIntroFinished) TryStartLocalIntro();
	if (bIntroStarted || bIntroFinished) EnsureHealthBar();
	if (HasAuthority() && !bIntroStarted && !bIntroFinished)
	{
		if (ArePlayersReady()) MulticastBeginIntro();
		else if (FPlatformTime::Seconds() - PreparationStartTime > 15.0)
		{
			UE_LOG(LogTemp, Error, TEXT("[Boss] Introduction cancelled: a client did not acknowledge the boss."));
			Destroy();
			return;
		}
	}
	if (bIntroStarted && !bIntroFinished)
	{
		const float Elapsed = static_cast<float>(FPlatformTime::Seconds() - IntroStartTime);
		if (bLocalIntroActive || HealthBarViewModel) UpdateLocalIntro(Elapsed);
		if (HasAuthority() && Elapsed >= IntroDuration) MulticastEndIntro();
	}
	else if (bIntroFinished && HealthBarViewModel)
	{
		HealthBarViewModel->Advance(GetWorld()->IsPaused() ? 0.0 : DeltaSeconds);
	}
	if (HasAuthority())
	{
		const AASGameState* State = GetWorld()->GetGameState<AASGameState>();
		if (IsValid(Boss) && Boss->IsDead() && !bDeathReported)
		{
			bDeathReported = true;
			if (AASGameMode* Mode = GetWorld()->GetAuthGameMode<AASGameMode>()) Mode->OnBossDefeated();
		}
		if (!IsValid(Boss) || Boss->IsDead() || (State && State->GetCurrentPhase() != EGamePhase::Night)) Destroy();
	}
}

void AASBossEncounter::UpdateLocalIntro(float Elapsed)
{
	if (AASPlayerCameraManager* Camera = bLocalIntroActive && LocalPlayer.IsValid() ? LocalPlayer->GetASPlayerCameraManager() : nullptr)
	{
		Camera->SetBossIntroBlend(GetCameraBlend(Elapsed));
	}
	if (HealthBarViewModel) HealthBarViewModel->SetIntroFill(GetHealthFill(Elapsed));
}

void AASBossEncounter::MulticastEndIntro_Implementation()
{
	if (bIntroFinished) return;
	IntroState = 2;
	if (HasAuthority()) ForceNetUpdate();
	bIntroFinished = true;
	if (HealthBarViewModel) HealthBarViewModel->BeginCombat();
	InitializeStatusEffectViewModel();
	EnsureHealthBar();
	FinishLocalIntro();
	if (HasAuthority() && IsValid(Boss)) Boss->SetBossIntroPending(false);
	UE_LOG(LogTemp, Log, TEXT("[Boss] Introduction finished; camera and world restored."));
}

void AASBossEncounter::FinishLocalIntro()
{
	if (bLocalIntroActive)
	{
		if (LocalPlayer.IsValid())
		{
			if (AASPlayerCameraManager* Camera = LocalPlayer->GetASPlayerCameraManager()) Camera->EndBossIntro();
			LocalPlayer->SetBossIntroInputBlocked(false);
		}
		if (IsValid(Boss))
		{
			if (UASVisibilityComponent* Visibility = Boss->FindComponentByClass<UASVisibilityComponent>()) Visibility->SetBossIntroVisible(false);
		}
		for (const TWeakObjectPtr<UASFogDisplayComponent>& Fog : FogDisplays)
		{
			if (Fog.IsValid()) Fog->SetBossIntroActive(false);
		}
		FogDisplays.Reset();
		bLocalIntroActive = false;
	}
	if (bHealthBarInputCaptured)
	{
		if (HealthBarWidget) HealthBarWidget->SetIntroInputCapture(false);
		if (LegacyHealthBar) LegacyHealthBar->SetVisibility(EVisibility::HitTestInvisible);
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication& Slate = FSlateApplication::Get();
			if (const TSharedPtr<SWidget> Focus = PreviousKeyboardFocus.Pin()) Slate.SetKeyboardFocus(Focus);
			else Slate.SetAllUserFocusToGameViewport();
		}
		PreviousKeyboardFocus.Reset();
		bHealthBarInputCaptured = false;
	}
	if (bCameraPauseStateSaved && GetWorld())
	{
		GetWorld()->bIsCameraMoveableWhenPaused = bPreviousCameraMoveableWhenPaused;
		bCameraPauseStateSaved = false;
	}
	if (bIntroStarted && GetWorld())
	{
		AWorldSettings* Settings = GetWorld()->GetWorldSettings();
		if (Settings->GetPauserPlayerState() == IntroPauser.Get()) Settings->SetPauserPlayerState(PreviousPauser.Get());
	}
}

void AASBossEncounter::RemoveHealthBar()
{
	if (HealthBarWidget)
	{
		HealthBarWidget->SetStatusEffectViewModel(nullptr);
		HealthBarWidget->SetViewModel(nullptr);
		if (UASUIManagerSubsystem* UI = HealthBarUI.Get(); UI && UI->GetHUD(BossHealthBarHUDName) == HealthBarWidget)
		{
			UI->CloseHUD(BossHealthBarHUDName);
		}
		HealthBarWidget = nullptr;
		HealthBarUI.Reset();
	}
	if (LegacyHealthBar && GetWorld() && GetWorld()->GetGameViewport())
	{
		GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(LegacyHealthBar.ToSharedRef());
	}
	LegacyHealthBar.Reset();
	if (HealthBarViewModel)
	{
		HealthBarViewModel->UnbindBoss();
		HealthBarViewModel = nullptr;
	}
}

void AASBossEncounter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if !UE_BUILD_SHIPPING
	const AASGameState* State = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	UE_LOG(LogTemp, Log, TEXT("[BossDebug][UIRemoved] Boss=%s NetMode=%d BossValid=%d BossDead=%d Phase=%d EndPlayReason=%d"),
		*GetNameSafe(Boss), static_cast<int32>(GetNetMode()), IsValid(Boss), IsValid(Boss) && Boss->IsDead(),
		State ? static_cast<int32>(State->GetCurrentPhase()) : -1, static_cast<int32>(EndPlayReason));
#endif
	FinishLocalIntro();
	RemoveHealthBar();
	if (StatusEffectViewModel)
	{
		StatusEffectViewModel->RemoveAllFieldValueChangedDelegates(this);
		StatusEffectViewModel->Unbind();
		StatusEffectViewModel = nullptr;
	}
	if (HasAuthority() && IsValid(Boss))
	{
		Boss->bAlwaysRelevant = bBossWasAlwaysRelevant;
		if (EndPlayReason == EEndPlayReason::Destroyed) Boss->SetBossIntroPending(false);
	}
	Super::EndPlay(EndPlayReason);
}
