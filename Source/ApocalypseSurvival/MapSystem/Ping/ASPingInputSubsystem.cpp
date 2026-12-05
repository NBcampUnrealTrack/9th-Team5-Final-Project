#include "MapSystem/Ping/ASPingInputSubsystem.h"

#include "ApocalypseSurvival.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/GameViewportClient.h"
#include "Engine/HitResult.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineDefines.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "Input/Events.h"
#include "Items/Crafting/ASCraftingComponent.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/WidgetPath.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/UI/ASMapWidget.h"
#include "MapSystem/UI/ASPingWheelViewModel.h"
#include "MapSystem/UI/ASPingWheelWidget.h"
#include "MapSystem/UI/ASPingWorldWidget.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "Math/Box2D.h"
#include "Slate/SObjectWidget.h"
#include "Slate/SceneViewport.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

namespace
{
	constexpr double GroundTraceDistance = 100000.0;
	constexpr double MapBoundsTolerance = 0.01;
	constexpr int32 WorldZOrder = -10;
	constexpr int32 WheelZOrder = 100;

	TSharedPtr<SViewport> GetViewportWidget(const ULocalPlayer& Player)
	{
		return Player.ViewportClient ? Player.ViewportClient->GetGameViewportWidget() : nullptr;
	}

	bool TracePingGround(const UWorld& World, const FVector& Start, const FVector& End, FHitResult& Hit)
	{
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(ASPingGround), true);
		FCollisionResponseParams Responses;
		Responses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		return World.LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params, Responses);
	}

	bool ResolveMapPingPoint(const APlayerController& Controller, FVector& Point)
	{
		const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(&Controller);
		if (!Definition)
		{
			return false;
		}

		const FBox2D Bounds(Definition->MapWorldMin, Definition->MapWorldMax);
		const FVector2D XY(Point.X, Point.Y);
		if (!Bounds.ExpandBy(MapBoundsTolerance).IsInsideOrOn(XY))
		{
			return false;
		}

		// 좌표 변환 오차로 경계를 살짝 넘은 점도 서버의 경계 검사에 맞춘다.
		const FVector2D Clamped = Bounds.GetClosestPointTo(XY);
		Point.X = Clamped.X;
		Point.Y = Clamped.Y;

		const FVector Vertical(0.0, 0.0, GroundTraceDistance);
		FHitResult Hit;
		if (TracePingGround(*Controller.GetWorld(), Point + Vertical, Point - Vertical, Hit))
		{
			Point.Z = Hit.ImpactPoint.Z;
			return true;
		}

		const APawn* ViewPawn = Cast<APawn>(Controller.GetViewTarget());
		if (!ViewPawn)
		{
			ViewPawn = Controller.GetPawnOrSpectator();
		}
		if (!ViewPawn)
		{
			return false;
		}

		Point.Z = ViewPawn->GetActorLocation().Z;
		if (const UCapsuleComponent* Capsule = ViewPawn->FindComponentByClass<UCapsuleComponent>())
		{
			Point.Z -= Capsule->GetScaledCapsuleHalfHeight();
		}
		return true;
	}
}

class FASPingInputProcessor final : public IInputProcessor
{
public:
	explicit FASPingInputProcessor(UASPingInputSubsystem& InOwner)
		: Owner(&InOwner)
	{
	}

	virtual const TCHAR* GetDebugName() const override { return TEXT("ASPingInput"); }

	virtual void Tick(const float DeltaTime, FSlateApplication& Slate, TSharedRef<ICursor> Cursor) override
	{
		CancelIfBlocked(Slate);
	}

	virtual bool HandleMouseButtonDownEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		if (!Owner.IsValid() || Event.IsTouchEvent())
		{
			return false;
		}

