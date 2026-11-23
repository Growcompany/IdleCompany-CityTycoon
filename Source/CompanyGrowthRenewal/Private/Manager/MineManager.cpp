// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/MineManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/PlayerSessionSubsystem.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Data/MineUpgradeData.h"
#include "Data/FacilityInstantFinishRules.h"
#include "Table/CountryInfoTable.h"
#include "Engine/GameInstance.h"
#include "Utils/OverseasHoldBoostRules.h"

namespace
{
	double MinePendingQuantity(const FMineLineState& Line, const FDateTime& Now, double Multiplier)
	{
		const double Rate = static_cast<double>(Line.BaseRatePerSecond) * Multiplier;
		const double Elapsed = FMath::Max(0.0, (Now - Line.StartWallUtc).GetTotalSeconds());
		const double Quantity = Elapsed * Rate;
		return FMath::IsFinite(Quantity) && Rate > 0.0 ? Quantity : 0.0;
	}

	FName MineInstantFinishKey(ECountryType Country, EResourceType Resource)
	{
		return FName(*FString::Printf(TEXT("mine.instantFinish.%d.%d"),
			static_cast<int32>(Country), static_cast<int32>(Resource)));
	}
}

void UMineManager::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UMineManager::TickInternal), MineTickInterval);

	// 서버 경과 초 권위 catchup — 빌딩/WorldFactory 와 같은 listener 패턴
	// 생성 순서상 세션이 아직 없으면 구독이 조용히 빠진다 ― 먼저 초기화를 보장한다
	Collection.InitializeDependency<UPlayerSessionSubsystem>();
	if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
	{
		Session->OnOfflineGainsRequested.AddUObject(this, &UMineManager::ApplyServerOfflineCatchup);
	}
	// 라인 시각은 경제 시계 축 위에 있다 ― 시계가 건너뛴 만큼 기록을 옮겨 받는다
	Collection.InitializeDependency<UGameClockSubsystem>();
	if (UGameClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UGameClockSubsystem>())
	{
		Clock->OnEconomyTimeRebased.AddUObject(this, &UMineManager::HandleEconomyTimeRebased);
	}
}

void UMineManager::Deinitialize()
{
	if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
	{
		Session->OnOfflineGainsRequested.RemoveAll(this);
	}
	if (UGameClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UGameClockSubsystem>())
	{
		Clock->OnEconomyTimeRebased.RemoveAll(this);
	}

	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	Super::Deinitialize();
}

FCountryMineData& UMineManager::GetOrCreateMine(ECountryType Country)
{
	FCountryMineData& Mine = CountryMines.FindOrAdd(Country);
	if (Mine.UpgradeLevels.Num() == 0)
	{
		Mine.UpgradeLevels.Add(EMineUpgradeType::MiningRate, 0);
		Mine.UpgradeLevels.Add(EMineUpgradeType::MiningStorage, 0);
		Mine.UpgradeLevels.Add(EMineUpgradeType::LineExpansion, 0);
		Mine.UpgradeLevels.Add(EMineUpgradeType::OfflineCatchupBoost, 0);
	}
	return Mine;
}

const FCountryMineData* UMineManager::FindMine(ECountryType Country) const
{
	return CountryMines.Find(Country);
}

void UMineManager::EnsureCountryLines(ECountryType Country)
{
	// 옵션 B (슬롯 모델): 라인 자동 생성하지 않음. 사용자가 CreateMineLine 으로 명시 추가.
	// 여기서는 빈 데이터 + 강화 레벨 0 초기화만 보장.
	const UGameInstance* GI = GetGameInstance();
	if (!GI) return;
	const UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) return;

	bool bSucc = false;
	const FCountryInfoTable Info = TableMgr->GetCountryInfo(Country, bSucc);
	if (!bSucc || !Info.bSupportsMine) return;

	GetOrCreateMine(Country);  // UpgradeLevels 만 0 으로 초기화. 라인은 비어있음.
}

bool UMineManager::CreateMineLine(ECountryType Country, EResourceType Resource)
{
	if (Resource == EResourceType::None) return false;

	UGameInstance* GI = GetGameInstance();
	if (!GI) return false;
	const UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) return false;

	bool bSucc = false;
	const FCountryInfoTable Info = TableMgr->GetCountryInfo(Country, bSucc);
	if (!bSucc || !Info.bSupportsMine) return false;

	// 풀 검증: 호주 풀에 다이아몬드 없으면 거부 (국가 정체성)
	const int32 PoolIndex = Info.MinableResources.IndexOfByKey(Resource);
	if (PoolIndex == INDEX_NONE) return false;
	bool bRateFound = false;
	const FResourceInfo ResourceInfo = TableMgr->GetResourceInfo(Resource, bRateFound);
	if (!bRateFound || !FMath::IsFinite(ResourceInfo.MiningRatePerMinute) || ResourceInfo.MiningRatePerMinute <= 0.0f)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MineManager] Missing mining rate in DT_Resource for %s; line creation blocked"),
			*UEnum::GetValueAsString(Resource));
		return false;
	}

	// 슬롯 한도 검증
	if (GetActiveLineCount(Country) >= GetMaxLines(Country) || IsInstantFinishPending(Country, Resource)) return false;

	if (GetMaxStorage(Country) <= 0) return false;
	const int64 Cost = GetCreateLineCost(Resource);
	UResourceItemManager* ResMgr = GI->GetSubsystem<UResourceItemManager>();
	if (Cost > 0 && (!ResMgr || !ResMgr->HasResource(EResourceType::Money, Cost))) return false;
	// 기존 한도에 닿아 멈춘 시간이 새 라인의 추가 한도에 소급 적용되지 않게 한다.
	SettleIntake(Country, Resource);
	// 차감과 라인 추가를 같은 저장에 싣는다 ― 차감만 먼저 저장되면 그 사이 종료 시 돈만 빠지고 라인이 없다
	if (Cost > 0)
	{
		ResMgr->SpendResource(EResourceType::Money, Cost, /*bShouldSave=*/false);
	}

	FCountryMineData& Mine = GetOrCreateMine(Country);
	FMineLineState NewLine;
	NewLine.Resource = Resource;
	NewLine.LineIndex = Mine.ActiveLines.Num();
	NewLine.BaseRatePerSecond = ResourceInfo.MiningRatePerMinute / 60.0f;
	NewLine.StartWallUtc = GetEconomyNow();  // 경제 시각 lazy 모델 — 이 시점부터 누적 시간 계산
	NewLine.bStartedAfterUnsettledGap = UGameClockSubsystem::IsOfflineGapUnsettledFor(GI);
	// CurrentQty/bSaturated/PendingFraction 은 lazy 계산 — 저장 안 함
	Mine.ActiveLines.Add(NewLine);

	if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SaveGameData();
	}

	OnLineCreated.Broadcast(Country, NewLine);
	OnLineStorageChanged.Broadcast(Country, Resource, 0);
	return true;
}

