#include "ASUIAuthoringCommandlet.h"
#include "WidgetBlueprint.h"
#include "Editor.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "UObject/ObjectRedirector.h"
#include "Components/StackBox.h"
#include "Engine/Font.h"
#include "WidgetBlueprintFactory.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/SavePackage.h"
#include "Animation/WidgetAnimation.h"
#include "UObject/MetaData.h"
#include "UObject/UObjectGlobals.h"
#include "Misc/PackageName.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/ScaleBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Items/UI/ASInventorySlotWidget.h"
#include "Items/UI/ASCraftingEntryWidget.h"
#include "Items/UI/ASLootWidget.h"
#include "Items/UI/ASLootEntryWidget.h"
#include "Components/UniformGridPanel.h"
#include "Components/WidgetSwitcher.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/Spacer.h"
#include "Core/UI/ASDeveloperMenuWidget.h"
#include "Styling/CoreStyle.h"
#include "MVVMWidgetBlueprintExtension_View.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewModelContext.h"
#include "MVVMBlueprintViewBinding.h"
#include "Modules/UI/ASModuleEntryWidget.h"
#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Modules/UI/ASModuleMenuWidget.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Modules/UI/ViewModels/ASModuleMenuViewModel.h"
#include "Modules/UI/ViewModels/ASModuleLoadoutViewModel.h"
#include "Quests/UI/ASQuestEntryWidget.h"
#include "Quests/UI/ASQuestInventoryWidget.h"
#include "Quests/UI/ViewModels/ASQuestEntryViewModel.h"
#include "Quests/UI/ViewModels/ASQuestInventoryViewModel.h"
#include "Quests/Dialogue/ASQuestDialogueWidget.h"
#include "Quests/Dialogue/ASQuestDialogueViewModel.h"
#include "Items/UI/ASPlayerMenuTabsWidget.h"
#include "Items/UI/ASInventoryPanelWidget.h"
#include "Items/UI/ASCraftingWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "Items/Loot/ASDroppedItem.h"
#include "Core/Encyclopedia/ASEncyclopediaWidget.h"
#include "Core/Encyclopedia/ASEncyclopediaMonsterCatalog.h"

bool ASAuthorEncyclopediaPortraits(const FString& PreviewMassName);

namespace
{
bool bFailed=false;
const TCHAR* Version=TEXT("DesignerMVVM1");
const FString Modules=TEXT("/Game/ApocalypseSurvival/Modules/UI/");
const FString Quests=TEXT("/Game/ApocalypseSurvival/Quests/UI/");
const FString Items=TEXT("/Game/ApocalypseSurvival/Items/UI/");

struct FAuthor
{
 UWidgetBlueprint* BP;
 TMap<FName,UWidget*> Existing;
 FAuthor(UWidgetBlueprint* InBP):BP(InBP)
 {
  TArray<UWidget*> Widgets; BP->WidgetTree->GetAllWidgets(Widgets);
  for(auto* Widget:Widgets) Existing.Add(Widget->GetFName(),Widget);
 }
 template<class T> T* Node(FName Name=NAME_None)
 {
  T* Result=Cast<T>(Existing.FindRef(Name));
  if(Result) Result->RemoveFromParent();
  else Result=BP->WidgetTree->ConstructWidget<T>(T::StaticClass(),Name);
  Result->bIsVariable=!Name.IsNone();
  return Result;
 }
 UTextBlock* Text(FName Name,const TCHAR* Value,int32 Size=14,FLinearColor Color=ASMenuStyle::Text)
 {
  auto* Result=Node<UTextBlock>(Name); Result->SetText(FText::FromString(Value));
  Result->SetFont(FSlateFontInfo(LoadObject<UFont>(nullptr,TEXT("/Engine/EngineFonts/Roboto.Roboto")),Size,Size>=20?FName(TEXT("Bold")):FName(TEXT("Regular"))));
  Result->SetColorAndOpacity(Color); Result->SetAutoWrapText(true);
  Result->SetVisibility(ESlateVisibility::HitTestInvisible); return Result;
 }
 UBorder* Border(FName Name,FLinearColor Color=ASMenuStyle::Surface,FMargin Padding=FMargin(16))
 {
  auto* Result=Node<UBorder>(Name); Result->SetContent(nullptr); Result->SetBrushColor(Color);Result->SetPadding(Padding);return Result;
 }
 UButton* Button(FName Name,const TCHAR* Label)
 {
  auto* Result=Node<UButton>(Name); Result->SetContent(Label && *Label ? Text(NAME_None,Label) : nullptr);
  ASMenuStyle::StyleButton(Result); return Result;
 }
 UUserWidget* Child(FName Name,const FString& Path)
 {
  auto* Class=LoadClass<UUserWidget>(nullptr,*(Path+TEXT(".")+FPackageName::GetShortName(Path)+TEXT("_C")));
  check(Class); auto* Result=BP->WidgetTree->ConstructWidget<UUserWidget>(Class,Name);Result->bIsVariable=true;return Result;
 }
 UVerticalBox* Window(float Width=1480,float Height=900)
 {
  auto* Canvas=Node<UCanvasPanel>(TEXT("DesignerRoot"));Canvas->ClearChildren();BP->WidgetTree->RootWidget=Canvas;
  auto* Backdrop=Border(TEXT("Backdrop"),FLinearColor(0,0,0,.78f),FMargin(24));
  auto* Slot=Canvas->AddChildToCanvas(Backdrop);Slot->SetAnchors(FAnchors(0,0,1,1));Slot->SetOffsets(FMargin(0));
  auto* Scale=Node<UScaleBox>();Scale->SetStretch(EStretch::ScaleToFit);Scale->SetStretchDirection(EStretchDirection::DownOnly);Backdrop->SetContent(Scale);
  auto* Size=Node<USizeBox>();Size->SetWidthOverride(Width);Size->SetHeightOverride(Height);Scale->SetContent(Size);CastChecked<UScaleBoxSlot>(Size->Slot)->SetHorizontalAlignment(HAlign_Center);CastChecked<UScaleBoxSlot>(Size->Slot)->SetVerticalAlignment(VAlign_Center);
  auto* Frame=Border(TEXT("WindowFrame"),ASMenuStyle::Background,FMargin(28));Size->SetContent(Frame);
  auto* Body=Node<UVerticalBox>();Frame->SetContent(Body);return Body;
 }
};
UWidgetBlueprint* Asset(const FString& Path,UClass* Parent,const TCHAR* AssetVersion=Version)
{
 if(auto* Existing=LoadObject<UWidgetBlueprint>(nullptr,*Path))
 {
  if(Existing->GetOutermost()->GetMetaData().GetValue(Existing,TEXT("ASDesignerMigration"))==FString(AssetVersion)) return nullptr;
  return Existing;
 }
 auto* Package=CreatePackage(*Path);
 return Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent,Package,*FPackageName::GetShortName(Path),BPTYPE_Normal,UWidgetBlueprint::StaticClass(),UWidgetBlueprintGeneratedClass::StaticClass()));
}
void PrepareWidgetGuids(UWidgetBlueprint* BP)
{
 TSet<UWidget*> LiveWidgets;
 BP->WidgetTree->ForEachWidget([&](UWidget* Widget){LiveWidgets.Add(Widget);});
 TArray<UObject*> TreeObjects;GetObjectsWithOuter(BP->WidgetTree,TreeObjects,EGetObjectsFlags::None);
 for(auto* Object:TreeObjects)
  if(auto* Widget=Cast<UWidget>(Object);Widget && !LiveWidgets.Contains(Widget))
   Widget->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
 TMap<FName,FGuid> CurrentGuids;
 BP->ForEachSourceWidget([&](UWidget* Widget)
 {
  const auto* ExistingGuid=BP->WidgetVariableNameToGuidMap.Find(Widget->GetFName());
  CurrentGuids.Add(Widget->GetFName(),ExistingGuid?*ExistingGuid:FGuid::NewDeterministicGuid(Widget->GetPathName()));
 });
 for(const auto& Animation:BP->Animations) if(Animation) CurrentGuids.Add(Animation->GetFName(),FGuid::NewDeterministicGuid(Animation->GetPathName()));
 BP->WidgetVariableNameToGuidMap=MoveTemp(CurrentGuids);
}
void Save(UWidgetBlueprint* BP,const TCHAR* AssetVersion=Version)
{
 PrepareWidgetGuids(BP);
 FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
 FKismetEditorUtilities::CompileBlueprint(BP);
 if(BP->Status==BS_Error) { bFailed=true;UE_LOG(LogTemp,Error,TEXT("Designer migration compile failed: %s"),*BP->GetPathName());return; }
 BP->GetOutermost()->GetMetaData().SetValue(BP,TEXT("ASDesignerMigration"),AssetVersion);
 FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 const FString Filename=FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());
 if(!UPackage::SavePackage(BP->GetOutermost(),BP,*Filename,Args)) bFailed=true;
 UE_LOG(LogTemp,Display,TEXT("Authored UI saved: %s"),*BP->GetPathName());
}
struct FBindings
{
 UWidgetBlueprint* BP;UMVVMBlueprintView* View;FGuid ModelId;UClass* Model;
 FBindings(UWidgetBlueprint* InBP,UClass* InModel,FName Context):BP(InBP),Model(InModel)
 {
  UMVVMWidgetBlueprintExtension_View* Ext=nullptr;
  for(const auto& Item:BP->GetExtensions()) if(auto* Casted=Cast<UMVVMWidgetBlueprintExtension_View>(Item)) Ext=Casted;
  if(!Ext) { Ext=NewObject<UMVVMWidgetBlueprintExtension_View>(BP);BP->AddExtension(Ext);Ext->CreateBlueprintViewInstance(); }
  View=Ext->GetBlueprintView();
  for(const auto& ExistingContext:View->GetViewModels()) if(ExistingContext.GetViewModelName()==Context){ModelId=ExistingContext.GetViewModelId();return;}
  FMVVMBlueprintViewModelContext ModelContext(Model,Context);ModelContext.CreationType=EMVVMBlueprintViewModelContextCreationType::Manual;
  // Adding a context can compile immediately, before Save has a chance to assign widget GUIDs.
  PrepareWidgetGuids(BP);
  ModelContext.bOptional=true;ModelContext.bCreateSetterFunction=true;ModelId=ModelContext.GetViewModelId();View->AddViewModel(ModelContext);
 }
 void Bind(const TCHAR* Source,UWidget* Target,const TCHAR* Destination=TEXT("Text"))
 {
  Target->bIsVariable=true;
  auto& Binding=View->AddDefaultBinding();Binding.BindingId=FGuid::NewGuid();Binding.SourcePath.SetViewModelId(ModelId);
  TArray<FString> Names;FString(Source).ParseIntoArray(Names,TEXT("."));UStruct* Owner=Model;
  for(const auto& Name:Names)
  {
   auto* Property=FindFProperty<FProperty>(Owner,*Name);checkf(Property,TEXT("No source property %s.%s"),*Owner->GetName(),*Name);
   Binding.SourcePath.AppendPropertyPath(BP,UE::MVVM::FMVVMConstFieldVariant(Property));
   if(auto* Struct=CastField<FStructProperty>(Property)) Owner=Struct->Struct;
  }
  Binding.DestinationPath.SetWidgetName(Target->GetFName());
  auto* Property=FindFProperty<FProperty>(Target->GetClass(),Destination);checkf(Property,TEXT("No destination %s"),Destination);
  Binding.DestinationPath.SetPropertyPath(BP,UE::MVVM::FMVVMConstFieldVariant(Property));
 }
};
void AuthorDroppedItemName()
{
	const TCHAR* AssetVersion = TEXT("DroppedItemName1");
	auto* BP = Asset(Items + TEXT("WBP_DroppedItemName"), UASDroppedItemNameWidget::StaticClass(), AssetVersion);
	if (!BP) return;

	FAuthor Author(BP);
	auto* Root = Author.Node<UOverlay>(TEXT("NameRoot"));
	BP->WidgetTree->RootWidget = Root;
	auto* Background = Author.Border(TEXT("NameBackground"), FLinearColor(0.015f, 0.018f, 0.022f, 0.3f),
		FMargin(12.0f, 5.0f));
	Background->SetVisibility(ESlateVisibility::HitTestInvisible);
	auto* BackgroundSlot = Root->AddChildToOverlay(Background);
	BackgroundSlot->SetPadding(FMargin(4.0f));
	BackgroundSlot->SetHorizontalAlignment(HAlign_Fill);
	BackgroundSlot->SetVerticalAlignment(VAlign_Fill);

	auto* Name = Author.Node<UTextBlock>(TEXT("ItemName"));
	FSlateFontInfo Font = Name->GetFont();
	Font.Size = 14;
	Font.TypefaceFontName = TEXT("Bold");
	Font.OutlineSettings.OutlineSize = 1;
	Name->SetFont(Font);
	Name->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	Name->SetJustification(ETextJustify::Center);
	Name->SetShadowColorAndOpacity(FLinearColor::Black);
	Name->SetShadowOffset(FVector2D(1, 1));
	Background->SetContent(Name);

	auto* Defaults = BP->GeneratedClass->GetDefaultObject<UASDroppedItemNameWidget>();
	Defaults->SetCursor(EMouseCursor::Hand);
	auto* Colors = FindFProperty<FMapProperty>(UASDroppedItemNameWidget::StaticClass(), TEXT("RarityTextColors"))
		->ContainerPtrToValuePtr<TMap<EASLootRarity, FLinearColor>>(Defaults);
	*Colors = {
		{EASLootRarity::Uncommon, FLinearColor::White},
		{EASLootRarity::Rare, FLinearColor(FColor(142, 188, 255))},
		{EASLootRarity::Epic, FLinearColor(FColor(202, 155, 255))},
		{EASLootRarity::Legendary, FLinearColor(FColor(255, 155, 148))}
	};
	Save(BP, AssetVersion);
}

