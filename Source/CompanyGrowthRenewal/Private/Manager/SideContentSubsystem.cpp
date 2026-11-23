#include "Manager/SideContentSubsystem.h"

#include "Data/RewardGrant.h"
#include "Data/CloudEconomyData.h"
#include "Data/SideContentRules.h"
#include "Manager/EmployeeManager.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Data/GameSaveData.h"
#include "Table/BusinessTripCardTable.h"
#include "Table/MenuUnlockData.h"
#include "Table/SideDungeonLootTable.h"
#include "Table/SkylineFloorTable.h"
#include "Table/SkylineTowerTable.h"
#include "Manager/TableManagerSubsystem.h"

namespace
{
	constexpr int32 DispatchCardsPerDay = 3;

	/** 같은 날 같은 건물이면 늘 같은 카드 — 재접속으로 다시 뽑지 못하게 한다. */
	int32 MakeCardSeed(const FString& DayKey, int32 BuildingIndex)
	{
		const uint32 Mixed = GetTypeHash(DayKey) ^ (static_cast<uint32>(BuildingIndex) * 2654435761u);
		return static_cast<int32>(Mixed & 0x7FFFFFFFu);
	}
}

void USideContentSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
		{
			SaveMgr->OnGameDataLoaded.AddUObject(this, &USideContentSubsystem::HandleGameDataLoaded);
		}
		if (UGameClockSubsystem* Clock = GI->GetSubsystem<UGameClockSubsystem>())
		{
			Clock->OnDayKeyChanged.AddUObject(this, &USideContentSubsystem::HandleDayKeyChanged);
			Clock->OnWeekKeyChanged.AddUObject(this, &USideContentSubsystem::HandleWeekKeyChanged);
			Clock->OnServerTimeValidityChanged.AddUObject(this, &USideContentSubsystem::HandleServerTimeValidityChanged);
		}
	}
}

void USideContentSubsystem::Deinitialize()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>()) SaveMgr->OnGameDataLoaded.RemoveAll(this);
		if (UGameClockSubsystem* Clock = GI->GetSubsystem<UGameClockSubsystem>())
		{
			Clock->OnDayKeyChanged.RemoveAll(this);
			Clock->OnWeekKeyChanged.RemoveAll(this);
			Clock->OnServerTimeValidityChanged.RemoveAll(this);
		}
	}
	Super::Deinitialize();
}

void USideContentSubsystem::SetSideContentData(const FSideContentSaveData& InData)
{
	Save = InData;
	bLoaded = true;
	OnSideContentChanged.Broadcast();
}

void USideContentSubsystem::HandleGameDataLoaded()
{
	// 세이브 핸드오프는 SetSideContentData 하나뿐 — 여기서 다시 읽으면 같은 방송의 앞선 쓰기를 덮는다
	// 아래 따라잡기가 게이트를 통과해야 하므로 호출 전에 세운다
	bLoaded = true;
	// 시계는 첫 폴링에서 방송하지 않는다(구독자가 자기 저장 키와 대조하는 계약) — 재접속만으로는
	// 입장권이 영구히 리필되지 않아 컨텐츠가 잠긴다. QuestSubsystem::RolloverIfNeeded 와 같은 처리.
	if (const UGameClockSubsystem* Clock = GetGameInstance() ? GetGameInstance()->GetSubsystem<UGameClockSubsystem>() : nullptr)
	{
		// 로드 직후 즉시 저장 금지(BACKEND_PLAYBOOK §2.6) — 리필 결과는 지연 저장으로 나간다
		RefillEntriesForDay(Clock->GetDayKey(), /*bShouldSave=*/false);
	}
	// 주 키도 첫 폴링에서는 방송되지 않는다 — 지난주 세이브를 여기서 따라잡는다(지연 저장)
	RolloverSkylineWeekIfNeeded(/*bShouldSave=*/false);
	OnSideContentChanged.Broadcast();
}

void USideContentSubsystem::HandleDayKeyChanged(const FString& NewDayKey)
{
	if (!bLoaded) return;
	RefillEntriesForDay(NewDayKey, /*bShouldSave=*/true);
}

void USideContentSubsystem::RefillEntriesForDay(const FString& NewDayKey, bool bShouldSave)
{
	if (NewDayKey.IsEmpty()) return;
	if (Save.LastRefillDayKey == NewDayKey) return;

	Save.LastRefillDayKey = NewDayKey;

	// 입장권 리필 (건물 축 1/일·최대 5 — 설계 §0-9). 출장은 입장권이 없고 슬롯 1개뿐이다.
	for (FSideBuildingState& State : Save.Buildings)
	{
		State.CourseEntries = FSideContentRules::RefillEntries(State.CourseEntries, 1, 5);
	}
	// 스카이라인 1장 = 등반 1회(층 단위 아님)라 3/10 이 아니라 2/5 다 (DECISION_RECORDS §13.2)
	Save.SkylineEntries = FSideContentRules::RefillEntries(Save.SkylineEntries, SkylineEntriesPerDay, SkylineEntryCap);

	if (bShouldSave)
	{
		RequestSave();
		OnSideContentChanged.Broadcast();
	}
}

int64 USideContentSubsystem::NowUnix() const
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (const UGameClockSubsystem* Clock = GI->GetSubsystem<UGameClockSubsystem>()) return Clock->GetServerNowUnix();
	}
	return 0;
}

bool USideContentSubsystem::IsServerTimeValid() const
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (const UGameClockSubsystem* Clock = GI->GetSubsystem<UGameClockSubsystem>()) return Clock->IsServerTimeValid();
	}
	return false;
}

int32 USideContentSubsystem::GetHQLevel() const
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>()) return SaveMgr->GetHQLevel();
	}
	return 0;
}

void USideContentSubsystem::RequestSave()
{
	++SaveRequestCount;
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>()) SaveMgr->SaveGameData();
	}
}

const FSideBuildingState* USideContentSubsystem::FindBuilding(int32 BuildingIndex) const
{
	return Save.Buildings.FindByPredicate([BuildingIndex](const FSideBuildingState& S) { return S.BuildingIndex == BuildingIndex; });
}

