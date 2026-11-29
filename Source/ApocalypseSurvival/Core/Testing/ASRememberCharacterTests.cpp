#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Core/Framework/ASLobbyGameMode.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASFindCharacterIndexByPathTest,
	"ApocalypseSurvival.CharacterSelection.FindIndexByPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASFindCharacterIndexByPathTest::RunTest(const FString& Parameters)
{
	UASCharacterRoster* Roster = NewObject<UASCharacterRoster>();
	UASCharacterDefinition* Invalid = NewObject<UASCharacterDefinition>();
	UASCharacterDefinition* First = NewObject<UASCharacterDefinition>();
	UASCharacterDefinition* Second = NewObject<UASCharacterDefinition>();
	UASCharacterDefinition* NotInRoster = NewObject<UASCharacterDefinition>();
	Roster->Characters = { nullptr, Invalid, First, Second };

	TestEqual(TEXT("Finds the definition by path even when its index is not zero"),
		AASLobbyGameMode::FindCharacterIndexByPath(Roster, FSoftObjectPath(Second)), 3);
	TestEqual(TEXT("An empty path is not found"),
		AASLobbyGameMode::FindCharacterIndexByPath(Roster, FSoftObjectPath()), INDEX_NONE);
	TestEqual(TEXT("A definition outside the roster is not found"),
		AASLobbyGameMode::FindCharacterIndexByPath(Roster, FSoftObjectPath(NotInRoster)), INDEX_NONE);
	TestEqual(TEXT("A missing roster is not found"),
		AASLobbyGameMode::FindCharacterIndexByPath(nullptr, FSoftObjectPath(Second)), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASPreferredCharacterFallbackTest,
	"ApocalypseSurvival.CharacterSelection.PreferredFallsBackToFirstPlayable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASPreferredCharacterFallbackTest::RunTest(const FString& Parameters)
{
	UASCharacterRoster* Roster = NewObject<UASCharacterRoster>();
	UASCharacterDefinition* Invalid = NewObject<UASCharacterDefinition>();
	UASCharacterDefinition* First = NewObject<UASCharacterDefinition>();
	UASCharacterDefinition* Second = NewObject<UASCharacterDefinition>();
	UASCharacterDefinition* NotInRoster = NewObject<UASCharacterDefinition>();
	First->CharacterClass = AASPlayerCharacter::StaticClass();
	Second->CharacterClass = AASPlayerCharacter::StaticClass();
	Roster->Characters = { nullptr, Invalid, First, Second };

	TestEqual(TEXT("A playable preferred character is kept"),
		AASLobbyGameMode::ResolveCharacterIndex(Roster,
			AASLobbyGameMode::FindCharacterIndexByPath(Roster, FSoftObjectPath(Second))), 3);
	TestEqual(TEXT("A preferred definition without a class falls back to the first playable character"),
		AASLobbyGameMode::ResolveCharacterIndex(Roster,
			AASLobbyGameMode::FindCharacterIndexByPath(Roster, FSoftObjectPath(Invalid))), 2);
	TestEqual(TEXT("A missing preferred definition falls back to the first playable character"),
		AASLobbyGameMode::ResolveCharacterIndex(Roster,
			AASLobbyGameMode::FindCharacterIndexByPath(Roster, FSoftObjectPath(NotInRoster))), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLocalSettingsRemembersCharacterTest,
	"ApocalypseSurvival.CharacterSelection.LocalSettingsRemembersCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASLocalSettingsRemembersCharacterTest::RunTest(const FString& Parameters)
{
	const UASLocalSettingsSaveGame* Settings = NewObject<UASLocalSettingsSaveGame>();
	TestTrue(TEXT("No character is remembered by default"), Settings->LastSelectedCharacter.IsNull());
	return true;
}

#endif
