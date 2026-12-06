#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "Engine/TimerHandle.h"
#include "ASSkillUpgradeViewModel.generated.h"

class APlayerController;
class UTexture2D;
class UASSkillUpgradeCardViewModel;
class UASSkillUpgradeComponent;

/*
 * 스킬 강화 UI(배너 토글 + 카드 패널)가 함께 바라보는 MVVM 데이터 모델
 * 게임 데이터와 서버 검증은 UASSkillUpgradeComponent가 소유하고,
 * 이 ViewModel은 표시용 값과 UI 명령(ChooseCard)만 제공한다.
 * 이 ViewModel은 UASSkillUpgradeUISubsystem이 로컬 플레이어마다 하나 소유하고,
 * 화면 열기/닫기는 그 서브시스템이 UI 매니저로 처리한다.
 */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASSkillUpgradeViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	//위젯의 Owning Player로 초기화. 클라이언트에서 PlayerState가 늦게 와도 알아서 다시 찾음. 여러 번 불러도 안전
	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Upgrade")
	void InitializeForPlayer(APlayerController* InOwningPlayer);

	//구독과 타이머 해제 (위젯 Destruct에서 호출)
	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Upgrade")
	void Deinitialize();

	//표시 값을 지금 상태로 다시 계산 (패널을 열 때 공격력 변화 반영)
	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Upgrade")
	void RefreshPreview() { Refresh(); }

	//카드 선택 (0, 1, 2). 서버 검증은 컴포넌트가 함
	UFUNCTION(BlueprintCallable, Category = "HUD|Skill Upgrade")
	void ChooseCard(int32 CardIndex);

	virtual void BeginDestroy() override;

	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	bool GetHasPendingChoice() const { return bHasPendingChoice; }

	//토글 버튼 표시 (선택지 있으면 Visible, 없으면 Collapsed)
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	ESlateVisibility GetToggleVisibility() const { return ToggleVisibility; }

	//카드 패널 표시 (선택지 있으면 Not Hit-Testable (Self Only), 없으면 Collapsed)
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	ESlateVisibility GetPanelVisibility() const { return PanelVisibility; }

	//"Q 강화 가능 (2)"
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetPendingCountText() const { return PendingCountText; }

	//밀려 있는 강화 단계 수 (배너 뱃지 숫자, 선택지가 없으면 0)
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	int32 GetPendingCount() const { return PendingCount; }

	//"Q · 스프레드 오브 강화"
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetTitleText() const { return TitleText; }

	//강화할 스킬의 슬롯 키 "Q"
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetSlotKeyText() const { return SlotKeyText; }

	//강화할 스킬 이름 "스프레드 오브"
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetSkillNameText() const { return SkillNameText; }

	//강화할 스킬 아이콘 (SkillData의 Icon)
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	UTexture2D* GetSkillIcon() const { return SkillIcon; }

	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	UASSkillUpgradeCardViewModel* GetCard0() const { return Card0; }

	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	UASSkillUpgradeCardViewModel* GetCard1() const { return Card1; }

	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	UASSkillUpgradeCardViewModel* GetCard2() const { return Card2; }

private:
	//PlayerState의 컴포넌트를 찾아 구독 (못 찾으면 잠시 후 재시도)
	void TryBindComponent();

	//컴포넌트의 현재 선택지를 표시 값으로 옮김
	void Refresh();

	void EnsureCards();

	UFUNCTION()
	void HandleChoicesChanged();

	TWeakObjectPtr<APlayerController> OwningPlayer;
	TWeakObjectPtr<UASSkillUpgradeComponent> UpgradeComponent;
	FTimerHandle BindRetryTimerHandle;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	bool bHasPendingChoice = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	ESlateVisibility ToggleVisibility = ESlateVisibility::Collapsed;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	ESlateVisibility PanelVisibility = ESlateVisibility::Collapsed;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText PendingCountText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	int32 PendingCount = 0;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText TitleText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText SlotKeyText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText SkillNameText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTexture2D> SkillIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASSkillUpgradeCardViewModel> Card0 = nullptr;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASSkillUpgradeCardViewModel> Card1 = nullptr;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASSkillUpgradeCardViewModel> Card2 = nullptr;
};
