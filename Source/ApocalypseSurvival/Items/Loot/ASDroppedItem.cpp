#include "Items/Loot/ASDroppedItem.h"
#include "Quests/ASQuestComponent.h"
#include "GameFramework/PlayerState.h"

#include "AbilitySystemComponent.h"
#include "Components/BoxComponent.h"
#include "Components/Border.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/WidgetComponent.h"
#include "Core/Rendering/ASDroppedItemOutlineSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GAS/ASAbilityTags.h"
#include "InputCoreTypes.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/GAS/ASItemAbilityLibrary.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Loot/ASLootSettings.h"
#include "Math/RotationMatrix.h"
#include "Net/UnrealNetwork.h"
#include "Rendering/DrawElements.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr float InitialNameRevealSeconds = 3.0f;
constexpr double MinimumMeshGroundClearance = 10.0;
constexpr double ThinMeshGroundClearance = 15.0;
const FRotator DropMeshFacing(0.0, -90.0, 0.0);

FQuat GetWeaponRestRotation(const FVector& Size)
{
	// Put the thinnest axis upright and keep the weapon's long axis across the screen.
	const FVector Axes[] = {FVector::ForwardVector, FVector::RightVector, FVector::UpVector};
	const int32 Up = Size.Z <= FMath::Min(Size.X, Size.Y) ? 2 : (Size.X <= Size.Y ? 0 : 1);
	const int32 FirstHorizontal = (Up + 1) % 3;
	const int32 SecondHorizontal = (Up + 2) % 3;
	const int32 Length = Size[FirstHorizontal] >= Size[SecondHorizontal] ? FirstHorizontal : SecondHorizontal;
	return FRotationMatrix::MakeFromXZ(Axes[Length], Axes[Up]).ToQuat().Inverse();
}
}

void UASDroppedItemNameComponent::SetRaised(const bool bRaised)
{
	const FName NextLayer = bRaised ? FName(TEXT("DroppedItemHoveredNameLayer")) : FName(TEXT("WidgetComponentScreenLayer"));
	if (SharedLayerName == NextLayer) return;
	if (UUserWidget* NameWidget = GetUserWidgetObject()) TransitionWidget = NameWidget->TakeWidget();
	// Remove from the previous layer before changing its name, so it cannot leave a duplicate behind.
	RemoveWidgetFromScreen();
	SetInitialSharedLayerName(NextLayer);
	SetInitialLayerZOrder(bRaised ? -99 : -100);
}

void UASDroppedItemNameComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bAddedToScreen) TransitionWidget.Reset();
	const AASDroppedItem* Drop = Cast<AASDroppedItem>(GetOwner());
	if (Drop && Drop->GetDroppedItem() && Drop->GetDroppedItem()->GetItemDefinition()->ItemType == EASItemType::Quest)
		if (UASDroppedItemNameWidget* Label = Cast<UASDroppedItemNameWidget>(GetUserWidgetObject())) Label->RefreshVisibility();
}

void UASDroppedItemNameViewModel::SetItem(const UASItemInstance* Item)
{
	FText Text = Item ? Item->GetItemDefinition()->DisplayName : FText::GetEmpty();
	if (Item && Item->GetQuantity() > 1)
		Text = FText::Format(NSLOCTEXT("Items", "DroppedStackName", "{0} x{1}"), Text, FText::AsNumber(Item->GetQuantity()));
	UE_MVVM_SET_PROPERTY_VALUE(DisplayName, Text);
	UE_MVVM_SET_PROPERTY_VALUE(Rarity, Item ? Item->GetRarity() : EASLootRarity::Uncommon);
}