		if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return false;
		}

		// 포커스를 잃은 동안 버튼을 뗐으면 다음 누름에서 이전 제스처를 정리한다.
		if (bConsumeLeftRelease && Event.GetUserIndex() == GestureUser)
		{
			Owner->CancelGesture();
			bConsumeLeftRelease = false;
		}
		if (bConsumeLeftRelease || !Event.IsAltDown() || !Slate.IsActive())
		{
			return false;
		}

		const FVector2D ScreenPosition = Event.GetScreenSpacePosition();
		const FWidgetPath HitPath = Slate.LocateWindowUnderMouse(ScreenPosition, Slate.GetInteractiveTopLevelWindows(),
			false, static_cast<int32>(Event.GetUserIndex()));
		if (!Owner->BeginGestureAtScreen(ScreenPosition, HitPath))
		{
			return false;
		}

		bConsumeLeftRelease = true;
		GestureUser = Event.GetUserIndex();
		TSharedPtr<SWindow> Window = HitPath.GetWindow();
		while (Window && !Window->IsRegularWindow())
		{
			Window = Window->GetParentWindow();
		}
		GestureWindow = Window;
		return true;
	}

	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		return HandleMouseButtonDownEvent(Slate, Event);
	}

	virtual bool HandleMouseMoveEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		if (!Owner.IsValid() || !bConsumeLeftRelease || Event.IsTouchEvent() || Event.GetUserIndex() != GestureUser)
		{
			return false;
		}
		CancelIfBlocked(Slate);
		if (!Owner->TargetPoint.IsSet())
		{
			return false;
		}
		Owner->MoveGesture(Event.GetScreenSpacePosition());
		return true;
	}

	virtual bool HandleMouseButtonUpEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		if (!Owner.IsValid() || !bConsumeLeftRelease || Event.IsTouchEvent() || Event.GetUserIndex() != GestureUser
			|| Event.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return false;
		}
		CancelIfBlocked(Slate);
		bConsumeLeftRelease = false;
		GestureWindow.Reset();
		Owner->EndGesture();
		// 전처리기가 릴리스를 소비하면 Slate의 기본 플랫폼 캡처 해제 경로를 건너뛴다.
		if (Event.GetUserIndex() == FSlateApplication::CursorUserIndex && Slate.GetPressedMouseButtons().IsEmpty())
		{
			Slate.GetPlatformApplication()->SetCapture(nullptr);
		}
		return true;
	}

private:
	void CancelIfBlocked(const FSlateApplication& Slate) const
	{
		if (bConsumeLeftRelease && Owner.IsValid() && Owner->TargetPoint.IsSet()
			&& (!Slate.IsActive() || GestureWindow.Pin() != Slate.GetActiveTopLevelRegularWindow() || Owner->HasBlockingScreen()))
		{
			Owner->CancelGesture();
		}
	}

	TWeakObjectPtr<UASPingInputSubsystem> Owner;
	TWeakPtr<SWindow> GestureWindow;
	uint32 GestureUser = 0;
	bool bConsumeLeftRelease = false;
};

void UASPingInputSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	WheelViewModel = NewObject<UASPingWheelViewModel>(this);

	// 거리 컬링과 감쇠 없이 가까운 핑까지 방향만 전달한다.
	PingAttenuation = NewObject<USoundAttenuation>(this);
	FSoundAttenuationSettings& Attenuation = PingAttenuation->Attenuation;
	Attenuation.bAttenuate = false;
	Attenuation.FalloffDistance = static_cast<float>(WORLD_MAX);
	Attenuation.bSpatialize = true;
	Attenuation.SpatializationAlgorithm = SPATIALIZATION_Default;
	Attenuation.StereoSpread = 0.0f;
	Attenuation.NonSpatializedRadiusStart = 0.0f;
	Attenuation.NonSpatializedRadiusEnd = 0.0f;
	Attenuation.bAttenuateWithLPF = false;
	Attenuation.bEnableOcclusion = false;
	Attenuation.bEnableReverbSend = false;
	Attenuation.bEnablePriorityAttenuation = false;
	Attenuation.bEnableListenerFocus = false;

	PingConcurrency = NewObject<USoundConcurrency>(this);
	PingConcurrency->Concurrency.MaxCount = 16;
	PingConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopOldest;

	FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UASPingInputSubsystem::HandleWorldTick);
	FWorldDelegates::OnWorldCleanup.AddUObject(this, &UASPingInputSubsystem::HandleWorldCleanup);
}

void UASPingInputSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.RemoveAll(this);
	FWorldDelegates::OnWorldCleanup.RemoveAll(this);
	DetachFromWorld();
	WheelViewModel = nullptr;
	Super::Deinitialize();
}

void UASPingInputSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	DetachFromWorld();
	Super::PlayerControllerChanged(NewPlayerController);
}

void UASPingInputSubsystem::HandleWorldTick(UWorld* World, ELevelTick, float)
{
	ULocalPlayer& Player = *GetLocalPlayerChecked();
	APlayerController* Controller = Player.PlayerController.Get();
	if (!Controller || Controller->GetWorld() != World || !World->IsGameWorld())
	{
		return;
	}

	UASPingSubsystem* Subsystem = UASPingSubsystem::Get(Controller);
	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(Controller);
	if (!Subsystem || !Definition || !FSlateApplication::IsInitialized())
	{
		DetachFromWorld();
		return;
	}
	if (PingSubsystem.Get() != Subsystem)
	{
		DetachFromWorld();
		const TSharedPtr<SViewport> Viewport = GetViewportWidget(Player);
		if (!Viewport)
		{
			return;
		}

		FSlateApplication& Slate = FSlateApplication::Get();
		InputProcessor = MakeShared<FASPingInputProcessor>(*this);
		if (!Slate.RegisterInputPreProcessor(InputProcessor, 0))
		{
			InputProcessor.Reset();
			return;
		}
		PingSubsystem = Subsystem;
		Slate.OnApplicationActivationStateChanged().AddUObject(this, &UASPingInputSubsystem::HandleApplicationActivationChanged);
	}
	if (bWheelShown)
	{
		WheelViewModel->SetJammed(ASMapAbilityUtils::HasJammedTag(Controller->GetPawn()));
	}
	if (!WorldWidget)
	{
		if (!LoadedWorldWidgetClass && !bWorldWidgetClassLoadFailed)
		{
			LoadedWorldWidgetClass = Definition->PingWorldWidgetClass.LoadSynchronous(LOAD_NoWarn);
			if (!LoadedWorldWidgetClass)
			{
				bWorldWidgetClassLoadFailed = true;
				if (Definition->PingWorldWidgetClass.IsNull())
				{
					UE_LOG(LogApocalypseSurvival, Warning, TEXT("Map definition has no PingWorldWidgetClass. Using the native widget."));
				}
				else
				{
					UE_LOG(LogApocalypseSurvival, Warning, TEXT("Could not load ping world widget class '%s'. Using the native widget."),
						*Definition->PingWorldWidgetClass.ToString());
				}
			}
		}
		WorldWidget = CreateWidget<UASPingWorldWidget>(Controller,
			bWorldWidgetClassLoadFailed ? UASPingWorldWidget::StaticClass() : LoadedWorldWidgetClass.Get());
	}
	if (WorldWidget && !WorldWidget->IsInViewport())
	{
		WorldWidget->AddToPlayerScreen(WorldZOrder);
	}
}

void UASPingInputSubsystem::HandleWorldCleanup(UWorld* World, bool, bool)
{
	if ((PingSubsystem.IsValid() && PingSubsystem->GetWorld() == World) || (WorldWidget && WorldWidget->GetWorld() == World))
	{
		DetachFromWorld();
	}
}

void UASPingInputSubsystem::HandleApplicationActivationChanged(bool bActive)
{
	if (!bActive)
	{
		CancelGesture();
	}
}

void UASPingInputSubsystem::DetachFromWorld()
{
	CancelGesture();
	if (InputProcessor && FSlateApplication::IsInitialized())
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		Slate.OnApplicationActivationStateChanged().RemoveAll(this);
		Slate.UnregisterInputPreProcessor(InputProcessor);
	}
	InputProcessor.Reset();
	PingSubsystem.Reset();

	if (WheelWidget)
	{
		WheelWidget->RemoveFromParent();
		WheelWidget = nullptr;
	}
	if (WorldWidget)
	{
		WorldWidget->RemoveFromParent();
		WorldWidget = nullptr;
	}
	LoadedWorldWidgetClass = nullptr;
	bWorldWidgetClassLoadFailed = false;
	bWheelWidgetClassLoadFailed = false;
}