namespace EncyclopediaAuthoring
{
const FString Folder = TEXT("/Game/ApocalypseSurvival/Core/UI/Encyclopedia/");
const TCHAR* EncyclopediaVersion = TEXT("Encyclopedia7");
const FLinearColor Panel(.034f, .047f, .044f);
const FLinearColor RowColor(.055f, .073f, .068f);
const FLinearColor Selection(.125f, .20f, .175f);
const FLinearColor Muted(.52f, .59f, .54f);
const FLinearColor Highlight(.66f, .83f, .72f);
const FLinearColor Amber(.92f, .72f, .36f);

FSlateBrush Brush(const FLinearColor& Color)
{
	FSlateBrush Result = *FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	Result.TintColor = Color;
	return Result;
}

template<typename T>
void Fill(T& Slot, float Weight = 1.0f)
{
	FSlateChildSize Size(ESlateSizeRule::Fill);
	Size.Value = Weight;
	Slot.SetSize(Size);
}

USizeBox* Icon(FAuthor& Author, FName FrameName, FName ImageName, float Size)
{
	auto* Frame = Author.Node<USizeBox>(FrameName);
	Frame->SetWidthOverride(Size);
	Frame->SetHeightOverride(Size);
	auto* Scale = Author.Node<UScaleBox>();
	Scale->SetStretch(EStretch::ScaleToFit);
	Scale->SetContent(Author.Node<UImage>(ImageName));
	Frame->SetContent(Scale);
	return Frame;
}

void AuthorEntry(const TCHAR* AssetName, float TileHeight, float IconSize)
{
	auto* BP = Asset(Folder + AssetName, UASEncyclopediaEntryWidget::StaticClass(), EncyclopediaVersion);
	if (!BP) return;
	FAuthor Author(BP);
	auto* TileSize = Author.Node<USizeBox>(TEXT("TileSize"));
	TileSize->SetWidthOverride(186);
	TileSize->SetHeightOverride(TileHeight);
	TileSize->SetClipping(EWidgetClipping::ClipToBounds);
	BP->WidgetTree->RootWidget = TileSize;
	auto* Surface = Author.Border(TEXT("EntrySurface"), RowColor, FMargin(0));
	TileSize->SetContent(Surface);
	auto* Button = Author.Button(TEXT("EntryButton"), nullptr);
	Surface->SetContent(Button);
	FButtonStyle Style = Button->GetStyle();
	Style.SetNormal(Brush(FLinearColor::Transparent));
	Style.SetHovered(Brush(FLinearColor(1, 1, 1, .07f)));
	Style.SetPressed(Brush(FLinearColor(1, 1, 1, .12f)));
	Style.SetNormalPadding(FMargin(8, 4));
	Style.SetPressedPadding(FMargin(8, 4));
	Button->SetStyle(Style);

	auto* Tile = Author.Node<UHorizontalBox>();
	Button->SetContent(Tile);
	auto* TileSlot = CastChecked<UButtonSlot>(Tile->Slot);
	TileSlot->SetHorizontalAlignment(HAlign_Fill);
	TileSlot->SetPadding(FMargin(0));
	auto* IconSlot = Tile->AddChildToHorizontalBox(Icon(Author, TEXT("EntryIconFrame"), TEXT("EntryIcon"), IconSize));
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0, 0, 8, 0));
	auto* Labels = Author.Node<UVerticalBox>();
	auto* LabelSlot = Tile->AddChildToHorizontalBox(Labels);
	Fill(*LabelSlot);
	LabelSlot->SetVerticalAlignment(VAlign_Center);
	auto* Name = Author.Text(TEXT("EntryName"), TEXT("항목 이름"), 16);
	Name->SetAutoWrapText(false);
	Name->SetClipping(EWidgetClipping::ClipToBounds);
	Name->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	Labels->AddChildToVerticalBox(Name);
	auto* Metadata = Author.Node<UHorizontalBox>();
	Labels->AddChildToVerticalBox(Metadata)->SetPadding(FMargin(0, 2, 0, 0));
	auto* Category = Author.Text(TEXT("EntryCategory"), TEXT("분류"), 12, Muted);
	Category->SetAutoWrapText(false);
	Category->SetClipping(EWidgetClipping::ClipToBounds);
	Category->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	Fill(*Metadata->AddChildToHorizontalBox(Category));
	auto* Status = Author.Text(TEXT("EntryStatus"), TEXT("미해금"), 12, Amber);
	Status->SetAutoWrapText(false);
	Metadata->AddChildToHorizontalBox(Status)->SetPadding(FMargin(6, 0, 0, 0));

	auto* Defaults = BP->GeneratedClass->GetDefaultObject<UASEncyclopediaEntryWidget>();
	*FindFProperty<FStructProperty>(UASEncyclopediaEntryWidget::StaticClass(), TEXT("SelectedSurface"))
		->ContainerPtrToValuePtr<FLinearColor>(Defaults) = Selection;
	Save(BP, EncyclopediaVersion);
}

void AuthorScreen()
{
	auto* BP = Asset(Folder + TEXT("WBP_Encyclopedia"), UASEncyclopediaWidget::StaticClass(), EncyclopediaVersion);
	if (!BP) return;
	const FString EntryPath = Folder + TEXT("WBP_EncyclopediaEntry.WBP_EncyclopediaEntry_C");
	const FString MonsterEntryPath = Folder + TEXT("WBP_EncyclopediaMonsterEntry.WBP_EncyclopediaMonsterEntry_C");
	auto* EntryClass = LoadClass<UASEncyclopediaEntryWidget>(nullptr, *EntryPath);
	auto* MonsterEntryClass = LoadClass<UASEncyclopediaEntryWidget>(nullptr, *MonsterEntryPath);
	if (!EntryClass || !MonsterEntryClass) { bFailed = true; return; }

	FAuthor Author(BP);
	auto* Window = Author.Window(1360, 744);
	auto* Header = Author.Node<UHorizontalBox>(TEXT("Header"));
	Header->ClearChildren();
	Window->AddChildToVerticalBox(Header)->SetPadding(FMargin(0, 0, 0, 14));
	Fill(*Header->AddChildToHorizontalBox(Author.Text(TEXT("EncyclopediaTitle"), TEXT("도감"), 34)));
	Header->AddChildToHorizontalBox(Author.Button(TEXT("CloseButton"), TEXT("닫기")))->SetVerticalAlignment(VAlign_Center);

	auto* Tabs = Author.Node<UHorizontalBox>(TEXT("Tabs"));
	Tabs->ClearChildren();
	Window->AddChildToVerticalBox(Tabs)->SetPadding(FMargin(0, 0, 0, 16));
	const TPair<FName, const TCHAR*> TabLabels[] = {
		{TEXT("ItemsButton"), TEXT("아이템")}, {TEXT("ModulesButton"), TEXT("모듈")},
		{TEXT("RelicsButton"), TEXT("유물")}, {TEXT("MonstersButton"), TEXT("몬스터")}
	};
	for (const auto& Tab : TabLabels)
	{
		auto* Button = Author.Button(Tab.Key, nullptr);
		auto* Label = Author.Text(NAME_None, Tab.Value, 18);
		Label->SetJustification(ETextJustify::Center);
		Button->SetContent(Label);
		FButtonStyle Style = Button->GetStyle();
		Style.SetNormal(Brush(Selection));
		Style.SetHovered(Brush(FLinearColor(.20f, .29f, .25f)));
		Style.SetPressed(Brush(FLinearColor(.18f, .25f, .22f)));
		Button->SetStyle(Style);
		auto* Slot = Tabs->AddChildToHorizontalBox(Button);
		Fill(*Slot);
		if (Tab.Key != TabLabels[3].Key) Slot->SetPadding(FMargin(0, 0, 6, 0));
	}

	auto* Columns = Author.Node<UHorizontalBox>(TEXT("CatalogColumns"));
	Columns->ClearChildren();
	Fill(*Window->AddChildToVerticalBox(Columns));
	auto* Left = Author.Border(TEXT("ListPanel"), Panel, FMargin(14));
	auto* LeftSlot = Columns->AddChildToHorizontalBox(Left);
	Fill(*LeftSlot, .64f);
	LeftSlot->SetPadding(FMargin(0, 0, 14, 0));
	auto* ListBody = Author.Node<UVerticalBox>();
	Left->SetContent(ListBody);

	auto* Toolbar = Author.Node<UHorizontalBox>(TEXT("ListToolbar"));
	Toolbar->ClearChildren();
	ListBody->AddChildToVerticalBox(Toolbar)->SetPadding(FMargin(0, 0, 0, 12));
	auto* Filter = Author.Node<UComboBoxString>(TEXT("CategoryFilter"));
	Filter->ClearOptions();
	*FindFProperty<FArrayProperty>(UComboBoxString::StaticClass(), TEXT("DefaultOptions"))
		->ContainerPtrToValuePtr<TArray<FString>>(Filter) = {TEXT("전체")};
	*FindFProperty<FStructProperty>(UComboBoxString::StaticClass(), TEXT("ForegroundColor"))
		->ContainerPtrToValuePtr<FSlateColor>(Filter) = FSlateColor(ASMenuStyle::Text);
	Filter->SetContentPadding(FMargin(12, 8));
	FComboBoxStyle FilterStyle = Filter->GetWidgetStyle();
	FComboButtonStyle FilterButton = FilterStyle.ComboButtonStyle;
	FButtonStyle FilterButtonStyle = FilterButton.ButtonStyle;
	FilterButtonStyle.SetNormal(Brush(RowColor)).SetHovered(Brush(Selection)).SetPressed(Brush(Selection));
	FilterButtonStyle.SetNormalForeground(ASMenuStyle::Text).SetHoveredForeground(ASMenuStyle::Text);
	FSlateBrush Arrow = FilterButton.DownArrowImage;
	Arrow.TintColor = Highlight;
	FilterButton.SetButtonStyle(FilterButtonStyle).SetMenuBorderBrush(Brush(Panel)).SetDownArrowImage(Arrow);
	Filter->SetWidgetStyle(FilterStyle.SetComboButtonStyle(FilterButton));
	Filter->AddOption(TEXT("전체"));
	Filter->SetSelectedIndex(0);
	Fill(*Toolbar->AddChildToHorizontalBox(Filter));
	auto* CountText = Author.Text(TEXT("EntryCountText"), TEXT("0개"), 15, Muted);
	CountText->SetAutoWrapText(false);
	auto* Count = Toolbar->AddChildToHorizontalBox(CountText);
	Count->SetVerticalAlignment(VAlign_Center);
	Count->SetPadding(FMargin(16, 0, 2, 0));

	auto* ListOverlay = Author.Node<UOverlay>();
	Fill(*ListBody->AddChildToVerticalBox(ListOverlay));
	auto* EntryList = Author.Node<UScrollBox>(TEXT("EntryList"));
	EntryList->ClearChildren();
	auto* EntryGrid = Author.Node<UWrapBox>(TEXT("EntryGrid"));
	EntryGrid->ClearChildren();
	EntryGrid->SetExplicitWrapSize(true);
	EntryGrid->SetWrapSize(780);
	EntryGrid->SetInnerSlotPadding(FVector2D(8, 7));
	EntryList->AddChild(EntryGrid);
	auto* ListSlot = ListOverlay->AddChildToOverlay(EntryList);
	ListSlot->SetHorizontalAlignment(HAlign_Fill);
	ListSlot->SetVerticalAlignment(VAlign_Fill);
	auto* Empty = Author.Text(TEXT("EmptyText"), TEXT("표시할 항목이 없습니다."), 16, Muted);
	Empty->SetJustification(ETextJustify::Center);
	auto* EmptySlot = ListOverlay->AddChildToOverlay(Empty);
	EmptySlot->SetVerticalAlignment(VAlign_Center);
	EmptySlot->SetHorizontalAlignment(HAlign_Center);

	auto* Right = Author.Border(TEXT("DetailPanel"), Panel, FMargin(26));
	Fill(*Columns->AddChildToHorizontalBox(Right), .36f);
	auto* DetailOverlay = Author.Node<UOverlay>();
	Right->SetContent(DetailOverlay);
	auto* DetailScroll = Author.Node<UScrollBox>(TEXT("DetailScroll"));
	DetailScroll->ClearChildren();
	auto* DetailScrollSlot = DetailOverlay->AddChildToOverlay(DetailScroll);
	DetailScrollSlot->SetHorizontalAlignment(HAlign_Fill);
	DetailScrollSlot->SetVerticalAlignment(VAlign_Fill);
	auto* DetailHint = Author.Text(TEXT("DetailHintText"), TEXT("항목을 선택하면 상세 정보가 표시됩니다."), 16, Muted);
	DetailHint->SetJustification(ETextJustify::Center);
	DetailHint->SetVisibility(ESlateVisibility::Collapsed);
	auto* DetailHintSlot = DetailOverlay->AddChildToOverlay(DetailHint);
	DetailHintSlot->SetHorizontalAlignment(HAlign_Center);
	DetailHintSlot->SetVerticalAlignment(VAlign_Center);
	auto* Detail = Author.Node<UVerticalBox>(TEXT("DetailContent"));
	Detail->ClearChildren();
	DetailScroll->AddChild(Detail);
	auto* Portrait = Icon(Author, TEXT("MonsterPortraitFrame"), TEXT("MonsterPortrait"), 244);
	Portrait->SetVisibility(ESlateVisibility::Collapsed);
	auto* PortraitSlot = Detail->AddChildToVerticalBox(Portrait);
	PortraitSlot->SetHorizontalAlignment(HAlign_Center);
	PortraitSlot->SetPadding(FMargin(0, 0, 0, 12));
	auto* DetailHeader = Author.Node<UHorizontalBox>();
	Detail->AddChildToVerticalBox(DetailHeader)->SetPadding(FMargin(0, 0, 0, 20));
	DetailHeader->AddChildToHorizontalBox(Icon(Author, TEXT("DetailIconFrame"), TEXT("DetailIcon"), 92))
		->SetPadding(FMargin(0, 0, 18, 0));
	auto* Identity = Author.Node<UVerticalBox>();
	auto* IdentitySlot = DetailHeader->AddChildToHorizontalBox(Identity);
	Fill(*IdentitySlot);
	IdentitySlot->SetVerticalAlignment(VAlign_Center);
	Identity->AddChildToVerticalBox(Author.Text(TEXT("DetailCategory"), TEXT("분류"), 15, Highlight));
	Identity->AddChildToVerticalBox(Author.Text(TEXT("DetailName"), TEXT("항목 이름"), 28))
		->SetPadding(FMargin(0, 3, 0, 5));
	Identity->AddChildToVerticalBox(Author.Text(TEXT("DetailStatus"), TEXT("등급 또는 해금 상태"), 14, Amber));
	auto* Divider = Author.Node<USizeBox>();
	Divider->SetHeightOverride(1);
	Divider->SetContent(Author.Border(NAME_None, Selection, FMargin(0)));
	Detail->AddChildToVerticalBox(Divider)->SetPadding(FMargin(0, 0, 0, 18));
	Detail->AddChildToVerticalBox(Author.Text(TEXT("DetailDescription"), TEXT("항목의 설명"), 17))
		->SetPadding(FMargin(0, 0, 0, 16));
	auto* Unlock = Author.Border(TEXT("UnlockPanel"), FLinearColor(.105f, .075f, .036f), FMargin(14));
	Detail->AddChildToVerticalBox(Unlock);
	auto* UnlockBody = Author.Node<UVerticalBox>();
	Unlock->SetContent(UnlockBody);
	UnlockBody->AddChildToVerticalBox(Author.Text(NAME_None, TEXT("해금 조건"), 16, Amber))
		->SetPadding(FMargin(0, 0, 0, 5));
	UnlockBody->AddChildToVerticalBox(Author.Text(TEXT("UnlockText"), TEXT("필요한 퀘스트 보상을 받으세요."), 16));
	auto* Hint = Window->AddChildToVerticalBox(Author.Text(TEXT("CloseHintText"), TEXT("; / Esc  닫기"), 14, Muted));
	Hint->SetHorizontalAlignment(HAlign_Right);
	Hint->SetPadding(FMargin(0, 12, 0, 0));

	auto* Defaults = BP->GeneratedClass->GetDefaultObject<UASEncyclopediaWidget>();
	Defaults->SetIsFocusable(true);
	Defaults->EntryWidgetClass = EntryClass;
	Defaults->MonsterEntryWidgetClass = MonsterEntryClass;
	*FindFProperty<FStructProperty>(UASEncyclopediaWidget::StaticClass(), TEXT("InactiveTabColor"))
		->ContainerPtrToValuePtr<FLinearColor>(Defaults) = FLinearColor(.38f, .46f, .42f);
	Save(BP, EncyclopediaVersion);
}