int64 UMineManager::GetCreateLineCost(EResourceType Resource) const
{
	const UGameInstance* GI = GetGameInstance();
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return 0;

	bool bSucc = false;
	const FResourceInfo Info = TableMgr->GetResourceInfo(Resource, bSucc);
	if (!bSucc || Info.BasePrice <= 0) return 0;

	return static_cast<int64>(Info.BasePrice);
}

TArray<ECountryType> UMineManager::GetActiveCountries() const
{
	TArray<ECountryType> Result;
	CountryMines.GetKeys(Result);
	return Result;
}

TArray<EResourceType> UMineManager::GetAvailableResources(ECountryType Country) const
{
	TArray<EResourceType> Result;

	const UGameInstance* GI = GetGameInstance();
	if (!GI) return Result;
	const UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) return Result;

	bool bSucc = false;
	const FCountryInfoTable Info = TableMgr->GetCountryInfo(Country, bSucc);
	if (!bSucc) return Result;

	if (!Info.bSupportsMine || GetActiveLineCount(Country) >= GetMaxLines(Country)) return Result;

	for (EResourceType Resource : Info.MinableResources)
	{
		if (Resource == EResourceType::None) continue;
		Result.AddUnique(Resource);
	}
	return Result;
}

int64 UMineManager::GetWarehouseStock(EResourceType Resource) const
{
	const UGameInstance* GI = GetGameInstance();
	const UResourceItemManager* ResMgr = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	return ResMgr ? ResMgr->GetResourceAmount(Resource) : 0;
}

void UMineManager::UpdateIntakeFull(ECountryType Country, EResourceType Resource, bool bFull)
{
	const uint32 Key = (static_cast<uint32>(Country) << 8) | static_cast<uint32>(Resource);
	const bool bWasFull = FullIntakeKeys.Contains(Key);
	if (bWasFull == bFull) return;
	if (bFull) FullIntakeKeys.Add(Key);
	else FullIntakeKeys.Remove(Key);
	OnIntakeFullChanged.Broadcast(Country, Resource, bFull);
}

int64 UMineManager::SettleIntake(ECountryType Country, EResourceType Resource)
{
	FCountryMineData* Mine = CountryMines.Find(Country);
	if (!Mine || FindLineIndexByResource(*Mine, Resource) == INDEX_NONE) return 0;
	UGameInstance* GI = GetGameInstance();
	UResourceItemManager* ResMgr = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	if (!ResMgr) return 0;

	const int64 Cap = GetEffectiveMaxStorage(Country, Resource);
	if (Cap <= 0) return 0;
	const double Multiplier = static_cast<double>(GetRateMultiplier(Country)) * GetHoldBoostMultiplier(Country);

	const FDateTime Now = GetEconomyNow();
	const int64 Stock = ResMgr->GetResourceAmount(Resource);
	if (Stock >= Cap)
	{
		RestartResourceLines(*Mine, Resource, Now);
		UpdateIntakeFull(Country, Resource, true);
		return 0;
	}

	int64 Give = 0;
	const int64 Room = Cap - Stock;
	// 인벤토리 방송 전에 모든 생산 시계를 갱신해 재진입 시 이중 입고를 막는다.
	for (FMineLineState& Line : Mine->ActiveLines)
	{
		if (Line.Resource != Resource) continue;
		const double Raw = MinePendingQuantity(Line, Now, Multiplier);
		const int64 Remaining = Room - Give;
		const int64 LineGive = Raw >= static_cast<double>(Remaining)
			? Remaining : static_cast<int64>(FMath::FloorToDouble(Raw));
		if (LineGive > 0)
		{
			const double Rate = static_cast<double>(Line.BaseRatePerSecond) * Multiplier;
			Line.StartWallUtc += FTimespan::FromSeconds(static_cast<double>(LineGive) / Rate);
			Give += LineGive;
		}
	}
	if (Give >= Room)
	{
		RestartResourceLines(*Mine, Resource, Now);
	}

	if (Give > 0)
	{
		ResMgr->StoreResource(Resource, Give, /*bShouldSave=*/false);
		OnResourceIntake.Broadcast(Country, Resource, Give);
	}
	UpdateIntakeFull(Country, Resource, Stock + Give >= Cap);
	return Give;
}

