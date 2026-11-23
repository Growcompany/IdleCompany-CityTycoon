#pragma once

#include "CoreMinimal.h"
#include "Containers/HashTable.h"
#include "Math/RandomStream.h"

// 본사 레벨업 「꼭대기까지 올라가기」 연출의 시간표와 움직임. 식은 시안 hq_levelup_v3/template.html 의 styleC()·commonUI()·makeImpactFx().
namespace HQTowerClimbFx
{
	constexpr float GroundY = 1010.f;
	constexpr float VirtualH = 1440.f;
	constexpr float TowerFrontW = 860.f;
	constexpr float FloorH = 112.f;
	constexpr float LobbyH = 260.f;
	constexpr float SideDepth = 206.f;
	constexpr float SkewDeg = 25.f;
	constexpr int32 ExistingFloors = 16;
	constexpr float SlotY = GroundY - LobbyH - ExistingFloors * FloorH;
	constexpr float CamArrivalY = 620.f;
	constexpr float CamTop = CamArrivalY - SlotY;
	constexpr float FinalScale = 0.30f;
	constexpr float TopPieceDropFrom = -1500.f;
	constexpr float DefaultClimbDur = 0.45f;
	constexpr float ClimbStart = 0.18f;
	constexpr float LetterGap = 0.045f;
	constexpr float LetterFall = 0.2f;
	constexpr float LetterDropFrom = -430.f;
	constexpr float TowerSquashAmp = 0.03f;
	constexpr float LetterSquashAmp = 0.14f;
	constexpr float ImpactShake = 12.f;
	constexpr float RollWindowH = 136.f;
	constexpr float RewardRise = 90.f;
	constexpr float SkyMaxOpacity = 0.96f;
	constexpr float ReduceMotionFade = 0.3f;
	// 입자 Scale·LengthScale 의 기준 — WBP 의 먼지는 이 지름, 불꽃은 이 길이로 저작한다.
	// 먼지 최대 지름(140×세기 1.9 = 266)보다 커야 렌더 배율이 1 을 넘지 않는다(확대 = 흐림).
	constexpr float DustRefSize = 280.f;
	constexpr float SparkRefLength = 64.f;

	struct FClimbTimeline
	{
		float ClimbStart = 0.f;
		float ClimbEnd = 0.f;
		float Impact = 0.f;
		float PullStart = 0.f;
		float PullEnd = 0.f;
		float TitleStart = 0.f;
		float LastLand = 0.f;
		float PlaqueIn = 0.f;
		float Roll = 0.f;
		float RewardsStart = 0.f;
		float TouchAt = 0.f;
	};

	struct FCameraPose { float OffsetY = 0.f; float Scale = 1.f; };
	struct FLetterPose { bool bVisible = false; float OffsetY = 0.f; float ScaleY = 1.f; };
	struct FFade { float Opacity = 0.f; float OffsetY = 0.f; };
	struct FRoll { float OldOffsetY = 0.f; float OldOpacity = 1.f; float NewOffsetY = 0.f; bool bNewVisible = false; };
	struct FBurst { float BloomOpacity = 0.f; float BloomScale = 1.f; float RingOpacity = 0.f; float RingScale = 1.f; };
	struct FStarPose { float Opacity = 0.f; float Scale = 0.f; float AngleDeg = 0.f; };
	// 먼지 Position = 중심, 불꽃 Position = 밝은 머리(오른쪽 가운데 피벗). 둘 다 Origin 과 같은 좌표계.
	struct FParticlePose
	{
		FVector2D Position = FVector2D::ZeroVector;
		float Scale = 1.f;
		float Opacity = 0.f;
		float AngleDeg = 0.f;
		float LengthScale = 1.f;
	};

	// 길이 0 구간(모든 시각을 0 으로 접은 시간표)은 끝 시각부터 1 로 본다.
	inline float Seg(float T, float A, float B)
	{
		if (B <= A) return T >= B ? 1.f : 0.f;
		return FMath::Clamp((T - A) / (B - A), 0.f, 1.f);
	}
	inline float InQ(float T) { return T * T; }
	inline float OutC(float T) { const float U = 1.f - T; return 1.f - U * U * U; }
	inline float InOutC(float T)
	{
		if (T < 0.5f) return 4.f * T * T * T;
		const float U = 2.f - 2.f * T;
		return 1.f - U * U * U * 0.5f;
	}
	inline float OutBack(float T, float S)
	{
		const float U = T - 1.f;
		return 1.f + (S + 1.f) * U * U * U + S * U * U;
	}

