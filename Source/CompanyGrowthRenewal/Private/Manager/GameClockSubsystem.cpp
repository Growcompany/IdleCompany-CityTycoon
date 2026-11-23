#include "Manager/GameClockSubsystem.h"
#include "Utils/CGTimerUtils.h"
#include "Data/GameClockRules.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"
#include "Global/CGDevSettings.h"
#include "Manager/PlayerSessionSubsystem.h"
#include "Misc/CoreDelegates.h"
#include "Utils/CloudHttp.h"

DEFINE_LOG_CATEGORY_STATIC(LogGameClock, Log, All);

void UGameClockSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 샘플 출처는 Firebase 응답 봉투의 serverTime 하나뿐이다 ― 첫 샘플은 로그인 직후 /auth/exchange 응답이 준다
	FCloudHttp::OnServerTimeObserved().AddUObject(this, &UGameClockSubsystem::HandleCloudServerTime);
	ForegroundHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddUObject(
		this, &UGameClockSubsystem::HandleAppHasEnteredForeground);

	GetGameInstance()->GetTimerManager().SetTimer(
		PollHandle, FTimerDelegate::CreateUObject(this, &UGameClockSubsystem::Poll), PollIntervalSeconds, true);
	if (UCGDevSettings::IsOfflineMode())
	{
		Poll();
	}
}

void UGameClockSubsystem::Deinitialize()
{
	// 정적 훅은 게임 인스턴스보다 오래 산다 ― 해제하지 않으면 PIE 재시작 뒤 죽은 시계로 방송된다
	FCloudHttp::OnServerTimeObserved().RemoveAll(this);
	FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(ForegroundHandle);
	ForegroundHandle.Reset();
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->ClearTimer(PollHandle);
	}
	Super::Deinitialize();
}

bool UGameClockSubsystem::IsServerTimeValid() const
{
	// 개발용 로컬 모드에서만 기기 시간을 게임 진행 기준으로 사용한다.
	if (UCGDevSettings::IsOfflineMode())
	{
		return true;
	}
	return IsSampleFreshAt(FPlatformTime::Seconds());
}

bool UGameClockSubsystem::IsSampleFreshAt(double NowPlatformSeconds) const
{
	// 버린 샘플도 "서버와 통신 중"이라는 근거라 기준은 마지막 채택이 아니라 마지막 샘플이다
	return bSynced && (NowPlatformSeconds - PlatformSecondsAtLastSample) < static_cast<double>(SyncStaleSeconds);
}

int64 UGameClockSubsystem::ExtrapolateUnixAt(double NowPlatformSeconds) const
{
	return ServerUnixAtSync + static_cast<int64>(NowPlatformSeconds - PlatformSecondsAtSync);
}

int64 UGameClockSubsystem::GetServerNowUnix() const
{
	int64 Base = FDateTime::UtcNow().ToUnixTimestamp();
	if (bSynced)
	{
		Base = ExtrapolateUnixAt(FPlatformTime::Seconds());
	}
#if !UE_BUILD_SHIPPING
	Base += DebugOffsetSeconds;
#endif
	return Base;
}

FString UGameClockSubsystem::GetDayKey() const
{
	return FGameClockRules::DayKeyFromUnix(GetServerNowUnix());
}

FString UGameClockSubsystem::GetWeekKey() const
{
	return FGameClockRules::WeekKeyFromUnix(GetServerNowUnix());
}

int64 UGameClockSubsystem::GetSecondsUntilDayRoll() const
{
	return FGameClockRules::SecondsUntilNextDayKst(GetServerNowUnix());
}

int64 UGameClockSubsystem::GetSecondsUntilWeekRoll() const
{
	return FGameClockRules::SecondsUntilNextWeekKst(GetServerNowUnix());
}

int32 UGameClockSubsystem::GetHourKst() const
{
	return FGameClockRules::HourKst(GetServerNowUnix());
}

