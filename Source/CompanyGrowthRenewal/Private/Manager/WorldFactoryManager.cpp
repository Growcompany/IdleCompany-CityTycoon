// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/WorldFactoryManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/PlayerSessionSubsystem.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/WorldMapManager.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Data/WorldFactoryUpgradeData.h"
#include "Data/FacilityInstantFinishRules.h"
#include "Engine/GameInstance.h"
#include "Utils/OverseasHoldBoostRules.h"
#include <limits>

namespace
{
	FName FactoryInstantFinishKey(ECountryType Country, int32 LineId)
	{
		return FName(*FString::Printf(TEXT("factory.instantFinish.%d.%d"),
			static_cast<int32>(Country), LineId));
	}
}

void UWorldFactoryManager::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 서버 경과 초 권위 catchup — SaveLoadManager 와 같은 listener 패턴
	// 생성 순서상 세션이 아직 없으면 구독이 조용히 빠진다 ― 먼저 초기화를 보장한다
	Collection.InitializeDependency<UPlayerSessionSubsystem>();
	if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
	{
		Session->OnOfflineGainsRequested.AddUObject(this, &UWorldFactoryManager::ApplyServerOfflineCatchup);
	}
	// 라인 시각은 경제 시계 축 위에 있다 ― 시계가 건너뛴 만큼 기록을 옮겨 받는다
	Collection.InitializeDependency<UGameClockSubsystem>();
	if (UGameClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UGameClockSubsystem>())
	{
		Clock->OnEconomyTimeRebased.AddUObject(this, &UWorldFactoryManager::HandleEconomyTimeRebased);
	}
}

void UWorldFactoryManager::Deinitialize()
{
	if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
	{
		Session->OnOfflineGainsRequested.RemoveAll(this);
	}
	if (UGameClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UGameClockSubsystem>())
	{
		Clock->OnEconomyTimeRebased.RemoveAll(this);
	}
	Super::Deinitialize();
}

FCountryFactoryData& UWorldFactoryManager::GetOrCreateFactory(ECountryType Country)
{
	FCountryFactoryData& Factory = CountryFactories.FindOrAdd(Country);
	if (Factory.UpgradeLevels.Num() == 0)
	{
		Factory.UpgradeLevels.Add(EWorldFactoryUpgradeType::LineExpansion, 0);
		Factory.UpgradeLevels.Add(EWorldFactoryUpgradeType::Automation, 0);
		Factory.UpgradeLevels.Add(EWorldFactoryUpgradeType::QualityControl, 0);
		Factory.UpgradeLevels.Add(EWorldFactoryUpgradeType::StorageExpansion, 0);
		Factory.UpgradeLevels.Add(EWorldFactoryUpgradeType::RushProduction, 0);
	}
	return Factory;
}

const FCountryFactoryData* UWorldFactoryManager::FindFactory(ECountryType Country) const
{
	return CountryFactories.Find(Country);
}

int32 UWorldFactoryManager::StartProduction(ECountryType Country, ECompanyType CompanyType, int32 ProductIndex, const FText& ProductName,
	const TSoftObjectPtr<UTexture2D>& IconPath, float BaseRatePerSecond, int64 TargetQty, EQualityGrade Grade)
{
	if (TargetQty <= 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] StartProduction 실패: TargetQty=%lld (<= 0)"), TargetQty);
		return INDEX_NONE;
	}

	FCountryFactoryData& Factory = GetOrCreateFactory(Country);
	const int32 MaxLines = GetMaxLines(Country);
	if (Factory.ActiveLines.Num() >= MaxLines)
	{
		const UEnum* CountryEnum = StaticEnum<ECountryType>();
		const FString CountryStr = CountryEnum ? CountryEnum->GetNameStringByValue(static_cast<int64>(Country)) : TEXT("?");
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] StartProduction 실패: %s 라인 가득 (Active=%d / Max=%d). MaxLines=0 이면 DT_WorldFactoryUpgradeDefinition 의 LineExpansion row 확인."),
			*CountryStr, Factory.ActiveLines.Num(), MaxLines);
		return INDEX_NONE;
	}

	FWorldFactoryLineState Line;
	Line.LineId = Factory.NextLineId++;
	Line.CompanyType = CompanyType;
	Line.ProductIndex = ProductIndex;
	Line.Grade = Grade;
	Line.ProductName = ProductName;
	Line.IconPath = IconPath;
	Line.RatePerSecond = BaseRatePerSecond * GetProductSpeedMultiplier(Country, CompanyType, ProductIndex);
	Line.TargetQty = TargetQty;
	Line.StartWallUtc = GetEconomyNow();  // 경제 시각 lazy 모델 — 이 시점부터 누적 시간 계산
	Line.bStartedAfterUnsettledGap = UGameClockSubsystem::IsOfflineGapUnsettledFor(GetGameInstance());
	// CurrentQty/LineElapsedSec/bCompleted 는 lazy 계산 — 저장 안 함

	Factory.ActiveLines.Add(Line);
	OnLineStarted.Broadcast(Country, Line);
	return Line.LineId;
}

