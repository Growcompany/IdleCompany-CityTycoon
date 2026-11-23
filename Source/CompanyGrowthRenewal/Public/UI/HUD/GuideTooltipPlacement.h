#pragma once

#include "CoreMinimal.h"
#include "Layout/SlateRect.h"

/**
 * 코치마크 말풍선의 꼬리 방향 = 대상이 툴팁의 어느 쪽에 있는가.
 * Up 이면 대상이 위에 있고 툴팁은 그 아래에 놓인다.
 */
enum class EGuideTooltipDir : uint8
{
	Up,
	Down,
	Left,
	Right,
};

/**
 * 클램프 전 원위치 — 방향별 배치 규칙의 단일 출처.
 * 배치와 "자리가 있는가" 판정이 이 한 벌을 공유해야 둘이 갈라지지 않는다.
 */
inline FVector2D ComputeGuideTooltipRawPosition(
	const FVector2D& AnchorCenter,
	const FVector2D& AnchorSize,
	const FVector2D& TipSize,
	EGuideTooltipDir Dir,
	float Gap)
{
	const FVector2D AnchorHalf = AnchorSize * 0.5f;

	// default: 를 쓰지 않는다 ― 방향이 늘면 -WarningsAsErrors 가 여기를 짚어주도록.
	FVector2D Pos = FVector2D::ZeroVector;
	switch (Dir)
	{
	case EGuideTooltipDir::Up:
		Pos = FVector2D(AnchorCenter.X - TipSize.X * 0.5f, AnchorCenter.Y + AnchorHalf.Y + Gap);
		break;
	case EGuideTooltipDir::Down:
		Pos = FVector2D(AnchorCenter.X - TipSize.X * 0.5f, AnchorCenter.Y - AnchorHalf.Y - Gap - TipSize.Y);
		break;
	case EGuideTooltipDir::Left:
		Pos = FVector2D(AnchorCenter.X + AnchorHalf.X + Gap, AnchorCenter.Y - TipSize.Y * 0.5f);
		break;
	case EGuideTooltipDir::Right:
		Pos = FVector2D(AnchorCenter.X - AnchorHalf.X - Gap - TipSize.X, AnchorCenter.Y - TipSize.Y * 0.5f);
		break;
	}
	return Pos;
}

/**
 * 대상 렉트 옆에 툴팁을 놓고 화면 안전 박스 안으로 클램프한다.
 *
 * ⚠ 아래꼬리(Down)는 툴팁 높이를 빼야 대상에 붙는다 — 높이를 모른 채 어림값으로 잡으면
 * 툴팁이 대상에서 떨어져 엉뚱한 곳에 뜬다. 호출자는 desired size 가 확정된 뒤(다음 틱) 부를 것.
 *
 * ⚠⚠ 이 클램프는 **앵커를 모른다.** 대상이 화면 가장자리에 있으면 툴팁이 안쪽으로 밀려
 * 자기가 가리키는 대상 위를 덮는다. 그래서 호출자는 먼저 ResolveGuideTooltipSide 로
 * 방향을 정하고 그 결과를 여기와 SetTail 양쪽에 넘겨야 한다.
 */
inline FVector2D ComputeGuideTooltipPosition(
	const FVector2D& AnchorCenter,
	const FVector2D& AnchorSize,
	const FVector2D& TipSize,
	EGuideTooltipDir Dir,
	const FVector2D& ScreenSize,
	float SafeMargin,
	float Gap)
{
	FVector2D Pos = ComputeGuideTooltipRawPosition(AnchorCenter, AnchorSize, TipSize, Dir, Gap);

	// 툴팁이 화면보다 크면 Max 가 SafeMargin 아래로 내려가므로 하한을 먼저 세운다(음수 좌표 방지)
	const FVector2D MaxPos = ScreenSize - FVector2D(SafeMargin, SafeMargin) - TipSize;
	Pos.X = FMath::Clamp(Pos.X, SafeMargin, FMath::Max(SafeMargin, MaxPos.X));
	Pos.Y = FMath::Clamp(Pos.Y, SafeMargin, FMath::Max(SafeMargin, MaxPos.Y));
	return Pos;
}