void UMineManager::SettleAllIntake()
{
	// 입고 방송이 구독자를 깨워 CountryMines 를 바꿀 수 있어 대상부터 모은다.
	TArray<TPair<ECountryType, EResourceType>> Targets;
	for (const TPair<ECountryType, FCountryMineData>& Pair : CountryMines)
	{
		TSet<EResourceType> SeenResources;
		for (const FMineLineState& Line : Pair.Value.ActiveLines)
		{
			if (SeenResources.Contains(Line.Resource)) continue;
			SeenResources.Add(Line.Resource);
			Targets.Emplace(Pair.Key, Line.Resource);
		}
	}
	for (const TPair<ECountryType, EResourceType>& Target : Targets)
	{
		SettleIntake(Target.Key, Target.Value);
	}
}

bool UMineManager::GetIntakeState(ECountryType Country, EResourceType Resource, FMineIntakeState& Out) const
{
	Out = FMineIntakeState();
	FMineLineState Line;
	if (!GetLineState(Country, Resource, Line)) return false;

	Out.Cap = GetEffectiveMaxStorage(Country, Resource);
	Out.Stock = GetWarehouseStock(Resource) + Line.CurrentQty;
	Out.RatePerMinute = GetEffectiveRatePerMinute(Country, Resource);
	Out.bFull = Out.Cap > 0 && Out.Stock >= Out.Cap;
	const double RatePerSecond = static_cast<double>(Out.RatePerMinute) / 60.0;
	if (!Out.bFull && RatePerSecond > 0.0)
	{
		struct FClockSample { double Rate; double Fraction; double Delay; };
		TArray<FClockSample, TInlineAllocator<MaxLineCount>> Clocks;
		const FDateTime Now = GetEconomyNow();
		const double Multiplier = static_cast<double>(GetRateMultiplier(Country)) * GetHoldBoostMultiplier(Country);
		double LatestDelay = 0.0;
		if (const FCountryMineData* Mine = FindMine(Country))
		{
			for (const FMineLineState& Entry : Mine->ActiveLines)
			{
				const double Rate = Entry.BaseRatePerSecond * Multiplier;
				if (Entry.Resource != Resource || !FMath::IsFinite(Rate) || Rate <= 0.0) continue;
				const double Raw = MinePendingQuantity(Entry, Now, Multiplier);
				const double Delay = FMath::Max(0.0, (Entry.StartWallUtc - Now).GetTotalSeconds());
				Clocks.Add({ Rate, Raw - FMath::FloorToDouble(Raw), Delay });
				LatestDelay = FMath::Max(LatestDelay, Delay);
			}
		}
		const double Needed = static_cast<double>(Out.Cap - Out.Stock);
		double Lower = 0.0;
		double Upper = LatestDelay + (Needed + Clocks.Num()) / RatePerSecond;
		// 라인별 정수 입고 시점을 합산한다. 여러 라인의 소수 진행을 한 개로 미리 바꾸지 않는다.
		for (int32 Iteration = 0; Iteration < 28; ++Iteration)
		{
			const double Middle = (Lower + Upper) * 0.5;
			double Produced = 0.0;
			for (const FClockSample& Clock : Clocks)
			{
				Produced += FMath::FloorToDouble(Clock.Fraction + Clock.Rate * FMath::Max(0.0, Middle - Clock.Delay));
			}
			if (Produced >= Needed) Upper = Middle;
			else Lower = Middle;
		}
		Out.SecondsToFull = Upper;
	}
	return true;
}

bool UMineManager::IsCountryAnyFull(ECountryType Country) const
{
	for (const FMineLineState& Line : GetMineLines(Country))
	{
		FMineIntakeState State;
		if (GetIntakeState(Country, Line.Resource, State) && State.bFull) return true;
	}
	return false;
}

bool UMineManager::IsCountryAllFull(ECountryType Country) const
{
	const TArray<FMineLineState> Lines = GetMineLines(Country);
	if (Lines.Num() == 0) return false;
	for (const FMineLineState& Line : Lines)
	{
		FMineIntakeState State;
		if (!GetIntakeState(Country, Line.Resource, State) || !State.bFull) return false;
	}
	return true;
}

bool UMineManager::InstantFinishLine(ECountryType Country, EResourceType Resource)
{
	FCountryMineData* Mine = CountryMines.Find(Country);
	if (!Mine || FindLineIndexByResource(*Mine, Resource) == INDEX_NONE) return false;
	UGameInstance* GI = GetGameInstance();
	UResourceItemManager* ResMgr = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	if (!ResMgr) return false;

	SettleIntake(Country, Resource);
	const int64 Cap = GetEffectiveMaxStorage(Country, Resource);
	const int64 Room = Cap - ResMgr->GetResourceAmount(Resource);
	if (Cap <= 0 || Room <= 0) return false;

	if (FCountryMineData* Refound = CountryMines.Find(Country))
	{
		RestartResourceLines(*Refound, Resource, GetEconomyNow());
	}
	ResMgr->StoreResource(Resource, Room, /*bShouldSave=*/false);
	OnResourceIntake.Broadcast(Country, Resource, Room);
	UpdateIntakeFull(Country, Resource, true);
	return true;
}

