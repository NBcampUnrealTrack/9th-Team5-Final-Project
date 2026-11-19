#include "ASLobbyAuthoringCommandlet.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/UI/ASPrivateLobbyPanelWidget.h"
#include "Core/UI/ASHubMainMenuWidget.h"
#include "Core/UI/ASMatchmakingWindowWidget.h"
#include "Interaction/UI/ASNpcNameplateWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "Core/Framework/ASHubMainMenuGameMode.h"
#include "Interaction/ASLobbyServiceNpc.h"
#include "Quests/Dialogue/ASQuestNpc.h"
#include "Quests/Data/ASQuestNpcDefinition.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScaleBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/NamedSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/StaticMeshComponent.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "FileHelpers.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "Builders/CubeBuilder.h"
#include "ActorFactories/ActorFactory.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "NavigationPath.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

int32 RedesignLobbyCharacters();
int32 CreateLobbyPartyHUD();

namespace
{
int32 CreateNpcNameplates()
{
	const TCHAR* Path = TEXT("/Game/ApocalypseSurvival/Core/UI/World/WBP_NpcNameplate");
	if (FPackageName::DoesPackageExist(Path)) return 0;
	auto* BP = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UASNpcNameplateWidget::StaticClass(),
		CreatePackage(Path), TEXT("WBP_NpcNameplate"), BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
	if (!BP) return 1;
	auto* Size = BP->WidgetTree->ConstructWidget<USizeBox>();
	Size->SetMinDesiredWidth(110); Size->SetMaxDesiredWidth(244);
	BP->WidgetTree->RootWidget = Size;
	auto* Background = BP->WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(FLinearColor(.018f, .022f, .018f, .88f));
	Background->SetPadding(FMargin(12, 7)); Size->SetContent(Background);
	auto* Layout = BP->WidgetTree->ConstructWidget<UVerticalBox>(); Background->SetContent(Layout);
	auto* Name = BP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NameText"));
	Name->bIsVariable = true; Name->SetText(FText::FromString(TEXT("NPC")));
	ASMenuStyle::StyleText(Name, 17, ASMenuStyle::Text, true);
	Name->SetJustification(ETextJustify::Center); Name->SetWrapTextAt(220);
	Name->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, .8f)); Name->SetShadowOffset(FVector2D(0, 1));
	Layout->AddChildToVerticalBox(Name);
	auto* Role = BP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RoleText"));
	Role->bIsVariable = true; Role->SetText(FText::FromString(TEXT("담당 기능")));
	ASMenuStyle::StyleText(Role, 13, ASMenuStyle::Accent);
	Role->SetJustification(ETextJustify::Center); Role->SetWrapTextAt(220);
	Layout->AddChildToVerticalBox(Role)->SetPadding(FMargin(0, 3, 0, 0));
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	FAssetRegistryModule::AssetCreated(BP); BP->MarkPackageDirty();
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
	return UPackage::SavePackage(BP->GetPackage(), BP,
		*FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension()), Args) ? 0 : 1;
}

