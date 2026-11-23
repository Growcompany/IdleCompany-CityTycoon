#include "Data/SideContentRules.h"
#include "Manager/OfficeStageProgressManager.h"

namespace
{
	const FEmployeeInstance* FindByID(const TArray<FEmployeeInstance>& Roster, int32 EmployeeID)
	{
		return Roster.FindByPredicate([EmployeeID](const FEmployeeInstance& E) { return E.EmployeeID == EmployeeID; });
	}

	// [Lo, Hi] 균등 추첨. int32 로 표현되는 구간은 FRandomStream::RandRange 를 그대로 써서 같은 시드의 결과를 유지하고,
	// 그보다 넓은 구간만 GetFraction 1회로 int64 폭에서 뽑는다(난수 소비량은 두 경로 모두 1회).
	int64 RandRangeInt64(FRandomStream& Rng, int64 Lo, int64 Hi)
	{
		if (Lo >= MIN_int32 && Hi <= MAX_int32 && Hi - Lo < MAX_int32)
		{
			return static_cast<int64>(Rng.RandRange(static_cast<int32>(Lo), static_cast<int32>(Hi)));
		}

		// 부호 없는 폭으로 계산해 Hi - Lo 가 int64 를 넘는 경우에도 넘치지 않는다
		const uint64 Span = static_cast<uint64>(Hi) - static_cast<uint64>(Lo);
		const double Scaled = static_cast<double>(Rng.GetFraction()) * (static_cast<double>(Span) + 1.0);
		const uint64 Offset = FMath::Min(static_cast<uint64>(Scaled), Span);
		return static_cast<int64>(static_cast<uint64>(Lo) + Offset);
	}
}

int32 FSideContentRules::GetDisciplinePoints(const FEmployeeInstance& Employee, EProductionDiscipline Discipline)
{
	const int32 Index = static_cast<int32>(Discipline);
	return Employee.DisciplinePoints.IsValidIndex(Index) ? Employee.DisciplinePoints[Index] : 0;
}

bool FSideContentRules::IsBusy(const FEmployeeInstance& Employee, int64 NowUnix)
{
	return UEmployeeTypeHelper::IsOnBusinessTrip(Employee, NowUnix);
}

float FSideContentRules::SoloPower(const FEmployeeInstance& Employee, EProductionDiscipline Discipline)
{
	const float Base = UEmployeeTypeHelper::CalculateBaseOutput(Employee.Level);
	const float Affinity = UOfficeStageProgressManager::DisciplineAffinity(GetDisciplinePoints(Employee, Discipline));
	const float StarMul = 1.0f + StarBonusPerLevel * static_cast<float>(Employee.EnhancementLevel);
	return Base * Affinity * StarMul;
}

void FSideContentRules::ComputeTeamPower(const TArray<FEmployeeInstance>& Roster, const TArray<int32>& TeamIDs, TArray<float>& OutPower)
{
	OutPower.Reset();
	OutPower.AddZeroed(DisciplineCount);

	for (int32 EmployeeID : TeamIDs)
	{
		const FEmployeeInstance* Employee = FindByID(Roster, EmployeeID);
		if (!Employee) continue;

		for (int32 d = 0; d < DisciplineCount; ++d)
		{
			OutPower[d] += SoloPower(*Employee, static_cast<EProductionDiscipline>(d));
		}
	}
}

float FSideContentRules::Evaluate(const TArray<float>& Power, const TArray<float>& Required, const TArray<float>& Weight)
{
	float WeightSum = 0.0f;
	float Accum = 0.0f;

	for (int32 d = 0; d < DisciplineCount; ++d)
	{
		const float W = Weight.IsValidIndex(d) ? Weight[d] : 0.0f;
		if (W <= 0.0f) continue;

		const float Need = Required.IsValidIndex(d) ? Required[d] : 0.0f;
		const float Have = Power.IsValidIndex(d) ? Power[d] : 0.0f;

		// 요구가 0 인 직능은 이미 충족 — 분모 0 을 만들지 않는다
		const float Ratio = (Need <= 0.0f) ? 1.0f : FMath::Min(Have / Need, 1.0f);

		Accum += W * Ratio;
		WeightSum += W;
	}

	return (WeightSum > 0.0f) ? (Accum / WeightSum) : 0.0f;
}

