#include "Core/Rewards/ASExperienceShareSettings.h"

UASExperienceShareSettings::UASExperienceShareSettings()
	: KillLocationShareRadius(1500.0f)
	, KillerShareRadius(1500.0f)
{
	SharePercentByRecipientCount.Add(100);
	SharePercentByRecipientCount.Add(75);
	SharePercentByRecipientCount.Add(60);
	SharePercentByRecipientCount.Add(50);
}