bool UWorldFactoryManager::InstantFinishLine(ECountryType Country, int32 LineId)
{
	FCountryFactoryData* Factory = CountryFactories.Find(Country);
	if (!Factory) return false;

	const int32 Idx = FindLineIndexById(*Factory, LineId);
	if (Idx == INDEX_NONE) return false;

	FWorldFactoryLineState& Line = Factory->ActiveLines[Idx];
	if (Line.RatePerSecond <= 0.0f) return false;

	// 경제 시각 모델 — StartWallUtc 를 과거로 점프시켜 즉시 TargetQty 도달.
	// 틱(100ns) 반올림과 float 속도 때문에 딱 맞춘 시각은 목표보다 1개 모자라게 계산될 수 있다 ― 10ms 더 앞으로 민다.
	const double NeededSec = static_cast<double>(Line.TargetQty)
		/ (static_cast<double>(Line.RatePerSecond) * GetHoldBoostMultiplier(Country)) + 0.01;
	const FDateTime AlreadyDoneStart = GetEconomyNow() - FTimespan::FromSeconds(NeededSec);

	if (Line.StartWallUtc <= AlreadyDoneStart) return false;  // 이미 완료 상태
	Line.StartWallUtc = AlreadyDoneStart;

	OnLineCompleted.Broadcast(Country, LineId);
	return true;
}

bool UWorldFactoryManager::BuildInstantFinishQuote(ECountryType Country, int32 LineId,
	int64& OutCost, FCloudMeta& OutMeta) const
{
	OutCost = 0;
	FWorldFactoryLineState State;
	if (!GetLineState(Country, LineId, State) || State.bCompleted
		|| !FMath::IsFinite(State.RatePerSecond) || State.RatePerSecond <= 0.0f) return false;
	const double Remaining = static_cast<double>(State.TargetQty) / State.RatePerSecond - State.LineElapsedSec;
	if (!FMath::IsFinite(Remaining) || Remaining <= 0.0 || Remaining > static_cast<double>(MAX_int32)) return false;
	const int64 Seconds = static_cast<int64>(FMath::CeilToDouble(Remaining));
	const int32 DiscountBasisPoints = FMath::RoundToInt(GetInstantFinishDiscount(Country) * 10000.0f);
	const UTableManagerSubsystem* Tables = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	FInstantFinishBalanceTable Balance;
	if (!Tables || !Tables->GetInstantFinishBalance(TEXT("Factory"), Balance)) return false;
	OutCost = FFacilityInstantFinishRules::CalculateCost(Seconds, Balance, DiscountBasisPoints);
	if (OutCost <= 0) return false;
	OutMeta.Add(TEXT("remainingSeconds"), FCloudMetaValue::FromInt(Seconds));
	OutMeta.Add(TEXT("discountBasisPoints"), FCloudMetaValue::FromInt(DiscountBasisPoints));
	OutMeta.Add(TEXT("country"), FCloudMetaValue::FromInt(static_cast<int32>(Country)));
	OutMeta.Add(TEXT("lineId"), FCloudMetaValue::FromInt(LineId));
	OutMeta.Add(TEXT("cycleStart"), FCloudMetaValue::FromString(State.StartWallUtc.ToIso8601()));
	return true;
}

int64 UWorldFactoryManager::GetInstantFinishCost(ECountryType Country, int32 LineId) const
{
	int64 Cost = 0;
	FCloudMeta Meta;
	BuildInstantFinishQuote(Country, LineId, Cost, Meta);
	return Cost;
}

bool UWorldFactoryManager::IsInstantFinishPending(ECountryType Country, int32 LineId) const
{
	const UCloudEconomySubsystem* Cloud = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
	return Cloud && (Cloud->IsActionPending(FactoryInstantFinishKey(Country, LineId))
		|| Cloud->HasPendingFacilityInstantFinish(TEXT("factory.instantFinish"),
			static_cast<int32>(Country), LineId));
}

