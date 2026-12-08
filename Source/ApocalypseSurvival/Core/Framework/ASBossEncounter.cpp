#include "Core/Framework/ASBossEncounter.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Settings/ASBossIntroSettings.h"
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
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Animation/AnimInstance.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "MapSystem/Vision/ASFogDisplayComponent.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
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
	IntroLandingLocation = InBoss->GetActorLocation();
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
	DOREPLIFETIME(AASBossEncounter, IntroLandingLocation);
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
	if (IntroState == 1 && !bIntroStarted && !bIntroFinished) MulticastBeginIntro_Implementation(IntroLandingLocation);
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

float AASBossEncounter::GetLandingMontageStartTime(float FlightDuration, float ImpactTime, float StartPosition, float PlayRate)
{
	if (!FMath::IsFinite(FlightDuration) || !FMath::IsFinite(ImpactTime) || !FMath::IsFinite(StartPosition) || !FMath::IsFinite(PlayRate)) return 0.0f;
	const float RateMagnitude = FMath::Abs(PlayRate);
	if (RateMagnitude <= KINDA_SMALL_NUMBER) return 0.0f;
	const float RemainingToImpact = PlayRate < 0.0f
		? FMath::Abs(StartPosition - ImpactTime)
		: FMath::Max(ImpactTime - FMath::Max(StartPosition, 0.0f), 0.0f);
	return FMath::Max(0.0f, FlightDuration - RemainingToImpact / RateMagnitude);
}

float AASBossEncounter::GetHealthFill(float Elapsed)
{
	return GetHealthFill(Elapsed, GetDefault<UASBossIntroSettings>()->IntroDuration);
}

float AASBossEncounter::GetHealthFill(float Elapsed, float InIntroDuration)
{
	return FMath::Clamp((FMath::Min(Elapsed, InIntroDuration) - 0.75f) / 2.0f, 0.0f, 1.0f);
}

float AASBossEncounter::GetCameraBlend(float Elapsed)
{
	return GetCameraBlend(Elapsed, GetDefault<UASBossIntroSettings>()->IntroDuration);
}

float AASBossEncounter::GetCameraBlend(float Elapsed, float InIntroDuration)
{
	return Elapsed < InIntroDuration - 0.75f ? FMath::Clamp(Elapsed / 0.75f, 0.0f, 1.0f)
		: FMath::Clamp((InIntroDuration - Elapsed) / 0.75f, 0.0f, 1.0f);
}

FVector AASBossEncounter::ComputeFlightLocation(const FVector& Landing, const FVector& StartOffset, float Elapsed, float FlightDuration, float ArcHeight)
{
	if (!FMath::IsFinite(FlightDuration) || !FMath::IsFinite(Elapsed) || !FMath::IsFinite(ArcHeight)
		|| Landing.ContainsNaN() || StartOffset.ContainsNaN() || FlightDuration <= 0.0f) return Landing;
	if (Elapsed <= 0.0f) return Landing + StartOffset;
	if (Elapsed >= FlightDuration) return Landing;
	const float Alpha = FMath::Clamp(Elapsed / FlightDuration, 0.0f, 1.0f);
	const float SmoothAlpha = FMath::SmoothStep(0.0f, 1.0f, Alpha);
	FVector Location = Landing;
	Location.X += StartOffset.X * (1.0f - SmoothAlpha);
	Location.Y += StartOffset.Y * (1.0f - SmoothAlpha);
	Location.Z += StartOffset.Z * (1.0f - Alpha);
	Location.Z += 4.0f * Alpha * (1.0f - Alpha) * ArcHeight;
	return Location;
}

FVector AASBossEncounter::ComputeBossIntroShake(float TimeSinceLanding, float Amplitude, float Frequency, float Duration)
{
	if (!FMath::IsFinite(TimeSinceLanding) || !FMath::IsFinite(Amplitude) || !FMath::IsFinite(Frequency) || !FMath::IsFinite(Duration)
		|| TimeSinceLanding < 0.0f || TimeSinceLanding >= Duration || Amplitude <= 0.0f || Duration <= 0.0f) return FVector::ZeroVector;
	const float Envelope = 1.0f - FMath::Clamp(TimeSinceLanding / Duration, 0.0f, 1.0f);
	const float Phase = TimeSinceLanding * Frequency * 2.0f * PI;
	FVector Shake(FMath::Cos(Phase), FMath::Sin(Phase * 1.37f + 0.7f) * 0.55f,
		FMath::Cos(Phase * 0.83f) * 0.35f);
	Shake = Shake.GetClampedToMaxSize(1.0f);
	return Shake * Amplitude * Envelope;
}

