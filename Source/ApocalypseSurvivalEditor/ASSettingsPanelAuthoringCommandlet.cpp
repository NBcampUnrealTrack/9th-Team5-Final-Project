#include "ASSettingsPanelAuthoringCommandlet.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/PanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"

namespace
{
	const TCHAR* PanelPath = TEXT("/Game/ApocalypseSurvival/Core/UI/MainMenu/WBP_SettingsPanel.WBP_SettingsPanel");

	/** Source 클래스에서 선언한(부모 클래스 것 제외) 속성만 Target 으로 복사한다. 슬롯의 Parent/Content 처럼 구조를 가리키는 값은 건드리지 않는다. */
	void CopyDeclaredProperties(const UObject* Source, UObject* Target, const UClass* DeclaringClass)
	{
		if (!Source || !Target || !DeclaringClass || !Target->IsA(DeclaringClass) || !Source->IsA(DeclaringClass)) return;
		for (TFieldIterator<FProperty> It(DeclaringClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			It->CopyCompleteValue_InContainer(Target, Source);
		}
	}

	/** 잎 위젯(글자, 슬라이더)을 같은 모양으로 복제한다. 슬롯은 새로 붙일 때 만들어진다. */
	template <typename T>
	T* CloneLeaf(UWidgetTree* Tree, const T* Source, const TCHAR* Name)
	{
		T* Clone = DuplicateObject<T>(Source, Tree, FName(Name));
		Clone->Slot = nullptr;
		Clone->bIsVariable = true;
		return Clone;
	}
}

UASSettingsPanelAuthoringCommandlet::UASSettingsPanelAuthoringCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UASSettingsPanelAuthoringCommandlet::Main(const FString& Params)
{
	UWidgetBlueprint* BP = LoadObject<UWidgetBlueprint>(nullptr, PanelPath);
	if (!BP || !BP->WidgetTree)
	{
		UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Missing %s"), PanelPath);
		return 1;
	}
	UWidgetTree* Tree = BP->WidgetTree;
	if (Tree->FindWidget(TEXT("CameraScrollSpeedSlider")))
	{
		UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] CameraScrollSpeedSlider already exists. Nothing changed."));
		return 0;
	}

	// 본보기: 효과음 줄 = [라벨, SizeBox > HorizontalBox > 슬라이더, 퍼센트 글자]
	const USlider* SourceSlider = Cast<USlider>(Tree->FindWidget(TEXT("SFXVolumeSlider")));
	const UTextBlock* SourcePercent = Cast<UTextBlock>(Tree->FindWidget(TEXT("SFXVolumePercentage")));
	const UHorizontalBox* SourceRow = SourcePercent ? Cast<UHorizontalBox>(SourcePercent->GetParent()) : nullptr;
	const UTextBlock* SourceLabel = SourceRow && SourceRow->GetChildrenCount() > 0 ? Cast<UTextBlock>(SourceRow->GetChildAt(0)) : nullptr;
	const UHorizontalBox* SourceSliderBox = SourceSlider ? Cast<UHorizontalBox>(SourceSlider->GetParent()) : nullptr;
	const USizeBox* SourceSize = SourceSliderBox ? Cast<USizeBox>(SourceSliderBox->GetParent()) : nullptr;
	const UWidget* AnchorRow = Tree->FindWidget(TEXT("RightClickAttackRow"));
	UVerticalBox* List = AnchorRow ? Cast<UVerticalBox>(AnchorRow->GetParent()) : nullptr;
	if (!SourceSlider || !SourcePercent || !SourceRow || !SourceLabel || !SourceSliderBox || !SourceSize || !List)
	{
		UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] The SFX row or RightClickAttackRow does not have the expected layout."));
		return 1;
	}

	BP->Modify();
	Tree->Modify();

	UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("CameraScrollSpeedRow"));
	UTextBlock* Label = CloneLeaf(Tree, SourceLabel, TEXT("CameraScrollSpeedLabel"));
	Label->bIsVariable = false;
	Label->SetText(FText::FromString(TEXT("화면 스크롤 속도")));
	USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("CameraScrollSpeedSizeBox"));
	CopyDeclaredProperties(SourceSize, Size, USizeBox::StaticClass());
	UHorizontalBox* SliderBox = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("CameraScrollSpeedSliderBox"));
	USlider* Slider = CloneLeaf(Tree, SourceSlider, TEXT("CameraScrollSpeedSlider"));
	Slider->SetMinValue(0.25f);
	Slider->SetMaxValue(2.0f);
	Slider->SetStepSize(0.05f);
	Slider->SetValue(1.0f);
	UTextBlock* Percent = CloneLeaf(Tree, SourcePercent, TEXT("CameraScrollSpeedPercentage"));
	Percent->SetText(FText::FromString(TEXT("100%")));

	// 조립하고, 슬롯 설정(간격, 채우기, 정렬)도 본보기 줄과 같게 한다.
	const auto Attach = [](UPanelWidget* Parent, UWidget* Child, const UWidget* Template)
	{
		UPanelSlot* NewSlot = Parent->AddChild(Child);
		if (NewSlot && Template && Template->Slot && Template->Slot->GetClass() == NewSlot->GetClass())
		{
			CopyDeclaredProperties(Template->Slot, NewSlot, NewSlot->GetClass());
		}
	};
	Attach(Row, Label, SourceLabel);
	Attach(Row, Size, SourceSize);
	Attach(Row, Percent, SourcePercent);
	Attach(Size, SliderBox, SourceSliderBox);
	Attach(SliderBox, Slider, SourceSlider);

	const int32 AnchorIndex = List->GetChildIndex(AnchorRow);
	UPanelSlot* RowSlot = List->InsertChildAt(AnchorIndex + 1, Row);
	if (RowSlot && AnchorRow->Slot && AnchorRow->Slot->GetClass() == RowSlot->GetClass())
	{
		CopyDeclaredProperties(AnchorRow->Slot, RowSlot, RowSlot->GetClass());
	}

	for (const TCHAR* Name : { TEXT("CameraScrollSpeedRow"), TEXT("CameraScrollSpeedLabel"), TEXT("CameraScrollSpeedSizeBox"),
		TEXT("CameraScrollSpeedSliderBox"), TEXT("CameraScrollSpeedSlider"), TEXT("CameraScrollSpeedPercentage") })
	{
		if (!BP->WidgetVariableNameToGuidMap.Contains(FName(Name)))
		{
			BP->OnVariableAdded(FName(Name));
		}
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	if (BP->Status == BS_Error)
	{
		UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Compile failed: %s"), *BP->GetPathName());
		return 1;
	}

	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Filename = FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	if (!UPackage::SavePackage(BP->GetOutermost(), BP, *Filename, Args))
	{
		UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Save failed: %s"), *Filename);
		return 1;
	}
	UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] Added the camera scroll speed row below %s (index %d) and saved %s"),
		*AnchorRow->GetName(), AnchorIndex + 1, *Filename);
	return 0;
}