bool UASPingInputSubsystem::HasBlockingScreen() const
{
	const ULocalPlayer& Player = *GetLocalPlayerChecked();
	const UWorld* World = Player.GetWorld();
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(World);
	if ((World && World->IsPaused()) || (MapState && !MapState->GetSnapshot().bMapRunning))
	{
		return true;
	}

	const UASUIManagerSubsystem* UIManager = Player.GetSubsystem<UASUIManagerSubsystem>();
	if (UIManager && UIManager->HasOpenScreens())
	{
		return true;
	}

	// 기존 인벤토리·루팅·제작 패널은 모달 스택 밖에서도 열릴 수 있다.
	const AASPlayerController* Controller = Cast<AASPlayerController>(Player.PlayerController.Get());
	const UASItemInteractionComponent* Interaction = Controller ? Controller->GetItemInteractionComponent() : nullptr;
	const UASCraftingComponent* Crafting = Controller ? Controller->GetCraftingComponent() : nullptr;
	return (Interaction && (Interaction->IsInventoryOpen() || Interaction->IsLootOpen()))
		|| (Crafting && Crafting->IsCraftingOpen());
}

bool UASPingInputSubsystem::BeginGestureAtScreen(const FVector2D& ScreenPosition, const FWidgetPath& HitPath)
{
	ULocalPlayer& Player = *GetLocalPlayerChecked();
	const APlayerController* Controller = Player.PlayerController.Get();
	const TSharedPtr<SViewport> Viewport = GetViewportWidget(Player);
	if (!Controller || !PingSubsystem.IsValid() || !Viewport || !HitPath.IsValid() || HasBlockingScreen()
		|| (!Controller->GetPawnOrSpectator() && !Controller->IsInState(NAME_Spectating)))
	{
		return false;
	}

	const FGeometry& ViewportGeometry = Viewport->GetTickSpaceGeometry();
	if (!ViewportGeometry.IsUnderLocation(ScreenPosition)
		|| FSlateApplication::Get().FindWidgetWindow(Viewport.ToSharedRef()).Get() != &HitPath.GetWindow().Get())
	{
		return false;
	}

	CancelGesture();
	PressPosition = ScreenPosition;
	// 플레이어 레이어의 기하에는 윈도우 및 UMG DPI 배율이 포함된다.
	const FGeometry& PlayerGeometry = WorldWidget ? WorldWidget->GetTickSpaceGeometry() : ViewportGeometry;
	const FGeometry& GestureGeometry = PlayerGeometry.GetLocalSize().X > 0.0f ? PlayerGeometry : ViewportGeometry;
	DragThreshold = HubRadiusSlateUnits * GestureGeometry.GetAccumulatedLayoutTransform().GetScale();

	// 히트 경로를 안쪽부터 검색하면 위에 그려진 맵의 실제 기하를 사용한다.
	static const FName ObjectWidgetType(TEXT("SObjectWidget"));
	for (int32 Index = HitPath.Widgets.Num() - 1; Index >= 0; --Index)
	{
		const FArrangedWidget& Arranged = HitPath.Widgets[Index];
		if (Arranged.Widget->GetType() == ObjectWidgetType)
		{
			const auto& ObjectWidget = static_cast<const SObjectWidget&>(Arranged.Widget.Get());
			const UASMapWidget* Map = Cast<UASMapWidget>(ObjectWidget.GetWidgetObject());
			if (Map && (!Map->GetOwningLocalPlayer() || Map->GetOwningLocalPlayer() == &Player))
			{
				const FVector2D Local = Arranged.Geometry.AbsoluteToLocal(ScreenPosition);
				if (Map->Mode == EASMapWidgetMode::Expanded && !Map->IsInsideExpandedMapContent(Local))
				{
					continue;
				}

				FVector WorldPoint;
				if (Map->MapLocalToWorld(Local, WorldPoint)
					&& ResolveMapPingPoint(*Controller, WorldPoint))
				{
					TargetPoint = WorldPoint;
#if !UE_BUILD_SHIPPING
					// 확장 맵과 미니맵 어느 쪽에서 찍은 핑이든 텔레포트 대상이다.
					bGestureFromMap = true;
#endif
				}
				// 좌표가 없거나 맵 경계를 벗어나도 클릭을 소비해 맵 뒤 월드에 핑을 찍지 않는다.
				return true;
			}
		}
	}

	FVector WorldPoint;
	if (TraceWorldPoint(*Viewport, ScreenPosition, WorldPoint))
	{
		TargetPoint = WorldPoint;
	}
	return true;
}

