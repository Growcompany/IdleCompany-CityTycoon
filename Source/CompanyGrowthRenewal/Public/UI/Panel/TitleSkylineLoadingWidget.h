// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UI/Panel/LoadingWidget.h"
#include "Styling/SlateBrush.h"
#include "TitleSkylineLoadingWidget.generated.h"

class UImage;
class UWidget;

UENUM(BlueprintType)
enum class ETitleLogoVariant : uint8
{
	// 확정 로고 v7 — 연출이 끝나면 TitleLogo(UIE_TitleLogo) 로 바꿔 보여 준다
	Final UMETA(DisplayName = "Final (확정 v7)"),
	// D안 입체 빌딩 — 확정 텍스처가 없으므로 조각 묶음이 그대로 정지 로고가 된다
	Buildings3D UMETA(DisplayName = "Buildings3D (D안 입체 빌딩)"),
};

// 하늘 구름 한 장 — 배경 그림 좌표에 놓이고 왼쪽으로 흘러 화면 밖에서 반대편으로 돌아온다
USTRUCT()
struct FTitleSkyCloud
{
	GENERATED_BODY()

	// 시작 중심(배경 그림 UV)
	UPROPERTY(EditAnywhere)
	FVector2D CenterUV = FVector2D(0.5f, 0.1f);

	// 배경 그림 폭 대비 너비
	UPROPERTY(EditAnywhere, meta = (ClampMin = "0.001"))
	float WidthUV = 0.12f;

	// 세로 비율(1 = 그림 그대로) — 같은 구름 그림을 납작하게 눌러 다른 구름처럼 쓴다
	UPROPERTY(EditAnywhere, meta = (ClampMin = "0.1"))
	float HeightScale = 1.f;

	UPROPERTY(EditAnywhere, meta = (ClampMin = "0", ClampMax = "1"))
	float Opacity = 1.f;

	// 초당 이동(배경 그림 폭 비율)
	UPROPERTY(EditAnywhere)
	float SpeedUV = 0.01f;

	UPROPERTY(EditAnywhere)
	bool bFlip = false;
};