	// 착지 눌림 — 원래 크기를 넘지 않게 1 이하로만 흔들린다.
	inline float Squash(float SinceImpact, float Amp)
	{
		if (SinceImpact < 0.f) return 1.f;
		const float Wave = Amp * FMath::Exp(-SinceImpact * 15.f) * FMath::Cos(SinceImpact * 30.f);
		return 1.f - FMath::Max(0.f, Wave);
	}

	inline FClimbTimeline MakeTimeline(float ClimbDur, int32 LetterCount, bool bLetterByLetter)
	{
		ClimbDur = FMath::Max(ClimbDur, 0.f);
		FClimbTimeline TL;
		TL.ClimbStart = ClimbStart;
		TL.ClimbEnd = ClimbStart + ClimbDur;
		TL.Impact = TL.ClimbEnd + 0.24f;
		TL.PullStart = TL.Impact + 0.16f;
		TL.PullEnd = TL.Impact + 0.80f;
		TL.TitleStart = TL.Impact + 0.24f;
		TL.LastLand = TL.TitleStart + (bLetterByLetter ? FMath::Max(LetterCount - 1, 0) * LetterGap : 0.f) + LetterFall;
		TL.PlaqueIn = TL.Impact + 0.5f;
		TL.Roll = TL.Impact + 0.8f;
		TL.RewardsStart = TL.Impact + 0.92f;
		TL.TouchAt = TL.Impact + 1.8f;
		return TL;
	}

	// OffsetY 는 지면선 화면 가운데 피벗 기준 월드 이동(+ = 아래로), Scale 은 같은 피벗의 월드 배율.
	inline FCameraPose CameraAt(const FClimbTimeline& TL, float T)
	{
		if (T < TL.PullStart)
		{
			return { CamTop * InOutC(Seg(T, TL.ClimbStart, TL.ClimbEnd)), 1.f };
		}
		const float U = InOutC(Seg(T, TL.PullStart, TL.PullEnd));
		return { FMath::Lerp(CamTop, 0.f, U), FMath::Lerp(1.f, FinalScale, U) };
	}

	inline bool IsTopPieceVisible(const FClimbTimeline& TL, float T) { return T >= TL.ClimbEnd + 0.02f; }
	inline float TopPieceOffsetY(const FClimbTimeline& TL, float T)
	{
		return TopPieceDropFrom * (1.f - InQ(Seg(T, TL.ClimbEnd + 0.02f, TL.Impact)));
	}

	// Index 0~5 = 앞면 창 왼쪽부터, 6~7 = 옆면 창.
	inline float WindowAlpha(const FClimbTimeline& TL, float T, int32 Index)
	{
		const float Start = TL.Impact + 0.06f + Index * 0.05f;
		return Seg(T, Start, Start + 0.05f);
	}

	inline FVector2D Shake(float SinceImpact, float Amp)
	{
		if (SinceImpact < 0.f || SinceImpact > 0.45f) return FVector2D::ZeroVector;
		const float Decay = Amp * FMath::Exp(-SinceImpact * 12.f);
		return FVector2D(Decay * FMath::Sin(SinceImpact * 72.f), Decay * FMath::Cos(SinceImpact * 85.f));
	}

	inline FLetterPose LetterAt(const FClimbTimeline& TL, float T, int32 Index, bool bLetterByLetter)
	{
		const float Start = TL.TitleStart + Index * (bLetterByLetter ? LetterGap : 0.f);
		const float Land = Start + LetterFall;
		if (T < Start) return { false, LetterDropFrom, 1.f };
		if (T < Land) return { true, LetterDropFrom * (1.f - InQ(Seg(T, Start, Land))), 1.f };
		// 한꺼번에 떨어질 때는 시안대로 눌림을 0.09 로 줄인다.
		return { true, 0.f, Squash(T - Land, bLetterByLetter ? LetterSquashAmp : 0.09f) };
	}