void AASBossEncounter::MulticastBeginIntro_Implementation(const FVector& LandingLocation)
{
	if (bIntroStarted || bIntroFinished) return;
	IntroState = 1;
	if (HasAuthority()) ForceNetUpdate();
	bIntroStarted = true;
	IntroStartTime = FPlatformTime::Seconds();
	LastIntroTickTime = IntroStartTime;
	IntroLandingLocation = LandingLocation;
	InitializeBossIntroMotion();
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
	InitializeBossIntroMotion();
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

void AASBossEncounter::InitializeBossIntroMotion()
{
	if (bBossIntroMotionInitialized || !IsValid(Boss)) return;
	bBossIntroMotionInitialized = true;
	const UASBossIntroSettings* IntroSettings = GetDefault<UASBossIntroSettings>();
	ActiveProfile = IntroSettings->ResolveProfile(Boss);
	const FVector ApproachDirection = (-Boss->GetActorForwardVector()).RotateAngleAxis(
	ActiveProfile.FlightApproachYawOffset, FVector::UpVector).GetSafeNormal();
	IntroStartOffset = ApproachDirection * ActiveProfile.FlightStartDistance
		+ FVector::UpVector * ActiveProfile.FlightStartHeight;
	if (UCharacterMovementComponent* Movement = Boss->GetCharacterMovement())
	{
		IntroMovement = Movement;
		PreviousMovementMode = Movement->MovementMode;
		PreviousCustomMovementMode = Movement->CustomMovementMode;
		PreviousBossVelocity = Movement->Velocity;
		bMovementStateSaved = true;
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
	if (USkeletalMeshComponent* Mesh = Boss->GetMesh())
	{
		IntroMesh = Mesh;
		bPreviousMeshTickEvenWhenPaused = Mesh->PrimaryComponentTick.bTickEvenWhenPaused;
		bMeshTickPausedSaved = true;
		Mesh->PrimaryComponentTick.bTickEvenWhenPaused = true;
	}
	IntroRoarMontage = ActiveProfile.RoarMontage.LoadSynchronous();
	IntroFlightMontage = ActiveProfile.FlightMontage.LoadSynchronous();
	IntroLandingMontage = ActiveProfile.LandingMontage.LoadSynchronous();
	IntroSheatheMontage = ActiveProfile.SheatheMontage.LoadSynchronous();
	IntroRoarSound = ActiveProfile.RoarSound.LoadSynchronous();
	IntroLandingSound = ActiveProfile.LandingSound.LoadSynchronous();
	if (!IsValid(IntroRoarMontage.Get()) && ActiveProfile.bFallbackToPhaseTransitionMontage)
	{
		if (const UASHumanoidBossPhaseComponent* Phase = Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>())
		{
			IntroRoarMontage = Phase->TransitionMontage;
		}
	}
	if (USkeletalMeshComponent* Mesh = IntroMesh.Get()) IntroAnimInstance = Mesh->GetAnimInstance();
	// 비행 몽타주는 연출 시작 즉시 재생한다. 없으면 기본 포즈로 날아온다.
	if (IntroAnimInstance.IsValid() && IsValid(IntroFlightMontage.Get()))
	{
		IntroAnimInstance->Montage_Play(IntroFlightMontage.Get(), ActiveProfile.FlightMontagePlayRate);
		bIntroAnimActive = true;
	}
	Boss->SetActorLocation(IntroLandingLocation + IntroStartOffset, false, nullptr, ETeleportType::TeleportPhysics);
}

void AASBossEncounter::ResolveHealthBarClass()
{
	if (bResolvedHealthBarClass) return;
	bResolvedHealthBarClass = true;
	const auto& WidgetAsset = GetDefault<UASFrontendSettings>()->BossHealthBarWidgetClass;
	HealthBarWidgetClass = WidgetAsset.Get();
	if (!HealthBarWidgetClass && !WidgetAsset.IsNull())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Boss] HUD class was not preloaded: %s"), *WidgetAsset.ToString());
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
	else HealthBarViewModel->SetIntroFill(GetHealthFill(static_cast<float>(FPlatformTime::Seconds() - IntroStartTime), bBossIntroMotionInitialized ? ActiveProfile.IntroDuration : GetDefault<UASBossIntroSettings>()->IntroDuration));
}

void AASBossEncounter::InitializeStatusEffectViewModel()
{
	if (!bIntroFinished || !IsValid(Boss) || StatusEffectViewModel) return;

	const TSoftObjectPtr<UDataTable>& TableAsset = GetDefault<UASFrontendSettings>()->StatusEffectIconTable;
	const UDataTable* Table = TableAsset.Get();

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
		if (ArePlayersReady()) MulticastBeginIntro(IntroLandingLocation);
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
		UpdateLocalIntro(Elapsed);
		// 보스가 없어 프로필이 정해지지 않았어도 기본 길이로 반드시 끝낸다(타임아웃 안전장치).
		const float ActiveIntroDuration = bBossIntroMotionInitialized ? ActiveProfile.IntroDuration : GetDefault<UASBossIntroSettings>()->IntroDuration;
		if (HasAuthority() && Elapsed >= ActiveIntroDuration) MulticastEndIntro();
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
	const double Now = FPlatformTime::Seconds();
	const float RealDelta = static_cast<float>(FMath::Max(0.0, Now - LastIntroTickTime));
	LastIntroTickTime = Now;
	if (IsValid(Boss))
	{
		const FVector FlightLocation = ComputeFlightLocation(IntroLandingLocation, IntroStartOffset, Elapsed,
			ActiveProfile.FlightDuration, ActiveProfile.FlightArcHeight);
		Boss->SetActorLocation(FlightLocation, false, nullptr, ETeleportType::TeleportPhysics);
		if (!bLandingTriggered && Elapsed >= ActiveProfile.FlightDuration)
		{
			bLandingTriggered = true;
			if (USoundBase* Landing = IntroLandingSound.Get())
			{
				UAudioComponent* Audio = NewObject<UAudioComponent>(this);
				Audio->SetSound(Landing);
				Audio->bIsUISound = true;
				Audio->bAutoDestroy = true;
				Audio->bAutoActivate = false;
				Audio->RegisterComponent();
				Audio->SetWorldLocation(IntroLandingLocation);
				Audio->Play();
			}
			// 착지 충격 이펙트는 각 클라이언트가 로컬로 재생한다(복제하지 않는다). 연출 중 월드가 일시정지라 직접 진행시킨다.
			if (UParticleSystem* LandingEffect = ActiveProfile.LandingEffect.LoadSynchronous())
			{
				const FVector FeetLocation = IntroLandingLocation - FVector(0.0f, 0.0f, Boss->GetSimpleCollisionHalfHeight());
				// 월드 매니저가 틱을 관리하는 파티클은 일시정지 중 진행하지 않으므로, 스폰하는 동안만 매니저 관리를 끈다.
				IConsoleVariable* ManagerVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("fx.PSCMan.Enable"));
				const int32 PreviousManagerValue = ManagerVariable ? ManagerVariable->GetInt() : 0;
				if (ManagerVariable) ManagerVariable->Set(0, ECVF_SetByCode);
				UParticleSystemComponent* Effect = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), LandingEffect, FeetLocation,
					FRotator::ZeroRotator, FVector(ActiveProfile.LandingEffectScale), true);
				if (ManagerVariable) ManagerVariable->Set(PreviousManagerValue, ECVF_SetByCode);
				if (Effect) IntroEffects.Add(Effect);
			}
		}
	}
	// 일시정지된 월드에서는 파티클이 진행하지 않으므로 실제 경과 시간으로 직접 진행시킨다.
	if (GetWorld() && GetWorld()->IsPaused())
	{
		for (const TWeakObjectPtr<UParticleSystemComponent>& Effect : IntroEffects)
		{
			if (UParticleSystemComponent* Component = Effect.Get()) Component->TickComponent(RealDelta, LEVELTICK_All, nullptr);
		}
	}
	// 착지 몽타주(점프 후 내려치는 동작)는 타격 프레임(LandingMontageImpactTime)이 실제 착지 시각과 맞도록 비행 중에 먼저 시작한다.
	// 몽타주는 LandingMontageStartTime 위치(예: 30프레임)에서 시작해 그 포즈로 멈춘 채 공중에서 날아오고,
	// 타격 프레임(LandingMontageImpactTime, 예: 45프레임)이 착지와 맞도록 LandingStartTime에 재생을 재개한다.
	// 몽타주 에셋의 Rate Scale도 실제 재생 속도에 곱해지므로 타이밍 계산에 함께 반영한다.
	const float LandingRate = ActiveProfile.LandingMontagePlayRate
		* (IsValid(IntroLandingMontage.Get()) ? FMath::Abs(IntroLandingMontage->RateScale) : 1.0f);
	const float LandingStartTime = IsValid(IntroLandingMontage.Get())
		? GetLandingMontageStartTime(ActiveProfile.FlightDuration, ActiveProfile.LandingMontageImpactTime,
			ActiveProfile.LandingMontageStartTime, LandingRate)
		: ActiveProfile.FlightDuration;
	// 타격 이후(LandingMontageSlowdownTime부터)는 LandingMontageSlowRate배 속도로 재생한다.
	const float LandingLength = IsValid(IntroLandingMontage.Get()) ? IntroLandingMontage->GetPlayLength() : 0.0f;
	const float SlowStartPosition = FMath::Clamp(ActiveProfile.LandingMontageStartTime, 0.0f, LandingLength);
	const bool bSlowdown = LandingRate > 0.0f && ActiveProfile.LandingMontageSlowdownTime > SlowStartPosition
		&& ActiveProfile.LandingMontageSlowdownTime < LandingLength
		&& !FMath::IsNearlyEqual(ActiveProfile.LandingMontageSlowRate, 1.0f);
	const float SlowdownElapsed = LandingStartTime + (ActiveProfile.LandingMontageSlowdownTime - SlowStartPosition) / FMath::Max(LandingRate, 0.1f);
	if (!bLandingMontageStarted)
	{
		bLandingMontageStarted = true;
		if (IntroAnimInstance.IsValid() && IsValid(IntroLandingMontage.Get()))
		{
			if (IsValid(IntroFlightMontage.Get())) IntroAnimInstance->Montage_Stop(0.1f, IntroFlightMontage.Get());
			const float StartPosition = FMath::Clamp(ActiveProfile.LandingMontageStartTime, 0.0f, IntroLandingMontage->GetPlayLength());
			IntroAnimInstance->Montage_Play(IntroLandingMontage.Get(), ActiveProfile.LandingMontagePlayRate,
				EMontagePlayReturnType::MontageLength, StartPosition);
			if (LandingStartTime > 0.0f && Elapsed < LandingStartTime)
			{
				IntroAnimInstance->Montage_Pause(IntroLandingMontage.Get());
				bLandingMontagePaused = true;
			}
			bIntroAnimActive = true;
		}
	}
	if (bSlowdown && bLandingMontageStarted && !bLandingMontageSlowed && !bLandingMontagePaused && Elapsed >= SlowdownElapsed)
	{
		bLandingMontageSlowed = true;
		if (IntroAnimInstance.IsValid() && IsValid(IntroLandingMontage.Get()))
		{
			IntroAnimInstance->Montage_SetPlayRate(IntroLandingMontage.Get(),
				ActiveProfile.LandingMontagePlayRate * ActiveProfile.LandingMontageSlowRate);
		}
	}
	if (bLandingMontagePaused && Elapsed >= LandingStartTime)
	{
		bLandingMontagePaused = false;
		if (IntroAnimInstance.IsValid() && IsValid(IntroLandingMontage.Get())) IntroAnimInstance->Montage_Resume(IntroLandingMontage.Get());
	}
	if (AASPlayerCameraManager* Camera = bLocalIntroActive && LocalPlayer.IsValid() ? LocalPlayer->GetASPlayerCameraManager() : nullptr)
	{
		// 카메라는 착지점에 고정한다. 보스가 화면 밖에서 날아 들어와 착지하는 모습을 보여 주기 위함이다.
		Camera->SetBossIntroFocus(IntroLandingLocation);
		Camera->SetBossIntroBlend(GetCameraBlend(Elapsed, ActiveProfile.IntroDuration));
		if (ActiveProfile.CameraShakeAmplitude > 0.0f)
		{
			Camera->SetBossIntroShake(ComputeBossIntroShake(Elapsed - ActiveProfile.FlightDuration,
				ActiveProfile.CameraShakeAmplitude, ActiveProfile.CameraShakeFrequency, ActiveProfile.CameraShakeDuration));
		}
	}
	// 비행 몽타주(낙하 루프)가 비행 시간보다 짧으면 착지 전까지 반복 재생한다.
	if (!bLandingTriggered && bIntroAnimActive && IntroAnimInstance.IsValid() && IsValid(IntroFlightMontage.Get())
		&& !IntroAnimInstance->Montage_IsPlaying(IntroFlightMontage.Get()))
	{
		IntroAnimInstance->Montage_Play(IntroFlightMontage.Get(), ActiveProfile.FlightMontagePlayRate);
	}
	// 착지 -> (검 넣기) -> 포효(검 뽑기) 순서로 몽타주를 잇는다. 각 몽타주는 앞 몽타주가 끝나기 직전,
	// 앞의 BlendOut과 뒤의 BlendIn 중 긴 시간만큼 겹쳐 시작한다. 같은 슬롯에서 새 몽타주를 재생하면 이전 몽타주는
	// 자신의 블렌드 아웃으로 빠지므로 Montage_Stop은 부르지 않는다(사이에 기본 아이들로 돌아가는 튐을 막는다).
	// 검 뽑기(Equip_02)는 맨손 아이들 자세에서 시작하고 착지는 검 든 자세로 끝나므로, 사이에 검 넣기(Equip_01)를 둔다.
	auto MontageTime = [](const UAnimMontage* Montage, float PlayRate)
	{
		return IsValid(Montage) ? Montage->GetPlayLength() / FMath::Max(PlayRate, 0.1f) : 0.0f;
	};
	auto Overlap = [](const UAnimMontage* Previous, const UAnimMontage* Next, float PreviousTime)
	{
		return IsValid(Previous) && IsValid(Next)
			? FMath::Clamp(FMath::Max(Previous->BlendOut.GetBlendTime(), Next->BlendIn.GetBlendTime()), 0.0f, PreviousTime) : 0.0f;
	};
	const float SlowRate = LandingRate * ActiveProfile.LandingMontageSlowRate;
	const float LandingMontageTime = bSlowdown
		? (ActiveProfile.LandingMontageSlowdownTime - SlowStartPosition) / FMath::Max(LandingRate, 0.1f)
			+ (LandingLength - ActiveProfile.LandingMontageSlowdownTime) / FMath::Max(SlowRate, 0.1f)
		: IsValid(IntroLandingMontage.Get())
			? (LandingRate < 0.0f ? SlowStartPosition : LandingLength - SlowStartPosition) / FMath::Max(FMath::Abs(LandingRate), 0.1f)
			: 0.0f;
	const float SheatheMontageTime = MontageTime(IntroSheatheMontage.Get(), ActiveProfile.SheatheMontagePlayRate);
	const bool bHasSheathe = IsValid(IntroSheatheMontage.Get());
	const float SheatheStartTime = LandingStartTime + LandingMontageTime
		- Overlap(IntroLandingMontage.Get(), IntroSheatheMontage.Get(), LandingMontageTime);
	if (bHasSheathe && !bSheatheStarted && Elapsed >= SheatheStartTime)
	{
		bSheatheStarted = true;
		if (IntroAnimInstance.IsValid())
		{
			IntroAnimInstance->Montage_Play(IntroSheatheMontage.Get(), ActiveProfile.SheatheMontagePlayRate);
			bIntroAnimActive = true;
		}
	}
	const UAnimMontage* PreviousMontage = bHasSheathe ? IntroSheatheMontage.Get() : IntroLandingMontage.Get();
	const float PreviousEnd = bHasSheathe ? SheatheStartTime + SheatheMontageTime
		: LandingStartTime + LandingMontageTime;
	const float PreviousTime = bHasSheathe ? SheatheMontageTime : LandingMontageTime;
	const float RoarStartTime = PreviousEnd - Overlap(PreviousMontage, IntroRoarMontage.Get(), PreviousTime) + ActiveProfile.RoarStartDelay;
	if (!bRoarStarted && Elapsed >= RoarStartTime)
	{
		bRoarStarted = true;
		if (IsValid(IntroRoarMontage.Get()) && IntroAnimInstance.IsValid())
		{
			IntroAnimInstance->Montage_Play(IntroRoarMontage.Get(), ActiveProfile.RoarPlayRate);
			bIntroAnimActive = true;
		}
		if (!bRoarSoundPlayed)
		{
			bRoarSoundPlayed = true;
			if (USoundBase* Roar = IntroRoarSound.Get())
			{
				UAudioComponent* Audio = NewObject<UAudioComponent>(this);
				Audio->SetSound(Roar);
				Audio->SetVolumeMultiplier(ActiveProfile.RoarSoundVolumeMultiplier);
				Audio->bIsUISound = true;
				Audio->bAutoDestroy = true;
				Audio->bAutoActivate = false;
				Audio->RegisterComponent();
				Audio->SetWorldLocation(IsValid(Boss) ? Boss->GetActorLocation() : IntroLandingLocation);
				Audio->Play();
			}
		}
	}
	if (bIntroAnimActive && IntroAnimInstance.IsValid() && RealDelta > 0.0f)
	{
		// Paused worlds can provide zero animation delta, so advance the pose using measured real time.
		if (USkeletalMeshComponent* Mesh = IntroMesh.Get())
		{
			Mesh->TickAnimation(RealDelta, false);
			Mesh->RefreshBoneTransforms();
		}
	}
	if (HealthBarViewModel) HealthBarViewModel->SetIntroFill(GetHealthFill(Elapsed, ActiveProfile.IntroDuration));
}