bool Save(UObject* Asset)
{
	FAssetRegistryModule::AssetCreated(Asset);
	Asset->MarkPackageDirty();
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Extension = Asset->IsA<UWorld>() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
	return UPackage::SavePackage(Asset->GetPackage(), Asset,
		*FPackageName::LongPackageNameToFilename(Asset->GetPackage()->GetName(), Extension), Args);
}
UBlueprint* CreateBP(const TCHAR* Path, UClass* Parent)
{
	UPackage* Package = CreatePackage(Path);
	return FKismetEditorUtilities::CreateBlueprint(Parent, Package, FName(*FPackageName::GetShortName(Path)),
		BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
}
void SetClass(UObject* Object, const TCHAR* PropertyName, UClass* Value)
{
	if (auto* Property = FindFProperty<FClassProperty>(Object->GetClass(), PropertyName))
		Property->SetObjectPropertyValue_InContainer(Object, Value);
}

void BuildLobbyBounds(ANavMeshBoundsVolume* Bounds)
{
	auto* Builder = NewObject<UCubeBuilder>();
	Builder->X = 3600; Builder->Y = 3000; Builder->Z = 600;
	// Build() alone does not create the volume's model and brush collision.
	UActorFactory::CreateBrushForVolumeActor(Bounds, Builder);
}

int32 RepairLobbyNavigation()
{
	const TCHAR* MapPath = TEXT("/Game/ApocalypseSurvival/Maps/PrivateLobby_Proto");
	UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(MapPath);
	if (!World) return 1;
	int32 Count = 0;
	for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It)
	{
		if (It->GetComponentsBoundingBox().GetVolume() <= UE_SMALL_NUMBER)
		{
			BuildLobbyBounds(*It);
			++Count;
		}
	}
	auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Nav) return 1;
	FlushAsyncLoading();
	Nav->RemoveNavigationBuildLock(ENavigationBuildLock::AsyncLoadLock);
	for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It) Nav->OnNavigationBoundsUpdated(*It);
	Nav->Tick(0.f);
	Nav->Build();
	for (ANavigationData* Data : Nav->NavDataSet) if (Data) Data->EnsureBuildCompletion();
	FNavLocation Start, End;
	const bool bProjected = Nav->ProjectPointToNavigation(FVector(-900, 0, 0), Start, FVector(100, 100, 200))
		&& Nav->ProjectPointToNavigation(FVector(900, 0, 0), End, FVector(100, 100, 200));
	UNavigationPath* Path = bProjected ? UNavigationSystemV1::FindPathToLocationSynchronously(World, Start.Location, End.Location) : nullptr;
	if (!Path || !Path->IsValid() || Path->IsPartial())
	{
		UE_LOG(LogTemp, Error, TEXT("[LobbyNavigation] Floor path verification failed."));
		return 1;
	}
	UE_LOG(LogTemp, Display, TEXT("[LobbyNavigation] Repaired %d invalid bounds; verified %d-point floor path."), Count, Path->PathPoints.Num());
	return UEditorLoadingAndSavingUtils::SaveMap(World, MapPath) ? 0 : 1;
}

bool AddHubMainMenuSettings(UWidgetBlueprint* Panel)
{
	if (!Panel->WidgetTree->FindWidget(TEXT("SettingsButton")))
	{
		auto* Quit = Cast<UButton>(Panel->WidgetTree->FindWidget(TEXT("QuitGameButton")));
		if (!Quit) return false;
		// Locate the existing button row without replacing the designer's menu layout.
		UWidget* QuitRow = Quit;
		while (QuitRow->GetParent() && !QuitRow->GetParent()->IsA<UVerticalBox>()) QuitRow = QuitRow->GetParent();
		auto* Box = Cast<UVerticalBox>(QuitRow->GetParent());
		if (!Box) return false;
		const int32 Index = Box->GetChildIndex(QuitRow);
		const auto* QuitSlot = Cast<UVerticalBoxSlot>(QuitRow->Slot);
		const FMargin Padding = QuitSlot ? QuitSlot->GetPadding() : FMargin(0,8);
		auto* Size = Panel->WidgetTree->ConstructWidget<USizeBox>(); Size->SetHeightOverride(64);
		if (const auto* QuitSize = Cast<USizeBox>(QuitRow)) Size->SetHeightOverride(QuitSize->GetHeightOverride());
		auto* Button = Panel->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SettingsButton"));
		Button->bIsVariable = true; Button->SetStyle(Quit->GetStyle()); Size->SetContent(Button);
		auto* Label = Panel->WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(FText::FromString(TEXT("설정")));
		if (const auto* QuitLabel = Cast<UTextBlock>(Quit->GetContent()))
		{
			Label->SetFont(QuitLabel->GetFont()); Label->SetColorAndOpacity(QuitLabel->GetColorAndOpacity());
		}
		Button->SetContent(Label);
		auto* Slot = Cast<UVerticalBoxSlot>(Box->InsertChildAt(Index,Size));
		if (!Slot) return false;
		Slot->SetPadding(Padding);
	}
	if (!Panel->WidgetTree->FindWidget(TEXT("MenuScreenSwitcher")))
	{
		auto* MainPage = Panel->WidgetTree->RootWidget.Get();
		if (!MainPage) return false;
		auto* Switcher = Panel->WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("MenuScreenSwitcher"));
		Switcher->bIsVariable = true;
		Panel->WidgetTree->RootWidget = Switcher; Switcher->AddChild(MainPage);
	}
	Panel->ForEachSourceWidget([Panel](UWidget* Widget)
	{
		if (!Panel->WidgetVariableNameToGuidMap.Contains(Widget->GetFName()))
			Panel->WidgetVariableNameToGuidMap.Add(Widget->GetFName(), FGuid::NewDeterministicGuid(Widget->GetPathName()));
	});
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Panel);
	FKismetEditorUtilities::CompileBlueprint(Panel);
	return Panel->Status != BS_Error && Save(Panel);
}