bool UASDroppedItemNameViewModel::CanShow(const AASDroppedItem* Drop, const UASItemInteractionComponent* Interaction) const
{
	const UASItemInstance* Item = Drop ? Drop->GetDroppedItem() : nullptr;
	if (!Item) return false;
	const bool bNameVisible = Interaction ? Interaction->CanShowDroppedItemName(*Drop) : Drop->IsInInitialNameReveal();
	if (!bNameVisible) return false;
	const UASItemDefinition* Definition = Item->GetItemDefinition();
	if (Definition->ItemType != EASItemType::Quest) return true;
	const APlayerController* PC = Interaction ? Cast<APlayerController>(Interaction->GetOwner()) : nullptr;
	const UASQuestComponent* Quests = PC && PC->PlayerState ? PC->PlayerState->FindComponentByClass<UASQuestComponent>() : nullptr;
	return Quests && Quests->GetCollectibleQuestItemCount(Definition) > 0;
}

bool UASDroppedItemNameViewModel::RequestPickup(AASDroppedItem* Drop, UASItemInteractionComponent* Interaction) const
{
	return Drop && Interaction && Interaction->RequestPickupDroppedItem(Drop);
}

bool UASDroppedItemNameWidget::Initialize()
{
	if (!Super::Initialize()) return false;
	if (IsDesignTime()) return true;

	DefaultBackgroundColor = NameBackground->GetBrushColor();
	DefaultTextColor = ItemName->GetColorAndOpacity();
	ViewModel = NewObject<UASDroppedItemNameViewModel>(this);
	using FFields = UASDroppedItemNameViewModel::FFieldNotificationClassDescriptor;
	using FDelegate = INotifyFieldValueChanged::FFieldValueChangedDelegate;
	ViewModel->AddFieldValueChangedDelegate(FFields::DisplayName, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { ItemName->SetText(ViewModel->DisplayName); }));
	ViewModel->AddFieldValueChangedDelegate(FFields::Rarity, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderRarity(); }));
	ItemName->SetText(ViewModel->DisplayName);
	RenderRarity();
	RefreshVisibility();
	return true;
}

void UASDroppedItemNameWidget::RenderRarity()
{
	const FLinearColor* Color = RarityTextColors.Find(ViewModel->Rarity);
	ItemName->SetColorAndOpacity(Color ? FSlateColor(*Color) : DefaultTextColor);
}

void UASDroppedItemNameWidget::SetItem(AASDroppedItem* InItem)
{
	if (ItemActor.Get() != InItem)
	{
		if (UASItemInteractionComponent* Interaction = GetLocalInteraction())
			Interaction->SetHoveredDroppedItemLabel(ItemActor.Get(), false);
		bPointerHovered = false;
		bWorldHovered = false;
	}
	ItemActor = InItem;
	if (ViewModel) ViewModel->SetItem(IsValid(InItem) ? InItem->GetDroppedItem() : nullptr);
	RefreshVisibility();
	RefreshHoverAppearance();
}

void UASDroppedItemNameWidget::RefreshVisibility()
{
	UASItemInteractionComponent* Interaction = GetLocalInteraction();
	const bool bVisible = ViewModel && ViewModel->CanShow(ItemActor.Get(), Interaction);
	if (!bVisible)
	{
		if (Interaction) Interaction->SetHoveredDroppedItemLabel(ItemActor.Get(), false);
		bPointerHovered = false;
		bWorldHovered = false;
		RefreshHoverAppearance();
	}
	SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

UASItemInteractionComponent* UASDroppedItemNameWidget::GetLocalInteraction() const
{
	APlayerController* PC = GetOwningPlayer();
	if (!PC && GetWorld()) PC = GetWorld()->GetFirstPlayerController();
	return PC && PC->IsLocalController() ? PC->FindComponentByClass<UASItemInteractionComponent>() : nullptr;
}

void UASDroppedItemNameWidget::SetWorldHovered(const bool bHovered)
{
	if (bWorldHovered == bHovered) return;
	bWorldHovered = bHovered;
	RefreshHoverAppearance();
}

void UASDroppedItemNameWidget::RefreshHoverAppearance()
{
	if (AASDroppedItem* Item = ItemActor.Get())
		if (UASDroppedItemNameComponent* NameComponent = Item->FindComponentByClass<UASDroppedItemNameComponent>())
			NameComponent->SetRaised(bPointerHovered || bWorldHovered);
	if (NameBackground)
		NameBackground->SetBrushColor(bPointerHovered || bWorldHovered ? HoverBackgroundColor : DefaultBackgroundColor);
	InvalidateLayoutAndVolatility();
}

void UASDroppedItemNameWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Super::NativeOnMouseEnter(Geometry, Event);
	bPointerHovered = true;
	if (UASItemInteractionComponent* Interaction = GetLocalInteraction())
		Interaction->SetHoveredDroppedItemLabel(ItemActor.Get(), true);
	RefreshHoverAppearance();
}