void UWorldFactoryManager::RequestInstantFinish(ECountryType Country, int32 LineId,
	int64 MaxAcceptedCost, FOnCloudEconomyOpDone Done)
{
	UCloudEconomySubsystem* Cloud = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
	if (!Cloud) { Done.ExecuteIfBound(false, CloudErr::Internal); return; }
	const FName ActionKey = FactoryInstantFinishKey(Country, LineId);
	if (IsInstantFinishPending(Country, LineId) || !Cloud->BeginPendingAction(ActionKey))
	{
		Done.ExecuteIfBound(false, NAME_None);
		return;
	}
	// 결제 견적의 cycleStart 는 저장 스냅샷의 기본 속도 timestamp 와 같아야 한다.
	if (ActiveHoldCountry == Country) ClearHoldBoost();
	int64 Cost = 0;
	FCloudMeta Meta;
	FWorldFactoryLineState Before;
	if (!BuildInstantFinishQuote(Country, LineId, Cost, Meta) || Cost > MaxAcceptedCost
		|| !GetLineState(Country, LineId, Before))
	{
		Cloud->EndPendingAction(ActionKey);
		Done.ExecuteIfBound(false, NAME_None);
		return;
	}
	Cloud->RequestFacilityInstantFinish(TEXT("factory.instantFinish"), Cost, Meta,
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

bool UWorldFactoryManager::ClaimLine(ECountryType Country, int32 LineId)
{
	return ClaimLineAndGetQuantity(Country, LineId) > 0;
}

int64 UWorldFactoryManager::ClaimLineAndGetQuantity(ECountryType Country, int32 LineId, bool bShouldSave)
{
	if (IsInstantFinishPending(Country, LineId)) return 0;
	FCountryFactoryData* Factory = CountryFactories.Find(Country);
	if (!Factory) return 0;

	const int32 Idx = FindLineIndexById(*Factory, LineId);
	if (Idx == INDEX_NONE) return 0;

	// 경제 시각 lazy 결과로 완료 여부 + 수령량 결정
	FWorldFactoryLineState LazyState;
	if (!GetLineState(Country, LineId, LazyState)) return 0;
	if (!LazyState.bCompleted) return 0;

	if (!IsManufacturingType(LazyState.CompanyType) || LazyState.ProductIndex < 0 ||
		LazyState.Grade >= EQualityGrade::Max || LazyState.CurrentQty <= 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] ClaimLine: 라인 %d 의 제품 키/등급/수량이 잘못되어 완제품 %lld개를 창고에 넣지 못했습니다 (Country=%d)."),
			LineId, LazyState.CurrentQty, static_cast<int32>(Country));
		return 0;
	}

	UWorldMapManager* WorldMapMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UWorldMapManager>() : nullptr;
	if (!WorldMapMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] ClaimLine: WorldMapManager 가 없어 라인 %d 의 완제품을 창고에 넣지 못했습니다 (Country=%d)."),
			LineId, static_cast<int32>(Country));
		return 0;
	}

	FWorldFactoryUpgradeDefinition QualityDef;
	const int32 QualityLevel = GetUpgradeLevel(Country, EWorldFactoryUpgradeType::QualityControl);
	if (!GetUpgradeDef(EWorldFactoryUpgradeType::QualityControl, QualityDef) || QualityLevel < 0 ||
		!FMath::IsFinite(QualityDef.PerLevel) || QualityDef.PerLevel < 0.0f)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] ClaimLine: 품질 강화 배율이 유효하지 않아 라인 %d 수령을 보류합니다."), LineId);
		return 0;
	}

	const FIntVector CarryKey(static_cast<int32>(LazyState.CompanyType), LazyState.ProductIndex,
		static_cast<int32>(LazyState.Grade));
	const double PreviousCarry = Factory->QualityBonusCarry.FindRef(CarryKey);
	const double BonusRate = static_cast<double>(QualityDef.PerLevel) * static_cast<double>(QualityLevel);
	const double RawBonus = static_cast<double>(LazyState.CurrentQty) * BonusRate + PreviousCarry;
	if (!FMath::IsFinite(PreviousCarry) || PreviousCarry < 0.0 || PreviousCarry >= 1.0 ||
		!FMath::IsFinite(BonusRate) || BonusRate < 0.0 ||
		!FMath::IsFinite(RawBonus) || RawBonus < 0.0 || RawBonus >= static_cast<double>(MAX_int64))
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] ClaimLine: 품질 보너스/잔량이 유효하지 않아 라인 %d 수령을 보류합니다."), LineId);
		return 0;
	}

	// DT 수치가 float로 저장될 때 생기는 정수 경계의 오차만 보정한다.
	const double BoundaryTolerance = FMath::Min(1e-6,
		2.0 * static_cast<double>(std::numeric_limits<float>::epsilon()) * FMath::Max(1.0, RawBonus));
	const double WholeBonus = FMath::FloorToDouble(RawBonus + BoundaryTolerance);
	if (WholeBonus < 0.0 || WholeBonus >= static_cast<double>(MAX_int64)) return 0;
	const int64 BonusQty = static_cast<int64>(WholeBonus);
	if (BonusQty > MAX_int64 - LazyState.CurrentQty)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] ClaimLine: 보너스 수량 오버플로로 라인 %d 수령을 보류합니다."), LineId);
		return 0;
	}
	const int64 FinalQty = LazyState.CurrentQty + BonusQty;
	const double NextCarry = FMath::Max(0.0, RawBonus - WholeBonus);
	if (!FMath::IsFinite(NextCarry) || NextCarry >= 1.0) return 0;
	const FIntPoint ProductKey(static_cast<int32>(LazyState.CompanyType), LazyState.ProductIndex);
	const int64 CurrentStock = WorldMapMgr->GetProductAmount(ProductKey);
	if (CurrentStock < 0 || CurrentStock > MAX_int64 - FinalQty)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] ClaimLine: 창고 수량 오버플로로 라인 %d 수령을 보류합니다."), LineId);
		return 0;
	}

	// 창고 지급은 구독자 이벤트와 저장을 발생시킨다. 지급 전에 라인과 잔량을 확정한다.
	Factory->ActiveLines.RemoveAt(Idx);
	if (NextCarry > 0.0) Factory->QualityBonusCarry.Add(CarryKey, NextCarry);
	else Factory->QualityBonusCarry.Remove(CarryKey);
	WorldMapMgr->AddProduct(ProductKey, FinalQty, LazyState.Grade, bShouldSave);

	OnLineClaimed.Broadcast(Country, LineId, FinalQty);
	OnLineRemoved.Broadcast(Country, LineId);
	return FinalQty;
}