int32 CreateHubMainMenu()
{
	const TCHAR* WidgetPath = TEXT("/Game/ApocalypseSurvival/Core/UI/FrontEnd/WBP_HubMainMenu");
	if (!FPackageName::DoesPackageExist(WidgetPath))
	{
		auto* Panel = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UASHubMainMenuWidget::StaticClass(),
			CreatePackage(WidgetPath), TEXT("WBP_HubMainMenu"), BPTYPE_Normal,
			UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
		if (!Panel) return 1;
		auto* Background = Panel->WidgetTree->ConstructWidget<UBorder>();
		Background->SetBrushColor(FLinearColor(.014f, .022f, .034f, 1));
		Background->SetHorizontalAlignment(HAlign_Center);
		Background->SetVerticalAlignment(VAlign_Center);
		Panel->WidgetTree->RootWidget = Background;
		auto* Width = Panel->WidgetTree->ConstructWidget<USizeBox>();
		Width->SetWidthOverride(520);
		Background->SetContent(Width);
		auto* Box = Panel->WidgetTree->ConstructWidget<UVerticalBox>();
		Width->SetContent(Box);
		const auto AddText = [&](const TCHAR* Name, const TCHAR* Text, int32 Size, FLinearColor Color)
		{
			auto* Label = Panel->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), FName(Name));
			Label->bIsVariable = true;
			Label->SetText(FText::FromString(Text)); Label->SetJustification(ETextJustify::Center);
			auto Font = Label->GetFont(); Font.Size = Size; Label->SetFont(Font);
			Label->SetColorAndOpacity(Color); Label->SetAutoWrapText(true);
			Box->AddChildToVerticalBox(Label)->SetPadding(FMargin(0, 0, 0, 24));
		};
		const auto AddButton = [&](const TCHAR* Name, const TCHAR* Text)
		{
			auto* Size = Panel->WidgetTree->ConstructWidget<USizeBox>();
			Size->SetHeightOverride(64);
			Box->AddChildToVerticalBox(Size)->SetPadding(FMargin(0, 8));
			auto* Button = Panel->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), FName(Name));
			Button->bIsVariable = true; Size->SetContent(Button);
			auto* Label = Panel->WidgetTree->ConstructWidget<UTextBlock>();
			Label->SetText(FText::FromString(Text)); Label->SetColorAndOpacity(FLinearColor(.02f, .03f, .04f));
			auto Font = Label->GetFont(); Font.Size = 24; Label->SetFont(Font);
			Button->SetContent(Label);
		};
		AddText(TEXT("TitleText"), TEXT("APOCALYPSE\nSURVIVAL"), 44, FLinearColor(.85f, .95f, 1));
		AddText(TEXT("SubtitleText"), TEXT("출격 준비는 당신의 로비에서 시작됩니다."), 18, FLinearColor(.5f, .65f, .72f));
		AddButton(TEXT("StartGameButton"), TEXT("게임 시작"));
		AddButton(TEXT("QuitGameButton"), TEXT("게임 종료"));
		AddText(TEXT("StatusText"), TEXT(""), 16, FLinearColor(.6f, .8f, .85f));
		if (!AddHubMainMenuSettings(Panel)) return 1;
	}
	else
	{
		auto* Panel = LoadObject<UWidgetBlueprint>(nullptr, WidgetPath);
		if (!Panel) return 1;
		if (!Panel->WidgetTree->FindWidget(TEXT("SettingsButton")) || !Panel->WidgetTree->FindWidget(TEXT("MenuScreenSwitcher")))
			if (!AddHubMainMenuSettings(Panel)) return 1;
	}
	const TCHAR* MapPath = TEXT("/Game/ApocalypseSurvival/Maps/MainMenu_Hub_Proto");
	if (FPackageName::DoesPackageExist(MapPath)) return 0;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!World) return 1;
	World->GetWorldSettings()->DefaultGameMode = AASHubMainMenuGameMode::StaticClass();
	return UEditorLoadingAndSavingUtils::SaveMap(World, MapPath) ? 0 : 1;
}