void UASDroppedItemNameWidget::NativeOnMouseLeave(const FPointerEvent& Event)
{
	bPointerHovered = false;
	if (UASItemInteractionComponent* Interaction = GetLocalInteraction())
		Interaction->SetHoveredDroppedItemLabel(ItemActor.Get(), false);
	RefreshHoverAppearance();
	Super::NativeOnMouseLeave(Event);
}

void UASDroppedItemNameWidget::NativeDestruct()
{
	if (UASItemInteractionComponent* Interaction = GetLocalInteraction())
		Interaction->SetHoveredDroppedItemLabel(ItemActor.Get(), false);
	bPointerHovered = false;
	Super::NativeDestruct();
}

int32 UASDroppedItemNameWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 LayerId, const FWidgetStyle& Style, const bool bParentEnabled) const
{
	const int32 ContentLayer = Super::NativePaint(Args, Geometry, CullingRect, Elements, LayerId, Style, bParentEnabled);
	if ((!bPointerHovered && !bWorldHovered) || !ItemActor.IsValid() || !ItemActor->GetDroppedItem()) return ContentLayer;
	const FVector2f Size(Geometry.GetLocalSize());
	const float Right = Size.X - 1.0f, Bottom = Size.Y - 1.0f, Length = HoverBracketLength;
	const FLinearColor Color = HoverBracketColor * Style.GetColorAndOpacityTint();
	for (const TArray<FVector2f>& Corner : {
		TArray<FVector2f>{{1,Length},{1,1},{Length,1}},
		TArray<FVector2f>{{Right-Length,1},{Right,1},{Right,Length}},
		TArray<FVector2f>{{1,Bottom-Length},{1,Bottom},{Length,Bottom}},
		TArray<FVector2f>{{Right-Length,Bottom},{Right,Bottom},{Right,Bottom-Length}}})
		FSlateDrawElement::MakeLines(Elements, ContentLayer+1, Geometry.ToPaintGeometry(), Corner, ESlateDrawEffect::None, Color, false, 1.0f);
	return ContentLayer+1;
}

FReply UASDroppedItemNameWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() == EKeys::RightMouseButton && ViewModel
		&& ViewModel->RequestPickup(ItemActor.Get(), GetLocalInteraction())) return FReply::Handled();
	return Super::NativeOnMouseButtonDown(Geometry, Event);
}