TArray<int32> FSideContentRules::AutoPickTeam(const TArray<FEmployeeInstance>& Roster, const TArray<float>& Weight, int32 Count, int64 NowUnix)
{
	struct FScored { int32 EmployeeID; float Score; };
	TArray<FScored> Scored;
	Scored.Reserve(Roster.Num());

	float WeightSum = 0.0f;
	for (int32 d = 0; d < DisciplineCount; ++d) WeightSum += Weight.IsValidIndex(d) ? Weight[d] : 0.0f;

	for (const FEmployeeInstance& Employee : Roster)
	{
		if (IsBusy(Employee, NowUnix)) continue;

		float Score = 0.0f;
		for (int32 d = 0; d < DisciplineCount; ++d)
		{
			const float W = Weight.IsValidIndex(d) ? Weight[d] : 0.0f;
			if (W > 0.0f) Score += W * SoloPower(Employee, static_cast<EProductionDiscipline>(d));
		}
		if (WeightSum > 0.0f) Score /= WeightSum;

		Scored.Add({ Employee.EmployeeID, Score });
	}

	Scored.Sort([](const FScored& A, const FScored& B) { return A.Score > B.Score; });

	TArray<int32> Picked;
	const int32 Take = FMath::Clamp(Count, 0, Scored.Num());
	for (int32 i = 0; i < Take; ++i) Picked.Add(Scored[i].EmployeeID);
	return Picked;
}

int32 FSideContentRules::SumDisciplinePoints(const TArray<FEmployeeInstance>& Roster, const TArray<int32>& EmployeeIDs, EProductionDiscipline Discipline)
{
	int32 Sum = 0;
	for (int32 EmployeeID : EmployeeIDs)
	{
		if (const FEmployeeInstance* Employee = FindByID(Roster, EmployeeID))
		{
			Sum += GetDisciplinePoints(*Employee, Discipline);
		}
	}
	return Sum;
}

TArray<int32> FSideContentRules::AutoPickDispatchCrew(const TArray<FEmployeeInstance>& Roster, int32 BuildingIndex, EProductionDiscipline Discipline, int32 Count, int64 NowUnix)
{
	struct FCandidate { int32 EmployeeID; int32 Points; bool bBench; };
	TArray<FCandidate> Candidates;

	for (const FEmployeeInstance& Employee : Roster)
	{
		if (IsBusy(Employee, NowUnix)) continue;

		const bool bBench = (Employee.AssignedBuildingIndex == INDEX_NONE);
		const bool bThisBuilding = (BuildingIndex != INDEX_NONE && Employee.AssignedBuildingIndex == BuildingIndex);
		if (!bBench && !bThisBuilding) continue;

		Candidates.Add({ Employee.EmployeeID, GetDisciplinePoints(Employee, Discipline), bBench });
	}

	// 벤치가 먼저, 그 안에서 직능 높은 순 — 배치 팀을 빼면 그 건물이 손해라서 마지막에 쓴다
	Candidates.Sort([](const FCandidate& A, const FCandidate& B)
	{
		if (A.bBench != B.bBench) return A.bBench;
		return A.Points > B.Points;
	});

	TArray<int32> Picked;
	const int32 Take = FMath::Clamp(Count, 0, Candidates.Num());
	for (int32 i = 0; i < Take; ++i) Picked.Add(Candidates[i].EmployeeID);
	return Picked;
}

int32 FSideContentRules::CountAvailableCrew(const TArray<FEmployeeInstance>& Roster, int32 BuildingIndex, int64 NowUnix)
{
	int32 Num = 0;
	for (const FEmployeeInstance& Employee : Roster)
	{
		if (IsBusy(Employee, NowUnix)) continue;
		const bool bBench = (Employee.AssignedBuildingIndex == INDEX_NONE);
		const bool bThisBuilding = (BuildingIndex != INDEX_NONE && Employee.AssignedBuildingIndex == BuildingIndex);
		if (bBench || bThisBuilding) ++Num;
	}
	return Num;
}

int32 FSideContentRules::RefillEntries(int32 Current, int32 Daily, int32 Cap)
{
	// 이미 상한을 넘겨 들고 있으면 깎지 않는다 — 리필은 더하기만 한다
	if (Current >= Cap) return Current;
	return FMath::Min(Current + FMath::Max(Daily, 0), Cap);
}

