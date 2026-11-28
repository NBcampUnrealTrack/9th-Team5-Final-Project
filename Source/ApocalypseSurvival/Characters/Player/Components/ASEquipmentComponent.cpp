#include "Characters/Player/Components/ASEquipmentComponent.h"

#include "Core/Framework/ASPlayerState.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Net/UnrealNetwork.h"
#include "Items/Combat/ASWeaponAttackProfile.h"
#include "Animation/AnimMontage.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GAS/ASAbilityTags.h"

UASEquipmentComponent::UASEquipmentComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	// 장착 액터 포인터를 클라이언트도 받게 한다.
	SetIsReplicatedByDefault(true);
}

void UASEquipmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UASEquipmentComponent, EquippedItem);
	DOREPLIFETIME(UASEquipmentComponent, bWeaponLowered);
	DOREPLIFETIME(UASEquipmentComponent, EquippedActor);
}

void UASEquipmentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner()->HasAuthority())
	{
		ClearEquipment();
	}

	Super::EndPlay(EndPlayReason);
}

bool UASEquipmentComponent::EquipItem(UASItemInstance* Item, bool bInstant)
{
	if (!GetOwner()->HasAuthority() || !IsValid(Item) || !Item->IsValidItemInstance())
	{
		return false;
	}

	// 교체 동작 중에는 다시 바꿀 수 없다
	if (bWeaponSwapLocked)
	{
		return false;
	}

	const UASItemDefinition* Definition = Item->GetItemDefinition();
	if (!IsValid(Definition) || Definition->ItemType != EASItemType::Weapon)
	{
		return false;
	}

	if (EquippedItem == Item)
	{
		return true;
	}

	bool bSpawnFailed = false;
	AActor* NewActor = SpawnEquippedActor(*Definition, bSpawnFailed);
	if (bSpawnFailed)
	{
		return false;
	}

	const bool bNewIsMelee = IsMeleeDefinition(Definition);

	// 근접 → 근접은 내리지 않고 기존 무기를 바로 없앤 뒤 꺼내기만 한다
	const bool bMeleeToMelee = IsValid(EquippedActor) && bEquippedActorIsMelee && bNewIsMelee;

	// 들고 있던 무기가 있으면 그 무기를 든 채 내렸다가, 다 내린 뒤 새 무기로 바꿔 든다.
	if (!bInstant && !bMeleeToMelee && IsValid(EquippedActor) && WeaponSwapLowerTime > 0.0f)
	{
		PendingEquippedActor = NewActor;
		if (NewActor)
		{
			NewActor->SetActorHiddenInGame(true);
		}
		EquippedItem = Item;
		SaveEquippedItemRecord(Item);
		bPendingIsMelee = bNewIsMelee;
		StartWeaponLowering();
		return true;
	}

	ClearEquipment();

	EquippedItem = Item;
	EquippedActor = NewActor;
	SaveEquippedItemRecord(Item);
	bEquippedActorIsMelee = bNewIsMelee;

	// 리스폰 장착은 몽타주·잠금 없이 바로 든다
	if (bInstant)
	{
		return true;
	}

	if (bEquippedActorIsMelee && IsValid(EquippedActor))
	{
		// 맨손 → 근접, 근접 → 근접
		PlayMeleeEquipAndLock();
	}
	else
	{
		// 맨손 → 총: 올리는 블렌드 시간만큼
		BeginWeaponSwapLock();
		EndWeaponSwapLockAfter(WeaponSwapLowerTime);
	}
	return true;
}

bool UASEquipmentComponent::UnequipItem()
{
	if (!GetOwner()->HasAuthority() || bWeaponSwapLocked)
	{
		return false;
	}

	// 사용자가 직접 뗀 것이므로 리스폰 뒤에도 빈손이어야 한다.
	SaveEquippedItemRecord(nullptr);

	// 들고 있던 무기를 든 채 내린 뒤에 없앤다.
	if (IsValid(EquippedActor) && WeaponSwapLowerTime > 0.0f)
	{
		PendingEquippedActor = nullptr;
		EquippedItem = nullptr;
		bPendingIsMelee = false;
		StartWeaponLowering();
		return true;
	}

	ClearEquipment();
	return true;
}

