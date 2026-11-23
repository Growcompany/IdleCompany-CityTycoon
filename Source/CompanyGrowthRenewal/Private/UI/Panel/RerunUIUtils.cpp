#include "UI/Panel/RerunUIUtils.h"

#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Enum/QualityGrade.h"
#include "Core/CGGameInstance.h"
#include "Data/OperationData.h"
#include "Engine/Texture2D.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "UI/Element/Common/IconBrushUtils.h"
#include "UI/Element/Common/QualityGradeMedalUtils.h"

namespace CGRerunUI
{
	FText FormatDuration(double Seconds)
	{
		const int64 TotalMinutes = FMath::Max<int64>(0, FMath::CeilToInt64(Seconds / 60.0));
		if (TotalMinutes < 60)
		{
			return FText::Format(NSLOCTEXT("Rerun", "DurationMinutes", "{0}분"), FText::AsNumber(TotalMinutes));
		}
		const int64 Hours = TotalMinutes / 60;
		const int64 Minutes = TotalMinutes % 60;
		return Minutes > 0
			? FText::Format(NSLOCTEXT("Rerun", "DurationHoursMinutes", "{0}시간 {1}분"), FText::AsNumber(Hours), FText::AsNumber(Minutes))
			: FText::Format(NSLOCTEXT("Rerun", "DurationHours", "{0}시간"), FText::AsNumber(Hours));
	}

	FText FormatCountdown(double Seconds)
	{
		const int64 Whole = FMath::Max<int64>(0, FMath::CeilToInt64(Seconds));
		const int64 Hours = Whole / 3600;
		const int64 Minutes = (Whole % 3600) / 60;
		const int64 Remainder = Whole % 60;
		return Hours > 0
			? FText::FromString(FString::Printf(TEXT("%lld:%02lld:%02lld"), Hours, Minutes, Remainder))
			: FText::FromString(FString::Printf(TEXT("%02lld:%02lld"), Minutes, Remainder));
	}

	FText FormatMoney(double Amount)
	{
		return UGlobalUtilFunctions::AbbreviateNumber(static_cast<int64>(FMath::Max(0.0, Amount)),
			ENumberAbbrevStyle::KoreanUnit, ENumberRoundMode::Floor);
	}

	FText CompanyName(const UGameInstance* GI, int32 BuildingID)
	{
		const UCGGameInstance* CGInstance = Cast<UCGGameInstance>(GI);
		return CGInstance ? CGInstance->GetCompanyDisplayName(BuildingID) : FText::GetEmpty();
	}

	void ApplyCover(UImage* Target, const UGameInstance* GI, const FBestLaunchRecord& Record)
	{
		if (!Target) return;
		const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		UTexture2D* Cover = nullptr;
		if (TableMgr && Record.ProjectID > 0)
		{
			bool bFound = false;
			const FProjectData Project = TableMgr->ResolveProjectData(Record.ProjectID, bFound);
			if (bFound && !Project.Icon.IsNull()) { Cover = Project.Icon.LoadSynchronous(); }
		}
		if (Cover)
		{
			CGIconBrush::ApplyResource(Target, Cover, FVector2D(Cover->GetSizeX(), Cover->GetSizeY()));
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[Rerun] 표지 없음 ProjectID=%d"), Record.ProjectID);
		}
		Target->SetVisibility(Cover ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}

	void ApplyGrade(UGameInstance* GI, int32 BuildingID, const FBestLaunchRecord& Record, UBorder* Box, UCommonTextBlock* Text)
	{
		if (!Box) return;
		ECompanyType Company = Record.Industry;
		if (Company == ECompanyType::None)
		{
			if (USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr)
			{
				Company = SaveMgr->GetBuildingCompanyType(BuildingID);
			}
		}
		if (Text) { Text->SetText(FText::FromString(QualityGradeToAlphabetString(Record.QualityGrade))); }
		CGQualityGradeMedal::Apply(GI, Company, Record.QualityGrade, Box, Text);
	}
}