AASDroppedItem::AASDroppedItem()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);
	bReplicateUsingRegisteredSubObjectList = true;
	InteractionCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionCollision"));
	SetRootComponent(InteractionCollision);
	InteractionCollision->SetBoxExtent(FVector(30));
	// Pickup is handled by the screen-space nameplate; world traces pass through this item.
	InteractionCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InteractionCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionCollision->SetGenerateOverlapEvents(false);
	ItemMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ItemMesh"));
	ItemMesh->SetupAttachment(InteractionCollision);
	// The fixed top-down camera looks along X; place the mesh's long X axis across the screen.
	ItemMesh->SetRelativeRotation(DropMeshFacing);
	ItemMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
	ItemMesh->SetRelativeScale3D(FVector(0.2f));
	ItemMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LegendaryBeam = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LegendaryBeam"));
	LegendaryBeam->SetupAttachment(InteractionCollision);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> BeamMesh(
		TEXT("/Game/Resources/Items/Effects/SM_LegendaryItemBeam.SM_LegendaryItemBeam"));
	if (BeamMesh.Succeeded()) LegendaryBeam->SetStaticMesh(BeamMesh.Object);
	LegendaryBeam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LegendaryBeam->SetGenerateOverlapEvents(false);
	LegendaryBeam->SetCanEverAffectNavigation(false);
	LegendaryBeam->SetCastShadow(false);
	LegendaryBeam->SetVisibility(false);
	NameLabel = CreateDefaultSubobject<UASDroppedItemNameComponent>(TEXT("NameLabel"));
	NameLabel->SetupAttachment(InteractionCollision);
	NameLabel->SetRelativeLocation(FVector(0, 0, 55));
	NameLabel->SetWidgetSpace(EWidgetSpace::Screen);
	NameLabel->SetDrawSize(FVector2D(240, 28));
	NameLabel->SetDrawAtDesiredSize(true);
	NameLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DroppedInventory = CreateDefaultSubobject<UASInventoryComponent>(TEXT("DroppedInventory"));
}

void AASDroppedItem::BeginPlay()
{
	Super::BeginPlay();
	DroppedInventory->OnInventoryChanged.AddUniqueDynamic(this, &ThisClass::HandleInventoryChanged);
	if (GetNetMode() != NM_DedicatedServer)
	{
		NameLabel->SetWidgetClass(NameWidgetClass.LoadSynchronous());
		NameLabel->InitWidget();
	}
	// Server contents arrive after spawning; initial replicated contents may already exist on clients.
	if (!HasAuthority() || GetDroppedItem()) HandleInventoryChanged();
	if (UASDroppedItemOutlineSubsystem* Outline = GetWorld()->GetSubsystem<UASDroppedItemOutlineSubsystem>())
	{
		Outline->RegisterMesh(*ItemMesh);
	}
}

void AASDroppedItem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASDroppedItem, bInInitialNameReveal);
}

void AASDroppedItem::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UASDroppedItemOutlineSubsystem* Outline = GetWorld()->GetSubsystem<UASDroppedItemOutlineSubsystem>())
	{
		Outline->UnregisterMesh(*ItemMesh);
	}
	GetWorldTimerManager().ClearTimer(InitialNameRevealTimer);
	MeshAssetRequest.Reset();
	DroppedInventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleInventoryChanged);
	Super::EndPlay(EndPlayReason);
}

void AASDroppedItem::SetWorldHovered(const bool bHovered)
{
	if (bWorldHovered == bHovered) return;
	bWorldHovered = bHovered;
	if (UASDroppedItemNameWidget* Label = Cast<UASDroppedItemNameWidget>(NameLabel->GetUserWidgetObject()))
		Label->SetWorldHovered(bHovered);
}

void AASDroppedItem::RefreshNameVisibility()
{
	if (UASDroppedItemNameWidget* Label = Cast<UASDroppedItemNameWidget>(NameLabel->GetUserWidgetObject()))
	{
		Label->RefreshVisibility();
	}
}

void AASDroppedItem::FinishInitialNameReveal()
{
	bInInitialNameReveal = false;
	RefreshNameVisibility();
	ForceNetUpdate();
}

UASItemInstance* AASDroppedItem::GetDroppedItem() const
{
	for (UASItemInstance* Item : DroppedInventory->GetItemInstances())
		if (IsValid(Item) && Item->IsValidItemInstance()) return Item;
	return nullptr;
}

bool AASDroppedItem::CanInteract_Implementation(AActor* Interactor) const
{
	return IsValid(Interactor) && Interactor->IsA<APawn>() && GetDroppedItem();
}

void AASDroppedItem::Interact_Implementation(AActor* Interactor)
{
	APawn* Pawn = Cast<APawn>(Interactor);
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	UASItemInteractionComponent* Interaction = Controller ? Controller->FindComponentByClass<UASItemInteractionComponent>() : nullptr;
	if (Interaction) Pickup(Pawn, Interaction->GetPlayerInventory());
}

