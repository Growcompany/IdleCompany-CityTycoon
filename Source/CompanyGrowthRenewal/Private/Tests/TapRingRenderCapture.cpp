#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "UI/Element/Effects/TapRingWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"

// 익명 ns 금지 — 유니티 TU 병합 시 재정의 충돌 (DamageNumberRenderCapture.cpp 과 같은 규약)
namespace TapRingRenderCapture
{
	// 1600×900 화면 = UI 단위 2560×1440 (DPI 배율 = 화면 높이 / 1440)
	static constexpr int32 FrameWidth = 1600;
	static constexpr int32 FrameHeight = 900;
	static constexpr float LayoutScale = FrameHeight / 1440.f;

	// 시안 비교 격자와 같은 자리 — 밝은 바닥(흰 책상·연두 잔디)과 어두운 바닥(마루·도로)
	struct FSpot
	{
		const TCHAR* Label;
		const TCHAR* Background;
		float U;
		float V;
	};
	static const FSpot Spots[] = {
		{ TEXT("office_desk"),  TEXT("office.jpg"), 0.60f, 0.77f  },
		{ TEXT("office_floor"), TEXT("office.jpg"), 0.64f, 0.52f  },
		{ TEXT("city_road"),    TEXT("city.jpg"),   0.28f, 0.667f },
		{ TEXT("city_grass"),   TEXT("city.jpg"),   0.55f, 0.78f  },
	};
	// 누른 뒤 지난 시간(초) — 번쩍임, 가장 진한 순간, 퍼지는 중, 사라지는 중
	static const float Times[] = { 0.03f, 0.10f, 0.20f, 0.30f };

	static FString BackgroundPath(const TCHAR* FileName)
	{
		return FPaths::ProjectDir() / TEXT("docs/05_UI/mockups/TapFeedback_2026-11-18") / FileName;
	}

	static FString CaptureDirectory()
	{
		return FPaths::ProjectSavedDir() / TEXT("TapRingCapture");
	}

	// DeltaTime 마지막 패스에서 위젯이 그만큼 틱한 뒤 그려진다 — 앞 두 패스는 레이아웃만 세운다
	static bool DrawToImage(const TSharedRef<SWidget>& Widget, float LastDeltaTime, FImage& OutImage)
	{
		FWidgetRenderer Renderer(true);
		// raw target(false) — true target 은 하드웨어 sRGB 쓰기를 켜서 Slate 셰이더 감마와 겹친다
		TStrongObjectPtr<UTextureRenderTarget2D> Target(
			FWidgetRenderer::CreateTargetFor(FVector2D(FrameWidth, FrameHeight), TF_Bilinear, false));
		if (!Target.IsValid())
		{
			return false;
		}
		const FVector2D DrawSize(FrameWidth, FrameHeight);
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			Renderer.DrawWidget(Target.Get(), Widget, LayoutScale, DrawSize, Pass == 2 ? LastDeltaTime : 0.f);
			FlushRenderingCommands();
		}
		if (!FImageUtils::GetRenderTargetImage(Target.Get(), OutImage) || OutImage.Format != ERawImageFormat::BGRA8)
		{
			return false;
		}
		// FWidgetRenderer(true) 는 linear 로 태그된 타겟에 이미 감마 인코딩된 바이트를 써 둔다
		OutImage.GammaSpace = EGammaSpace::sRGB;
		return true;
	}

	static bool SavePNG(const FImage& Image, const FString& Path)
	{
		TArray64<uint8> Bytes;
		return FImageUtils::CompressImage(Bytes, TEXT("png"), Image) && FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	// 배경만 그린 판과 달라진 픽셀의 수와 그 경계 상자 중심 — 링이 실제로, 누른 자리에 그려졌는지 본다
	static int32 DiffAgainst(const FImage& Frame, const FImage& Base, FVector2D& OutCenter)
	{
		TArrayView64<const FColor> A = Frame.AsBGRA8();
		TArrayView64<const FColor> B = Base.AsBGRA8();
		int32 Count = 0;
		int32 MinX = MAX_int32, MinY = MAX_int32, MaxX = MIN_int32, MaxY = MIN_int32;
		for (int64 i = 0; i < A.Num() && i < B.Num(); ++i)
		{
			const int32 Delta = FMath::Abs(A[i].R - B[i].R) + FMath::Abs(A[i].G - B[i].G) + FMath::Abs(A[i].B - B[i].B);
			if (Delta > 24)
			{
				const int32 X = static_cast<int32>(i % Frame.SizeX);
				const int32 Y = static_cast<int32>(i / Frame.SizeX);
				MinX = FMath::Min(MinX, X); MaxX = FMath::Max(MaxX, X);
				MinY = FMath::Min(MinY, Y); MaxY = FMath::Max(MaxY, Y);
				++Count;
			}
		}
		OutCenter = Count > 0 ? FVector2D((MinX + MaxX) * 0.5f, (MinY + MaxY) * 0.5f) : FVector2D::ZeroVector;
		return Count;
	}
}