/**
 * 이 방향에 툴팁이 클램프 없이 들어가는가.
 *
 * 크기가 안전 영역에 들어오는지 확인한 뒤 배치 축을 본다. 미끄러짐 축의 화면 보정은 허용하고,
 * ComputeGuideTailOffset 이 꼬리를 대상 쪽으로 되돌려 보정한다. 보정 짝이 없는 건 배치 축뿐이고,
 * 그 축이 클램프되면 툴팁이 대상 위로 올라탄다.
 */
inline bool HasGuideTooltipRoom(
	EGuideTooltipDir Dir,
	const FVector2D& AnchorCenter,
	const FVector2D& AnchorSize,
	const FVector2D& TipSize,
	const FVector2D& ScreenSize,
	float SafeMargin,
	float Gap)
{
	if (TipSize.X <= 0. || TipSize.Y <= 0.
		|| TipSize.X > ScreenSize.X - SafeMargin * 2.f || TipSize.Y > ScreenSize.Y - SafeMargin * 2.f)
	{
		return false;
	}
	const FVector2D Raw = ComputeGuideTooltipRawPosition(AnchorCenter, AnchorSize, TipSize, Dir, Gap);
	const bool bVertical = (Dir == EGuideTooltipDir::Up || Dir == EGuideTooltipDir::Down);

	const double Start = bVertical ? Raw.Y : Raw.X;
	const double Extent = bVertical ? TipSize.Y : TipSize.X;
	const double Limit = bVertical ? ScreenSize.Y : ScreenSize.X;
	return Start >= SafeMargin && (Start + Extent) <= (Limit - SafeMargin);
}

/** 단계별 선호를 먼저 확인하고 말풍선 오른쪽→왼쪽→아래→위 순서로 화면 안의 첫 자리를 고른다. */
inline EGuideTooltipDir ResolveGuideTooltipSide(
	EGuideTooltipDir Preferred,
	const FVector2D& AnchorCenter,
	const FVector2D& AnchorSize,
	const FVector2D& TipSize,
	const FVector2D& ScreenSize,
	float SafeMargin,
	float Gap)
{
	const EGuideTooltipDir Directions[] = {Preferred, EGuideTooltipDir::Left, EGuideTooltipDir::Right,
		EGuideTooltipDir::Up, EGuideTooltipDir::Down};
	for (const EGuideTooltipDir Dir : Directions)
	{
		if (HasGuideTooltipRoom(Dir, AnchorCenter, AnchorSize, TipSize, ScreenSize, SafeMargin, Gap))
		{
			return Dir;
		}
	}
	return Preferred;
}

struct FGuideTooltipLayout
{
	FVector2D Position = FVector2D::ZeroVector;
	EGuideTooltipDir Direction = EGuideTooltipDir::Left;
	bool bFitsSafeArea = false;
};

/** 셰브론의 기존 콘텐츠 수집용이며 말풍선 위치 선택에는 쓰지 않는다. */
struct FGuideTooltipAvoid
{
	TArray<FSlateRect> Hard;
	TArray<FSlateRect> Soft;
	TArray<FSlateRect> SoftInk;
	TArray<FSlateRect> Controls;
	TArray<FSlateRect> TopInk;
	TArray<FSlateRect> TopControls;
};

/** 셰브론은 대상 자신을 감싼 묶음을 제외한다 ― 나머지를 Out 뒤에 붙인다(호출자가 배열을 재사용하도록 새 배열을 만들지 않는다). */
inline void AppendGuideTooltipNonAnchorOwners(const TArray<FSlateRect>& Rects, const FVector2D& AnchorCenter, TArray<FSlateRect>& Out)
{
	for (const FSlateRect& Rect : Rects)
	{
		if (!(AnchorCenter.X >= Rect.Left && AnchorCenter.X <= Rect.Right && AnchorCenter.Y >= Rect.Top && AnchorCenter.Y <= Rect.Bottom))
		{
			Out.Add(Rect);
		}
	}
}