bool UWorldFactoryManager::RemoveLine(ECountryType Country, int32 LineId)
{
	if (IsInstantFinishPending(Country, LineId)) return false;
	FCountryFactoryData* Factory = CountryFactories.Find(Country);
	if (!Factory) return false;

	const int32 Idx = FindLineIndexById(*Factory, LineId);
	if (Idx == INDEX_NONE) return false;

	Factory->ActiveLines.RemoveAt(Idx);
	OnLineRemoved.Broadcast(Country, LineId);
	return true;
}

TArray<FWorldFactoryLineState> UWorldFactoryManager::GetActiveLines(ECountryType Country) const
{
	if (const FCountryFactoryData* Factory = FindFactory(Country))
	{
		return Factory->ActiveLines;
	}
	return TArray<FWorldFactoryLineState>();
}

int32 UWorldFactoryManager::GetActiveLineCount(ECountryType Country) const
{
	if (const FCountryFactoryData* Factory = FindFactory(Country))
	{
		return Factory->ActiveLines.Num();
	}
	return 0;
}

TArray<ECountryType> UWorldFactoryManager::GetActiveCountries() const
{
	TArray<ECountryType> Result;
	CountryFactories.GetKeys(Result);
	return Result;
}

bool UWorldFactoryManager::GetLineState(ECountryType Country, int32 LineId, FWorldFactoryLineState& OutState) const
{
	const FCountryFactoryData* Factory = FindFactory(Country);
	if (!Factory) return false;

	const int32 Idx = FindLineIndexById(*Factory, LineId);
	if (Idx == INDEX_NONE) return false;

	OutState = Factory->ActiveLines[Idx];

	// 경제 시각 lazy 계산 — 라인 시작 후 경제 시각으로 흐른 시간 × Rate = 현재 누적량(기기 시계 무관).
	// hidden/탭전환/레벨전환/PIE재시작 무관 자동 catch-up. ticker 의존 폐기.
	const double Elapsed = (GetEconomyNow() - OutState.StartWallUtc).GetTotalSeconds();
	OutState.LineElapsedSec = FMath::Max(Elapsed, 0.0);

	OutState.RatePerSecond *= GetHoldBoostMultiplier(Country);
	const double RawQty = OutState.LineElapsedSec * static_cast<double>(OutState.RatePerSecond);
	OutState.CurrentQty = FMath::Min<int64>(static_cast<int64>(FMath::FloorToDouble(RawQty)), OutState.TargetQty);
	OutState.bCompleted = (OutState.TargetQty > 0) && (OutState.CurrentQty >= OutState.TargetQty);

	return true;
}

int32 UWorldFactoryManager::GetUpgradeLevel(ECountryType Country, EWorldFactoryUpgradeType UpgradeType) const
{
	if (const FCountryFactoryData* Factory = FindFactory(Country))
	{
		if (const int32* Lv = Factory->UpgradeLevels.Find(UpgradeType))
		{
			return *Lv;
		}
	}
	return 0;
}

