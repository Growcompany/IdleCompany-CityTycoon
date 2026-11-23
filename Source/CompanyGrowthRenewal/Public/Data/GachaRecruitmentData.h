// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/EmployeeTypes.h"
#include "Enum/LootBoxRarity.h"
#include "Enum/GachaTier.h"
#include "GachaRecruitmentData.generated.h"

/**
 * 천장(Pity) 카운터
 * - 고급/프리미엄 티어별 독립 관리, 레전드를 얻으면 초기화
 * - 시작 회차·회당 보정·확정 회차는 DT_GachaPityRule (URecruitmentManagerSubsystem::GetPityRule)
 */
USTRUCT(BlueprintType)
struct FGachaPityData
{
	GENERATED_BODY()

	// 마지막 보장등급 획득 이후 뽑기 횟수
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Gacha|Pity")
	int32 PullsSinceLastGuaranteed = 0;

	// 해당 티어 총 뽑기 횟수
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Gacha|Pity")
	int32 TotalPulls = 0;

	void IncrementPull()
	{
		PullsSinceLastGuaranteed++;
		TotalPulls++;
	}

	void ResetPity()
	{
		PullsSinceLastGuaranteed = 0;
	}
};

/**
 * 마일리지 데이터 (프리미엄 뽑기 전용)
 * - 프리미엄 1회 뽑기마다 DT_GachaPityRule Recruit_Premium 행 MileagePerPull 만큼 적립
 *   (상점 안내·서버 consumeRules mileagePerItem 도 같은 값을 읽는다)
 * - 쓰는 곳 = 상점 마일리지 탭(EShopCurrency::Mileage) 하나 ― 채용 마일리지로 직원을 바로 교환하는 경로는 없다
 */
USTRUCT(BlueprintType)
struct FGachaMileageData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Gacha|Mileage")
	int32 CurrentPoints = 0;
};

/** 서버 뽑기 결제 경로. None = 티켓도 다이아도 안 되는 상태라 요청을 보내지 않는다 */
UENUM()
enum class EGachaPullRoute : uint8
{
	None,
	Ticket,
	Diamond
};

/**
 * 결제가 끝난 채용 뽑기 1건의 영수증 ― 고용하지 못한 몫을 환급할 근거.
 * 결제 1단위 = 뽑기 1회(채용권 1장 또는 다이아 단건)다.
 * 고용 확정이나 환급이 끝날 때까지 가챠 데이터에 실려 결제 직후 저장과 함께 남는다 ―
 * 그 사이 앱이 꺼지면 다음 실행의 첫 로드가 저장된 직원 명단으로 미고용분을 가려 환급한다.
 */
USTRUCT()
struct FRecruitPullReceipt
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	EGachaTier Tier = EGachaTier::Normal;

	UPROPERTY(SaveGame)
	EGachaPullRoute Route = EGachaPullRoute::None;

	// 결과를 받을 건물
	UPROPERTY(SaveGame)
	int32 BuildingIndex = INDEX_NONE;

	// 뽑기 순서의 직원 ID ― 환급 요청의 결과 목록과 맞지 않으면 다른 뽑기의 영수증이다
	UPROPERTY(SaveGame)
	TArray<int32> EmployeeIDs;

	// 뽑기 순서의 잠재 등급 ― 재실행 정산이 고용된 뽑기만으로 천장을 다시 쌓을 때 쓴다
	UPROPERTY(SaveGame)
	TArray<ELootBoxRarity> Rarities;

	// 이 뽑기 직전·직후의 천장 카운터(일반은 천장이 없어 기본값)
	UPROPERTY(SaveGame)
	FGachaPityData PityBefore;

	UPROPERTY(SaveGame)
	FGachaPityData PityAfter;

	// 서버 결제 요청(`/item/consume`·`/wallet/spend`)의 opId ― 서버 환급(`/recruit/refund`)이 이 결제를 가리킨다. 기기 경제는 빈 값
	UPROPERTY(SaveGame)
	FString PaymentOpId;
};

/**
 * 글로벌 가챠 데이터 (게임 전체 1개, 세이브 대상)
 * - 고급/프리미엄 각각 독립 Pity 카운터
 * - 프리미엄 전용 마일리지
 */
USTRUCT(BlueprintType)
struct FGachaRecruitmentData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Gacha")
	FGachaPityData AdvancedPity;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Gacha")
	FGachaPityData PremiumPity;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Gacha")
	FGachaMileageData Mileage;

	// 고용 확정·환급이 끝나지 않은 결제 영수증 ― URecruitmentManagerSubsystem 이 결제 때 쓰고 확정·환급 때 지운다
	UPROPERTY(SaveGame)
	TArray<FRecruitPullReceipt> PendingPullReceipts;
};

/**
 * UI 표시용 등급별 확률 1행 (Blueprint 친화 — TPair 대체)
 */
USTRUCT(BlueprintType)
struct FGachaRarityChance
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Gacha|Probability")
	ELootBoxRarity Rarity = ELootBoxRarity::Common;

	// 0~100 (퍼센트)
	UPROPERTY(BlueprintReadOnly, Category = "Gacha|Probability")
	float Percent = 0.f;
};

/**
 * 뽑기 결과 (런타임 전용)
 * - 레벨 전환 시 GameInstance에 저장하여 연출 맵에서 표시
 * - 세이브 대상 아님
 */
USTRUCT(BlueprintType)
struct FGachaResultData
{
	GENERATED_BODY()

	// 생성된 직원 인스턴스
	UPROPERTY(BlueprintReadWrite, Category = "Gacha|Result")
	FEmployeeInstance ResultEmployee;

	// 잠재능력 등급 (가챠의 핵심 가치)
	UPROPERTY(BlueprintReadWrite, Category = "Gacha|Result")
	ELootBoxRarity PotentialRarity = ELootBoxRarity::Common;

	// 사용한 뽑기 티어
	UPROPERTY(BlueprintReadWrite, Category = "Gacha|Result")
	EGachaTier UsedTier = EGachaTier::Normal;

	// 천장에 의한 확정 여부
	UPROPERTY(BlueprintReadWrite, Category = "Gacha|Result")
	bool bWasPityGuaranteed = false;

	// 배치할 건물 인덱스
	UPROPERTY(BlueprintReadWrite, Category = "Gacha|Result")
	int32 TargetBuildingIndex = INDEX_NONE;
};
