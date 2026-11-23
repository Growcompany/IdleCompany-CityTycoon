// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/WorldMapManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TradePort.h"

// ─────────────────────────────────────────────
// 완성품 인벤토리
// ─────────────────────────────────────────────
void UWorldMapManager::AddProduct(FIntPoint ProductKey, int64 Qty, EQualityGrade Grade, bool bShouldSave)
{
	if (Qty <= 0) return;

	int64& Cur = ProductInventory.FindOrAdd(ProductKey);
	Cur += Qty;

	// 등급은 기존값보다 높을 때만 갱신 (섞이면 상위 등급 유지)
	EQualityGrade& CurGrade = ProductGrades.FindOrAdd(ProductKey, EQualityGrade::F);
	if (static_cast<uint8>(Grade) > static_cast<uint8>(CurGrade))
	{
		CurGrade = Grade;
	}

	OnProductAdded.Broadcast(ProductKey, Cur);

	if (bShouldSave)
	{
		SaveGameData();
	}
}

bool UWorldMapManager::ConsumeProduct(FIntPoint ProductKey, int64 Qty, bool bShouldSave)
{
	if (Qty <= 0) return false;
	int64* Cur = ProductInventory.Find(ProductKey);
	if (!Cur || *Cur < Qty) return false;

	*Cur -= Qty;
	const int64 NewAmt = *Cur;

	if (NewAmt <= 0)
	{
		ProductInventory.Remove(ProductKey);
		ProductGrades.Remove(ProductKey);
	}

	OnProductConsumed.Broadcast(ProductKey, NewAmt);

	if (bShouldSave)
	{
		SaveGameData();
	}
	return true;
}

int64 UWorldMapManager::GetProductAmount(FIntPoint ProductKey) const
{
	const int64* Found = ProductInventory.Find(ProductKey);
	return Found ? *Found : 0;
}

EQualityGrade UWorldMapManager::GetProductGrade(FIntPoint ProductKey) const
{
	const EQualityGrade* Found = ProductGrades.Find(ProductKey);
	return Found ? *Found : EQualityGrade::F;
}

TArray<FIntPoint> UWorldMapManager::GetAllProductKeys() const
{
	TArray<FIntPoint> Keys;
	ProductInventory.GetKeys(Keys);
	return Keys;
}

int64 UWorldMapManager::GetTotalWarehouseValue() const
{
	const UGameInstance* GI = GetGameInstance();
	const UTradePort* Trade = GI ? GI->GetSubsystem<UTradePort>() : nullptr;
	if (!Trade) return 0;
	int64 Total = 0;
	for (const TPair<FIntPoint, int64>& Pair : ProductInventory)
	{
		const int64 Base = Trade->GetBasePrice(static_cast<ECompanyType>(Pair.Key.X), Pair.Key.Y);
		if (Base <= 0) continue;

		// 등급 배율 적용 (S=2.0, A=1.5, ..., F=0.5)
		const EQualityGrade* GradePtr = ProductGrades.Find(Pair.Key);
		const float GradeMul = GradePtr ? GetQualityGradeRevenueMultiplier(*GradePtr) : 1.0f;

		Total += FMath::RoundToInt64(Base * Pair.Value * GradeMul);
	}
	return Total;
}

void UWorldMapManager::DebugSeedRandomProducts(int32 NumSlots, int64 MinQty, int64 MaxQty)
{
	// 제조업(Electronics/Semiconductor/Automobile) x 프로젝트 1~100 풀에서 랜덤 슬롯.
	// Game/Finance/IT 는 무형 산업이라 판매 가능한 물품 없음 → 제외.
	TArray<ECompanyType> Manufacturing = {
		ECompanyType::Electronics,
		ECompanyType::Semiconductor,
		ECompanyType::Automobile,
	};

	// 미가용 업종(이번 출시 범위 밖)은 창고에 심지 않는다 ― 열리지 않는 업종의 재고는 팔 탭이 없다.
	// 전부 걸러지면 필터를 포기한다(디버그 시딩이 조용히 0건이 되는 쪽이 더 나쁘다).
	if (USaveLoadManager* AvailabilityMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveLoadManager>() : nullptr)
	{
		TArray<ECompanyType> AvailablePool = Manufacturing.FilterByPredicate([AvailabilityMgr](ECompanyType Candidate)
		{
			return AvailabilityMgr->IsIndustryAvailable(Candidate);
		});
		if (AvailablePool.Num() > 0) { Manufacturing = MoveTemp(AvailablePool); }
	}

	const int32 IndustryCount = Manufacturing.Num();
	const int32 ProjectMin = 1;
	const int32 ProjectMax = 100;
	const int32 GradeMin = static_cast<int32>(EQualityGrade::F);
	const int32 GradeMax = static_cast<int32>(EQualityGrade::S);

	for (int32 i = 0; i < NumSlots; ++i)
	{
		const ECompanyType Industry = Manufacturing[FMath::RandRange(0, IndustryCount - 1)];
		const int32 ProjectIdx = FMath::RandRange(ProjectMin, ProjectMax);
		const int64 Qty = FMath::RandRange(MinQty, MaxQty);
		const EQualityGrade Grade = static_cast<EQualityGrade>(FMath::RandRange(GradeMin, GradeMax));

		AddProduct(FIntPoint(static_cast<int32>(Industry), ProjectIdx), Qty, Grade, /*bShouldSave=*/false);
	}

	UE_LOG(LogTemp, Warning, TEXT("[WorldMapManager] DebugSeedRandomProducts: %d slots seeded (%d manufacturing, project 1~100, qty %lld~%lld)"),
		NumSlots, IndustryCount, MinQty, MaxQty);
}

// ─────────────────────────────────────────────
// SaveLoad 연동
// ─────────────────────────────────────────────
void UWorldMapManager::SerializeForSave(TMap<FIntPoint, int64>& OutProducts, TMap<FIntPoint, uint8>& OutGrades) const
{
	OutProducts = ProductInventory;

	OutGrades.Empty(ProductGrades.Num());
	for (const TPair<FIntPoint, EQualityGrade>& Pair : ProductGrades)
	{
		OutGrades.Add(Pair.Key, static_cast<uint8>(Pair.Value));
	}
}

void UWorldMapManager::LoadFromSave(const TMap<FIntPoint, int64>& InProducts, const TMap<FIntPoint, uint8>& InGrades)
{
	ProductInventory = InProducts;

	ProductGrades.Empty(InGrades.Num());
	for (const TPair<FIntPoint, uint8>& Pair : InGrades)
	{
		ProductGrades.Add(Pair.Key, static_cast<EQualityGrade>(Pair.Value));
	}
}

void UWorldMapManager::SaveGameData()
{
	if (USaveLoadManager* SaveMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveLoadManager>() : nullptr)
	{
		SaveMgr->SaveGameData();
	}
}
