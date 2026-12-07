#include "ASAmbientAudioAuthoringCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "UObject/SavePackage.h"

namespace
{
	const TCHAR* AmbientClassPath = TEXT("/Game/ApocalypseSurvival/Core/Audio/SC_Ambient");
}

UASAmbientAudioAuthoringCommandlet::UASAmbientAudioAuthoringCommandlet()
{
	IsEditor = true;
	IsClient = false;
	IsServer = false;
	LogToConsole = true;
}

int32 UASAmbientAudioAuthoringCommandlet::Main(const FString& Params)
{
	if (Params.Contains(TEXT("-ReassignDayNight")))
	{
		// 낮/밤 전환 사운드 중 SC_SFX로 지정된 것만 SC_Ambient로 바꾼다. 다른 클래스는 건드리지 않는다.
		USoundClass* Ambient = LoadObject<USoundClass>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/Audio/SC_Ambient.SC_Ambient"));
		USoundClass* Effects = LoadObject<USoundClass>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/Audio/SC_SFX.SC_SFX"));
		if (!Ambient || !Effects)
		{
			UE_LOG(LogTemp, Error, TEXT("[AmbientAudioAuthoring] SC_Ambient or SC_SFX is missing."));
			return 1;
		}
		int32 Result = 0;
		for (const TCHAR* Name : { TEXT("SCue_Dusk_Wolf"), TEXT("SW_WolfHowl_12"), TEXT("SW_WolfHowl_13"), TEXT("SW_Dawn_RoosterBirds") })
		{
			const FString Path = FString::Printf(TEXT("/Game/ApocalypseSurvival/Core/Audio/DayNight/%s.%s"), Name, Name);
			USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path);
			if (!Sound)
			{
				UE_LOG(LogTemp, Error, TEXT("[AmbientAudioAuthoring] Missing %s"), *Path);
				Result = 1;
				continue;
			}
			if (Sound->SoundClassObject == Ambient)
			{
				UE_LOG(LogTemp, Display, TEXT("[AmbientAudioAuthoring] %s already uses SC_Ambient."), Name);
				continue;
			}
			if (Sound->SoundClassObject != Effects)
			{
				UE_LOG(LogTemp, Warning, TEXT("[AmbientAudioAuthoring] %s uses %s, left unchanged."), Name, *GetNameSafe(Sound->SoundClassObject));
				continue;
			}
			Sound->Modify();
			Sound->SoundClassObject = Ambient;
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.SaveFlags = SAVE_NoError;
			const FString Filename = FPackageName::LongPackageNameToFilename(Sound->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
			if (UPackage::SavePackage(Sound->GetOutermost(), Sound, *Filename, Args))
			{
				UE_LOG(LogTemp, Display, TEXT("[AmbientAudioAuthoring] %s -> SC_Ambient (saved)."), Name);
			}
			else
			{
				UE_LOG(LogTemp, Error, TEXT("[AmbientAudioAuthoring] Save failed: %s"), *Filename);
				Result = 1;
			}
		}
		return Result;
	}

	if (LoadObject<USoundClass>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/Audio/SC_Ambient.SC_Ambient")))
	{
		UE_LOG(LogTemp, Display, TEXT("[AmbientAudioAuthoring] SC_Ambient already exists. Nothing changed."));
		return 0;
	}

	UPackage* Package = CreatePackage(AmbientClassPath);
	if (!Package)
	{
		UE_LOG(LogTemp, Error, TEXT("[AmbientAudioAuthoring] Could not create package %s."), AmbientClassPath);
		return 1;
	}
	USoundClass* SoundClass = NewObject<USoundClass>(Package, TEXT("SC_Ambient"), RF_Public | RF_Standalone);
	if (!SoundClass)
	{
		UE_LOG(LogTemp, Error, TEXT("[AmbientAudioAuthoring] Could not create SC_Ambient."));
		return 1;
	}
	SoundClass->Properties.Volume = 1.0f;
	SoundClass->ParentClass = nullptr;
	Package->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(SoundClass);

	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Filename = FPackageName::LongPackageNameToFilename(AmbientClassPath, FPackageName::GetAssetPackageExtension());
	if (!UPackage::SavePackage(Package, SoundClass, *Filename, Args))
	{
		UE_LOG(LogTemp, Error, TEXT("[AmbientAudioAuthoring] Save failed: %s"), *Filename);
		return 1;
	}
	UE_LOG(LogTemp, Display, TEXT("[AmbientAudioAuthoring] Created root SoundClass %s."), AmbientClassPath);
	return 0;
}
