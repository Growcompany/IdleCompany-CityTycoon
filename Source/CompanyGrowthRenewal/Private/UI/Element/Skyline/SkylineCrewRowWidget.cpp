#include "UI/Element/Skyline/SkylineCrewRowWidget.h"

#include "CommonTextBlock.h"
#include "Core/CGGameInstance.h"
#include "Components/Image.h"
#include "Data/SkylineLobbyView.h"
#include "Components/SizeBox.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/EmployeeManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/CompanyInfoTable.h"
#include "UI/Element/Employee/EmployeeRosterCardWidget.h"

void USkylineCrewRowWidget::SetAce(const FSkylineAce& Ace, const FEmployeeInstance* Employee, int32 SlotCount)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;

	// 분야 이름은 산업마다 다르게 읽힌다 — 표시명은 DT 가 단일 진실, 매핑이 없으면 빈 칸
	const FText DisciplineName = (TableMgr && Ace.Slot != INDEX_NONE) ? TableMgr->GetDisciplineDisplayName(Ace.Industry, Ace.Slot) : FText::GetEmpty();
	if (DisciplineName.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineCrewRow] 분야 표시명 없음 (산업 %d, 슬롯 %d)"), static_cast<int32>(Ace.Industry), Ace.Slot);
	}
	if (DisciplineText)
	{
		DisciplineText->SetText(DisciplineName.IsEmpty() ? DisciplineName : FText::Format(NSLOCTEXT("Skyline", "AceRank", "{0} 1위"), DisciplineName));
	}

	if (DisciplineIcon)
	{
		UTexture2D* Icon = Ace.Slot != INDEX_NONE ? UGlobalUtilFunctions::GetDisciplineIcon(Ace.Slot, SlotCount) : nullptr;
		if (Icon) DisciplineIcon->SetBrushFromTexture(Icon);
		DisciplineIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	const bool bEmpty = Employee == nullptr;
	if (NameText)
	{
		NameText->SetText(bEmpty ? NSLOCTEXT("Skyline", "AceEmpty", "비어 있음") : FText::FromString(Employee->EmployeeName));
	}
	if (PowerText) PowerText->SetText(FSkylineLobbyView::MakePowerText(Ace.Power));
	if (PowerCaption) PowerCaption->SetText(NSLOCTEXT("Skyline", "AcePowerCaption", "파워"));
	if (PowerBox) PowerBox->SetVisibility(bEmpty ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (EmptyHintText) EmptyHintText->SetVisibility(bEmpty ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	CurrentEmployeeID = bEmpty ? INDEX_NONE : Employee->EmployeeID;
	if (BuildingIconPlate) BuildingIconPlate->SetVisibility(ESlateVisibility::Collapsed);

	// 재사용 행이라 매번 다시 건다 — 초상 촬영이 끝나면 실루엣을 사진으로 바꾼다
	if (UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr)
	{
		EmployeeMgr->OnEmployeePortraitUpdated.RemoveAll(this);
		if (!bEmpty) EmployeeMgr->OnEmployeePortraitUpdated.AddUObject(this, &USkylineCrewRowWidget::HandlePortraitUpdated);
	}
	ApplyPortrait();
}

void USkylineCrewRowWidget::SetBuilding(const FSkylineAce& Building)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;

	// 업종 이름·아이콘은 DT_CompanyInfo 가 단일 진실 — 행이 없으면 빈 칸 + 경고
	bool bHasInfo = false;
	const FCompanyInfoTable Info = TableMgr ? TableMgr->GetCompanyInfo(Building.Industry, bHasInfo) : FCompanyInfoTable();
	if (!bHasInfo || Info.DisplayName.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineCrewRow] DT_CompanyInfo 업종 표시명 없음 (업종 %d)"), static_cast<int32>(Building.Industry));
	}
	const FText IndustryName = bHasInfo ? Info.DisplayName : FText::GetEmpty();
	const bool bEmpty = Building.IsEmpty();

	CurrentEmployeeID = INDEX_NONE;
	if (UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr) EmployeeMgr->OnEmployeePortraitUpdated.RemoveAll(this);

	if (DisciplineIcon) DisciplineIcon->SetVisibility(ESlateVisibility::Collapsed);
	if (DisciplineText)
	{
		DisciplineText->SetText(bEmpty ? IndustryName
			: FText::Format(NSLOCTEXT("Skyline", "BuildingIndustryMembers", "{0} · 직원 {1}명"), IndustryName, FText::AsNumber(Building.MemberCount)));
	}

	FText Name;
	if (bEmpty)
	{
		Name = FText::Format(NSLOCTEXT("Skyline", "BuildingNone", "{0} 빌딩 없음"), IndustryName);
	}
	else if (const UCGGameInstance* Game = Cast<UCGGameInstance>(GI))
	{
		Name = Game->GetCompanyDisplayName(Building.BuildingIndex);
	}
	if (NameText) NameText->SetText(Name);

	if (PowerText) PowerText->SetText(FSkylineLobbyView::MakePowerText(Building.Power));
	if (PowerCaption) PowerCaption->SetText(NSLOCTEXT("Skyline", "BuildingPowerCaption", "합산"));
	if (PowerBox) PowerBox->SetVisibility(bEmpty ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (EmptyHintText) EmptyHintText->SetVisibility(ESlateVisibility::Collapsed);

	// 빈 칸은 아이콘 없이 우물만 남긴다 — 사람 실루엣은 빌딩 칸에 맞지 않는다
	UTexture2D* Icon = (!bEmpty && bHasInfo && !Info.PanelIcon.IsNull()) ? Info.PanelIcon.LoadSynchronous() : nullptr;
	if (!bEmpty && !Icon)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineCrewRow] DT_CompanyInfo.PanelIcon 없음 (업종 %d)"), static_cast<int32>(Building.Industry));
	}
	if (PortraitImage)
	{
		if (Icon)
		{
			FSlateBrush Brush = PortraitImage->GetBrush();
			Brush.SetResourceObject(Icon);
			Brush.SetUVRegion(FBox2f(FVector2f(0.0f, 0.0f), FVector2f(1.0f, 1.0f)));
			PortraitImage->SetBrush(Brush);
		}
		PortraitImage->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (BuildingIconPlate) BuildingIconPlate->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (EmptyPortrait) EmptyPortrait->SetVisibility(ESlateVisibility::Collapsed);
}

