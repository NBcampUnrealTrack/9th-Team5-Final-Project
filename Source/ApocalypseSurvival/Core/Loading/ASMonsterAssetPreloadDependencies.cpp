#include "Core/Loading/ASMonsterAssetPreloadDependencies.h"

#include "Algo/AnyOf.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Blueprint/BlueprintSupport.h"
#include "Containers/Set.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"

namespace
{
	constexpr int32 MaxSoftDependencyDepth = 2;

	FSoftObjectPath GetRuntimeAssetPath(const FAssetData& Asset)
	{
		FString GeneratedClassPath;
		if (Asset.GetTagValue(FBlueprintTags::GeneratedClassPath, GeneratedClassPath) && !GeneratedClassPath.IsEmpty())
		{
			// The Blueprint editor object is stripped in a cook. Retain the class that the game will use.
			return FSoftObjectPath(FPackageName::ExportTextPathToObjectPath(GeneratedClassPath));
		}
		return Asset.GetSoftObjectPath();
	}
}

void ASMonsterAssetPreload::GatherDependencies(IAssetRegistry& Registry, TConstArrayView<FSoftObjectPath> Roots,
	TArray<FSoftObjectPath>& OutAssets)
{
	using namespace UE::AssetRegistry;

	TSet<FSoftObjectPath> Assets;
	TSet<FName> VisitedPackages;
	TArray<FName> PackagesAtDepth[MaxSoftDependencyDepth + 1];
	for (const FSoftObjectPath& Path : Roots)
	{
		if (!Path.IsNull())
		{
			Assets.Add(Path);
			PackagesAtDepth[0].Add(Registry.GetRedirectedObjectPath(Path).GetLongPackageFName());
		}
	}

	TArray<FAssetData> PackageAssets;
	TArray<FAssetDependency> Dependencies;
	for (int32 SoftDepth = 0; SoftDepth <= MaxSoftDependencyDepth; ++SoftDepth)
	{
		// Exhaust each hard-dependency closure first, so a package reached through several paths
		// is always visited with the largest remaining soft-dependency budget.
		TArray<FName>& Packages = PackagesAtDepth[SoftDepth];
		for (int32 Index = 0; Index < Packages.Num(); ++Index)
		{
			const FName PackageName = Packages[Index];
			bool bAlreadyVisited = false;
			VisitedPackages.Add(PackageName, &bAlreadyVisited);
			if (PackageName.IsNone() || bAlreadyVisited)
			{
				continue;
			}
			const FString PackagePath = PackageName.ToString();
			if (FPackageName::IsScriptPackage(PackagePath) || FPackageName::IsMemoryPackage(PackagePath))
			{
				continue;
			}
			PackageAssets.Reset();
			Registry.GetAssetsByPackageName(PackageName, PackageAssets, /* bIncludeOnlyOnDiskAssets */ true);
			if (Algo::AnyOf(PackageAssets, [](const FAssetData& Asset)
			{
				return Asset.HasAnyPackageFlags(PKG_ContainsMap) || Asset.AssetClassPath == UWorld::StaticClass()->GetClassPathName();
			}))
			{
				continue;
			}
			for (const FAssetData& Asset : PackageAssets)
			{
				if (Asset.IsTopLevelAsset() && !Asset.IsRedirector())
				{
					Assets.Add(GetRuntimeAssetPath(Asset));
				}
			}

			Dependencies.Reset();
			Registry.GetDependencies(FAssetIdentifier(PackageName), Dependencies, EDependencyCategory::Package, EDependencyQuery::Game);
			for (const FAssetDependency& Dependency : Dependencies)
			{
				const int32 NextDepth = SoftDepth + (EnumHasAnyFlags(Dependency.Properties, EDependencyProperty::Hard) ? 0 : 1);
				if (NextDepth <= MaxSoftDependencyDepth && !VisitedPackages.Contains(Dependency.AssetId.PackageName))
				{
					PackagesAtDepth[NextDepth].Add(Dependency.AssetId.PackageName);
				}
			}
		}
	}
	Assets.Remove(FSoftObjectPath());
	OutAssets = Assets.Array();
	OutAssets.Sort(FSoftObjectPathLexicalLess());
}