bool UMineManager::BuildInstantFinishQuote(ECountryType Country, EResourceType Resource,
	int64& OutCost, FCloudMeta& OutMeta) const
{
	OutCost = 0;
	FMineIntakeState State;
	if (!GetIntakeState(Country, Resource, State) || State.bFull || State.Cap <= 0) return false;
	// 견적 수량 = 지금 창고 남은 칸. 결제가 끝날 때 이 수량만 넣는다.
	const int64 Quantity = State.Cap - State.Stock;
	const double Remaining = State.SecondsToFull;
	if (Quantity <= 0 || Quantity > MAX_int32 || !FMath::IsFinite(Remaining) || Remaining <= 0.0
		|| Remaining > static_cast<double>(MAX_int32)) return false;
	const int64 Seconds = static_cast<int64>(FMath::CeilToDouble(Remaining));
	const UTableManagerSubsystem* Tables = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	FInstantFinishBalanceTable Balance;
	if (!Tables || !Tables->GetInstantFinishBalance(TEXT("Mine"), Balance)) return false;
	OutCost = FFacilityInstantFinishRules::CalculateCost(Seconds, Balance, 0);
	if (OutCost <= 0) return false;
	OutMeta.Add(TEXT("remainingSeconds"), FCloudMetaValue::FromInt(Seconds));
	OutMeta.Add(TEXT("discountBasisPoints"), FCloudMetaValue::FromInt(0));
	OutMeta.Add(TEXT("country"), FCloudMetaValue::FromInt(static_cast<int32>(Country)));
	OutMeta.Add(TEXT("resource"), FCloudMetaValue::FromInt(static_cast<int32>(Resource)));
	OutMeta.Add(TEXT("quantity"), FCloudMetaValue::FromInt(Quantity));
	// 서버는 존재만 검사한다. 광산은 견적 시각을 남긴다.
	OutMeta.Add(TEXT("cycleStart"), FCloudMetaValue::FromString(GetEconomyNow().ToIso8601()));
	return true;
}

void UMineManager::NotifyInstantFill(ECountryType Country, EResourceType Resource, int64 Quantity)
{
	if (Quantity > 0) OnResourceIntake.Broadcast(Country, Resource, Quantity);
	FMineIntakeState State;
	if (GetIntakeState(Country, Resource, State)) UpdateIntakeFull(Country, Resource, State.bFull);
}

int64 UMineManager::GetInstantFinishCost(ECountryType Country, EResourceType Resource) const
{
	int64 Cost = 0;
	FCloudMeta Meta;
	BuildInstantFinishQuote(Country, Resource, Cost, Meta);
	return Cost;
}

bool UMineManager::IsInstantFinishPending(ECountryType Country, EResourceType Resource) const
{
	const UCloudEconomySubsystem* Cloud = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
	return Cloud && (Cloud->IsActionPending(MineInstantFinishKey(Country, Resource))
		|| Cloud->HasPendingFacilityInstantFinish(TEXT("mine.instantFinish"),
			static_cast<int32>(Country), static_cast<int32>(Resource)));
}

void UMineManager::RequestInstantFinish(ECountryType Country, EResourceType Resource,
	int64 MaxAcceptedCost, FOnCloudEconomyOpDone Done)
{
	UCloudEconomySubsystem* Cloud = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
	if (!Cloud) { Done.ExecuteIfBound(false, CloudErr::Internal); return; }
	const FName ActionKey = MineInstantFinishKey(Country, Resource);
	if (IsInstantFinishPending(Country, Resource) || !Cloud->BeginPendingAction(ActionKey))
	{
		Done.ExecuteIfBound(false, NAME_None);
		return;
	}

	SettleIntake(Country, Resource);
	int64 Cost = 0;
	FCloudMeta Meta;
	if (!BuildInstantFinishQuote(Country, Resource, Cost, Meta) || Cost > MaxAcceptedCost)
	{
		Cloud->EndPendingAction(ActionKey);
		Done.ExecuteIfBound(false, NAME_None);
		return;
	}
	Cloud->RequestFacilityInstantFinish(TEXT("mine.instantFinish"), Cost, Meta,
		UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
			[this, ActionKey, Done](const FCloudOpResult& Result)
	{
		if (UCloudEconomySubsystem* EndCloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>())
		{
			EndCloud->EndPendingAction(ActionKey);
		}
		Done.ExecuteIfBound(Result.bOk, Result.Code);
	}));
}

TArray<FMineLineState> UMineManager::GetMineLines(ECountryType Country) const
{
	if (const FCountryMineData* Mine = FindMine(Country))
	{
		TArray<FMineLineState> Result = Mine->ActiveLines;
		for (int32 Index = 0; Index < Result.Num(); ++Index) Result[Index].LineIndex = Index;
		return Result;
	}
	return TArray<FMineLineState>();
}

bool UMineManager::GetLineState(ECountryType Country, EResourceType Resource, FMineLineState& OutState) const
{
	const FCountryMineData* Mine = FindMine(Country);
	if (!Mine) return false;
	const int32 Idx = FindLineIndexByResource(*Mine, Resource);
	if (Idx == INDEX_NONE) return false;

	OutState = Mine->ActiveLines[Idx];
	OutState.LineIndex = INDEX_NONE;
	OutState.BaseRatePerSecond = 0.0f;
	OutState.CurrentQty = 0;
	OutState.PendingFraction = 0.0f;
	const FDateTime Now = GetEconomyNow();
	const double Multiplier = static_cast<double>(GetRateMultiplier(Country)) * GetHoldBoostMultiplier(Country);
	const int64 LineMax = GetEffectiveMaxStorage(Country, Resource);
	const int64 Room = FMath::Max<int64>(0, LineMax - GetWarehouseStock(Resource));
	for (const FMineLineState& Line : Mine->ActiveLines)
	{
		if (Line.Resource != Resource) continue;
		OutState.StartWallUtc = FMath::Min(OutState.StartWallUtc, Line.StartWallUtc);
		OutState.BaseRatePerSecond += Line.BaseRatePerSecond;
		const double Raw = MinePendingQuantity(Line, Now, Multiplier);
		const int64 Remaining = Room - OutState.CurrentQty;
		OutState.CurrentQty += Raw >= static_cast<double>(Remaining)
			? Remaining : static_cast<int64>(FMath::FloorToDouble(Raw));
		OutState.PendingFraction += static_cast<float>(Raw - FMath::FloorToDouble(Raw));
	}
	OutState.bSaturated = LineMax > 0 && OutState.CurrentQty >= Room;
	if (OutState.bSaturated) OutState.PendingFraction = 0.0f;
	return true;
}

