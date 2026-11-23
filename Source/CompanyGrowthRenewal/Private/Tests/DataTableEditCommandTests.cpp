#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Editor/DataTableEditCommand.h"
#include "Engine/DataTable.h"
#include "Misc/AutomationTest.h"
#include "Table/CityPlotData.h"

namespace DataTableEditCommandTests
{
	static UDataTable* MakeTable()
	{
		UDataTable* Table = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Table->RowStruct = FCityPlotData::StaticStruct();
		FCityPlotData Row;
		Row.MoneyPrice = 10;
		Row.BuildingCapacity = 1;
		Row.OccupantCompanyKeys = { 3, 4 };
		Table->AddRow(TEXT("A"), Row);
		Row.MoneyPrice = 20;
		Row.Center = FVector(1.0, 2.0, 3.0);
		Table->AddRow(TEXT("B"), Row);
		Row.MoneyPrice = 30;
		Row.OccupantCompanyKeys.Reset();
		Table->AddRow(TEXT("C"), Row);
		return Table;
	}

	static FString ExportRow(const UDataTable& Table, FName Row)
	{
		FString Text;
		Table.GetRowStruct()->ExportText(Text, Table.FindRowUnchecked(Row), nullptr, nullptr, PPF_None, nullptr);
		return Text;
	}

