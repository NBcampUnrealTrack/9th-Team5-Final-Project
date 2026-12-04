#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "AnimToTextureDataAsset.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"
#include "Mass/Monster/Testing/ASMassMonsterISMSample.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "MassRepresentationFragments.h"
#include "MassRepresentationSubsystem.h"
#include "MassRepresentationTypes.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Slate/SceneViewport.h"

namespace
{
	const TCHAR* GetLODName(const EMassLOD::Type LOD)
	{
		switch (LOD)
		{
		case EMassLOD::High: return TEXT("High");
		case EMassLOD::Medium: return TEXT("Medium");
		case EMassLOD::Low: return TEXT("Low");
		case EMassLOD::Off: return TEXT("Off");
		default: return TEXT("Unknown");
		}
	}

	void WritePresentationSnapshot(const TArray<FString>& Arguments, UWorld* World)
	{
		if (Arguments.Num() != 1 || !World || !World->IsGameWorld())
		{
			return;
		}
		UMassRepresentationSubsystem* Representation = World->GetSubsystem<UMassRepresentationSubsystem>();
		FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(*World);
		FMassEntityQuery Query(Manager.AsShared());
		Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FMassRepresentationLODFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FASMassMonsterVATPlaybackFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FASMassMonsterMovementAudioFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddConstSharedRequirement<FASMassMonsterConfigFragment>();
		Query.AddConstSharedRequirement<FASMassMonsterPresentationConfigFragment>();
		FMassExecutionContext Context(Manager, 0.0f, false);
		TArray<TSharedPtr<FJsonValue>> Rows;
		Query.ForEachEntityChunk(Context, [&Rows, Representation](FMassExecutionContext& Chunk)
		{
			const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
			const auto Representations = Chunk.GetFragmentView<FMassRepresentationFragment>();
			const auto LODs = Chunk.GetFragmentView<FMassRepresentationLODFragment>();
			const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
			const auto Fog = Chunk.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
			const auto Playbacks = Chunk.GetFragmentView<FASMassMonsterVATPlaybackFragment>();
			const auto MovementAudio = Chunk.GetFragmentView<FASMassMonsterMovementAudioFragment>();
			const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterPresentationConfigFragment>();
			const auto& Monster = Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>();
			for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
			{
				const FMassEntityHandle Entity = Chunk.GetEntity(It);
				const auto& RenderState = Representations[It];
				const FVector Location = Transforms[It].GetTransform().GetLocation();
				const bool bISM = RenderState.CurrentRepresentation == EMassRepresentationType::StaticMeshInstance;
				const bool bSkeletal = RenderState.CurrentRepresentation == EMassRepresentationType::HighResSpawnedActor
					|| RenderState.CurrentRepresentation == EMassRepresentationType::LowResSpawnedActor;
				const ASMassMonsterTesting::FISMSample Sample = Representation
					? ASMassMonsterTesting::SampleISM(*Representation, Entity, RenderState) : ASMassMonsterTesting::FISMSample{};
				const auto Row = MakeShared<FJsonObject>();
				Row->SetNumberField(TEXT("index"), Entity.Index);
				if (!MovementAudio.IsEmpty())
				{
					Row->SetNumberField(TEXT("audio_spawn_group"), MovementAudio[It].SpawnGroupId);
				}
				Row->SetNumberField(TEXT("serial"), Entity.SerialNumber);
				Row->SetStringField(TEXT("monster_type"), Monster.MonsterTypeId.ToString());
				Row->SetStringField(TEXT("mesh"), GetPathNameSafe(Config.SkeletalMesh.Get()));
				Row->SetStringField(TEXT("vat"), GetPathNameSafe(Config.VertexAnimation.Get()));
				Row->SetBoolField(TEXT("alive"), Healths[It].CurrentHealth > 0.0f);
				Row->SetBoolField(TEXT("fog_visible"), Fog[It].bVisibleToLocalTeam);
				Row->SetNumberField(TEXT("x"), Location.X);
				Row->SetNumberField(TEXT("y"), Location.Y);
				Row->SetNumberField(TEXT("z"), Location.Z);
				Row->SetStringField(TEXT("lod"), GetLODName(LODs[It].LOD));
				Row->SetStringField(TEXT("representation"), bISM ? TEXT("ISM") : bSkeletal ? TEXT("Skeletal") : TEXT("None"));
				Row->SetNumberField(TEXT("ism_count"), Sample.Count);
				Row->SetStringField(TEXT("ism_identity"), Sample.Component
					? FString::Printf(TEXT("%s:%d"), *Sample.Component->GetPathName(), Sample.InstanceId) : FString());
				if (!Playbacks.IsEmpty())
				{
					const auto& Playback = Playbacks[It];
					Row->SetNumberField(TEXT("clip"), static_cast<int32>(Playback.Clip));
					Row->SetNumberField(TEXT("previous_clip"), static_cast<int32>(Playback.PreviousClip));
					Row->SetStringField(TEXT("sequence"), GetNameSafe(Config.GetAnimation(Playback.Clip)));
					Row->SetNumberField(TEXT("frame"), Playback.Frame);
					Row->SetNumberField(TEXT("playback_seconds"), Playback.PlaybackTime);
					Row->SetNumberField(TEXT("previous_frame"), Playback.PreviousFrame);
					Row->SetNumberField(TEXT("previous_weight"), Playback.PreviousWeight);
					Row->SetNumberField(TEXT("blend_duration"), Playback.ActiveBlendDuration);
					Row->SetNumberField(TEXT("hit_flash"), Playback.HitFlashAmount);
					Row->SetNumberField(TEXT("enrage"), Playback.EnrageAmount);
					const int32 ClipIndex = Config.GetVATAnimationIndex(Playback.Clip);
					if (Config.VertexAnimation && Config.VertexAnimation->Animations.IsValidIndex(ClipIndex))
					{
						const auto& Frames = Config.VertexAnimation->Animations[ClipIndex];
						Row->SetNumberField(TEXT("first_frame"), Frames.StartFrame);
						Row->SetNumberField(TEXT("last_frame"), Frames.EndFrame);
					}
				}
				if (Sample.Component)
				{
					Row->SetStringField(TEXT("ism_mesh"), GetPathNameSafe(Sample.Component->GetStaticMesh()));
					Row->SetNumberField(TEXT("ism_stride"), Sample.CustomData.Num());
				}
				if (Sample.CustomData.IsValidIndex(0))
				{
					Row->SetNumberField(TEXT("ism_frame"), Sample.CustomData[0]);
				}
				if (Sample.CustomData.IsValidIndex(4))
				{
					Row->SetNumberField(TEXT("ism_enrage"), Sample.CustomData[1]);
					Row->SetNumberField(TEXT("ism_previous_frame"), Sample.CustomData[2]);
					Row->SetNumberField(TEXT("ism_previous_weight"), Sample.CustomData[3]);
					Row->SetNumberField(TEXT("ism_hit_flash"), Sample.CustomData[4]);
				}
				Rows.Add(MakeShared<FJsonValueObject>(Row));
			}
		});

		FString Serialized;
		const auto Result = MakeShared<FJsonObject>();
		Result->SetArrayField(TEXT("entities"), Rows);
		Result->SetNumberField(TEXT("world_seconds"), World->GetTimeSeconds());
		int32 ActorCount = 0;
		for (TActorIterator<AASMassMonsterSkeletalPresentationActor> It(World); It; ++It)
		{
			++ActorCount;
		}
		Result->SetNumberField(TEXT("presentation_actor_count"), ActorCount);
		if (FJsonSerializer::Serialize(Result, TJsonWriterFactory<>::Create(&Serialized)))
		{
			FFileHelper::SaveStringToFile(Serialized, *Arguments[0], FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs SnapshotCommand(TEXT("AS.MassRoster.Snapshot"),
		TEXT("AS.MassRoster.Snapshot <file>: capture Mass representation and playback in a test world."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&WritePresentationSnapshot));

	FAutoConsoleCommandWithWorldAndArgs ResizeViewportCommand(TEXT("AS.MassRoster.SetViewportSize"),
		TEXT("AS.MassRoster.SetViewportSize <width> <height>: fix PIE render dimensions within the current viewport."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Arguments, UWorld* World)
		{
			uint32 Width = 0;
			uint32 Height = 0;
			if (!World || World->WorldType != EWorldType::PIE || Arguments.Num() != 2
				|| !LexTryParseString(Width, *Arguments[0]) || !LexTryParseString(Height, *Arguments[1])
				|| Width == 0 || Height == 0)
			{
				return;
			}
			if (UGameViewportClient* Client = World->GetGameViewport())
			{
				if (FSceneViewport* Viewport = Client->GetGameViewport())
				{
					const FIntPoint CurrentSize = Viewport->GetSizeXY();
					if (Width <= static_cast<uint32>(CurrentSize.X) && Height <= static_cast<uint32>(CurrentSize.Y))
					{
						Viewport->SetFixedViewportSize(Width, Height);
					}
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs RevealFogCommand(TEXT("AS.MassRoster.RevealFog"),
		TEXT("AS.MassRoster.RevealFog: reveal the map for a Mass roster benchmark."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (World && World->IsGameWorld())
			{
				for (TActorIterator<AASFogOfWarManager> It(World); It; ++It)
				{
					It->SetDebugMapRevealed(true);
				}
			}
		}));
}

#endif
