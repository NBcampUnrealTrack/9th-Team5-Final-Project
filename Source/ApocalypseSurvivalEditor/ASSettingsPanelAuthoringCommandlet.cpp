#include "ASSettingsPanelAuthoringCommandlet.h"

#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/ContentWidget.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/InputKeySelector.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Core/UI/ASKeyBindingsWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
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

	const FString MenuRoot = TEXT("/Game/ApocalypseSurvival/Core/UI/MainMenu/");

	template <typename T>
	T* Make(UWidgetTree* Tree, const TCHAR* Name = nullptr, const bool bVariable = false)
	{
		T* Widget = Tree->ConstructWidget<T>(T::StaticClass(), Name ? FName(Name) : NAME_None);
		Widget->bIsVariable = bVariable;
		return Widget;
	}

	UWidgetBlueprint* FindOrCreateWidgetBlueprint(const FString& Name, UClass* Parent, bool& bCreated)
	{
		const FString Path = MenuRoot + Name;
		if (UWidgetBlueprint* Existing = LoadObject<UWidgetBlueprint>(nullptr, *(Path + TEXT(".") + Name)))
		{
			bCreated = false;
			return Existing;
		}
		bCreated = true;
		return Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Path), FName(*Name),
			BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
	}

	/** 위젯 이름을 변수 GUID 표에 등록하고 컴파일해서 저장한다. 오류가 나면 false. */
	bool CompileAndSave(UWidgetBlueprint* BP)
	{
		if (!BP) return false;
		TSet<FName> Names;
		BP->ForEachSourceWidget([&Names](UWidget* Widget) { Names.Add(Widget->GetFName()); });
		for (auto It = BP->WidgetVariableNameToGuidMap.CreateIterator(); It; ++It)
		{
			if (!Names.Contains(It.Key())) It.RemoveCurrent();
		}
		BP->ForEachSourceWidget([BP](UWidget* Widget)
		{
			if (!BP->WidgetVariableNameToGuidMap.Contains(Widget->GetFName()))
			{
				BP->WidgetVariableNameToGuidMap.Add(Widget->GetFName(), FGuid::NewDeterministicGuid(Widget->GetPathName()));
			}
		});
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);
		if (BP->Status == BS_Error)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Compile failed: %s"), *BP->GetPathName());
			return false;
		}
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		const FString Filename = FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
		if (!UPackage::SavePackage(BP->GetOutermost(), BP, *Filename, Args))
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Save failed: %s"), *Filename);
			return false;
		}
		UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] Saved %s"), *Filename);
		return true;
	}

	/** 키 바인딩 한 줄 WBP. 이미 있으면 건드리지 않는다. */
	UWidgetBlueprint* EnsureRowBlueprint()
	{
		bool bCreated = false;
		UWidgetBlueprint* BP = FindOrCreateWidgetBlueprint(TEXT("WBP_KeyBindingRow"), UASKeyBindingRowWidget::StaticClass(), bCreated);
		if (!BP || !bCreated) return BP;
		UWidgetTree* Tree = BP->WidgetTree;
		UVerticalBox* Root = Make<UVerticalBox>(Tree);
		Tree->RootWidget = Root;
		UHorizontalBox* Line = Make<UHorizontalBox>(Tree);
		Root->AddChildToVerticalBox(Line);
		UTextBlock* Label = Make<UTextBlock>(Tree, TEXT("ActionLabel"), true);
		ASMenuStyle::StyleText(Label, 16);
		UHorizontalBoxSlot* LabelSlot = Line->AddChildToHorizontalBox(Label);
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
		UInputKeySelector* Selector = Make<UInputKeySelector>(Tree, TEXT("KeySelector"), true);
		Line->AddChildToHorizontalBox(Selector)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* Message = Make<UTextBlock>(Tree, TEXT("MessageLabel"), true);
		ASMenuStyle::StyleText(Message, 13, ASMenuStyle::Accent);
		Root->AddChildToVerticalBox(Message);
		return CompileAndSave(BP) ? BP : nullptr;
	}

	/** 키 바인딩 목록 WBP. 이미 있으면 건드리지 않는다. */
	UWidgetBlueprint* EnsureKeyBindingsBlueprint()
	{
		bool bCreated = false;
		UWidgetBlueprint* BP = FindOrCreateWidgetBlueprint(TEXT("WBP_KeyBindings"), UASKeyBindingsWidget::StaticClass(), bCreated);
		if (!BP || !bCreated) return BP;
		UWidgetTree* Tree = BP->WidgetTree;
		UBorder* Frame = Make<UBorder>(Tree);
		Tree->RootWidget = Frame;
		Frame->SetBrushColor(ASMenuStyle::Background);
		Frame->SetPadding(FMargin(24.0f));
		UVerticalBox* Layout = Make<UVerticalBox>(Tree);
		Frame->SetContent(Layout);
		UTextBlock* Title = Make<UTextBlock>(Tree, TEXT("TitleText"));
		Title->SetText(FText::FromString(TEXT("키 바인딩 - 변경 즉시 저장됩니다.")));
		ASMenuStyle::StyleText(Title, 18, ASMenuStyle::Text, true);
		Layout->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
		UScrollBox* Scroll = Make<UScrollBox>(Tree);
		Layout->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Scroll->AddChild(Make<UVerticalBox>(Tree, TEXT("Rows"), true));
		UButton* Reset = Make<UButton>(Tree, TEXT("ResetButton"), true);
		ASMenuStyle::StyleButton(Reset);
		UTextBlock* ResetText = Make<UTextBlock>(Tree, TEXT("ResetText"));
		ResetText->SetText(FText::FromString(TEXT("기본 키로 복원")));
		ASMenuStyle::StyleText(ResetText, 14);
		Reset->SetContent(ResetText);
		Layout->AddChildToVerticalBox(Reset)->SetPadding(FMargin(0.0f, 12.0f, 0.0f, 0.0f));
		return CompileAndSave(BP) ? BP : nullptr;
	}

	struct FRowSlotInfo
	{
		FMargin Padding;
		TEnumAsByte<EHorizontalAlignment> HAlign = HAlign_Fill;
		TEnumAsByte<EVerticalAlignment> VAlign = VAlign_Fill;
		FSlateChildSize Size;
	};

	FRowSlotInfo ReadSlot(const UWidget* Widget)
	{
		FRowSlotInfo Info;
		if (const UVerticalBoxSlot* BoxSlot = Widget ? Cast<UVerticalBoxSlot>(Widget->Slot) : nullptr)
		{
			Info.Padding = BoxSlot->GetPadding();
			Info.HAlign = BoxSlot->GetHorizontalAlignment();
			Info.VAlign = BoxSlot->GetVerticalAlignment();
			Info.Size = BoxSlot->GetSize();
		}
		return Info;
	}

	void AddToPage(UVerticalBox* Page, UWidget* Widget, const FRowSlotInfo& Info)
	{
		Widget->RemoveFromParent();
		UVerticalBoxSlot* BoxSlot = Page->AddChildToVerticalBox(Widget);
		BoxSlot->SetPadding(Info.Padding);
		BoxSlot->SetHorizontalAlignment(Info.HAlign);
		BoxSlot->SetVerticalAlignment(Info.VAlign);
		BoxSlot->SetSize(Info.Size);
	}

	/** 슬라이더 줄(라벨, 슬라이더, 퍼센트)을 본보기 줄과 같은 모양으로 복제한다. */
	UHorizontalBox* CloneSliderRow(UWidgetTree* Tree, const UHorizontalBox* SourceRow, const FString& Prefix, const TCHAR* LabelText,
		const float Min, const float Max, const float Value)
	{
		const UTextBlock* SourceLabel = Cast<UTextBlock>(SourceRow->GetChildAt(0));
		const USizeBox* SourceSize = Cast<USizeBox>(SourceRow->GetChildAt(1));
		const UHorizontalBox* SourceSliderBox = SourceSize ? Cast<UHorizontalBox>(SourceSize->GetContent()) : nullptr;
		const USlider* SourceSlider = SourceSliderBox ? Cast<USlider>(SourceSliderBox->GetChildAt(0)) : nullptr;
		const UTextBlock* SourcePercent = Cast<UTextBlock>(SourceRow->GetChildAt(2));
		if (!SourceLabel || !SourceSize || !SourceSliderBox || !SourceSlider || !SourcePercent) return nullptr;
		UHorizontalBox* Row = Make<UHorizontalBox>(Tree, *(Prefix + TEXT("Row")));
		UTextBlock* Label = CloneLeaf(Tree, SourceLabel, *(Prefix + TEXT("Label")));
		Label->bIsVariable = false;
		Label->SetText(FText::FromString(LabelText));
		USizeBox* Size = Make<USizeBox>(Tree, *(Prefix + TEXT("SizeBox")));
		CopyDeclaredProperties(SourceSize, Size, USizeBox::StaticClass());
		UHorizontalBox* SliderBox = Make<UHorizontalBox>(Tree, *(Prefix + TEXT("SliderBox")));
		USlider* Slider = CloneLeaf(Tree, SourceSlider, *(Prefix + TEXT("Slider")));
		Slider->SetMinValue(Min);
		Slider->SetMaxValue(Max);
		Slider->SetStepSize(0.05f);
		Slider->SetValue(Value);
		UTextBlock* Percent = CloneLeaf(Tree, SourcePercent, *(Prefix + TEXT("Percentage")));
		Percent->SetText(FText::FromString(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Value * 100.0f))));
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
		return Row;
	}

	/** 체크박스 줄(라벨, 체크박스)을 본보기 줄과 같은 모양으로 복제한다. */
	UHorizontalBox* CloneCheckRow(UWidgetTree* Tree, const UHorizontalBox* SourceRow, const FString& Prefix, const TCHAR* LabelText, const bool bChecked)
	{
		const UTextBlock* SourceLabel = Cast<UTextBlock>(SourceRow->GetChildAt(0));
		const USizeBox* SourceSize = Cast<USizeBox>(SourceRow->GetChildAt(1));
		const UCheckBox* SourceCheck = SourceSize ? Cast<UCheckBox>(SourceSize->GetContent()) : nullptr;
		if (!SourceLabel || !SourceSize || !SourceCheck) return nullptr;
		UHorizontalBox* Row = Make<UHorizontalBox>(Tree, *(Prefix + TEXT("Row")));
		UTextBlock* Label = CloneLeaf(Tree, SourceLabel, *(Prefix + TEXT("Label")));
		Label->bIsVariable = false;
		Label->SetText(FText::FromString(LabelText));
		USizeBox* Size = Make<USizeBox>(Tree, *(Prefix + TEXT("SizeBox")));
		CopyDeclaredProperties(SourceSize, Size, USizeBox::StaticClass());
		UCheckBox* Check = CloneLeaf(Tree, SourceCheck, *(Prefix + TEXT("CheckBox")));
		Check->SetIsChecked(bChecked);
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
		Attach(Size, Check, SourceCheck);
		return Row;
	}

	/** 위젯과 그 자손을 트리에서 떼어내 임시 패키지로 보낸다(저장되지 않게 한다). */
	void DetachRecursive(UWidgetBlueprint* BP, UWidget* Widget)
	{
		TArray<UWidget*> Nodes;
		TFunction<void(UWidget*)> Collect = [&](UWidget* Node)
		{
			Nodes.Add(Node);
			if (UPanelWidget* Panel = Cast<UPanelWidget>(Node))
			{
				for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index) Collect(Panel->GetChildAt(Index));
			}
			else if (UContentWidget* Content = Cast<UContentWidget>(Node))
			{
				if (Content->GetContent()) Collect(Content->GetContent());
			}
		};
		Collect(Widget);
		Widget->RemoveFromParent();
		for (UWidget* Node : Nodes)
		{
			BP->WidgetVariableNameToGuidMap.Remove(Node->GetFName());
			Node->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		}
	}

	/** 키 바인딩 행의 모양을 드롭다운에 맞춰 촘촘하게 다듬는다. 여러 번 실행해도 같은 결과다. */
	bool PolishRowBlueprint(const UComboBoxString* Combo)
	{
		UWidgetBlueprint* RowBP = LoadObject<UWidgetBlueprint>(nullptr, *(MenuRoot + TEXT("WBP_KeyBindingRow.WBP_KeyBindingRow")));
		if (!RowBP || !RowBP->WidgetTree) return false;
		UWidgetTree* Tree = RowBP->WidgetTree;
		UInputKeySelector* Selector = Cast<UInputKeySelector>(Tree->FindWidget(TEXT("KeySelector")));
		UTextBlock* Label = Cast<UTextBlock>(Tree->FindWidget(TEXT("ActionLabel")));
		UTextBlock* Message = Cast<UTextBlock>(Tree->FindWidget(TEXT("MessageLabel")));
		if (!Selector || !Label || !Message) return false;
		RowBP->Modify();
		FButtonStyle ButtonStyle = Combo->GetWidgetStyle().ComboButtonStyle.ButtonStyle;
		ButtonStyle.NormalPadding = FMargin(8.0f, 3.0f);
		ButtonStyle.PressedPadding = FMargin(8.0f, 3.0f);
		Selector->SetButtonStyle(ButtonStyle);
		FTextBlockStyle TextStyle = Selector->GetTextStyle();
		FSlateFontInfo Font = Combo->GetFont();
		Font.Size = 14;
		TextStyle.SetFont(Font);
		TextStyle.SetColorAndOpacity(Combo->GetForegroundColor());
		Selector->SetTextStyle(TextStyle);
		ASMenuStyle::StyleText(Label, 14);
		Message->SetVisibility(ESlateVisibility::Collapsed);
		return CompileAndSave(RowBP);
	}

	/** 설정 패널: 적용 버튼을 뒤로가기 위에 고정, 탭 영역이 남는 높이를 채우게, 조작 탭의 키 바인딩 줄 삭제. */
	int32 Polish()
	{
		UWidgetBlueprint* Panel = LoadObject<UWidgetBlueprint>(nullptr, PanelPath);
		if (!Panel || !Panel->WidgetTree)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Missing %s"), PanelPath);
			return 1;
		}
		UWidgetTree* Tree = Panel->WidgetTree;
		UCanvasPanel* Canvas = Cast<UCanvasPanel>(Tree->RootWidget);
		UVerticalBox* List = Cast<UVerticalBox>(Tree->FindWidget(TEXT("VerticalBox_148")));
		UWidget* Apply = Tree->FindWidget(TEXT("ApplyButton"));
		UWidget* Back = Tree->FindWidget(TEXT("BackButton"));
		UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Tree->FindWidget(TEXT("SettingsTabSwitcher")));
		const UComboBoxString* Combo = Cast<UComboBoxString>(Tree->FindWidget(TEXT("WindowModeComboBox")));
		const UCanvasPanelSlot* ListSlot = List ? Cast<UCanvasPanelSlot>(List->Slot) : nullptr;
		const UCanvasPanelSlot* BackSlot = Back ? Cast<UCanvasPanelSlot>(Back->Slot) : nullptr;
		if (!Canvas || !List || !Apply || !Back || !Switcher || !Combo || !ListSlot || !BackSlot)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Run -Tabs first, or the panel layout is not the expected one."));
			return 1;
		}
		Panel->Modify();
		Tree->Modify();

		// 1) 적용 버튼: 캔버스의 뒤로가기 버튼 바로 위, 설정 목록과 같은 가로 위치·너비.
		if (Apply->GetParent() != Canvas)
		{
			constexpr float ApplyHeight = 56.0f;
			constexpr float Gap = 16.0f;
			const FAnchorData ListLayout = ListSlot->GetLayout();
			const FAnchorData BackLayout = BackSlot->GetLayout();
			Apply->RemoveFromParent();
			UCanvasPanelSlot* ApplySlot = Canvas->AddChildToCanvas(Apply);
			FAnchorData Layout;
			Layout.Anchors = BackLayout.Anchors;
			Layout.Alignment = BackLayout.Alignment;
			Layout.Offsets = FMargin(ListLayout.Offsets.Left, BackLayout.Offsets.Top - Gap - ApplyHeight, ListLayout.Offsets.Right, ApplyHeight);
			ApplySlot->SetLayout(Layout);
			ApplySlot->SetAutoSize(false);
		}

		// 2) 탭 영역(스위처)이 목록의 남는 높이를 채운다. 키 바인딩 목록은 이 높이 안에서 스크롤된다.
		if (UVerticalBoxSlot* SwitcherSlot = Cast<UVerticalBoxSlot>(Switcher->Slot))
		{
			SwitcherSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			SwitcherSlot->SetHorizontalAlignment(HAlign_Fill);
			SwitcherSlot->SetVerticalAlignment(VAlign_Fill);
		}

		// 3) 조작 탭의 키 바인딩 줄(라벨과 버튼)은 키 바인딩 탭이 있으니 지운다.
		if (UWidget* KeyRow = Tree->FindWidget(TEXT("HorizontalBox_3")))
		{
			DetachRecursive(Panel, KeyRow);
		}

		if (!PolishRowBlueprint(Combo)) return 1;
		if (!CompileAndSave(Panel)) return 1;
		UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] Polished the settings panel and key binding rows."));
		return 0;
	}

	/** WBP_SettingsPanel 을 화면·사운드·조작·키 바인딩 4탭으로 재배치하고 새 항목 줄을 넣는다. 이미 적용됐으면 0 을 돌려주고 끝낸다. */
	/** 화면 탭의 창 모드 줄을 본보기로 모니터 선택 줄(라벨, 콤보박스)을 만들어 창 모드 줄 바로 위에 넣는다. 이미 있으면 아무것도 하지 않는다. */
	int32 AddMonitorRow()
	{
		UWidgetBlueprint* Panel = LoadObject<UWidgetBlueprint>(nullptr, PanelPath);
		if (!Panel || !Panel->WidgetTree)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Missing %s"), PanelPath);
			return 1;
		}
		UWidgetTree* Tree = Panel->WidgetTree;
		if (Tree->FindWidget(TEXT("MonitorComboBox")))
		{
			UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] MonitorComboBox already exists. Nothing changed."));
			return 0;
		}
		const UComboBoxString* SourceCombo = Cast<UComboBoxString>(Tree->FindWidget(TEXT("WindowModeComboBox")));
		const USizeBox* SourceSize = SourceCombo ? Cast<USizeBox>(SourceCombo->GetParent()) : nullptr;
		const UHorizontalBox* SourceRow = SourceSize ? Cast<UHorizontalBox>(SourceSize->GetParent()) : nullptr;
		UVerticalBox* Page = SourceRow ? Cast<UVerticalBox>(SourceRow->GetParent()) : nullptr;
		const UTextBlock* SourceLabel = SourceRow ? Cast<UTextBlock>(SourceRow->GetChildAt(0)) : nullptr;
		if (!SourceCombo || !SourceSize || !SourceRow || !Page || !SourceLabel)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] The window mode row does not have the expected layout. Run -Dump to inspect it."));
			return 1;
		}
		Panel->Modify();
		Tree->Modify();

		UHorizontalBox* Row = Make<UHorizontalBox>(Tree, TEXT("MonitorRow"));
		UTextBlock* Label = CloneLeaf(Tree, SourceLabel, TEXT("MonitorLabel"));
		Label->bIsVariable = false;
		Label->SetText(FText::FromString(TEXT("모니터")));
		USizeBox* Size = Make<USizeBox>(Tree, TEXT("MonitorSizeBox"));
		CopyDeclaredProperties(SourceSize, Size, USizeBox::StaticClass());
		UComboBoxString* Combo = CloneLeaf(Tree, SourceCombo, TEXT("MonitorComboBox"));
		// 옵션과 선택값은 런타임에 코드가 채운다.
		Combo->ClearOptions();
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
		Attach(Size, Combo, SourceCombo);

		UPanelSlot* RowSlot = Page->InsertChildAt(Page->GetChildIndex(const_cast<UHorizontalBox*>(SourceRow)), Row);
		if (RowSlot && SourceRow->Slot && SourceRow->Slot->GetClass() == RowSlot->GetClass())
		{
			CopyDeclaredProperties(SourceRow->Slot, RowSlot, RowSlot->GetClass());
		}
		return CompileAndSave(Panel) ? 0 : 1;
	}

	int32 AddAmbientRow()
	{
		UWidgetBlueprint* Panel = LoadObject<UWidgetBlueprint>(nullptr, PanelPath);
		if (!Panel || !Panel->WidgetTree)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Missing %s"), PanelPath);
			return 1;
		}
		UWidgetTree* Tree = Panel->WidgetTree;
		if (Tree->FindWidget(TEXT("AmbientVolumeSlider")))
		{
			UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] AmbientVolumeSlider already exists. Nothing changed."));
			return 0;
		}
		const USlider* SourceSlider = Cast<USlider>(Tree->FindWidget(TEXT("SFXVolumeSlider")));
		const UTextBlock* SourcePercent = Cast<UTextBlock>(Tree->FindWidget(TEXT("SFXVolumePercentage")));
		const UHorizontalBox* SourceRow = SourcePercent ? Cast<UHorizontalBox>(SourcePercent->GetParent()) : nullptr;
		const UTextBlock* SourceLabel = SourceRow ? Cast<UTextBlock>(SourceRow->GetChildAt(0)) : nullptr;
		const UHorizontalBox* SourceSliderBox = SourceSlider ? Cast<UHorizontalBox>(SourceSlider->GetParent()) : nullptr;
		const USizeBox* SourceSize = SourceSliderBox ? Cast<USizeBox>(SourceSliderBox->GetParent()) : nullptr;
		UVerticalBox* List = SourceRow ? Cast<UVerticalBox>(SourceRow->GetParent()) : nullptr;
		if (!SourceSlider || !SourcePercent || !SourceRow || !SourceLabel || !SourceSliderBox || !SourceSize || !List)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] The SFX row does not have the expected layout."));
			return 1;
		}

		Panel->Modify();
		Tree->Modify();
		UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("AmbientVolumeRow"));
		UTextBlock* Label = CloneLeaf(Tree, SourceLabel, TEXT("AmbientVolumeLabel"));
		Label->bIsVariable = false;
		Label->SetText(FText::FromString(TEXT("환경음")));
		USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("AmbientVolumeSizeBox"));
		CopyDeclaredProperties(SourceSize, Size, USizeBox::StaticClass());
		UHorizontalBox* SliderBox = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("AmbientVolumeSliderBox"));
		USlider* Slider = CloneLeaf(Tree, SourceSlider, TEXT("AmbientVolumeSlider"));
		Slider->SetMinValue(0.0f);
		Slider->SetMaxValue(1.0f);
		Slider->SetStepSize(0.05f);
		Slider->SetValue(1.0f);
		UTextBlock* Percent = CloneLeaf(Tree, SourcePercent, TEXT("AmbientVolumePercentage"));
		Percent->SetText(FText::FromString(TEXT("100%")));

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
		const int32 SourceIndex = List->GetChildIndex(const_cast<UHorizontalBox*>(SourceRow));
		UPanelSlot* RowSlot = List->InsertChildAt(SourceIndex + 1, Row);
		if (RowSlot && SourceRow->Slot && SourceRow->Slot->GetClass() == RowSlot->GetClass())
		{
			CopyDeclaredProperties(SourceRow->Slot, RowSlot, RowSlot->GetClass());
		}
		for (const TCHAR* Name : { TEXT("AmbientVolumeRow"), TEXT("AmbientVolumeLabel"), TEXT("AmbientVolumeSizeBox"),
			TEXT("AmbientVolumeSliderBox"), TEXT("AmbientVolumeSlider"), TEXT("AmbientVolumePercentage") })
		{
			if (!Panel->WidgetVariableNameToGuidMap.Contains(FName(Name))) Panel->OnVariableAdded(FName(Name));
		}
		if (!CompileAndSave(Panel)) return 1;
		UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] Added the ambient volume row below SFX."));
		return 0;
	}

	int32 AddGraphicsOffRows()
	{
		UWidgetBlueprint* Panel = LoadObject<UWidgetBlueprint>(nullptr, PanelPath);
		if (!Panel || !Panel->WidgetTree) return 1;
		UWidgetTree* Tree = Panel->WidgetTree;
		UComboBoxString* SourceCombo = Cast<UComboBoxString>(Tree->FindWidget(TEXT("ShadowQualityComboBox")));
		const USizeBox* SourceSize = SourceCombo ? Cast<USizeBox>(SourceCombo->GetParent()) : nullptr;
		const UHorizontalBox* SourceRow = SourceSize ? Cast<UHorizontalBox>(SourceSize->GetParent()) : nullptr;
		const UTextBlock* SourceLabel = SourceRow && SourceRow->GetChildrenCount() > 0 ? Cast<UTextBlock>(SourceRow->GetChildAt(0)) : nullptr;
		UVerticalBox* List = SourceRow ? Cast<UVerticalBox>(SourceRow->GetParent()) : nullptr;
		if (!SourceCombo || !SourceRow || !SourceLabel || !SourceSize || !List)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] The shadow quality row does not have the expected layout."));
			return 1;
		}

		Panel->Modify();
		Tree->Modify();
		int32 InsertIndex = List->GetChildIndex(const_cast<UHorizontalBox*>(SourceRow)) + 1;
		for (const auto& RowInfo : { TPair<const TCHAR*, const TCHAR*>(TEXT("GlobalIlluminationQuality"), TEXT("전역 조명")),
			TPair<const TCHAR*, const TCHAR*>(TEXT("ReflectionQuality"), TEXT("반사")) })
		{
			const FString ComboName = FString::Printf(TEXT("%sComboBox"), RowInfo.Key);
			if (Tree->FindWidget(*ComboName)) continue;
			const FString RowName = FString::Printf(TEXT("%sRow"), RowInfo.Key);
			const FString LabelName = FString::Printf(TEXT("%sLabel"), RowInfo.Key);
			const FString SizeName = FString::Printf(TEXT("%sSizeBox"), RowInfo.Key);
			UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), FName(*RowName));
			UTextBlock* Label = CloneLeaf(Tree, SourceLabel, *LabelName);
			Label->bIsVariable = false;
			Label->SetText(FText::FromString(RowInfo.Value));
			USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), FName(*SizeName));
			CopyDeclaredProperties(SourceSize, Size, USizeBox::StaticClass());
			UComboBoxString* Combo = CloneLeaf(Tree, SourceCombo, *ComboName);
			Combo->ClearOptions();
			const auto Attach = [](UPanelWidget* Parent, UWidget* Child, const UWidget* Template)
			{
				UPanelSlot* NewSlot = Parent->AddChild(Child);
				if (NewSlot && Template && Template->Slot && Template->Slot->GetClass() == NewSlot->GetClass())
					CopyDeclaredProperties(Template->Slot, NewSlot, NewSlot->GetClass());
			};
			Attach(Row, Label, SourceLabel);
			Attach(Row, Size, SourceSize);
			Attach(Size, Combo, SourceCombo);
			UPanelSlot* RowSlot = List->InsertChildAt(InsertIndex++, Row);
			if (RowSlot && SourceRow->Slot && SourceRow->Slot->GetClass() == RowSlot->GetClass())
				CopyDeclaredProperties(SourceRow->Slot, RowSlot, RowSlot->GetClass());
		}
		return CompileAndSave(Panel) ? 0 : 1;
	}

	int32 BuildTabs()
	{
		UWidgetBlueprint* Panel = LoadObject<UWidgetBlueprint>(nullptr, PanelPath);
		if (!Panel || !Panel->WidgetTree)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Missing %s"), PanelPath);
			return 1;
		}
		UWidgetTree* Tree = Panel->WidgetTree;
		if (Tree->FindWidget(TEXT("SettingsTabSwitcher")))
		{
			UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] SettingsTabSwitcher already exists. Nothing changed."));
			return 0;
		}
		UVerticalBox* List = Cast<UVerticalBox>(Tree->FindWidget(TEXT("VerticalBox_148")));
		UWidget* ApplyButton = Tree->FindWidget(TEXT("ApplyButton"));
		const UHorizontalBox* SliderTemplate = Cast<UHorizontalBox>(Tree->FindWidget(TEXT("CameraScrollSpeedRow")));
		const UHorizontalBox* CheckTemplate = Cast<UHorizontalBox>(Tree->FindWidget(TEXT("RightClickAttackRow")));
		if (!List || !ApplyButton || !SliderTemplate || !CheckTemplate)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] The settings panel does not have the expected layout. Run -Dump to inspect it."));
			return 1;
		}

		UWidgetBlueprint* RowBP = EnsureRowBlueprint();
		UWidgetBlueprint* KeysBP = EnsureKeyBindingsBlueprint();
		if (!RowBP || !KeysBP || !KeysBP->GeneratedClass) return 1;

		Panel->Modify();
		Tree->Modify();

		// 본보기 줄의 슬롯 모양과 기존 줄들의 슬롯 모양을 먼저 기억해 둔다.
		TMap<FName, FRowSlotInfo> SlotInfos;
		for (int32 Index = 0; Index < List->GetChildrenCount(); ++Index)
		{
			SlotInfos.Add(List->GetChildAt(Index)->GetFName(), ReadSlot(List->GetChildAt(Index)));
		}
		const FRowSlotInfo SliderInfo = ReadSlot(SliderTemplate);
		const FRowSlotInfo CheckInfo = ReadSlot(CheckTemplate);

		UHorizontalBox* BrightnessRow = CloneSliderRow(Tree, SliderTemplate, TEXT("Brightness"), TEXT("밝기"),
			0.5f, 1.5f, 1.0f);
		UHorizontalBox* MuteRow = CloneCheckRow(Tree, CheckTemplate, TEXT("MuteWhenUnfocused"), TEXT("창 밖에서 소리 끄기"), true);
		UHorizontalBox* WalkRow = CloneCheckRow(Tree, CheckTemplate, TEXT("WalkToCast"), TEXT("사거리 밖 걸어가서 시전"), true);
		if (!BrightnessRow || !MuteRow || !WalkRow)
		{
			UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Could not clone the template rows."));
			return 1;
		}

		// 탭 버튼 줄.
		UHorizontalBox* TabBar = Make<UHorizontalBox>(Tree, TEXT("SettingsTabBar"));
		const TCHAR* TabNames[] = { TEXT("DisplayTabButton"), TEXT("AudioTabButton"), TEXT("ControlsTabButton"), TEXT("KeyBindingsTabButton") };
		const TCHAR* TabLabels[] = { TEXT("화면"), TEXT("사운드"), TEXT("조작"), TEXT("키 바인딩") };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			UButton* Tab = Make<UButton>(Tree, TabNames[Index], true);
			ASMenuStyle::StyleButton(Tab);
			UTextBlock* TabText = Make<UTextBlock>(Tree, *FString::Printf(TEXT("%sLabel"), TabNames[Index]));
			TabText->SetText(FText::FromString(TabLabels[Index]));
			ASMenuStyle::StyleText(TabText, 16);
			Tab->SetContent(TabText);
			UHorizontalBoxSlot* TabSlot = TabBar->AddChildToHorizontalBox(Tab);
			TabSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TabSlot->SetPadding(FMargin(0.0f, 0.0f, 6.0f, 0.0f));
		}

		// 페이지 4개.
		UWidgetSwitcher* Switcher = Make<UWidgetSwitcher>(Tree, TEXT("SettingsTabSwitcher"), true);
		UVerticalBox* Pages[4];
		const TCHAR* PageNames[] = { TEXT("SettingsPageDisplay"), TEXT("SettingsPageAudio"), TEXT("SettingsPageControls"), TEXT("SettingsPageKeyBindings") };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Pages[Index] = Make<UVerticalBox>(Tree, PageNames[Index]);
			Switcher->AddChild(Pages[Index]);
		}

		const auto Move = [&](UVerticalBox* Page, const TCHAR* Name)
		{
			UWidget* Widget = Tree->FindWidget(FName(Name));
			if (!Widget) { UE_LOG(LogTemp, Warning, TEXT("[SettingsPanelAuthoring] Missing widget %s"), Name); return; }
			AddToPage(Page, Widget, SlotInfos.FindRef(Widget->GetFName()));
		};
		Move(Pages[0], TEXT("ScreenSettings"));
		Move(Pages[0], TEXT("HorizontalBox"));
		Move(Pages[0], TEXT("HorizontalBox1"));
		Move(Pages[0], TEXT("HorizontalBox2"));
		Move(Pages[0], TEXT("HorizontalBox4"));
		AddToPage(Pages[0], BrightnessRow, SliderInfo);
		Move(Pages[0], TEXT("GraphicsQuality"));
		Move(Pages[0], TEXT("HorizontalBox3_1"));
		Move(Pages[0], TEXT("HorizontalBox3"));
		Move(Pages[0], TEXT("HorizontalBox3_2"));
		Move(Pages[0], TEXT("HorizontalBox3_3"));
		Move(Pages[1], TEXT("AudioSettings"));
		Move(Pages[1], TEXT("HorizontalBox5"));
		Move(Pages[1], TEXT("HorizontalBox6"));
		Move(Pages[1], TEXT("HorizontalBox7"));
		AddToPage(Pages[1], MuteRow, CheckInfo);
		Move(Pages[2], TEXT("KeySetting"));
		Move(Pages[2], TEXT("HorizontalBox_3"));
		Move(Pages[2], TEXT("HorizontalBox1_1"));
		AddToPage(Pages[2], WalkRow, CheckInfo);
		Move(Pages[2], TEXT("RightClickAttackRow"));
		Move(Pages[2], TEXT("CameraScrollSpeedRow"));
		UASKeyBindingsWidget* KeysPanel = Tree->ConstructWidget<UASKeyBindingsWidget>(TSubclassOf<UASKeyBindingsWidget>(KeysBP->GeneratedClass), TEXT("KeyBindingsPanel"));
		KeysPanel->bIsVariable = true;
		Pages[3]->AddChildToVerticalBox(KeysPanel)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		// 남은 위젯이 있으면 알린다(조용히 잃지 않는다). 적용 버튼은 탭 아래에 둔다.
		FRowSlotInfo ApplyInfo = SlotInfos.FindRef(ApplyButton->GetFName());
		for (int32 Index = List->GetChildrenCount() - 1; Index >= 0; --Index)
		{
			if (List->GetChildAt(Index) != ApplyButton)
			{
				UE_LOG(LogTemp, Warning, TEXT("[SettingsPanelAuthoring] Left in place: %s"), *List->GetChildAt(Index)->GetName());
			}
		}
		ApplyButton->RemoveFromParent();
		List->AddChildToVerticalBox(TabBar)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
		List->AddChildToVerticalBox(Switcher);
		UVerticalBoxSlot* ApplySlot = List->AddChildToVerticalBox(ApplyButton);
		ApplySlot->SetPadding(ApplyInfo.Padding);
		ApplySlot->SetHorizontalAlignment(ApplyInfo.HAlign);
		ApplySlot->SetVerticalAlignment(ApplyInfo.VAlign);

		if (!CompileAndSave(Panel)) return 1;
		UE_LOG(LogTemp, Display, TEXT("[SettingsPanelAuthoring] Rebuilt the settings panel as four tabs."));
		return 0;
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
	if (Params.Contains(TEXT("-Tabs"))) return BuildTabs();
	if (Params.Contains(TEXT("-Polish"))) return Polish();
	if (Params.Contains(TEXT("-Monitor"))) return AddMonitorRow();
	if (Params.Contains(TEXT("-Ambient"))) return AddAmbientRow();
	if (Params.Contains(TEXT("-GraphicsOffRows"))) return AddGraphicsOffRows();
	FString AssetName;
	FParse::Value(*Params, TEXT("-Asset="), AssetName);
	const FString Path = AssetName.IsEmpty() ? FString(PanelPath) : MenuRoot + AssetName + TEXT(".") + AssetName;
	UWidgetBlueprint* BP = LoadObject<UWidgetBlueprint>(nullptr, *Path);
	if (!BP || !BP->WidgetTree)
	{
		UE_LOG(LogTemp, Error, TEXT("[SettingsPanelAuthoring] Missing %s"), *Path);
		return 1;
	}
	UWidgetTree* Tree = BP->WidgetTree;
	if (Params.Contains(TEXT("-Dump")))
	{
		// 위젯 트리 구조를 로그로 출력한다(에셋은 바꾸지 않는다).
		TFunction<void(const UWidget*, int32)> Print = [&Print](const UWidget* Widget, const int32 Depth)
		{
			UE_LOG(LogTemp, Display, TEXT("[SettingsPanelDump] %s%s (%s)%s"), *FString::ChrN(Depth * 2, TEXT(' ')), *Widget->GetName(),
				*Widget->GetClass()->GetName(), Widget->bIsVariable ? TEXT(" [var]") : TEXT(""));
			if (const UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Widget->Slot))
			{
				const FAnchorData Layout = CanvasSlot->GetLayout();
				UE_LOG(LogTemp, Display, TEXT("[SettingsPanelDump] %s  canvas anchors=(%g,%g,%g,%g) offsets=(%g,%g,%g,%g) align=(%g,%g) autosize=%d z=%d"),
					*FString::ChrN(Depth * 2, TEXT(' ')), Layout.Anchors.Minimum.X, Layout.Anchors.Minimum.Y, Layout.Anchors.Maximum.X, Layout.Anchors.Maximum.Y,
					Layout.Offsets.Left, Layout.Offsets.Top, Layout.Offsets.Right, Layout.Offsets.Bottom, Layout.Alignment.X, Layout.Alignment.Y,
					CanvasSlot->GetAutoSize() ? 1 : 0, CanvasSlot->GetZOrder());
			}
			if (const UComboBoxString* Combo = Cast<UComboBoxString>(Widget))
			{
				const FComboBoxStyle& Style = Combo->GetWidgetStyle();
				const FLinearColor Tint = Style.ComboButtonStyle.ButtonStyle.Normal.TintColor.GetSpecifiedColor();
				UE_LOG(LogTemp, Display, TEXT("[SettingsPanelDump] %s  combo font=%g tint=(%g,%g,%g,%g) fg=(%g,%g,%g,%g)"), *FString::ChrN(Depth * 2, TEXT(' ')),
					Combo->GetFont().Size, Tint.R, Tint.G, Tint.B, Tint.A, Combo->GetForegroundColor().GetSpecifiedColor().R,
					Combo->GetForegroundColor().GetSpecifiedColor().G, Combo->GetForegroundColor().GetSpecifiedColor().B, Combo->GetForegroundColor().GetSpecifiedColor().A);
			}
			if (const UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index) Print(Panel->GetChildAt(Index), Depth + 1);
			}
		};
		if (Tree->RootWidget) Print(Tree->RootWidget, 0);
		// 저장된 에셋이 지금도 오류 없이 컴파일되는지 확인한다(저장하지 않는다).
		FKismetEditorUtilities::CompileBlueprint(BP);
		UE_LOG(LogTemp, Display, TEXT("[SettingsPanelDump] Compile status: %d (BS_UpToDate=%d, BS_UpToDateWithWarnings=%d, BS_Error=%d)"),
			static_cast<int32>(BP->Status), static_cast<int32>(BS_UpToDate), static_cast<int32>(BS_UpToDateWithWarnings), static_cast<int32>(BS_Error));
		return 0;
	}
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