void AASBossEncounter::MulticastEndIntro_Implementation()
{
	if (bIntroFinished) return;
	IntroState = 2;
	if (HasAuthority()) ForceNetUpdate();
	bIntroFinished = true;
	if (bIntroStarted && IsValid(Boss)) Boss->SetActorLocation(IntroLandingLocation, false, nullptr, ETeleportType::TeleportPhysics);
	if (HealthBarViewModel) HealthBarViewModel->BeginCombat();
	InitializeStatusEffectViewModel();
	EnsureHealthBar();
	FinishLocalIntro();
	if (HasAuthority() && IsValid(Boss)) Boss->SetBossIntroPending(false);
	UE_LOG(LogTemp, Log, TEXT("[Boss] Introduction finished; camera and world restored."));
}

void AASBossEncounter::FinishLocalIntro()
{
	RestoreBossIntroState();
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

bool AASBossEncounter::ShouldSnapBossToLanding(bool bInIntroStarted, bool bInIntroFinished)
{
	// 연출이 끝난 뒤(전투 중, 사망 포함)에는 보스를 착지점으로 되돌리면 안 된다. 정상 종료의 스냅은 MulticastEndIntro가 직접 한다.
	return bInIntroStarted && !bInIntroFinished;
}

void AASBossEncounter::RestoreBossIntroState()
{
	if (ShouldSnapBossToLanding(bIntroStarted, bIntroFinished) && IsValid(Boss))
	{
		Boss->SetActorLocation(IntroLandingLocation, false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (IntroAnimInstance.IsValid())
	{
		if (IsValid(IntroFlightMontage.Get())) IntroAnimInstance->Montage_Stop(0.1f, IntroFlightMontage.Get());
		if (IsValid(IntroLandingMontage.Get())) IntroAnimInstance->Montage_Stop(0.1f, IntroLandingMontage.Get());
		if (IsValid(IntroSheatheMontage.Get())) IntroAnimInstance->Montage_Stop(0.1f, IntroSheatheMontage.Get());
		if (IsValid(IntroRoarMontage.Get())) IntroAnimInstance->Montage_Stop(0.1f, IntroRoarMontage.Get());
	}
	bIntroAnimActive = false;
	if (bMeshTickPausedSaved)
	{
		if (USkeletalMeshComponent* Mesh = IntroMesh.Get()) Mesh->PrimaryComponentTick.bTickEvenWhenPaused = bPreviousMeshTickEvenWhenPaused;
		bMeshTickPausedSaved = false;
	}
	if (bMovementStateSaved)
	{
		if (UCharacterMovementComponent* Movement = IntroMovement.Get())
		{
			Movement->SetMovementMode(PreviousMovementMode, PreviousCustomMovementMode);
			Movement->Velocity = PreviousBossVelocity;
		}
		bMovementStateSaved = false;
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
		Boss->SetBossIntroPending(false);
	}
	Super::EndPlay(EndPlayReason);
}