bool USideContentSubsystem::GetCompanyFeatureUnlock(int32 BuildingIndex, FName FeatureKey,
	int32& OutRequiredLevel, FText& OutDisplayName) const
{
	OutRequiredLevel = 0;
	OutDisplayName = FText::GetEmpty();
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return false;

	FCompanyFeatureUnlockTable UnlockRow;
	if (!TableMgr->GetCompanyFeatureUnlock(FeatureKey, UnlockRow)) return false;
	OutRequiredLevel = UnlockRow.RequiredCompanyLevel;
	OutDisplayName = UnlockRow.DisplayName;

	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
	if (!SaveData || BuildingIndex == INDEX_NONE) return false;
	const FBuildingEntitySaveData* OwnedBuilding = SaveData->GameData.Buildings.FindByPredicate(
		[BuildingIndex](const FBuildingEntitySaveData& Building) { return Building.BuildingIndex == BuildingIndex; });
	if (!OwnedBuilding || OwnedBuilding->BuildingData.CompanyType == ECompanyType::None
		|| OwnedBuilding->BuildingData.CompanyType == ECompanyType::Max) return false;
	return SaveMgr->GetBuildingTier(BuildingIndex) >= OutRequiredLevel;
}

FSideBuildingState& USideContentSubsystem::FindOrAddBuilding(int32 BuildingIndex)
{
	for (FSideBuildingState& State : Save.Buildings)
	{
		if (State.BuildingIndex == BuildingIndex) return State;
	}
	FSideBuildingState NewState;
	NewState.BuildingIndex = BuildingIndex;
	return Save.Buildings[Save.Buildings.Add(NewState)];
}

void USideContentSubsystem::RefreshDispatchCardsIfNewDay(FSideBuildingState& State)
{
	UGameInstance* GI = GetGameInstance();
	if (!GI) return;

	UGameClockSubsystem* Clock = GI->GetSubsystem<UGameClockSubsystem>();
	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!Clock || !TableMgr) return;

	const FString DayKey = Clock->GetDayKey();
	if (DayKey.IsEmpty()) return;
	if (State.DispatchCardDayKey == DayKey && State.DispatchCardKeys.Num() > 0) return;

	const TArray<FName>& AllCards = TableMgr->GetBusinessTripCardOrder();
	if (AllCards.Num() == 0) return;

	int32 RequiredLevel = 0;
	FText DisplayName;
	if (!GetCompanyFeatureUnlock(State.BuildingIndex, TEXT("BusinessTrip"), RequiredLevel, DisplayName)) return;
	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	if (!SaveMgr) return;
	const int32 CompanyLevel = SaveMgr->GetBuildingTier(State.BuildingIndex);
	TArray<FName> Eligible;
	for (const FName& CardKey : AllCards)
	{
		FBusinessTripCardTable Row;
		if (TableMgr->GetBusinessTripCard(CardKey, Row) && CompanyLevel >= Row.RequiredCompanyLevel) Eligible.Add(CardKey);
	}
	if (Eligible.Num() == 0) return;

	FRandomStream Rng(MakeCardSeed(DayKey, State.BuildingIndex));
	State.DispatchCardKeys.Reset();
	for (int32 i = 0; i < DispatchCardsPerDay && Eligible.Num() > 0; ++i)
	{
		const int32 Pick = Rng.RandRange(0, Eligible.Num() - 1);
		State.DispatchCardKeys.Add(Eligible[Pick]);
		Eligible.RemoveAt(Pick);
	}
	State.DispatchCardDayKey = DayKey;
}

TArray<FName> USideContentSubsystem::GetDispatchCards(int32 BuildingIndex)
{
	int32 RequiredLevel = 0;
	FText DisplayName;
	if (!GetCompanyFeatureUnlock(BuildingIndex, TEXT("BusinessTrip"), RequiredLevel, DisplayName)) return {};
	FSideBuildingState& State = FindOrAddBuilding(BuildingIndex);
	RefreshDispatchCardsIfNewDay(State);
	return State.DispatchCardKeys;
}

bool USideContentSubsystem::IsDispatchActive(int32 BuildingIndex) const
{
	const FSideBuildingState* State = FindBuilding(BuildingIndex);
	return State && State->DispatchSlot.IsActive();
}

int32 USideContentSubsystem::GetDispatchRemainingSeconds(int32 BuildingIndex) const
{
	const FSideBuildingState* State = FindBuilding(BuildingIndex);
	if (!State || !State->DispatchSlot.IsActive()) return 0;
	return static_cast<int32>(FMath::Max<int64>(0, State->DispatchSlot.EndUnix - NowUnix()));
}

bool USideContentSubsystem::IsDispatchClaimable(int32 BuildingIndex) const
{
	// 서버 시각이 무효면 잠근다 — 로컬 시계를 당겨 조기 수령하는 길을 막는 유일한 가드(설계 §모듈4)
	if (!IsServerTimeValid()) return false;
	const FSideBuildingState* State = FindBuilding(BuildingIndex);
	return State && State->DispatchSlot.IsActive() && NowUnix() >= State->DispatchSlot.EndUnix;
}

TArray<int32> USideContentSubsystem::AutoPickDispatchCrew(int32 BuildingIndex, FName CardKey) const
{
	UGameInstance* GI = GetGameInstance();
	if (!GI) return {};

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!TableMgr || !EmployeeMgr) return {};

	FBusinessTripCardTable Row;
	if (!TableMgr->GetBusinessTripCard(CardKey, Row)) return {};

	return FSideContentRules::AutoPickDispatchCrew(
		EmployeeMgr->GetAllEmployeesRef(), BuildingIndex, Row.RequiredDiscipline, Row.CrewCount, NowUnix());
}

int32 USideContentSubsystem::GetDispatchCrewScore(FName CardKey, const TArray<int32>& CrewIDs) const
{
	UGameInstance* GI = GetGameInstance();
	if (!GI) return 0;

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!TableMgr || !EmployeeMgr) return 0;

	FBusinessTripCardTable Row;
	if (!TableMgr->GetBusinessTripCard(CardKey, Row)) return 0;

	return FSideContentRules::SumDisciplinePoints(EmployeeMgr->GetAllEmployeesRef(), CrewIDs, Row.RequiredDiscipline);
}

