#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "ASSkillUpgradeUISubsystem.generated.h"

class APawn;
class APlayerController;
class AASPlayerController;
class UASSkillUpgradeViewModel;
class UASUIManagerSubsystem;

/*
 * 스킬 강화 UI의 진입점 (로컬 플레이어마다 하나)
 * - 토글 HUD와 카드 패널이 함께 바라보는 UASSkillUpgradeViewModel을 소유한다.
 * - 화면 열기/닫기는 UI 매니저(OpenHUD/CloseHUD)로만 한다. 패널도 HUD라서 게임 입력을 막지 않는다.
 * - 게임 데이터와 서버 검증은 UASSkillUpgradeComponent가 그대로 담당한다.
 *
 * 흐름: 컨트롤러 연결 -> ViewModel 초기화 -> 토글 HUD 열기
 *       토글 클릭 -> TogglePanel -> 패널 HUD 열기/닫기
 *       남은 선택지가 없어지면 (bHasPendingChoice false) 패널 자동 닫기
 */
UCLASS(Config = Game)
class APOCALYPSESURVIVAL_API UASSkillUpgradeUISubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	static const FName ToggleHUDName;
	static const FName PanelHUDName;

	UASSkillUpgradeUISubsystem();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;

	//토글·패널 위젯이 함께 쓰는 ViewModel
	UFUNCTION(BlueprintPure, Category = "UI|Skill Upgrade")
	UASSkillUpgradeViewModel* GetViewModel() const { return ViewModel; }

	UFUNCTION(BlueprintCallable, Category = "UI|Skill Upgrade")
	void TogglePanel();

	//고를 선택지가 있을 때만 열림
	UFUNCTION(BlueprintCallable, Category = "UI|Skill Upgrade")
	void OpenPanel();

	UFUNCTION(BlueprintCallable, Category = "UI|Skill Upgrade")
	void ClosePanel();

	UFUNCTION(BlueprintPure, Category = "UI|Skill Upgrade")
	bool IsPanelOpen() const;

private:
	void BindController(AASPlayerController* Player);
	void UnbindController();

	//토글 HUD를 보장하고, 선택지가 없으면 패널을 닫는다
	void SyncHUD();

	UASUIManagerSubsystem* GetUIManager() const;

	UFUNCTION()
	void HandleLocalPawnChanged(APawn* NewPawn);

	//WBP는 각각 UASSkillUpgradeToggleWidget / UASSkillUpgradePanelWidget을 부모로 가져야 로드된다
	UPROPERTY(Config)
	TSoftClassPtr<class UASSkillUpgradeToggleWidget> ToggleWidgetClass;

	UPROPERTY(Config)
	TSoftClassPtr<class UASSkillUpgradePanelWidget> PanelWidgetClass;

	//토글이 패널(배경 딤 포함)보다 위에 있어야 패널이 열린 상태에서도 밝게 보이고 클릭된다
	UPROPERTY(Config)
	int32 ToggleZOrder = 10;

	UPROPERTY(Config)
	int32 PanelZOrder = 9;

	UPROPERTY(Transient)
	TObjectPtr<UASSkillUpgradeViewModel> ViewModel = nullptr;

	TWeakObjectPtr<AASPlayerController> BoundController;
};