int32 AASDroppedItem::Pickup(APawn* Interactor, UASInventoryComponent* TargetInventory, float MaxDistance)
{
	if (!HasAuthority() || !IsValid(Interactor) || !IsValid(TargetInventory)
		|| FVector::DistSquared(Interactor->GetActorLocation(), GetActorLocation())
			> FMath::Square(MaxDistance > 0.0f ? MaxDistance : GetInteractionRange_Implementation())) return 0;
	UAbilitySystemComponent* ASC = UASItemAbilityLibrary::ResolveInventoryAbilitySystem(TargetInventory, Interactor);
	UASItemInstance* Item = GetDroppedItem();
	if (!ASC || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead) || !Item) return 0;
	if (Item->GetItemDefinition()->ItemType == EASItemType::Quest)
	{
		if (TargetInventory->GetOwner() != Interactor && TargetInventory->GetOwner() != Interactor->GetController()
			&& TargetInventory->GetOwner() != Interactor->GetPlayerState()) return 0;
		UASQuestComponent* Quests = Interactor->GetPlayerState() ? Interactor->GetPlayerState()->FindComponentByClass<UASQuestComponent>() : nullptr;
		return Quests ? Quests->CollectQuestItem(Item->GetItemDefinition(), Item->GetQuantity()) : 0;
	}
	const int32 Transferred = DroppedInventory->TransferItemTo(TargetInventory, Item, Item->GetQuantity());
	// 줍기 동작 연출 (캐릭터 쪽 GameplayCue, 모든 화면)
	if (Transferred > 0) ASC->ExecuteGameplayCue(ASGameplayTags::GameplayCue_Player_Pickup);
	return Transferred;
}

float AASDroppedItem::GetDropFootprintRadius() const
{
	float Radius = FMath::Max(30.0f, MinimumDropSpacing) * 0.5f;
	if (const UStaticMesh* Mesh = ItemMesh->GetStaticMesh())
	{
		const FBox Bounds = Mesh->GetBoundingBox().TransformBy(ItemMesh->GetRelativeTransform());
		// Include any pivot offset so two long weapons cannot cross even when their pivots are apart.
		const FVector Reach = Bounds.GetCenter().GetAbs() + Bounds.GetExtent();
		Radius = FMath::Max(Radius, FVector2D(Reach.X, Reach.Y).Size() + 10.0f);
	}
	return Radius;
}