bool UMineManager::GetLineStateByIndex(ECountryType Country, int32 LineIndex, FMineLineState& OutState) const
{
	const FCountryMineData* Mine = FindMine(Country);
	if (!Mine || !Mine->ActiveLines.IsValidIndex(LineIndex)) return false;
	OutState = Mine->ActiveLines[LineIndex];
	OutState.LineIndex = LineIndex;
	FMineLineState ResourceState;
	if (!GetLineState(Country, OutState.Resource, ResourceState)) return false;
	const FDateTime Now = GetEconomyNow();
	const double Multiplier = static_cast<double>(GetRateMultiplier(Country)) * GetHoldBoostMultiplier(Country);
	int64 Room = FMath::Max<int64>(0, GetEffectiveMaxStorage(Country, OutState.Resource) - GetWarehouseStock(OutState.Resource));
	// 공유 창고의 남은 칸을 배열 순서대로 나눠 합산과 개별 조회의 미정산 총량을 맞춘다.
	for (int32 Index = 0; Index < LineIndex; ++Index)
	{
		const FMineLineState& Earlier = Mine->ActiveLines[Index];
		if (Earlier.Resource != OutState.Resource) continue;
		const double Raw = MinePendingQuantity(Earlier, Now, Multiplier);
		Room -= Raw >= static_cast<double>(Room) ? Room : static_cast<int64>(FMath::FloorToDouble(Raw));
	}
	const double Raw = MinePendingQuantity(OutState, Now, Multiplier);
	OutState.CurrentQty = Raw >= static_cast<double>(Room) ? Room : static_cast<int64>(FMath::FloorToDouble(Raw));
	OutState.bSaturated = ResourceState.bSaturated;
	OutState.PendingFraction = OutState.bSaturated ? 0.0f : static_cast<float>(Raw - FMath::FloorToDouble(Raw));
	return true;
}

int32 UMineManager::GetActiveLineCount(ECountryType Country) const
{
	if (const FCountryMineData* Mine = FindMine(Country))
	{
		return Mine->ActiveLines.Num();
	}
	return 0;
}

int32 UMineManager::GetUpgradeLevel(ECountryType Country, EMineUpgradeType UpgradeType) const
{
	if (const FCountryMineData* Mine = FindMine(Country))
	{
		if (const int32* Lv = Mine->UpgradeLevels.Find(UpgradeType))
		{
			return *Lv;
		}
	}
	return 0;
}

bool UMineManager::GetUpgradeDef(EMineUpgradeType Type, FMineUpgradeDefinition& OutDef) const
{
	const UGameInstance* GI = GetGameInstance();
	if (!GI) return false;
	const UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) return false;
	return TableMgr->GetMineUpgradeDefinition(Type, OutDef);
}

bool UMineManager::UpgradeLevelUp(ECountryType Country, EMineUpgradeType UpgradeType)
{
	if (UpgradeType == EMineUpgradeType::MiningRate || UpgradeType == EMineUpgradeType::MiningStorage)
	{
		for (const FMineLineState& ActiveLine : GetMineLines(Country))
		{
			if (IsInstantFinishPending(Country, ActiveLine.Resource)) return false;
		}
	}
	FCountryMineData& Mine = GetOrCreateMine(Country);
	int32& Level = Mine.UpgradeLevels.FindOrAdd(UpgradeType);

	// MaxLevel 가드 — DT 단일 진실. 0 = 무제한, 양수면 상한.
	FMineUpgradeDefinition Def;
	if (GetUpgradeDef(UpgradeType, Def) && Def.MaxLevel > 0 && Level >= Def.MaxLevel)
	{
		return false;
	}
	if (UpgradeType == EMineUpgradeType::LineExpansion)
	{
		if (GetResourceLineCap(Country) <= 0) return false;
		const int32 NextLines = FMath::Min(MaxLineCount,
			FMath::Max(1, FMath::FloorToInt32(Def.BaseValue + Def.PerLevel * (Level + 1))));
		if (NextLines <= GetMaxLines(Country)) return false;
	}

	const bool bChangesLineProgress = UpgradeType == EMineUpgradeType::MiningStorage || UpgradeType == EMineUpgradeType::MiningRate;
	TArray<double> AccruedProgress;
	if (bChangesLineProgress)
	{
		AccruedProgress.Reserve(Mine.ActiveLines.Num());
		for (int32 LineIndex = 0; LineIndex < Mine.ActiveLines.Num(); ++LineIndex)
		{
			FMineLineState BeforeUpgrade;
			const bool bHasState = GetLineStateByIndex(Country, LineIndex, BeforeUpgrade);
			AccruedProgress.Add(bHasState
				? static_cast<double>(BeforeUpgrade.CurrentQty) + static_cast<double>(BeforeUpgrade.PendingFraction)
				: 0.0);
		}
	}

	Level++;
	if (bChangesLineProgress)
	{
		const FDateTime UpgradeTime = GetEconomyNow();
		const double RateMultiplier = static_cast<double>(GetRateMultiplier(Country)) * GetHoldBoostMultiplier(Country);
		for (int32 LineIndex = 0; LineIndex < Mine.ActiveLines.Num(); ++LineIndex)
		{
			FMineLineState& Line = Mine.ActiveLines[LineIndex];
			const double RatePerSecond = static_cast<double>(Line.BaseRatePerSecond) * RateMultiplier;
			const double Progress = AccruedProgress[LineIndex];
			// Tick 단위로 시각을 저장할 때 정수 수량이 경계 아래로 반올림되지 않게 한다.
			const double AccruedSeconds = (Progress > 0.0 && RatePerSecond > 0.0)
				? Progress / RatePerSecond + 0.00001
				: 0.0;
			Line.StartWallUtc = UpgradeTime - FTimespan::FromSeconds(AccruedSeconds);
		}
	}
	OnUpgradeChanged.Broadcast(Country, UpgradeType, Level);
	return true;
}