TArray<FMissionReward> FSideContentRules::RollLoot(const TArray<FSideDungeonLootRow>& Rows, int32 Stage, int32 Rolls, int32 HQLevel, FRandomStream& Rng, int32 CompanyLevel)
{
	TArray<FMissionReward> Result;

	TArray<const FSideDungeonLootRow*> Pool;
	float TotalWeight = 0.0f;
	for (const FSideDungeonLootRow& Row : Rows)
	{
		if (Row.Weight <= 0.0f) continue;
		if (Stage < Row.MinStage || Stage > Row.MaxStage) continue;
		if (HQLevel < Row.RequiredHQLevel) continue;
		if (CompanyLevel < Row.RequiredCompanyLevel) continue;

		Pool.Add(&Row);
		TotalWeight += Row.Weight;
	}

	if (Pool.Num() == 0 || TotalWeight <= 0.0f) return Result;

	for (int32 r = 0; r < FMath::Max(Rolls, 0); ++r)
	{
		float Pick = Rng.FRandRange(0.0f, TotalWeight);
		const FSideDungeonLootRow* Chosen = Pool.Last();
		for (const FSideDungeonLootRow* Row : Pool)
		{
			Pick -= Row->Weight;
			if (Pick <= 0.0f) { Chosen = Row; break; }
		}

		FMissionReward Reward;
		if (Chosen->ItemType != EItemType::None)
		{
			Reward.ItemType = Chosen->ItemType;
			Reward.ItemAmount = Rng.RandRange(FMath::Min(Chosen->ItemAmountMin, Chosen->ItemAmountMax), FMath::Max(Chosen->ItemAmountMin, Chosen->ItemAmountMax));
		}
		if (Chosen->ResourceType != EResourceType::None)
		{
			Reward.ResourceType = Chosen->ResourceType;
			Reward.Amount = RandRangeInt64(Rng, FMath::Min(Chosen->ResourceAmountMin, Chosen->ResourceAmountMax), FMath::Max(Chosen->ResourceAmountMin, Chosen->ResourceAmountMax));
		}

		const bool bHasItem = (Reward.ItemType != EItemType::None && Reward.ItemAmount > 0);
		const bool bHasResource = (Reward.ResourceType != EResourceType::None && Reward.Amount > 0);
		if (bHasItem || bHasResource) Result.Add(Reward);
	}

	return Result;
}

float FSideContentRules::RoundSkylinePower(float Power)
{
	return FMath::RoundToFloat(Power);
}

float FSideContentRules::SkylineConditionBonus(float AcePower, float ConditionMul)
{
	return FMath::RoundToFloat(AcePower * FMath::Max(ConditionMul - 1.f, 0.f));
}

TArray<FSkylineAce> FSideContentRules::SelectIndustryAces(const TArray<FEmployeeInstance>& Candidates, ECompanyType Industry, int32 SlotCount)
{
	TArray<FSkylineAce> Aces;
	const int32 NumSlots = FMath::Max(SlotCount, 0);
	Aces.SetNum(NumSlots);

	TArray<int32> AceLevels;
	AceLevels.Init(0, NumSlots);

	for (int32 SlotIndex = 0; SlotIndex < NumSlots; ++SlotIndex)
	{
		Aces[SlotIndex].Slot = SlotIndex;
		Aces[SlotIndex].Industry = Industry;
	}

	for (const FEmployeeInstance& Employee : Candidates)
	{
		const int32 PrimarySlot = GetPrimaryDisciplineSlot(Employee);
		if (!Aces.IsValidIndex(PrimarySlot)) continue;

		const float Power = SoloPower(Employee, static_cast<EProductionDiscipline>(PrimarySlot));
		FSkylineAce& Ace = Aces[PrimarySlot];

		bool bBetter = Ace.IsEmpty() || Power > Ace.Power;
		if (!bBetter && Power == Ace.Power)
		{
			const int32 AceLevel = AceLevels[PrimarySlot];
			bBetter = Employee.Level > AceLevel || (Employee.Level == AceLevel && Employee.EmployeeID < Ace.EmployeeID);
		}
		if (!bBetter) continue;

		Ace.EmployeeID = Employee.EmployeeID;
		Ace.Power = Power;
		AceLevels[PrimarySlot] = Employee.Level;
	}

	// 선발은 원래 값으로 비교하고(동률 판정 보존) 칸 값만 정수로 고정한다
	for (FSkylineAce& Ace : Aces) Ace.Power = RoundSkylinePower(Ace.Power);
	return Aces;
}

