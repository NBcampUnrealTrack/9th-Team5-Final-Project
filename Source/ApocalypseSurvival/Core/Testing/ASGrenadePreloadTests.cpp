#if WITH_DEV_AUTOMATION_TESTS

#include "Abilities/GameplayAbility.h"
#include "Items/Data/ASItemAssetLoading.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Use/ASGrenadeActor.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASGrenadePreloadTest, "ApocalypseSurvival.Items.Grenade.Preload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASGrenadePreloadTest::RunTest(const FString& Parameters)
{
	const FSoftObjectPath DefinitionPath(
		TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Grenade.PDA_Item_Grenade"));
	const auto Request = MakeShared<FASItemAssetRequest>();
	const auto Finished = MakeShared<bool>(false);
	if (!TestTrue(TEXT("Request grenade data and its visuals before any grenade is spawned"),
		Request->Request(DefinitionPath, FStreamableDelegate::CreateLambda([Finished] { *Finished = true; }),
			/*bIncludeItemVisuals=*/ true))) return false;

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, DefinitionPath, Request, Finished,
		Deadline = FPlatformTime::Seconds() + 20.0]()
	{
		if (!*Finished && FPlatformTime::Seconds() < Deadline) return false;
		if (!TestTrue(TEXT("Staged grenade preload completed"), *Finished)) return true;
		const auto* Definition = Cast<UASItemDefinition>(DefinitionPath.ResolveObject());
		if (!TestNotNull(TEXT("Grenade item definition is resident"), Definition)) return true;
		TestTrue(TEXT("The grenade icon and world mesh are resident"), Definition->Icon.IsValid() && Definition->WorldMesh.IsValid());
		TestTrue(TEXT("The consumable ability is resident"), Definition->UseAbility.IsValid());

		const FSoftObjectPath ActorPath(TEXT("/Game/ApocalypseSurvival/Items/BluePrints/BP_Grenade.BP_Grenade_C"));
		const auto* ActorClass = Cast<UClass>(ActorPath.ResolveObject());
		if (TestNotNull(TEXT("Grenade actor class is resident"), ActorClass))
		{
			const auto* Defaults = ActorClass->GetDefaultObject<AASGrenadeActor>();
			TestTrue(TEXT("The grenade actor's configured effects and sounds are resident"),
				ASItemAssetLoading::AreLoaded(ASItemAssetLoading::GatherObject(*Defaults)));
		}
		return true;
	}));
	return true;
}

#endif