bool UWorldFactoryManager::GetUpgradeDef(EWorldFactoryUpgradeType Type, FWorldFactoryUpgradeDefinition& OutDef) const
{
	const UGameInstance* GI = GetGameInstance();
	if (!GI) return false;
	const UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) return false;
	return TableMgr->GetWorldFactoryUpgradeDefinition(Type, OutDef);
}

bool UWorldFactoryManager::UpgradeLevelUp(ECountryType Country, EWorldFactoryUpgradeType UpgradeType)
{
	if (UpgradeType == EWorldFactoryUpgradeType::Automation || UpgradeType == EWorldFactoryUpgradeType::RushProduction)
	{
		for (const FWorldFactoryLineState& ActiveLine : GetActiveLines(Country))
		{
			if (IsInstantFinishPending(Country, ActiveLine.LineId)) return false;
		}
	}
	FCountryFactoryData& Factory = GetOrCreateFactory(Country);
	int32& Level = Factory.UpgradeLevels.FindOrAdd(UpgradeType);

	// MaxLevel 가드 — DT 단일 진실. 0 = 무제한, 양수면 상한.
	FWorldFactoryUpgradeDefinition Def;
	if (GetUpgradeDef(UpgradeType, Def) && Def.MaxLevel > 0 && Level >= Def.MaxLevel)
	{
		return false;
	}
	if (Level < 0 || Level == MAX_int32) return false;

	if (UpgradeType == EWorldFactoryUpgradeType::Automation)
	{
		if (!GetUpgradeDef(UpgradeType, Def) || !FMath::IsFinite(Def.PerLevel)) return false;
		const double OldMultiplier = 1.0 + static_cast<double>(Def.PerLevel) * static_cast<double>(Level);
		const double NewMultiplier = 1.0 + static_cast<double>(Def.PerLevel) * static_cast<double>(Level + 1);
		if (!FMath::IsFinite(OldMultiplier) || OldMultiplier <= 0.0 ||
			!FMath::IsFinite(NewMultiplier) || NewMultiplier <= 0.0) return false;

		const FDateTime UpgradeUtc = GetEconomyNow();
		TArray<FWorldFactoryLineState> UpdatedLines = Factory.ActiveLines;
		for (FWorldFactoryLineState& Line : UpdatedLines)
		{
			if (!FMath::IsFinite(Line.RatePerSecond) || Line.RatePerSecond <= 0.0f || Line.TargetQty <= 0) return false;
			const double ElapsedSeconds = FMath::Max((UpgradeUtc - Line.StartWallUtc).GetTotalSeconds(), 0.0);
			const double HoldMultiplier = GetHoldBoostMultiplier(Country);
			const double RawProgress = ElapsedSeconds * static_cast<double>(Line.RatePerSecond) * HoldMultiplier;
			if (!FMath::IsFinite(RawProgress)) return false;
			if (RawProgress >= static_cast<double>(Line.TargetQty)) continue;

			const double NewRate = static_cast<double>(Line.RatePerSecond) * NewMultiplier / OldMultiplier;
			if (!FMath::IsFinite(NewRate) || NewRate <= 0.0 ||
				NewRate > static_cast<double>(std::numeric_limits<float>::max())) return false;
			const float StoredNewRate = static_cast<float>(NewRate);
			if (!FMath::IsFinite(StoredNewRate) || StoredNewRate <= 0.0f) return false;
			Line.RatePerSecond = StoredNewRate;
			if (Line.StartWallUtc > UpgradeUtc) continue;
			Line.StartWallUtc = UpgradeUtc - FTimespan::FromSeconds(
				RawProgress / (static_cast<double>(StoredNewRate) * HoldMultiplier));
		}
		Factory.ActiveLines = MoveTemp(UpdatedLines);
	}

	Level++;
	OnUpgradeChanged.Broadcast(Country, UpgradeType, Level);
	return true;
}

int32 UWorldFactoryManager::GetMaxLines(ECountryType Country) const
{
	FWorldFactoryUpgradeDefinition Def;
	if (!GetUpgradeDef(EWorldFactoryUpgradeType::LineExpansion, Def))
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] DT_WorldFactoryUpgradeDefinition 의 LineExpansion row 미발견. CSV reimport 또는 DT 등록 확인 필요."));
		return 0;
	}
	const int32 Level = GetUpgradeLevel(Country, EWorldFactoryUpgradeType::LineExpansion);
	return FMath::FloorToInt32(Def.BaseValue + Def.PerLevel * Level);
}

float UWorldFactoryManager::GetSpeedMultiplier(ECountryType Country) const
{
	FWorldFactoryUpgradeDefinition Def;
	if (!GetUpgradeDef(EWorldFactoryUpgradeType::Automation, Def))
	{
		return 1.0f;
	}
	return 1.0f + Def.PerLevel * GetUpgradeLevel(Country, EWorldFactoryUpgradeType::Automation);
}