EDispatchBlockReason USideContentSubsystem::GetDispatchBlockReason(int32 BuildingIndex, FName CardKey, const TArray<int32>& CrewIDs) const
{
	int32 RequiredLevel = 0;
	FText DisplayName;
	if (!GetCompanyFeatureUnlock(BuildingIndex, TEXT("BusinessTrip"), RequiredLevel, DisplayName)) return EDispatchBlockReason::CompanyLocked;
	UGameInstance* GI = GetGameInstance();
	if (!GI) return EDispatchBlockReason::NoCard;

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!TableMgr || !EmployeeMgr) return EDispatchBlockReason::NoCard;

	FBusinessTripCardTable Row;
	if (!TableMgr->GetBusinessTripCard(CardKey, Row)) return EDispatchBlockReason::NoCard;
	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	if (!SaveMgr || SaveMgr->GetBuildingTier(BuildingIndex) < Row.RequiredCompanyLevel) return EDispatchBlockReason::CompanyLocked;
	if (IsDispatchActive(BuildingIndex)) return EDispatchBlockReason::SlotBusy;
	if (CrewIDs.Num() != Row.CrewCount) return EDispatchBlockReason::CrewCountMismatch;

	const TArray<FEmployeeInstance>& Roster = EmployeeMgr->GetAllEmployeesRef();
	const int64 Now = NowUnix();
	for (int32 EmployeeID : CrewIDs)
	{
		const FEmployeeInstance* Employee = Roster.FindByPredicate([EmployeeID](const FEmployeeInstance& E) { return E.EmployeeID == EmployeeID; });
		if (!Employee) return EDispatchBlockReason::CrewUnavailable;
		if (FSideContentRules::IsBusy(*Employee, Now)) return EDispatchBlockReason::CrewUnavailable;

		// 벤치이거나 이 건물 배치 팀이어야 한다 — 남의 건물 직원은 못 데려간다
		const bool bBench = (Employee->AssignedBuildingIndex == INDEX_NONE);
		const bool bThisBuilding = (Employee->AssignedBuildingIndex == BuildingIndex);
		if (!bBench && !bThisBuilding) return EDispatchBlockReason::CrewUnavailable;
	}

	if (FSideContentRules::SumDisciplinePoints(Roster, CrewIDs, Row.RequiredDiscipline) < Row.RequiredScoreSum)
	{
		return EDispatchBlockReason::DisciplineShort;
	}

	return EDispatchBlockReason::None;
}

bool USideContentSubsystem::Depart(int32 BuildingIndex, FName CardKey, const TArray<int32>& CrewIDs)
{
	if (!bLoaded) return false;
	if (GetDispatchBlockReason(BuildingIndex, CardKey, CrewIDs) != EDispatchBlockReason::None) return false;

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!TableMgr || !EmployeeMgr) return false;

	FBusinessTripCardTable Row;
	if (!TableMgr->GetBusinessTripCard(CardKey, Row)) return false;

	const int64 Start = NowUnix();
	const int64 End = Start + FMath::Max(Row.DurationSeconds, 1);

	FSideBuildingState& State = FindOrAddBuilding(BuildingIndex);
	State.DispatchSlot.CardKey = CardKey;
	State.DispatchSlot.StartUnix = Start;
	State.DispatchSlot.EndUnix = End;
	State.DispatchSlot.EmployeeIDs = CrewIDs;

	for (int32 EmployeeID : CrewIDs)
	{
		if (FEmployeeInstance* Employee = EmployeeMgr->FindEmployee(EmployeeID)) Employee->BusyUntil = End;
	}

	RequestSave();
	OnSideContentChanged.Broadcast();
	return true;
}

bool USideContentSubsystem::ClaimDispatch(int32 BuildingIndex, TArray<FMissionReward>& OutRewards)
{
	if (!bLoaded) return false;
	if (!IsDispatchClaimable(BuildingIndex)) return false;

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!TableMgr || !EmployeeMgr) return false;

	FSideBuildingState& State = FindOrAddBuilding(BuildingIndex);
	const FName CardKey = State.DispatchSlot.CardKey;
	const TArray<int32> CrewIDs = State.DispatchSlot.EmployeeIDs;

	FBusinessTripCardTable Row;
	const bool bHasRow = TableMgr->GetBusinessTripCard(CardKey, Row);

	// 드랍 — 슬롯 시작 시각을 시드로 써서 같은 출장이 두 번 정산돼도 값이 흔들리지 않는다
	TArray<FMissionReward> Rewards;
	if (bHasRow && !Row.LootTableKey.IsNone())
	{
		FRandomStream Rng(static_cast<int32>(State.DispatchSlot.StartUnix ^ static_cast<int64>(BuildingIndex)));
		USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
		const int32 CompanyLevel = SaveMgr ? SaveMgr->GetBuildingTier(BuildingIndex) : 0;
		Rewards = FSideContentRules::RollLoot(
			TableMgr->GetSideDungeonLootRows(Row.LootTableKey), Row.LootStage, Row.LootRolls, GetHQLevel(), Rng, CompanyLevel);
	}

	// 서버 경제는 출장 1회(카드·시작 시각·건물) 출처로 받는다 ― 서버는 끝난 출장인지와 드랍 표 상한을 본다
	if (Rewards.Num() > 0)
	{
		FRewardGrant::CommitRolled(GI, Rewards,
			{ FRolledRewardSource{ CloudRewardSource::BusinessTrip(CardKey, State.DispatchSlot.StartUnix, BuildingIndex), Rewards } });
	}

	// 확정 보상 = 보낸 직원 각자의 경험치. AddExperience 가 ExpGain 스탯 배율을 적용해 각 직원에게 적립한다.
	if (bHasRow && Row.ExperienceReward > 0.0f)
	{
		for (int32 EmployeeID : CrewIDs) EmployeeMgr->AddExperience(EmployeeID, Row.ExperienceReward);
	}

	for (int32 EmployeeID : CrewIDs)
	{
		if (FEmployeeInstance* Employee = EmployeeMgr->FindEmployee(EmployeeID)) Employee->BusyUntil = 0;
	}

	State.DispatchSlot = FSideDispatchSlot();

	OutRewards = Rewards;
	RequestSave();
	OnSideContentChanged.Broadcast();
	return true;
}

// ──────────────────────────────── 기술 연구소 ────────────────────────────────
// 판정이 즉시·결정적이라 UI 는 누르기 전에 조회만으로 화면을 다 그린다(설계 §0-4).

float USideContentSubsystem::GetCourseRequirement(int32 Course) const
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return 0.0f;

	const FTrainingCourseRow* Band = TableMgr->FindTrainingCourseBand(Course);
	if (!Band) return 0.0f;

	return Band->RequiredBase * FMath::Pow(Band->RequiredMul, static_cast<float>(Course - 1));
}

int32 USideContentSubsystem::GetCourseBest(int32 BuildingIndex) const
{
	const FSideBuildingState* State = FindBuilding(BuildingIndex);
	return State ? State->CourseBest : 0;
}

int32 USideContentSubsystem::GetCurrentCourse(int32 BuildingIndex) const
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const int32 MaxCourse = TableMgr ? TableMgr->GetTrainingMaxCourse() : 0;

	const int32 Next = GetCourseBest(BuildingIndex) + 1;
	return (MaxCourse > 0) ? FMath::Min(Next, MaxCourse) : Next;
}