void AuthorMonsterEntries()
{
	const FSoftObjectPath CatalogPath = GetDefault<UASEncyclopediaSettings>()->MonsterCatalog.ToSoftObjectPath();
	if (!CatalogPath.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("Configure the encyclopedia monster catalog before authoring it."));
		bFailed = true;
		return;
	}
	const FString PackageName = CatalogPath.GetLongPackageName();
	if (FPackageName::DoesPackageExist(PackageName))
	{
		bFailed |= Cast<UASEncyclopediaMonsterCatalog>(CatalogPath.TryLoad()) == nullptr;
		return;
	}

	struct FEntry
	{
		const TCHAR* Suffix;
		FText Name;
		FText Description;
	};
	const FEntry Entries[] = {
		{TEXT("Melee"), NSLOCTEXT("ASEncyclopedia", "MassMelee", "근접형 변이체"),
			NSLOCTEXT("ASEncyclopedia", "MassMeleeDescription", "대상에게 다가와 근거리에서 공격합니다.")},
		{TEXT("Ranged"), NSLOCTEXT("ASEncyclopedia", "MassRanged", "원거리형 변이체"),
			NSLOCTEXT("ASEncyclopedia", "MassRangedDescription", "거리를 두고 투사체로 공격합니다.")},
		{TEXT("Charge"), NSLOCTEXT("ASEncyclopedia", "MassCharge", "돌진형 변이체"),
			NSLOCTEXT("ASEncyclopedia", "MassChargeDescription", "대상을 향해 빠르게 돌진합니다.")},
		{TEXT("Suicide"), NSLOCTEXT("ASEncyclopedia", "MassSuicide", "폭발형 변이체"),
			NSLOCTEXT("ASEncyclopedia", "MassSuicideDescription", "대상에게 접근해 주변에 폭발 피해를 줍니다.")},
		{TEXT("HasteSupport"), NSLOCTEXT("ASEncyclopedia", "MassHasteSupport", "가속형 변이체"),
			NSLOCTEXT("ASEncyclopedia", "MassHasteSupportDescription", "주변의 다른 몬스터를 가속해 전투를 지원합니다.")},
		{TEXT("Summoner"), NSLOCTEXT("ASEncyclopedia", "MassSummoner", "소환형 변이체"),
			NSLOCTEXT("ASEncyclopedia", "MassSummonerDescription", "전투 중 다른 몬스터를 소환합니다.")}
	};
	auto* Catalog = NewObject<UASEncyclopediaMonsterCatalog>(CreatePackage(*PackageName), FName(*CatalogPath.GetAssetName()),
		RF_Public | RF_Standalone);
	for (const FEntry& Entry : Entries)
	{
		const FString Name = FString(TEXT("DA_MonsterStats_")) + Entry.Suffix;
		const FString MonsterPackage = TEXT("/Game/ApocalypseSurvival/Data/Enemy/Stats/") + Name;
		if (!FPackageName::DoesPackageExist(MonsterPackage))
		{
			UE_LOG(LogTemp, Error, TEXT("Unknown encyclopedia monster identity: %s"), *MonsterPackage);
			bFailed = true;
			return;
		}
		auto& Presentation = Catalog->Monsters.AddDefaulted_GetRef();
		Presentation.MonsterStats = TSoftObjectPtr<UASMonsterStatDefinition>(FSoftObjectPath(MonsterPackage + TEXT(".") + Name));
		Presentation.DisplayName = Entry.Name;
		Presentation.Description = Entry.Description;
	}

	FAssetRegistryModule::AssetCreated(Catalog);
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	if (!UPackage::SavePackage(Catalog->GetOutermost(), Catalog, *Filename, Args)) bFailed = true;
}
}

