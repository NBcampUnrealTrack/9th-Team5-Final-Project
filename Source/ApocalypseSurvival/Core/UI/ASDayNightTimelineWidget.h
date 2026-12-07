#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateColor.h"
#include "Core/UI/ViewModels/ASDayNightTimelineViewModel.h"
#include "ASDayNightTimelineWidget.generated.h"

class UBorder;
class UImage;
class UTextBlock;
class UWidget;
class UWidgetAnimation;

/** 표시 상태 하나의 모습. 브러시는 Draw As가 None이면 적용하지 않고 WBP에 작성된 모습을 그대로 둔다. */
USTRUCT(BlueprintType)
struct FASDayNightTimelineStyle
{
	GENERATED_BODY()

	FASDayNightTimelineStyle()
	{
		PanelBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
		StartIconBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
		EndIconBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
	}

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FSlateColor PhaseColor = FSlateColor(FLinearColor::White);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FSlateColor TimeColor = FSlateColor(FLinearColor::White);

	/** PanelBorder의 배경·테두리. 상태별 테두리 색과 빛 번짐은 여기서 작성한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FSlateBrush PanelBrush;

	/** 막대 왼쪽 아이콘 (낮: 해, 밤: 달). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FSlateBrush StartIconBrush;

	/** 막대 오른쪽 아이콘 (낮: 다음 밤의 달, 밤: 다음 새벽의 해). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FSlateBrush EndIconBrush;
};

/**
 * 화면 상단의 낮밤 타임라인 (설계: Docs/DayNight_TimelineHUD_Design.md).
 * 막대 구간은 HorizontalBox 자식으로 배치하고, 코드는 슬롯의 Fill 비율만 바꾼다.
 * 막대 길이·높이·모서리·색은 WBP에서 작성한다.
 */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASDayNightTimelineWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "HUD|Day Night")
	UASDayNightTimelineViewModel* GetViewModel() const { return ViewModel; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> DayText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> PhaseText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> TimeText;

	/** 낮 구간. HorizontalBox 자식, 색은 WBP에서 작성. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> DaySegment;

	/** 밤 직전 경고 구간. DaySegment 바로 오른쪽, 같은 HorizontalBox. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> WarningSegment;

	/** 밤 구간. 보스 날에는 BossNightSegmentColor로 칠한다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> NightSegment;

	/** 지나간 구간을 어둡게 덮는다. 구간 막대 위에 겹친 별도 HorizontalBox의 첫 자식. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ElapsedMask;

	/** ElapsedMask 오른쪽의 빈칸 (Spacer 권장). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> RemainingSpacer;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UBorder> PanelBorder;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> StartIcon;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> EndIcon;

	/** 경고 중 반복 재생한다. 시작 프레임이 평소 모습이어야 한다. */
	UPROPERTY(Transient, BlueprintReadOnly, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> WarningPulse;

	/** 밤 몇 초 전부터 경고 상태로 표시할지. */
	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Timing", meta = (ClampMin = "0.0", Units = "s"))
	float WarningLeadSeconds = 10.f;

	/** GameState를 다시 읽는 간격. */
	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Timing", meta = (ClampMin = "0.01", Units = "s"))
	float RefreshIntervalSeconds = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Style")
	FASDayNightTimelineStyle DayStyle;

	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Style")
	FASDayNightTimelineStyle WarningStyle;

	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Style")
	FASDayNightTimelineStyle NightStyle;

	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Style")
	FASDayNightTimelineStyle BossNightStyle;

	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Style")
	FLinearColor NightSegmentColor = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, Category = "Day Night|Style")
	FLinearColor BossNightSegmentColor = FLinearColor::White;

private:
	void RefreshView();
	const FASDayNightTimelineStyle& GetStyleFor(EASDayNightDisplayState State) const;
	static void SetFillRatio(UWidget* Widget, float Ratio);
	static void ApplyBrushIfSet(UImage* Image, const FSlateBrush& Brush);
	void UpdateWarningPulse(bool bWarning);

	UPROPERTY(Transient)
	TObjectPtr<UASDayNightTimelineViewModel> ViewModel;
};
