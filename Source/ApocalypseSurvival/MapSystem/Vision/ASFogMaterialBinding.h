#pragma once

class AActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;

namespace ASFogMaterialBinding
{
	bool SupportsFog(const UMaterialInterface* Material);
	void Register(AActor& Owner, UMaterialInstanceDynamic& Material, bool bBypassFog = false);
}