void ModuleEntry(const TCHAR* Name,int32 Mode)
{
 auto* BP=Asset(Modules+Name,UASModuleEntryWidget::StaticClass());if(!BP)return;
 FAuthor A(BP);FBindings B(BP,UASModuleEntryViewModel::StaticClass(),TEXT("ModuleEntryVM"));
 auto* Outer=A.Node<USizeBox>(TEXT("EntrySize"));BP->WidgetTree->RootWidget=Outer;
 if(Mode==0){Outer->SetWidthOverride(88);Outer->SetHeightOverride(106);}
 B.Bind(TEXT("Presentation.Tooltip"),Outer,TEXT("ToolTipText"));
 auto* Layers=A.Node<UOverlay>();Outer->SetContent(Layers);
 auto* Background=A.Border(TEXT("EntryBackground"),ASMenuStyle::Surface,Mode==0?FMargin(6):FMargin(16,12));Layers->AddChild(Background);
 auto* Content=A.Node<UVerticalBox>();
 if(Mode!=2)
 {
  auto* Button=A.Button(TEXT("SelectButton"),TEXT(""));Background->SetContent(Button);Button->SetContent(Content);
  auto Style=Button->GetStyle();Style.SetNormalPadding(FMargin(0));Style.SetPressedPadding(FMargin(0));Button->SetStyle(Style);
  B.Bind(TEXT("Presentation.bCanSelect"),Button,TEXT("bIsEnabled"));
 }
 else Background->SetContent(Content);
 auto* Selection=A.Border(TEXT("SelectionOutline"),ASMenuStyle::Accent,FMargin(2));
 // Four thin bars form a non-obscuring selection frame.
 Selection->SetBrushColor(FLinearColor::Transparent);Selection->SetPadding(FMargin(0));
 auto* Edges=A.Node<UCanvasPanel>();Selection->SetContent(Edges);
 for(int32 Index=0;Index<4;++Index)
 {
  auto* Edge=A.Border(NAME_None,ASMenuStyle::Accent,FMargin(0));auto* Slot=Edges->AddChildToCanvas(Edge);
  if(Index<2){Slot->SetAnchors(FAnchors(0,Index,1,Index));Slot->SetOffsets(FMargin(0,Index?-2:0,0,2));}
  else{Slot->SetAnchors(FAnchors(Index-2,0,Index-2,1));Slot->SetOffsets(FMargin(Index==3?-2:0,0,2,0));}
 }
 Layers->AddChild(Selection);B.Bind(TEXT("Presentation.SelectionVisibility"),Selection,TEXT("Visibility"));
 if(Mode==1){auto* Slot=A.Text(TEXT("SlotLabel"),TEXT("슬롯 1"),12,ASMenuStyle::Accent);Content->AddChildToVerticalBox(Slot);B.Bind(TEXT("Presentation.SlotLabel"),Slot);}
 if(Mode==0)
 {
  auto* Badge=A.Text(TEXT("EquippedBadge"),TEXT("장착"),10,ASMenuStyle::Accent);Content->AddChildToVerticalBox(Badge);
  B.Bind(TEXT("Presentation.EquippedVisibility"),Badge,TEXT("Visibility"));
  auto* IconLayers=A.Node<UOverlay>();Content->AddChildToVerticalBox(IconLayers)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
  auto* Icon=A.Node<UImage>(TEXT("ModuleIcon"));IconLayers->AddChild(Icon);B.Bind(TEXT("Presentation.IconBrush"),Icon,TEXT("Brush"));B.Bind(TEXT("Presentation.IconVisibility"),Icon,TEXT("Visibility"));
  auto* Category=A.Text(TEXT("CategoryLabel"),TEXT("공격"),14,ASMenuStyle::Accent);IconLayers->AddChild(Category);
  B.Bind(TEXT("Presentation.Category"),Category);B.Bind(TEXT("Presentation.FallbackVisibility"),Category,TEXT("Visibility"));
 }
 auto* Title=A.Text(TEXT("NameText"),TEXT("모듈 이름"),Mode==0?11:20);Content->AddChildToVerticalBox(Title);B.Bind(TEXT("Presentation.Name"),Title);
 if(Mode!=0)
 {
  auto* Desc=A.Text(TEXT("DescriptionText"),TEXT("기본 효과 설명"),14,ASMenuStyle::Muted);Content->AddChildToVerticalBox(Desc)->SetPadding(FMargin(0,8));B.Bind(TEXT("Presentation.Description"),Desc);
  auto* Effects=A.Text(TEXT("EffectsText"),TEXT("추가 옵션 +5"),13,ASMenuStyle::Accent);Content->AddChildToVerticalBox(Effects);B.Bind(TEXT("Presentation.Effects"),Effects);
 }
 Save(BP);
}
void Loadout(const TCHAR* Name,bool bSidebar)
{
 auto* BP=Asset(Modules+Name,UASModuleLoadoutWidget::StaticClass());if(!BP)return;FAuthor A(BP);
 FBindings B(BP,UASModuleLoadoutViewModel::StaticClass(),TEXT("ModuleLoadoutVM"));
 auto* Root=A.Node<UVerticalBox>();BP->WidgetTree->RootWidget=Root;
 Root->AddChildToVerticalBox(A.Text(TEXT("Title"),TEXT("장착 모듈"),24))->SetPadding(FMargin(0,0,0,14));
 auto* Scroll=A.Node<UScrollBox>();Root->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 auto* Stack=A.Node<UStackBox>(TEXT("SlotsPanel"));Stack->SetOrientation(Orient_Horizontal);Scroll->AddChild(Stack);
 Save(BP);
}
void QuestEntry()
{
 auto* BP=Asset(Quests+TEXT("WBP_QuestEntry"),UASQuestEntryWidget::StaticClass());if(!BP)return;FAuthor A(BP);FBindings B(BP,UASQuestEntryViewModel::StaticClass(),TEXT("QuestEntryVM"));
 auto* Frame=A.Border(TEXT("EntryFrame"));BP->WidgetTree->RootWidget=Frame;auto* Body=A.Node<UVerticalBox>();Frame->SetContent(Body);
 auto* Header=A.Node<UHorizontalBox>();Body->AddChildToVerticalBox(Header);
 auto* Title=A.Text(TEXT("Title"),TEXT("퀘스트 제목"),20);Header->AddChildToHorizontalBox(Title)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));B.Bind(TEXT("Presentation.Title"),Title);
 auto* Status=A.Text(TEXT("QuestStatus"),TEXT("진행 중"),13,ASMenuStyle::Accent);Header->AddChild(Status);B.Bind(TEXT("Presentation.Status"),Status);
 auto* Desc=A.Text(TEXT("Description"),TEXT("퀘스트 설명"),14,ASMenuStyle::Muted);Body->AddChildToVerticalBox(Desc)->SetPadding(FMargin(0,12));B.Bind(TEXT("Presentation.Description"),Desc);
 auto* Columns=A.Node<UHorizontalBox>();Body->AddChild(Columns);
 auto* Goals=A.Text(TEXT("Goals"),TEXT("목표 0 / 1"));Columns->AddChildToHorizontalBox(Goals)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));B.Bind(TEXT("GoalsText"),Goals);
 auto* ItemsFrame=A.Border(TEXT("QuestItemsFrame"),ASMenuStyle::Background);Columns->AddChildToHorizontalBox(ItemsFrame)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 auto* ItemsText=A.Text(TEXT("QuestItems"),TEXT("퀘스트 물품"));ItemsFrame->SetContent(ItemsText);B.Bind(TEXT("ItemsText"),ItemsText);Save(BP);
}
void QuestPage()
{
 auto* BP=Asset(Quests+TEXT("WBP_QuestInventory"),UASQuestInventoryWidget::StaticClass());if(!BP)return;FAuthor A(BP);FBindings B(BP,UASQuestInventoryViewModel::StaticClass(),TEXT("QuestInventoryVM"));
 auto* Root=A.Node<UVerticalBox>();BP->WidgetTree->RootWidget=Root;Root->AddChild(A.Text(TEXT("Title"),TEXT("임무 기록"),24));
 auto* Empty=A.Text(TEXT("EmptyMessage"),TEXT("진행 중인 의뢰가 없습니다."),14,ASMenuStyle::Muted);Root->AddChild(Empty);B.Bind(TEXT("Presentation.EmptyMessage"),Empty);
 auto* Scroll=A.Node<UScrollBox>();Root->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Scroll->AddChild(A.Node<UVerticalBox>(TEXT("EntriesPanel")));Save(BP);
}
void Dialogue()
{
 auto* BP=Asset(Quests+TEXT("WBP_QuestDialogue"),UASQuestDialogueWidget::StaticClass());if(!BP)return;FAuthor A(BP);FBindings B(BP,UASQuestDialogueViewModel::StaticClass(),TEXT("QuestDialogueVM"));
 auto* Canvas=A.Node<UCanvasPanel>();BP->WidgetTree->RootWidget=Canvas;auto* Frame=A.Border(TEXT("DialogueFrame"),ASMenuStyle::Background,FMargin(28));
 auto* Slot=Canvas->AddChildToCanvas(Frame);Slot->SetAnchors(FAnchors(.16f,.64f,.84f,.95f));Slot->SetOffsets(FMargin(0));
 auto* Body=A.Node<UVerticalBox>();Frame->SetContent(Body);auto* Speaker=A.Text(TEXT("SpeakerText"),TEXT("의뢰인"),17,ASMenuStyle::Accent);Body->AddChild(Speaker);B.Bind(TEXT("Speaker"),Speaker);
 auto* Line=A.Text(TEXT("LineText"),TEXT("대화 내용"),18);Body->AddChildToVerticalBox(Line)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));B.Bind(TEXT("Line"),Line);
 auto* Actions=A.Node<UHorizontalBox>();Body->AddChild(Actions);Actions->AddChild(A.Button(TEXT("CloseButton"),TEXT("대화 종료")));
 auto* Next=A.Button(TEXT("ContinueButton"),TEXT("계속"));Actions->AddChild(Next);B.Bind(TEXT("ContinueLabel"),Next->GetContent());Save(BP);
}
void Tabs()
{
 auto* BP=Asset(Items+TEXT("WBP_PlayerMenuTabs"),UASPlayerMenuTabsWidget::StaticClass());if(!BP)return;FAuthor A(BP);
 auto* Frame=A.Border(TEXT("TabsFrame"),ASMenuStyle::Background,FMargin(10));BP->WidgetTree->RootWidget=Frame;auto* Row=A.Node<UHorizontalBox>();Frame->SetContent(Row);
 const TCHAR* Names[]={TEXT("인벤토리"),TEXT("퀘스트"),TEXT("모듈"),TEXT("제작")};
 for(int32 Index=0;Index<4;++Index)
 {
  auto* Button=A.Button(*FString::Printf(TEXT("MenuTab%d"),Index),TEXT(""));Row->AddChild(Button);auto* Content=A.Node<UVerticalBox>();Button->SetContent(Content);
  Content->AddChild(A.Text(*FString::Printf(TEXT("MenuLabel%d"),Index),Names[Index],16));
  auto* Mark=A.Border(*FString::Printf(TEXT("MenuIndicator%d"),Index),ASMenuStyle::Accent,FMargin(0,1));Content->AddChild(Mark);
 }
 Row->AddChildToHorizontalBox(A.Node<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Row->AddChild(A.Button(TEXT("MenuClose"),TEXT("닫기")));Save(BP);
}
void ModuleMenu()
{
 auto* BP=Asset(Modules+TEXT("WBP_ModuleMenu"),UASModuleMenuWidget::StaticClass());if(!BP)return;FAuthor A(BP);FBindings B(BP,UASModuleMenuViewModel::StaticClass(),TEXT("ModuleMenuVM"));
 auto* Body=A.Window();auto* Header=A.Node<UHorizontalBox>();Body->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,0,0,18));
 auto* Titles=A.Node<UVerticalBox>();Header->AddChildToHorizontalBox(Titles)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Titles->AddChild(A.Text(TEXT("Title"),TEXT("모듈 장착"),28));
 auto* Subtitle=A.Text(TEXT("Subtitle"),TEXT("출격 준비"),14,ASMenuStyle::Muted);Titles->AddChild(Subtitle);B.Bind(TEXT("Presentation.Subtitle"),Subtitle);
 Header->AddChild(A.Button(TEXT("CloseButton"),TEXT("닫기 · Esc")));
 auto* Columns=A.Node<UHorizontalBox>();Body->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 auto* Left=A.Node<UVerticalBox>();auto* LeftSlot=Columns->AddChildToHorizontalBox(Left);FSlateChildSize LeftSize(ESlateSizeRule::Fill);LeftSize.Value=.34f;LeftSlot->SetSize(LeftSize);LeftSlot->SetPadding(FMargin(0,0,20,0));
 auto* SlotHint=A.Text(TEXT("SlotHint"),TEXT("교체할 모듈칸을 클릭하세요."),13,ASMenuStyle::Accent);Left->AddChild(SlotHint);B.Bind(TEXT("Presentation.EditVisibility"),SlotHint,TEXT("Visibility"));
 auto* Loadout=CastChecked<UASModuleLoadoutWidget>(A.Child(TEXT("LoadoutWidget"),Modules+TEXT("WBP_ModuleLoadout")));Loadout->SetLayoutOrientation(Orient_Vertical);Left->AddChildToVerticalBox(Loadout)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 auto* Unequip=A.Button(TEXT("UnequipButton"),TEXT("선택한 슬롯 해제"));Left->AddChild(Unequip);B.Bind(TEXT("Presentation.bCanUnequip"),Unequip,TEXT("bIsEnabled"));B.Bind(TEXT("Presentation.EditVisibility"),Unequip,TEXT("Visibility"));
 auto* Right=A.Node<UVerticalBox>();auto* RightSlot=Columns->AddChildToHorizontalBox(Right);FSlateChildSize RightSize(ESlateSizeRule::Fill);RightSize.Value=.66f;RightSlot->SetSize(RightSize);
 auto* InventoryHeader=A.Node<UHorizontalBox>();Right->AddChild(InventoryHeader);auto* InventoryTitle=A.Text(TEXT("InventoryTitle"),TEXT("보유 모듈"),18);InventoryHeader->AddChildToHorizontalBox(InventoryTitle)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));B.Bind(TEXT("Presentation.InventoryTitle"),InventoryTitle);
 auto* Count=A.Text(TEXT("OwnedCount"),TEXT("0개"),13);InventoryHeader->AddChild(Count);B.Bind(TEXT("Presentation.Count"),Count);
 auto* Scroll=A.Node<UScrollBox>(TEXT("InventoryScroll"));Right->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));auto* Grid=A.Node<UUniformGridPanel>(TEXT("InventoryGrid"));Grid->SetSlotPadding(FMargin(5));Scroll->AddChild(Grid);
 auto* DetailsSize=A.Node<USizeBox>();DetailsSize->SetHeightOverride(270);Right->AddChild(DetailsSize);auto* DetailsBody=A.Node<UVerticalBox>();DetailsSize->SetContent(DetailsBody);
 auto* DetailFrame=A.Border(TEXT("SelectedDetailsContent"));DetailsBody->AddChildToVerticalBox(DetailFrame)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 FBindings DetailsBindings(BP,UASModuleEntryViewModel::StaticClass(),TEXT("SelectedModuleVM"));
 auto* DetailRows=A.Node<UVerticalBox>();DetailFrame->SetContent(DetailRows);
 for(const auto& Pair:TArray<TPair<FName,FString>>{{TEXT("Detail_NameText"),TEXT("Name")},{TEXT("Detail_DescriptionText"),TEXT("Description")},{TEXT("Detail_EffectsText"),TEXT("Effects")}})
 {auto* Text=A.Text(Pair.Key,TEXT(""),Pair.Value==TEXT("Name")?20:14);DetailRows->AddChild(Text);DetailsBindings.Bind(*(TEXT("Presentation.")+Pair.Value),Text);}
 auto* Equip=A.Button(TEXT("EquipButton"),TEXT("F 장착"));DetailsBody->AddChild(Equip);B.Bind(TEXT("Presentation.bCanEquip"),Equip,TEXT("bIsEnabled"));B.Bind(TEXT("Presentation.EditVisibility"),Equip,TEXT("Visibility"));B.Bind(TEXT("Presentation.EquipLabel"),Equip->GetContent());
 auto* Status=A.Text(TEXT("StatusText"),TEXT(""),12,ASMenuStyle::Muted);Body->AddChild(Status);B.Bind(TEXT("Presentation.Status"),Status);
 auto* Controls=A.Text(TEXT("ControlsText"),TEXT("U / Esc · 닫기"),12,ASMenuStyle::Muted);Body->AddChild(Controls);B.Bind(TEXT("Presentation.Controls"),Controls);Save(BP);
}
void Inventory()
{
 auto* BP=Asset(Items+TEXT("WBP_InventoryPanel"),UASInventoryPanelWidget::StaticClass());if(!BP)return;FAuthor A(BP);auto* Body=A.Window(1040,760);
 Body->AddChild(A.Child(TEXT("MenuTabs"),Items+TEXT("WBP_PlayerMenuTabs")));auto* Switch=A.Node<UWidgetSwitcher>(TEXT("TabContent"));Switch->ClearChildren();Body->AddChildToVerticalBox(Switch)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 auto* Page=A.Node<UVerticalBox>();Switch->AddChild(Page);Page->AddChild(A.Text(TEXT("InventoryTitle"),TEXT("인벤토리"),24));
 auto* Columns=A.Node<UHorizontalBox>();Page->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 auto* Equipment=A.Node<UVerticalBox>();Columns->AddChild(Equipment);Equipment->AddChild(A.Text(NAME_None,TEXT("장비"),12,ASMenuStyle::Accent));Equipment->AddChild(A.Node<UUniformGridPanel>(TEXT("EquipmentPanel")));
 auto* Storage=A.Node<UVerticalBox>();Columns->AddChildToHorizontalBox(Storage)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Storage->AddChild(A.Text(NAME_None,TEXT("보관함"),12,ASMenuStyle::Accent));Storage->AddChild(A.Text(TEXT("CapacityText"),TEXT("보관함"),12,ASMenuStyle::Muted));
 auto* Scroll=A.Node<UScrollBox>();Storage->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Scroll->AddChild(A.Node<UUniformGridPanel>(TEXT("SlotsPanel")));
 Page->AddChild(A.Text(NAME_None,TEXT("퀵슬롯"),12,ASMenuStyle::Accent));Page->AddChild(A.Node<UUniformGridPanel>(TEXT("QuickSlotsPanel")));Page->AddChild(A.Text(TEXT("FeedbackText"),TEXT(""),12,ASMenuStyle::Danger));
 for(const auto& Path:{Quests+TEXT("WBP_QuestInventory"),Modules+TEXT("WBP_ModuleLoadout")}) Switch->AddChild(A.Child(NAME_None,Path));
 for(const auto Name:{TEXT("CloseButton"),TEXT("CraftingButton")}) {auto* Button=A.Button(Name,TEXT(""));Button->SetVisibility(ESlateVisibility::Collapsed);Page->AddChild(Button);}
 auto* Outside=A.Border(TEXT("OutsideDropArea"),FLinearColor::Transparent,FMargin(0));Outside->SetVisibility(ESlateVisibility::Collapsed);auto* Canvas=CastChecked<UCanvasPanel>(BP->WidgetTree->RootWidget);auto* Slot=Canvas->AddChildToCanvas(Outside);Slot->SetAnchors(FAnchors(0,0,1,1));Slot->SetOffsets(FMargin(0));Slot->SetZOrder(-1);Save(BP);
}
void Crafting()
{
 auto* BP=Asset(Items+TEXT("WBP_Crafting"),UASCraftingWidget::StaticClass());if(!BP)return;FAuthor A(BP);auto* Body=A.Window(1040,760);Body->AddChild(A.Child(TEXT("MenuTabs"),Items+TEXT("WBP_PlayerMenuTabs")));Body->AddChild(A.Text(TEXT("Title"),TEXT("아이템 제작"),24));
 auto* Columns=A.Node<UHorizontalBox>();Body->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 auto* Recipes=A.Node<UVerticalBox>();Columns->AddChildToHorizontalBox(Recipes)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Recipes->AddChild(A.Text(NAME_None,TEXT("제작 목록"),12,ASMenuStyle::Accent));
 auto* Scroll=A.Node<UScrollBox>();Recipes->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Scroll->AddChild(A.Node<UVerticalBox>(TEXT("RecipeList")));Recipes->AddChild(A.Text(TEXT("EmptyRecipesText"),TEXT("제작법 없음")));
 auto* Details=A.Node<UVerticalBox>();Columns->AddChildToHorizontalBox(Details)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 for(const auto Name:{TEXT("SelectedNameText"),TEXT("SelectedCategoryText"),TEXT("WeaponStatsText"),TEXT("Details"),TEXT("OwnedResultText")}) Details->AddChild(A.Text(Name,TEXT(""),Name==FString(TEXT("SelectedNameText"))?22:14));
 auto* Preview=A.Node<USizeBox>();Preview->SetHeightOverride(200);Details->AddChild(Preview);auto* Layers=A.Node<UOverlay>();Preview->SetContent(Layers);Layers->AddChild(A.Node<UImage>(TEXT("ResultIcon")));Layers->AddChild(A.Text(TEXT("ResultFallback"),TEXT("미리보기 없음"),12));
 auto* Materials=A.Node<UVerticalBox>();Columns->AddChildToHorizontalBox(Materials)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Materials->AddChild(A.Text(NAME_None,TEXT("필요 재료"),12,ASMenuStyle::Accent));auto* MaterialScroll=A.Node<UScrollBox>();Materials->AddChildToVerticalBox(MaterialScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));MaterialScroll->AddChild(A.Node<UVerticalBox>(TEXT("MaterialList")));Materials->AddChild(A.Text(TEXT("AvailabilityText"),TEXT("")));
 Body->AddChild(A.Text(TEXT("Status"),TEXT(""),12));Body->AddChild(A.Button(TEXT("CraftButton"),TEXT("제작")));auto* Close=A.Button(TEXT("CloseButton"),TEXT("닫기"));Close->SetVisibility(ESlateVisibility::Collapsed);Body->AddChild(Close);Save(BP);
}
// Restore the spacing and sizing lost when the former native crafting layout was authored in WBP.
// This is a one-time asset repair; runtime widgets continue to respect Designer edits.
void RepairCraftingLayout()
{
 auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Items+TEXT("WBP_Crafting")));if(!BP){bFailed=true;return;}
 if(BP->GetOutermost()->GetMetaData().GetValue(BP,TEXT("ASCraftingLayoutRepair"))!=FString(TEXT("1")))
 {
  FAuthor A(BP);
  // Detach functional widgets before replacing their surrounding layout. Their MVVM bindings survive.
  const auto Keep=[&](FName Name)->UWidget*{auto* Widget=A.Existing.FindRef(Name);check(Widget);Widget->RemoveFromParent();return Widget;};
  auto* Tabs=Keep(TEXT("MenuTabs"));auto* RecipeList=Keep(TEXT("RecipeList"));auto* MaterialList=Keep(TEXT("MaterialList"));
  auto* Icon=Keep(TEXT("ResultIcon"));auto* Fallback=Keep(TEXT("ResultFallback"));auto* Empty=Keep(TEXT("EmptyRecipesText"));
  auto* Craft=CastChecked<UButton>(Keep(TEXT("CraftButton")));auto* Close=Keep(TEXT("CloseButton"));
  TMap<FName,UWidget*> Texts;
  for(const auto Name:{TEXT("SelectedNameText"),TEXT("SelectedCategoryText"),TEXT("WeaponStatsText"),TEXT("Details"),TEXT("OwnedResultText"),TEXT("AvailabilityText"),TEXT("Status")}) Texts.Add(Name,Keep(Name));
  auto* Body=A.Window(1040,760);Body->AddChild(Tabs);
  Body->AddChildToVerticalBox(A.Text(TEXT("Title"),TEXT("아이템 제작"),24))->SetPadding(FMargin(0,20,0,24));
  auto* Columns=A.Node<UHorizontalBox>(TEXT("CraftingColumns"));Columns->ClearChildren();Body->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
  auto* RecipeWidth=A.Node<USizeBox>(TEXT("RecipeColumnWidth"));RecipeWidth->SetWidthOverride(228);
  Columns->AddChildToHorizontalBox(RecipeWidth)->SetPadding(FMargin(0,0,24,0));
  auto* Recipes=A.Node<UVerticalBox>(TEXT("RecipeColumn"));Recipes->ClearChildren();RecipeWidth->SetContent(Recipes);
  Recipes->AddChildToVerticalBox(A.Text(TEXT("RecipeHeading"),TEXT("제작 목록"),12,ASMenuStyle::Accent))->SetPadding(FMargin(0,0,0,12));
  auto* RecipeScroll=A.Node<UScrollBox>(TEXT("RecipeScroll"));RecipeScroll->ClearChildren();Recipes->AddChildToVerticalBox(RecipeScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
  CastChecked<UScrollBoxSlot>(RecipeScroll->AddChild(RecipeList))->SetHorizontalAlignment(HAlign_Fill);Recipes->AddChild(Empty);
  auto* DetailScroll=A.Node<UScrollBox>(TEXT("DetailScroll"));DetailScroll->ClearChildren();Columns->AddChildToHorizontalBox(DetailScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
  auto* Detail=A.Node<UVerticalBox>(TEXT("DetailColumn"));Detail->ClearChildren();DetailScroll->AddChild(Detail);
  const auto AddText=[&](UVerticalBox* Parent,FName Name,FMargin Padding){Parent->AddChildToVerticalBox(Texts.FindChecked(Name))->SetPadding(Padding);};
  AddText(Detail,TEXT("SelectedNameText"),FMargin(0,0,0,6));AddText(Detail,TEXT("SelectedCategoryText"),FMargin(0,0,0,18));
  auto* PreviewSize=A.Node<USizeBox>(TEXT("ResultPreviewSize"));PreviewSize->SetHeightOverride(200);Detail->AddChildToVerticalBox(PreviewSize)->SetPadding(FMargin(0,0,0,22));
  auto* Preview=A.Border(TEXT("ResultPreviewFrame"),ASMenuStyle::Surface,FMargin(18));PreviewSize->SetContent(Preview);
  auto* Layers=A.Node<UOverlay>(TEXT("ResultPreviewLayers"));Layers->ClearChildren();Preview->SetContent(Layers);
  auto* Scale=A.Node<UScaleBox>(TEXT("ResultIconScale"));Scale->SetStretch(EStretch::ScaleToFit);Scale->SetStretchDirection(EStretchDirection::Both);Scale->SetContent(Icon);
  auto* IconSlot=Layers->AddChildToOverlay(Scale);IconSlot->SetHorizontalAlignment(HAlign_Fill);IconSlot->SetVerticalAlignment(VAlign_Fill);
  auto* FallbackSlot=Layers->AddChildToOverlay(Fallback);FallbackSlot->SetHorizontalAlignment(HAlign_Center);FallbackSlot->SetVerticalAlignment(VAlign_Center);
  AddText(Detail,TEXT("WeaponStatsText"),FMargin(0,0,0,18));AddText(Detail,TEXT("Details"),FMargin(0,0,0,18));AddText(Detail,TEXT("OwnedResultText"),FMargin(0));
  auto* MaterialsWidth=A.Node<USizeBox>(TEXT("MaterialColumnWidth"));MaterialsWidth->SetWidthOverride(240);Columns->AddChildToHorizontalBox(MaterialsWidth)->SetPadding(FMargin(24,0,0,0));
  auto* MaterialFrame=A.Border(TEXT("MaterialColumnFrame"),ASMenuStyle::Surface,FMargin(16));MaterialsWidth->SetContent(MaterialFrame);
  auto* Materials=A.Node<UVerticalBox>(TEXT("MaterialColumn"));Materials->ClearChildren();MaterialFrame->SetContent(Materials);
  Materials->AddChildToVerticalBox(A.Text(TEXT("MaterialHeading"),TEXT("필요 재료"),12,ASMenuStyle::Accent))->SetPadding(FMargin(0,0,0,12));
  auto* MaterialScroll=A.Node<UScrollBox>(TEXT("MaterialScroll"));MaterialScroll->ClearChildren();Materials->AddChildToVerticalBox(MaterialScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
  CastChecked<UScrollBoxSlot>(MaterialScroll->AddChild(MaterialList))->SetHorizontalAlignment(HAlign_Fill);AddText(Materials,TEXT("AvailabilityText"),FMargin(0,16,0,0));
  auto* Footer=A.Node<UHorizontalBox>(TEXT("CraftingFooter"));Footer->ClearChildren();Body->AddChildToVerticalBox(Footer)->SetPadding(FMargin(0,24,0,0));
  Footer->AddChildToHorizontalBox(Texts.FindChecked(TEXT("Status")))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
  auto* ButtonSize=A.Node<USizeBox>(TEXT("CraftButtonSize"));ButtonSize->SetWidthOverride(200);ButtonSize->SetHeightOverride(44);ButtonSize->SetContent(Craft);Footer->AddChild(ButtonSize);ASMenuStyle::StyleButton(Craft,true);
  Close->SetVisibility(ESlateVisibility::Collapsed);Body->AddChild(Close);
  BP->GetOutermost()->GetMetaData().SetValue(BP,TEXT("ASCraftingLayoutRepair"),TEXT("1"));Save(BP);
 }
 for(const auto Name:{TEXT("WBP_CraftingRecipeEntry"),TEXT("WBP_CraftingMaterialEntry")})
 {
  auto* Entry=LoadObject<UWidgetBlueprint>(nullptr,*(Items+Name));if(!Entry){bFailed=true;continue;}
  if(Entry->GetOutermost()->GetMetaData().GetValue(Entry,TEXT("ASCraftingLayoutRepair"))==FString(TEXT("1")))continue;
  FAuthor A(Entry);
  if(auto* Button=Cast<UButton>(A.Existing.FindRef(TEXT("SelectButton"))))
   if(auto* Content=Cast<UButtonSlot>(Button->GetContent()?Button->GetContent()->Slot:nullptr))
   {Content->SetPadding(FMargin(0));Content->SetHorizontalAlignment(HAlign_Fill);Content->SetVerticalAlignment(VAlign_Fill);}
  if(auto* Category=A.Existing.FindRef(TEXT("CategoryText")))if(auto* Slot=Cast<UVerticalBoxSlot>(Category->Slot))Slot->SetPadding(FMargin(0,14,0,8));
  if(auto* Frame=A.Existing.FindRef(TEXT("SelectionFrame")))
  {
   UWidget* RowWidget=Frame->GetParent();if(!RowWidget || !RowWidget->IsA<UButton>())RowWidget=Frame;
   if(RowWidget)if(auto* Slot=Cast<UVerticalBoxSlot>(RowWidget->Slot))Slot->SetPadding(FMargin(0,0,0,6));
  }
  if(auto* Icon=A.Existing.FindRef(TEXT("ItemIcon")))if(auto* Size=Cast<USizeBox>(Icon->GetParent()))
   if(auto* Slot=Cast<UHorizontalBoxSlot>(Size->Slot))Slot->SetPadding(FMargin(0,0,10,0));
  if(auto* Secondary=A.Existing.FindRef(TEXT("SecondaryText")))if(auto* Slot=Cast<UVerticalBoxSlot>(Secondary->Slot))Slot->SetPadding(FMargin(0,4,0,0));
  Entry->GetOutermost()->GetMetaData().SetValue(Entry,TEXT("ASCraftingLayoutRepair"),TEXT("1"));Save(Entry);
 }
}

void ExistingEntryTemplates()
{
 if(auto* BP=Asset(Items+TEXT("WBP_InventorySlot"),UASInventorySlotWidget::StaticClass()))
 {
  FAuthor A(BP);
  if(auto* Frame=Cast<UBorder>(A.Existing.FindRef(TEXT("SlotBorder")))) Frame->SetBrushColor(ASMenuStyle::Surface);
  for(const auto Name:{TEXT("KeyText"),TEXT("ItemNameText"),TEXT("QuantityText"),TEXT("EquippedText")})
   if(auto* Text=Cast<UTextBlock>(A.Existing.FindRef(Name)))
    ASMenuStyle::StyleText(Text,FString(Name)==TEXT("KeyText")?10:FString(Name)==TEXT("ItemNameText")?11:12,ASMenuStyle::Text);
  Save(BP);
 }
 for(const auto Name:{TEXT("WBP_CraftingRecipeEntry"),TEXT("WBP_CraftingMaterialEntry")})
 {
  if(auto* BP=Asset(Items+Name,UASCraftingEntryWidget::StaticClass()))
  {
   FAuthor A(BP);
   auto* NameText=A.Text(TEXT("NameText"),TEXT("아이템 이름"),15);
   auto* Secondary=A.Text(TEXT("SecondaryText"),TEXT("보유 수량"),13,ASMenuStyle::Muted);
   auto* Category=A.Text(TEXT("CategoryText"),TEXT(""),11,ASMenuStyle::Muted);
   auto* Icon=Cast<UImage>(A.Existing.FindRef(TEXT("ItemIcon")));if(Icon)Icon->RemoveFromParent();
   auto* Select=Cast<UButton>(A.Existing.FindRef(TEXT("SelectButton")));if(Select)Select->RemoveFromParent();
   auto* Root=A.Node<UVerticalBox>(TEXT("DesignerEntryRoot"));Root->ClearChildren();BP->WidgetTree->RootWidget=Root;
   Root->AddChild(Category);auto* Frame=A.Border(TEXT("SelectionFrame"),ASMenuStyle::Surface,FMargin(12));
   if(Select){Root->AddChild(Select);Select->SetContent(Frame);ASMenuStyle::StyleButton(Select);auto Style=Select->GetStyle();Style.SetNormalPadding(FMargin(0));Style.SetPressedPadding(FMargin(0));Select->SetStyle(Style);}
   else Root->AddChild(Frame);
   auto* Row=A.Node<UHorizontalBox>();Frame->SetContent(Row);
   if(Icon){auto* Size=A.Node<USizeBox>();Size->SetWidthOverride(28);Size->SetHeightOverride(28);Size->SetContent(Icon);Row->AddChild(Size);}
   auto* Texts=A.Node<UVerticalBox>();Row->AddChildToHorizontalBox(Texts)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));Texts->AddChild(NameText);Texts->AddChild(Secondary);
   if(auto* Fallback=Cast<UTextBlock>(A.Existing.FindRef(TEXT("IconFallback")))){Fallback->RemoveFromParent();Root->AddChild(Fallback);}
   Save(BP);
  }
 }
 if(auto* BP=Asset(Items+TEXT("WBP_Loot"),UASLootWidget::StaticClass()))
 {
  FAuthor A(BP);
  if(auto* Dim=A.Existing.FindRef(TEXT("DimBackground")))Dim->SetVisibility(ESlateVisibility::Collapsed);
  if(auto* Grid=Cast<UUniformGridPanel>(A.Existing.FindRef(TEXT("ItemList"))))
   if(auto* Scroll=Cast<UScrollBox>(Grid->GetParent()))
   {
    const auto Padding=CastChecked<UScrollBoxSlot>(Grid->Slot)->GetPadding();Grid->RemoveFromParent();Grid->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
    auto* Wrap=BP->WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass(),TEXT("ItemList"));Wrap->bIsVariable=true;Wrap->SetInnerSlotPadding(FVector2D(6));Wrap->SetWrapSize(306);
    auto* Width=A.Node<USizeBox>();Width->SetWidthOverride(306);Width->SetContent(Wrap);
    auto* Slot=CastChecked<UScrollBoxSlot>(Scroll->AddChild(Width));Slot->SetPadding(Padding);Slot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));Slot->SetVerticalAlignment(VAlign_Top);
   }
  Save(BP);
 }
 if(auto* BP=Asset(Items+TEXT("WBP_LootEntry"),UASLootEntryWidget::StaticClass()))
 {
  FAuthor A(BP);
  if(auto* Size=Cast<USizeBox>(A.Existing.FindRef(TEXT("EntrySize")))){Size->SetMinAspectRatio(1);Size->SetMaxAspectRatio(1);}
  if(auto* Icon=Cast<UImage>(A.Existing.FindRef(TEXT("ItemIcon"))))
   if(auto* Overlay=Cast<UOverlay>(Icon->GetParent()))
   {
    const int32 Index=Overlay->GetChildIndex(Icon);Icon->RemoveFromParent();auto* Scale=A.Node<UScaleBox>();Scale->SetStretch(EStretch::ScaleToFit);Scale->SetContent(Icon);Overlay->InsertChildAt(Index,Scale);
   }
  Save(BP);
 }
}

