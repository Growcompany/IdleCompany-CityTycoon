#pragma once

#include "CoreMinimal.h"
#include "Utils/GachaSparkSim.h"

// 보상 토스트 「A 펼침」 시간표와 움직임. 식은 시안 docs/05_UI/mockups/RewardToastMotion_2026-10-29/reward_toast_motion.html 의 planA().
// 선이 가운데서 뻗고 → 위아래로 벌어져 띠가 열리고 → 제목·칸이 올라와 붙는다. 퇴장은 내용이 위로 빠지고 띠가 한 줄로 접힌다.
// 크기는 1.0 을 넘지 않는다(R29) — 칸은 시작 크기에서 1.0 까지, 착지 눌림은 그 아래로만.
namespace RewardToastMotion
{
	// 시안 기준 시간(초). 실제 시간 = 기준 / Speed. 칸 사이 시간과 머무는 시간은 Speed 와 무관하다
	constexpr float LineDraw = 0.24f;
	constexpr float LineFadeIn = 0.08f;
	constexpr float OpenStart = 0.10f;
	constexpr float OpenDur = 0.30f;
	constexpr float BandFadeIn = 0.12f;
	constexpr float TitleStart = 0.26f;
	constexpr float DividerStart = 0.32f;
	constexpr float TitleDur = 0.30f;
	constexpr float TitleFadeIn = 0.18f;
	constexpr float TitleRise = 14.f;
	constexpr float DividerSlide = 24.f;
	constexpr float CardStart = 0.30f;
	constexpr float CardDur = 0.36f;
	constexpr float CardFadeIn = 0.14f;
	constexpr float CardOvershoot = 1.4f;
	constexpr float LiftDur = 0.18f;
	constexpr float LiftStep = 0.025f;
	constexpr float LiftRise = 14.f;
	constexpr float CloseStart = 0.10f;
	constexpr float CloseDur = 0.22f;
	constexpr float RetractStart = 0.28f;
	constexpr float RetractDur = 0.16f;
	constexpr float RuleThickness = 3.f;
	// 0 배율은 변환 행렬이 퇴화한다
	constexpr float MinScale = 1e-4f;

	struct FParams
	{
		float Speed = 1.f;
		float Stagger = 0.07f;
		float CardRise = 36.f;
		float CardStartScale = 0.90f;
		float CardLandSquash = 0.035f;
		float Hold = 2.2f;
		bool bCenterOut = false;
	};

	// 저작된 RenderTransform 위에 얹는 값 — Offset 은 더하고 Scale 은 곱한다
	struct FPose
	{
		float Opacity = 1.f;
		FVector2f Offset = FVector2f::ZeroVector;
		FVector2f Scale = FVector2f(1.f, 1.f);
	};

	struct FTimeline
	{
		float EnterEnd = 0.f;   // 마지막 칸이 자리 잡는 시각 = 머무름 시작
		float HoldEnd = 0.f;    // 퇴장 시작
		float Total = 0.f;      // 모두 사라지는 시각
		float SoundAt = 0.f;    // 첫 칸이 자리에 붙는 시각
	};

	struct FFrame
	{
		FPose BandBG;
		FPose RuleTop;
		FPose RuleBottom;
		FPose Title;
		FPose DividerL;
		FPose DividerR;
		TArray<FPose, TInlineAllocator<8>> Cards;
	};

	inline float Seg(float T, float T0, float D)
	{
		return D <= 0.f ? (T >= T0 ? 1.f : 0.f) : FMath::Clamp((T - T0) / D, 0.f, 1.f);
	}

	// 프로젝트 진입 곡선 (UI_VFX_SOURCEBOOK §2.5)
	inline float EaseEnter(float K) { return GachaFXMath::CubicBezier(K, .22f, 1.f, .36f, 1.f); }
	inline float EaseOutCubic(float K) { return 1.f - FMath::Cube(1.f - K); }
	inline float EaseOutExpo(float K) { return K >= 1.f ? 1.f : 1.f - FMath::Pow(2.f, -10.f * K); }
	inline float EaseInOutCubic(float K) { return K < .5f ? 4.f * K * K * K : 1.f - FMath::Cube(-2.f * K + 2.f) * .5f; }
	inline float EaseInOutSine(float K) { return -(FMath::Cos(UE_PI * K) - 1.f) * .5f; }
	inline float EaseOutBack(float K, float S)
	{
		const float C = S + 1.f;
		return 1.f + C * FMath::Cube(K - 1.f) + S * FMath::Square(K - 1.f);
	}

	// 올라오며 커지다가 착지 직후 살짝 눌렸다 복귀 — 두 항 모두 1.0 이하라 합도 1.0 을 넘지 않는다
	inline float CardScale(float K, const FParams& P)
	{
		const float Squash = K < .5f ? 0.f : FMath::Sin(UE_PI * (K - .5f) / .5f);
		return FMath::Lerp(P.CardStartScale, 1.f, EaseOutCubic(K)) - P.CardLandSquash * Squash;
	}