int32 USideContentSubsystem::GetTrainingEntries(int32 BuildingIndex) const
{
	const FSideBuildingState* State = FindBuilding(BuildingIndex);
	return State ? State->CourseEntries : 0;
}

float USideContentSubsystem::GetTrainingTeamPower(int32 BuildingIndex) const
{
	UGameInstance* GI = GetGameInstance();
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!EmployeeMgr) return 0.0f;

	// 기술 연구소 팀 = 그 건물 **배치 전원**(= 책상을 받은 인원). 선발이 없다는 뜻이지 소속 명부 전체는 아니다 —
	// 벤치(bIsAssigned=false)는 빠진다(사용자 확정 2026-09-25). 출장자는 빼지 않는다(설계 §0-7).
	// GetActiveEmployeesInBuilding 은 기여 계열 전용이다. 표시(배치 전원 N)와 판정의 모집단이 갈리면 안 된다.
	const TArray<FEmployeeInstance> Team = EmployeeMgr->GetEmployeesInBuilding(BuildingIndex);
	TArray<int32> TeamIDs;
	TeamIDs.Reserve(Team.Num());
	for (const FEmployeeInstance& Employee : Team) TeamIDs.Add(Employee.EmployeeID);

	TArray<float> Power;
	FSideContentRules::ComputeTeamPower(Team, TeamIDs, Power);

	// 보는 숫자는 하나다(설계 §0-1). 직능 가중은 DT 컬럼으로 남겨 두고 지금은 총합만 쓴다.
	float Sum = 0.0f;
	for (float P : Power) Sum += P;
	return Sum;
}

ETrainingBlockReason USideContentSubsystem::GetTrainingBlockReason(int32 BuildingIndex) const
{
	int32 RequiredLevel = 0;
	FText DisplayName;
	if (!GetCompanyFeatureUnlock(BuildingIndex, TEXT("TrainingCenter"), RequiredLevel, DisplayName)) return ETrainingBlockReason::CompanyLocked;

	UGameInstance* GI = GetGameInstance();
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!EmployeeMgr || !EmployeeMgr->HasAnyEmployeeInBuilding(BuildingIndex)) return ETrainingBlockReason::NoCrew;

	if (GetTrainingEntries(BuildingIndex) <= 0) return ETrainingBlockReason::NoEntry;

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	const int32 MaxCourse = TableMgr ? TableMgr->GetTrainingMaxCourse() : 0;
	if (MaxCourse > 0 && GetCourseBest(BuildingIndex) >= MaxCourse) return ETrainingBlockReason::MaxCourse;

	return ETrainingBlockReason::None;
}

bool USideContentSubsystem::CanAdvance(int32 BuildingIndex) const
{
	const float Required = GetCourseRequirement(GetCurrentCourse(BuildingIndex));
	if (Required <= 0.0f) return false;   // 밴드가 없으면 판정 자체가 성립하지 않는다
	return GetTrainingTeamPower(BuildingIndex) >= Required;
}

TArray<FMissionReward> USideContentSubsystem::RollTrainingLoot(int32 BuildingIndex, int32 Course) const
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return TArray<FMissionReward>();

	const FTrainingCourseRow* Band = TableMgr->FindTrainingCourseBand(Course);
	if (!Band) return TArray<FMissionReward>();

	// 출장과 달리 반복 실행이 전제라 매번 달라야 한다. 남은 입장권을 시드에 섞어
	// 같은 초에 두 번 눌러도 같은 드랍이 안 나오게 한다(서버 시각은 1초 해상도).
	const int64 Seed = NowUnix()
		^ (static_cast<int64>(BuildingIndex) << 8)
		^ (static_cast<int64>(GetTrainingEntries(BuildingIndex)) << 16)
		^ Course;
	FRandomStream Rng(static_cast<int32>(Seed));
	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	const int32 CompanyLevel = SaveMgr ? SaveMgr->GetBuildingTier(BuildingIndex) : 0;

	return FSideContentRules::RollLoot(
		TableMgr->GetSideDungeonLootRows(TEXT("Training")), Course, Band->Rolls, GetHQLevel(), Rng, CompanyLevel);
}

bool USideContentSubsystem::Challenge(int32 BuildingIndex, TArray<FMissionReward>& OutRewards)
{
	OutRewards.Reset();
	if (!bLoaded) return false;
	if (GetTrainingBlockReason(BuildingIndex) != ETrainingBlockReason::None) return false;

	// 결과가 미리 보이므로 실패는 아무것도 소모하지 않는다 — 입장권 불변(설계 §0-4)
	if (!CanAdvance(BuildingIndex)) return false;

	const int32 Course = GetCurrentCourse(BuildingIndex);
	OutRewards = RollTrainingLoot(BuildingIndex, Course);
	// 서버 경제는 입장권 1장 = 실행 GUID 1개 출처로 받는다 ― 입장권 차감과 저널이 아래 저장 한 번에 실린다
	if (OutRewards.Num() > 0)
	{
		FRewardGrant::CommitRolled(GetGameInstance(), OutRewards,
			{ FRolledRewardSource{ CloudRewardSource::Training(Course, FGuid::NewGuid()), OutRewards } });
	}

	FSideBuildingState& State = FindOrAddBuilding(BuildingIndex);
	State.CourseBest = Course;   // 방금 깬 과정이 최고 과정이 된다
	State.CourseEntries = FMath::Max(0, State.CourseEntries - 1);

	RequestSave();
	OnSideContentChanged.Broadcast();
	return true;
}

bool USideContentSubsystem::SweepTraining(int32 BuildingIndex, TArray<FMissionReward>& OutRewards)
{
	OutRewards.Reset();
	if (!bLoaded) return false;

	// 최종 과정에 닿아도 소탕은 계속 된다 — 그때는 소탕이 유일한 행동이다
	const ETrainingBlockReason Reason = GetTrainingBlockReason(BuildingIndex);
	if (Reason != ETrainingBlockReason::None && Reason != ETrainingBlockReason::MaxCourse) return false;

	const int32 Best = GetCourseBest(BuildingIndex);
	if (Best <= 0) return false;   // 아직 깬 과정이 없으면 줄 보상 자체가 없다

	OutRewards = RollTrainingLoot(BuildingIndex, Best);
	if (OutRewards.Num() > 0)
	{
		FRewardGrant::CommitRolled(GetGameInstance(), OutRewards,
			{ FRolledRewardSource{ CloudRewardSource::Training(Best, FGuid::NewGuid()), OutRewards } });
	}

	FSideBuildingState& State = FindOrAddBuilding(BuildingIndex);
	State.CourseEntries = FMath::Max(0, State.CourseEntries - 1);

	RequestSave();
	OnSideContentChanged.Broadcast();
	return true;
}