int32 CreateMatchmakingWindow()
{
	const TCHAR* Path = TEXT("/Game/ApocalypseSurvival/Core/UI/PrivateLobby/WBP_MatchmakingWindow");
	if (FPackageName::DoesPackageExist(Path)) return 0;
	auto* BP = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UASMatchmakingWindowWidget::StaticClass(),
		CreatePackage(Path), TEXT("WBP_MatchmakingWindow"), BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
	if (!BP) return 1;
	auto* Canvas = BP->WidgetTree->ConstructWidget<UCanvasPanel>();
	Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	BP->WidgetTree->RootWidget = Canvas;
	auto* Fit = BP->WidgetTree->ConstructWidget<UScaleBox>();
	Fit->SetStretch(EStretch::ScaleToFit); Fit->SetStretchDirection(EStretchDirection::DownOnly);
	auto* FitSlot = Canvas->AddChildToCanvas(Fit);
	FitSlot->SetAnchors(FAnchors(.06f, .06f, .94f, .94f)); FitSlot->SetOffsets(FMargin(0));
	auto* Size = BP->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("WindowSize"));
	Size->bIsVariable = true; Size->SetWidthOverride(1280); Size->SetHeightOverride(800); Fit->SetContent(Size);
	auto* Frame = BP->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("WindowFrame"));
	Frame->bIsVariable = true; Frame->SetBrushColor(FLinearColor(.025f, .04f, .06f, .98f));
	Frame->SetPadding(FMargin(12)); Size->SetContent(Frame);
	auto* Layout = BP->WidgetTree->ConstructWidget<UVerticalBox>(); Frame->SetContent(Layout);
	auto* HeaderSize = BP->WidgetTree->ConstructWidget<USizeBox>(); HeaderSize->SetHeightOverride(52);
	Layout->AddChildToVerticalBox(HeaderSize)->SetPadding(FMargin(8, 0, 8, 12));
	auto* Header = BP->WidgetTree->ConstructWidget<UHorizontalBox>(); HeaderSize->SetContent(Header);
	auto* Title = BP->WidgetTree->ConstructWidget<UTextBlock>(); Title->SetText(FText::FromString(TEXT("매칭")));
	auto Font = Title->GetFont(); Font.Size = 26; Title->SetFont(Font);
	auto* TitleSlot = Header->AddChildToHorizontalBox(Title); TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TitleSlot->SetVerticalAlignment(VAlign_Center);
	auto* Close = BP->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CloseButton"));
	Close->bIsVariable = true;
	auto* CloseText = BP->WidgetTree->ConstructWidget<UTextBlock>(); CloseText->SetText(FText::FromString(TEXT("닫기  ×")));
	CloseText->SetColorAndOpacity(FLinearColor::Black); Close->SetContent(CloseText);
	Header->AddChildToHorizontalBox(Close)->SetPadding(FMargin(20, 4));
	auto* ContentFit = BP->WidgetTree->ConstructWidget<UScaleBox>(); ContentFit->SetStretch(EStretch::ScaleToFit);
	Layout->AddChildToVerticalBox(ContentFit)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	auto* SourceSize = BP->WidgetTree->ConstructWidget<USizeBox>();
	SourceSize->SetWidthOverride(1920); SourceSize->SetHeightOverride(1080); ContentFit->SetContent(SourceSize);
	auto* Content = BP->WidgetTree->ConstructWidget<UNamedSlot>(UNamedSlot::StaticClass(), TEXT("ContentSlot"));
	Content->bIsVariable = true; SourceSize->SetContent(Content);
	auto* Hint = BP->WidgetTree->ConstructWidget<UTextBlock>();
	Hint->SetText(FText::FromString(TEXT("Esc로 닫기 · 창을 닫아도 방 참가 상태는 유지됩니다.")));
	Hint->SetJustification(ETextJustify::Right);
	Layout->AddChildToVerticalBox(Hint)->SetPadding(FMargin(8, 12, 8, 0));
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	return Save(BP) ? 0 : 1;
}
}