int64 UMineManager::GetUpgradeCost(ECountryType Country, EMineUpgradeType UpgradeType) const
{
	FMineUpgradeDefinition Def;
	if (!GetUpgradeDef(UpgradeType, Def))
	{
		return 0;
	}
	const int32 Level = GetUpgradeLevel(Country, UpgradeType);

	// double Pow 로 정확도 확보 + int64 범위 clamp (idle clicker 라 Lv 600+ 에서 오버플로 가능)
	const double Growth = Def.CostCurveType == ECostCurveType::Power
		? FMath::Pow(1.0 + static_cast<double>(Level) / FMath::Max(static_cast<double>(Def.CostLevelScale), 0.01),
			static_cast<double>(Def.CostExponent))
		: FMath::Pow(static_cast<double>(Def.CostGrowthRate), static_cast<double>(Level));
	const double CostD = static_cast<double>(Def.BaseCost) * Growth;
	if (!FMath::IsFinite(CostD) || CostD >= static_cast<double>(MAX_int64))
	{
		return MAX_int64;
	}
	return static_cast<int64>(FMath::Max(0.0, CostD));
}

float UMineManager::GetRateMultiplier(ECountryType Country) const
{
	FMineUpgradeDefinition Def;
	if (!GetUpgradeDef(EMineUpgradeType::MiningRate, Def))
	{
		return 1.0f;
	}
	return 1.0f + Def.PerLevel * GetUpgradeLevel(Country, EMineUpgradeType::MiningRate);
}

float UMineManager::GetHoldBoostMultiplier(ECountryType Country) const
{
	return Country != ECountryType::None && Country == ActiveHoldCountry ? OverseasHoldBoost::Multiplier : 1.0f;
}

void UMineManager::RebaseHoldCountry(ECountryType Country, float NewMultiplier)
{
	const FCountryMineData* CurrentMine = FindMine(Country);
	if (!CurrentMine) return;
	TArray<EResourceType> Resources;
	for (const FMineLineState& Line : CurrentMine->ActiveLines) { Resources.AddUnique(Line.Resource); }
	for (const EResourceType Resource : Resources)
	{
		SettleIntake(Country, Resource);
	}
	const TArray<FMineLineState> Lines = GetMineLines(Country);
	TArray<FMineLineState> ProgressStates;
	for (const FMineLineState& Entry : Lines)
	{
		if (Entry.StartWallUtc > GetEconomyNow()) continue;
		FMineLineState State;
		if (!GetLineStateByIndex(Country, Entry.LineIndex, State)) continue;
		ProgressStates.Add(State);
	}
	for (const FMineLineState& State : ProgressStates)
	{
		FCountryMineData* Mine = CountryMines.Find(Country);
		if (!Mine || !Mine->ActiveLines.IsValidIndex(State.LineIndex)) continue;
		FMineLineState& Line = Mine->ActiveLines[State.LineIndex];
		const double NewRate = static_cast<double>(Line.BaseRatePerSecond)
			* GetRateMultiplier(Country) * NewMultiplier;
		if (!FMath::IsFinite(NewRate) || NewRate <= 0.0) continue;
		const double Progress = State.bSaturated ? 0.0
			: static_cast<double>(State.CurrentQty) + State.PendingFraction;
		const FDateTime Now = GetEconomyNow();
		Line.StartWallUtc = Now - FTimespan::FromSeconds(Progress / NewRate);
	}
}

void UMineManager::ClearHoldBoost()
{
	if (ActiveHoldCountry == ECountryType::None) return;
	RebaseHoldCountry(ActiveHoldCountry, 1.0f);
	ActiveHoldCountry = ECountryType::None;
}

bool UMineManager::SetHoldBoostActive(ECountryType Country, bool bActive)
{
	if (!bActive)
	{
		if (Country == ECountryType::None || Country == ActiveHoldCountry) ClearHoldBoost();
		return true;
	}
	if (Country != ECountryType::None && Country == ActiveHoldCountry) return true;
	ClearHoldBoost();
	if (Country == ECountryType::None || !StaticEnum<ECountryType>()->IsValidEnumValue(static_cast<int64>(Country))) return false;
	const FCountryMineData* Mine = FindMine(Country);
	if (!Mine || Mine->ActiveLines.IsEmpty())
	{
		ActiveHoldCountry = Country;
		return true;
	}
	for (const FMineLineState& Line : Mine->ActiveLines)
	{
		if (IsInstantFinishPending(Country, Line.Resource)) return false;
	}
	// 채광이 모두 가득 차도 다른 생산 매니저의 가동 라인을 위해 요청은 수락한다.
	RebaseHoldCountry(Country, OverseasHoldBoost::Multiplier);
	ActiveHoldCountry = Country;
	return true;
}

int64 UMineManager::GetMaxStorage(ECountryType Country) const
{
	FMineUpgradeDefinition Def;
	if (!GetUpgradeDef(EMineUpgradeType::MiningStorage, Def))
	{
		return 0;
	}
	const int32 Level = GetUpgradeLevel(Country, EMineUpgradeType::MiningStorage);
	return static_cast<int64>(Def.BaseValue + Def.PerLevel * Level);
}

