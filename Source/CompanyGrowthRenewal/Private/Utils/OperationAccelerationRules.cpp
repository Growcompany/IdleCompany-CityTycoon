#include "Utils/OperationAccelerationRules.h"

#include "Data/OperationData.h"

#include <cmath>

namespace OperationAccelerationRules
{
	FWindow Quote(
		const FOperationData& Operation,
		double SecondsPerTicket,
		bool bAllRemaining,
		double UndecayedRate,
		double PendingPayout)
	{
		FWindow Result;
		constexpr double MaxExactInteger = 9007199254740991.0; // 2^53 - 1
		constexpr double Ln2 = 0.69314718055994530942;
		constexpr double TwoPi = 6.28318530717958647693;
		constexpr double Period = 25.0;

		const double Total = static_cast<double>(Operation.TotalOperationTime);
		const double Start = static_cast<double>(Operation.ElapsedTime);
		const double HalfLifeFrac = static_cast<double>(Operation.HalfLifeFrac);
		const double Volatility = static_cast<double>(Operation.Volatility);
		if (!FMath::IsFinite(Total) || Total <= 0.0 || !FMath::IsFinite(Start) || Start < 0.0 || Start >= Total ||
			!FMath::IsFinite(SecondsPerTicket) || SecondsPerTicket <= 0.0 ||
			!FMath::IsFinite(UndecayedRate) || UndecayedRate < 0.0 ||
			!FMath::IsFinite(PendingPayout) || PendingPayout < 0.0 || PendingPayout >= 1.0 ||
			!FMath::IsFinite(HalfLifeFrac) || !FMath::IsFinite(Volatility) || Volatility < 0.0 || Volatility > 1.0)
		{
			return Result;
		}

		const double Remaining = Total - Start;
		const double Duration = bAllRemaining ? Remaining : FMath::Min(Remaining, SecondsPerTicket);
		const double TicketCount = bAllRemaining ? std::ceil(Remaining / SecondsPerTicket) : 1.0;
		if (!FMath::IsFinite(TicketCount) || TicketCount < 1.0 || TicketCount > static_cast<double>(MAX_int32))
		{
			return Result;
		}

		const double EffectiveHalfLife = FMath::Max(1.0, Total * (HalfLifeFrac > 0.0 ? HalfLifeFrac : 0.5));
		const double Decay = Ln2 / EffectiveHalfLife;
		const double DecayAtStart = std::exp(-Decay * Start);
		const double DecayOverWindow = std::exp(-Decay * Duration);
		const double BaseArea = -std::expm1(-Decay * Duration) / Decay;

		// Integrate exp(-Decay*t) * sin(2*pi*t/Period) without subtracting two large primitives.
		const double AngularRate = TwoPi / Period;
		const double StartPhase = std::fmod(AngularRate * Start, TwoPi);
		const double WindowPhase = std::fmod(AngularRate * Duration, TwoPi);
		const double OneMinusDampedCos = -std::expm1(-Decay * Duration) +
			DecayOverWindow * 2.0 * std::pow(std::sin(WindowPhase * 0.5), 2.0);
		const double DampedSin = DecayOverWindow * std::sin(WindowPhase);
		const double Denominator = Decay * Decay + AngularRate * AngularRate;
		const double CosArea = (Decay * OneMinusDampedCos + AngularRate * DampedSin) / Denominator;
		const double SinArea = (AngularRate * OneMinusDampedCos - Decay * DampedSin) / Denominator;
		const double OscillatingArea = std::sin(StartPhase) * CosArea + std::cos(StartPhase) * SinArea;
		const double Area = DecayAtStart * FMath::Max(0.0, BaseArea + Volatility * OscillatingArea);
		const double Gross = UndecayedRate * Area;
		const double Combined = Gross + PendingPayout;
		if (!FMath::IsFinite(Gross) || !FMath::IsFinite(Combined) || Gross < 0.0 || Combined > MaxExactInteger)
		{
			return Result;
		}

		const double WholePayout = std::floor(Combined);
		Result.bValid = true;
		Result.Seconds = Duration;
		Result.TicketCost = static_cast<int32>(TicketCount);
		Result.GrossRevenue = Gross;
		Result.Payout = static_cast<int64>(WholePayout);
		Result.PendingAfter = Combined - WholePayout;
		Result.NewElapsed = FMath::Min(Total, Start + Duration);
		Result.bCompletes = Result.NewElapsed >= Total;
		return Result;
	}

	FConfirmWindow ConfirmWindow(
		const FOperationData& Current,
		double SecondsPerTicket,
		bool bAllRemaining,
		int32 PaidTickets,
		double RequestElapsedSeconds,
		double RequestUndecayedRate,
		double RequestPendingPayout,
		double CurrentUndecayedRate)
	{
		FConfirmWindow Result;
		// 요청 경과는 운영 경과(float)를 그대로 옮긴 값이라, 진행이 없었으면 정확히 같다
		if (Current.ElapsedTime <= static_cast<float>(RequestElapsedSeconds))
		{
			FOperationData Basis = Current;
			Basis.ElapsedTime = static_cast<float>(RequestElapsedSeconds);
			Result.Window = Quote(Basis, SecondsPerTicket, bAllRemaining, RequestUndecayedRate, RequestPendingPayout);
			return Result;
		}
		Result.bRequoted = true;
		Result.Window = Quote(Current, SecondsPerTicket, bAllRemaining, CurrentUndecayedRate, Current.PendingPayout);
		if (Result.Window.bValid && Result.Window.TicketCost > PaidTickets)
		{
			Result.Window.bValid = false;
		}
		return Result;
	}
}
