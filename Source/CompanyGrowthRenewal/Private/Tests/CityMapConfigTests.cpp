#include "Misc/AutomationTest.h"
#include "Data/CityMapConfig.h"
#include "Engine/Texture2D.h"

#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCityMapConfigMatchesTest,
	"CGR.CityMap.Projection.ConfigMatches",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::NonNullRHI)

bool FCGRCityMapConfigMatchesTest::RunTest(const FString& Parameters)
{
	const UCityMapConfig* Config = LoadObject<UCityMapConfig>(nullptr,
		TEXT("/Game/CompanyGrowth/Data/City/DA_CityMapConfig.DA_CityMapConfig"));
	if (!TestNotNull(TEXT("Authored city map config loads"), Config)) return false;
	TestTrue(TEXT("Authored maximum world bounds match the projection"),
		Config->WorldBounds.Max.Equals(FVector2D(54514.269, 35042.910), 1.0));
	TestTrue(TEXT("Authored minimum world bounds match the projection"),
		Config->WorldBounds.Min.Equals(FVector2D(-52948.418, -99285.448), 1.0));
	TestEqual(TEXT("SVG scale stays independent of expanded texture bounds"), Config->WorldUnitsPerMapUnit, 1.f / 0.0335f, 0.001f);
	UTexture2D* Texture = Config->MapTexture;
	if (!TestNotNull(TEXT("Base map hard reference resolves"), Texture)) return false;
#if WITH_EDITOR
	UTexture* TexturesToFinish[] = { Texture };
	FTextureCompilingManager::Get().FinishCompilation(TexturesToFinish);
#endif
	if (!TestTrue(TEXT("Base map has non-zero dimensions"), Texture->GetSizeX() > 0 && Texture->GetSizeY() > 0)) return false;
	const double TextureAspect = static_cast<double>(Texture->GetSizeX()) / Texture->GetSizeY();
	const FVector2D WorldSize = Config->WorldBounds.GetSize();
	if (!TestTrue(TEXT("Map world bounds have positive extent"), WorldSize.X > 0.0 && WorldSize.Y > 0.0)) return false;
	TestTrue(TEXT("Map artwork preserves its 4095/3276 aspect"), FMath::Abs(TextureAspect / (4095.0 / 3276.0) - 1.0) < 0.005);
	TestTrue(TEXT("Artwork matches the rotated world axes without stretching"), FMath::Abs(TextureAspect / (WorldSize.Y / WorldSize.X) - 1.0) < 0.005);
	return true;
}

#endif