// ─────────────────────────────── 스카이라인 ───────────────────────────────

UTableManagerSubsystem* USideContentSubsystem::GetSkylineTables() const
{
	if (SkylineEnvOverride.IsSet()) return SkylineEnvOverride->Tables;
	UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
}

FSkylineEnv USideContentSubsystem::GetSkylineEnv() const
{
	if (SkylineEnvOverride.IsSet()) return SkylineEnvOverride.GetValue();

	FSkylineEnv Env;
	UGameInstance* GI = GetGameInstance();
	if (!GI) return Env;

	Env.Tables = GI->GetSubsystem<UTableManagerSubsystem>();
	Env.HQLevel = GetHQLevel();
	Env.RequiredHQLevel = ReadSkylineRequiredHQLevel(Env.Tables);

	// 등반은 가상 경기라 배치·벤치·출장 모두 후보다 — 소속 건물의 산업만 본다(스펙 §2.2)
	if (UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>())
	{
		Env.Roster = &EmployeeMgr->GetAllEmployeesRef();
		for (const FEmployeeInstance& Employee : *Env.Roster)
		{
			const int32 BuildingIndex = Employee.AssignedBuildingIndex;
			if (BuildingIndex == INDEX_NONE || Env.BuildingIndustry.Contains(BuildingIndex)) continue;
			Env.BuildingIndustry.Add(BuildingIndex, EmployeeMgr->GetCompanyTypeForBuilding(BuildingIndex));
		}
	}

	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	if (Env.Tables && SaveMgr)
	{
		for (const FName& TowerKey : Env.Tables->GetSkylineTowerKeys())
		{
			const FSkylineTowerRow* Tower = Env.Tables->GetSkylineTower(TowerKey);
			if (!Tower || Tower->bAllStar || Tower->Industry == ECompanyType::None) continue;
			if (SaveMgr->IsIndustryAvailable(Tower->Industry)) Env.AvailableIndustries.Add(Tower->Industry);
			if (SaveMgr->IsIndustryUnlocked(Tower->Industry)) Env.UnlockedIndustries.Add(Tower->Industry);
		}
	}
	return Env;
}

const FSkylineTowerRow* USideContentSubsystem::FindSkylineTower(const UTableManagerSubsystem* Tables, FName TowerKey) const
{
	const FSkylineTowerRow* Tower = Tables ? Tables->GetSkylineTower(TowerKey) : nullptr;
	if (!Tower)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SideContent] DT_SkylineTower 에 '%s' 행이 없음"), *TowerKey.ToString());
	}
	return Tower;
}

FSkylineCurve USideContentSubsystem::GetSkylineCurve(const UTableManagerSubsystem* Tables, const FSkylineTowerRow& Tower) const
{
	return Tower.ToCurve(Tables ? Tables->GetSkylineMaxFloor() : 0);
}

TArray<FSkylineAce> USideContentSubsystem::GetIndustryAces(const FSkylineEnv& Env, ECompanyType Industry) const
{
	TArray<FEmployeeInstance> Candidates;
	if (Env.Roster)
	{
		for (const FEmployeeInstance& Employee : *Env.Roster)
		{
			const ECompanyType* EmployeeIndustry = Env.BuildingIndustry.Find(Employee.AssignedBuildingIndex);
			if (EmployeeIndustry && *EmployeeIndustry == Industry) Candidates.Add(Employee);
		}
	}
	return FSideContentRules::SelectIndustryAces(Candidates, Industry, GetDisciplineCountForCompany(Industry));
}

TArray<ECompanyType> USideContentSubsystem::GetCollabIndustries(const FSkylineEnv& Env) const
{
	TArray<ECompanyType> Industries;
	if (!Env.Tables) return Industries;

	for (const FName& TowerKey : Env.Tables->GetSkylineTowerKeys())
	{
		const FSkylineTowerRow* Tower = Env.Tables->GetSkylineTower(TowerKey);
		if (!Tower || Tower->bAllStar || Tower->Industry == ECompanyType::None) continue;
		if (Env.AvailableIndustries.Contains(Tower->Industry)) Industries.AddUnique(Tower->Industry);
	}
	Industries.Sort();
	return Industries;
}

TArray<FSkylineAce> USideContentSubsystem::BuildSkylineAces(const FSkylineEnv& Env, const FSkylineTowerRow& Tower) const
{
	if (!Tower.bAllStar) return GetIndustryAces(Env, Tower.Industry);

	static const TArray<FEmployeeInstance> NoRoster;
	return FSideContentRules::SelectCollabBuildings(Env.Roster ? *Env.Roster : NoRoster, Env.BuildingIndustry, GetCollabIndustries(Env));
}

TArray<FSkylineAce> USideContentSubsystem::GetSkylineAces(FName TowerKey) const
{
	const FSkylineEnv Env = GetSkylineEnv();
	const FSkylineTowerRow* Tower = FindSkylineTower(Env.Tables, TowerKey);
	return Tower ? BuildSkylineAces(Env, *Tower) : TArray<FSkylineAce>();
}

float USideContentSubsystem::GetSkylineTeamPower(FName TowerKey) const
{
	float Sum = 0.0f;
	for (const FSkylineAce& Ace : GetSkylineAces(TowerKey)) Sum += Ace.Power;
	return Sum;
}

int32 USideContentSubsystem::GetSkylineBestFloor(FName TowerKey) const
{
	const FSkylineTowerProgress* Progress = Save.SkylineTowers.Find(TowerKey);
	return Progress ? Progress->BestFloor : 0;
}

int32 USideContentSubsystem::GetSkylineMaxFloor() const
{
	const UTableManagerSubsystem* TableMgr = GetSkylineTables();
	return TableMgr ? TableMgr->GetSkylineMaxFloor() : 0;
}

FText USideContentSubsystem::GetFloorTenantName(int32 Floor) const
{
	const UTableManagerSubsystem* TableMgr = GetSkylineTables();
	if (!TableMgr) return FText::GetEmpty();

	const FSkylineFloorRow* Band = TableMgr->FindSkylineFloorBand(Floor);
	return Band ? Band->TenantName : FText::GetEmpty();
}