TArray<FSkylineAce> FSideContentRules::SelectCollabBuildings(const TArray<FEmployeeInstance>& Candidates, const TMap<int32, ECompanyType>& BuildingIndustry, const TArray<ECompanyType>& Industries)
{
	struct FBuildingSum
	{
		float Power = 0.f;
		int32 Members = 0;
		int32 WeakestID = INDEX_NONE;
		float WeakestPower = 0.f;
	};

	TMap<int32, FBuildingSum> Sums;
	for (const FEmployeeInstance& Employee : Candidates)
	{
		if (!BuildingIndustry.Contains(Employee.AssignedBuildingIndex)) continue;
		const int32 PrimarySlot = GetPrimaryDisciplineSlot(Employee);
		if (PrimarySlot == INDEX_NONE) continue;

		const float Power = SoloPower(Employee, static_cast<EProductionDiscipline>(PrimarySlot));
		FBuildingSum& Sum = Sums.FindOrAdd(Employee.AssignedBuildingIndex);
		Sum.Power += Power;
		++Sum.Members;
		if (Sum.WeakestID == INDEX_NONE || Power < Sum.WeakestPower || (Power == Sum.WeakestPower && Employee.EmployeeID < Sum.WeakestID))
		{
			Sum.WeakestID = Employee.EmployeeID;
			Sum.WeakestPower = Power;
		}
	}

	TArray<FSkylineAce> Teams;
	Teams.SetNum(Industries.Num());
	for (int32 Index = 0; Index < Industries.Num(); ++Index)
	{
		FSkylineAce& Team = Teams[Index];
		Team.Slot = Index;
		Team.Industry = Industries[Index];

		const FBuildingSum* Best = nullptr;
		int32 BestBuilding = INDEX_NONE;
		for (const TPair<int32, FBuildingSum>& Pair : Sums)
		{
			if (BuildingIndustry.FindChecked(Pair.Key) != Team.Industry) continue;
			const FBuildingSum& Sum = Pair.Value;
			const bool bBetter = !Best || Sum.Power > Best->Power
				|| (Sum.Power == Best->Power && (Sum.Members > Best->Members || (Sum.Members == Best->Members && Pair.Key < BestBuilding)));
			if (!bBetter) continue;
			Best = &Sum;
			BestBuilding = Pair.Key;
		}
		if (!Best) continue;

		Team.BuildingIndex = BestBuilding;
		Team.Power = RoundSkylinePower(Best->Power);
		Team.MemberCount = Best->Members;
		Team.EmployeeID = Best->WeakestID;
	}
	return Teams;
}

float FSideContentRules::SkylineRequirement(const FSkylineCurve& Curve, int32 Floor)
{
	if (Floor < 1 || Floor > Curve.MaxFloor) return 0.f;

	const float Base = Curve.Base * FMath::Pow(Curve.Mul, static_cast<float>(Floor - 1));
	// 버림 — 소수 요구치(10.75)가 정수 팀(10)을 1 미만 차로 막지 않게, 보이는 숫자와 판정 숫자를 같게
	return FMath::FloorToFloat(IsSkylineBoss(Curve, Floor) ? Base * Curve.BossMul : Base);
}

bool FSideContentRules::IsSkylineBoss(const FSkylineCurve& Curve, int32 Floor)
{
	return Floor >= 1 && Curve.BossEvery > 0 && (Floor % Curve.BossEvery) == 0;
}

TArray<FSkylineFloorBeat> FSideContentRules::SimulateSkylineClimb(const TArray<FSkylineAce>& Aces, const FSkylineCurve& Curve, int32 FromFloor, FRandomStream& Rng, const TArray<FName>& TenantPool)
{
	float TeamPower = 0.f;
	TArray<int32> ConditionCandidates;
	for (int32 Index = 0; Index < Aces.Num(); ++Index)
	{
		TeamPower += Aces[Index].Power;
		if (!Aces[Index].IsEmpty()) ConditionCandidates.Add(Index);
	}
	TArray<FSkylineFloorBeat> Beats;
	for (int32 Floor = FMath::Max(FromFloor, 0) + 1; Floor <= Curve.MaxFloor; ++Floor)
	{
		FSkylineFloorBeat& Beat = Beats.AddDefaulted_GetRef();
		Beat.Floor = Floor;
		Beat.bBoss = IsSkylineBoss(Curve, Floor);
		Beat.Requirement = SkylineRequirement(Curve, Floor);
		Beat.EffectivePower = TeamPower;

		if (!Beat.bBoss)
		{
			if (ConditionCandidates.Num() > 0)
			{
				Beat.ConditionAceIndex = ConditionCandidates[Rng.RandRange(0, ConditionCandidates.Num() - 1)];
				Beat.EffectivePower += SkylineConditionBonus(Aces[Beat.ConditionAceIndex].Power, Curve.ConditionMul);
			}
			if (TenantPool.Num() > 0)
			{
				Beat.TenantRow = TenantPool[Rng.RandRange(0, TenantPool.Num() - 1)];
			}
		}

		// 요구치 0 = 곡선 값이 비었다(DT 누락) — 공짜로 올려 보내지 않고 그 층에서 멈춘다
		Beat.bPassed = Beat.Requirement > 0.f && Beat.EffectivePower >= Beat.Requirement;
		if (!Beat.bPassed) break;
	}
	return Beats;
}
