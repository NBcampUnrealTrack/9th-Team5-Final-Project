#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Rewards/ASExperienceShare.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASExperienceShareAmountTest,
	"ApocalypseSurvival.Progression.ExperienceShare.ComputeSharedAmount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASExperienceShareAmountTest::RunTest(const FString& Parameters)
{
	const TArray<int32> DefaultPercentages = {100, 75, 60, 50};
	TestEqual(TEXT("One recipient receives full experience"),
		FASExperienceShare::ComputeSharedAmount(100, 1, DefaultPercentages), 100);
	TestEqual(TEXT("Two recipients receive 75 percent"),
		FASExperienceShare::ComputeSharedAmount(100, 2, DefaultPercentages), 75);
	TestEqual(TEXT("Three recipients receive 60 percent"),
		FASExperienceShare::ComputeSharedAmount(100, 3, DefaultPercentages), 60);
	TestEqual(TEXT("Four recipients receive 50 percent"),
		FASExperienceShare::ComputeSharedAmount(100, 4, DefaultPercentages), 50);
	TestEqual(TEXT("Counts beyond the array use its last percentage"),
		FASExperienceShare::ComputeSharedAmount(100, 8, DefaultPercentages), 50);
	TestEqual(TEXT("Fractional experience rounds up"),
		FASExperienceShare::ComputeSharedAmount(15, 2, DefaultPercentages), 12);
	TestEqual(TEXT("Positive base experience rounds up to at least one"),
		FASExperienceShare::ComputeSharedAmount(1, 3, DefaultPercentages), 1);
	TestEqual(TEXT("Zero base experience grants nothing"),
		FASExperienceShare::ComputeSharedAmount(0, 2, DefaultPercentages), 0);
	TestEqual(TEXT("No recipients grants nothing"),
		FASExperienceShare::ComputeSharedAmount(100, 0, DefaultPercentages), 0);
	TestEqual(TEXT("Empty percentages default to full experience"),
		FASExperienceShare::ComputeSharedAmount(100, 4, {}), 100);
	TestEqual(TEXT("Negative base experience grants nothing"),
		FASExperienceShare::ComputeSharedAmount(-1, 1, DefaultPercentages), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASExperienceShareRecipientTest,
	"ApocalypseSurvival.Progression.ExperienceShare.SelectNearRecipients",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASExperienceShareRecipientTest::RunTest(const FString& Parameters)
{
	const FVector Death(0.0, 0.0, 0.0);
	const FVector KillerAt(5000.0, 0.0, 0.0);
	const float Radius = 1000.0f;
	auto Make = [](double X, bool bAlive, bool bKiller)
	{
		FASExperienceShareCandidate Candidate;
		Candidate.Location = FVector(X, 0.0, 0.0);
		Candidate.bAlive = bAlive;
		Candidate.bIsKiller = bKiller;
		return Candidate;
	};

	// [0] killer far from the death, [1] near death, [2] near killer, [3] far from both, [4] dead near death
	TArray<FASExperienceShareCandidate> Candidates = {
		Make(5000.0, true, true), Make(500.0, true, false), Make(5800.0, true, false),
		Make(3000.0, true, false), Make(200.0, false, false) };
	TestEqual(TEXT("Killer, near-death and near-killer players are included; far and dead players are not"),
		FASExperienceShare::SelectNearRecipients(Candidates, Death, KillerAt, Radius, Radius), TArray<int32>({0, 1, 2}));

	TestEqual(TEXT("Player exactly on the radius boundary is included"),
		FASExperienceShare::SelectNearRecipients({Make(5000.0, true, true), Make(1000.0, true, false)},
			Death, KillerAt, Radius, Radius), TArray<int32>({0, 1}));
	TestEqual(TEXT("Player just outside both radii is excluded"),
		FASExperienceShare::SelectNearRecipients({Make(5000.0, true, true), Make(1001.0, true, false)},
			Death, KillerAt, Radius, Radius), TArray<int32>({0}));
	TestEqual(TEXT("A dead killer is still included"),
		FASExperienceShare::SelectNearRecipients({Make(9000.0, false, true)}, Death, KillerAt, Radius, Radius),
		TArray<int32>({0}));
	TestEqual(TEXT("Player in both radii is listed once"),
		FASExperienceShare::SelectNearRecipients({Make(5000.0, true, true), Make(3000.0, true, false)},
			Death, FVector(2500.0, 0.0, 0.0), 1000.0f, 1000.0f), TArray<int32>({0, 1}));
	TestEqual(TEXT("Zero radii leave only the killer"),
		FASExperienceShare::SelectNearRecipients({Make(5000.0, true, true), Make(1.0, true, false)},
			Death, KillerAt, 0.0f, 0.0f), TArray<int32>({0}));
	return true;
}

#endif