/** 대상과의 간격을 유지하고 화면을 벗어난 교차축만 보정한다. 네 방향 모두 불가하면 숨길 수 있게 알린다. */
inline FGuideTooltipLayout ResolveGuideTooltipLayout(
	EGuideTooltipDir Preferred, const FVector2D& AnchorCenter, const FVector2D& AnchorSize,
	const FVector2D& TipSize, const FVector2D& ScreenSize, float SafeMargin, float Gap)
{
	const EGuideTooltipDir Dir = ResolveGuideTooltipSide(
		Preferred, AnchorCenter, AnchorSize, TipSize, ScreenSize, SafeMargin, Gap);
	FVector2D Pos = ComputeGuideTooltipRawPosition(AnchorCenter, AnchorSize, TipSize, Dir, Gap);
	const FVector2D MaxPos = ScreenSize - FVector2D(SafeMargin) - TipSize;
	if (Dir == EGuideTooltipDir::Up || Dir == EGuideTooltipDir::Down)
	{
		Pos.X = FMath::Clamp(Pos.X, double(SafeMargin), FMath::Max(double(SafeMargin), MaxPos.X));
	}
	else
	{
		Pos.Y = FMath::Clamp(Pos.Y, double(SafeMargin), FMath::Max(double(SafeMargin), MaxPos.Y));
	}
	return {Pos, Dir, HasGuideTooltipRoom(Dir, AnchorCenter, AnchorSize, TipSize, ScreenSize, SafeMargin, Gap)};
}

/**
 * 툴팁 안에서 꼬리가 놓일 오프셋(축 방향 시작점).
 *
 * ⚠ 클램프와 한 쌍이다 — 위 함수가 툴팁을 밀어 넣은 만큼 꼬리를 대상 쪽으로 되돌리지 않으면
 * 말풍선이 엉뚱한 데를 가리킨다. 비율 3종(2304~3120)을 한 트리로 커버하는 핵심.
 * 형태는 VaultGauge 의 ComputeFillTipOffset 과 같은 계열이다.
 */
inline float ComputeGuideTailOffset(
	float AnchorAlong,
	float TipStart,
	float TipExtent,
	float TailSize,
	float CornerInset)
{
	const float Ideal = AnchorAlong - TipStart - TailSize * 0.5f;
	const float MaxOffset = FMath::Max(CornerInset, TipExtent - CornerInset - TailSize);
	return FMath::Clamp(Ideal, CornerInset, MaxOffset);
}

/** 꼬리를 툴팁의 어느 모서리에 어떤 각도로 붙일지 ― Dir 하나에서 전부 파생된다. */
struct FGuideTailPlacement
{
	float Angle = 0.0f;                             // 기준(0도) = 위를 가리키는 삼각형
	FVector2D AnchorPoint = FVector2D::ZeroVector;  // 점 앵커 (Min==Max)
	FVector2D Alignment = FVector2D::ZeroVector;
	bool bAlongX = true;                            // Offset 을 X 에 실을지 Y 에 실을지
};

/**
 * ⚠ 교차축을 0 으로 고정하면 안 된다 ― 툴팁은 대상의 반대편에 놓이므로(Down 이면 대상 위,
 * Right 면 대상 왼쪽) 꼬리는 그 반대 모서리에 붙어야 한다. 앵커와 얼라인먼트를 함께 옮겨야
 * 네 방향 모두 해당 모서리에 밀착한 채 축 방향으로만 미끄러진다.
 * ComputeGuideTailOffset 이 시작 모서리 기준 값이라 부호를 뒤집을 필요는 없다.
 */
inline FGuideTailPlacement ResolveGuideTailPlacement(EGuideTooltipDir Dir)
{
	// default: 를 쓰지 않는다 ― 방향이 늘면 -WarningsAsErrors 가 여기를 짚어주도록.
	switch (Dir)
	{
	case EGuideTooltipDir::Up:    return { 0.0f,   FVector2D(0.0, 0.0), FVector2D(0.0, 0.0), true  };
	case EGuideTooltipDir::Down:  return { 180.0f, FVector2D(0.0, 1.0), FVector2D(0.0, 1.0), true  };
	case EGuideTooltipDir::Left:  return { 270.0f, FVector2D(0.0, 0.0), FVector2D(0.0, 0.0), false };
	case EGuideTooltipDir::Right: return { 90.0f,  FVector2D(1.0, 0.0), FVector2D(1.0, 0.0), false };
	}
	return {};
}
