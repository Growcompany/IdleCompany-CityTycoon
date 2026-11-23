#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformOutputDevices.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "Data/CloudEconomyData.h"
#include "Data/GameSaveData.h"
#include "Data/RankingReadRules.h"
#include "Data/StageProgressData.h"
#include "Entity/Building/BuildingBaseActor.h"
#include "Global/CGDevSettings.h"
#include "Manager/AttendanceSubsystem.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/MailboxSubsystem.h"
#include "Manager/PlayerSessionSubsystem.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/RankingManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"

// 배포한 실서버에 실제 거래를 한 번씩 보내는 스모크 점검. 격리 -game · 서버 경제 모드 전용
// (실행 = Tools/Backend/live_server_smoke.py). 그 밖의 실행에서는 아무것도 보내지 않고 건너뛴다.
// 1단계 순서: 로그인·서버 상태 수신 대기 → 오늘 출석 수령 → 출시 선물 우편 수령 → 운영 가속 1회
// (사본에 진행 중 운영이 없으면 플레이어 건물에 검증용 운영을 세운다).
// 2단계 순서: 세션 start 결과 → resume 1회 → 강제 랭킹 보고 → 상위 100(시총·주간) → 내 순위(시총·주간)
// → 도시 업로드 → 내 도시 왕복. 1단계가 실패해도 2단계는 돈다.
// 단계마다 서버 응답으로 갱신된 다이아·가속권 수와 저널 잔량을 report.json `steps` 에, 2단계 값은 `phase2` 에 남긴다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRLiveServerEconomySmokeTest,
	"CGR.Live.ServerEconomySmoke",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace CGRLiveServerSmoke
{
	static const TCHAR* SavedMarker = TEXT("Saved_LiveServerSmoke");
	static const TCHAR* LaunchMailID = TEXT("GM_Launch");
	static const FName TicketKey(TEXT("AccelerationTicket"));

	// 2단계 결과의 세부 값(code·http·unsyncedUsed·buildingCount)은 로그 계약 줄에만 있다 ― 그 줄들만 모은다
	class FSmokeLogCapture : public FOutputDevice
	{
	public:
		using FOutputDevice::Serialize;

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type, const FName&) override
		{
			if (IsWatched(V))
			{
				FScopeLock Lock(&Guard);
				Lines.Emplace(V);
			}
		}

		// 버퍼 장치로 두면 로그 스레드가 늦게 넘겨준다 ― 호출 스레드에서 바로 받는다
		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }

		static bool IsWatched(const TCHAR* V)
		{
			return FCString::Strstr(V, TEXT("[PlayerSession]")) || FCString::Strstr(V, TEXT("[RankingManager]"))
				|| FCString::Strstr(V, TEXT("[CloudEconomy] ranking.report"));
		}

		// 로그인 직후 자동 start·첫 도시 업로드는 테스트 시작 전에 끝난다 ― 등록 직전에 파일에서 채운다
		void SeedFromLogFile()
		{
			GLog->Flush();
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *FPlatformOutputDevices::GetAbsoluteLogFilename(),
				FFileHelper::EHashOptions::None, FILEREAD_AllowWrite))
			{
				return;
			}
			TArray<FString> All;
			Text.ParseIntoArrayLines(All);
			FScopeLock Lock(&Guard);
			for (FString& Line : All)
			{
				if (IsWatched(*Line))
				{
					Lines.Add(MoveTemp(Line));
				}
			}
		}

		TArray<FString> Copy() const
		{
			FScopeLock Lock(&Guard);
			return Lines;
		}

	private:
		mutable FCriticalSection Guard;
		TArray<FString> Lines;
	};

	enum class ESmokePhase : int32
	{
		Ready,
		Attendance,
		AttendanceJournal,
		LaunchMail,
		MailJournal,
		Accelerate,
		AccelerationJournal,
		SessionStart,
		SessionResume,
		RankingReport,
		BoardMarketCap,
		BoardWeekly,
		OwnRankMarketCap,
		OwnRankWeekly,
		CityUpload,
		CityFetch,
		Done
	};

	// 로그 줄의 `key=value` 값(공백 전까지). 없으면 빈 문자열
	static FString LineToken(const FString& Line, const TCHAR* Key)
	{
		const int32 At = Line.Find(Key, ESearchCase::CaseSensitive);
		if (At == INDEX_NONE)
		{
			return FString();
		}
		const int32 Begin = At + FCString::Strlen(Key);
		int32 End = Begin;
		while (End < Line.Len() && !FChar::IsWhitespace(Line[End]))
		{
			++End;
		}
		return Line.Mid(Begin, End - Begin);
	}

	static bool LineHas(const FString& Line, const TCHAR* Needle)
	{
		return Line.Contains(Needle, ESearchCase::CaseSensitive);
	}

	static TSharedPtr<FJsonValue> ObjectOrNull(const TSharedPtr<FJsonObject>& Obj)
	{
		if (Obj.IsValid())
		{
			return MakeShared<FJsonValueObject>(Obj);
		}
		return MakeShared<FJsonValueNull>();
	}

	static TArray<TSharedPtr<FJsonValue>> ToJsonLines(const TArray<FString>& Lines)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FString& Line : Lines)
		{
			Out.Add(MakeShared<FJsonValueString>(Line.Left(400)));
		}
		return Out;
	}

	struct FBoardRead
	{
		bool bLoaded = false;
		int64 BuiltAt = 0;
		TArray<FRankingEntry> Entries;
		int32 FailBefore = 0;
	};

	struct FOwnRankRead
	{
		bool bLoaded = false;
		bool bRanked = false;
		int32 Rank = 0;
		int64 Score = 0;
		int32 FailBefore = 0;
	};

	class FSmokeCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSmokeCommand(FAutomationTestBase* InTest) : Test(InTest)
		{
			Capture.SeedFromLogFile();
			GLog->AddOutputDevice(&Capture);
		}

		virtual ~FSmokeCommand() override
		{
			ReleaseHooks();
		}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Started <= 0.0)
			{
				Started = Now;
				PhaseStarted = Now;
			}
			// 강제 랭킹 보고가 로그인 직후 자동 보고의 클라 60초 가드를 기다린다 ― 그만큼 전체 한도를 넓힌다
			if (Now - Started > 480.0)
			{
				Test->AddError(FString::Printf(TEXT("480초 안에 끝나지 않음 (단계 %d)"), static_cast<int32>(Phase)));
				return Finish();
			}
			switch (Phase)
			{
			case ESmokePhase::Ready: return WaitReady(Now);
			case ESmokePhase::Attendance: return ClaimAttendance(Now);
			case ESmokePhase::AttendanceJournal: return WaitRewardJournal(Now, TEXT("attendance"));
			case ESmokePhase::LaunchMail: return ClaimLaunchMail(Now);
			case ESmokePhase::MailJournal: return WaitRewardJournal(Now, TEXT("mail"));
			case ESmokePhase::Accelerate: return Accelerate(Now);
			case ESmokePhase::AccelerationJournal: return WaitAcceleration(Now);
			case ESmokePhase::SessionStart: return WaitSessionStart(Now);
			case ESmokePhase::SessionResume: return SessionResume(Now);
			case ESmokePhase::RankingReport: return ForceRankingReport(Now);
			case ESmokePhase::BoardMarketCap: return ReadBoard(Now, FRankingReadRules::MarketCapTab);
			case ESmokePhase::BoardWeekly: return ReadBoard(Now, FRankingReadRules::WeeklyRevenueTab);
			case ESmokePhase::OwnRankMarketCap: return ReadOwnRank(Now, FRankingReadRules::MarketCapTab);
			case ESmokePhase::OwnRankWeekly: return ReadOwnRank(Now, FRankingReadRules::WeeklyRevenueTab);
			case ESmokePhase::CityUpload: return UploadCity(Now);
			case ESmokePhase::CityFetch: return FetchCity(Now);
			default:
				Evaluate();
				return Finish();
			}
		}

	private:
		FAutomationTestBase* Test;
		double Started = 0.0;
		double PhaseStarted = 0.0;
		ESmokePhase Phase = ESmokePhase::Ready;
		int32 AcceleratedBuilding = INDEX_NONE;
		int32 FixtureBuilding = INDEX_NONE;
		TArray<TSharedPtr<FJsonValue>> Steps;

		FSmokeLogCapture Capture;
		bool bCaptureRegistered = true;
		TWeakObjectPtr<URankingManagerSubsystem> HookedRanking;
		FDelegateHandle TopHandle;
		FDelegateHandle AroundHandle;
		FDelegateHandle CityHandle;

		// 2단계 단계 진입 1회 동작
		bool bStepSent = false;
		int32 CountBefore = 0;
		double LastAttempt = -1.0e9;

		// 세션
		TSharedPtr<FJsonObject> SessionStartJson;
		TSharedPtr<FJsonObject> SessionResumeJson;
		bool bSessionStartOk = false;

		// 강제 랭킹 보고
		FString ReportOpBefore;
		FString ReportOpId;
		int64 ReportMarketCapSent = 0;
		int64 ReportWeeklySent = 0;
		int64 ReportSentUnix = 0;
		int64 ReportDoneUnix = 0;
		int32 ReportAttempts = 0;
		FString ReportOutcome = TEXT("not-sent");
		bool bReportReplayed = false;
		FServerRankingState MirrorBefore;
		FServerRankingState MirrorAfter;
		bool bMirrorBeforeValid = false;
		bool bMirrorAfterValid = false;

		FBoardRead Boards[2];
		FOwnRankRead OwnRanks[2];

		// 도시
		TSharedPtr<FJsonObject> CityUploadJson;
		bool bCityLoaded = false;
		int32 CityFetchFailBefore = 0;
		FCitySnapshot FetchedCity;

		TArray<TSharedPtr<FJsonValue>> Checks;

		UGameInstance* GI() const
		{
			UWorld* GameWorld = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			return GameWorld ? GameWorld->GetGameInstance() : nullptr;
		}
		template <typename T> T* Sub() const
		{
			UGameInstance* Instance = GI();
			return Instance ? Instance->GetSubsystem<T>() : nullptr;
		}
		const FGameSaveData* SaveData() const
		{
			USaveLoadManager* Save = Sub<USaveLoadManager>();
			const USaveGame_GameData* Data = Save ? Save->GetCurrentSaveData() : nullptr;
			return Data ? &Data->GameData : nullptr;
		}
		FString OwnPid() const
		{
			const UFirebaseAuthSubsystem* Auth = Sub<UFirebaseAuthSubsystem>();
			return Auth ? Auth->GetPid() : FString();
		}
		int64 ServerNow() const
		{
			const UGameClockSubsystem* Clock = Sub<UGameClockSubsystem>();
			return Clock && Clock->IsServerTimeValid() ? Clock->GetServerNowUnix() : 0;
		}

		void Next(double Now)
		{
			Phase = static_cast<ESmokePhase>(static_cast<int32>(Phase) + 1);
			PhaseStarted = Now;
			bStepSent = false;
			CountBefore = 0;
		}

		// 1단계 실패는 그 단계만 기록하고 2단계로 넘어간다 ― 가속권 소진 같은 계정 상태가 2단계 점검을 막지 않게
		bool SkipToPhase2(double Now)
		{
			Phase = ESmokePhase::SessionStart;
			PhaseStarted = Now;
			bStepSent = false;
			CountBefore = 0;
			return false;
		}

		void ReleaseHooks()
		{
			if (bCaptureRegistered)
			{
				GLog->RemoveOutputDevice(&Capture);
				bCaptureRegistered = false;
			}
			if (URankingManagerSubsystem* Ranking = HookedRanking.Get())
			{
				Ranking->OnLeaderboardLoaded.Remove(TopHandle);
				Ranking->OnOwnRankLoaded.Remove(AroundHandle);
				Ranking->OnCitySnapshotLoaded.Remove(CityHandle);
			}
			HookedRanking.Reset();
			TopHandle.Reset();
			AroundHandle.Reset();
			CityHandle.Reset();
		}

		// 응답 방송을 받아 둔다 ― 실패는 방송이 없거나(around·404) 탭이 없어서 로그 줄로 판정한다
		URankingManagerSubsystem* HookRanking()
		{
			URankingManagerSubsystem* Ranking = Sub<URankingManagerSubsystem>();
			if (!Ranking || HookedRanking.Get() == Ranking)
			{
				return Ranking;
			}
			HookedRanking = Ranking;
			TopHandle = Ranking->OnLeaderboardLoaded.AddLambda([this](int32 Tab, const TArray<FRankingEntry>& Entries)
			{
				if (Tab == FRankingReadRules::MarketCapTab || Tab == FRankingReadRules::WeeklyRevenueTab)
				{
					Boards[Tab].bLoaded = true;
					Boards[Tab].Entries = Entries;
				}
			});
			AroundHandle = Ranking->OnOwnRankLoaded.AddLambda([this](int32 Tab, bool bRanked, int32 Rank, int64 Score)
			{
				if (Tab == FRankingReadRules::MarketCapTab || Tab == FRankingReadRules::WeeklyRevenueTab)
				{
					OwnRanks[Tab].bLoaded = true;
					OwnRanks[Tab].bRanked = bRanked;
					OwnRanks[Tab].Rank = Rank;
					OwnRanks[Tab].Score = Score;
				}
			});
			CityHandle = Ranking->OnCitySnapshotLoaded.AddLambda([this](const FString& Pid, const FCitySnapshot& Snapshot)
			{
				if (Pid == OwnPid())
				{
					bCityLoaded = true;
					FetchedCity = Snapshot;
				}
			});
			return Ranking;
		}

		TArray<FString> LinesWhere(TFunctionRef<bool(const FString&)> Predicate) const
		{
			TArray<FString> Out;
			for (const FString& Line : Capture.Copy())
			{
				if (Predicate(Line))
				{
					Out.Add(Line);
				}
			}
			return Out;
		}
		TArray<FString> LinesWith(const TCHAR* Needle) const
		{
			return LinesWhere([Needle](const FString& Line) { return LineHas(Line, Needle); });
		}

		// 서버 시총 미러(state.ranking) ― /player/state 와 보고 응답의 state 가 같은 값을 갱신한다
		bool ReadMirror(FServerRankingState& Out) const
		{
			const UCloudEconomySubsystem* Cloud = Sub<UCloudEconomySubsystem>();
			if (!Cloud || !Cloud->GetLastState().bHasRanking)
			{
				return false;
			}
			Out = Cloud->GetLastState().Ranking;
			return true;
		}
		static TSharedRef<FJsonObject> MirrorJson(const FServerRankingState& Mirror, bool bValid)
		{
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetBoolField(TEXT("valid"), bValid);
			Obj->SetStringField(TEXT("marketCapStr"), bValid && Mirror.bHasMarketCap ? LexToString(Mirror.MarketCap) : FString());
			Obj->SetNumberField(TEXT("weeklyRevenue"), bValid ? Mirror.WeeklyRevenue : 0);
			Obj->SetStringField(TEXT("weeklyKey"), bValid ? Mirror.WeeklyKey : FString());
			return Obj;
		}

		void AddCheck(const FString& Name, bool bOk, bool bFatal, const FString& Note)
		{
			const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Name);
			Row->SetBoolField(TEXT("ok"), bOk);
			Row->SetBoolField(TEXT("fatal"), bFatal);
			Row->SetStringField(TEXT("note"), Note);
			Checks.Add(MakeShared<FJsonValueObject>(Row));
			if (!bOk && bFatal)
			{
				Test->AddError(FString::Printf(TEXT("[LiveSmoke] %s 실패: %s"), *Name, *Note));
			}
			else
			{
				Test->AddInfo(FString::Printf(TEXT("[LiveSmoke] check %s=%s: %s"), *Name, bOk ? TEXT("ok") : TEXT("mismatch"), *Note));
			}
		}

		// 서버가 마지막으로 돌려준 값 ― 로컬 표시가 아니라 응답 state 기준
		void Record(const FString& Step, const FString& Note)
		{
			const UCloudEconomySubsystem* Cloud = Sub<UCloudEconomySubsystem>();
			const FServerEconomyState* State = Cloud ? &Cloud->GetLastState() : nullptr;
			const FGameSaveData* Data = SaveData();
			const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("step"), Step);
			Row->SetStringField(TEXT("note"), Note);
			Row->SetNumberField(TEXT("t"), FPlatformTime::Seconds() - Started);
			Row->SetBoolField(TEXT("stateValid"), State && State->bValid);
			Row->SetNumberField(TEXT("diamond"), State ? static_cast<double>(State->Wallet.Diamond) : -1.0);
			const int32* Tickets = State ? State->Inventory.Find(TicketKey) : nullptr;
			Row->SetNumberField(TEXT("accelerationTickets"), Tickets ? *Tickets : 0);
			Row->SetNumberField(TEXT("attendanceCycleDay"), State ? State->Attendance.CycleDay : -1);
			Row->SetStringField(TEXT("attendanceLastClaimDayKey"), State ? State->Attendance.LastClaimDayKey : FString());
			Row->SetNumberField(TEXT("pendingRewardClaims"), Data ? Data->PendingRewardClaims.Num() : -1);
			Row->SetNumberField(TEXT("pendingAccelerations"), Data ? Data->PendingOperationAccelerations.Num() : -1);
			Steps.Add(MakeShared<FJsonValueObject>(Row));
			Test->AddInfo(FString::Printf(TEXT("[LiveSmoke] %s: %s (diamond=%lld tickets=%d)"), *Step, *Note,
				State ? State->Wallet.Diamond : -1, Tickets ? *Tickets : 0));
		}

		// ===== 1단계 =====

		bool WaitReady(double Now)
		{
			const UCloudEconomySubsystem* Cloud = Sub<UCloudEconomySubsystem>();
			const UGameClockSubsystem* Clock = Sub<UGameClockSubsystem>();
			const UFirebaseAuthSubsystem* Auth = Sub<UFirebaseAuthSubsystem>();
			const bool bReady = Cloud && Cloud->IsEconomyReady() && Cloud->GetLastState().bValid
				&& Clock && Clock->IsServerTimeValid() && Auth && !Auth->GetPid().IsEmpty();
			if (!bReady)
			{
				if (Now - PhaseStarted > 120.0)
				{
					Test->AddError(FString::Printf(TEXT("로그인·서버 상태를 120초 안에 받지 못함 (economy=%d time=%d pid=%d)"),
						Cloud && Cloud->IsEconomyReady() ? 1 : 0, Clock && Clock->IsServerTimeValid() ? 1 : 0,
						Auth && !Auth->GetPid().IsEmpty() ? 1 : 0));
					return Finish();
				}
				return false;
			}
			// 첫 프레임 직후의 저널 재전송(이전 실행분)이 끝나길 잠깐 기다린다
			if (Now - PhaseStarted < 3.0) return false;
			Record(TEXT("ready"), TEXT("서버 상태 수신"));
			Next(Now);
			return false;
		}

		bool ClaimAttendance(double Now)
		{
			UAttendanceSubsystem* Attendance = Sub<UAttendanceSubsystem>();
			if (!Attendance || !Attendance->CanClaimToday())
			{
				Record(TEXT("attendance"), TEXT("오늘 이미 수령함 ― 건너뜀"));
				Phase = ESmokePhase::LaunchMail;
				PhaseStarted = Now;
				return false;
			}
			const bool bClaimed = Attendance->ClaimToday();
			Test->TestTrue(TEXT("출석 수령 요청이 나갔다"), bClaimed);
			Record(TEXT("attendance.request"), bClaimed ? TEXT("요청") : TEXT("요청 실패"));
			Next(Now);
			return false;
		}

		bool WaitRewardJournal(double Now, const TCHAR* Step)
		{
			const FGameSaveData* Data = SaveData();
			if (Data && !Data->PendingRewardClaims.IsEmpty())
			{
				if (Now - PhaseStarted > 60.0)
				{
					Test->AddError(FString::Printf(TEXT("%s 수령 응답을 60초 안에 받지 못함 (저널 %d건)"), Step, Data->PendingRewardClaims.Num()));
					Record(FString(Step) + TEXT(".timeout"), TEXT("응답 없음"));
					return SkipToPhase2(Now);
				}
				return false;
			}
			// 저널이 비면 서버 응답(성공·확정 거절)이 처리된 것 ― 결과 코드는 로그의 reward.claim 줄에 남는다
			Record(FString(Step) + TEXT(".done"), TEXT("저널 처리됨"));
			Next(Now);
			return false;
		}

		bool ClaimLaunchMail(double Now)
		{
			UMailboxSubsystem* Mailbox = Sub<UMailboxSubsystem>();
			const FMailEntry* Mail = Mailbox ? Mailbox->GetMails().FindByPredicate(
				[](const FMailEntry& Entry) { return Entry.SourceKey == LaunchMailID; }) : nullptr;
			bool bRequested = false;
			FString Note;
			if (Mail)
			{
				bRequested = Mailbox->ClaimMail(Mail->Id);
				Note = bRequested ? TEXT("우편함에서 수령") : TEXT("우편함 수령 실패");
			}
			else if (UCloudEconomySubsystem* Cloud = Sub<UCloudEconomySubsystem>())
			{
				// 이 사본은 로컬 모드에서 이미 받은 우편이라 목록에 없다 ― 서버 출처 키만 보내 서버 판정(지급 또는 ALREADY_CLAIMED)을 본다
				bRequested = Cloud->RequestRewardClaim({ CloudRewardSource::Mail(LaunchMailID) });
				Note = bRequested ? TEXT("우편함에 없음 ― 출처 키로 직접 요청") : TEXT("직접 요청 실패");
			}
			Test->TestTrue(TEXT("출시 선물 우편 수령 요청이 나갔다"), bRequested);
			Record(TEXT("mail.request"), Note);
			Next(Now);
			return false;
		}

		bool Accelerate(double Now)
		{
			UProjectOperationManager* Operations = Sub<UProjectOperationManager>();
			if (!Operations)
			{
				Test->AddError(TEXT("운영 매니저 없음"));
				return SkipToPhase2(Now);
			}
			FString Blocked;
			for (const FOperationData& Operation : Operations->GetActiveOperations())
			{
				const FOperationAccelerationQuote Quote = Operations->GetAccelerationQuote(Operation.BuildingID, false);
				if (!Quote.bCanUse)
				{
					Blocked += FString::Printf(TEXT("[%d: %s] "), Operation.BuildingID, *Quote.Error.ToString());
					continue;
				}
				FText Error;
				const bool bStarted = Operations->TryAccelerateOperation(Quote, false, Error);
				Test->TestTrue(FString::Printf(TEXT("운영 가속 요청이 나갔다 (건물 %d, 가속권 %d장): %s"),
					Operation.BuildingID, Quote.TicketsRequired, *Error.ToString()), bStarted);
				Record(TEXT("acceleration.request"), FString::Printf(TEXT("건물 %d · 가속권 %d장 · 예상 정산 %lld"),
					Operation.BuildingID, Quote.TicketsRequired, Quote.Payout));
				AcceleratedBuilding = Operation.BuildingID;
				Next(Now);
				return false;
			}
			// 사본에 진행 중인 운영이 없으면 플레이어 건물 하나에 검증용 운영을 세운다 ― 운영 상태는 클라 소유 입력이라
			// 서버는 식과 가속권 수만 검증하고, 세운 운영은 격리 사본에만 남는다
			if (Operations->GetActiveOperations().IsEmpty() && FixtureBuilding == INDEX_NONE)
			{
				FixtureBuilding = FindPlayerBuilding();
				if (FixtureBuilding == INDEX_NONE)
				{
					Test->AddError(TEXT("진행 중인 운영도, 운영을 세울 플레이어 건물도 없음"));
					return SkipToPhase2(Now);
				}
				FStageProgressData Stage;
				Stage.CompanyType = ECompanyType::IT;
				Stage.ProjectNumber = 4;
				Stage.ProjectID = 4;
				Stage.ProjectName = TEXT("LiveServerSmokeFixture");
				FStepRoundData& Step = Stage.Steps.AddDefaulted_GetRef();
				Step.DisciplineSlot = 0;
				Step.Weight = 1;
				Step.TargetScore = 100.0f;
				Step.AcquiredScore = 85.0f;
				const int32 Index = Operations->StartOperation(Stage, FixtureBuilding);
				Record(TEXT("acceleration.fixture"), FString::Printf(TEXT("진행 중 운영 0건 ― 건물 %d 에 검증용 운영 생성 (index %d)"),
					FixtureBuilding, Index));
				PhaseStarted = Now;
				return false;
			}
			if (FixtureBuilding != INDEX_NONE && Now - PhaseStarted < 10.0)
			{
				return false;
			}
			Test->AddError(FString::Printf(TEXT("가속할 수 있는 운영 없음 (운영 %d건) %s"),
				Operations->GetActiveOperations().Num(), *Blocked));
			Record(TEXT("acceleration"), TEXT("가속 가능한 운영 없음"));
			return SkipToPhase2(Now);
		}

		int32 FindPlayerBuilding() const
		{
			UGameInstance* Instance = GI();
			UWorld* GameWorld = Instance ? Instance->GetWorld() : nullptr;
			if (!GameWorld) return INDEX_NONE;
			for (TActorIterator<ABuildingBaseActor> It(GameWorld); It; ++It)
			{
				if (It->GetBuildingIndex() >= 0) return It->GetBuildingIndex();
			}
			return INDEX_NONE;
		}

		bool WaitAcceleration(double Now)
		{
			UProjectOperationManager* Operations = Sub<UProjectOperationManager>();
			if (Operations && Operations->HasPendingServerAcceleration(AcceleratedBuilding))
			{
				if (Now - PhaseStarted > 60.0)
				{
					Test->AddError(TEXT("운영 가속 응답을 60초 안에 받지 못함"));
					Record(TEXT("acceleration.timeout"), TEXT("응답 없음"));
					return SkipToPhase2(Now);
				}
				return false;
			}
			Record(TEXT("acceleration.done"), TEXT("저널 처리됨"));
			Next(Now);
			return false;
		}

		// ===== 2단계: 세션 =====

		static TSharedRef<FJsonObject> SessionLineJson(const FString& Line)
		{
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("line"), Line.Left(400));
			Obj->SetStringField(TEXT("op"), LineToken(Line, TEXT("op=")));
			Obj->SetNumberField(TEXT("offlineSeconds"), FCString::Atod(*LineToken(Line, TEXT("offline="))));
			const FString Unsynced = LineToken(Line, TEXT("unsynced="));
			if (Unsynced.IsEmpty())
			{
				Obj->SetField(TEXT("unsyncedUsed"), MakeShared<FJsonValueNull>());
			}
			else
			{
				Obj->SetNumberField(TEXT("unsyncedUsed"), FCString::Atod(*Unsynced));
			}
			Obj->SetBoolField(TEXT("replayed"), LineToken(Line, TEXT("replayed=")) == TEXT("1"));
			Obj->SetNumberField(TEXT("ms"), FCString::Atoi(*LineToken(Line, TEXT("ms="))));
			return Obj;
		}

		void AddSessionState(const TSharedRef<FJsonObject>& Obj) const
		{
			const UPlayerSessionSubsystem* Session = Sub<UPlayerSessionSubsystem>();
			Obj->SetNumberField(TEXT("unsyncedNow"), Session ? Session->GetUnsyncedOnlineSeconds() : -1.0);
			Obj->SetNumberField(TEXT("intervalEndUnix"), Session && Session->GetOfflineGainsIntervalEndUtc().GetTicks() > 0
				? static_cast<double>(Session->GetOfflineGainsIntervalEndUtc().ToUnixTimestamp()) : 0.0);
			Obj->SetBoolField(TEXT("journalPending"), Session && Session->GetPendingOpenJournal().IsPending());
		}

		// 열기 결과 판정: ok 줄 / 포기 줄(msg= 가 붙는다) / 재시도 줄(msg 없음 ― 계속 기다린다)
		bool WaitSessionStart(double Now)
		{
			const TArray<FString> Lines = LinesWith(TEXT("[PlayerSession] start "));
			const TArray<FString> Oks = LinesWith(TEXT("[PlayerSession] start ok"));
			const TArray<FString> Abandons = LinesWhere([](const FString& Line)
			{
				return LineHas(Line, TEXT("[PlayerSession] start fail")) && LineHas(Line, TEXT(" msg="));
			});
			const bool bTimedOut = Now - PhaseStarted > 60.0;
			if (Oks.IsEmpty() && Abandons.IsEmpty() && !bTimedOut)
			{
				return false;
			}

			const TSharedRef<FJsonObject> Obj = !Oks.IsEmpty() ? SessionLineJson(Oks.Last()) : MakeShared<FJsonObject>();
			const FString Status = !Oks.IsEmpty() ? TEXT("ok") : (!Abandons.IsEmpty() ? TEXT("abandoned") : TEXT("timeout"));
			Obj->SetStringField(TEXT("status"), Status);
			Obj->SetNumberField(TEXT("okCount"), Oks.Num());
			Obj->SetArrayField(TEXT("lines"), ToJsonLines(Lines));
			AddSessionState(Obj);
			SessionStartJson = Obj;
			bSessionStartOk = !Oks.IsEmpty();

			AddCheck(TEXT("session.start"), bSessionStartOk, true,
				bSessionStartOk ? FString::Printf(TEXT("offline=%s unsynced=%s replayed=%s"),
					*LineToken(Oks.Last(), TEXT("offline=")), *LineToken(Oks.Last(), TEXT("unsynced=")), *LineToken(Oks.Last(), TEXT("replayed=")))
				: (Abandons.IsEmpty() ? FString(TEXT("60초 안에 start 결과 없음")) : Abandons.Last().Left(300)));
			Record(TEXT("session.start"), Status);
			Next(Now);
			return false;
		}

		bool SessionResume(double Now)
		{
			UPlayerSessionSubsystem* Session = Sub<UPlayerSessionSubsystem>();
			if (!bStepSent)
			{
				CountBefore = LinesWith(TEXT("[PlayerSession] resume ")).Num();
				if (Session)
				{
					Session->Open(ESessionOpenKind::Resume);
				}
				bStepSent = true;
				return false;
			}

			TArray<FString> NewLines = LinesWith(TEXT("[PlayerSession] resume "));
			NewLines.RemoveAt(0, FMath::Min(CountBefore, NewLines.Num()));
			const FString* Ok = NewLines.FindByPredicate([](const FString& Line) { return LineHas(Line, TEXT("resume ok")); });
			const FString* Abandon = NewLines.FindByPredicate([](const FString& Line)
			{
				return LineHas(Line, TEXT("resume fail")) && LineHas(Line, TEXT(" msg="));
			});
			const bool bTimedOut = Now - PhaseStarted > 60.0;
			if (!Ok && !Abandon && !bTimedOut)
			{
				return false;
			}

			const TSharedRef<FJsonObject> Obj = Ok ? SessionLineJson(*Ok) : MakeShared<FJsonObject>();
			const FString Status = Ok ? TEXT("ok") : (Abandon ? TEXT("abandoned") : TEXT("timeout"));
			Obj->SetStringField(TEXT("status"), Status);
			Obj->SetArrayField(TEXT("lines"), ToJsonLines(NewLines));
			AddSessionState(Obj);
			SessionResumeJson = Obj;

			AddCheck(TEXT("session.resume"), Ok != nullptr, true,
				Ok ? FString::Printf(TEXT("offline=%s unsynced=%s replayed=%s"),
					*LineToken(*Ok, TEXT("offline=")), *LineToken(*Ok, TEXT("unsynced=")), *LineToken(*Ok, TEXT("replayed=")))
				: (Abandon ? Abandon->Left(300) : FString(TEXT("60초 안에 resume 결과 없음 (start 포기 시 resume 도 보내지 않는다)"))));
			if (Ok)
			{
				// 방금 연 세션이라 서버 공백 ≈ 미동기 온라인 초 ― 남는 오프라인은 몇 초여야 한다
				const double Offline = FCString::Atod(*LineToken(*Ok, TEXT("offline=")));
				AddCheck(TEXT("session.resume.offlineSmall"), Offline <= 60.0, false, FString::Printf(TEXT("offline=%.0f (기대 ≤ 60)"), Offline));
			}
			Record(TEXT("session.resume"), Status);
			Next(Now);
			return false;
		}

		// ===== 2단계: 강제 랭킹 보고 =====

		bool ForceRankingReport(double Now)
		{
			URankingManagerSubsystem* Ranking = HookRanking();
			if (!bStepSent)
			{
				bMirrorBeforeValid = ReadMirror(MirrorBefore);
				bStepSent = true;
			}
			if (Now - PhaseStarted > 150.0)
			{
				ReportOutcome = ReportOpId.IsEmpty() ? TEXT("not-sent") : TEXT("timeout");
				AddCheck(TEXT("ranking.report"), false, true, FString::Printf(TEXT("150초 안에 수락 응답 없음 (op=%s, 시도 %d)"),
					*ReportOpId.Left(8), ReportAttempts));
				Record(TEXT("ranking.report"), ReportOutcome);
				Next(Now);
				return false;
			}

			if (ReportOpId.IsEmpty())
			{
				// 클라 60초 가드(로그인 직후 자동 보고) 안에서는 ReportToServer 가 조용히 돌아온다 ― 새 저널이 생길 때까지 두드린다
				if (!Ranking || Now - LastAttempt < 5.0)
				{
					return false;
				}
				LastAttempt = Now;
				const FGameSaveData* Before = SaveData();
				ReportOpBefore = Before ? Before->PendingRankingReport.OpId : FString();
				Ranking->ReportToServer(/*bForce=*/true);
				const FGameSaveData* After = SaveData();
				if (After && After->PendingRankingReport.IsPending() && After->PendingRankingReport.OpId != ReportOpBefore)
				{
					ReportOpId = After->PendingRankingReport.OpId;
					ReportMarketCapSent = After->PendingRankingReport.MarketCap;
					ReportWeeklySent = After->PendingRankingReport.WeeklyDelta;
					ReportSentUnix = ServerNow();
					++ReportAttempts;
					Record(TEXT("ranking.report.request"), FString::Printf(TEXT("op=%s marketCap=%lld weeklyDelta=%lld"),
						*ReportOpId.Left(8), ReportMarketCapSent, ReportWeeklySent));
				}
				return false;
			}

			const FString Short = ReportOpId.Left(8);
			const TArray<FString> OpLines = LinesWhere([&Short](const FString& Line)
			{
				return LineHas(Line, *(TEXT("op=") + Short));
			});
			const FString* Accepted = OpLines.FindByPredicate([](const FString& Line) { return LineHas(Line, TEXT("랭킹 보고 수락")); });
			const FString* Throttled = OpLines.FindByPredicate([](const FString& Line) { return LineHas(Line, TEXT("랭킹 보고 보류")); });
			const FString* Rejected = OpLines.FindByPredicate([](const FString& Line) { return LineHas(Line, TEXT("랭킹 보고 거절")); });

			if (Throttled && ReportAttempts < 3)
			{
				// 서버 60초 가드 ― 실패가 아니다. 새 opId 로 다시 보낸다
				Record(TEXT("ranking.report.throttled"), FString::Printf(TEXT("op=%s ― 다시 보낸다"), *Short));
				ReportOpId.Reset();
				return false;
			}
			if (!Accepted && !Rejected && !Throttled)
			{
				return false;
			}

			ReportDoneUnix = ServerNow();
			bMirrorAfterValid = ReadMirror(MirrorAfter);
			ReportOutcome = Accepted ? TEXT("accepted") : (Rejected ? TEXT("rejected") : TEXT("throttled"));
			bReportReplayed = Accepted && LineToken(*Accepted, TEXT("replayed=")) == TEXT("1");
			const FString MirrorText = bMirrorAfterValid ? LexToString(MirrorAfter.MarketCap) : FString(TEXT("-"));
			AddCheck(TEXT("ranking.report"), Accepted != nullptr, Rejected != nullptr,
				FString::Printf(TEXT("%s op=%s sent=%lld mirror=%s weekly=%d"), *ReportOutcome, *Short, ReportMarketCapSent,
					*MirrorText, bMirrorAfterValid ? MirrorAfter.WeeklyRevenue : 0));
			if (Accepted && bMirrorAfterValid)
			{
				AddCheck(TEXT("ranking.report.mirror"), MirrorAfter.bHasMarketCap && MirrorAfter.MarketCap == ReportMarketCapSent, true,
					FString::Printf(TEXT("보낸 시총 %lld == 응답 미러 %s"), ReportMarketCapSent, *MirrorText));
			}
			Record(TEXT("ranking.report"), ReportOutcome);
			Next(Now);
			return false;
		}

		TSharedRef<FJsonObject> ReportJson() const
		{
			const FString Short = ReportOpId.Left(8);
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("outcome"), ReportOutcome);
			Obj->SetStringField(TEXT("op"), ReportOpId);
			Obj->SetNumberField(TEXT("attempts"), ReportAttempts);
			Obj->SetBoolField(TEXT("replayed"), bReportReplayed);
			Obj->SetStringField(TEXT("sentMarketCap"), LexToString(ReportMarketCapSent));
			Obj->SetStringField(TEXT("sentWeeklyDelta"), LexToString(ReportWeeklySent));
			Obj->SetNumberField(TEXT("sentServerUnix"), static_cast<double>(ReportSentUnix));
			Obj->SetNumberField(TEXT("doneServerUnix"), static_cast<double>(ReportDoneUnix));
			Obj->SetObjectField(TEXT("mirrorBefore"), MirrorJson(MirrorBefore, bMirrorBeforeValid));
			Obj->SetObjectField(TEXT("mirrorAfter"), MirrorJson(MirrorAfter, bMirrorAfterValid));
			Obj->SetArrayField(TEXT("lines"), ToJsonLines(Short.IsEmpty() ? TArray<FString>() : LinesWhere([&Short](const FString& Line)
			{
				return LineHas(Line, *(TEXT("op=") + Short));
			})));
			return Obj;
		}

		// ===== 2단계: 보드 · 내 순위 =====

		static FString BoardFailNeedle(int32 Tab, const TCHAR* Action)
		{
			// 매니저 결과 줄만 센다 ― FCloudHttp 실패 줄(`fail code=`)은 board= 가 없어 같은 요청이 두 번 세지지 않는다
			return FString::Printf(TEXT("] %s fail board=%s"), Action, *FRankingReadRules::BoardNameFromTab(Tab));
		}

		bool ReadBoard(double Now, int32 Tab)
		{
			URankingManagerSubsystem* Ranking = HookRanking();
			const FString Board = FRankingReadRules::BoardNameFromTab(Tab);
			const FString FailNeedle = BoardFailNeedle(Tab, TEXT("ranking.top"));
			if (!bStepSent)
			{
				Boards[Tab].FailBefore = LinesWith(*FailNeedle).Num();
				if (Ranking)
				{
					Ranking->FetchLeaderboard(Tab);
				}
				bStepSent = true;
				return false;
			}
			const bool bFailed = LinesWith(*FailNeedle).Num() > Boards[Tab].FailBefore;
			if (!Boards[Tab].bLoaded && !bFailed && Now - PhaseStarted <= 30.0)
			{
				return false;
			}
			if (Boards[Tab].bLoaded && Ranking)
			{
				Boards[Tab].BuiltAt = Ranking->GetLeaderboardBuiltAt(Tab);
			}
			AddCheck(TEXT("ranking.top.") + Board, Boards[Tab].bLoaded, true, Boards[Tab].bLoaded
				? FString::Printf(TEXT("rows=%d builtAt=%lld"), Boards[Tab].Entries.Num(), Boards[Tab].BuiltAt)
				: (bFailed ? LinesWith(*FailNeedle).Last().Left(300) : FString(TEXT("30초 안에 응답 없음"))));
			Record(TEXT("ranking.top.") + Board, Boards[Tab].bLoaded ? TEXT("ok") : TEXT("fail"));
			Next(Now);
			return false;
		}

		bool ReadOwnRank(double Now, int32 Tab)
		{
			URankingManagerSubsystem* Ranking = HookRanking();
			const FString Board = FRankingReadRules::BoardNameFromTab(Tab);
			const FString FailNeedle = BoardFailNeedle(Tab, TEXT("ranking.around"));
			if (!bStepSent)
			{
				OwnRanks[Tab].FailBefore = LinesWith(*FailNeedle).Num();
				if (Ranking)
				{
					// 화면은 상위 100 밖일 때만 부르지만, 색인 확인(R5)을 위해 두 탭 모두 실서버에 보낸다
					Ranking->FetchOwnRank(Tab);
				}
				bStepSent = true;
				return false;
			}
			const bool bFailed = LinesWith(*FailNeedle).Num() > OwnRanks[Tab].FailBefore;
			if (!OwnRanks[Tab].bLoaded && !bFailed && Now - PhaseStarted <= 30.0)
			{
				return false;
			}
			const FOwnRankRead& Read = OwnRanks[Tab];
			AddCheck(TEXT("ranking.around.") + Board, Read.bLoaded, true, Read.bLoaded
				? FString::Printf(TEXT("ranked=%d rank=%d score=%lld"), Read.bRanked ? 1 : 0, Read.Rank, Read.Score)
				: (bFailed ? LinesWith(*FailNeedle).Last().Left(300) : FString(TEXT("30초 안에 응답 없음"))));
			Record(TEXT("ranking.around.") + Board, Read.bLoaded ? TEXT("ok") : TEXT("fail"));
			Next(Now);
			return false;
		}

		const FRankingEntry* OwnRow(int32 Tab) const
		{
			const FString Pid = OwnPid();
			return Boards[Tab].Entries.FindByPredicate([&Pid](const FRankingEntry& Entry) { return Entry.Pid == Pid; });
		}

		// 보드는 15분 스냅샷이다 ― 마지막 수락 보고보다 늦게 만들어졌을 때만 미러·실시간 순위와 같아야 한다
		bool IsBoardFresh(int32 Tab) const
		{
			return Boards[Tab].BuiltAt > 0 && ReportDoneUnix > 0 && Boards[Tab].BuiltAt >= ReportDoneUnix;
		}

		TSharedRef<FJsonObject> BoardJson(int32 Tab) const
		{
			const FBoardRead& Read = Boards[Tab];
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetBoolField(TEXT("loaded"), Read.bLoaded);
			Obj->SetNumberField(TEXT("builtAt"), static_cast<double>(Read.BuiltAt));
			const int64 NowUnix = ServerNow();
			Obj->SetNumberField(TEXT("builtAgeSeconds"), Read.BuiltAt > 0 && NowUnix > 0 ? static_cast<double>(NowUnix - Read.BuiltAt) : -1.0);
			Obj->SetNumberField(TEXT("rows"), Read.Entries.Num());
			Obj->SetBoolField(TEXT("freshAfterReport"), IsBoardFresh(Tab));
			if (const FRankingEntry* Row = OwnRow(Tab))
			{
				const TSharedRef<FJsonObject> Own = MakeShared<FJsonObject>();
				Own->SetNumberField(TEXT("rank"), Row->Rank);
				Own->SetStringField(TEXT("score"), LexToString(Row->TotalRevenue));
				Own->SetStringField(TEXT("displayName"), Row->DisplayName);
				Obj->SetObjectField(TEXT("ownRow"), Own);
			}
			else
			{
				Obj->SetField(TEXT("ownRow"), MakeShared<FJsonValueNull>());
			}
			TArray<TSharedPtr<FJsonValue>> Top;
			for (int32 Index = 0; Index < FMath::Min(3, Read.Entries.Num()); ++Index)
			{
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("pid"), Read.Entries[Index].Pid);
				Entry->SetNumberField(TEXT("rank"), Read.Entries[Index].Rank);
				Entry->SetStringField(TEXT("score"), LexToString(Read.Entries[Index].TotalRevenue));
				Top.Add(MakeShared<FJsonValueObject>(Entry));
			}
			Obj->SetArrayField(TEXT("top3"), Top);
			const FString FailNeedle = BoardFailNeedle(Tab, TEXT("ranking.top"));
			Obj->SetArrayField(TEXT("failLines"), ToJsonLines(LinesWith(*FailNeedle)));
			return Obj;
		}

		TSharedRef<FJsonObject> OwnRankJson(int32 Tab) const
		{
			const FOwnRankRead& Read = OwnRanks[Tab];
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetBoolField(TEXT("loaded"), Read.bLoaded);
			Obj->SetBoolField(TEXT("ranked"), Read.bRanked);
			Obj->SetNumberField(TEXT("rank"), Read.Rank);
			Obj->SetStringField(TEXT("score"), LexToString(Read.Score));
			const FString Action = FString::Printf(TEXT("ranking.around ok board=%s"), *FRankingReadRules::BoardNameFromTab(Tab));
			const FString FailNeedle = BoardFailNeedle(Tab, TEXT("ranking.around"));
			Obj->SetArrayField(TEXT("lines"), ToJsonLines(LinesWhere([&Action, &FailNeedle](const FString& Line)
			{
				return LineHas(Line, *Action) || LineHas(Line, *FailNeedle);
			})));
			return Obj;
		}

		// ===== 2단계: 도시 =====

		static bool IsCityUploadResult(const FString& Line)
		{
			// 매니저 결과 줄(accepted= 포함)만 ― FCloudHttp 실패 줄은 http= 를 싣는다
			return LineHas(Line, TEXT("] city.snapshot ")) && LineHas(Line, TEXT(" accepted="));
		}

		static TSharedRef<FJsonObject> CityLineJson(const FString& Line)
		{
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("line"), Line.Left(400));
			Obj->SetBoolField(TEXT("accepted"), LineToken(Line, TEXT("accepted=")) == TEXT("1"));
			Obj->SetStringField(TEXT("reason"), LineToken(Line, TEXT("reason=")));
			Obj->SetNumberField(TEXT("bytes"), FCString::Atoi(*LineToken(Line, TEXT("bytes="))));
			const FString Buildings = LineToken(Line, TEXT("buildings="));
			Obj->SetNumberField(TEXT("buildingCount"), Buildings.IsEmpty() ? -1 : FCString::Atoi(*Buildings));
			Obj->SetStringField(TEXT("code"), LineToken(Line, TEXT("code=")));
			return Obj;
		}

		bool UploadCity(double Now)
		{
			URankingManagerSubsystem* Ranking = HookRanking();
			if (!bStepSent)
			{
				CountBefore = LinesWhere([](const FString& Line) { return IsCityUploadResult(Line); }).Num();
				if (Ranking)
				{
					Ranking->UploadCitySnapshot();
				}
				bStepSent = true;
				return false;
			}
			TArray<FString> All = LinesWhere([](const FString& Line) { return IsCityUploadResult(Line); });
			const bool bNewLine = All.Num() > CountBefore;
			// 세션 첫 업로드가 이미 끝났으면 정책이 Skip 해 줄이 안 생긴다 ― 응답 시간만큼만 기다린다
			if (!bNewLine && Now - PhaseStarted <= 10.0)
			{
				return false;
			}

			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			TArray<FString> Explicit = All;
			Explicit.RemoveAt(0, FMath::Min(CountBefore, Explicit.Num()));
			Obj->SetStringField(TEXT("explicitCall"), Explicit.IsEmpty() ? TEXT("skipped (세션 첫 업로드 완료 · 외형 변화 없음)") : TEXT("result line"));
			Obj->SetArrayField(TEXT("explicitLines"), ToJsonLines(Explicit));
			Obj->SetArrayField(TEXT("allLines"), ToJsonLines(All));
			const FString* First = All.FindByPredicate([](const FString& Line) { return LineHas(Line, TEXT("reason=first")); });
			Obj->SetField(TEXT("first"), ObjectOrNull(First ? TSharedPtr<FJsonObject>(CityLineJson(*First)) : TSharedPtr<FJsonObject>()));
			const int32 LastAccepted = All.FindLastByPredicate([](const FString& Line)
			{
				return LineHas(Line, TEXT("city.snapshot ok accepted=1"));
			});
			Obj->SetField(TEXT("lastAccepted"), ObjectOrNull(LastAccepted != INDEX_NONE
				? TSharedPtr<FJsonObject>(CityLineJson(All[LastAccepted])) : TSharedPtr<FJsonObject>()));
			CityUploadJson = Obj;

			const int32 LastFail = All.FindLastByPredicate([](const FString& Line) { return LineHas(Line, TEXT("city.snapshot fail")); });
			const bool bLastIsFail = LastFail != INDEX_NONE && LastFail == All.Num() - 1;
			AddCheck(TEXT("city.snapshot"), !All.IsEmpty() && !bLastIsFail, true, All.IsEmpty()
				? FString(TEXT("이번 실행에 업로드 결과 줄이 하나도 없음"))
				: All.Last().Left(300));
			Record(TEXT("city.snapshot"), All.IsEmpty() ? TEXT("none") : (bLastIsFail ? TEXT("fail") : TEXT("ok")));
			Next(Now);
			return false;
		}

		int32 AcceptedUploadBuildingCount() const
		{
			const TArray<FString> Accepted = LinesWith(TEXT("city.snapshot ok accepted=1"));
			if (Accepted.IsEmpty())
			{
				return INDEX_NONE;
			}
			const FString Buildings = LineToken(Accepted.Last(), TEXT("buildings="));
			return Buildings.IsEmpty() ? INDEX_NONE : FCString::Atoi(*Buildings);
		}

		bool FetchCity(double Now)
		{
			URankingManagerSubsystem* Ranking = HookRanking();
			const FString Pid = OwnPid();
			const FString FailNeedle = FString::Printf(TEXT("] city.get fail pid=%s"), *Pid.Left(8));
			if (!bStepSent)
			{
				CityFetchFailBefore = LinesWith(*FailNeedle).Num();
				if (Ranking)
				{
					Ranking->FetchCitySnapshot(Pid);
				}
				bStepSent = true;
				return false;
			}
			const bool bFailed = LinesWith(*FailNeedle).Num() > CityFetchFailBefore;
			if (!bCityLoaded && !bFailed && Now - PhaseStarted <= 30.0)
			{
				return false;
			}

			const FGameSaveData* Data = SaveData();
			const int32 LocalBuildings = Data ? Data->Buildings.Num() : -1;
			const int32 Uploaded = AcceptedUploadBuildingCount();
			AddCheck(TEXT("city.get"), bCityLoaded, true, bCityLoaded
				? FString::Printf(TEXT("buildings=%d"), FetchedCity.Buildings.Num())
				: (bFailed ? LinesWith(*FailNeedle).Last().Left(300) : FString(TEXT("30초 안에 응답 없음"))));
			if (bCityLoaded)
			{
				// 이번 실행에 수락된 업로드가 없으면(쓰로틀) 서버 사본이 이전 실행 것이라 불일치가 계약 위반이 아니다
				const bool bAcceptedThisRun = Uploaded != INDEX_NONE;
				AddCheck(TEXT("city.roundTrip.local"), FetchedCity.Buildings.Num() == LocalBuildings, bAcceptedThisRun,
					FString::Printf(TEXT("서버 %d == 로컬 %d (이번 실행 수락 업로드 %s)"), FetchedCity.Buildings.Num(), LocalBuildings,
						bAcceptedThisRun ? TEXT("있음") : TEXT("없음")));
				if (bAcceptedThisRun)
				{
					AddCheck(TEXT("city.roundTrip.uploaded"), FetchedCity.Buildings.Num() == Uploaded, true,
						FString::Printf(TEXT("서버 %d == 업로드 응답 buildingCount %d"), FetchedCity.Buildings.Num(), Uploaded));
				}
			}
			Record(TEXT("city.get"), bCityLoaded ? TEXT("ok") : TEXT("fail"));
			Next(Now);
			return false;
		}

		TSharedRef<FJsonObject> CityJson() const
		{
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetField(TEXT("upload"), ObjectOrNull(CityUploadJson));
			const FGameSaveData* Data = SaveData();
			const TSharedRef<FJsonObject> Local = MakeShared<FJsonObject>();
			Local->SetNumberField(TEXT("buildings"), Data ? Data->Buildings.Num() : -1);
			Local->SetNumberField(TEXT("hqLevel"), Data ? Data->HQLevel : -1);
			Obj->SetObjectField(TEXT("local"), Local);
			const TSharedRef<FJsonObject> Fetched = MakeShared<FJsonObject>();
			Fetched->SetBoolField(TEXT("loaded"), bCityLoaded);
			Fetched->SetNumberField(TEXT("buildings"), bCityLoaded ? FetchedCity.Buildings.Num() : -1);
			Fetched->SetNumberField(TEXT("hqLevel"), bCityLoaded ? FetchedCity.HQLevel : -1);
			Fetched->SetNumberField(TEXT("clearedCompanyKeys"), bCityLoaded ? FetchedCity.ClearedCompanyKeys.Num() : -1);
			Fetched->SetArrayField(TEXT("lines"), ToJsonLines(LinesWith(TEXT("] city.get "))));
			Obj->SetObjectField(TEXT("fetched"), Fetched);
			Obj->SetNumberField(TEXT("uploadedBuildingCount"), AcceptedUploadBuildingCount());
			Obj->SetBoolField(TEXT("buildingCountEqual"), bCityLoaded && Data && FetchedCity.Buildings.Num() == Data->Buildings.Num());
			Obj->SetBoolField(TEXT("hqLevelEqual"), bCityLoaded && Data && FetchedCity.HQLevel == Data->HQLevel);
			return Obj;
		}

		// ===== 2단계: 교차 확인 =====

		void Evaluate()
		{
			const FBoardRead& Cap = Boards[FRankingReadRules::MarketCapTab];
			const FRankingEntry* Row = OwnRow(FRankingReadRules::MarketCapTab);
			const bool bFresh = IsBoardFresh(FRankingReadRules::MarketCapTab);
			const FString Lag = FString::Printf(TEXT("builtAt=%lld reportDone=%lld %s"), Cap.BuiltAt, ReportDoneUnix,
				bFresh ? TEXT("(보고 뒤 보드)") : TEXT("(보고 전 보드 ― 스냅샷 지연)"));
			if (Cap.bLoaded && Row && bMirrorAfterValid)
			{
				AddCheck(TEXT("board.marketCap.ownScore=mirrorAfter"), Row->TotalRevenue == MirrorAfter.MarketCap, bFresh,
					FString::Printf(TEXT("행 %lld · 보고 뒤 미러 %lld · 보고 전 미러 %s · %s"), Row->TotalRevenue, MirrorAfter.MarketCap,
						bMirrorBeforeValid ? *LexToString(MirrorBefore.MarketCap) : TEXT("-"), *Lag));
			}
			else if (Cap.bLoaded)
			{
				AddCheck(TEXT("board.marketCap.ownRow"), Row != nullptr, false,
					FString::Printf(TEXT("내 행 %s · 미러 %s · %s"), Row ? TEXT("있음") : TEXT("없음"),
						bMirrorAfterValid ? *LexToString(MirrorAfter.MarketCap) : TEXT("-"), *Lag));
			}

			const FOwnRankRead& Around = OwnRanks[FRankingReadRules::MarketCapTab];
			if (Around.bLoaded && Row)
			{
				AddCheck(TEXT("around.marketCap.rank=boardRank"), Around.bRanked && Around.Rank == Row->Rank, bFresh,
					FString::Printf(TEXT("around %d · 보드 %d · %s"), Around.Rank, Row->Rank, *Lag));
			}
			if (Around.bLoaded && bMirrorAfterValid)
			{
				// around 는 실시간 count() 지만 인스턴스 캐시 60초가 있다 ― 기록만 한다
				AddCheck(TEXT("around.marketCap.score=mirrorAfter"), Around.Score == MirrorAfter.MarketCap, false,
					FString::Printf(TEXT("around %lld · 미러 %lld"), Around.Score, MirrorAfter.MarketCap));
			}

			const FOwnRankRead& Weekly = OwnRanks[FRankingReadRules::WeeklyRevenueTab];
			if (Weekly.bLoaded && bMirrorAfterValid)
			{
				const bool bExpectRanked = MirrorAfter.WeeklyRevenue > 0;
				AddCheck(TEXT("around.weekly.ranked=mirrorWeekly>0"), Weekly.bRanked == bExpectRanked, false,
					FString::Printf(TEXT("ranked=%d · 미러 주간 %d (%s)"), Weekly.bRanked ? 1 : 0, MirrorAfter.WeeklyRevenue, *MirrorAfter.WeeklyKey));
			}
		}

		TSharedRef<FJsonObject> Phase2Json() const
		{
			const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			const TSharedRef<FJsonObject> Session = MakeShared<FJsonObject>();
			Session->SetField(TEXT("start"), ObjectOrNull(SessionStartJson));
			Session->SetField(TEXT("resume"), ObjectOrNull(SessionResumeJson));
			Obj->SetObjectField(TEXT("session"), Session);
			Obj->SetObjectField(TEXT("rankingReport"), ReportJson());

			const TSharedRef<FJsonObject> BoardsObj = MakeShared<FJsonObject>();
			const TSharedRef<FJsonObject> RanksObj = MakeShared<FJsonObject>();
			const int32 Tabs[] = { FRankingReadRules::MarketCapTab, FRankingReadRules::WeeklyRevenueTab };
			for (const int32 Tab : Tabs)
			{
				BoardsObj->SetObjectField(FRankingReadRules::BoardNameFromTab(Tab), BoardJson(Tab));
				RanksObj->SetObjectField(FRankingReadRules::BoardNameFromTab(Tab), OwnRankJson(Tab));
			}
			Obj->SetObjectField(TEXT("boards"), BoardsObj);
			Obj->SetObjectField(TEXT("ownRank"), RanksObj);
			Obj->SetObjectField(TEXT("city"), CityJson());
			Obj->SetNumberField(TEXT("serverNowUnix"), static_cast<double>(ServerNow()));

			// 이번 실행에 본 서버·전송 실패 줄 전부(FCloudHttp `fail code=` + 매니저 `fail`)
			Obj->SetArrayField(TEXT("serverErrors"), ToJsonLines(LinesWhere([](const FString& Line)
			{
				return LineHas(Line, TEXT(" fail "));
			})));
			Obj->SetArrayField(TEXT("checks"), Checks);
			return Obj;
		}

		bool Finish()
		{
			const TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
			Report->SetStringField(TEXT("pid"), OwnPid());
			Report->SetArrayField(TEXT("steps"), Steps);
			if (static_cast<int32>(Phase) >= static_cast<int32>(ESmokePhase::SessionStart))
			{
				Report->SetObjectField(TEXT("phase2"), Phase2Json());
			}
			ReleaseHooks();
			FString Out;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
			FJsonSerializer::Serialize(Report, Writer);
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("LiveServerSmoke");
			IFileManager::Get().MakeDirectory(*Dir, true);
			FFileHelper::SaveStringToFile(Out, *(Dir / TEXT("report.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			return true;
		}
	};
}

bool FCGRLiveServerEconomySmokeTest::RunTest(const FString& Parameters)
{
	// 실서버에 실제 거래를 보내므로 격리 사본 + 서버 경제 모드에서만 돈다 ― 일반 전체 실행에서는 건너뛴다
	if (!FPaths::ProjectSavedDir().Contains(CGRLiveServerSmoke::SavedMarker) || !UCGDevSettings::IsServerEconomy())
	{
		AddInfo(TEXT("격리 Saved_LiveServerSmoke + 서버 경제 모드가 아니라 건너뜀 (Tools/Backend/live_server_smoke.py)"));
		return true;
	}
	if (!GEngine || !GEngine->GameViewport)
	{
		AddError(TEXT("-game 게임 뷰포트가 필요"));
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<CGRLiveServerSmoke::FSmokeCommand>(this));
	return true;
}

#endif