int64 UMineManager::GetEffectiveMaxStorage(ECountryType Country, EResourceType Resource) const
{
	if (Resource == EResourceType::None) return 0;
	const int64 CountryCap = GetMaxStorage(Country);

	const FCountryMineData* Mine = FindMine(Country);
	if (!Mine) return CountryCap;

	const int32 Idx = FindLineIndexByResource(*Mine, Resource);
	if (Idx == INDEX_NONE) return CountryCap;

	int64 Total = 0;
	for (const FMineLineState& Line : Mine->ActiveLines)
	{
		if (Line.Resource != Resource) continue;
		Total += FMath::Min(FMath::Max<int64>(0, CountryCap), MAX_int64 - Total);
	}
	return Total;
}

int32 UMineManager::GetMaxLines(ECountryType Country) const
{
	const int32 ResourceCap = GetResourceLineCap(Country);
	if (ResourceCap <= 0) return 0;
	FMineUpgradeDefinition Def;
	if (!GetUpgradeDef(EMineUpgradeType::LineExpansion, Def))
	{
		return FMath::Min(1, ResourceCap);
	}
	const int32 Level = GetUpgradeLevel(Country, EMineUpgradeType::LineExpansion);
	return FMath::Clamp(FMath::FloorToInt32(Def.BaseValue + Def.PerLevel * Level), 1, MaxLineCount);
}

int32 UMineManager::GetResourceLineCap(ECountryType Country) const
{
	const UGameInstance* GI = GetGameInstance();
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return 0;

	bool bFound = false;
	const FCountryInfoTable Info = TableMgr->GetCountryInfo(Country, bFound);
	if (!bFound || !Info.bSupportsMine) return 0;

	TSet<EResourceType> UniqueResources;
	for (const EResourceType Resource : Info.MinableResources)
	{
		if (Resource != EResourceType::None) UniqueResources.Add(Resource);
	}
	return UniqueResources.Num();
}

float UMineManager::GetOfflineCatchupBoost(ECountryType Country) const
{
	FMineUpgradeDefinition Def;
	if (!GetUpgradeDef(EMineUpgradeType::OfflineCatchupBoost, Def))
	{
		return 0.0f;
	}
	const int32 Level = GetUpgradeLevel(Country, EMineUpgradeType::OfflineCatchupBoost);
	const float Boost = Def.PerLevel * Level;
	return FMath::Clamp(Boost, 0.0f, OfflineCatchupBoostHardCap);
}

float UMineManager::GetEffectiveRatePerMinute(ECountryType Country, EResourceType Resource) const
{
	// 라인이 이미 있으면 설치 당시 속도를 유지하고, 없으면 DT_Resource 기본 속도를 미리 보여 준다.
	float BaseRate = 0.0f;
	FMineLineState State;
	const bool bHasLine = GetLineState(Country, Resource, State);
	if (bHasLine)
	{
		BaseRate = State.BaseRatePerSecond;
	}
	else
	{
		const UGameInstance* GI = GetGameInstance();
		const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		if (!TableMgr) return 0.0f;

		bool bSucc = false;
		const FCountryInfoTable Info = TableMgr->GetCountryInfo(Country, bSucc);
		if (!bSucc) return 0.0f;

		if (!Info.MinableResources.Contains(Resource)) return 0.0f;
		const FResourceInfo ResourceInfo = TableMgr->GetResourceInfo(Resource, bSucc);
		if (!bSucc || !FMath::IsFinite(ResourceInfo.MiningRatePerMinute)
			|| ResourceInfo.MiningRatePerMinute <= 0.0f) return 0.0f;
		BaseRate = ResourceInfo.MiningRatePerMinute / 60.0f;
	}
	return BaseRate * GetRateMultiplier(Country)
		* (bHasLine ? GetHoldBoostMultiplier(Country) : 1.0f) * 60.0f;
}

bool UMineManager::TickInternal(float DeltaTime)
{
	IntakeTickAccum += DeltaTime;
	if (IntakeTickAccum < 1.0) return true;
	IntakeTickAccum = 0.0;

	SettleAllIntake();
	return true;
}