UASLobbyAuthoringCommandlet::UASLobbyAuthoringCommandlet() { IsClient = false; IsEditor = true; LogToConsole = true; }

int32 UASLobbyAuthoringCommandlet::Main(const FString& Params)
{
	if (FParse::Param(*Params, TEXT("CreatePartyHUD"))) return CreateLobbyPartyHUD();
	if (FParse::Param(*Params, TEXT("CreateMainMenu"))) return CreateHubMainMenu();
	if (FParse::Param(*Params, TEXT("RepairLobbyNavigation"))) return RepairLobbyNavigation();
	if (FParse::Param(*Params, TEXT("CreateMatchmakingWindow"))) return CreateMatchmakingWindow();
	if (FParse::Param(*Params, TEXT("RedesignLobbyCharacters"))) return RedesignLobbyCharacters();
	if (FParse::Param(*Params, TEXT("CreateNpcNameplates"))) return CreateNpcNameplates();
	const TCHAR* ControllerPath = TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PrivateLobbyPlayerController");
	UBlueprint* Controller = LoadObject<UBlueprint>(nullptr, ControllerPath);
	if (!Controller)
	{
		Controller = CreateBP(ControllerPath, AASLobbyPlayerController::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(Controller);
		UClass* SourceClass = LoadClass<AASPlayerController>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PlayerController.BP_PlayerController_C"));
		if (!SourceClass) return 1;
		UObject* Defaults = Controller->GeneratedClass->GetDefaultObject();
		// Copy input/camera configuration, never actor instances or component templates.
		for (TFieldIterator<FProperty> It(AASPlayerController::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->HasAnyPropertyFlags(CPF_InstancedReference))
				It->CopyCompleteValue_InContainer(Defaults, SourceClass->GetDefaultObject());
		::SetClass(Defaults, TEXT("LobbyWidgetClass"), LoadClass<UUserWidget>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/UI/MainMenu/WBP_Lobby.WBP_Lobby_C")));
		::SetClass(Defaults, TEXT("CharacterSelectWidgetClass"), LoadClass<UUserWidget>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/UI/CharacterSelect/WBP_CharacterSelectPanel.WBP_CharacterSelectPanel_C")));
		if (!Save(Controller)) return 1;
	}
	const TCHAR* CharacterPath = TEXT("/Game/ApocalypseSurvival/Core/UI/PrivateLobby/WBP_PrivateCharacterSelection");
	UWidgetBlueprint* Panel = LoadObject<UWidgetBlueprint>(nullptr, CharacterPath);
	if (!Panel)
	{
		UPackage* Package = CreatePackage(CharacterPath);
		Panel = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UASPrivateLobbyPanelWidget::StaticClass(), Package,
			TEXT("WBP_PrivateCharacterSelection"), BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
		auto* Border = Panel->WidgetTree->ConstructWidget<UBorder>();
		Border->SetBrushColor(FLinearColor(.025f, .035f, .055f, .96f));
		Border->SetPadding(FMargin(60));
		Panel->WidgetTree->RootWidget = Border;
		auto* Box = Panel->WidgetTree->ConstructWidget<UVerticalBox>();
		Border->SetContent(Box);
		const auto AddText = [&](const TCHAR* Name, const TCHAR* Text)
		{
			auto* Label = Panel->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), FName(Name));
			Label->bIsVariable = true; Label->SetText(FText::FromString(Text));
			Box->AddChildToVerticalBox(Label)->SetPadding(FMargin(12));
		};
		const auto AddButton = [&](const TCHAR* Name, const TCHAR* Text)
		{
			auto* Button = Panel->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), FName(Name));
			Button->bIsVariable = true;
			auto* Label = Panel->WidgetTree->ConstructWidget<UTextBlock>();
			Label->SetText(FText::FromString(Text)); Label->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
			Button->SetContent(Label); Box->AddChildToVerticalBox(Button)->SetPadding(FMargin(12));
		};
		AddText(TEXT("TitleText"), TEXT("캐릭터 변경"));
		AddText(TEXT("CharacterNameText"), TEXT(""));
		AddButton(TEXT("PreviousButton"), TEXT("이전 캐릭터"));
		AddButton(TEXT("NextButton"), TEXT("다음 캐릭터"));
		AddButton(TEXT("ApplyButton"), TEXT("이 캐릭터로 변경"));
		AddText(TEXT("StatusText"), TEXT("현재 위치에서 캐릭터를 변경합니다."));
		AddButton(TEXT("CloseButton"), TEXT("닫기 (Esc)"));
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Panel);
		FKismetEditorUtilities::CompileBlueprint(Panel);
		if (!Save(Panel)) return 1;
	}
	const TCHAR* ModePath = TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PrivateLobbyGameMode");
	UBlueprint* Mode = LoadObject<UBlueprint>(nullptr, ModePath);
	if (!Mode)
	{
		Mode = CreateBP(ModePath, AASPrivateLobbyGameMode::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(Mode);
		auto* Defaults = Cast<AASPrivateLobbyGameMode>(Mode->GeneratedClass->GetDefaultObject());
		Defaults->PlayerControllerClass = Controller->GeneratedClass;
		Defaults->CharacterWidgetClass = Panel->GeneratedClass;
		if (!Save(Mode)) return 1;
	}
	const TCHAR* MapPath = TEXT("/Game/ApocalypseSurvival/Maps/PrivateLobby_Proto");
	if (FPackageName::DoesPackageExist(MapPath)) return 0;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!World) return 1;
	World->GetWorldSettings()->DefaultGameMode = Mode->GeneratedClass;
	auto* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0, 0, -50), FRotator::ZeroRotator);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->SetActorScale3D(FVector(36, 30, 1)); Floor->SetActorLabel(TEXT("Lobby Floor"));
	World->SpawnActor<APlayerStart>(FVector(0, 0, 110), FRotator::ZeroRotator);
	World->SpawnActor<ADirectionalLight>(FVector(0, 0, 700), FRotator(-60, -25, 0));
	World->SpawnActor<ASkyLight>();
	const auto Npc = [&](EASLobbyService Service, const TCHAR* Name, FVector Position)
	{
		auto* Actor = World->SpawnActor<AASLobbyServiceNpc>(Position, FRotator::ZeroRotator);
		Actor->Service = Service; Actor->DisplayName = FText::FromString(Name); Actor->SetActorLabel(Name);
	};
	Npc(EASLobbyService::Modules, TEXT("모듈 정비"), FVector(-600, -400, 80));
	Npc(EASLobbyService::Characters, TEXT("캐릭터 변경"), FVector(0, -650, 80));
	Npc(EASLobbyService::Matchmaking, TEXT("매칭 담당관"), FVector(600, -400, 80));
	auto* Quest = World->SpawnActor<AASQuestNpc>(FVector(600, 400, 80), FRotator::ZeroRotator);
	Quest->Definition = LoadObject<UASQuestNpcDefinition>(nullptr, TEXT("/Game/ApocalypseSurvival/Quests/NPC/DA_QuestNpc_Researcher.DA_QuestNpc_Researcher"));
	Quest->SetActorLabel(TEXT("퀘스트 연구원"));
	auto* Bounds = World->SpawnActor<ANavMeshBoundsVolume>();
	BuildLobbyBounds(Bounds);
	return UEditorLoadingAndSavingUtils::SaveMap(World, MapPath) ? 0 : 1;
}