float UWorldFactoryManager::GetSpecialtySpeedMultiplier(ECountryType Country, ECompanyType CompanyType, int32 ProductIndex) const
{
	if (Country == ECountryType::None || !IsManufacturingType(CompanyType) || ProductIndex <= 0) return 1.0f;
	const UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!Tables) return 1.0f;

	bool bRecipeFound = false;
	const FProductRecipeTable Recipe = Tables->GetProductRecipe(CompanyType, ProductIndex, bRecipeFound);
	if (!bRecipeFound || Recipe.FactorySpecialtyCountry != Country) return 1.0f;

	bool bCountryFound = false;
	const FCountryInfoTable Info = Tables->GetCountryInfo(Country, bCountryFound);
	if (!bCountryFound || !Info.bSupportsFactory || !Info.SupportedIndustries.Contains(CompanyType)
		|| !FMath::IsFinite(Info.FactorySpecialtySpeedMultiplier) || Info.FactorySpecialtySpeedMultiplier < 1.0f)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorldFactory] Invalid specialty configuration: country=%d industry=%d product=%d"),
			static_cast<int32>(Country), static_cast<int32>(CompanyType), ProductIndex);
		return 1.0f;
	}
	return Info.FactorySpecialtySpeedMultiplier;
}

float UWorldFactoryManager::GetProductSpeedMultiplier(ECountryType Country, ECompanyType CompanyType, int32 ProductIndex) const
{
	return GetSpeedMultiplier(Country) * GetSpecialtySpeedMultiplier(Country, CompanyType, ProductIndex);
}

float UWorldFactoryManager::GetHoldBoostMultiplier(ECountryType Country) const
{
	return Country != ECountryType::None && Country == ActiveHoldCountry ? OverseasHoldBoost::Multiplier : 1.0f;
}

void UWorldFactoryManager::RebaseHoldCountry(ECountryType Country, float NewMultiplier)
{
	FCountryFactoryData* Factory = CountryFactories.Find(Country);
	if (!Factory) return;
	const double OldMultiplier = GetHoldBoostMultiplier(Country);
	const FDateTime Now = GetEconomyNow();
	for (FWorldFactoryLineState& Line : Factory->ActiveLines)
	{
		if (!FMath::IsFinite(Line.RatePerSecond) || Line.RatePerSecond <= 0.0f || Line.TargetQty <= 0
			|| Line.StartWallUtc > Now) continue;
		const double OldRate = static_cast<double>(Line.RatePerSecond) * OldMultiplier;
		const double NewRate = static_cast<double>(Line.RatePerSecond) * NewMultiplier;
		const double Elapsed = FMath::Max(0.0, (Now - Line.StartWallUtc).GetTotalSeconds());
		const double Progress = FMath::Min(Elapsed * OldRate, static_cast<double>(Line.TargetQty));
		Line.StartWallUtc = Now - FTimespan::FromSeconds(Progress / NewRate + 0.00001);
	}
}

void UWorldFactoryManager::ClearHoldBoost()
{
	if (ActiveHoldCountry == ECountryType::None) return;
	RebaseHoldCountry(ActiveHoldCountry, 1.0f);
	ActiveHoldCountry = ECountryType::None;
}

bool UWorldFactoryManager::SetHoldBoostActive(ECountryType Country, bool bActive)
{
	if (!bActive)
	{
		if (Country == ECountryType::None || Country == ActiveHoldCountry) ClearHoldBoost();
		return true;
	}
	if (Country != ECountryType::None && Country == ActiveHoldCountry) return true;
	ClearHoldBoost();
	if (Country == ECountryType::None || !StaticEnum<ECountryType>()->IsValidEnumValue(static_cast<int64>(Country))) return false;
	const FCountryFactoryData* Factory = FindFactory(Country);
	if (!Factory || Factory->ActiveLines.IsEmpty())
	{
		ActiveHoldCountry = Country;
		return true;
	}
	for (const FWorldFactoryLineState& Line : Factory->ActiveLines)
	{
		if (IsInstantFinishPending(Country, Line.LineId)) return false;
	}
	// 완료 라인만 있어도 다른 생산 매니저의 가동 라인을 위해 요청은 수락한다.
	RebaseHoldCountry(Country, OverseasHoldBoost::Multiplier);
	ActiveHoldCountry = Country;
	return true;
}

