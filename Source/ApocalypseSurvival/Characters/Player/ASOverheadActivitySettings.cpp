#include "Characters/Player/ASOverheadActivitySettings.h"

#include "Characters/Player/UI/ASOverheadActivityWidget.h"

UASOverheadActivitySettings::UASOverheadActivitySettings()
{
	WidgetClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Core/UI/World/WBP_OverheadActivity.WBP_OverheadActivity_C"));
}
