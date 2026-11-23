#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Engine/DataTable.h"
#include "Table/WidgetDataTable.h"
#include "UI/Panel/InstantFinishConfirmWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "Components/Image.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "Components/ProgressBar.h"
#include "CommonTextBlock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInstantFinishConfirmBindingTest,
	"CGR.WorldMap.InstantFinish.Binding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInstantFinishConfirmBindingTest::RunTest(const FString&)
{
	UDataTable* Table = LoadObject<UDataTable>(nullptr,
		TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass"));
	if (!TestNotNull(TEXT("DT_WidgetClass"), Table)) return false;
	const FWidgetDataTable* Row = Table->FindRow<FWidgetDataTable>(FName(TEXT("InstantFinishConfirm")),
		TEXT("InstantFinish binding"), false);
	if (!TestNotNull(TEXT("InstantFinishConfirm row"), Row)) return false;
	TestEqual(TEXT("widget enum"), Row->WidgetType, EWidgetType::InstantFinishConfirm);
	UClass* Class = Row->WidgetClass.Get();
	if (!TestNotNull(TEXT("registered class"), Class)) return false;
	TestTrue(TEXT("native parent"), Class->IsChildOf(UInstantFinishConfirmWidget::StaticClass()));
	const UWidgetBlueprintGeneratedClass* BPClass = Cast<UWidgetBlueprintGeneratedClass>(Class);
	if (!TestNotNull(TEXT("WBP class"), BPClass) || !TestNotNull(TEXT("compiled tree"), BPClass->GetWidgetTreeArchetype())) return false;
	struct FBinding { const TCHAR* Name; UClass* Type; };
	const FBinding Bindings[] = {
		{ TEXT("ModalFrame"), UModalFrameWidget::StaticClass() },
		{ TEXT("ProductIcon"), UImage::StaticClass() },
		{ TEXT("ProductName"), UCommonTextBlock::StaticClass() },
		{ TEXT("StatusText"), UCommonTextBlock::StaticClass() },
		{ TEXT("ProgressBar"), UProgressBar::StaticClass() },
		{ TEXT("BarText"), UCommonTextBlock::StaticClass() },
		{ TEXT("MessageText"), UCommonTextBlock::StaticClass() },
		{ TEXT("FacilityContextText"), UCommonTextBlock::StaticClass() },
		{ TEXT("WalletText"), UCommonTextBlock::StaticClass() },
		{ TEXT("ConfirmButton"), UCostActionButtonWidget::StaticClass() },
		{ TEXT("VideoButton"), UButtonWidget::StaticClass() },
		{ TEXT("TicketButton"), UButtonWidget::StaticClass() },
		{ TEXT("VideoMethodDescription"), UCommonTextBlock::StaticClass() },
		{ TEXT("TicketMethodDescription"), UCommonTextBlock::StaticClass() }
	};
	for (const FBinding& Binding : Bindings)
	{
		UWidget* Widget = BPClass->GetWidgetTreeArchetype()->FindWidget(Binding.Name);
		TestTrue(FString::Printf(TEXT("%s binding"), Binding.Name), Widget && Widget->IsA(Binding.Type));
	}
	for (const TCHAR* Name : { TEXT("VideoMethodRow"), TEXT("TicketMethodRow") })
	{
		const UWidget* Method = BPClass->GetWidgetTreeArchetype()->FindWidget(Name);
		TestTrue(FString::Printf(TEXT("%s acceleration method visible"), Name), Method
			&& Method->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	}
	return true;
}

#endif