	// 숫자가 넘어가는 0.18초 동안 8px 눌렸다 돌아온다.
	inline FFade PlaqueAt(const FClimbTimeline& TL, float T)
	{
		const float Rise = OutC(Seg(T, TL.PlaqueIn, TL.PlaqueIn + 0.3f));
		const float Bump = FMath::Max(0.f, FMath::Sin(FMath::Clamp((T - TL.Roll) / 0.18f, 0.f, 1.f) * UE_PI)) * 8.f;
		return { Rise, (1.f - Rise) * 90.f + Bump };
	}

	inline FFade RewardCardAt(const FClimbTimeline& TL, float T, int32 Index)
	{
		const float Start = TL.RewardsStart + Index * 0.08f;
		const float U = Seg(T, Start, Start + 0.3f);
		return { FMath::Clamp(U * 2.f, 0.f, 1.f), RewardRise * (1.f - OutBack(U, 1.6f)) };
	}

	inline FFade EyebrowAt(const FClimbTimeline& TL, float T)
	{
		const float U = OutC(Seg(T, TL.LastLand + 0.02f, TL.LastLand + 0.3f));
		return { U, (1.f - U) * -16.f };
	}

	// 옛 값은 창 위로, 새 값은 창 아래에서 올라온다(창 높이 RollWindowH 밖은 클립).
	inline FRoll RollAt(const FClimbTimeline& TL, float T)
	{
		const float U = Seg(T, TL.Roll, TL.Roll + 0.24f);
		const float E = OutBack(U, 1.3f);
		return { -RollWindowH * E, 1.f - U, RollWindowH * (1.f - E), U > 0.f };
	}

	// 마지막 글자 착지 펑 — 빛 번짐 0.45초, 고리 0.5초 안에 정리.
	inline FBurst BurstAt(const FClimbTimeline& TL, float T)
	{
		const float Since = T - TL.LastLand;
		FBurst Burst;
		Burst.BloomScale = 0.7f + 0.3f * OutC(FMath::Clamp(Since / 0.45f, 0.f, 1.f));
		Burst.RingScale = 0.5f + 0.5f * OutC(FMath::Clamp(Since / 0.5f, 0.f, 1.f));
		if (Since >= 0.f && Since < 0.45f)
		{
			Burst.BloomOpacity = (Since < 0.06f ? Since / 0.06f : 1.f - (Since - 0.06f) / 0.39f) * 0.85f;
		}
		if (Since >= 0.f && Since < 0.5f)
		{
			Burst.RingOpacity = 0.8f * FMath::Pow(1.f - Since / 0.5f, 1.3f);
		}
		return Burst;
	}

	inline bool GlossActive(const FClimbTimeline& TL, float T)
	{
		const float U = Seg(T, TL.LastLand + 0.12f, TL.LastLand + 0.55f);
		return U > 0.f && U < 1.f;
	}
	// 제목 줄 폭 비율로 본 광택 띠 위치. 글자 밖에서 들어와 밖으로 나간다.
	inline float GlossSweep01(const FClimbTimeline& TL, float T)
	{
		return FMath::Lerp(-0.25f, 1.25f, InOutC(Seg(T, TL.LastLand + 0.12f, TL.LastLand + 0.55f)));
	}

	inline FStarPose StarAt(const FClimbTimeline& TL, float T, int32 Index)
	{
		const float U = (T - (TL.LastLand + 0.3f + Index * 0.2f)) / 0.5f;
		if (U < 0.f || U > 1.f) return {};
		const float Pulse = FMath::Sin(U * UE_PI);
		return { Pulse, Pulse, U * 90.f };
	}

	inline float SkyOpacity(float T) { return SkyMaxOpacity * Seg(T, 0.f, 0.25f); }
	inline float CityOpacity(float T) { return OutC(Seg(T, 0.05f, 0.35f)); }

	inline float TouchOpacity(const FClimbTimeline& TL, float T)
	{
		if (T <= TL.TouchAt) return 0.f;
		const float Since = T - TL.TouchAt;
		return FMath::Clamp(Since / 0.3f, 0.f, 1.f) * (0.62f + 0.38f * (0.5f + 0.5f * FMath::Cos(Since * 3.f)));
	}