FDateTime UGameClockSubsystem::GetEconomyNowUtc() const
{
	return EconomyNowAt(FPlatformTime::Seconds());
}

FDateTime UGameClockSubsystem::GetEconomyNowUtcFor(const UGameInstance* GameInstance)
{
	const UGameClockSubsystem* Clock = GameInstance ? GameInstance->GetSubsystem<UGameClockSubsystem>() : nullptr;
	return Clock ? Clock->GetEconomyNowUtc() : FDateTime::UtcNow();
}

bool UGameClockSubsystem::IsEconomyTimeUnverified() const
{
	if (UCGDevSettings::IsOfflineMode())
	{
		return false;
	}
	return !bSynced || bEconomyAwaitingSample;
}

bool UGameClockSubsystem::IsOfflineGapUnsettled() const
{
	if (UCGDevSettings::IsOfflineMode())
	{
		return false;
	}
	if (IsEconomyTimeUnverified())
	{
		return true;
	}
	// 시각은 맞췄어도 그 공백의 오프라인 초(채광 보너스·공장 효율 보정)가 아직 오지 않았다
	const UGameInstance* GI = GetGameInstance();
	const UPlayerSessionSubsystem* Session = GI ? GI->GetSubsystem<UPlayerSessionSubsystem>() : nullptr;
	return Session && Session->IsOfflineGainsPending();
}

bool UGameClockSubsystem::IsEconomyTimeUnverifiedFor(const UGameInstance* GameInstance)
{
	const UGameClockSubsystem* Clock = GameInstance ? GameInstance->GetSubsystem<UGameClockSubsystem>() : nullptr;
	return Clock && Clock->IsEconomyTimeUnverified();
}

bool UGameClockSubsystem::IsOfflineGapUnsettledFor(const UGameInstance* GameInstance)
{
	const UGameClockSubsystem* Clock = GameInstance ? GameInstance->GetSubsystem<UGameClockSubsystem>() : nullptr;
	return Clock && Clock->IsOfflineGapUnsettled();
}

FDateTime UGameClockSubsystem::ServerUtcAt(double NowPlatformSeconds) const
{
	// 정수 초 샘플에 단조 경과를 소수 초까지 더한다 ― 생산 진행이 1초 계단으로 끊기지 않게
	return FDateTime::FromUnixTimestamp(ServerUnixAtSync) + FTimespan::FromSeconds(NowPlatformSeconds - PlatformSecondsAtSync);
}

FDateTime UGameClockSubsystem::EconomyNowAt(double NowPlatformSeconds) const
{
	// 개발 로컬 모드는 서버 시각이 없다 ― 기기 시각으로 진행한다
	if (UCGDevSettings::IsOfflineMode())
	{
		return FDateTime::UtcNow();
	}
	// 동기 뒤에는 샘플이 24h 끊겨도 단조 시계 외삽이라 기기 시계 변경이 닿지 않는다
	if (bSynced)
	{
		return ServerUtcAt(NowPlatformSeconds);
	}
	if (!bHasEconomyBase)
	{
		// 세이브에 경제 시각이 없다(새 게임) ― 맞춰 볼 이전 기록이 없어 기기 시각에서 한 번 출발하고 이후로는 실제 경과만 더한다
		EconomyBaseUtc = FDateTime::UtcNow();
		EconomyBasePlatformSeconds = NowPlatformSeconds;
		bHasEconomyBase = true;
	}
	return EconomyBaseUtc + FTimespan::FromSeconds(FMath::Max(0.0, NowPlatformSeconds - EconomyBasePlatformSeconds));
}

void UGameClockSubsystem::RestoreEconomyClock(const FDateTime& SavedEconomyUtc)
{
	RestoreEconomyClockAt(SavedEconomyUtc, FPlatformTime::Seconds());
}

