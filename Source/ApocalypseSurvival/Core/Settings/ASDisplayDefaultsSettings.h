#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASDisplayDefaultsSettings.generated.h"

struct FMonitorInfo;

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Display Defaults"))
class APOCALYPSESURVIVAL_API UASDisplayDefaultsSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** true면 저장된 설정이 없는 첫 실행에서 아래 기본값을 적용한다. false면 엔진 기본값을 사용한다. */
	UPROPERTY(Config, EditAnywhere, Category="FirstRun")
	bool bApplyOnFirstRun = false;

	/** 첫 실행 화면 모드. */
	UPROPERTY(Config, EditAnywhere, Category="FirstRun", meta=(EditCondition="bApplyOnFirstRun"))
	TEnumAsByte<EWindowMode::Type> FirstRunWindowMode = EWindowMode::WindowedFullscreen;

	/** true면 주 모니터 데스크톱 해상도를 쓴다. false면 FirstRunResolution을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category="FirstRun", meta=(EditCondition="bApplyOnFirstRun"))
	bool bUseMonitorNativeResolution = true;

	/** 위가 false일 때 쓰는 해상도(픽셀). */
	UPROPERTY(Config, EditAnywhere, Category="FirstRun", meta=(EditCondition="bApplyOnFirstRun && !bUseMonitorNativeResolution", ClampMin="640"))
	FIntPoint FirstRunResolution = FIntPoint(1920, 1080);

	/** 설정 화면 해상도 드롭다운 후보(픽셀). */
	UPROPERTY(Config, EditAnywhere, Category="Resolutions")
	TArray<FIntPoint> ResolutionOptions = { FIntPoint(1280, 720), FIntPoint(1600, 900), FIntPoint(1920, 1080), FIntPoint(2560, 1440) };

	FIntPoint ResolveDefaultResolution(const TArray<FMonitorInfo>& Monitors, FIntPoint DesktopResolution) const;

	/** 지원 해상도 중 목표에 가장 가까운 해상도를 고른다. */
	static FIntPoint PickSupportedResolution(FIntPoint Desired, const TArray<FIntPoint>& Supported);

	/** 중복과 잘못된 값을 제외하고 현재 해상도를 포함해 정렬한 목록을 만든다. */
	static TArray<FIntPoint> BuildResolutionList(const TArray<FIntPoint>& Options, FIntPoint Current);
};