	// 가운데부터면 양옆 짝이 같은 순번이라 함께 나온다
	inline int32 CardRank(int32 Index, int32 Num, bool bCenterOut)
	{
		return bCenterOut ? FMath::FloorToInt(FMath::Abs(Index - (Num - 1) * .5f)) : Index;
	}

	inline float SpeedK(const FParams& P) { return 1.f / FMath::Max(P.Speed, KINDA_SMALL_NUMBER); }

	inline FTimeline MakeTimeline(const FParams& P, int32 NumCards)
	{
		const float K = SpeedK(P);
		FTimeline TL;
		TL.EnterEnd = FMath::Max((TitleStart + TitleDur) * K, (DividerStart + TitleDur) * K);
		if (NumCards > 0)
		{
			int32 MaxRank = 0;
			for (int32 i = 0; i < NumCards; ++i)
			{
				MaxRank = FMath::Max(MaxRank, CardRank(i, NumCards, P.bCenterOut));
			}
			TL.EnterEnd = FMath::Max(TL.EnterEnd, CardStart * K + MaxRank * P.Stagger + CardDur * K);
		}
		TL.HoldEnd = TL.EnterEnd + P.Hold;
		TL.Total = FMath::Max(TL.HoldEnd + (RetractStart + RetractDur) * K,
			TL.HoldEnd + LiftStep * K * (NumCards - 1) + LiftDur * K);
		TL.SoundAt = (CardStart + CardDur * .5f) * K;
		return TL;
	}

	inline FFrame RestFrame(int32 NumCards)
	{
		FFrame F;
		F.Cards.SetNum(NumCards);
		return F;
	}

	// BandHeight = 띠 레이아웃 높이 — 위아래 선이 가운데 한 줄에서 벌어지는 거리
	inline FFrame Sample(float T, const FParams& P, int32 NumCards, float BandHeight, const FTimeline& TL)
	{
		const float K = SpeedK(P);
		const float E0 = TL.HoldEnd;
		FFrame F = RestFrame(NumCards);

		float LineX = EaseOutExpo(Seg(T, 0.f, LineDraw * K));
		float LineO = Seg(T, 0.f, LineFadeIn * K);
		float Open = EaseEnter(Seg(T, OpenStart * K, OpenDur * K));
		if (T >= E0)
		{
			Open = 1.f - EaseInOutCubic(Seg(T, E0 + CloseStart * K, CloseDur * K));
			LineX = 1.f - EaseInOutCubic(Seg(T, E0 + RetractStart * K, RetractDur * K));
			LineO = 1.f - Seg(T, E0 + (RetractStart + RetractDur * .4f) * K, RetractDur * .6f * K);
		}
		const float Half = BandHeight * .5f - RuleThickness * .5f;
		for (FPose* Rule : { &F.RuleTop, &F.RuleBottom })
		{
			Rule->Scale.X = FMath::Max(LineX, MinScale);
			Rule->Opacity = LineO;
		}
		F.RuleTop.Offset.Y = Half * (1.f - Open);
		F.RuleBottom.Offset.Y = -Half * (1.f - Open);
		F.BandBG.Scale.Y = FMath::Max(Open, MinScale);
		F.BandBG.Opacity = Seg(T, OpenStart * K, BandFadeIn * K);

		const float TitleE = EaseEnter(Seg(T, TitleStart * K, TitleDur * K));
		const float DividerE = EaseEnter(Seg(T, DividerStart * K, TitleDur * K));
		F.Title.Opacity = EaseOutCubic(Seg(T, TitleStart * K, TitleFadeIn * K));
		F.Title.Offset.Y = TitleRise * (1.f - TitleE);
		F.DividerL.Opacity = F.DividerR.Opacity = EaseOutCubic(Seg(T, DividerStart * K, TitleFadeIn * K));
		F.DividerL.Offset.X = DividerSlide * (1.f - DividerE);
		F.DividerR.Offset.X = -DividerSlide * (1.f - DividerE);

		for (int32 i = 0; i < NumCards; ++i)
		{
			const float T0 = CardStart * K + CardRank(i, NumCards, P.bCenterOut) * P.Stagger;
			const float Q = Seg(T, T0, CardDur * K);
			FPose& Card = F.Cards[i];
			Card.Opacity = EaseOutCubic(Seg(T, T0, CardFadeIn * K));
			Card.Offset.Y = P.CardRise * (1.f - EaseOutBack(Q, CardOvershoot));
			Card.Scale = FVector2f(CardScale(Q, P));
		}

		if (T >= E0)
		{
			auto Lift = [&](FPose& Pose, float T0)
			{
				const float Q = Seg(T, T0, LiftDur * K);
				Pose.Opacity *= 1.f - Q;
				Pose.Offset.Y += -LiftRise * EaseInOutSine(Q);
			};
			Lift(F.Title, E0);
			Lift(F.DividerL, E0);
			Lift(F.DividerR, E0);
			for (int32 i = 0; i < NumCards; ++i)
			{
				Lift(F.Cards[i], E0 + LiftStep * K * i);
			}
		}
		return F;
	}
}
