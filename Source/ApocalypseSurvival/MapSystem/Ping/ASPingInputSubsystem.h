#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Templates/SubclassOf.h"
#include "ASPingInputSubsystem.generated.h"

class AASMapTestPlayerController;
class FASPingInputProcessor;
class SViewport;
class UASPingSubsystem;
class UASPingWheelViewModel;
class UASPingWheelWidget;
class UASPingWorldWidget;
class USoundBase;
class UWorld;
class FWidgetPath;

USTRUCT()
struct FASPingSoundEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Ping")
	EASPingType Type = EASPingType::Default;

	UPROPERTY(EditAnywhere, Category = "Ping")
	TSoftObjectPtr<USoundBase> Sound;
};

/** 로컬 플레이어의 Alt+클릭 제스처와 핑 위젯을 관리한다. */
UCLASS(Config = Game)
class APOCALYPSESURVIVAL_API UASPingInputSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;

private:
	friend class AASMapTestPlayerController;
	friend class FASPingInputProcessor;

	// 휠 가운데 원의 반지름. 이 안에서 놓으면 여기 핑, 휠이 뜬 뒤 다시 들어오면 취소
	static constexpr double HubRadiusSlateUnits = 34.0;

	void HandleWorldTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
	void HandleApplicationActivationChanged(bool bActive);
	void DetachFromWorld();
	void HandlePingAdded(const FASPingState& Ping) const;

	bool BeginGestureAtScreen(const FVector2D& ScreenPosition, const FWidgetPath& HitPath);
	void MoveGesture(const FVector2D& ScreenPosition);
	bool EndGesture();
	bool CancelGesture();
	bool HasBlockingScreen() const;
	bool TraceWorldPoint(const SViewport& ViewportWidget, const FVector2D& ScreenPosition, FVector& OutPoint) const;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Ping")
	TArray<FASPingSoundEntry> PingSounds;

	/** 드래그로 핑 종류를 고를 때 표시할 휠 클래스. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Ping")
	TSoftClassPtr<UASPingWheelWidget> WheelWidgetClass{FSoftObjectPath(
		TEXT("/Game/ApocalypseSurvival/MapSystem/UI/WBP_PingWheel.WBP_PingWheel_C"))};

	/** 월드 핑을 화면에 표시할 위젯 클래스. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Ping")
	TSoftClassPtr<UASPingWorldWidget> WorldWidgetClass{FSoftObjectPath(
		TEXT("/Game/ApocalypseSurvival/MapSystem/UI/WBP_PingWorld.WBP_PingWorld_C"))};

	UPROPERTY(Transient)
	TObjectPtr<UASPingWheelViewModel> WheelViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UASPingWheelWidget> WheelWidget;

	bool bWheelWidgetClassLoadFailed = false;

	UPROPERTY(Transient)
	TObjectPtr<UASPingWorldWidget> WorldWidget;

	UPROPERTY(Transient)
	TSubclassOf<UASPingWorldWidget> LoadedWorldWidgetClass;

	bool bWorldWidgetClassLoadFailed = false;

	TSharedPtr<FASPingInputProcessor> InputProcessor;
	TWeakObjectPtr<UASPingSubsystem> PingSubsystem;
	FVector2D PressPosition = FVector2D::ZeroVector;
	TOptional<FVector> TargetPoint;
	double DragThreshold = HubRadiusSlateUnits;
	EASPingType SelectedType = EASPingType::Default;
	bool bWheelShown = false;
};
