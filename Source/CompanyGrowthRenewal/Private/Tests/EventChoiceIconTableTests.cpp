#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/DataTable.h"
#include "Engine/Texture2D.h"
#include "Enum/ChoiceArchetype.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/Csv/CsvParser.h"
#include "Table/EventChoiceIconTable.h"

// 익명 ns 금지 — 유니티 TU 병합 시 재정의 충돌
namespace EventChoiceIconTableTests
{
	static const TCHAR* TablePath = TEXT("/Game/CompanyGrowth/Table/Office/DT_EventChoiceIcon.DT_EventChoiceIcon");
	static const TCHAR* CsvRelativePath = TEXT("DataImport/DT_EventChoiceIcon_Import.csv");

	// None · Max 를 뺀 아키타입 = 이벤트 카드가 아이콘을 조회할 수 있는 전체 집합
	static TArray<EChoiceArchetype> CardArchetypes()
	{
		TArray<EChoiceArchetype> Out;
		const UEnum* Enum = StaticEnum<EChoiceArchetype>();
		for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
		{
			const int64 Value = Enum->GetValueByIndex(Index);
			if (Value == static_cast<int64>(EChoiceArchetype::None) || Value >= static_cast<int64>(EChoiceArchetype::Max))
			{
				continue;
			}
			Out.Add(static_cast<EChoiceArchetype>(Value));
		}
		return Out;
	}
}

// 새 아키타입을 enum 에 더하고 CSV 행을 빠뜨리면 카드 아이콘이 조용히 접힌다 ― 정본(CSV)에서 먼저 잡는다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventChoiceIconCsvCoversArchetypesTest, "CGR.Office.EventChoiceIcon.CsvCoversArchetypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEventChoiceIconCsvCoversArchetypesTest::RunTest(const FString& Parameters)
{
	using namespace EventChoiceIconTableTests;

	FString Csv;
	if (!TestTrue(TEXT("DT_EventChoiceIcon_Import.csv 를 읽는다"),
		FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectDir() / CsvRelativePath))))
	{
		return false;
	}
	const FCsvParser Parser(Csv);
	const FCsvParser::FRows& Rows = Parser.GetRows();
	if (!TestTrue(TEXT("머리줄 아래 행이 있다"), Rows.Num() > 1))
	{
		return false;
	}
	int32 ArchetypeColumn = INDEX_NONE;
	int32 IconColumn = INDEX_NONE;
	for (int32 Column = 0; Column < Rows[0].Num(); ++Column)
	{
		if (FCString::Stricmp(Rows[0][Column], TEXT("Archetype")) == 0) { ArchetypeColumn = Column; }
		if (FCString::Stricmp(Rows[0][Column], TEXT("Icon")) == 0) { IconColumn = Column; }
	}
	if (!TestTrue(TEXT("Archetype · Icon 열이 있다"), ArchetypeColumn != INDEX_NONE && IconColumn != INDEX_NONE))
	{
		return false;
	}

	TMap<FString, FString> IconByArchetype;
	for (int32 RowIndex = 1; RowIndex < Rows.Num(); ++RowIndex)
	{
		const TArray<const TCHAR*>& Row = Rows[RowIndex];
		if (Row.Num() <= FMath::Max(ArchetypeColumn, IconColumn))
		{
			continue;
		}
		const FString Archetype = FString(Row[ArchetypeColumn]).TrimStartAndEnd();
		TestFalse(FString::Printf(TEXT("아키타입 %s 행은 하나뿐이다"), *Archetype), IconByArchetype.Contains(Archetype));
		IconByArchetype.Add(Archetype, FString(Row[IconColumn]).TrimStartAndEnd());
	}

	const UEnum* Enum = StaticEnum<EChoiceArchetype>();
	for (const EChoiceArchetype Archetype : CardArchetypes())
	{
		const FString Name = Enum->GetNameStringByValue(static_cast<int64>(Archetype));
		const FString* Icon = IconByArchetype.Find(Name);
		TestTrue(FString::Printf(TEXT("CSV 에 %s 아이콘 경로가 있다"), *Name),
			Icon != nullptr && !Icon->IsEmpty() && !Icon->Equals(TEXT("None"), ESearchCase::IgnoreCase));
	}
	return true;
}

// 런타임 조회(TableManagerSubsystem::InitializeEventChoiceIconTable)와 같은 규칙으로 에셋을 읽는다 ― CSV 재임포트 누락을 잡는다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventChoiceIconAssetCoversArchetypesTest, "CGR.Office.EventChoiceIcon.AssetCoversArchetypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEventChoiceIconAssetCoversArchetypesTest::RunTest(const FString& Parameters)
{
	using namespace EventChoiceIconTableTests;

	const UDataTable* Table = LoadObject<UDataTable>(nullptr, TablePath);
	if (!TestNotNull(TEXT("DT_EventChoiceIcon 에셋"), Table)
		|| !TestTrue(TEXT("행 구조 = FEventChoiceIconRow"), Table->GetRowStruct() == FEventChoiceIconRow::StaticStruct()))
	{
		return false;
	}
	TMap<EChoiceArchetype, TSoftObjectPtr<UTexture2D>> Icons;
	Table->ForeachRow<FEventChoiceIconRow>(TEXT("EventChoiceIconTableTests"),
		[&Icons](const FName& RowName, const FEventChoiceIconRow& Row)
		{
			if (Row.Archetype != EChoiceArchetype::None)
			{
				Icons.Add(Row.Archetype, Row.Icon);
			}
		});

	for (const EChoiceArchetype Archetype : CardArchetypes())
	{
		const TSoftObjectPtr<UTexture2D>* Icon = Icons.Find(Archetype);
		TestTrue(FString::Printf(TEXT("%s 행이 있고 아이콘 텍스처가 로드된다"), *UEnum::GetValueAsString(Archetype)),
			Icon != nullptr && !Icon->IsNull() && Icon->LoadSynchronous() != nullptr);
	}
	return true;
}

#endif