void RepairInitialAuthoringFonts()
{
 TArray<FString> Paths{
 Modules+TEXT("WBP_ModuleInventoryEntry"),Modules+TEXT("WBP_ModuleLoadoutEntry"),
 Modules+TEXT("WBP_ModuleLoadout"),Modules+TEXT("WBP_ModuleMenu"),
 Quests+TEXT("WBP_QuestEntry"),Quests+TEXT("WBP_QuestInventory"),Quests+TEXT("WBP_QuestDialogue"),
 Items+TEXT("WBP_PlayerMenuTabs"),Items+TEXT("WBP_InventoryPanel"),Items+TEXT("WBP_Crafting")};
 auto* Font=LoadObject<UFont>(nullptr,TEXT("/Engine/EngineFonts/Roboto.Roboto"));
 for(const auto& Path:Paths)
 {
  auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*Path);if(!BP)continue;
  if(BP->GetOutermost()->GetMetaData().GetValue(BP,TEXT("ASDesignerFontMigration"))==FString(TEXT("1")))continue;
  BP->WidgetTree->ForEachWidget([&](UWidget* Widget)
  {
   if(auto* Text=Cast<UTextBlock>(Widget)){auto Info=Text->GetFont();Info.FontObject=Font;Info.CompositeFont.Reset();Text->SetFont(Info);}
   if(auto* Scale=Cast<UScaleBox>(Widget);Scale && Scale->GetParent() && Scale->GetParent()->GetFName()==TEXT("Backdrop"))
    if(auto* Slot=Scale->GetContent()?Cast<UScaleBoxSlot>(Scale->GetContent()->Slot):nullptr){Slot->SetHorizontalAlignment(HAlign_Center);Slot->SetVerticalAlignment(VAlign_Center);}
  });
  BP->GetOutermost()->GetMetaData().SetValue(BP,TEXT("ASDesignerFontMigration"),TEXT("1"));Save(BP);
 }
}

void RepairInitialAuthoringLayout()
{
 for(const auto Name:{TEXT("WBP_ModuleInventoryEntry"),TEXT("WBP_ModuleLoadoutEntry")})
 {
  auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+Name));if(!BP)continue;
  if(BP->GetOutermost()->GetMetaData().GetValue(BP,TEXT("ASDesignerFillMigration"))==FString(TEXT("1")))continue;
  BP->WidgetTree->ForEachWidget([](UWidget* Widget)
  {
   if(auto* Slot=Cast<UOverlaySlot>(Widget->Slot))
   {
    Slot->SetHorizontalAlignment(HAlign_Fill);Slot->SetVerticalAlignment(VAlign_Fill);
    if(Widget->GetFName()==TEXT("CategoryLabel")){Slot->SetHorizontalAlignment(HAlign_Center);Slot->SetVerticalAlignment(VAlign_Center);}
   }
  });
  if(FString(Name)==TEXT("WBP_ModuleLoadoutEntry"))
  {
   auto* OldRoot=BP->WidgetTree->RootWidget.Get();auto* Spacing=BP->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),TEXT("EntrySpacing"));
   Spacing->SetBrushColor(FLinearColor::Transparent);Spacing->SetPadding(FMargin(0,0,0,10));Spacing->SetContent(OldRoot);BP->WidgetTree->RootWidget=Spacing;
  }
  BP->GetOutermost()->GetMetaData().SetValue(BP,TEXT("ASDesignerFillMigration"),TEXT("1"));Save(BP);
 }
 if(auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Items+TEXT("WBP_InventoryPanel"))))
 {
  if(BP->GetOutermost()->GetMetaData().GetValue(BP,TEXT("ASDesignerGridAlignment"))==FString(TEXT("1")))return;
  for(const auto Name:{TEXT("SlotsPanel"),TEXT("QuickSlotsPanel")})
   if(auto* Widget=BP->WidgetTree->FindWidget(Name))
   {
    if(auto* ScrollSlot=Cast<UScrollBoxSlot>(Widget->Slot))ScrollSlot->SetHorizontalAlignment(HAlign_Left);
    if(auto* BoxSlot=Cast<UVerticalBoxSlot>(Widget->Slot))BoxSlot->SetHorizontalAlignment(HAlign_Left);
   }
  BP->GetOutermost()->GetMetaData().SetValue(BP,TEXT("ASDesignerGridAlignment"),TEXT("1"));Save(BP);
 }
}