	static TArray<FString> ExportAll(const UDataTable& Table)
	{
		TArray<FString> Out;
		for (const FName& Row : Table.GetRowNames())
		{
			Out.Add(Row.ToString() + TEXT("=") + ExportRow(Table, Row));
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRDataTableApplyEditsSetsAndRenamesTest,
	"CGR.DataTable.ApplyEdits.SetsCellsAndRenamesInPlace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRDataTableApplyEditsSetsAndRenamesTest::RunTest(const FString& Parameters)
{
	using namespace DataTableEditCommandTests;
	UDataTable* Table = MakeTable();
	const FString BeforeB = ExportRow(*Table, TEXT("B"));
	const FCityPlotData BeforeA = *Table->FindRow<FCityPlotData>(TEXT("A"), TEXT("test"));
	const FCityPlotData BeforeC = *Table->FindRow<FCityPlotData>(TEXT("C"), TEXT("test"));

	CGRDataTableEdit::FEditSet Edits;
	FString Error;
	const bool bParsed = CGRDataTableEdit::ParseEdits(
		TEXT("{\"rename\":[[\"B\",\"B2\"]],\"set\":[")
		TEXT("{\"row\":\"A\",\"column\":\"MoneyPrice\",\"value\":\"123\"},")
		TEXT("{\"row\":\"C\",\"column\":\"BuildingCapacity\",\"value\":\"4\"}]}"),
		Edits, Error);
	if (!TestTrue(FString::Printf(TEXT("parse ok (%s)"), *Error), bParsed)) return false;
	TestEqual(TEXT("one rename parsed"), Edits.Renames.Num(), 1);
	TestEqual(TEXT("two cells parsed"), Edits.Cells.Num(), 2);

	if (!TestTrue(FString::Printf(TEXT("apply ok (%s)"), *Error), CGRDataTableEdit::ApplyEdits(*Table, Edits, Error))) return false;

	TestTrue(TEXT("row order keeps the renamed row in place"),
		Table->GetRowNames() == TArray<FName>{ TEXT("A"), TEXT("B2"), TEXT("C") });
	const FCityPlotData* A = Table->FindRow<FCityPlotData>(TEXT("A"), TEXT("test"));
	const FCityPlotData* C = Table->FindRow<FCityPlotData>(TEXT("C"), TEXT("test"));
	if (!TestNotNull(TEXT("A exists"), A) || !TestNotNull(TEXT("C exists"), C)) return false;
	TestEqual(TEXT("A.MoneyPrice set"), A->MoneyPrice, int64(123));
	TestEqual(TEXT("C.BuildingCapacity set"), C->BuildingCapacity, 4);
	TestEqual(TEXT("B2 carries B's values unchanged"), ExportRow(*Table, TEXT("B2")), BeforeB);

	FCityPlotData ExpectA = BeforeA;
	ExpectA.MoneyPrice = 123;
	FCityPlotData ExpectC = BeforeC;
	ExpectC.BuildingCapacity = 4;
	FString ExpectAText;
	FString ExpectCText;
	FCityPlotData::StaticStruct()->ExportText(ExpectAText, &ExpectA, nullptr, nullptr, PPF_None, nullptr);
	FCityPlotData::StaticStruct()->ExportText(ExpectCText, &ExpectC, nullptr, nullptr, PPF_None, nullptr);
	TestEqual(TEXT("A's other cells unchanged"), ExportRow(*Table, TEXT("A")), ExpectAText);
	TestEqual(TEXT("C's other cells unchanged"), ExportRow(*Table, TEXT("C")), ExpectCText);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRDataTableApplyEditsRejectsUnknownColumnTest,
	"CGR.DataTable.ApplyEdits.RejectsUnknownColumnWithoutChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRDataTableApplyEditsRejectsUnknownColumnTest::RunTest(const FString& Parameters)
{
	using namespace DataTableEditCommandTests;
	UDataTable* Table = MakeTable();
	const TArray<FString> Before = ExportAll(*Table);

	CGRDataTableEdit::FEditSet Edits;
	Edits.Renames.Emplace(TEXT("B"), TEXT("B2"));
	Edits.Cells.Add({ TEXT("A"), TEXT("MoneyPrice"), TEXT("123") });
	Edits.Cells.Add({ TEXT("A"), TEXT("NoSuchColumn"), TEXT("1") });
	FString Error;
	TestFalse(TEXT("unknown column rejected"), CGRDataTableEdit::ApplyEdits(*Table, Edits, Error));
	TestFalse(TEXT("error names the problem"), Error.IsEmpty());
	TestTrue(TEXT("table unchanged after unknown column"), ExportAll(*Table) == Before);

	CGRDataTableEdit::FEditSet BadValue;
	BadValue.Cells.Add({ TEXT("C"), TEXT("BuildingCapacity"), TEXT("4") });
	BadValue.Cells.Add({ TEXT("A"), TEXT("MoneyPrice"), TEXT("12x") });
	TestFalse(TEXT("partially parsed value rejected"), CGRDataTableEdit::ApplyEdits(*Table, BadValue, Error));
	TestTrue(TEXT("table unchanged after bad value"), ExportAll(*Table) == Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRDataTableApplyEditsRejectsOutOfRangeIntegerTest,
	"CGR.DataTable.ApplyEdits.RejectsOutOfRangeInteger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRDataTableApplyEditsRejectsOutOfRangeIntegerTest::RunTest(const FString& Parameters)
{
	using namespace DataTableEditCommandTests;
	UDataTable* Table = MakeTable();
	const TArray<FString> Before = ExportAll(*Table);

	FString Error;
	const CGRDataTableEdit::FCellEdit InvalidCells[] = {
		{ TEXT("C"), TEXT("BuildingCapacity"), TEXT("1572000000000") },
		{ TEXT("C"), TEXT("BuildingCapacity"), TEXT("2147483648") },
		{ TEXT("C"), TEXT("BuildingCapacity"), TEXT("-2147483649") },
		{ TEXT("A"), TEXT("MoneyPrice"), TEXT("9223372036854775808") },
		{ TEXT("A"), TEXT("MoneyPrice"), TEXT("-9223372036854775809") },
		{ TEXT("A"), TEXT("MoneyPrice"), TEXT("18446744073709551616") },
		{ TEXT("A"), TEXT("MoneyPrice"), TEXT("0x10000000000000000") },
		{ TEXT("A"), TEXT("MoneyPrice"), TEXT("0x7FFFFFFFFFFFFFFF") }
	};
	for (const CGRDataTableEdit::FCellEdit& InvalidCell : InvalidCells)
	{
		CGRDataTableEdit::FEditSet Edits;
		Edits.Renames.Emplace(TEXT("B"), TEXT("B2"));
		Edits.Cells.Add({ TEXT("B2"), TEXT("BuildingCapacity"), TEXT("4") });
		Edits.Cells.Add(InvalidCell);
		Error.Reset();
		TestFalse(FString::Printf(TEXT("%s rejects %s"), *InvalidCell.Column.ToString(), *InvalidCell.Value),
			CGRDataTableEdit::ApplyEdits(*Table, Edits, Error));
		TestFalse(TEXT("range rejection explains the error"), Error.IsEmpty());
		TestTrue(TEXT("all values and row names unchanged after rejection"), ExportAll(*Table) == Before);
		Table = MakeTable();
	}

	CGRDataTableEdit::FEditSet Wide;
	Wide.Cells.Add({ TEXT("A"), TEXT("MoneyPrice"), TEXT("1572000000000") });
	if (TestTrue(FString::Printf(TEXT("int64 column keeps a trillion-scale value (%s)"), *Error), CGRDataTableEdit::ApplyEdits(*Table, Wide, Error)))
	{
		TestEqual(TEXT("stored int64 value"), Table->FindRow<FCityPlotData>(TEXT("A"), TEXT("test"))->MoneyPrice, int64(1572000000000));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRDataTableApplyEditsIntegerBoundariesTest,
	"CGR.DataTable.ApplyEdits.AcceptsIntegerBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRDataTableApplyEditsIntegerBoundariesTest::RunTest(const FString& Parameters)
{
	using namespace DataTableEditCommandTests;
	struct FCase { const TCHAR* Column; const TCHAR* Value; int64 Expected; };
	const FCase Cases[] = {
		{ TEXT("BuildingCapacity"), TEXT("2147483647"), MAX_int32 },
		{ TEXT("BuildingCapacity"), TEXT("-2147483648"), MIN_int32 },
		{ TEXT("MoneyPrice"), TEXT("9223372036854775807"), MAX_int64 },
		{ TEXT("MoneyPrice"), TEXT("-9223372036854775808"), MIN_int64 },
		{ TEXT("MoneyPrice"), TEXT("+000123"), 123 }
	};
	for (const FCase& Case : Cases)
	{
		UDataTable* Table = MakeTable();
		CGRDataTableEdit::FEditSet Edits;
		Edits.Cells.Add({ TEXT("A"), FName(Case.Column), Case.Value });
		FString Error;
		if (TestTrue(FString::Printf(TEXT("accept %s = %s"), Case.Column, Case.Value),
			CGRDataTableEdit::ApplyEdits(*Table, Edits, Error)))
		{
			const FCityPlotData* Row = Table->FindRow<FCityPlotData>(TEXT("A"), TEXT("test"));
			const int64 Actual = Edits.Cells[0].Column == TEXT("MoneyPrice") ? Row->MoneyPrice : Row->BuildingCapacity;
			TestEqual(TEXT("integer stored exactly"), Actual, Case.Expected);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRDataTableApplyEditsRejectsRenameCollisionTest,
	"CGR.DataTable.ApplyEdits.RejectsRenameCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRDataTableApplyEditsRejectsRenameCollisionTest::RunTest(const FString& Parameters)
{
	using namespace DataTableEditCommandTests;
	UDataTable* Table = MakeTable();
	const TArray<FString> Before = ExportAll(*Table);

	CGRDataTableEdit::FEditSet Edits;
	Edits.Renames.Emplace(TEXT("A"), TEXT("C"));
	FString Error;
	TestFalse(TEXT("rename onto an existing row rejected"), CGRDataTableEdit::ApplyEdits(*Table, Edits, Error));
	TestTrue(TEXT("table unchanged"), ExportAll(*Table) == Before);

	CGRDataTableEdit::FEditSet Missing;
	Missing.Renames.Emplace(TEXT("Z"), TEXT("Z2"));
	TestFalse(TEXT("rename of a missing row rejected"), CGRDataTableEdit::ApplyEdits(*Table, Missing, Error));
	TestTrue(TEXT("table unchanged after missing rename"), ExportAll(*Table) == Before);
	return true;
}

#endif