	inline bool IsIntroComplete(const FClimbTimeline& TL, float T) { return T >= TL.TouchAt; }

	constexpr uint32 DustSalt = 0x44555354u;
	constexpr uint32 SparkSalt = 0x53504B52u;

	// FRandomStream 은 LCG 라 시드가 1씩 늘면 첫 뽑기들도 등간격으로 늘어난다 — 번호마다 해시로 흩고 종류별로 다른 수열을 쓴다.
	inline FRandomStream ParticleStream(int32 Seed, int32 Index, uint32 KindSalt)
	{
		return FRandomStream(static_cast<int32>(::MurmurFinalize32(static_cast<uint32>(Seed * 101 + Index) ^ KindSalt)));
	}

	// 시안은 출발 지연 뒤 0.6초를 더 살지만, 늦게 출발한 조각도 착지 0.6초 안에 끝나게 남은 시간으로 나눈다.
	inline FParticlePose DustAt(int32 Index, float SinceImpact, const FVector2D& Origin, float ContactW, float Strength, int32 Seed)
	{
		constexpr float Life = 0.6f;
		const FRandomStream Rand = ParticleStream(Seed, Index, DustSalt);
		const float Side = Index % 2 ? 1.f : -1.f;
		const float Size = (70.f + Rand.GetFraction() * 70.f) * Strength;
		const double StartX = Origin.X + Side * ContactW * 0.5f * (0.55f + Rand.GetFraction() * 0.5f);
		const float Dist = (70.f + Rand.GetFraction() * 170.f) * Strength;
		const float Lift = 10.f + Rand.GetFraction() * 50.f;
		const float Delay = Rand.GetFraction() * 0.06f;
		FParticlePose Pose;
		const float U = (SinceImpact - Delay) / (Life - Delay);
		if (U < 0.f || U > 1.f) return Pose;
		const float E = OutC(U);
		// 시안은 왼쪽 위를 s*0.62 올려 두고 중심 배율을 걸므로 중심은 s*0.12 위.
		Pose.Position = FVector2D(StartX + Side * Dist * E, Origin.Y - Lift * E - Size * 0.12f);
		Pose.Scale = Size * (0.5f + 0.5f * E) / DustRefSize;
		Pose.Opacity = 0.8f * FMath::Pow(1.f - U, 1.4f);
		return Pose;
	}

	// Scale 은 1 고정(두께 불변), 줄어드는 건 길이(LengthScale)뿐.
	inline FParticlePose SparkAt(int32 Index, float SinceImpact, const FVector2D& Origin, float ContactW, float Strength, int32 Seed)
	{
		constexpr float Life = 0.42f;
		const FRandomStream Rand = ParticleStream(Seed, Index, SparkSalt);
		const float Angle = -170.f + Rand.GetFraction() * 160.f;
		const float Length = 26.f + Rand.GetFraction() * 34.f;
		const double StartX = Origin.X + (Rand.GetFraction() - 0.5f) * ContactW;
		const float Dist = (110.f + Rand.GetFraction() * 200.f) * Strength;
		const float Delay = Rand.GetFraction() * 0.04f;
		FParticlePose Pose;
		const float U = (SinceImpact - Delay) / (Life - Delay);
		if (U < 0.f || U > 1.f) return Pose;
		const float E = OutC(U);
		const float Rad = FMath::DegreesToRadians(Angle);
		Pose.Position = FVector2D(StartX + FMath::Cos(Rad) * Dist * E, Origin.Y + FMath::Sin(Rad) * Dist * E + 120.f * U * U);
		Pose.Opacity = FMath::Pow(1.f - U, 1.2f);
		Pose.AngleDeg = Angle;
		Pose.LengthScale = Length * (1.f - U * 0.55f) / SparkRefLength;
		return Pose;
	}

	enum class ETapResult : uint8 { Ignore, SkipToEnd, Close };

	constexpr float SkipCloseGuard = 0.25f;

