#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Editor/DataTableRowEditCommands.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRTableSetCellTextTest,
	"CGR.Table.SetCell.EscapedTextAndLocalization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRTableSetCellTextTest::RunTest(const FString& Parameters)
{
	const FText Old = FInternationalization::ForUseOnlyByLocMacroAndGraphNodeTextLiterals_CreateText(
		TEXT("old"), TEXT("PanelIntroNamespace"), TEXT("SkylineUnlock_0.Body"));
	const FText New = CGRTableSetCell::MakeTextValue(Old,
		TEXT("<key>직원 파워</>로 탑을 올라요.\\n도시 <key>[메뉴]</>에서 들어가요."));
	TestEqual(TEXT("spaces, markup, and newline survive"), New.ToString(),
		FString(TEXT("<key>직원 파워</>로 탑을 올라요.\n도시 <key>[메뉴]</>에서 들어가요.")));
	TestEqual(TEXT("namespace survives"), FTextInspector::GetNamespace(New).Get(FString()),
		FString(TEXT("PanelIntroNamespace")));
	TestEqual(TEXT("key survives"), FTextInspector::GetKey(New).Get(FString()),
		FString(TEXT("SkylineUnlock_0.Body")));
	TestEqual(TEXT("escaped slash stays literal"), CGRTableSetCell::MakeTextValue(FText::GetEmpty(),
		TEXT("literal \\\\n and \\t" )).ToString(), FString(TEXT("literal \\n and \\t")));
	return true;
}

#endif
