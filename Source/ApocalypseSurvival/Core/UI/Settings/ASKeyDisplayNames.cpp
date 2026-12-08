#include "Core/UI/Settings/ASKeyDisplayNames.h"

FText FASKeyDisplayNames::GetKeyDisplayName(const FKey& Key)
{
	static const TMap<FKey, FText> Names = {
		{ EKeys::LeftMouseButton, NSLOCTEXT("ASKeyDisplayNames", "LeftMouseButton", "마우스 왼쪽") },
		{ EKeys::RightMouseButton, NSLOCTEXT("ASKeyDisplayNames", "RightMouseButton", "마우스 오른쪽") },
		{ EKeys::MiddleMouseButton, NSLOCTEXT("ASKeyDisplayNames", "MiddleMouseButton", "마우스 가운데") },
		{ EKeys::ThumbMouseButton, NSLOCTEXT("ASKeyDisplayNames", "ThumbMouseButton", "마우스 4번") },
		{ EKeys::ThumbMouseButton2, NSLOCTEXT("ASKeyDisplayNames", "ThumbMouseButton2", "마우스 5번") },
		{ EKeys::MouseScrollUp, NSLOCTEXT("ASKeyDisplayNames", "MouseScrollUp", "휠 위") },
		{ EKeys::MouseScrollDown, NSLOCTEXT("ASKeyDisplayNames", "MouseScrollDown", "휠 아래") },
		{ EKeys::SpaceBar, NSLOCTEXT("ASKeyDisplayNames", "SpaceBar", "스페이스") },
		{ EKeys::Enter, NSLOCTEXT("ASKeyDisplayNames", "Enter", "Enter") },
		{ EKeys::Tab, NSLOCTEXT("ASKeyDisplayNames", "Tab", "Tab") },
		{ EKeys::BackSpace, NSLOCTEXT("ASKeyDisplayNames", "BackSpace", "백스페이스") },
		{ EKeys::Escape, NSLOCTEXT("ASKeyDisplayNames", "Escape", "Esc") },
		{ EKeys::LeftShift, NSLOCTEXT("ASKeyDisplayNames", "LeftShift", "왼쪽 Shift") },
		{ EKeys::RightShift, NSLOCTEXT("ASKeyDisplayNames", "RightShift", "오른쪽 Shift") },
		{ EKeys::LeftControl, NSLOCTEXT("ASKeyDisplayNames", "LeftControl", "왼쪽 Ctrl") },
		{ EKeys::RightControl, NSLOCTEXT("ASKeyDisplayNames", "RightControl", "오른쪽 Ctrl") },
		{ EKeys::LeftAlt, NSLOCTEXT("ASKeyDisplayNames", "LeftAlt", "왼쪽 Alt") },
		{ EKeys::RightAlt, NSLOCTEXT("ASKeyDisplayNames", "RightAlt", "오른쪽 Alt") },
		{ EKeys::Up, NSLOCTEXT("ASKeyDisplayNames", "Up", "위 방향키") },
		{ EKeys::Down, NSLOCTEXT("ASKeyDisplayNames", "Down", "아래 방향키") },
		{ EKeys::Left, NSLOCTEXT("ASKeyDisplayNames", "Left", "왼쪽 방향키") },
		{ EKeys::Right, NSLOCTEXT("ASKeyDisplayNames", "Right", "오른쪽 방향키") }
	};
	if (const FText* Name = Names.Find(Key))
	{
		return *Name;
	}
	return Key.GetDisplayName();
}
