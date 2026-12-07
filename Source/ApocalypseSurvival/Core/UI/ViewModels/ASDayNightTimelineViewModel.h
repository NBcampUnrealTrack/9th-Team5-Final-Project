#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Core/Framework/ASGameTypes.h"
#include "ASDayNightTimelineViewModel.generated.h"

class AASGameState;
class UWorld;

/** 낮밤 타임라인 위젯이 고르는 표시 상태. */
UENUM(BlueprintType)
enum class EASDayNightDisplayState : uint8
{
	Hidden,
	Day,
	NightWarning,
	Night,
	BossNight
};

/** ComputeSnapshot 입력. 월드 없이 테스트할 수 있게 GameState 값을 복사해 둔다. */
struct FASDayNightTimelineInput
{
	bool bHasGameState = false;
	EGamePhase Phase = EGamePhase::Ready;
	int32 Day = 0;
	FASDayNightCycleInfo Cycle;
	/** false면 남은 시간을 알 수 없다 (디버그 일시정지 등). */
	bool bTimeKnown = false;
	float RemainingSeconds = 0.f;
	float WarningLeadSeconds = 0.f;
	/** 남은 시간을 모를 때 막대 위치를 유지하기 위한 직전 값. */
	EGamePhase PreviousPhase = EGamePhase::Ready;
	int32 PreviousDay = 0;
	float PreviousElapsedRatio = 0.f;
};

/** ComputeSnapshot 결과. 세 구간 비율의 합은 하루 길이가 있으면 1이다. */
struct FASDayNightTimelineSnapshot
{
	EASDayNightDisplayState State = EASDayNightDisplayState::Hidden;
	int32 Day = 0;
	float DaySegmentRatio = 0.f;
	float WarningSegmentRatio = 0.f;
	float NightSegmentRatio = 0.f;
	float ElapsedRatio = 0.f;
	bool bTimeKnown = false;
	int32 RemainingWholeSeconds = 0;
	bool bBossNight = false;
};

/** WBP_DayNightTimeline이 바라보는 낮밤 타임라인 데이터 모델이다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASDayNightTimelineViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** GameState 폴링을 시작한다. 다시 호출하면 이전 폴링을 정리하고 새로 시작한다. */
	UFUNCTION(BlueprintCallable, Category = "HUD|Day Night", meta = (DefaultToSelf = "WorldContextObject"))
	void Initialize(UObject* WorldContextObject, float InWarningLeadSeconds, float InRefreshIntervalSeconds);

	UFUNCTION(BlueprintCallable, Category = "HUD|Day Night")
	void Deinitialize();

	virtual void BeginDestroy() override;

	/** 현재 GameState로 즉시 갱신한다. State가 없으면 숨김 상태가 된다. */
	void UpdateFromGameState(const AASGameState* State);
	void ApplySnapshot(const FASDayNightTimelineSnapshot& Snapshot);

	static FASDayNightTimelineSnapshot ComputeSnapshot(const FASDayNightTimelineInput& Input);
	static FText MakeDayText(const FASDayNightTimelineSnapshot& Snapshot);
	static FText MakePhaseText(EASDayNightDisplayState State);
	static FText MakeTimeText(const FASDayNightTimelineSnapshot& Snapshot);

	EASDayNightDisplayState GetDisplayState() const { return DisplayState; }
	const FText& GetDayText() const { return DayText; }
	const FText& GetPhaseText() const { return PhaseText; }
	const FText& GetTimeText() const { return TimeText; }
	float GetDaySegmentRatio() const { return DaySegmentRatio; }
	float GetWarningSegmentRatio() const { return WarningSegmentRatio; }
	float GetNightSegmentRatio() const { return NightSegmentRatio; }
	float GetElapsedRatio() const { return ElapsedRatio; }
	bool GetIsBossNight() const { return bBossNight; }

private:
	void Refresh();

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	EASDayNightDisplayState DisplayState = EASDayNightDisplayState::Hidden;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	FText DayText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	FText PhaseText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	FText TimeText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	float DaySegmentRatio = 0.f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	float WarningSegmentRatio = 0.f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	float NightSegmentRatio = 0.f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	float ElapsedRatio = 0.f;

	/** 오늘 밤이 보스의 밤이면 낮에도 true다. 막대의 밤 구간 색을 고르는 기준이다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Day Night", meta = (AllowPrivateAccess = "true"))
	bool bBossNight = false;

	TWeakObjectPtr<UWorld> PollWorld;
	FTimerHandle PollTimer;
	float WarningLeadSeconds = 0.f;
	EGamePhase LastPhase = EGamePhase::Ready;
	int32 LastDay = 0;
};