// 곡선만 보는 조회는 층 카드마다 불린다 — 직원 명부까지 모으는 GetSkylineEnv 를 타지 않고 표만 본다
float USideContentSubsystem::GetSkylineRequirement(FName TowerKey, int32 Floor) const
{
	const UTableManagerSubsystem* Tables = GetSkylineTables();
	const FSkylineTowerRow* Tower = FindSkylineTower(Tables, TowerKey);
	return Tower ? FSideContentRules::SkylineRequirement(GetSkylineCurve(Tables, *Tower), Floor) : 0.0f;
}

bool USideContentSubsystem::IsSkylineBossFloor(FName TowerKey, int32 Floor) const
{
	const UTableManagerSubsystem* Tables = GetSkylineTables();
	const FSkylineTowerRow* Tower = FindSkylineTower(Tables, TowerKey);
	if (!Tower) return false;

	const FSkylineCurve Curve = GetSkylineCurve(Tables, *Tower);
	return Floor <= Curve.MaxFloor && FSideContentRules::IsSkylineBoss(Curve, Floor);
}

int32 USideContentSubsystem::GetSkylineNextBossFloor(FName TowerKey) const
{
	const UTableManagerSubsystem* Tables = GetSkylineTables();
	const FSkylineTowerRow* Tower = FindSkylineTower(Tables, TowerKey);
	if (!Tower) return 0;

	const FSkylineCurve Curve = GetSkylineCurve(Tables, *Tower);
	for (int32 Floor = GetSkylineBestFloor(TowerKey) + 1; Floor <= Curve.MaxFloor; ++Floor)
	{
		if (FSideContentRules::IsSkylineBoss(Curve, Floor)) return Floor;
	}
	return 0;
}

ESkylineBlockReason USideContentSubsystem::GetSkylineBlockReason(FName TowerKey) const
{
	return ComputeSkylineBlockReason(GetSkylineEnv(), TowerKey);
}

int32 USideContentSubsystem::ReadSkylineRequiredHQLevel(const UTableManagerSubsystem* Tables)
{
	// 행 이름 = 메뉴 타일 위젯 이름(UMenuPanelWidget::RefreshLocks 가 같은 키로 잠근다)
	static const FName SkylineMenuUnlockRow(TEXT("SkylineTile"));
	if (!Tables) return 0;
	bool bFound = false;
	const FMenuUnlockData Row = Tables->GetMenuUnlockData(SkylineMenuUnlockRow, bFound);
	if (!bFound)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SideContent] DT_MenuUnlock 에 SkylineTile 행 없음 ― 스카이라인 본사 잠금 없음"));
		return 0;
	}
	return Row.RequiredHQLevel;
}

int32 USideContentSubsystem::GetSkylineRequiredHQLevel() const
{
	return GetSkylineEnv().RequiredHQLevel;
}

int32 USideContentSubsystem::GetSkylineTowerRequiredHQLevel(FName TowerKey) const
{
	// 명부까지 모으는 GetSkylineEnv 대신 표 두 개만 본다 — 탭마다 불린다
	const UTableManagerSubsystem* Tables = GetSkylineTables();
	const int32 Global = SkylineEnvOverride.IsSet() ? SkylineEnvOverride->RequiredHQLevel : ReadSkylineRequiredHQLevel(Tables);
	const FSkylineTowerRow* Tower = FindSkylineTower(Tables, TowerKey);
	return FMath::Max(Global, Tower ? Tower->RequiredHQLevel : 0);
}

TArray<FName> USideContentSubsystem::CollectSkylineVisibleTowers(const FSkylineEnv& Env) const
{
	TArray<FName> Towers;
	if (!Env.Tables) return Towers;
	for (const FName& TowerKey : Env.Tables->GetSkylineTowerKeys())
	{
		const FSkylineTowerRow* Tower = Env.Tables->GetSkylineTower(TowerKey);
		if (!Tower) continue;
		if (!Tower->bAllStar && !Env.AvailableIndustries.Contains(Tower->Industry)) continue;
		Towers.Add(TowerKey);
	}
	return Towers;
}

TArray<FName> USideContentSubsystem::GetSkylineVisibleTowers() const
{
	return CollectSkylineVisibleTowers(GetSkylineEnv());
}

FName USideContentSubsystem::ResolveSkylineInitialTower() const
{
	const FSkylineEnv Env = GetSkylineEnv();
	const TArray<FName> Towers = CollectSkylineVisibleTowers(Env);
	// 저장된 탑도 지금 잠겼으면(빌딩 업종이 줄었다 등) 건너뛴다 ― 잠긴 탑으로 시작하면 첫 화면이 빨간 띠다
	if (Towers.Contains(Save.LastSkylineTower) && !IsSkylineTowerLockReason(ComputeSkylineBlockReason(Env, Save.LastSkylineTower)))
	{
		return Save.LastSkylineTower;
	}
	for (const FName& TowerKey : Towers)
	{
		if (!IsSkylineTowerLockReason(ComputeSkylineBlockReason(Env, TowerKey))) return TowerKey;
	}
	return Towers.Num() > 0 ? Towers[0] : NAME_None;
}

ESkylineBlockReason USideContentSubsystem::ComputeSkylineBlockReason(const FSkylineEnv& Env, FName TowerKey) const
{
	if (Env.HQLevel < Env.RequiredHQLevel) return ESkylineBlockReason::HQLocked;

	const FSkylineTowerRow* Tower = FindSkylineTower(Env.Tables, TowerKey);
	if (!Tower) return ESkylineBlockReason::IndustryLocked;
	if (Env.HQLevel < Tower->RequiredHQLevel) return ESkylineBlockReason::HQLocked;

	if (!Tower->bAllStar && (!Env.AvailableIndustries.Contains(Tower->Industry) || !Env.UnlockedIndustries.Contains(Tower->Industry)))
	{
		return ESkylineBlockReason::IndustryLocked;
	}
	const TArray<FSkylineAce> Aces = BuildSkylineAces(Env, *Tower);
	if (Tower->bAllStar && Aces.FilterByPredicate([](const FSkylineAce& Ace) { return !Ace.IsEmpty(); }).Num() < 2)
	{
		return ESkylineBlockReason::IndustryLocked;
	}

	float TeamPower = 0.0f;
	float StrongestAce = 0.0f;
	for (const FSkylineAce& Ace : Aces)
	{
		TeamPower += Ace.Power;
		if (!Ace.IsEmpty()) StrongestAce = FMath::Max(StrongestAce, Ace.Power);
	}
	if (!Aces.ContainsByPredicate([](const FSkylineAce& Ace) { return !Ace.IsEmpty(); })) return ESkylineBlockReason::NoAce;

	const FSkylineCurve Curve = GetSkylineCurve(Env.Tables, *Tower);
	const int32 Best = GetSkylineBestFloor(TowerKey);
	if (Curve.MaxFloor > 0 && Best >= Curve.MaxFloor) return ESkylineBlockReason::MaxFloor;

	if (Save.SkylineEntries <= 0) return ESkylineBlockReason::NoEntry;

	// 가장 유리한 조건(최강 에이스가 걸림)으로도 못 넘을 때만 막는다. 보스 층은 조건이 없어 팀 파워 그대로다.
	// 여기를 통과해도 굴린 조건이 안 맞으면 0층 등반이 될 수 있다 — 그때 입장권은 줄지 않는다(Climb).
	const int32 NextFloor = Best + 1;
	const float Required = FSideContentRules::SkylineRequirement(Curve, NextFloor);
	const float ConditionBonus = FSideContentRules::IsSkylineBoss(Curve, NextFloor)
		? 0.0f : FSideContentRules::SkylineConditionBonus(StrongestAce, Curve.ConditionMul);
	if (Required <= 0.0f || TeamPower + ConditionBonus < Required) return ESkylineBlockReason::PowerShort;

	return ESkylineBlockReason::None;
}