float UWorldFactoryManager::GetRewardMultiplier(ECountryType Country) const
{
	FWorldFactoryUpgradeDefinition Def;
	if (!GetUpgradeDef(EWorldFactoryUpgradeType::QualityControl, Def))
	{
		return 1.0f;
	}
	return 1.0f + Def.PerLevel * GetUpgradeLevel(Country, EWorldFactoryUpgradeType::QualityControl);
}

int64 UWorldFactoryManager::GetVaultCapacity(ECountryType Country) const
{
	FWorldFactoryUpgradeDefinition Def;
	if (!GetUpgradeDef(EWorldFactoryUpgradeType::StorageExpansion, Def))
	{
		return 0;
	}
	const int32 Level = GetUpgradeLevel(Country, EWorldFactoryUpgradeType::StorageExpansion);
	return static_cast<int64>(Def.BaseValue + Def.PerLevel * Level);
}

float UWorldFactoryManager::GetInstantFinishDiscount(ECountryType Country) const
{
	FWorldFactoryUpgradeDefinition Def;
	if (!GetUpgradeDef(EWorldFactoryUpgradeType::RushProduction, Def))
	{
		return 0.0f;
	}
	const float Disc = Def.PerLevel * GetUpgradeLevel(Country, EWorldFactoryUpgradeType::RushProduction);
	return FMath::Clamp(Disc, 0.0f, RushDiscountHardCap);
}

int64 UWorldFactoryManager::GetUpgradeCost(ECountryType Country, EWorldFactoryUpgradeType UpgradeType) const
{
	FWorldFactoryUpgradeDefinition Def;
	if (!GetUpgradeDef(UpgradeType, Def))
	{
		return 0;
	}
	const int32 Level = GetUpgradeLevel(Country, UpgradeType);

	// double Pow 로 정확도 확보 + int64 범위 clamp (idle clicker 라 Lv 600+ 에서 오버플로 가능)
	const double CostD = static_cast<double>(Def.BaseCost)
		* FMath::Pow(static_cast<double>(Def.CostGrowthRate), static_cast<double>(Level));
	if (!FMath::IsFinite(CostD) || CostD >= static_cast<double>(MAX_int64)) return MAX_int64;
	return static_cast<int64>(FMath::Max(CostD, 0.0));
}

void UWorldFactoryManager::SerializeForSave(TMap<ECountryType, FCountryFactoryData>& OutData) const
{
	OutData = CountryFactories;
	if (FCountryFactoryData* Factory = OutData.Find(ActiveHoldCountry))
	{
		const FDateTime Now = GetEconomyNow();
		for (FWorldFactoryLineState& Line : Factory->ActiveLines)
		{
			if (Line.StartWallUtc > Now) continue;
			const double Elapsed = FMath::Max(0.0, (Now - Line.StartWallUtc).GetTotalSeconds());
			Line.StartWallUtc = Now - FTimespan::FromSeconds(Elapsed * OverseasHoldBoost::Multiplier);
		}
	}
}

void UWorldFactoryManager::LoadFromSave(const TMap<ECountryType, FCountryFactoryData>& InData)
{
	CountryFactories = InData;
	// 저장본은 기본 속도 timestamp 다(SerializeForSave 의 역변환). 라이브 홀드는 입력이 해제할 때까지 이어지므로
	// 홀드 중인 나라는 지금까지의 진행을 홀드 속도 시계로 다시 표현한다. 저장 뒤 흐른 시간은 기본 속도로만 쌓인다.
	if (FCountryFactoryData* HeldFactory = CountryFactories.Find(ActiveHoldCountry))
	{
		const FDateTime Now = GetEconomyNow();
		for (FWorldFactoryLineState& Line : HeldFactory->ActiveLines)
		{
			if (Line.StartWallUtc > Now) continue;
			const double Elapsed = FMath::Max(0.0, (Now - Line.StartWallUtc).GetTotalSeconds());
			Line.StartWallUtc = Now - FTimespan::FromSeconds(Elapsed / OverseasHoldBoost::Multiplier);
		}
	}
	// 진행도는 LineElapsedSec 누적치 그대로 — 게임 종료 동안 추가 흐름 없음.
	// 오프라인 보상은 세션 OnOfflineGainsRequested 의 ApplyServerOfflineCatchup 가 별도로 처리.
}