void UASEquipmentComponent::ClearEquipment()
{
	// 내리는 중이던 교체도 같이 취소한다.
	GetWorld()->GetTimerManager().ClearTimer(WeaponSwapTimerHandle);
	EndWeaponSwapLock();
	if (IsValid(PendingEquippedActor))
	{
		PendingEquippedActor->Destroy();
	}
	PendingEquippedActor = nullptr;
	bWeaponLowered = false;
	bEquippedActorIsMelee = false;
	bPendingIsMelee = false;

	if (IsValid(EquippedActor))
	{
		EquippedActor->Destroy();
	}

	EquippedActor = nullptr;
	EquippedItem = nullptr;
}

void UASEquipmentComponent::ApplyPendingWeapon()
{
	GetWorld()->GetTimerManager().ClearTimer(WeaponSwapTimerHandle);

	if (IsValid(EquippedActor))
	{
		EquippedActor->Destroy();
	}

	EquippedActor = PendingEquippedActor;
	PendingEquippedActor = nullptr;
	bEquippedActorIsMelee = bPendingIsMelee;
	bPendingIsMelee = false;
	if (IsValid(EquippedActor))
	{
		EquippedActor->SetActorHiddenInGame(false);
	}
	bWeaponLowered = false;
}

void UASEquipmentComponent::FinishWeaponSwap()
{
	ApplyPendingWeapon();

	if (!IsValid(EquippedActor))
	{
		// 맨손으로 해제: 내리기가 끝났으니 바로 푼다
		EndWeaponSwapLock();
	}
	else if (bEquippedActorIsMelee)
	{
		// 총 → 근접: 꺼내는 몽타주가 끝날 때까지
		PlayMeleeEquipAndLock();
	}
	else
	{
		// → 총: 올리는 블렌드 시간만큼
		EndWeaponSwapLockAfter(WeaponSwapLowerTime);
	}
}

bool UASEquipmentComponent::IsMeleeDefinition(const UASItemDefinition* Definition)
{
	const UASWeaponAttackProfile* Profile = Definition ? Definition->AttackProfile.LoadSynchronous() : nullptr;
	return Profile && Profile->IsA<UASMeleeAttackProfile>();
}

void UASEquipmentComponent::StartWeaponLowering()
{
	bWeaponLowered = true;
	BeginWeaponSwapLock();

	GetWorld()->GetTimerManager().SetTimer(WeaponSwapTimerHandle, this,
		&UASEquipmentComponent::FinishWeaponSwap, WeaponSwapLowerTime, false);
}

void UASEquipmentComponent::MulticastPlayEquipMontage_Implementation(UAnimMontage* Montage)
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Montage || !Character || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	Character->PlayAnimMontage(Montage);
}

void UASEquipmentComponent::MulticastStopEquipMontage_Implementation(UAnimMontage* Montage)
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Montage || !Character || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	Character->StopAnimMontage(Montage);
}

void UASEquipmentComponent::PlayMeleeEquipAndLock()
{
	if (!MeleeEquipMontage)
	{
		EndWeaponSwapLock();
		return;
	}

	BeginWeaponSwapLock();
	MulticastPlayEquipMontage(MeleeEquipMontage);
	EndWeaponSwapLockAfter(MeleeEquipMontage->GetPlayLength() / FMath::Max(0.01f, MeleeEquipMontage->RateScale));
}

void UASEquipmentComponent::BeginWeaponSwapLock()
{
	GetWorld()->GetTimerManager().ClearTimer(WeaponSwapLockTimerHandle);
	if (bWeaponSwapLocked)
	{
		return;
	}
	bWeaponSwapLocked = true;

	// 모든 머신에 복제한다. Minimal 방식은 Mixed 모드에서 본인 클라이언트가 받지 못한다.
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_WeaponSwapping, 1, EGameplayTagReplicationState::TagAndCountToAll);
		SwapLockASC = ASC;
	}
}

void UASEquipmentComponent::EndWeaponSwapLockAfter(float Delay)
{
	if (Delay <= 0.0f)
	{
		EndWeaponSwapLock();
		return;
	}
	GetWorld()->GetTimerManager().SetTimer(WeaponSwapLockTimerHandle, this,
		&UASEquipmentComponent::EndWeaponSwapLock, Delay, false);
}

void UASEquipmentComponent::EndWeaponSwapLock()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WeaponSwapLockTimerHandle);
	}
	if (!bWeaponSwapLocked)
	{
		return;
	}
	bWeaponSwapLocked = false;

	if (UAbilitySystemComponent* ASC = SwapLockASC.Get())
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_WeaponSwapping, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
	SwapLockASC = nullptr;
}