void USkylineCrewRowWidget::SetRowHeight(float Height)
{
	if (RowSize) RowSize->SetHeightOverride(Height);
	const float Side = FMath::Max(Height - PortraitInset, 0.0f);
	if (PortraitSize)
	{
		PortraitSize->SetWidthOverride(Side);
		PortraitSize->SetHeightOverride(Side);
	}
}

void USkylineCrewRowWidget::NativeDestruct()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>()) EmployeeMgr->OnEmployeePortraitUpdated.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void USkylineCrewRowWidget::HandlePortraitUpdated(int32 EmployeeID, int64 Revision)
{
	if (EmployeeID == CurrentEmployeeID) ApplyPortrait();
}

void USkylineCrewRowWidget::ApplyPortrait()
{
	UTexture2D* Portrait = CurrentEmployeeID != INDEX_NONE
		? UEmployeeRosterCardWidget::GetCachedPortrait(CurrentEmployeeID, PortraitLoadSize) : nullptr;

	if (PortraitImage)
	{
		if (Portrait)
		{
			// 세로로 긴 증명사진을 정사각 칸에 — 위를 조금 남기고 아래를 잘라 얼굴이 가운데 오게 한다(브러시 모양은 WBP 그대로)
			FSlateBrush Brush = PortraitImage->GetBrush();
			Brush.SetResourceObject(Portrait);
			const float Width = static_cast<float>(Portrait->GetSizeX());
			const float Height = static_cast<float>(FMath::Max(Portrait->GetSizeY(), 1));
			const float SquareV = FMath::Min(Width / Height, 1.0f);
			const float TopV = FMath::Clamp(PortraitTopCrop * Width / Height, 0.0f, 1.0f - SquareV);
			Brush.SetUVRegion(FBox2f(FVector2f(0.0f, TopV), FVector2f(1.0f, TopV + SquareV)));
			PortraitImage->SetBrush(Brush);
		}
		PortraitImage->SetVisibility(Portrait ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (EmptyPortrait) EmptyPortrait->SetVisibility(Portrait ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}
