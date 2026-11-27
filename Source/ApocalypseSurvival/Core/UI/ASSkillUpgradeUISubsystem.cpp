#include "Core/UI/ASSkillUpgradeUISubsystem.h"

#include "Core/Framework/ASPlayerController.h"
#include "Core/UI/ASSkillUpgradePanelWidget.h"
#include "Core/UI/ASSkillUpgradeToggleWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ViewModels/ASSkillUpgradeViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"

const FName UASSkillUpgradeUISubsystem::ToggleHUDName(TEXT("SkillUpgradeToggle"));
const FName UASSkillUpgradeUISubsystem::PanelHUDName(TEXT("SkillUpgradePanel"));

UASSkillUpgradeUISubsystem::UASSkillUpgradeUISubsystem()
{
	ToggleWidgetClass = TSoftClassPtr<UASSkillUpgradeToggleWidget>(FSoftObjectPath(
		TEXT("/Game/ApocalypseSurvival/Core/UI/SkillUpgrade/WBP_SkillUpgradeToggle.WBP_SkillUpgradeToggle_C")));
	PanelWidgetClass = TSoftClassPtr<UASSkillUpgradePanelWidget>(FSoftObjectPath(
		TEXT("/Game/ApocalypseSurvival/Core/UI/SkillUpgrade/WBP_SkillUpgrade.WBP_SkillUpgrade_C")));
}

void UASSkillUpgradeUISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UASUIManagerSubsystem>();
	Super::Initialize(Collection);

	ViewModel = NewObject<UASSkillUpgradeViewModel>(this);
	//플레이어 없이 초기화하면 카드 ViewModel만 만들어 둔다 (위젯이 먼저 구독할 수 있게)
	ViewModel->InitializeForPlayer(nullptr);
	ViewModel->AddFieldValueChangedDelegate(UASSkillUpgradeViewModel::FFieldNotificationClassDescriptor::bHasPendingChoice,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { SyncHUD(); }));
}

void UASSkillUpgradeUISubsystem::Deinitialize()
{
	UnbindController();
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel->Deinitialize();
	}
	ViewModel = nullptr;
	Super::Deinitialize();
}

void UASSkillUpgradeUISubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	UnbindController();

	//스킬 강화는 인게임 컨트롤러에서만 (로비·메인 메뉴 제외)
	AASPlayerController* GamePlayer = Cast<AASPlayerController>(NewPlayerController);
	UWorld* World = GamePlayer ? GamePlayer->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	//UI 매니저도 같은 알림에서 이전 HUD를 정리하므로, 호출 순서에 기대지 않게 다음 틱에 연결한다
	const TWeakObjectPtr<AASPlayerController> WeakPlayer(GamePlayer);
	World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, WeakPlayer]()
	{
		if (AASPlayerController* Player = WeakPlayer.Get())
		{
			BindController(Player);
		}
	}));
}

void UASSkillUpgradeUISubsystem::BindController(AASPlayerController* Player)
{
	//다음 틱 사이에 컨트롤러가 또 바뀌었으면 무시
	if (!ViewModel || !IsValid(Player) || !Player->IsLocalController()
		|| GetLocalPlayer()->GetPlayerController(Player->GetWorld()) != Player)
	{
		return;
	}

	BoundController = Player;
	Player->OnLocalPawnChanged.AddUniqueDynamic(this, &ThisClass::HandleLocalPawnChanged);
	ViewModel->InitializeForPlayer(Player);
	SyncHUD();
}

void UASSkillUpgradeUISubsystem::UnbindController()
{
	if (AASPlayerController* Player = BoundController.Get())
	{
		Player->OnLocalPawnChanged.RemoveDynamic(this, &ThisClass::HandleLocalPawnChanged);
	}
	BoundController.Reset();

	if (UASUIManagerSubsystem* UI = GetUIManager())
	{
		UI->CloseHUD(PanelHUDName);
		UI->CloseHUD(ToggleHUDName);
	}

	if (ViewModel)
	{
		ViewModel->Deinitialize();
	}
}

void UASSkillUpgradeUISubsystem::HandleLocalPawnChanged(APawn* NewPawn)
{
	AASPlayerController* Player = BoundController.Get();
	if (!Player || !NewPawn || !ViewModel)
	{
		return;
	}

	//리스폰·레벨 이동 뒤 PlayerState가 바뀌었을 수 있어 다시 연결 (같은 컴포넌트면 표시 값이 그대로라 알림 없음)
	ViewModel->InitializeForPlayer(Player);
	//레벨 이동 때 컨트롤러가 HUD를 전부 닫으므로 다시 연다
	SyncHUD();
}

void UASSkillUpgradeUISubsystem::SyncHUD()
{
	UASUIManagerSubsystem* UI = GetUIManager();
	if (!BoundController.IsValid() || !UI || !ViewModel)
	{
		return;
	}

	if (!UI->GetHUD(ToggleHUDName))
	{
		if (UClass* Class = ToggleWidgetClass.LoadSynchronous())
		{
			UI->OpenHUD(ToggleHUDName, Class, ToggleZOrder);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] 토글 위젯을 열 수 없음 (UASSkillUpgradeToggleWidget을 부모로 하는 WBP인지 확인: %s)"),
				*ToggleWidgetClass.ToString());
		}
	}

	if (!ViewModel->GetHasPendingChoice())
	{
		UI->CloseHUD(PanelHUDName);
	}
}

void UASSkillUpgradeUISubsystem::TogglePanel()
{
	if (IsPanelOpen())
	{
		ClosePanel();
	}
	else
	{
		OpenPanel();
	}
}

void UASSkillUpgradeUISubsystem::OpenPanel()
{
	UASUIManagerSubsystem* UI = GetUIManager();
	if (!BoundController.IsValid() || !UI || !ViewModel || !ViewModel->GetHasPendingChoice())
	{
		return;
	}

	//열 때마다 지금 공격력으로 미리보기 수치를 다시 계산
	ViewModel->RefreshPreview();

	if (UClass* Class = PanelWidgetClass.LoadSynchronous())
	{
		//같은 이름이면 UI 매니저가 기존 것을 돌려주므로 중복 생성 없음
		UI->OpenHUD(PanelHUDName, Class, PanelZOrder);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] 카드 패널을 열 수 없음 (UASSkillUpgradePanelWidget을 부모로 하는 WBP인지 확인: %s)"),
			*PanelWidgetClass.ToString());
	}
}

void UASSkillUpgradeUISubsystem::ClosePanel()
{
	if (UASUIManagerSubsystem* UI = GetUIManager())
	{
		UI->CloseHUD(PanelHUDName);
	}
}

bool UASSkillUpgradeUISubsystem::IsPanelOpen() const
{
	const UASUIManagerSubsystem* UI = GetUIManager();
	return UI && UI->GetHUD(PanelHUDName);
}

UASUIManagerSubsystem* UASSkillUpgradeUISubsystem::GetUIManager() const
{
	const ULocalPlayer* Local = GetLocalPlayer();
	return Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
}