void UGameClockSubsystem::RestoreEconomyClockAt(const FDateTime& SavedEconomyUtc, double NowPlatformSeconds)
{
	// 이번 실행의 첫 로드만 출발점이 된다 ― 맵 전환 로드의 세이브는 방금 이 시계로 쓴 값이다
	if (bEconomyRestored || UCGDevSettings::IsOfflineMode())
	{
		return;
	}
	bEconomyRestored = true;
	if (SavedEconomyUtc.GetTicks() <= 0)
	{
		return;
	}
	if (bSynced)
	{
		// 서버 시각을 먼저 받았다 ― 세이브 시각부터 지금 서버 시각까지가 이번에 드러난 공백이다.
		// 방금 복원한 기록에는 이전 실행이 미검증 시각에 찍은 것이 섞일 수 있어 이동이 없어도 알린다
		RebaseEconomyTime(SavedEconomyUtc, ServerUtcAt(NowPlatformSeconds), /*bVerifying=*/true);
		return;
	}
	EconomyBaseUtc = SavedEconomyUtc;
	EconomyBasePlatformSeconds = NowPlatformSeconds;
	bHasEconomyBase = true;
}

void UGameClockSubsystem::RebaseEconomyTime(const FDateTime& Before, const FDateTime& After, bool bVerifying)
{
	const FTimespan Jump = After - Before;
	const FEconomyTimeRebase Rebase = FGameClockRules::MakeEconomyRebase(Jump,
		FTimespan::FromSeconds(static_cast<double>(UPlayerSessionSubsystem::OfflineCapSeconds)));
	// 검증된 시각 위의 작은 보정(초 단위 드리프트)은 공백 전 기록을 옮기지 않으므로 알리지 않는다
	if (!bVerifying && Rebase.Shift.IsZero())
	{
		return;
	}
	if (!Jump.IsZero())
	{
		UE_LOG(LogGameClock, Log, TEXT("economy rebase jump=%.1fs shift=%.1fs verifying=%d"),
			Jump.GetTotalSeconds(), Rebase.Shift.GetTotalSeconds(), bVerifying ? 1 : 0);
	}
	OnEconomyTimeRebased.Broadcast(Rebase);
}

void UGameClockSubsystem::SetDebugOffsetSeconds(int64 InOffset)
{
	// 치트 극단값이 FDateTime 범위를 벗어나면 check() 로 죽는다 — ±10년 클램프
	InOffset = FMath::Clamp<int64>(InOffset, -3650LL * 86400LL, 3650LL * 86400LL);
	DebugOffsetSeconds = InOffset;
	UE_LOG(LogGameClock, Log, TEXT("debug offset=%lld now=%lld day=%s"), DebugOffsetSeconds, GetServerNowUnix(), *GetDayKey());
	BroadcastIfKeysChanged();
}

void UGameClockSubsystem::HandleCloudServerTime(int64 ServerUnix)
{
	HandleTimeSample(ServerUnix, TEXT("cloud"), FPlatformTime::Seconds());
}

void UGameClockSubsystem::HandleAppHasEnteredForeground()
{
	// 백그라운드 동안 기기가 잠들면 단조 시계가 멈춰 외삽이 실제보다 늦다 ― 다음 샘플이 그 공백을 드러낼 때까지 미검증으로 둔다
	if (!UCGDevSettings::IsOfflineMode() && bSynced)
	{
		bEconomyAwaitingSample = true;
	}
}