TArray<FMissionReward> USideContentSubsystem::RollSkylineLoot(const FSkylineEnv& Env, const FSkylineTowerRow& Tower, FName TowerKey, int32 Floor) const
{
	UTableManagerSubsystem* TableMgr = Env.Tables;
	if (!TableMgr) return TArray<FMissionReward>();

	const FSkylineFloorRow* Band = TableMgr->FindSkylineFloorBand(Floor);
	if (!Band)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SideContent] DT_SkylineFloor 에 %d층 밴드가 없음 — 보상 없음"), Floor);
		return TArray<FMissionReward>();
	}

	// 첫 돌파 보상은 탑 x 층 1회라 언제 깨든 같아야 한다 — 시드에 시각을 섞지 않는다. FName 해시는 실행마다 달라 문자열로 섞는다.
	const uint32 Mixed = (static_cast<uint32>(Floor) * 2654435761u) ^ GetTypeHash(TowerKey.ToString());
	FRandomStream Rng(static_cast<int32>(Mixed & 0x7FFFFFFFu));

	TArray<FMissionReward> Rewards;
	if (Tower.LootKey.IsNone())
	{
		UE_LOG(LogTemp, Warning, TEXT("[SideContent] DT_SkylineTower '%s' 의 LootKey 가 비어 있음"), *TowerKey.ToString());
	}
	else
	{
		Rewards = FSideContentRules::RollLoot(TableMgr->GetSideDungeonLootRows(Tower.LootKey), Floor, Band->Rolls, Env.HQLevel, Rng);
	}

	if (!Tower.BossLootKey.IsNone() && FSideContentRules::IsSkylineBoss(GetSkylineCurve(Env.Tables, Tower), Floor))
	{
		Rewards.Append(FSideContentRules::RollLoot(TableMgr->GetSideDungeonLootRows(Tower.BossLootKey), Floor, 1, Env.HQLevel, Rng));
	}

	// 마일스톤은 해당 층의 각 행을 확정 지급한다. 한 풀로 굴리면 다이아와 스킨이 서로를 대체한다.
	if (!Tower.MilestoneLootKey.IsNone())
	{
		for (const FSideDungeonLootRow& Milestone : TableMgr->GetSideDungeonLootRows(Tower.MilestoneLootKey))
		{
			Rewards.Append(FSideContentRules::RollLoot({Milestone}, Floor, 1, Env.HQLevel, Rng));
		}
	}
	return Rewards;
}

bool USideContentSubsystem::Climb(FName TowerKey, FSkylineRunResult& OutResult)
{
	// 주 방송을 기다리지 않는다 — 지난주 기록 위에서 판정·지급하면 초기화가 한 등반만큼 늦는다. 저장은 등반 끝 RequestSave 가 덮으므로 지연
	RolloverSkylineWeekIfNeeded(/*bShouldSave=*/false);

	OutResult = FSkylineRunResult();
	OutResult.TowerKey = TowerKey;

	const int32 Best = GetSkylineBestFloor(TowerKey);
	OutResult.FromFloor = Best;
	OutResult.ReachedFloor = Best;

	const FSkylineEnv Env = GetSkylineEnv();
	const FSkylineTowerRow* Tower = FindSkylineTower(Env.Tables, TowerKey);
	if (!Tower) return false;

	// 못 오르는 것도 화면에는 그려야 한다 — 막힌 층과 요구치를 채워 돌려주고 false 로 "소모 없음"을 알린다
	const FSkylineCurve Curve = GetSkylineCurve(Env.Tables, *Tower);
	OutResult.Aces = BuildSkylineAces(Env, *Tower);
	for (const FSkylineAce& Ace : OutResult.Aces) OutResult.TeamPower += Ace.Power;
	OutResult.StopFloor = (Best < Curve.MaxFloor) ? Best + 1 : 0;
	OutResult.StopRequirement = FSideContentRules::SkylineRequirement(Curve, OutResult.StopFloor);

	if (!bLoaded) return false;
	if (ComputeSkylineBlockReason(Env, TowerKey) != ESkylineBlockReason::None) return false;

	// 등반마다 새 시드 — 같은 층이라도 조건·입주사가 달라진다(스펙 §2.4). 굴린 값은 결과에 담겨 화면은 재생만 한다.
	FRandomStream Rng(FMath::Rand());
	OutResult.Floors = FSideContentRules::SimulateSkylineClimb(
		OutResult.Aces, Curve, Best, Rng, Env.Tables->GetSkylineTenantKeys(Tower->Industry));

	FSkylineTowerProgress& Progress = Save.SkylineTowers.FindOrAdd(TowerKey);
	// 서버 경제는 층마다 (탑 x 층 x 주) 출처로 받는다 ― 주 키는 위 롤오버가 맞춘 이번 주다
	TArray<FRolledRewardSource> FloorSources;
	for (const FSkylineFloorBeat& Beat : OutResult.Floors)
	{
		if (!Beat.bPassed) break;

		OutResult.ReachedFloor = Beat.Floor;
		OutResult.ClearedFloors.Add(Beat.Floor);
		if (Beat.bBoss) OutResult.ClearedBossFloors.Add(Beat.Floor);

		// BestFloor 가 아니라 이 목록이 지급 권위다 — 치트로 최고 층을 내려도 같은 층을 두 번 주지 않는다
		if (Progress.ClaimedFloorRewards.Contains(Beat.Floor)) continue;
		const TArray<FMissionReward> FloorRewards = RollSkylineLoot(Env, *Tower, TowerKey, Beat.Floor);
		OutResult.Rewards.Append(FloorRewards);
		if (!Save.SkylineWeekKey.IsEmpty() && FRewardGrant::HasServerShare(FloorRewards))
		{
			FloorSources.Add(FRolledRewardSource{ CloudRewardSource::SkylineFloor(TowerKey, Beat.Floor, Save.SkylineWeekKey), FloorRewards });
		}
		Progress.ClaimedFloorRewards.Add(Beat.Floor);
	}

	if (OutResult.Rewards.Num() > 0) FRewardGrant::CommitRolled(GetGameInstance(), OutResult.Rewards, FloorSources);

	const int32 Reached = OutResult.ReachedFloor;
	OutResult.StopFloor = (Reached < Curve.MaxFloor) ? Reached + 1 : 0;
	OutResult.StopRequirement = FSideContentRules::SkylineRequirement(Curve, OutResult.StopFloor);

	Progress.BestFloor = Reached;
	if (OutResult.DidClimb()) Save.SkylineEntries = FMath::Max(0, Save.SkylineEntries - 1);
	Save.LastSkylineTower = TowerKey;

	RequestSave();
	OnSideContentChanged.Broadcast();
	return true;
}

