#include "Core/UI/ASPlayerAvatarSubsystem.h"

#include "Engine/Texture2D.h"
#include "GameFramework/PlayerState.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#if AS_WITH_STEAM_AVATARS
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END
#endif

UTexture2D* UASPlayerAvatarSubsystem::GetProfilePicture(const APlayerState* Player)
{
#if AS_WITH_STEAM_AVATARS
	if (!Player || !Player->GetUniqueId().IsValid() || Player->GetUniqueId()->GetType() != FName(TEXT("STEAM"))) return nullptr;
	const IOnlineSubsystem* Online = Online::GetSubsystem(Player->GetWorld());
	if (!Online || Online->GetSubsystemName() != FName(TEXT("STEAM"))) return nullptr;
	const FString Id = Player->GetUniqueId()->ToString();
	if (const auto* Cached = Pictures.Find(Id)) return Cached->Get();
	const double Now = FPlatformTime::Seconds();
	if (Now < RetryAfter.FindRef(Id)) return nullptr;
	RetryAfter.Add(Id, Now + 2.0);
	ISteamFriends* Friends = SteamFriends();
	ISteamUtils* Utils = SteamUtils();
	if (!Friends || !Utils) return nullptr;
	const CSteamID SteamId(FCString::Strtoui64(*Id, nullptr, 10));
	if (!SteamId.IsValid()) return nullptr;
	Friends->RequestUserInformation(SteamId, false);
	const int Handle = Friends->GetMediumFriendAvatar(SteamId);
	uint32 Width = 0, Height = 0;
	if (Handle <= 0 || !Utils->GetImageSize(Handle, &Width, &Height) || Width == 0 || Height == 0 || Width > 512 || Height > 512) return nullptr;
	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Width * Height * 4);
	if (!Utils->GetImageRGBA(Handle, Pixels.GetData(), Pixels.Num())) return nullptr;
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_R8G8B8A8);
	if (!Texture) return nullptr;
	Texture->SRGB = true;
	Texture->NeverStream = true;
	auto& Bulk = Texture->GetPlatformData()->Mips[0].BulkData;
	void* Destination = Bulk.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Destination, Pixels.GetData(), Pixels.Num());
	Bulk.Unlock();
	Texture->UpdateResource();
	Pictures.Add(Id, Texture);
	return Texture;
#else
	return nullptr;
#endif
}