void ConsolidateModuleWidgets()
{
 auto* Common=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+TEXT("WBP_ModuleLoadout")));
 auto* Menu=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+TEXT("WBP_ModuleMenu")));
 if(!Common || !Menu){bFailed=true;return;}
 if(Common->GetOutermost()->GetMetaData().GetValue(Common,TEXT("ASModuleWBPReduction"))!=FString(TEXT("1")))
 {
  auto* OldPanel=Common->WidgetTree->FindWidget(TEXT("SlotsPanel"));
  if(!Cast<UStackBox>(OldPanel))
  {
   check(OldPanel && OldPanel->GetParent());auto* Parent=OldPanel->GetParent();const int32 Index=Parent->GetChildIndex(OldPanel);
   const FName OldName=OldPanel->GetFName();OldPanel->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
   auto* Stack=Common->WidgetTree->ConstructWidget<UStackBox>(UStackBox::StaticClass(),OldName);Stack->bIsVariable=true;Stack->SetOrientation(Orient_Horizontal);
   Parent->ReplaceChildAt(Index,Stack);OldPanel->Slot=nullptr;
  }
  Common->GetOutermost()->GetMetaData().SetValue(Common,TEXT("ASModuleWBPReduction"),TEXT("1"));Save(Common);
 }
 if(Menu->GetOutermost()->GetMetaData().GetValue(Menu,TEXT("ASModuleWBPReduction"))!=FString(TEXT("1")))
 {
  if(auto* Old=Cast<UASModuleLoadoutWidget>(Menu->WidgetTree->FindWidget(TEXT("LoadoutWidget"))))
  {
   if(Old->GetClass()!=Common->GeneratedClass)
   {
    auto* Parent=Old->GetParent();check(Parent);const int32 Index=Parent->GetChildIndex(Old);
    Old->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
    auto* Unified=Menu->WidgetTree->ConstructWidget<UASModuleLoadoutWidget>(Common->GeneratedClass.Get(),TEXT("LoadoutWidget"));Unified->bIsVariable=true;Unified->SetLayoutOrientation(Orient_Vertical);
    Parent->ReplaceChildAt(Index,Unified);Old->Slot=nullptr;
   }
   else Old->SetLayoutOrientation(Orient_Vertical);
  }
  if(auto* Old=Cast<UASModuleEntryWidget>(Menu->WidgetTree->FindWidget(TEXT("SelectedDetails"))))
  {
   auto* DetailBP=Cast<UWidgetBlueprint>(Old->GetClass()->ClassGeneratedBy);check(DetailBP);
   auto* CopiedTree=DuplicateObject<UWidgetTree>(DetailBP->WidgetTree,Menu,MakeUniqueObjectName(Menu,UWidgetTree::StaticClass(),TEXT("CopiedDetails")));
   TArray<UWidget*> Widgets;CopiedTree->GetAllWidgets(Widgets);auto* NewRoot=CopiedTree->RootWidget.Get();CopiedTree->RootWidget=nullptr;
   TMap<FName,FName> Names;
   for(auto* Widget:Widgets)
   {
    const FName OldName=Widget->GetFName();const FName NewName=MakeUniqueObjectName(Menu->WidgetTree,Widget->GetClass(),*FString::Printf(TEXT("Detail_%s"),*OldName.ToString()));
    Widget->Rename(*NewName.ToString(),Menu->WidgetTree,REN_DontCreateRedirectors|REN_NonTransactional);Names.Add(OldName,NewName);
   }
   auto* Parent=Old->GetParent();check(Parent);Parent->ReplaceChildAt(Parent->GetChildIndex(Old),NewRoot);Old->Slot=nullptr;
   FBindings Details(Menu,UASModuleEntryViewModel::StaticClass(),TEXT("SelectedModuleVM"));
   UMVVMBlueprintView* OldView=nullptr;
   for(const auto& Ext:DetailBP->GetExtensions())if(auto* ViewExt=Cast<UMVVMWidgetBlueprintExtension_View>(Ext))OldView=ViewExt->GetBlueprintView();
   check(OldView);
   for(const auto& Binding:OldView->GetBindings())
   {
    auto Copy=Binding;Copy.BindingId=FGuid::NewGuid();Copy.SourcePath.SetViewModelId(Details.ModelId);
    const auto* NewName=Names.Find(Binding.DestinationPath.GetWidgetName());check(NewName);
    Copy.DestinationPath.SetWidgetName(*NewName);Details.View->AddDefaultBinding()=MoveTemp(Copy);
   }
  }
  Menu->GetOutermost()->GetMetaData().SetValue(Menu,TEXT("ASModuleWBPReduction"),TEXT("1"));Save(Menu);
 }
 if(bFailed)return;
 auto& Registry=FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
 Registry.SearchAllAssets(true);
 TArray<FString> ModifiedFiles;
 for(auto* BP:{Common,Menu})ModifiedFiles.Add(FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension()));
 Registry.ScanModifiedAssetFiles(ModifiedFiles);
 auto* Assets=GEditor->GetEditorSubsystem<UEditorAssetSubsystem>();check(Assets);
 for(const auto Name:{TEXT("WBP_ModuleDetails"),TEXT("WBP_ModuleLoadoutSidebar")})
 {
  const FString Path=Modules+Name;if(!FPackageName::DoesPackageExist(Path))continue;
  TArray<FName> Referencers;Registry.GetReferencers(*Path,Referencers);
  Referencers.Remove(*Path);
  if(!Referencers.IsEmpty())
  {
   for(auto Ref:Referencers)UE_LOG(LogTemp,Error,TEXT("Cannot retire %s; still referenced by %s"),*Path,*Ref.ToString());
   bFailed=true;continue;
  }
  auto* Retired=LoadObject<UWidgetBlueprint>(nullptr,*Path);
  if(!Retired || !Assets->DeleteLoadedAsset(Retired)){bFailed=true;continue;}
  UE_LOG(LogTemp,Display,TEXT("Retired module WBP: %s"),*Path);
 }
}

void AuthorModuleArtwork()
{
 const TCHAR* ArtVersion=TEXT("ModuleArtwork1");
 for(const auto Name:{TEXT("WBP_ModuleInventoryEntry"),TEXT("WBP_ModuleLoadoutEntry")})
 {
  auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+Name));if(!BP){bFailed=true;continue;}
  if(BP->GetOutermost()->GetMetaData().GetValue(BP,ArtVersion)==FString(TEXT("1")))continue;
  FAuthor A(BP);FBindings B(BP,UASModuleEntryViewModel::StaticClass(),TEXT("ModuleEntryVM"));
  while(B.View->GetNumBindings())B.View->RemoveBinding(&B.View->GetBindings()[0]);
  auto* Size=A.Node<USizeBox>(TEXT("EntrySize"));Size->SetWidthOverride(96);Size->SetHeightOverride(96);BP->WidgetTree->RootWidget=Size;
  auto* Layers=A.Node<UOverlay>();Size->SetContent(Layers);
  auto* Frame=A.Border(TEXT("EntryBackground"),ASMenuStyle::Surface,FMargin(3));Layers->AddChild(Frame);
  auto* Button=A.Button(TEXT("SelectButton"),TEXT(""));Frame->SetContent(Button);
  auto ButtonStyle=Button->GetStyle();ButtonStyle.SetNormalPadding(FMargin(0));ButtonStyle.SetPressedPadding(FMargin(0));Button->SetStyle(ButtonStyle);
  B.Bind(TEXT("Presentation.bCanSelect"),Button,TEXT("bIsEnabled"));
  auto* Art=A.Node<UOverlay>();Button->SetContent(Art);
  auto* Scale=A.Node<UScaleBox>();Scale->SetStretch(EStretch::ScaleToFit);Art->AddChild(Scale);
  auto* Icon=A.Node<UImage>(TEXT("ModuleIcon"));Scale->SetContent(Icon);
  B.Bind(TEXT("Presentation.IconBrush"),Icon,TEXT("Brush"));B.Bind(TEXT("Presentation.IconVisibility"),Icon,TEXT("Visibility"));
  auto* Empty=A.Node<UOverlay>(TEXT("EmptySocket"));Art->AddChild(Empty);B.Bind(TEXT("Presentation.FallbackVisibility"),Empty,TEXT("Visibility"));
  for(int32 Axis=0;Axis<2;++Axis)
  {
   auto* LineSize=A.Node<USizeBox>();LineSize->SetWidthOverride(Axis?2:18);LineSize->SetHeightOverride(Axis?18:2);
   LineSize->SetContent(A.Border(NAME_None,FLinearColor(.16f,.20f,.18f),FMargin(0)));
   auto* Slot=Empty->AddChildToOverlay(LineSize);Slot->SetHorizontalAlignment(HAlign_Center);Slot->SetVerticalAlignment(VAlign_Center);
  }
  auto* Selected=A.Border(TEXT("SelectionOutline"),FLinearColor::Transparent,FMargin(0));Layers->AddChild(Selected);
  auto* Edges=A.Node<UCanvasPanel>();Selected->SetContent(Edges);
  for(int32 Index=0;Index<4;++Index)
  {
   auto* Edge=A.Border(NAME_None,ASMenuStyle::Accent,FMargin(0));auto* Slot=Edges->AddChildToCanvas(Edge);
   if(Index<2){Slot->SetAnchors(FAnchors(0,Index,1,Index));Slot->SetOffsets(FMargin(0,Index?-2:0,0,2));}
   else{Slot->SetAnchors(FAnchors(Index-2,0,Index-2,1));Slot->SetOffsets(FMargin(Index==3?-2:0,0,2,0));}
  }
  B.Bind(TEXT("Presentation.SelectionVisibility"),Selected,TEXT("Visibility"));
  auto* EquippedSize=A.Node<USizeBox>();EquippedSize->SetWidthOverride(8);EquippedSize->SetHeightOverride(8);
  auto* Equipped=A.Border(TEXT("EquippedMarker"),ASMenuStyle::Accent,FMargin(0));EquippedSize->SetContent(Equipped);
  auto* BadgeSlot=Layers->AddChildToOverlay(EquippedSize);BadgeSlot->SetHorizontalAlignment(HAlign_Right);BadgeSlot->SetVerticalAlignment(VAlign_Top);BadgeSlot->SetPadding(FMargin(7));
  B.Bind(TEXT("Presentation.EquippedVisibility"),Equipped,TEXT("Visibility"));
  for(auto* Panel:{Layers,Art})for(auto* Child:Panel->GetAllChildren())if(auto* Slot=Cast<UOverlaySlot>(Child->Slot))
   if(Child!=EquippedSize){Slot->SetHorizontalAlignment(HAlign_Fill);Slot->SetVerticalAlignment(VAlign_Fill);}
  BP->GetOutermost()->GetMetaData().SetValue(BP,ArtVersion,TEXT("1"));Save(BP);
 }
 // Keep existing menu layout and move all explanatory text to its existing lower detail area.
 if(auto* Menu=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+TEXT("WBP_ModuleMenu"))))
 {
  if(Menu->GetOutermost()->GetMetaData().GetValue(Menu,TEXT("ModuleArtworkDetails2"))!=FString(TEXT("1")))
  {
   FAuthor A(Menu);FBindings B(Menu,UASModuleEntryViewModel::StaticClass(),TEXT("SelectedModuleVM"));
   auto* Frame=Cast<UBorder>(Menu->WidgetTree->FindWidget(TEXT("SelectedDetailsContent")));
   if(!Frame)Frame=Cast<UBorder>(Menu->WidgetTree->FindWidget(TEXT("Detail_EntryBackground")));
   // Older consolidated detail widgets have unique suffixed names. Resolve their existing MVVM targets.
   if(!Frame)for(const auto& Binding:B.View->GetBindings())
   {
    if(Binding.SourcePath.GetViewModelId()!=B.ModelId)continue;
    UWidget* Target=Menu->WidgetTree->FindWidget(Binding.DestinationPath.GetWidgetName());
    if(!Cast<UTextBlock>(Target))continue;
    for(UWidget* Parent=Target->GetParent();Parent;Parent=Parent->GetParent())
     if(auto* Border=Cast<UBorder>(Parent)){Frame=Border;break;}
    if(Frame)break;
   }
   if(Frame)
   {
    TArray<FGuid> Remove;
    for(const auto& Binding:B.View->GetBindings())if(Binding.SourcePath.GetViewModelId()==B.ModelId)Remove.Add(Binding.BindingId);
    for(const auto& Id:Remove)B.View->RemoveBinding(B.View->GetBinding(Id));
    auto* Body=A.Node<UHorizontalBox>();Frame->SetContent(Body);
    auto* PreviewSize=A.Node<USizeBox>();PreviewSize->SetWidthOverride(116);PreviewSize->SetHeightOverride(116);
    Body->AddChildToHorizontalBox(PreviewSize)->SetPadding(FMargin(0,0,20,0));
    auto* Scale=A.Node<UScaleBox>();Scale->SetStretch(EStretch::ScaleToFit);PreviewSize->SetContent(Scale);
    auto* Icon=A.Node<UImage>(TEXT("Detail_Icon"));Scale->SetContent(Icon);B.Bind(TEXT("Presentation.IconBrush"),Icon,TEXT("Brush"));
    B.Bind(TEXT("Presentation.IconVisibility"),Icon,TEXT("Visibility"));
    auto* Scroll=A.Node<UScrollBox>();Body->AddChildToHorizontalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    auto* Rows=A.Node<UVerticalBox>();Scroll->AddChild(Rows);
    for(const auto& Field:{TEXT("Category"),TEXT("Name"),TEXT("Description"),TEXT("Effects")})
    {
     const bool bTitle=FString(Field)==TEXT("Name");
     auto* Text=A.Text(*FString::Printf(TEXT("Detail_%sText"),Field),TEXT(""),bTitle?22:14,bTitle?ASMenuStyle::Text:ASMenuStyle::Muted);
     Rows->AddChildToVerticalBox(Text)->SetPadding(FMargin(0,0,0,8));B.Bind(*FString::Printf(TEXT("Presentation.%s"),Field),Text);
    }
   }
   else {bFailed=true;UE_LOG(LogTemp,Error,TEXT("Module menu detail area was not found"));return;}
   Menu->GetOutermost()->GetMetaData().SetValue(Menu,TEXT("ModuleArtworkDetails2"),TEXT("1"));Save(Menu);
  }
  if(Menu->GetOutermost()->GetMetaData().GetValue(Menu,TEXT("ModuleArtworkLayout2"))!=FString(TEXT("1")))
  {
   if(auto* Count=Cast<UTextBlock>(Menu->WidgetTree->FindWidget(TEXT("OwnedCount"))))
   {Count->SetAutoWrapText(false);Count->SetMinDesiredWidth(60);Count->SetJustification(ETextJustify::Right);}
   if(auto* Loadout=Menu->WidgetTree->FindWidget(TEXT("LoadoutWidget"));Loadout && Loadout->GetParent())
    if(auto* Slot=Cast<UHorizontalBoxSlot>(Loadout->GetParent()->Slot))
    {
     FSlateChildSize Size(ESlateSizeRule::Fill);Size.Value=.22f;Slot->SetSize(Size);
     if(auto* Columns=Cast<UHorizontalBox>(Loadout->GetParent()->GetParent()))
      for(auto* Column:Columns->GetAllChildren())if(Column!=Loadout->GetParent())
       if(auto* OtherSlot=Cast<UHorizontalBoxSlot>(Column->Slot)){Size.Value=.78f;OtherSlot->SetSize(Size);}
    }
   Menu->GetOutermost()->GetMetaData().SetValue(Menu,TEXT("ModuleArtworkLayout2"),TEXT("1"));Save(Menu);
  }
  if(Menu->GetOutermost()->GetMetaData().GetValue(Menu,TEXT("ModuleArtworkLabels3"))!=FString(TEXT("1")))
  {
   if(auto* Button=Cast<UButton>(Menu->WidgetTree->FindWidget(TEXT("UnequipButton"))))
    if(auto* Label=Cast<UTextBlock>(Button->GetContent())){Label->SetText(NSLOCTEXT("Modules","UnequipShort","장착 해제"));Label->SetAutoWrapText(false);}
   Menu->GetOutermost()->GetMetaData().SetValue(Menu,TEXT("ModuleArtworkLabels3"),TEXT("1"));Save(Menu);
  }
  if(Menu->GetOutermost()->GetMetaData().GetValue(Menu,TEXT("ModuleAutoSlotHint1"))!=FString(TEXT("1")))
  {
   if(auto* Hint=Cast<UTextBlock>(Menu->WidgetTree->FindWidget(TEXT("SlotHint"))))
    Hint->SetText(NSLOCTEXT("Modules","AutoSlotHint","빈 슬롯에 먼저 장착됩니다."));
   Menu->GetOutermost()->GetMetaData().SetValue(Menu,TEXT("ModuleAutoSlotHint1"),TEXT("1"));Save(Menu);
  }
  if(Menu->GetOutermost()->GetMetaData().GetValue(Menu,TEXT("ModuleSelectedSlotRules1"))!=FString(TEXT("1")))
  {
   if(auto* Hint=Cast<UTextBlock>(Menu->WidgetTree->FindWidget(TEXT("SlotHint"))))
    Hint->SetText(NSLOCTEXT("Modules","SelectedSlotHint","장착할 슬롯을 먼저 선택하세요."));
   Menu->GetOutermost()->GetMetaData().SetValue(Menu,TEXT("ModuleSelectedSlotRules1"),TEXT("1"));Save(Menu);
  }
 }
 // The same icon slots in the inventory tab have their own lower inspection area.
 if(auto* Loadout=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+TEXT("WBP_ModuleLoadout"))))
 {
  if(Loadout->GetOutermost()->GetMetaData().GetValue(Loadout,ArtVersion)!=FString(TEXT("1")))
  {
   FAuthor A(Loadout);FBindings B(Loadout,UASModuleEntryViewModel::StaticClass(),TEXT("SelectedModuleVM"));
   auto* Root=Cast<UVerticalBox>(Loadout->WidgetTree->RootWidget);
   if(!Root){bFailed=true;return;}
   auto* Details=A.Border(TEXT("DetailsPanel"),ASMenuStyle::Surface,FMargin(18));Root->AddChild(Details);
   auto* Rows=A.Node<UVerticalBox>();Details->SetContent(Rows);
   Rows->AddChildToVerticalBox(A.Text(TEXT("InspectHint"),TEXT("모듈을 클릭하면 아래에 효과가 표시됩니다."),13,ASMenuStyle::Muted))->SetPadding(FMargin(0,0,0,12));
   for(const auto& Field:{TEXT("Name"),TEXT("Description"),TEXT("Effects")})
   {
    auto* Text=A.Text(*FString::Printf(TEXT("Inspect_%sText"),Field),TEXT(""),FString(Field)==TEXT("Name")?20:14);
    Rows->AddChildToVerticalBox(Text)->SetPadding(FMargin(0,0,0,8));B.Bind(*FString::Printf(TEXT("Presentation.%s"),Field),Text);
   }
   Loadout->GetOutermost()->GetMetaData().SetValue(Loadout,ArtVersion,TEXT("1"));Save(Loadout);
  }
 }
}
// Repair only the affected WBP once; subsequent Designer edits remain authoritative.
void RepairModuleMenuLayout()
{
 auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+TEXT("WBP_ModuleMenu")));
 if(!BP){bFailed=true;return;}
 const TCHAR* RepairVersion=TEXT("ModuleStableLayout1");
 if(BP->GetOutermost()->GetMetaData().GetValue(BP,RepairVersion)==FString(TEXT("1")))return;
 auto* Frame=Cast<UBorder>(BP->WidgetTree->FindWidget(TEXT("WindowFrame")));
 auto* WindowSize=Frame?Cast<USizeBox>(Frame->GetParent()):nullptr;
 auto* Equip=Cast<UButton>(BP->WidgetTree->FindWidget(TEXT("EquipButton")));
 auto* EquipLabel=Equip?Cast<UTextBlock>(Equip->GetContent()):nullptr;
 auto* Status=Cast<UTextBlock>(BP->WidgetTree->FindWidget(TEXT("StatusText")));
 auto* Controls=Cast<UTextBlock>(BP->WidgetTree->FindWidget(TEXT("ControlsText")));
 if(!WindowSize || !EquipLabel || !Status || !Controls)
 {bFailed=true;UE_LOG(LogTemp,Error,TEXT("Module menu layout does not match the expected structure"));return;}

 // Scale the authored window dimensions, never the current message's desired size.
 WindowSize->SetWidthOverride(1480);WindowSize->SetHeightOverride(900);
 auto* FrameSlot=CastChecked<USizeBoxSlot>(Frame->Slot);
 FrameSlot->SetHorizontalAlignment(HAlign_Fill);FrameSlot->SetVerticalAlignment(VAlign_Fill);
 const auto ReserveRow=[BP](UWidget* Widget,FName Name,float Height)
 {
  auto* Parent=CastChecked<UVerticalBox>(Widget->GetParent());
  const int32 Index=Parent->GetChildIndex(Widget);
  auto* OldSlot=CastChecked<UVerticalBoxSlot>(Widget->Slot);
  const FMargin Padding=OldSlot->GetPadding();
  Widget->RemoveFromParent();
  auto* Size=BP->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),Name);
  Size->SetHeightOverride(Height);Size->SetContent(Widget);
  Parent->InsertChildAt(Index,Size);
  auto* Slot=CastChecked<UVerticalBoxSlot>(Size->Slot);
  Slot->SetPadding(Padding);Slot->SetHorizontalAlignment(HAlign_Fill);
 };
 // Explicit wrap widths avoid auto-wrap prepass feedback as the selected module changes.
 EquipLabel->SetAutoWrapText(false);EquipLabel->SetWrapTextAt(1000);
 EquipLabel->SetJustification(ETextJustify::Center);
 ReserveRow(Equip,TEXT("EquipActionSize"),64);
 for(auto* Text:{Status,Controls})
 {Text->SetAutoWrapText(false);Text->SetWrapTextAt(1360);}
 ReserveRow(Status,TEXT("StatusMessageSize"),40);
 ReserveRow(Controls,TEXT("ControlsHintSize"),40);
 BP->GetOutermost()->GetMetaData().SetValue(BP,RepairVersion,TEXT("1"));
 Save(BP);
}
void SimplifyModuleFooter()
{
 auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Modules+TEXT("WBP_ModuleMenu")));
 if(!BP){bFailed=true;return;}
 const TCHAR* RepairVersion=TEXT("ModuleSimpleFooter1");
 if(BP->GetOutermost()->GetMetaData().GetValue(BP,RepairVersion)==FString(TEXT("1")))return;
 FBindings Bindings(BP,UASModuleMenuViewModel::StaticClass(),TEXT("ModuleMenuVM"));
 TArray<FGuid> Remove;
 for(const auto& Binding:Bindings.View->GetBindings())
  if(Binding.DestinationPath.GetWidgetName()==TEXT("UnequipButton") || Binding.DestinationPath.GetWidgetName()==TEXT("StatusText"))
   Remove.Add(Binding.BindingId);
 for(const auto& Id:Remove)Bindings.View->RemoveBinding(Bindings.View->GetBinding(Id));
 for(const TCHAR* Name:{TEXT("UnequipButton"),TEXT("StatusMessageSize"),TEXT("StatusText")})
  if(auto* Widget=BP->WidgetTree->FindWidget(Name))Widget->RemoveFromParent();
 BP->GetOutermost()->GetMetaData().SetValue(BP,RepairVersion,TEXT("1"));
 Save(BP);
}
void RepairQuestJournalTabs()
{
 auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Quests+TEXT("WBP_QuestInventory")));
 if(!BP){bFailed=true;return;}
 if(BP->WidgetTree->FindWidget(TEXT("InProgressTabButton")) && BP->WidgetTree->FindWidget(TEXT("CompletedTabButton"))) return;
 auto* Root=Cast<UVerticalBox>(BP->WidgetTree->RootWidget);
 if(!Root){bFailed=true;UE_LOG(LogTemp,Error,TEXT("Quest journal root must be a vertical box."));return;}
 FAuthor A(BP);
 auto* Tabs=A.Node<UHorizontalBox>(TEXT("QuestStatusTabs"));
 const FName ButtonNames[]={TEXT("InProgressTabButton"),TEXT("CompletedTabButton")};
 const FName LabelNames[]={TEXT("InProgressTabText"),TEXT("CompletedTabText")};
 const TCHAR* Labels[]={TEXT("진행 중 (0)"),TEXT("완료 (0)")};
 for(int32 Index=0;Index<2;++Index)
 {
  auto* Button=A.Button(ButtonNames[Index],TEXT(""));
  Button->SetContent(A.Text(LabelNames[Index],Labels[Index],16));
  auto* Slot=Tabs->AddChildToHorizontalBox(Button);
  Slot->SetPadding(FMargin(0,0,12,0));
 }
 Root->InsertChildAt(FMath::Min(1,Root->GetChildrenCount()),Tabs);
 if(auto* Slot=Cast<UVerticalBoxSlot>(Tabs->Slot)) Slot->SetPadding(FMargin(0,12,0,16));
 if(auto* Title=Cast<UTextBlock>(BP->WidgetTree->FindWidget(TEXT("Title")))) Title->SetText(FText::FromString(TEXT("퀘스트  [L]")));
 Save(BP);
}

