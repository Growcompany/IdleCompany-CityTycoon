#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Manager/TableManagerSubsystem.h"
#include "UObject/StrongObjectPtr.h"

// TableManagerSubsystem.h 의 friend(이름 고정) ― 전체 Initialize 는 무관한 표의 Warning 까지 끌어와 판정을 깬다
struct FGachaOddsTableTestAccessor
{
	static void Initialize(UTableManagerSubsystem& Tables) { Tables.InitializeGachaOddsTables(); }

	static void InitializeWithFixtures(UTableManagerSubsystem& Tables, UDataTable* OddsFixture, UDataTable* PityFixture)
	{
		Tables.GachaRarityOddsDataTable = OddsFixture;
		Tables.GachaPityRuleDataTable = PityFixture;
		Tables.InitializeGachaOddsTables();
	}

	// 실제 확률표는 두고 천장 규칙 표만 뺀다 ― 「확률은 있는데 천장 행이 없는」 재임포트 사고 재현
	static void InitializeWithoutPity(UTableManagerSubsystem& Tables)
	{
		Tables.GachaPityRuleDataTable = nullptr;
		Tables.InitializeGachaOddsTables();
	}
};

namespace GachaOddsTestTables
{
	// 표 에셋은 생성자가 불러 둔다. GameInstance 는 Init 하지 않는다 ― 다른 하위 시스템·세이브 없음
	inline TStrongObjectPtr<UTableManagerSubsystem> MakeOddsTables()
	{
		TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
		FGachaOddsTableTestAccessor::Initialize(*Tables);
		return Tables;
	}

	// 두 표 모두 없는 TableManager ― 「DT 행 누락」 거부 경로 시험용. Warning: 「DT_GachaRarityOdds 없음」·「DT_GachaPityRule 없음」 각 1줄
	inline TStrongObjectPtr<UTableManagerSubsystem> MakeMissingOddsTables()
	{
		TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
		FGachaOddsTableTestAccessor::InitializeWithFixtures(*Tables, nullptr, nullptr);
		return Tables;
	}
}

#endif
