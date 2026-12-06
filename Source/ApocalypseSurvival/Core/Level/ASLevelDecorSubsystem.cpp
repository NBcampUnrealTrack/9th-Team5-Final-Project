#include "Core/Level/ASLevelDecorSubsystem.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Particles/Emitter.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogASLevelDecor, Log, All);

namespace
{
	TAutoConsoleVariable<int32> CVarLockPackDoors(
		TEXT("as.LevelDecor.LockPackDoors"),
		1,
		TEXT("1: 팩 건물의 물리 문(BP_P_Door 계열)을 잠가 물리를 끈다. 0: 팩 그대로 둔다. 맵을 열 때 읽는다."),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarSleepUnseenEffects(
		TEXT("as.LevelDecor.SleepUnseenEffects"),
		1,
		TEXT("1: 맵에 놓인 반복 재생 캐스케이드 효과가 한 번도 화면에 나오지 않았어도 화면 밖에서 잠들게 한다. 0: 엔진 그대로."),
		ECVF_Default);

	TAutoConsoleVariable<float> CVarEffectSleepDelay(
		TEXT("as.LevelDecor.EffectSleepDelay"),
		30.0f,
		TEXT("맵을 연 뒤 이 시간(초)이 지나면 아직 그려진 적 없는 효과가 잠들 수 있게 한다. 효과가 다 피어오르는 데 걸리는 시간보다 길어야 한다."),
		ECVF_Default);

	/** PostCity 팩에서 문 블루프린트들이 공통으로 물려받는 부모. */
	const TCHAR* PackDoorClassPath = TEXT("/Game/FAB/PostCity/Blueprints/Buildings/Parent/BP_P_Door.BP_P_Door_C");

	/** 그 부모가 가진 변수. 켜져 있으면 팩의 BeginPlay 가 문짝 물리를 끈다. */
	const FName PackDoorLockedName(TEXT("IsLocked"));

	bool IsPackDoorClass(const UClass* Class)
	{
		for (; Class && !Class->HasAnyClassFlags(CLASS_Native); Class = Class->GetSuperClass())
		{
			if (Class->GetPathName() == PackDoorClassPath)
			{
				return true;
			}
		}
		return false;
	}
}

bool UASLevelDecorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// 문 물리는 서버에서도 돌기 때문에 데디케이티드 서버에서도 만든다.
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld();
}

void UASLevelDecorSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// 여기는 액터들의 BeginPlay 보다 먼저 불린다. 이때 잠가 두면 문짝은 한 번도 물리로 움직이지 않는다.
	LockPackDoors(nullptr);
	LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UASLevelDecorSubsystem::HandleLevelAdded);

	if (InWorld.GetNetMode() != NM_DedicatedServer)
	{
		const float Delay = FMath::Max(1.0f, CVarEffectSleepDelay.GetValueOnGameThread());
		InWorld.GetTimerManager().SetTimer(EffectSleepTimer, this, &UASLevelDecorSubsystem::LetUnseenEffectsSleep, Delay, false);
	}
}

void UASLevelDecorSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
	LevelAddedHandle.Reset();
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EffectSleepTimer);
	}
	Super::Deinitialize();
}

void UASLevelDecorSubsystem::HandleLevelAdded(ULevel* Level, UWorld* World)
{
	if (Level && World == GetWorld())
	{
		LockPackDoors(Level);
	}
}

void UASLevelDecorSubsystem::LockPackDoors(const ULevel* Level)
{
	UWorld* World = GetWorld();
	if (!World || CVarLockPackDoors.GetValueOnGameThread() == 0)
	{
		return;
	}

	TMap<const UClass*, bool> KnownClasses;
	int32 NumDoors = 0;
	int32 NumLeaves = 0;

	auto Visit = [&KnownClasses, &NumDoors, &NumLeaves](AActor* Actor)
	{
		if (!IsValid(Actor))
		{
			return;
		}
		const UClass* Class = Actor->GetClass();
		const bool* Known = KnownClasses.Find(Class);
		const bool bDoor = Known ? *Known : KnownClasses.Add(Class, IsPackDoorClass(Class));
		if (!bDoor)
		{
			return;
		}

		++NumDoors;
		if (const FBoolProperty* Locked = FindFProperty<FBoolProperty>(Class, PackDoorLockedName))
		{
			Locked->SetPropertyValue_InContainer(Actor, true);
		}

		TInlineComponentArray<UPrimitiveComponent*> Primitives(Actor);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			if (Primitive && Primitive->BodyInstance.bSimulatePhysics)
			{
				Primitive->SetSimulatePhysics(false);
				++NumLeaves;
			}
		}
	};

	if (Level)
	{
		for (AActor* Actor : Level->Actors)
		{
			Visit(Actor);
		}
	}
	else
	{
		for (FActorIterator It(World); It; ++It)
		{
			Visit(*It);
		}
	}

	if (NumDoors > 0)
	{
		UE_LOG(LogASLevelDecor, Log, TEXT("Locked %d pack doors (physics off on %d leaves) in %s"),
			NumDoors, NumLeaves, Level ? *Level->GetOutermost()->GetName() : *World->GetName());
	}
}

void UASLevelDecorSubsystem::LetUnseenEffectsSleep()
{
	UWorld* World = GetWorld();
	if (!World || CVarSleepUnseenEffects.GetValueOnGameThread() == 0)
	{
		return;
	}

	const float Now = World->GetTimeSeconds();
	int32 NumEffects = 0;
	for (TActorIterator<AEmitter> It(World); It; ++It)
	{
		UParticleSystemComponent* Effect = It->GetParticleSystemComponent();
		// 0 이하 = 맵과 함께 켜진 뒤 한 번도 그려지지 않았다. 엔진은 이런 효과를 "보이는 중"으로 쳐서 계속 계산한다.
		if (Effect && Effect->IsActive() && Effect->Template && Effect->Template->IsLooping() && Effect->GetLastRenderTime() <= 0.0f)
		{
			Effect->SetLastRenderTime(Now);
			++NumEffects;
		}
	}

	UE_LOG(LogASLevelDecor, Log, TEXT("%d level effects that were never rendered may now sleep while off screen (world time %.1f s)"), NumEffects, Now);
}