struct FDeveloperZoneAction
{
 const TCHAR* ButtonName;
 const TCHAR* Label;
};

constexpr FDeveloperZoneAction DeveloperZoneActions[] =
{
 {TEXT("OpenZoneEventPopupButton"), TEXT("DebugZoneEvent  ·  이벤트 실행")},
 {TEXT("StopCurrentZoneEventsButton"), TEXT("DebugZoneEventStop  ·  이벤트 종료")},
 {TEXT("OpenZoneDangerPopupButton"), TEXT("DebugZoneDanger  ·  위험도 설정")},
};

bool AddDeveloperZoneEventSection(UWidgetBlueprint* BP)
{
 UWidgetTree* Tree = BP->WidgetTree;
 if (Tree->FindWidget(TEXT("ZoneEventSection")))
 {
  return false;
 }

 UCanvasPanel* Root = Cast<UCanvasPanel>(Tree->RootWidget);
 UWidgetSwitcher* Pages = Tree->FindWidget<UWidgetSwitcher>(TEXT("DeveloperPages"));
 USizeBox* CommandsPage = Tree->FindWidget<USizeBox>(TEXT("CommandsPage"));
 UWidget* KillBoss = Tree->FindWidget(TEXT("KillBossButton"));
 UVerticalBox* Commands = KillBoss ? Cast<UVerticalBox>(KillBoss->GetParent()) : nullptr;
 UScrollBox* CommandsScroll = Commands ? Cast<UScrollBox>(Commands->GetParent()) : nullptr;

 if (!Root || !Pages || UWidgetTree::FindChildIndex(Root, Pages) == INDEX_NONE
  || !CommandsPage || CommandsPage->GetParent() != Pages || !CommandsScroll
  || CommandsScroll->GetParent() != CommandsPage || !CommandsPage->IsMaxDesiredHeightOverride())
 {
  UE_LOG(LogTemp, Error, TEXT("Developer menu layout has changed. Add the zone event section inside the command scroll box and the popup to the root canvas in Designer."));
  bFailed = true;
  return false;
 }

 FAuthor A(BP);
 UVerticalBox* ZoneEventSection = A.Node<UVerticalBox>(TEXT("ZoneEventSection"));
 Commands->AddChildToVerticalBox(ZoneEventSection);
 CommandsScroll->SetScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll);

 ZoneEventSection->AddChildToVerticalBox(A.Text(TEXT("ZoneEventHeading"), TEXT("구역 이벤트·설정"), 14, ASMenuStyle::Accent))
  ->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 4.0f));
 for (const FDeveloperZoneAction& Action : DeveloperZoneActions)
 {
  ZoneEventSection->AddChildToVerticalBox(A.Button(Action.ButtonName, Action.Label))
   ->SetPadding(FMargin(0.0f, 3.0f));
 }
 UTextBlock* ResultText = A.Text(TEXT("ZoneEventResultText"), TEXT(""), 14, ASMenuStyle::Muted);
 ResultText->SetVisibility(ESlateVisibility::Collapsed);
 ZoneEventSection->AddChildToVerticalBox(ResultText)->SetPadding(FMargin(0.0f, 3.0f));

 // 팝업은 명령 페이지의 스크롤 영역 밖에서 메뉴 전체를 덮는다.
 UBorder* Backdrop = A.Border(TEXT("ZoneEventPopup"), FLinearColor(0.0f, 0.0f, 0.0f, 0.68f), FMargin(20.0f));
 Backdrop->SetVisibility(ESlateVisibility::Collapsed);
 UCanvasPanelSlot* PopupSlot = Root->AddChildToCanvas(Backdrop);
 PopupSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
 PopupSlot->SetOffsets(FMargin(0.0f));
 PopupSlot->SetZOrder(1);

 UScaleBox* Scale = A.Node<UScaleBox>();
 Scale->SetStretch(EStretch::ScaleToFit);
 Scale->SetStretchDirection(EStretchDirection::DownOnly);
 Backdrop->SetContent(Scale);
 USizeBox* PopupSize = A.Node<USizeBox>();
 PopupSize->SetWidthOverride(440.0f);
 Scale->SetContent(PopupSize);
 UScaleBoxSlot* ScaleSlot = CastChecked<UScaleBoxSlot>(PopupSize->Slot);
 ScaleSlot->SetHorizontalAlignment(HAlign_Center);
 ScaleSlot->SetVerticalAlignment(VAlign_Center);

 UBorder* Frame = A.Border(NAME_None, ASMenuStyle::Background, FMargin(20.0f));
 PopupSize->SetContent(Frame);
 UVerticalBox* Body = A.Node<UVerticalBox>();
 Frame->SetContent(Body);
 Body->AddChildToVerticalBox(A.Text(TEXT("ZoneEventPopupTitle"), TEXT("실행할 구역 이벤트 선택"), 20));
 USizeBox* ListSize = A.Node<USizeBox>();
 ListSize->SetMaxDesiredHeight(300.0f);
 Body->AddChildToVerticalBox(ListSize)->SetPadding(FMargin(0.0f, 8.0f));
 UScrollBox* EventList = A.Node<UScrollBox>(TEXT("ZoneEventPopupList"));
 EventList->SetScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll);
 ListSize->SetContent(EventList);
 UTextBlock* StatusText = A.Text(TEXT("ZoneEventPopupStatusText"), TEXT(""), 14, ASMenuStyle::Muted);
 StatusText->SetVisibility(ESlateVisibility::Collapsed);
 Body->AddChildToVerticalBox(StatusText)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
 Body->AddChildToVerticalBox(A.Button(TEXT("ZoneEventPopupCloseButton"), TEXT("닫기")));
 return true;
}