void UASEquipmentComponent::CancelWeaponSwap()
{
	if (!GetOwner()->HasAuthority())
	{
		return;
	}

	// 내리는 중이었으면 새 무기로 바로 바꾼다 (몽타주 없이)
	if (GetWorld()->GetTimerManager().IsTimerActive(WeaponSwapTimerHandle))
	{
		ApplyPendingWeapon();
	}

	// 꺼내는 중이었으면 몽타주를 멈춰 사망 애니메이션이 보이게 한다
	if (bWeaponSwapLocked && MeleeEquipMontage)
	{
		MulticastStopEquipMontage(MeleeEquipMontage);
	}
	EndWeaponSwapLock();
}

bool UASEquipmentComponent::EquipInventoryItem_Implementation(UASInventoryComponent* Inventory, UASItemInstance* Item, APawn* Avatar)
{
	return EquipItem(Item);
}

bool UASEquipmentComponent::UnequipInventoryItem_Implementation(UASInventoryComponent* Inventory, APawn* Avatar)
{
	return UnequipItem();
}

UASItemInstance* UASEquipmentComponent::GetEquippedInventoryItem_Implementation(const UASInventoryComponent* Inventory) const
{
	return EquippedItem;
}

AActor* UASEquipmentComponent::GetEquippedInventoryActor_Implementation(const UASInventoryComponent* Inventory) const
{
	return EquippedActor;
}

AActor* UASEquipmentComponent::SpawnEquippedActor(const UASItemDefinition& Definition, bool& bOutFailed) const
{
	bOutFailed = false;

	// 장착 액터가 없는 무기(맨손 공격 등)도 있다. 그건 실패가 아니다.
	if (Definition.EquippedActorClass.IsNull())
	{
		return nullptr;
	}

	UClass* ActorClass = Definition.EquippedActorClass.Get();
	AActor* Owner = GetOwner();
	if (!ActorClass)
	{
		bOutFailed = true;
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.Owner = Owner;
	Params.Instigator = Cast<APawn>(Owner);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* NewActor = GetWorld()->SpawnActor<AActor>(ActorClass, Owner->GetActorTransform(), Params);
	if (!NewActor)
	{
		bOutFailed = true;
		return nullptr;
	}

	// 서버에서 붙이면 부착 정보가 같이 복제되어 클라이언트에서도 손에 들려 보인다.
	NewActor->SetReplicates(true);

	USceneComponent* AttachComponent = Owner->GetRootComponent();
	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		AttachComponent = Character->GetMesh();
    
		// 외형 메시(리타겟된 메시)가 따로 있으면 무기를 그 손에 붙인다.
		// 숨긴 기본 메시 손에 붙이면 체형 차이만큼 무기가 손에서 떨어져 보인다.
		// 외형 메시가 비어 있거나 소켓이 없으면 기본 메시에 붙인다.
		if (USkeletalMeshComponent* VisualMesh = Character->FindComponentByTag<USkeletalMeshComponent>(TEXT("EquipmentAttach"));
			VisualMesh && VisualMesh->GetSkeletalMeshAsset()
			&& VisualMesh->DoesSocketExist(Definition.EquippedSocketName))
		{
			AttachComponent = VisualMesh;
		}
	}

	if (!AttachComponent || !NewActor->AttachToComponent(AttachComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Definition.EquippedSocketName))
	{
		NewActor->Destroy();
		bOutFailed = true;
		return nullptr;
	}

	// 캐릭터 외형별 무기 크기 배율. 서버에서 바꾸면 부착 정보(상대 크기 포함)가 클라이언트로 복제된다.
	if (const AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(Owner))
	{
		const float WeaponScale = PlayerCharacter->GetEquippedWeaponScale(Definition.EquippedSocketName);
		if (!FMath::IsNearlyEqual(WeaponScale, 1.0f))
		{
			NewActor->SetActorScale3D(NewActor->GetActorScale3D() * WeaponScale);
		}
	}

	return NewActor;
}

void UASEquipmentComponent::SaveEquippedItemRecord(UASItemInstance* Item) const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (AASPlayerState* PlayerState = Pawn ? Pawn->GetPlayerState<AASPlayerState>() : nullptr)
	{
		PlayerState->SetEquippedItemRecord(Item);
	}
}