void UGameClockSubsystem::HandleTimeSample(int64 ServerUnix, const TCHAR* Source, double NowPlatformSeconds)
{
	if (ServerUnix <= 0)
	{
		return;
	}

	const bool bFirst = !bSynced;
	const bool bWasFresh = IsSampleFreshAt(NowPlatformSeconds);
	const int64 Extrapolated = bFirst ? ServerUnix : ExtrapolateUnixAt(NowPlatformSeconds);
	const int64 Delta = ServerUnix - Extrapolated;
	const bool bAdopt = bFirst || FGameClockRules::ShouldAdoptSample(Extrapolated, ServerUnix);
	// 채택하면 경제 시각도 건너뛴다 ― 건너뛴 폭을 재려고 채택 전 값을 잡아 둔다.
	// 미검증 시각(첫 동기 전·포그라운드 복귀 뒤)을 이 샘플이 검증하면 채택하지 않아도(건너뜀 0) 알린다
	const bool bVerifying = IsEconomyTimeUnverified();
	const bool bTrackEconomy = !UCGDevSettings::IsOfflineMode() && (bAdopt || bVerifying);
	const FDateTime EconomyBefore = bTrackEconomy ? EconomyNowAt(NowPlatformSeconds) : FDateTime();

	LastSampleUnix = ServerUnix;
	PlatformSecondsAtLastSample = NowPlatformSeconds;
	LastSampleSource = Source;
	if (bAdopt)
	{
		ServerUnixAtSync = ServerUnix;
		PlatformSecondsAtSync = NowPlatformSeconds;
		bSynced = true;
	}
	// 샘플이 왔다 ― 채택하지 않은 샘플도 외삽이 30초 안에서 맞다는 근거다
	bEconomyAwaitingSample = false;

	UE_LOG(LogGameClock, Verbose, TEXT("sample src=%s adopt=%d delta=%lld"), Source, bAdopt ? 1 : 0, Delta);
	// 경고는 샘플당 최대 1줄 ― 큰 어긋남은 drift, 그보다 작은 뒤로 채택은 기기 수면 뒤 보정이라 따로 남긴다
	if (!bFirst && FMath::Abs(Delta) > FGameClockRules::DriftWarningSeconds)
	{
		UE_LOG(LogGameClock, Warning, TEXT("drift delta=%lld src=%s adopt=%d"), Delta, Source, bAdopt ? 1 : 0);
	}
	else if (!bFirst && bAdopt && Delta < 0)
	{
		UE_LOG(LogGameClock, Warning, TEXT("backward adopt delta=%lld src=%s"), Delta, Source);
	}

	// 샘플이 응답마다 오므로 매번 남기지 않는다 ― 첫 동기와 24h 무효 뒤 재동기만
	if (bFirst || !bWasFresh)
	{
		UE_LOG(LogGameClock, Log, TEXT("synced unix=%lld src=%s day=%s week=%s"), ServerUnix, Source, *GetDayKey(), *GetWeekKey());
	}
	// 생산·주문 기록을 먼저 맞춘 뒤 유효성 방송을 낸다 ― 방송 리스너의 저장이 맞춘 기록을 담도록
	if (bTrackEconomy)
	{
		RebaseEconomyTime(EconomyBefore, EconomyNowAt(NowPlatformSeconds), bVerifying);
	}
	Poll();
}

void UGameClockSubsystem::Poll()
{
	const bool bValid = IsServerTimeValid();
	if (bValid != bLastValidity)
	{
		bLastValidity = bValid;
		OnServerTimeValidityChanged.Broadcast(bValid);
	}
	BroadcastIfKeysChanged();
}

void UGameClockSubsystem::BroadcastIfKeysChanged()
{
	// 첫 호출은 기준선만 잡는다 — 로드 직후 "키가 바뀌었다"는 거짓 방송을 막기 위해서다 (구독자는 로드 시 자기 저장 키와 비교한다)
	const FString DayKey = GetDayKey();
	const FString WeekKey = GetWeekKey();
	const bool bFirst = LastDayKey.IsEmpty();
	const bool bDayChanged = !bFirst && DayKey != LastDayKey;
	const bool bWeekChanged = !bFirst && WeekKey != LastWeekKey;
	LastDayKey = DayKey;
	LastWeekKey = WeekKey;
	if (bDayChanged)
	{
		UE_LOG(LogGameClock, Log, TEXT("day rolled -> %s"), *DayKey);
		OnDayKeyChanged.Broadcast(DayKey);
	}
	if (bWeekChanged)
	{
		UE_LOG(LogGameClock, Log, TEXT("week rolled -> %s"), *WeekKey);
		OnWeekKeyChanged.Broadcast(WeekKey);
	}
}