bool UASPingInputSubsystem::TraceWorldPoint(const SViewport& ViewportWidget, const FVector2D& ScreenPosition, FVector& OutPoint) const
{
	const ULocalPlayer& Player = *GetLocalPlayerChecked();
	const APlayerController* Controller = Player.PlayerController.Get();
	const FViewport* Viewport = Player.ViewportClient ? Player.ViewportClient->GetGameViewport() : nullptr;
	const FGeometry& Geometry = ViewportWidget.GetTickSpaceGeometry();
	const FVector2D Size(Geometry.GetLocalSize());
	if (!Controller || !Viewport || Size.X <= 0.0 || Size.Y <= 0.0)
	{
		return false;
	}

	const FIntPoint PixelSize = Viewport->GetSizeXY();
	const FVector2D Pixel = FVector2D(Geometry.AbsoluteToLocal(ScreenPosition)) / Size * FVector2D(PixelSize);
	FVector Origin;
	FVector Direction;
	if (!Controller->DeprojectScreenPositionToWorld(static_cast<float>(Pixel.X), static_cast<float>(Pixel.Y), Origin, Direction))
	{
		return false;
	}

	FHitResult Hit;
	if (!TracePingGround(*Controller->GetWorld(), Origin, Origin + Direction * GroundTraceDistance, Hit))
	{
		return false;
	}

	OutPoint = Hit.ImpactPoint;
	return true;
}

void UASPingInputSubsystem::MoveGesture(const FVector2D& ScreenPosition)
{
	if (!TargetPoint.IsSet())
	{
		return;
	}

	const FVector2D& Origin = bWheelShown ? WheelViewModel->GetWheelCenterScreenPosition() : PressPosition;
	const FVector2D Delta = ScreenPosition - Origin;
	if (Delta.SizeSquared() <= FMath::Square(DragThreshold))
	{
		if (!bWheelShown)
		{
			return;
		}
		SelectedType = EASPingType::Default;
	}
	else if (FMath::Abs(Delta.X) >= FMath::Abs(Delta.Y))
	{
		SelectedType = Delta.X >= 0.0 ? EASPingType::OnMyWay : EASPingType::Enemy;
	}
	else
	{
		SelectedType = Delta.Y < 0.0 ? EASPingType::Danger : EASPingType::Help;
	}

	if (!WheelWidget && !bWheelWidgetClassLoadFailed)
	{
		APlayerController* Controller = GetLocalPlayerChecked()->PlayerController.Get();
		if (const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(Controller))
		{
			if (UClass* WheelClass = Definition->PingWheelWidgetClass.LoadSynchronous(LOAD_NoWarn))
			{
				WheelWidget = CreateWidget<UASPingWheelWidget>(Controller, WheelClass);
			}
			else
			{
				bWheelWidgetClassLoadFailed = true;
				if (Definition->PingWheelWidgetClass.IsNull())
				{
					UE_LOG(LogApocalypseSurvival, Warning, TEXT("Map definition has no PingWheelWidgetClass."));
				}
				else
				{
					UE_LOG(LogApocalypseSurvival, Warning, TEXT("Could not load ping wheel widget class '%s'."),
						*Definition->PingWheelWidgetClass.ToString());
				}
			}
		}
	}
	if (!WheelWidget)
	{
		SelectedType = EASPingType::Default;
		return;
	}

	if (!bWheelShown)
	{
		WheelViewModel->SetJammed(ASMapAbilityUtils::HasJammedTag(WheelWidget->GetOwningPlayerPawn()));
	}
	bWheelShown = true;
	WheelViewModel->ShowAt(PressPosition, SelectedType);
	if (!WheelWidget->IsInViewport())
	{
		WheelWidget->SetViewModel(WheelViewModel);
		// 확장 맵이 들어 있는 공용 뷰포트 레이어 위에 같은 소유자의 휠을 놓는다.
		WheelWidget->AddToViewport(WheelZOrder);
	}
}