// 탭 링(UTapRingWidget)을 실제 Slate 경로로 도시·사무실 스크린샷 위에 그려 시간별로 저장한다.
// 판정이 아니라 **눈으로 볼 그림을 만드는** 하네스다 — 자동 단언은 "누른 자리에 무언가 그려졌다" 까지만 한다.
// 링 위젯이 TableManager(RingGlow 텍스처)를 쓰므로 플레이 월드가 필요하다 → -game 스탠드얼론에서 실행.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTapRingRenderCapture, "CGR.Tools.TapRingRenderCapture",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FTapRingRenderCapture::RunTest(const FString& Parameters)
{
	using namespace TapRingRenderCapture;

	UWorld* PlayWorld = nullptr;
	if (GEngine != nullptr)
	{
		for (EWorldType::Type Wanted : { EWorldType::PIE, EWorldType::Game })
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == Wanted && Context.World() != nullptr)
				{
					PlayWorld = Context.World();
					break;
				}
			}
			if (PlayWorld != nullptr)
			{
				break;
			}
		}
	}
	UGameInstance* GameInstance = PlayWorld != nullptr ? PlayWorld->GetGameInstance() : nullptr;
	if (GameInstance == nullptr)
	{
		AddError(TEXT("플레이 월드가 없습니다 — -game 스탠드얼론으로 띄운 뒤 실행해야 합니다"));
		return false;
	}

	if (GShaderCompilingManager != nullptr)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}

	const FString Directory = CaptureDirectory();
	IFileManager::Get().MakeDirectory(*Directory, true);

	TMap<FString, TStrongObjectPtr<UTexture2D>> Backgrounds;
	for (const FSpot& Spot : Spots)
	{
		if (Backgrounds.Contains(Spot.Background))
		{
			continue;
		}
		UTexture2D* Tex = FImageUtils::ImportFileAsTexture2D(BackgroundPath(Spot.Background));
		if (!TestNotNull(FString::Printf(TEXT("배경 %s 로드"), Spot.Background), Tex))
		{
			return false;
		}
		Backgrounds.Add(Spot.Background, TStrongObjectPtr<UTexture2D>(Tex));
	}

	for (const FSpot& Spot : Spots)
	{
		FSlateBrush BackgroundBrush;
		BackgroundBrush.SetResourceObject(Backgrounds[Spot.Background].Get());
		BackgroundBrush.ImageSize = FVector2D(FrameWidth, FrameHeight);

		FImage Base;
		if (!TestTrue(FString::Printf(TEXT("%s: 배경만 렌더"), Spot.Label),
			DrawToImage(SNew(SImage).Image(&BackgroundBrush), 0.f, Base)))
		{
			continue;
		}

		const FVector2D PressPixel(Spot.U * FrameWidth, Spot.V * FrameHeight);
		for (const float Seconds : Times)
		{
			TStrongObjectPtr<UTapRingWidget> Ring(
				CreateWidget<UTapRingWidget>(GameInstance, UTapRingWidget::StaticClass()));
			if (!TestTrue(FString::Printf(TEXT("%s: 링 위젯 생성"), Spot.Label), Ring.IsValid()))
			{
				continue;
			}
			// 오프스크린 렌더의 절대좌표 = 렌더 타깃 픽셀
			Ring->SpawnRing(PressPixel);

			const TSharedRef<SWidget> Composite = SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SImage).Image(&BackgroundBrush)]
				+ SOverlay::Slot()[Ring->TakeWidget()];

			FImage Frame;
			const FString ShotName = FString::Printf(TEXT("%s_t%03d"), Spot.Label, FMath::RoundToInt(Seconds * 1000.f));
			if (!TestTrue(FString::Printf(TEXT("%s: 렌더"), *ShotName), DrawToImage(Composite, Seconds, Frame)))
			{
				continue;
			}

			FVector2D Center;
			const int32 Changed = DiffAgainst(Frame, Base, Center);
			TestTrue(FString::Printf(TEXT("%s: 링이 그려졌다 (바뀐 픽셀 %d)"), *ShotName, Changed), Changed > 200);
			// 반지름이 커질수록 상자 중심은 누른 점에 수렴한다 — 그림자가 아래로 2단위 내려가 있어 몇 픽셀 여유를 둔다
			TestTrue(FString::Printf(TEXT("%s: 누른 자리에 그려졌다 (중심 %.0f,%.0f / 누른 점 %.0f,%.0f)"),
				*ShotName, Center.X, Center.Y, PressPixel.X, PressPixel.Y),
				Changed > 0 && FVector2D::Distance(Center, PressPixel) < 8.f);

			const FString Path = Directory / (ShotName + TEXT(".png"));
			if (TestTrue(FString::Printf(TEXT("%s: PNG 저장"), *ShotName), SavePNG(Frame, Path)))
			{
				AddInfo(FString::Printf(TEXT("저장: %s"), *Path));
			}
		}
	}
	return true;
}

#endif