void UWorldFactoryManager::ApplyServerOfflineCatchup(float OfflineSeconds)
{
	// 경제 시각 lazy 모델 — 기본 1.0x 는 경제 시각 차이로 이미 자동 적용
	// (경제 시계가 서버 시각으로 공백을 건너뛰고, 오프라인 상한을 넘친 몫은 HandleEconomyTimeRebased 가 덜어 낸다).
	// 추가 OfflineEfficiencyMultiplier (0.2x) 효율 보정 = 점프 양 = OfflineSec × 0.2 만큼 추가 진행.
	// 단 효율이 1.0 미만이면 경제 시각 진행 자체가 너무 빠르니 음수 점프로 보정 필요.
	// 현재 OfflineEfficiencyMultiplier=0.2 → 자체 진행분의 (0.2-1.0) = -0.8x 보정 필요 → 양 차이 = -OfflineSec × 0.8 만큼 미래로 (덜 진행).
	// 정산 전 공백 뒤에 시작한 라인은 시계 건너뜀(1.0x)도 받지 않았으므로 보정하지 않는다 ― 보정하면 그만큼 멈춘다.
	if (OfflineSeconds <= 0.0f)
	{
		// 오프라인 초가 0이어도 이 정산으로 공백이 닫힐 수 있다
		ReleaseSettledGapMarks();
		return;
	}

	const double AdjustSec = static_cast<double>(OfflineSeconds) * (OfflineEfficiencyMultiplier - 1.0);  // 음수

	for (auto& Pair : CountryFactories)
	{
		for (FWorldFactoryLineState& Line : Pair.Value.ActiveLines)
		{
			if (Line.bStartedAfterUnsettledGap) continue;
			// AdjustSec 음수 → StartWallUtc 를 미래로 (덜 진행한 상태로 보정)
			Line.StartWallUtc -= FTimespan::FromSeconds(AdjustSec / GetHoldBoostMultiplier(Pair.Key));
		}
	}
	ReleaseSettledGapMarks();

	UE_LOG(LogTemp, Log, TEXT("[WorldFactory] Server offline catchup: %d countries, OfflineSec=%.0f Adjust=%.0fs (efficiency=%.0f%%)"),
		CountryFactories.Num(), OfflineSeconds, AdjustSec, OfflineEfficiencyMultiplier * 100.0);
}

FDateTime UWorldFactoryManager::GetEconomyNow() const
{
	return UGameClockSubsystem::GetEconomyNowUtcFor(GetGameInstance());
}

void UWorldFactoryManager::HandleEconomyTimeRebased(const FEconomyTimeRebase& Rebase)
{
	// 라인 진행 = (경제 시각 - StartWallUtc) × 속도. 시계가 건너뛴 만큼 시각을 같이 옮긴다 ―
	// 공백을 겪은 라인은 상한 안 공백만 생산하고(넘친 몫만큼 늦춤), 정산 전 공백 뒤에 시작한 라인은 건너뛴 폭 전체를 옮겨 공백을 생산하지 않는다.
	// 뒤로 간 시계에서는 둘 다 같은 양을 당겨 이미 흐른 진행(오프라인 효율 보정으로 미래에 둔 시각 포함)을 그대로 둔다.
	int32 Moved = 0;
	int32 AfterGap = 0;
	for (TPair<ECountryType, FCountryFactoryData>& Pair : CountryFactories)
	{
		for (FWorldFactoryLineState& Line : Pair.Value.ActiveLines)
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
		UE_LOG(LogTemp, Log, TEXT("[WorldFactory] Economy clock rebase: shift=%.1fs afterGapShift=%.1fs lines=%d afterGap=%d"),
			Rebase.Shift.GetTotalSeconds(), Rebase.AfterGapShift.GetTotalSeconds(), Moved, AfterGap);
	}
}

void UWorldFactoryManager::ReleaseSettledGapMarks()
{
	if (UGameClockSubsystem::IsOfflineGapUnsettledFor(GetGameInstance())) return;
	for (TPair<ECountryType, FCountryFactoryData>& Pair : CountryFactories)
	{
		for (FWorldFactoryLineState& Line : Pair.Value.ActiveLines)
		{
			Line.bStartedAfterUnsettledGap = false;
		}
	}
}

int32 UWorldFactoryManager::FindLineIndexById(const FCountryFactoryData& Factory, int32 LineId) const
{
	for (int32 i = 0; i < Factory.ActiveLines.Num(); ++i)
	{
		if (Factory.ActiveLines[i].LineId == LineId)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

// ApplyProgressToLine 폐기 — 경제 시각 lazy 모델에서 GetLineState 가 직접 계산.

bool UWorldFactoryManager::SeedLineProgress(ECountryType Country, int32 LineId, float ProgressRatio)
{
#if !UE_BUILD_SHIPPING
	// 진행도의 유일한 원천은 라인 시작 시각이라 백데이트가 유일한 경로다. 자원 선행이 필요해 후속 작업으로 남긴다.
	UE_LOG(LogTemp, Warning, TEXT("[PresetSeeder] WorldFactory SeedLineProgress 미구현 (country=%d line=%d ratio=%.2f)"),
		static_cast<int32>(Country), LineId, ProgressRatio);
#endif
	return false;
}