	// 연출 중 첫 탭 = 끝 장면으로 건너뛰기. 건너뛴 직후의 연타(같은 프레임 포함)가 곧바로 닫지 않도록 잠깐 무시한다.
	inline ETapResult ResolveTap(float IntroTimer, float TouchAt, float LastSkipTime)
	{
		if (IntroTimer < TouchAt)
		{
			return ETapResult::SkipToEnd;
		}
		if (LastSkipTime >= 0.f && IntroTimer < FMath::Max(LastSkipTime, TouchAt) + SkipCloseGuard)
		{
			return ETapResult::Ignore;
		}
		return ETapResult::Close;
	}

	constexpr float ReducedSettleMargin = 10.f;

	// 정상 시간표를 구간 길이 그대로 과거로 통째로 민다 — 길이 0 구간(0 나누기)을 만들지 않고도 T=0 부터 모든 움직임이 끝나 있다.
	inline FClimbTimeline MakeReducedTimeline()
	{
		FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
		const float Shift = -(TL.TouchAt + ReducedSettleMargin);
		TL.ClimbStart += Shift;
		TL.ClimbEnd += Shift;
		TL.Impact += Shift;
		TL.PullStart += Shift;
		TL.PullEnd += Shift;
		TL.TitleStart += Shift;
		TL.LastLand += Shift;
		TL.PlaqueIn += Shift;
		TL.Roll += Shift;
		TL.RewardsStart += Shift;
		TL.TouchAt = ReduceMotionFade;
		return TL;
	}

	inline float ReducedFade(float T)
	{
		return Seg(T, 0.f, ReduceMotionFade);
	}

	// 모션 줄이기의 닫기 안내 — 다른 요소와 같은 0.3초 페이드로 나타나고, 그 뒤 맥동은 TouchOpacity 와 같다
	inline float ReducedTouchOpacity(const FClimbTimeline& TL, float T)
	{
		const float Since = FMath::Max(0.f, T - TL.TouchAt);
		return ReducedFade(T) * (0.62f + 0.38f * (0.5f + 0.5f * FMath::Cos(Since * 3.f)));
	}

	// 지붕 신호등(시안 beaconOn) — 착지 0.12초 뒤 켜지고 0.48초 동안 빛이 한 번 줄어든다.
	constexpr float BeaconOnDelay = 0.12f;
	constexpr float BeaconPulseDuration = 0.48f;
	// 빛 그림에 시안 알파 0.55 가 이미 구워져 있다
	constexpr float BeaconGlowOpacity = 1.f;
	// 맥동 끝 크기 = layout.json glow_scale_at_pulse1(2.384) 의 역수
	constexpr float BeaconGlowRestScale = 0.4195f;

	struct FBeaconPose
	{
		bool bOn = false;
		float GlowOpacity = 0.f;
		float GlowScale = 1.f;
	};

	inline FBeaconPose BeaconAt(const FClimbTimeline& TL, float T)
	{
		FBeaconPose Pose;
		const float OnAt = TL.Impact + BeaconOnDelay;
		if (T <= OnAt)
		{
			return Pose;
		}
		const float Pulse = 1.f - Seg(T, OnAt, OnAt + BeaconPulseDuration);
		Pose.bOn = true;
		Pose.GlowOpacity = BeaconGlowOpacity;
		Pose.GlowScale = FMath::Lerp(BeaconGlowRestScale, 1.f, Pulse);
		return Pose;
	}

	// 마지막 별(LastLand+0.3+2×0.2 에서 0.5초)이 닫기 가능 시각보다 늦게 끝난다 — 그 뒤부터 닫기 안내 맥동만 계산한다.
	constexpr float StarsEndAfterLand = 1.2f;

	inline float SettleAt(const FClimbTimeline& TL)
	{
		return FMath::Max(TL.TouchAt, TL.LastLand + StarsEndAfterLand);
	}

	// 다른 창에 덮였다 돌아온 시각 — 처음부터 다시 틀지 않고 끝 장면에서 이어 간다(이미 지났으면 그 자리).
	inline float ResumeTimeAfterCover(const FClimbTimeline& TL, float IntroTimer)
	{
		return FMath::Max(IntroTimer, SettleAt(TL));
	}
}