void AASDroppedItem::SeparateFromNearbyDrops()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !GetDroppedItem()) return;
	const FVector Origin = GetActorLocation();
	const float Radius = GetDropFootprintRadius();
	struct FNearbyDrop
	{
		FVector Location;
		float RequiredDistance;
	};
	TArray<FNearbyDrop> Neighbours;
	for (TActorIterator<AASDroppedItem> It(World); It; ++It)
	{
		const AASDroppedItem* Other = *It;
		if (Other == this || Other->IsActorBeingDestroyed() || !Other->GetDroppedItem()) continue;
		Neighbours.Add({Other->GetActorLocation(), Radius + Other->GetDropFootprintRadius()});
	}
	auto IsFree = [&Neighbours](const FVector& Location)
	{
		for (const FNearbyDrop& Other : Neighbours)
		{
			// Items on separate floors do not occupy the same patch of ground.
			if (FMath::Abs(Location.Z - Other.Location.Z) < 150.0f
				&& FVector::DistSquared2D(Location, Other.Location) < FMath::Square(Other.RequiredDistance))
				return false;
		}
		return true;
	};
	if (IsFree(Origin)) return;

	// Test nearby rings first. Static-world traces ignore pawns, corpses and the other loot actors.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(DroppedItemPlacement), false, this);
	const FCollisionObjectQueryParams GroundObjects(ECC_WorldStatic);
	const float Step = FMath::Max(30.0f, MinimumDropSpacing * 0.5f);
	const int32 RingCount = FMath::CeilToInt(FMath::Max(Step, DropSearchRadius) / Step);
	for (int32 Ring = 1; Ring <= RingCount; ++Ring)
	{
		const float Distance = FMath::Min(Ring * Step, FMath::Max(Step, DropSearchRadius));
		const int32 PointCount = FMath::Max(8, FMath::CeilToInt(2.0f * PI * Distance / Step));
		for (int32 Point = 0; Point < PointCount; ++Point)
		{
			const float Angle = 2.0f * PI * Point / PointCount;
			FVector Candidate = Origin + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f) * Distance;
			if (!IsFree(Candidate)) continue;
			FHitResult Ground;
			if (!World->LineTraceSingleByObjectType(Ground, Candidate + FVector(0, 0, 100),
				Candidate - FVector(0, 0, 300), GroundObjects, Query)
				|| Ground.ImpactNormal.Z < 0.65f) continue;
			Candidate = Ground.ImpactPoint + FVector(0, 0, GroundAnchorHeight);
			if (FMath::Abs(Candidate.Z - Origin.Z) > 100.0f || !IsFree(Candidate)) continue;
			FHitResult Obstacle;
			if (World->LineTraceSingleByObjectType(Obstacle, Origin + FVector(0, 0, 20),
				Candidate + FVector(0, 0, 20), GroundObjects, Query)) continue;
			SetActorLocation(Candidate);
			ForceNetUpdate();
			return;
		}
	}
	// Keep the item rather than lose its contents if the surrounding map has no usable ground.
	UE_LOG(LogTemp, Warning, TEXT("[DroppedItem] No free ground within %.0f cm of %s."), DropSearchRadius, *Origin.ToString());
}

void AASDroppedItem::RefineGroundHeight(const FVector2D& MeshExtent)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World) return;

	const FTransform DropTransform = GetActorTransform();
	const FVector Origin = DropTransform.GetLocation();
	const FVector ExpectedFloor = Origin - FVector(0.0, 0.0, GroundAnchorHeight);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(DroppedItemSurface), true, this);
	const FCollisionObjectQueryParams GroundObjects(ECC_WorldStatic);
	FHitResult Center;
	if (!World->LineTraceSingleByObjectType(Center, ExpectedFloor + FVector(0, 0, 45),
		ExpectedFloor - FVector(0, 0, 45), GroundObjects, Query) || Center.ImpactNormal.Z < 0.65)
	{
		return;
	}

	// Correct for local bumps under the mesh. Limit the probe height so a nearby ledge cannot pull the drop up a floor.
	constexpr double MaxSurfaceRise = 12.0;
	const FVector2D SamplePoints[] = {
		{-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1}
	};
	double GroundZ = Center.ImpactPoint.Z;
	for (const FVector2D& Point : SamplePoints)
	{
		const FVector Offset = DropTransform.TransformVector(
			FVector(Point.X * MeshExtent.X * 0.8, Point.Y * MeshExtent.Y * 0.8, 0.0));
		const FVector Probe(Center.ImpactPoint.X + Offset.X, Center.ImpactPoint.Y + Offset.Y, Center.ImpactPoint.Z);
		FHitResult Surface;
		if (World->LineTraceSingleByObjectType(Surface, Probe + FVector(0, 0, MaxSurfaceRise), Probe,
			GroundObjects, Query) && Surface.ImpactNormal.Z >= 0.65)
		{
			GroundZ = FMath::Max(GroundZ, Surface.ImpactPoint.Z);
		}
	}

	const double AnchorZ = GroundZ + GroundAnchorHeight;
	if (!FMath::IsNearlyEqual(AnchorZ, Origin.Z, 0.05))
	{
		SetActorLocation(FVector(Origin.X, Origin.Y, AnchorZ));
		ForceNetUpdate();
	}
}

