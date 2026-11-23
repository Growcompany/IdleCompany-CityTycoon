#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/GameClockRules.h"
#include "Engine/GameInstance.h"
#include "Global/CGDevSettings.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/MineManager.h"
#include "Manager/TradeOrderManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameClockMonotonicSampleTest, "CGR.GameClock.MonotonicSample",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FGameClockMonotonicSampleTest::RunTest(const FString& Parameters)
{
	// ===== 순수 규칙 =====
	TestEqual(TEXT("뒤로 채택 임계 30초"), FGameClockRules::BackwardAdoptThresholdSeconds, (int64)30);
	TestEqual(TEXT("드리프트 경고 60초"), FGameClockRules::DriftWarningSeconds, (int64)60);
	TestTrue(TEXT("앞 샘플 채택"), FGameClockRules::ShouldAdoptSample(1000, 1001));
	TestTrue(TEXT("크게 앞선 샘플 채택"), FGameClockRules::ShouldAdoptSample(1000, 5000));
	TestFalse(TEXT("같은 샘플은 버림"), FGameClockRules::ShouldAdoptSample(1000, 1000));
	TestFalse(TEXT("1초 뒤 샘플 무시"), FGameClockRules::ShouldAdoptSample(1000, 999));
	TestFalse(TEXT("29초 뒤 샘플 무시"), FGameClockRules::ShouldAdoptSample(1000, 971));
	TestTrue(TEXT("30초 뒤 샘플 채택"), FGameClockRules::ShouldAdoptSample(1000, 970));
	TestTrue(TEXT("크게 뒤로 간 샘플 채택"), FGameClockRules::ShouldAdoptSample(1000, 100));

	// 자정 직전 외삽값에 1초 늦은 샘플이 와도 하루 키가 어제로 돌아가지 않는다
	const int64 KstMidnight = FDateTime(2026, 9, 13, 15, 0, 0).ToUnixTimestamp();
	TestFalse(TEXT("자정 직후 1초 뒤 샘플은 하루 키를 되돌리지 않는다"), FGameClockRules::ShouldAdoptSample(KstMidnight, KstMidnight - 1));

	// ===== 시계 서브시스템의 단일 샘플 경로 =====
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
	// 정수 초로 내린다 ― 외삽은 경과 초를 버림하므로 T0+100 - T0 가 99.999… 가 되면 기대값이 1초 어긋난다
	const double T0 = FMath::FloorToDouble(FPlatformTime::Seconds());
	const int64 Base = 1790000000;
	constexpr double Day = 24.0 * 3600.0;

	TestFalse(TEXT("샘플 전 = 동기 없음"), Clock->HasSyncedOnce());
	TestFalse(TEXT("샘플 전 = 무효"), Clock->IsSampleFreshAt(T0));

	Clock->HandleTimeSample(Base, TEXT("test"), T0);
	TestTrue(TEXT("첫 샘플은 항상 채택"), Clock->HasSyncedOnce());
	TestEqual(TEXT("첫 샘플이 기준점"), Clock->GetLastSyncUnix(), Base);
	TestTrue(TEXT("첫 샘플 뒤 유효"), Clock->IsSampleFreshAt(T0));

	Clock->HandleTimeSample(Base + 105, TEXT("test"), T0 + 100.0);
	TestEqual(TEXT("앞 샘플(+5초) 채택"), Clock->GetLastSyncUnix(), Base + 105);

	Clock->HandleTimeSample(Base + 154, TEXT("test"), T0 + 150.0);
	TestEqual(TEXT("1초 뒤 샘플은 기준점을 안 바꾼다"), Clock->GetLastSyncUnix(), Base + 105);
	TestEqual(TEXT("외삽은 계속 앞으로"), Clock->ExtrapolateUnixAt(T0 + 150.0), Base + 155);
	TestEqual(TEXT("버린 샘플도 마지막 샘플로 기록"), Clock->GetLastSampleUnix(), Base + 154);
	TestEqual(TEXT("샘플 출처 기록"), Clock->GetLastSampleSource(), FString(TEXT("test")));

	// 기준점(T0+100) 기준 24h 를 넘었지만 버린 샘플(T0+150) 기준으론 아직 24h 안
	TestTrue(TEXT("버린 샘플도 유효성 갱신"), Clock->IsSampleFreshAt(T0 + 100.0 + Day + 10.0));
	TestFalse(TEXT("마지막 샘플 후 24h 넘으면 무효"), Clock->IsSampleFreshAt(T0 + 150.0 + Day + 1.0));

	AddExpectedMessagePlain(TEXT("backward adopt delta=-30"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Clock->HandleTimeSample(Base + 175, TEXT("test"), T0 + 200.0);
	TestEqual(TEXT("30초 뒤 샘플 채택(기기 수면 뒤 보정)"), Clock->GetLastSyncUnix(), Base + 175);

	Clock->HandleTimeSample(Base + 246, TEXT("test"), T0 + 300.0);
	TestEqual(TEXT("29초 뒤 샘플 무시"), Clock->GetLastSyncUnix(), Base + 175);

	AddExpectedMessagePlain(TEXT("drift delta=100"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Clock->HandleTimeSample(Base + 475, TEXT("test"), T0 + 400.0);
	TestEqual(TEXT("크게 앞선 샘플 채택"), Clock->GetLastSyncUnix(), Base + 475);

	Clock->HandleTimeSample(0, TEXT("bad"), T0 + 500.0);
	TestEqual(TEXT("0 이하 샘플은 받지 않는다"), Clock->GetLastSampleUnix(), Base + 475);
	TestEqual(TEXT("0 이하 샘플은 출처도 안 바꾼다"), Clock->GetLastSampleSource(), FString(TEXT("test")));

	// 실제 구독 경로(Firebase 봉투 관측 훅)가 같은 처리기로 들어가는지 ― 출처 표식으로 확인한다
	const int64 CloudSample = Clock->ExtrapolateUnixAt(FPlatformTime::Seconds()) + 2;
	Clock->HandleCloudServerTime(CloudSample);
	TestEqual(TEXT("Firebase 봉투 샘플 출처"), Clock->GetLastSampleSource(), FString(TEXT("cloud")));
	TestEqual(TEXT("Firebase 봉투 샘플 채택"), Clock->GetLastSyncUnix(), CloudSample);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameClockEconomyClockTest, "CGR.GameClock.EconomyClock",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FGameClockEconomyClockTest::RunTest(const FString& Parameters)
{
	const FTimespan Cap = FTimespan::FromHours(12.0);
	const FTimespan Hour = FTimespan::FromHours(1.0);

	// ===== 순수 규칙: 상한 안 공백은 그대로 흐르고, 넘친 몫만 늦추고, 뒤로 간 몫은 그만큼 당긴다 =====
	TestEqual(TEXT("공백 없음 = 옮기지 않음"), FGameClockRules::EconomyRebaseShift(FTimespan::Zero(), Cap), FTimespan::Zero());
	TestEqual(TEXT("상한 안 공백 = 옮기지 않음"), FGameClockRules::EconomyRebaseShift(Hour * 3, Cap), FTimespan::Zero());
	TestEqual(TEXT("상한과 같은 공백 = 옮기지 않음"), FGameClockRules::EconomyRebaseShift(Cap, Cap), FTimespan::Zero());
	TestEqual(TEXT("상한을 넘친 몫만 늦춘다"), FGameClockRules::EconomyRebaseShift(Hour * 30, Cap), Hour * 18);
	TestEqual(TEXT("뒤로 간 몫은 그만큼 당긴다"), FGameClockRules::EconomyRebaseShift(-Hour * 2, Cap), -Hour * 2);

	// ===== 순수 규칙: 공백 뒤 미검증 시각에 찍힌 기록은 건너뛴 폭 전체를 함께 옮긴다(공백을 진행·만료에 넣지 않음) =====
	{
		const FEconomyTimeRebase Within = FGameClockRules::MakeEconomyRebase(Hour * 3, Cap);
		TestEqual(TEXT("상한 안 공백: 공백 전 기록은 그대로"), Within.Shift, FTimespan::Zero());
		TestEqual(TEXT("상한 안 공백: 공백 뒤 기록은 건너뛴 폭 전체"), Within.AfterGapShift, Hour * 3);
		const FEconomyTimeRebase Over = FGameClockRules::MakeEconomyRebase(Hour * 30, Cap);
		TestEqual(TEXT("상한 초과 공백: 공백 전 기록은 넘친 몫만"), Over.Shift, Hour * 18);
		TestEqual(TEXT("상한 초과 공백: 공백 뒤 기록은 건너뛴 폭 전체"), Over.AfterGapShift, Hour * 30);
		TestEqual(TEXT("공백 전 기록 선택"), Over.For(false), Over.Shift);
		TestEqual(TEXT("공백 뒤 기록 선택"), Over.For(true), Over.AfterGapShift);
		const FEconomyTimeRebase Back = FGameClockRules::MakeEconomyRebase(-Hour * 2, Cap);
		TestEqual(TEXT("뒤로 간 시계: 공백 전 기록도 당긴다"), Back.Shift, -Hour * 2);
		TestEqual(TEXT("뒤로 간 시계: 공백 뒤 기록도 같은 양"), Back.AfterGapShift, -Hour * 2);
	}

	// 서버 모드로 고정한다 ― 개발 로컬 모드는 경제 시각이 곧 기기 시각이다
	UCGDevSettings* Settings = GetMutableDefault<UCGDevSettings>();
	const ECGBackendMode PreviousMode = Settings->BackendMode;
	Settings->BackendMode = ECGBackendMode::Server;
	ON_SCOPE_EXIT { Settings->BackendMode = PreviousMode; };

	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	const double T0 = FMath::FloorToDouble(FPlatformTime::Seconds());

	// ===== 개발 로컬 모드: 서버 시각이 없어 미검증·정산 전 구간이 없다 =====
	{
		TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		Settings->BackendMode = ECGBackendMode::Local;
		TestFalse(TEXT("로컬 모드는 미검증 시각이 없다"), Clock->IsEconomyTimeUnverified());
		TestFalse(TEXT("로컬 모드는 정산 전 공백이 없다"), Clock->IsOfflineGapUnsettled());
		Settings->BackendMode = ECGBackendMode::Server;
	}

	// ===== 세이브 없음 + 동기 전: 기기 시각에서 한 번 출발하고 이후 단조 경과만 더한다 =====
	{
		TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		TestTrue(TEXT("동기 전 = 미검증 시각"), Clock->IsEconomyTimeUnverified());
		TestTrue(TEXT("동기 전 = 정산 전 공백(세션 없는 인스턴스)"), Clock->IsOfflineGapUnsettled());
		const FDateTime DeviceBefore = FDateTime::UtcNow();
		const FDateTime First = Clock->EconomyNowAt(T0);
		const FDateTime DeviceAfter = FDateTime::UtcNow();
		TestTrue(TEXT("첫 경제 시각은 기기 시각에서 출발"), First >= DeviceBefore && First <= DeviceAfter);
		TestEqual(TEXT("이후는 단조 경과만큼 흐른다"), Clock->EconomyNowAt(T0 + 10.0) - First, FTimespan::FromSeconds(10.0));
	}

	// ===== 세이브 복원 + 동기 전: 저장 시각에서 실제 경과만 이어 간다(기기 시각 무관) =====
	const FDateTime Saved(2026, 9, 1, 0, 0, 0);
	{
		TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		TArray<FEconomyTimeRebase> Rebases;
		Clock->OnEconomyTimeRebased.AddLambda([&Rebases](const FEconomyTimeRebase& Rebase) { Rebases.Add(Rebase); });

		Clock->RestoreEconomyClockAt(Saved, T0);
		TestEqual(TEXT("복원 직후 = 저장 시각"), Clock->EconomyNowAt(T0), Saved);
		TestEqual(TEXT("동기 전 = 저장 시각 + 단조 경과"), Clock->EconomyNowAt(T0 + 5.0), Saved + FTimespan::FromSeconds(5.0));
		Clock->RestoreEconomyClockAt(Saved - Hour * 100, T0 + 5.0);
		TestEqual(TEXT("두 번째 로드(맵 전환)는 출발점을 바꾸지 않는다"), Clock->EconomyNowAt(T0 + 5.0), Saved + FTimespan::FromSeconds(5.0));
		TestEqual(TEXT("동기 전 복원은 알리지 않는다"), Rebases.Num(), 0);

		// 3시간 공백을 드러내는 첫 샘플 ― 시각을 검증하는 순간이라 알리되, 상한 안이므로 공백 전 기록은 옮기지 않는다
		const int64 ServerUnix = (Saved + Hour * 3).ToUnixTimestamp();
		Clock->HandleTimeSample(ServerUnix, TEXT("test"), T0 + 10.0);
		if (TestEqual(TEXT("첫 동기는 검증 방송 1회"), Rebases.Num(), 1))
		{
			TestEqual(TEXT("상한 안 공백은 공백 전 기록을 옮기지 않는다"), Rebases[0].Shift, FTimespan::Zero());
			TestEqual(TEXT("공백 뒤 기록은 3시간 - 10초 전부"), Rebases[0].AfterGapShift, Hour * 3 - FTimespan::FromSeconds(10.0));
		}
		TestFalse(TEXT("동기 뒤 = 검증된 시각"), Clock->IsEconomyTimeUnverified());
		TestEqual(TEXT("동기 뒤 = 서버 시각"), Clock->EconomyNowAt(T0 + 10.0), FDateTime::FromUnixTimestamp(ServerUnix));
		TestEqual(TEXT("동기 뒤 소수 초까지 외삽"), Clock->EconomyNowAt(T0 + 12.5), FDateTime::FromUnixTimestamp(ServerUnix) + FTimespan::FromSeconds(2.5));

		// 실행 중 20시간 수면 뒤 복귀 샘플 ― 상한(12시간)을 넘친 몫만큼 기록을 늦춘다
		const int64 ResumeUnix = ServerUnix + 20 * 3600;
		AddExpectedMessagePlain(TEXT("drift delta=71990"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		Clock->HandleTimeSample(ResumeUnix, TEXT("test"), T0 + 20.0);
		if (TestEqual(TEXT("수면 복귀 샘플은 이동 1회"), Rebases.Num(), 2))
		{
			TestEqual(TEXT("넘친 몫 = 20시간 - 10초 - 12시간"), Rebases[1].Shift, Hour * 8 - FTimespan::FromSeconds(10.0));
			TestEqual(TEXT("공백 뒤 기록은 20시간 - 10초 전부"), Rebases[1].AfterGapShift, Hour * 20 - FTimespan::FromSeconds(10.0));
		}

		// 30초 이상 뒤로 간 샘플 ― 채택하고 그만큼 기록을 당겨 진행을 지킨다
		AddExpectedMessagePlain(TEXT("backward adopt delta=-60"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		Clock->HandleTimeSample(ResumeUnix - 60, TEXT("test"), T0 + 20.0);
		if (TestEqual(TEXT("뒤로 간 샘플도 이동 1회"), Rebases.Num(), 3))
		{
			TestEqual(TEXT("뒤로 간 만큼 당긴다"), Rebases[2].Shift, -FTimespan::FromSeconds(60.0));
			TestEqual(TEXT("공백 뒤 기록도 같은 양"), Rebases[2].AfterGapShift, -FTimespan::FromSeconds(60.0));
		}

		// 검증된 시각 위의 1초 드리프트는 알리지 않는다
		const int64 DriftUnix = Clock->ExtrapolateUnixAt(T0 + 30.0) + 1;
		Clock->HandleTimeSample(DriftUnix, TEXT("test"), T0 + 30.0);
		TestEqual(TEXT("작은 앞 보정은 방송하지 않는다"), Rebases.Num(), 3);
	}

	// ===== 서버 시각을 먼저 받고 세이브를 나중에 복원: 저장 시각 → 지금 서버 시각이 드러난 공백 =====
	{
		TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		TArray<FEconomyTimeRebase> Rebases;
		Clock->OnEconomyTimeRebased.AddLambda([&Rebases](const FEconomyTimeRebase& Rebase) { Rebases.Add(Rebase); });
		const int64 ServerUnix = (Saved + Hour * 30).ToUnixTimestamp();
		Clock->HandleTimeSample(ServerUnix, TEXT("test"), T0);
		Rebases.Reset();
		Clock->RestoreEconomyClockAt(Saved, T0);
		if (TestEqual(TEXT("30시간 공백 복원은 이동 1회"), Rebases.Num(), 1))
		{
			TestEqual(TEXT("상한 12시간만 흐른 것으로 친다"), Rebases[0].Shift, Hour * 18);
			TestEqual(TEXT("이전 실행이 미검증 시각에 찍은 기록은 30시간 전부"), Rebases[0].AfterGapShift, Hour * 30);
		}
		TestEqual(TEXT("복원 뒤에도 경제 시각 = 서버 시각"), Clock->EconomyNowAt(T0), FDateTime::FromUnixTimestamp(ServerUnix));

		// 공백이 없어도 동기 뒤 복원은 알린다 ― 복원한 기록의 공백 뒤 표시를 정리할 기회
		TStrongObjectPtr<UGameClockSubsystem> SameClock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		TArray<FEconomyTimeRebase> SameRebases;
		SameClock->OnEconomyTimeRebased.AddLambda([&SameRebases](const FEconomyTimeRebase& Rebase) { SameRebases.Add(Rebase); });
		SameClock->HandleTimeSample(Saved.ToUnixTimestamp(), TEXT("test"), T0);
		SameRebases.Reset();
		SameClock->RestoreEconomyClockAt(Saved, T0);
		if (TestEqual(TEXT("공백 없는 동기 뒤 복원도 방송 1회"), SameRebases.Num(), 1))
		{
			TestEqual(TEXT("공백 없음 = 공백 전 기록 이동 0"), SameRebases[0].Shift, FTimespan::Zero());
			TestEqual(TEXT("공백 없음 = 공백 뒤 기록 이동 0"), SameRebases[0].AfterGapShift, FTimespan::Zero());
		}
	}

	// ===== 저장 시각이 서버보다 앞선 세이브(앞당긴 기기 시각으로 쌓인 기록): 그만큼 당겨 정체도 이득도 없게 =====
	{
		TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		TArray<FEconomyTimeRebase> Rebases;
		Clock->OnEconomyTimeRebased.AddLambda([&Rebases](const FEconomyTimeRebase& Rebase) { Rebases.Add(Rebase); });
		Clock->RestoreEconomyClockAt(Saved + Hour * 48, T0);
		Clock->HandleTimeSample(Saved.ToUnixTimestamp(), TEXT("test"), T0);
		if (TestEqual(TEXT("앞선 저장 시각은 이동 1회"), Rebases.Num(), 1))
		{
			TestEqual(TEXT("앞선 만큼 당긴다"), Rebases[0].Shift, -Hour * 48);
			TestEqual(TEXT("공백 뒤 기록도 같은 양"), Rebases[0].AfterGapShift, -Hour * 48);
		}
	}

	// ===== 동기 전(비행기 모드 실행)에 시작한 라인·주문은 재연결로 드러난 공백을 받지 않는다 =====
	{
		TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		TArray<FEconomyTimeRebase> Rebases;
		Clock->OnEconomyTimeRebased.AddLambda([&Rebases](const FEconomyTimeRebase& Rebase) { Rebases.Add(Rebase); });
		Clock->RestoreEconomyClockAt(Saved, T0);

		// 세이브에서 복원된 라인(저장 30분 전 시작)과 동기 전 60초째에 시작한 라인
		const FDateTime RestoredStart = Saved - FTimespan::FromMinutes(30.0);
		const FDateTime OfflineStart = Clock->EconomyNowAt(T0 + 60.0);
		TestTrue(TEXT("라인 시작 시점은 미검증 시각"), Clock->IsEconomyTimeUnverified());

		TStrongObjectPtr<UMineManager> Mine(NewObject<UMineManager>(GameInstance.Get()));
		{
			FMineLineState Restored;
			Restored.Resource = EResourceType::IronOre;
			Restored.BaseRatePerSecond = 1.0f;
			Restored.StartWallUtc = RestoredStart;
			FMineLineState Started = Restored;
			Started.StartWallUtc = OfflineStart;
			Started.bStartedAfterUnsettledGap = true;
			TMap<ECountryType, FCountryMineData> MineData;
			MineData.FindOrAdd(ECountryType::Australia).ActiveLines = { Restored, Started };
			Mine->LoadFromSave(MineData);
		}
		TStrongObjectPtr<UWorldFactoryManager> Factory(NewObject<UWorldFactoryManager>(GameInstance.Get()));
		{
			FWorldFactoryLineState Restored;
			Restored.LineId = 1;
			Restored.RatePerSecond = 1.0f;
			Restored.TargetQty = 1'000'000;
			Restored.StartWallUtc = RestoredStart;
			FWorldFactoryLineState Started = Restored;
			Started.LineId = 2;
			Started.StartWallUtc = OfflineStart;
			Started.bStartedAfterUnsettledGap = true;
			TMap<ECountryType, FCountryFactoryData> FactoryData;
			FactoryData.FindOrAdd(ECountryType::Korea).ActiveLines = { Restored, Started };
			Factory->LoadFromSave(FactoryData);
		}
		TStrongObjectPtr<UTradeOrderManager> Orders(NewObject<UTradeOrderManager>(GameInstance.Get()));
		{
			FTradeOrder Restored;
			Restored.OrderId = 1;
			Restored.ExpireTime = Saved + Hour * 2;
			FTradeOrder Created = Restored;
			Created.OrderId = 2;
			Created.ExpireTime = OfflineStart + Hour * 2;
			Created.bCreatedOnUnverifiedTime = true;
			Orders->LoadFromSave({ Restored, Created }, 3, 0);
		}

		// 재연결 ― 5시간 공백이 드러난다(상한 안)
		const int64 ReconnectUnix = (Saved + Hour * 5).ToUnixTimestamp();
		Clock->HandleTimeSample(ReconnectUnix, TEXT("test"), T0 + 120.0);
		const FDateTime Now = Clock->EconomyNowAt(T0 + 120.0);
		if (!TestEqual(TEXT("재연결은 검증 방송 1회"), Rebases.Num(), 1)) return false;
		Mine->HandleEconomyTimeRebased(Rebases[0]);
		Factory->HandleEconomyTimeRebased(Rebases[0]);
		Orders->HandleEconomyTimeRebased(Rebases[0]);

		const TArray<FMineLineState> MineLines = Mine->GetMineLines(ECountryType::Australia);
		if (TestEqual(TEXT("채광 라인 2개"), MineLines.Num(), 2))
		{
			TestEqual(TEXT("복원 채광 라인은 공백까지 생산(저장 전 30분 + 저장 뒤 5시간)"),
				Now - MineLines[0].StartWallUtc, Hour * 5 + FTimespan::FromMinutes(30.0));
			TestEqual(TEXT("동기 전 시작 채광 라인은 시작 뒤 실제 경과 60초만"), Now - MineLines[1].StartWallUtc, FTimespan::FromSeconds(60.0));
			TestFalse(TEXT("정산이 끝나면 채광 라인 표시를 내린다"), MineLines[1].bStartedAfterUnsettledGap);
		}
		const TArray<FWorldFactoryLineState> FactoryLines = Factory->GetActiveLines(ECountryType::Korea);
		if (TestEqual(TEXT("공장 라인 2개"), FactoryLines.Num(), 2))
		{
			TestEqual(TEXT("복원 공장 라인은 공백까지 생산"), Now - FactoryLines[0].StartWallUtc, Hour * 5 + FTimespan::FromMinutes(30.0));
			TestEqual(TEXT("동기 전 시작 공장 라인은 시작 뒤 실제 경과 60초만"), Now - FactoryLines[1].StartWallUtc, FTimespan::FromSeconds(60.0));
			TestFalse(TEXT("정산이 끝나면 공장 라인 표시를 내린다"), FactoryLines[1].bStartedAfterUnsettledGap);
		}
		const TArray<FTradeOrder> ActiveOrders = Orders->GetActiveOrders();
		if (TestEqual(TEXT("주문 2개"), ActiveOrders.Num(), 2))
		{
			TestTrue(TEXT("공백 전 주문은 공백 동안 만료된다"), ActiveOrders[0].IsExpired(Now));
			TestEqual(TEXT("동기 전 주문은 남은 기간을 지킨다(2시간 - 60초)"), ActiveOrders[1].ExpireTime - Now, Hour * 2 - FTimespan::FromSeconds(60.0));
			TestFalse(TEXT("검증되면 주문 표시를 내린다"), ActiveOrders[1].bCreatedOnUnverifiedTime);
		}

		// 이어 오는 오프라인 정산(공장 효율 0.2) ― 동기 전 시작 라인은 보정하지 않는다(보정하면 공백 몫 없이 멈춘다)
		{
			FWorldFactoryLineState Lived;
			Lived.LineId = 1;
			Lived.RatePerSecond = 1.0f;
			Lived.TargetQty = 1'000'000;
			Lived.StartWallUtc = Now - Hour * 5;
			FWorldFactoryLineState AfterGap = Lived;
			AfterGap.LineId = 2;
			AfterGap.StartWallUtc = Now - FTimespan::FromSeconds(60.0);
			AfterGap.bStartedAfterUnsettledGap = true;
			TMap<ECountryType, FCountryFactoryData> FactoryData;
			FactoryData.FindOrAdd(ECountryType::Korea).ActiveLines = { Lived, AfterGap };
			Factory->LoadFromSave(FactoryData);
			Factory->ApplyServerOfflineCatchup(3600.0f);
			const TArray<FWorldFactoryLineState> Settled = Factory->GetActiveLines(ECountryType::Korea);
			if (TestEqual(TEXT("정산 뒤 공장 라인 2개"), Settled.Num(), 2))
			{
				TestEqual(TEXT("공백을 겪은 라인은 효율 보정(1시간의 80%를 덜 진행)"),
					(Settled[0].StartWallUtc - Lived.StartWallUtc).GetTotalSeconds(), 2880.0, 0.001);
				TestEqual(TEXT("공백 뒤 라인은 보정하지 않는다"), Settled[1].StartWallUtc, AfterGap.StartWallUtc);
				TestFalse(TEXT("오프라인 정산 뒤 표시를 내린다"), Settled[1].bStartedAfterUnsettledGap);
			}
		}
	}

	// ===== 포그라운드 복귀 직후 첫 샘플 전도 미검증 ― 기기 수면으로 멈춘 단조 시계의 공백을 그 뒤에 시작한 기록은 받지 않는다 =====
	{
		TStrongObjectPtr<UGameClockSubsystem> Clock(NewObject<UGameClockSubsystem>(GameInstance.Get()));
		TArray<FEconomyTimeRebase> Rebases;
		Clock->OnEconomyTimeRebased.AddLambda([&Rebases](const FEconomyTimeRebase& Rebase) { Rebases.Add(Rebase); });
		const int64 SyncUnix = (Saved + Hour).ToUnixTimestamp();
		Clock->HandleTimeSample(SyncUnix, TEXT("test"), T0);
		Rebases.Reset();
		TestFalse(TEXT("동기 뒤 = 검증된 시각"), Clock->IsEconomyTimeUnverified());

		Clock->HandleAppHasEnteredForeground();
		TestTrue(TEXT("포그라운드 복귀 뒤 첫 샘플 전 = 미검증"), Clock->IsEconomyTimeUnverified());

		// 5시간 잠든 동안 단조 시계는 10초만 흘렀다
		AddExpectedMessagePlain(TEXT("drift delta=18000"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		Clock->HandleTimeSample(SyncUnix + 5 * 3600 + 10, TEXT("test"), T0 + 10.0);
		if (TestEqual(TEXT("복귀 뒤 첫 샘플은 방송 1회"), Rebases.Num(), 1))
		{
			TestEqual(TEXT("상한 안 수면 공백은 공백 전 기록을 옮기지 않는다"), Rebases[0].Shift, FTimespan::Zero());
			TestEqual(TEXT("복귀 뒤 시작한 기록은 5시간 전부 옮긴다"), Rebases[0].AfterGapShift, Hour * 5);
		}
		TestFalse(TEXT("샘플 뒤 = 검증된 시각"), Clock->IsEconomyTimeUnverified());

		// 짧은 복귀 ― 채택하지 않는 1초 늦은 샘플도 시각을 검증한다(이동 0으로 방송)
		Clock->HandleAppHasEnteredForeground();
		const int64 BehindUnix = Clock->ExtrapolateUnixAt(T0 + 20.0) - 1;
		Clock->HandleTimeSample(BehindUnix, TEXT("test"), T0 + 20.0);
		if (TestEqual(TEXT("채택하지 않은 샘플도 검증 방송 1회"), Rebases.Num(), 2))
		{
			TestEqual(TEXT("건너뜀 없음 = 공백 전 기록 이동 0"), Rebases[1].Shift, FTimespan::Zero());
			TestEqual(TEXT("건너뜀 없음 = 공백 뒤 기록 이동 0"), Rebases[1].AfterGapShift, FTimespan::Zero());
		}
		TestFalse(TEXT("채택하지 않은 샘플 뒤에도 검증된 시각"), Clock->IsEconomyTimeUnverified());
	}
	return true;
}

#endif