void USideContentSubsystem::SetLastSkylineTower(FName TowerKey)
{
	// 탭 전환마다 동기 저장·전체 갱신은 과하다 ― 다음 등반 저장이나 맵 전환 직전 저장이 함께 싣는다
	Save.LastSkylineTower = TowerKey;
}

void USideContentSubsystem::DebugSetSkyline(FName TowerKey, int32 BestFloor, int32 Entries)
{
	if (BestFloor >= 0)
	{
		FSkylineTowerProgress& Progress = Save.SkylineTowers.FindOrAdd(TowerKey);
		Progress.BestFloor = BestFloor;
		// 건너뛴 층의 보상까지 준 것으로 쳐야 치트로 올린 뒤 내려와도 같은 층을 두 번 받지 않는다
		for (int32 Floor = 1; Floor <= BestFloor; ++Floor) Progress.ClaimedFloorRewards.AddUnique(Floor);
	}
	if (Entries >= 0) { Save.SkylineEntries = Entries; }

	RequestSave();
	OnSideContentChanged.Broadcast();
}

void USideContentSubsystem::HandleWeekKeyChanged(const FString&) { RolloverSkylineWeekIfNeeded(/*bShouldSave=*/true); }

// 첫 로그인의 서버 시각 도착 — 로드가 먼저 끝났어도 그때는 권위 키가 없어 보류됐다
void USideContentSubsystem::HandleServerTimeValidityChanged(bool bValid)
{
	if (bValid) RolloverSkylineWeekIfNeeded(/*bShouldSave=*/false);
}

bool USideContentSubsystem::ReadSkylineWeekKey(FString& OutWeekKey) const
{
	OutWeekKey.Reset();
	if (SkylineEnvOverride.IsSet())
	{
		if (SkylineEnvOverride->bServerTimeValid) OutWeekKey = SkylineEnvOverride->WeekKey;
		return !OutWeekKey.IsEmpty();
	}
	const UGameInstance* GI = GetGameInstance();
	const UGameClockSubsystem* Clock = GI ? GI->GetSubsystem<UGameClockSubsystem>() : nullptr;
	// 키는 권위 시각에서만 쓴다 — 로컬 폴백 키로 지우면 남의 주 경계로 기록과 보상이 날아간다(퀘스트와 같은 규칙)
	if (!Clock || !Clock->IsServerTimeValid()) return false;
	OutWeekKey = Clock->GetWeekKey();
	return !OutWeekKey.IsEmpty();
}

bool USideContentSubsystem::RolloverSkylineWeekIfNeeded(bool bShouldSave)
{
	// 로드 전 Save 는 기본값이다 — 여기서 키를 잡으면 실제 세이브의 지난주 기록을 못 지운다
	if (!bLoaded) return false;
	FString WeekKey;
	if (!ReadSkylineWeekKey(WeekKey) || Save.SkylineWeekKey == WeekKey) return false;

	// 첫 실행(빈 키)은 키만 잡는다 — QuestSubsystem::RolloverIfNeeded 와 같은 처리
	const bool bFirstKey = Save.SkylineWeekKey.IsEmpty();
	Save.SkylineWeekKey = WeekKey;
	if (!bFirstKey) ResetSkylineTowers();
	UE_LOG(LogTemp, Log, TEXT("[SideContent] 스카이라인 주 %s%s"), *WeekKey, bFirstKey ? TEXT(" (첫 키)") : TEXT(" — 탑 기록 초기화"));

	// 로드/유효성 전환 경로에서 즉시 저장하면 아직 로드를 소화 못 한 매니저를 스냅샷한다
	if (bShouldSave)
	{
		RequestSave();
	}
	else if (UGameInstance* GI = GetGameInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>()) SaveMgr->RequestDeferredSave();
	}
	OnSideContentChanged.Broadcast();
	return true;
}

void USideContentSubsystem::ResetSkylineTowers()
{
	// 항목째 비운다 — 진행이 없는 탑 = 0층·수령 없음. 입장권·마지막 탑은 주와 무관하다
	Save.SkylineTowers.Reset();
}

void USideContentSubsystem::EnsureSkylineWeekCurrent()
{
	RolloverSkylineWeekIfNeeded(/*bShouldSave=*/true);
}

int64 USideContentSubsystem::GetSkylineWeeklyResetSeconds() const
{
	const UGameInstance* GI = GetGameInstance();
	const UGameClockSubsystem* Clock = GI ? GI->GetSubsystem<UGameClockSubsystem>() : nullptr;
	return Clock ? Clock->GetSecondsUntilWeekRoll() : 0;
}

void USideContentSubsystem::DebugResetSkylineWeek()
{
	ResetSkylineTowers();
	RequestSave();
	OnSideContentChanged.Broadcast();
}

void USideContentSubsystem::DebugSetTraining(int32 BuildingIndex, int32 CourseBest, int32 Entries)
{
	FSideBuildingState& State = FindOrAddBuilding(BuildingIndex);
	// 상한은 GetCurrentCourse 가 이미 잡는다 — 여기서 또 자르면 「50 을 넣었는데 49」 같은 혼선이 생긴다
	if (CourseBest >= 0) { State.CourseBest = CourseBest; }
	if (Entries >= 0) { State.CourseEntries = Entries; }

	RequestSave();
	OnSideContentChanged.Broadcast();
}
