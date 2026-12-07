#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Skills/ASSkillAbility.h"
#include "ASSkillTooltipWidget.generated.h"

class UASSkillSlotViewModel;
class UImage;
class UTextBlock;

/*
 * 스킬바 아이콘에 마우스를 올렸을 때 뜨는 툴팁 (롤 스킬 설명처럼)
 * 레이아웃은 WBP_SkillTooltip(부모 = 이 클래스)에서 편집. 아래 이름의 위젯을 두면 자동으로 채움 (없는 위젯은 건너뜀)
 * 사용: WBP_SkillSlot의 On Mouse Enter → Show Skill Tooltip, On Mouse Leave → Hide Skill Tooltip
 * 위치: Class Defaults의 Follow Cursor가 켜져 있으면 마우스 커서를 따라다님 (Cursor Offset / Alignment, 화면 밖으로 안 나감)
 *       끄면 Viewport Anchor / Alignment / Offset의 화면 고정 위치
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASSkillTooltipWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	//플레이어당 툴팁 하나를 띄우고 슬롯 내용으로 채움 (처음 호출 때 만들어 화면에 올림)
	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Tooltip", meta = (DefaultToSelf = "Requester"))
	static void ShowSkillTooltip(UUserWidget* Requester, TSubclassOf<UASSkillTooltipWidget> TooltipClass, const UASSkillSlotViewModel* SlotViewModel);

	//Requester가 띄운 툴팁이면 숨김 (다른 슬롯이 이미 새로 띄웠으면 그대로 둠)
	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Tooltip", meta = (DefaultToSelf = "Requester"))
	static void HideSkillTooltip(UUserWidget* Requester);

	//슬롯의 현재 툴팁 내용(공격력·강화 반영)으로 채움. 스킬이 없으면 false
	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Tooltip")
	bool SetFromSlot(const UASSkillSlotViewModel* SlotViewModel);

	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Tooltip")
	void SetTooltipData(const FASSkillTooltipData& Data, const FText& InKeyText);

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	//true = 마우스 커서를 따라다님, false = 아래 Viewport 값의 화면 고정 위치
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement")
	bool bFollowCursor = true;

	//커서에서 띄울 거리 (px, 음수 Y = 위로)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement", meta = (EditCondition = "bFollowCursor"))
	FVector2D CursorOffset = FVector2D(16.0f, -16.0f);

	//툴팁의 어느 점을 커서에 맞출지 (0~1). (0, 1) = 툴팁 왼쪽 아래 → 커서 오른쪽 위에 뜸
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement", meta = (EditCondition = "bFollowCursor"))
	FVector2D CursorAlignment = FVector2D(0.0f, 1.0f);

	//화면 가장자리와 띄울 최소 거리 (px). 툴팁이 화면 밖으로 잘리지 않게 안쪽으로 밀어 넣음
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement", meta = (EditCondition = "bFollowCursor"))
	float ScreenEdgeMargin = 8.0f;

	//화면 기준점 (0~1, 화면 비율). (0.5, 1) = 화면 아래 가운데 (Follow Cursor를 끈 경우)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement")
	FVector2D ViewportAnchor = FVector2D(0.5f, 1.0f);

	//툴팁의 어느 점을 기준점에 맞출지 (0~1). (0.5, 1) = 툴팁 아래 가운데
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement")
	FVector2D ViewportAlignment = FVector2D(0.5f, 1.0f);

	//기준점에서 옮길 거리 (px, 음수 Y = 위로)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement")
	FVector2D ViewportOffset = FVector2D(0.0f, -120.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD|Skill Tooltip|Placement")
	int32 ViewportZOrder = 100;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|Skill Tooltip", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillNameText;

	//단축키 (Q, W, E, R)
	UPROPERTY(BlueprintReadOnly, Category = "HUD|Skill Tooltip", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> KeyText;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|Skill Tooltip", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DescriptionText;

	//비어 있으면 숨김
	UPROPERTY(BlueprintReadOnly, Category = "HUD|Skill Tooltip", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CooldownText;

	//비어 있으면 숨김
	UPROPERTY(BlueprintReadOnly, Category = "HUD|Skill Tooltip", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CostText;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|Skill Tooltip", meta = (BindWidgetOptional))
	TObjectPtr<UImage> SkillIcon;

private:
	//화면에 올리고 Placement 값으로 위치 지정
	void AddToViewportAtPlacement();

	//커서 위치로 옮김 (화면 가장자리 안쪽으로 보정)
	void UpdateCursorPosition();

	//지금 보이는 내용을 띄운 슬롯 (늦게 온 Hide가 다른 슬롯의 툴팁을 끄지 않게)
	TWeakObjectPtr<UUserWidget> ShownBy;
};