int32 UMineManager::FindLineIndexByResource(const FCountryMineData& Mine, EResourceType Resource) const
{
	for (int32 i = 0; i < Mine.ActiveLines.Num(); ++i)
	{
		if (Mine.ActiveLines[i].Resource == Resource)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

// ===== SaveLoad =====

void UMineManager::SerializeForSave(TMap<ECountryType, FCountryMineData>& OutData)
{
	OutData = CountryMines;
	if (FCountryMineData* Mine = OutData.Find(ActiveHoldCountry))
	{
		const FDateTime Now = GetEconomyNow();
		for (FMineLineState& Line : Mine->ActiveLines)
		{
			if (Line.StartWallUtc > Now) continue;
			const double Elapsed = FMath::Max(0.0, (Now - Line.StartWallUtc).GetTotalSeconds());
			Line.StartWallUtc = Now - FTimespan::FromSeconds(Elapsed * OverseasHoldBoost::Multiplier);
		}
	}
}

void UMineManager::LoadFromSave(const TMap<ECountryType, FCountryMineData>& InData)
{
	CountryMines = InData;
	FullIntakeKeys.Reset();
	// 저장본은 기본 속도 timestamp 다(SerializeForSave 의 역변환). 라이브 홀드는 입력이 해제할 때까지 이어지므로
	// 홀드 중인 나라는 지금까지의 진행을 홀드 속도 시계로 다시 표현한다. 저장 뒤 흐른 시간은 기본 속도로만 쌓인다.
	if (FCountryMineData* HeldMine = CountryMines.Find(ActiveHoldCountry))
	{
		const FDateTime Now = GetEconomyNow();
		for (FMineLineState& Line : HeldMine->ActiveLines)
		{
			if (Line.StartWallUtc > Now) continue;
			const double Elapsed = FMath::Max(0.0, (Now - Line.StartWallUtc).GetTotalSeconds());
			Line.StartWallUtc = Now - FTimespan::FromSeconds(Elapsed / OverseasHoldBoost::Multiplier);
		}
	}
	// 오프라인 보너스는 세션 OnOfflineGainsRequested 가 별도로 처리 (ApplyServerOfflineCatchup).
}

void UMineManager::ApplyServerOfflineCatchup(float OfflineSeconds)
{
	// 경제 시각 lazy 모델에선 기본 1.0x 는 따로 정산하지 않는다 — StartWallUtc 와 경제 시각 차이로 자동 진행
	// (경제 시계가 서버 시각으로 공백을 건너뛰고, 오프라인 상한을 넘친 몫은 HandleEconomyTimeRebased 가 덜어 낸다).
	// 단, OfflineCatchupBoost 강화 효과는 오프라인 누적 시간을 1.0~1.5x 로 늘려야 적용됨.
	// → 각 라인의 StartWallUtc 를 (OfflineSeconds × Boost) 만큼 과거로 점프.
	// 정산 전 공백 뒤에 출발한 라인은 그 오프라인 구간에 돌지 않았으므로 보너스를 받지 않는다.
	if (OfflineSeconds > 0.0f)
	{
		for (auto& Pair : CountryMines)
		{
			const ECountryType Country = Pair.Key;
			FCountryMineData& Mine = Pair.Value;

			const float Boost = GetOfflineCatchupBoost(Country);  // 0.0~0.5
			if (Boost <= 0.0f) continue;

			// Boost 만큼만 추가 점프 (기본 1.0x 는 경제 시각 차이로 이미 적용).
			const double BonusSec = static_cast<double>(OfflineSeconds) * static_cast<double>(Boost);

			for (FMineLineState& Line : Mine.ActiveLines)
			{
				if (Line.bStartedAfterUnsettledGap) continue;
				Line.StartWallUtc -= FTimespan::FromSeconds(BonusSec / GetHoldBoostMultiplier(Country));
			}
		}
	}

	// 오프라인 초가 0이어도 이 정산으로 공백이 닫힐 수 있다
	ReleaseSettledGapMarks();
	if (OfflineSeconds <= 0.0f) return;

	SettleAllIntake();

	UE_LOG(LogTemp, Log, TEXT("[Mine] Server offline catchup: %d countries, OfflineSec=%.0f (경제 시각 모델 → StartWallUtc 점프로 Boost 만 적용)"),
		CountryMines.Num(), OfflineSeconds);
}

FDateTime UMineManager::GetEconomyNow() const
{
	return UGameClockSubsystem::GetEconomyNowUtcFor(GetGameInstance());
}

void UMineManager::HandleEconomyTimeRebased(const FEconomyTimeRebase& Rebase)
{
	// 라인 진행 = (경제 시각 - StartWallUtc) × 속도. 시계가 건너뛴 만큼 시각을 같이 옮긴다 ―
	// 공백을 겪은 라인은 상한 안 공백만 생산하고(넘친 몫만큼 늦춤), 정산 전 공백 뒤에 출발한 라인은 건너뛴 폭 전체를 옮겨 공백을 생산하지 않는다.
	// 뒤로 간 시계에서는 둘 다 같은 양을 당겨 이미 흐른 진행을 그대로 둔다.
	int32 Moved = 0;
	int32 AfterGap = 0;
	for (TPair<ECountryType, FCountryMineData>& Pair : CountryMines)
	{
		for (FMineLineState& Line : Pair.Value.ActiveLines)
		{
			const FTimespan& LineShift = Rebase.For(Line.bStartedAfterUnsettledGap);
			if (LineShift.IsZero()) continue;
			Line.StartWallUtc += LineShift;
			++Moved;
			if (Line.bStartedAfterUnsettledGap) ++AfterGap;
		}
	}
	ReleaseSettledGapMarks();
	if (Moved > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[Mine] Economy clock rebase: shift=%.1fs afterGapShift=%.1fs lines=%d afterGap=%d"),
			Rebase.Shift.GetTotalSeconds(), Rebase.AfterGapShift.GetTotalSeconds(), Moved, AfterGap);
	}
}

void UMineManager::ReleaseSettledGapMarks()
{
	if (UGameClockSubsystem::IsOfflineGapUnsettledFor(GetGameInstance())) return;
	for (TPair<ECountryType, FCountryMineData>& Pair : CountryMines)
	{
		for (FMineLineState& Line : Pair.Value.ActiveLines)
		{
			Line.bStartedAfterUnsettledGap = false;
		}
	}
}

void UMineManager::RestartResourceLines(FCountryMineData& Mine, EResourceType Resource, const FDateTime& Now)
{
	const bool bAfterGap = UGameClockSubsystem::IsOfflineGapUnsettledFor(GetGameInstance());
	for (FMineLineState& Line : Mine.ActiveLines)
	{
		if (Line.Resource != Resource) continue;
		Line.StartWallUtc = Now;
		Line.bStartedAfterUnsettledGap = bAfterGap;
	}
}

// ===== Debug =====

void UMineManager::DebugFillAllLines(ECountryType Country)
{
	FCountryMineData* Mine = CountryMines.Find(Country);
	if (!Mine) return;

	// 경제 시각 모델 — InstantFinishLine 과 같은 패턴 (StartWallUtc 점프).
	for (FMineLineState& Line : Mine->ActiveLines)
	{
		InstantFinishLine(Country, Line.Resource);
	}
}

bool UMineManager::SeedLineProgress(ECountryType Country, EResourceType Resource, float ProgressRatio)
{
#if !UE_BUILD_SHIPPING
	UE_LOG(LogTemp, Warning, TEXT("[PresetSeeder] Mine SeedLineProgress 미구현 (country=%d res=%d ratio=%.2f)"),
		static_cast<int32>(Country), static_cast<int32>(Resource), ProgressRatio);
#endif
	return false;
}