void AASDroppedItem::HandleInventoryChanged()
{
	UASItemInstance* Item = GetDroppedItem();
	// Derived from the replicated inventory, so initial replication, stack updates and pickup all refresh it.
	LegendaryBeam->SetVisibility(Item && GetNetMode() != NM_DedicatedServer
		&& Item->GetItemDefinition()->Rarity == EASLootRarity::Legendary);
	if (!Item)
	{
		SetWorldHovered(false);
		MeshAssetRequest.Reset();
		ItemMesh->SetVisibility(false);
		if (UASDroppedItemNameWidget* Label = Cast<UASDroppedItemNameWidget>(NameLabel->GetUserWidgetObject())) Label->SetItem(nullptr);
		if (HasAuthority()) Destroy();
		return;
	}
	if (HasAuthority() && !bStartedInitialNameReveal)
	{
		bStartedInitialNameReveal = true;
		bInInitialNameReveal = true;
		GetWorldTimerManager().SetTimer(InitialNameRevealTimer, this, &ThisClass::FinishInitialNameReveal, InitialNameRevealSeconds, false);
		ForceNetUpdate();
	}
	const UASItemDefinition* Definition = Item->GetItemDefinition();
	MeshAssetRequest.Request(Definition->WorldMesh.ToSoftObjectPath(), FStreamableDelegate::CreateWeakLambda(this,
		[this] { if (!IsActorBeingDestroyed()) HandleInventoryChanged(); }));
	UStaticMesh* WorldMesh = Definition->WorldMesh.Get();
	const UStaticMeshComponent* DefaultMesh = GetClass()->GetDefaultObject<AASDroppedItem>()->ItemMesh;
	UStaticMesh* Mesh = WorldMesh;
	if (!Mesh && Definition->WorldMesh.IsNull()) Mesh = DefaultMesh->GetStaticMesh();
	if (Mesh)
	{
		ItemMesh->SetStaticMesh(Mesh);
		const FBox MeshBounds = Mesh->GetBoundingBox();
		FQuat Rotation = DropMeshFacing.Quaternion();
		if (WorldMesh && Definition->ItemType == EASItemType::Weapon)
		{
			Rotation = Rotation * GetWeaponRestRotation(MeshBounds.GetSize());
		}
		// Recompute from the authored scale on every refresh, including late mesh loads and stack changes.
		const FVector BaseScale = WorldMesh ? FVector(2.0) : DefaultMesh->GetRelativeScale3D();
		const FTransform BaseTransform(Rotation, FVector::ZeroVector, BaseScale);
		const double LongestSide = MeshBounds.TransformBy(BaseTransform * GetActorTransform()).GetSize().GetMax();
		const double Limit = FMath::Max(1.0, static_cast<double>(GetDefault<UASLootSettings>()->MaxDroppedItemDimension));
		const FVector Scale = LongestSide > Limit ? BaseScale * (Limit / LongestSide) : BaseScale;
		ItemMesh->SetRelativeScale3D(Scale);
		const FBox Bounds = MeshBounds.TransformBy(FTransform(Rotation, FVector::ZeroVector, Scale));
		const FVector Center = Bounds.GetCenter();
		// Keep the entire mesh clear of terrain detail, with extra height for the thinnest drops.
		const double Clearance = FMath::GetMappedRangeValueClamped(FVector2D(2.0, 8.0),
			FVector2D(ThinMeshGroundClearance, MinimumMeshGroundClearance), Bounds.GetSize().Z);
		ItemMesh->SetRelativeLocationAndRotation(FVector(-Center.X, -Center.Y, Clearance - GroundAnchorHeight - Bounds.Min.Z), Rotation);
		SeparateFromNearbyDrops();
		RefineGroundHeight(FVector2D(Bounds.GetExtent()));
	}
	ItemMesh->SetVisibility(Mesh != nullptr);
	if (UASDroppedItemNameWidget* Label = Cast<UASDroppedItemNameWidget>(NameLabel->GetUserWidgetObject()))
	{
		Label->SetItem(this);
		Label->SetWorldHovered(bWorldHovered);
	}
}