bool UpdateDeveloperZoneButtons(UWidgetBlueprint* BP)
{
 UWidgetTree* Tree = BP->WidgetTree;
 UVerticalBox* ZoneEventSection = Tree->FindWidget<UVerticalBox>(TEXT("ZoneEventSection"));
 UButton* DangerButton = Tree->FindWidget<UButton>(TEXT("OpenZoneDangerPopupButton"));
 if (!ZoneEventSection || !DangerButton || DangerButton->GetParent() != ZoneEventSection)
 {
  UE_LOG(LogTemp, Error, TEXT("Could not find OpenZoneDangerPopupButton in ZoneEventSection."));
  bFailed = true;
  return false;
 }

 const UButton* PlayerCommand = Tree->FindWidget<UButton>(TEXT("FixedExpButton"));
 const UTextBlock* PlayerLabel = PlayerCommand ? Cast<UTextBlock>(PlayerCommand->GetContent()) : nullptr;
 bool bChanged = false;
 const auto UpdateLabel = [PlayerLabel, &bChanged](UButton* Button, UTextBlock* Label, const TCHAR* Text, bool bAutoWrap)
 {
  UButtonSlot* Slot = Button ? Cast<UButtonSlot>(Button->GetContentSlot()) : nullptr;
  if (!Label || !Slot)
  {
   UE_LOG(LogTemp, Error, TEXT("Could not find the developer zone button label or slot for %s."), Text);
   bFailed = true;
   return;
  }

  const FText DesiredText = FText::FromString(Text);
  if (!Label->GetText().EqualTo(DesiredText))
  {
   Label->SetText(DesiredText);
   bChanged = true;
  }
  if (PlayerLabel && Label->GetFont() != PlayerLabel->GetFont())
  {
   Label->SetFont(PlayerLabel->GetFont());
   bChanged = true;
  }
  if (Label->GetAutoWrapText() != bAutoWrap)
  {
   Label->SetAutoWrapText(bAutoWrap);
   bChanged = true;
  }
  // 다른 카테고리 버튼과 같이 내용을 가운데에 둔다.
  if (Slot->GetHorizontalAlignment() != HAlign_Center)
  {
   Slot->SetHorizontalAlignment(HAlign_Center);
   bChanged = true;
  }
 };

 for (const FDeveloperZoneAction& Action : DeveloperZoneActions)
 {
  UButton* Button = Tree->FindWidget<UButton>(Action.ButtonName);
  UpdateLabel(Button, Button ? Cast<UTextBlock>(Button->GetContent()) : nullptr, Action.Label, true);
 }

 FAuthor A(BP);
 int32 Index = ZoneEventSection->GetChildIndex(DangerButton) + 1;
 const auto EnsureToggle = [&A, Tree, ZoneEventSection, &Index, &UpdateLabel, &bChanged](FName ButtonName, FName LabelName, FName StatusName, const TCHAR* Label)
 {
  UButton* Button = Tree->FindWidget<UButton>(ButtonName);
  if (Button && Button->GetParent() == ZoneEventSection)
  {
   Index = FMath::Max(Index, ZoneEventSection->GetChildIndex(Button) + 1);
  }
  else
  {
   UVerticalBoxSlot* PreviousSlot = nullptr;
   if (Button)
   {
    // 기존 스폰 링 행은 위젯과 슬롯 스타일을 유지하며 옮긴다.
    PreviousSlot = Cast<UVerticalBoxSlot>(Button->Slot);
    Button->RemoveFromParent();
   }
   else
   {
    Button = A.Button(ButtonName, nullptr);
    UHorizontalBox* Row = A.Node<UHorizontalBox>();
    Button->SetContent(Row);
    Row->AddChildToHorizontalBox(A.Text(LabelName, Label))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    UTextBlock* StatusText = A.Text(StatusName, TEXT("OFF"), 14, ASMenuStyle::Accent);
    StatusText->SetAutoWrapText(false);
    Row->AddChildToHorizontalBox(StatusText)->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
   }

   UVerticalBoxSlot* Slot = CastChecked<UVerticalBoxSlot>(ZoneEventSection->InsertChildAt(Index++, Button, PreviousSlot));
   if (!PreviousSlot)
   {
    Slot->SetPadding(FMargin(0.0f, 3.0f));
   }
   bChanged = true;
  }

  UpdateLabel(Button, Tree->FindWidget<UTextBlock>(LabelName), Label, false);
 };

 EnsureToggle(TEXT("ShowAllCampsButton"), TEXT("ShowAllCampsLabel"), TEXT("ShowAllCampsStatusText"), TEXT("DebugShowAllCamps  ·  모든 캠프 표시"));
 EnsureToggle(TEXT("ShowAllChestsButton"), TEXT("ShowAllChestsLabel"), TEXT("ShowAllChestsStatusText"), TEXT("DebugShowAllChests  ·  모든 상자 표시"));
 EnsureToggle(TEXT("SpawnRingButton"), TEXT("SpawnRingLabel"), TEXT("SpawnRingStatusText"), TEXT("DebugSpawnRing  ·  밤 스폰 반경 표시"));
 EnsureToggle(TEXT("PingTeleportButton"), TEXT("PingTeleportLabel"), TEXT("PingTeleportStatusText"), TEXT("DebugPingTeleport  ·  핑 찍은 곳으로 이동"));
 return bChanged;
}

void AuthorDeveloperMenu()
{
 const FString Directory = TEXT("/Game/ApocalypseSurvival/Core/UI/Developer/");
 const FString EntryPath = Directory + TEXT("WBP_DeveloperItemEntry");
 if (!FPackageName::DoesPackageExist(EntryPath))
 {
  if (UWidgetBlueprint* BP = Asset(EntryPath, UASDeveloperItemEntryWidget::StaticClass()))
  {
   FAuthor A(BP);
   USizeBox* Row = A.Node<USizeBox>(TEXT("EntryRow"));
   Row->SetMinDesiredHeight(38.0f);
   BP->WidgetTree->RootWidget = Row;
   UButton* Button = A.Button(TEXT("ItemButton"), nullptr);
   Button->SetContent(A.Text(TEXT("ItemNameText"), TEXT("아이템 이름")));
   Row->SetContent(Button);
   Save(BP);
  }
 }

 const FString MenuPath = Directory + TEXT("WBP_DeveloperMenu");
 if (FPackageName::DoesPackageExist(MenuPath))
 {
  UWidgetBlueprint* BP = LoadObject<UWidgetBlueprint>(nullptr, *MenuPath);
  if (!BP || !BP->WidgetTree)
  {
   UE_LOG(LogTemp, Error, TEXT("Could not load developer menu widget tree: %s"), *MenuPath);
   bFailed = true;
   return;
  }
  const bool bAddedZoneEventSection = AddDeveloperZoneEventSection(BP);
  const bool bUpdatedZoneButtons = UpdateDeveloperZoneButtons(BP);
  if (bAddedZoneEventSection || bUpdatedZoneButtons) Save(BP);
  return;
 }
 UWidgetBlueprint* BP = Asset(MenuPath, UASDeveloperMenuWidget::StaticClass());
 if (!BP) return;

 FAuthor A(BP);
 UCanvasPanel* Root = A.Node<UCanvasPanel>(TEXT("DeveloperMenuRoot"));
 BP->WidgetTree->RootWidget = Root;
 UBorder* Center = A.Border(TEXT("CenterContent"), FLinearColor::Transparent, FMargin(20.0f));
 UCanvasPanelSlot* CenterSlot = Root->AddChildToCanvas(Center);
 CenterSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
 CenterSlot->SetOffsets(FMargin(0.0f));
 UScaleBox* Scale = A.Node<UScaleBox>();
 Scale->SetStretch(EStretch::ScaleToFit);
 Scale->SetStretchDirection(EStretchDirection::DownOnly);
 Center->SetContent(Scale);
 USizeBox* Size = A.Node<USizeBox>(TEXT("WindowSize"));
 Size->SetWidthOverride(520.0f);
 Scale->SetContent(Size);
 UScaleBoxSlot* ScaleSlot = CastChecked<UScaleBoxSlot>(Size->Slot);
 ScaleSlot->SetHorizontalAlignment(HAlign_Center);
 ScaleSlot->SetVerticalAlignment(VAlign_Center);
 UBorder* Frame = A.Border(TEXT("WindowFrame"), ASMenuStyle::Background, FMargin(20.0f));
 Size->SetContent(Frame);
 UVerticalBox* Body = A.Node<UVerticalBox>();
 Frame->SetContent(Body);
 Body->AddChildToVerticalBox(A.Text(TEXT("MenuTitle"), TEXT("개발자 모드"), 22))
  ->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
 UWidgetSwitcher* Pages = A.Node<UWidgetSwitcher>(TEXT("DeveloperPages"));
 Body->AddChild(Pages);

 USizeBox* CommandsPage = A.Node<USizeBox>(TEXT("CommandsPage"));
 CommandsPage->SetMaxDesiredHeight(430.0f);
 Pages->AddChild(CommandsPage);
 UScrollBox* CommandsScroll = A.Node<UScrollBox>();
 CommandsPage->SetContent(CommandsScroll);
 UVerticalBox* Commands = A.Node<UVerticalBox>();
 CommandsScroll->AddChild(Commands);
 auto AddHeading = [&A, Commands](FName Name, const TCHAR* Text)
 {
  Commands->AddChildToVerticalBox(A.Text(Name, Text, 14, ASMenuStyle::Accent))
   ->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 4.0f));
 };
 auto AddCommand = [&A, Commands](FName Name, const TCHAR* Text)
 {
  UButton* Button = A.Button(Name, Text);
  Commands->AddChildToVerticalBox(Button)->SetPadding(FMargin(0.0f, 3.0f));
  return Button;
 };
 AddHeading(TEXT("PlayerHeading"), TEXT("플레이어 · 캐릭터"));
 UButton* GodButton = AddCommand(TEXT("GodButton"), nullptr);
 UHorizontalBox* GodRow = A.Node<UHorizontalBox>();
 GodButton->SetContent(GodRow);
 GodRow->AddChildToHorizontalBox(A.Text(TEXT("GodLabel"), TEXT("DebugGod  ·  피해 무적")))
  ->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
 GodRow->AddChildToHorizontalBox(A.Text(TEXT("GodStatusText"), TEXT("OFF"), 14, ASMenuStyle::Accent))
  ->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
 AddCommand(TEXT("FixedExpButton"), TEXT("DebugAddExp 1000  ·  경험치 1,000 지급"));
 AddCommand(TEXT("CustomExpButton"), TEXT("DebugAddExp  ·  경험치 직접 입력"));
 AddCommand(TEXT("KillSelfButton"), TEXT("DebugKillSelf  ·  자신의 체력을 0으로"));
 AddHeading(TEXT("ItemHeading"), TEXT("아이템"));
 AddCommand(TEXT("GiveWeaponButton"), TEXT("DebugGiveWeapon  ·  무기 지급"));
 AddCommand(TEXT("GiveItemButton"), TEXT("DebugGiveItem  ·  아이템 지급"));
 AddHeading(TEXT("ProgressHeading"), TEXT("게임 진행"));
 AddCommand(TEXT("SkipPhaseButton"), TEXT("DebugSkipPhase  ·  다음 단계로"));
 AddCommand(TEXT("KillBossButton"), TEXT("DebugKillBoss  ·  활성 보스 처치"));

 UVerticalBox* Picker = A.Node<UVerticalBox>(TEXT("ItemPickerPage"));
 Pages->AddChild(Picker);
 Picker->AddChildToVerticalBox(A.Text(TEXT("ItemPickerTitle"), TEXT("지급할 아이템 선택"), 16))
  ->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
 USizeBox* ListSize = A.Node<USizeBox>(TEXT("ItemListSize"));
 ListSize->SetMaxDesiredHeight(388.0f);
 Picker->AddChild(ListSize);
 ListSize->SetContent(A.Node<UScrollBox>(TEXT("ItemList")));
 Picker->AddChild(A.Text(TEXT("EmptyItemListText"), TEXT("지급할 수 있는 항목이 없습니다."), 14, ASMenuStyle::Muted));

 UVerticalBox* Amount = A.Node<UVerticalBox>(TEXT("AmountPage"));
 Pages->AddChild(Amount);
 Amount->AddChildToVerticalBox(A.Text(TEXT("AmountTitle"), TEXT("지급할 경험치 입력"), 16))
  ->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
 UEditableTextBox* Input = A.Node<UEditableTextBox>(TEXT("AmountInput"));
 Input->SetHintText(FText::FromString(TEXT("양의 정수")));
 Amount->AddChild(Input);
 Amount->AddChild(A.Text(TEXT("AmountErrorText"), TEXT(""), 14, ASMenuStyle::Danger));
 UButton* Confirm = A.Button(TEXT("ConfirmAmountButton"), TEXT("확인"));
 ASMenuStyle::StyleButton(Confirm, true);
 Amount->AddChildToVerticalBox(Confirm)->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));

 Body->AddChildToVerticalBox(A.Button(TEXT("BackButton"), TEXT("뒤로 (ESC)")))
  ->SetPadding(FMargin(0.0f, 12.0f, 0.0f, 0.0f));
 const bool bAddedZoneEventSection = AddDeveloperZoneEventSection(BP);
 const bool bUpdatedZoneButtons = UpdateDeveloperZoneButtons(BP);
 if (bAddedZoneEventSection || bUpdatedZoneButtons) Save(BP);
}

void FixModuleArtRedirectors()
{
 TArray<UObjectRedirector*> Redirectors;
 for(const TCHAR* Name:{TEXT("attack"),TEXT("health"),TEXT("mana"),TEXT("stamina"),TEXT("mobility"),TEXT("cycle"),TEXT("repair")})
 {
  const FString Path=FString::Printf(TEXT("/Game/ApocalypseSurvival/Modules/Art/T_Module_%s"),Name);
  if(FPackageName::DoesPackageExist(Path))
   if(auto* Redirector=LoadObject<UObjectRedirector>(nullptr,*Path))Redirectors.Add(Redirector);
 }
 if(!Redirectors.IsEmpty())
 {
  FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().FixupReferencers(Redirectors,false,ERedirectFixupMode::DeleteFixedUpRedirectors);
  UE_LOG(LogTemp,Display,TEXT("Fixed module resource redirects: %d"),Redirectors.Num());
 }
}
}
UASUIAuthoringCommandlet::UASUIAuthoringCommandlet(){IsClient=false;IsServer=false;IsEditor=true;LogToConsole=true;}
int32 UASUIAuthoringCommandlet::Main(const FString& Params)
{
 if(FParse::Param(*Params,TEXT("EncyclopediaPortraits")))
 {
  FString PreviewMassName;
  FParse::Value(*Params, TEXT("PreviewMassPortrait="), PreviewMassName);
  return ASAuthorEncyclopediaPortraits(PreviewMassName) ? 0 : 1;
 }
 if(FParse::Param(*Params,TEXT("DroppedItemName"))){AuthorDroppedItemName();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("Encyclopedia")))
 {
  EncyclopediaAuthoring::AuthorEntry(TEXT("WBP_EncyclopediaEntry"), 56, 32);
  EncyclopediaAuthoring::AuthorEntry(TEXT("WBP_EncyclopediaMonsterEntry"), 68, 56);
  EncyclopediaAuthoring::AuthorScreen();
  EncyclopediaAuthoring::AuthorMonsterEntries();
  return bFailed?1:0;
 }
 if(FParse::Param(*Params,TEXT("DeveloperMenu"))){AuthorDeveloperMenu();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("QuestJournalTabs"))){RepairQuestJournalTabs();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("SimplifyModuleFooter"))){SimplifyModuleFooter();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("RepairModuleLayout"))){RepairModuleMenuLayout();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("RepairCrafting"))){RepairCraftingLayout();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("ConsolidateModules"))){ConsolidateModuleWidgets();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("ModuleArtwork"))){AuthorModuleArtwork();return bFailed?1:0;}
 if(FParse::Param(*Params,TEXT("FixModuleArtRedirectors"))){FixModuleArtRedirectors();AuthorModuleArtwork();return bFailed?1:0;}
 ModuleEntry(TEXT("WBP_ModuleInventoryEntry"),0);ModuleEntry(TEXT("WBP_ModuleLoadoutEntry"),1);
 Loadout(TEXT("WBP_ModuleLoadout"),false);
 QuestEntry();QuestPage();RepairQuestJournalTabs();Dialogue();Tabs();ModuleMenu();Inventory();Crafting();ExistingEntryTemplates();RepairInitialAuthoringFonts();RepairInitialAuthoringLayout();ConsolidateModuleWidgets();RepairCraftingLayout();
 return bFailed?1:0;
}