/**
 * 물 반짝임 층 — 짧은 흰 물결 줄이 생겼다 사라지며 천천히 흐른다.
 * 부모의 새·배처럼 맨 위에 그리면 로딩 문구와 진행 바를 덮으므로, 배경 바로 위 층에 따로 끼워 넣는다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UTitleWaterGlintLayer : public UUserWidget
{
	GENERATED_BODY()

public:
	// 그림 원점·크기는 이 층과 같은 로컬 공간(화면) 단위
	void SetFrame(const FVector2D& InArtOrigin, const FVector2D& InArtSize, float InTime, const FVector2D& InBandUV, float InStrength);

protected:
	virtual void NativeOnInitialized() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	FSlateBrush GlintBrush;
	FVector2D ArtOrigin = FVector2D::ZeroVector;
	FVector2D ArtSize = FVector2D::ZeroVector;
	FVector2D BandUV = FVector2D(0.825f, 0.99f);
	float Time = 0.f;
	float Strength = 1.f;
};

/**
 * 첫 부팅 로딩 화면의 스카이라인 변형.
 * 부팅 로직(비동기 로드·진행률·페이드·전환)은 ULoadingWidget 을 그대로 쓰고, 가운데 로고의 등장과 하늘·물 앰비언트를 더한다.
 * 로고는 배지를 나눈 조각 이미지(판·회사·키우기·벽돌)가 위 화면 밖에서 조금씩 겹쳐 떨어진다.
 * 조각은 감쇠 용수철로 빠르게 들어와 자리를 살짝 지나쳤다 돌아오는 반동 한 번으로 멈추고, 벽돌만 반 박자 늦게 붙는다.
 * 로딩 문구와 진행 바는 로고가 자리 잡은 뒤 나타난다.
 * 확정 로고는 다 붙으면 TitleLogo(UIE_TitleLogo)로 바꿔 두고, D안은 조각이 그대로 남는다.
 * 구름은 WBP 의 CloudA/B 에 같은 그림의 구름을 더해 SkyClouds 표대로 흐르고, 물 반짝임은 UTitleWaterGlintLayer 가 그린다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UTitleSkylineLoadingWidget : public ULoadingWidget
{
	GENERATED_BODY()

public:
	// AddToViewport 전에 부르면 첫 등장에, 그 뒤에 부르면 처음부터 다시 재생한다.
	void SetLogoVariant(ETitleLogoVariant InVariant);
	void ReplayIntro();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void TickClouds(float InDeltaTime) override;

	// 확정 로고의 연출이 끝난 뒤 남는 정지 로고 — 조각과 같은 상자에 놓인다
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> TitleLogo;

	// 확정 로고 조각 묶음(CanvasPanel) — 로고 상자 하나에 판·글자·벽돌이 배지 좌표로 겹쳐 있다
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> LogoClip;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> LogoPlate;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> LogoWordA;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> LogoWordB;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> LogoBrick;

	// 진행 바 뒤 트랙 — 로고가 자리 잡기 전에는 문구·진행 바와 함께 숨긴다
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> LoadingProgressTrack;

	// D안 조각 묶음 — 같은 상자·같은 구조. 없으면 D안을 골라도 확정 로고로 보인다.
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> LogoClipD;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> LogoPlateD;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> LogoWordAD;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> LogoWordBD;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> LogoBrickD;

	UPROPERTY(EditAnywhere, Category = "Loading|Intro")
	ETitleLogoVariant LogoVariant = ETitleLogoVariant::Final;

	// 첫 화면이 한 번 그려진 뒤 시작하도록 두는 대기(초)
	UPROPERTY(EditAnywhere, Category = "Loading|Intro", meta = (ClampMin = "0"))
	float IntroDelay = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Loading|Layout")
	FVector2D BackgroundCenterUV = FVector2D(0.5f, 0.65f);

	UPROPERTY(EditDefaultsOnly, Category = "Loading|Layout")
	FVector2D LogoCenterUV = FVector2D(0.5f, 0.38f);

	// 로고 폭 = min(화면 폭 × LogoWidthFraction, 화면 높이 × LogoCanvasAspect × LogoHeightFraction).
	// 높이 쪽을 더 크게 두어, 높이에 묶이는 가로로 긴 폰에서 로고가 PC 보다 작아 보이지 않게 한다.
	UPROPERTY(EditDefaultsOnly, Category = "Loading|Layout", meta = (ClampMin = "0.01"))
	float LogoWidthFraction = 0.44f;

	UPROPERTY(EditDefaultsOnly, Category = "Loading|Layout", meta = (ClampMin = "0.01"))
	float LogoHeightFraction = 0.48f;

	UPROPERTY(EditDefaultsOnly, Category = "Loading|Layout", meta = (ClampMin = "0.01"))
	float LogoCanvasAspect = 16.f / 9.f;

	UPROPERTY(EditDefaultsOnly, Category = "Loading|Layout", meta = (ClampMin = "0.01"))
	float LogoBadgeAspect = 984.f / 2280.f;

	UPROPERTY(EditDefaultsOnly, Category = "Loading|Layout", meta = (ClampMin = "0.01"))
	float LogoBadgeAspectD = 820.f / 1960.f;

	// 구름 표 — 앞 두 줄은 WBP 의 CloudA/B, 나머지는 같은 그림으로 만들어 같은 층에 넣는다.
	// 위쪽은 크고 빠르게, 지평선 쪽은 작고 느리게 두어 거리감을 낸다.
	UPROPERTY(EditDefaultsOnly, Category = "Loading|Ambient")
	TArray<FTitleSkyCloud> SkyClouds = MakeDefaultSkyClouds();

	// 물 반짝임이 생기는 세로 범위(배경 그림 높이 비율, 물가 아래)
	UPROPERTY(EditDefaultsOnly, Category = "Loading|Ambient")
	FVector2D WaterGlintBandUV = FVector2D(0.825f, 0.99f);

	UPROPERTY(EditDefaultsOnly, Category = "Loading|Ambient", meta = (ClampMin = "0"))
	float WaterGlintStrength = 1.f;

private:
	// 지금 움직이는 로고 묶음 — 확정 또는 D안 BindWidget 을 가리킨다(소유는 위젯 트리)
	struct FLogoParts
	{
		UWidget* Clip = nullptr;
		UImage* Plate = nullptr;
		UImage* WordA = nullptr;
		UImage* WordB = nullptr;
		UImage* Brick = nullptr;
	};

	// 조각 하나의 낙하 — Launch 초에 위 화면 밖에서 출발해 용수철로 제자리에 붙는다
	struct FPieceDrop
	{
		UImage* Piece = nullptr;
		float Launch = 0.f;
		float Duration = 0.5f;
		float Damping = 0.8f;
		float StartAngle = 0.f;
	};

	static TArray<FTitleSkyCloud> MakeDefaultSkyClouds();

	void BuildSkyLayers();
	void SelectLogoParts();
	void ResetIntro();
	void ApplyIntro(float T);
	void FinishIntro();
	void SetLoadingUIOpacity(float Opacity);
	void ApplyResponsiveLayout(const FVector2D& ViewportSize);
	void GetDrops(TArray<FPieceDrop, TInlineAllocator<4>>& OutDrops) const;
	void PoseFallingPiece(const FPieceDrop& Drop, float T);
	// 조각의 제자리 중심·반 크기(화면 단위)와 배지 → 화면 배율. 화면 크기를 아직 모르면 false.
	bool GetPieceLayout(const UImage* Piece, FVector2D& OutCenter, FVector2D& OutHalfSize, float& OutBadgeToScreen) const;

	FLogoParts Parts;
	// 확정 로고만 연출 뒤 TitleLogo 로 바꾼다 — D안은 조각이 그대로 남는다
	bool bRestOnBadge = true;
	float IntroClock = 0.f;
	// 벽돌이 처음 자리에 닿는 시각과 모든 움직임이 멈추는 시각(연출 초) — ResetIntro 에서 계산
	float BrickLandTime = 0.f;
	float IntroEndTime = 0.f;
	bool bIntroFinished = true;
	bool bConstructed = false;
	// 지난 틱의 위젯 크기(= 화면). 조각의 화면 밖 출발점을 이 크기로 잰다.
	FVector2D ScreenSize = FVector2D::ZeroVector;

	// SkyClouds 와 같은 순서 — 앞 두 장은 WBP 구름, 나머지는 BuildSkyLayers 가 만든 것
	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> SkyCloudImages;

	UPROPERTY(Transient)
	TObjectPtr<UTitleWaterGlintLayer> WaterGlints;

	// 배경 그림이 화면에 그려지는 원점·크기(로컬 단위) — 구름 흐름과 물 반짝임이 같은 그림 좌표를 쓴다
	FVector2D ArtOrigin = FVector2D::ZeroVector;
	FVector2D ArtDrawSize = FVector2D::ZeroVector;
	float SkyTime = 0.f;
};