bool UASPingInputSubsystem::EndGesture()
{
	if (bWheelShown && SelectedType == EASPingType::Default)
	{
		CancelGesture();
		return false;
	}

	const TOptional<FVector> Point = TargetPoint;
	const EASPingType Type = SelectedType;
	bool bTeleport = false;
#if !UE_BUILD_SHIPPING
	bTeleport = bPingTeleportEnabled && bGestureFromMap;
#endif
	CancelGesture();
	UASPingSubsystem* Subsystem = PingSubsystem.Get();
	return Point.IsSet() && Subsystem && !HasBlockingScreen()
		&& Subsystem->RequestPingForPlayer(GetLocalPlayerChecked()->PlayerController.Get(), Type, Point.GetValue(), bTeleport);
}

bool UASPingInputSubsystem::CancelGesture()
{
	const bool bHadTarget = TargetPoint.IsSet();
	TargetPoint.Reset();
#if !UE_BUILD_SHIPPING
	bGestureFromMap = false;
#endif
	SelectedType = EASPingType::Default;
	bWheelShown = false;
	if (WheelViewModel)
	{
		WheelViewModel->Hide();
	}
	return bHadTarget;
}

void UASPingInputSubsystem::HandlePingAdded(UWorld* World, const FASPingState& Ping)
{
	const UASMapDefinition* Definition = IsValid(World) ? UASMapFunctionLibrary::GetMapDefinition(World) : nullptr;
	const FSoftObjectPath SoundPath = Definition ? Definition->PingSound.ToSoftObjectPath() : FSoftObjectPath();
	if (!RequestedPingSoundPath.IsSet() || RequestedPingSoundPath.GetValue() != SoundPath)
	{
		RequestedPingSoundPath = SoundPath;
		LoadedPingSound = Cast<USoundBase>(SoundPath.TryLoad(nullptr, LOAD_NoWarn));

		// 맵 정의가 아직 복제되지 않았거나 참조가 깨졌으면 기본 핑 소리를 쓴다.
		if (!LoadedPingSound)
		{
			static const FSoftObjectPath FallbackSoundPath(
				TEXT("/Game/ApocalypseSurvival/MapSystem/Sounds/SW_Ping.SW_Ping"));
			if (SoundPath != FallbackSoundPath)
			{
				LoadedPingSound = Cast<USoundBase>(FallbackSoundPath.TryLoad(nullptr, LOAD_NoWarn));
			}
		}
	}

	if (IsValid(World) && !Ping.Location.ContainsNaN() && LoadedPingSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, LoadedPingSound, Ping.Location, FRotator::ZeroRotator,
			1.0f, 1.0f, 0.0f, PingAttenuation, PingConcurrency);
		return;
	}

	if (!bLoggedPingSoundFallback)
	{
		bLoggedPingSoundFallback = true;
		UE_LOG(LogApocalypseSurvival, Warning,
			TEXT("Ping sound could not play spatially (world=%s, location=%s, asset='%s', sound=%s). Trying 2D playback."),
			*GetNameSafe(World), *Ping.Location.ToString(), *SoundPath.ToString(), *GetNameSafe(LoadedPingSound.Get()));
	}

	UWorld* PlaybackWorld = IsValid(World) ? World : GetLocalPlayerChecked()->GetWorld();
	if (IsValid(PlaybackWorld) && LoadedPingSound)
	{
		UGameplayStatics::PlaySound2D(PlaybackWorld, LoadedPingSound, 1.0f, 1.0f, 0.0f, PingConcurrency);
	}
}
