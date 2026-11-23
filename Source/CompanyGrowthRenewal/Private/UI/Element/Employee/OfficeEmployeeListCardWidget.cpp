// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Employee/OfficeEmployeeListCardWidget.h"
#include "UI/Element/Employee/EmployeeRosterCardWidget.h"
#include "Global/GlobalUtilFunctions.h"
#include "Data/EntityCardData.h"
#include "Manager/EmployeeManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/UIIconData.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "CommonTextBlock.h"
#include "Engine/Texture2D.h"
#include "Animation/WidgetAnimation.h"

void UOfficeEmployeeListCardWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 버튼 클릭 이벤트 바인딩
	OnClicked().AddUObject(this, &UOfficeEmployeeListCardWidget::OnButtonClicked);
	if (UGameInstance* GI = GetGameInstance())
	{
		EmployeeManager = GI->GetSubsystem<UEmployeeManager>();
		if (EmployeeManager)
		{
			EmployeeManager->OnEmployeeExperienceChanged.AddUObject(this, &ThisClass::HandleEmployeeExperienceChanged);
		}
	}

	// 선택 테두리 초기 숨김
	if (SelectionBorder)
	{
		SelectionBorder->SetVisibility(ESlateVisibility::Collapsed);
	}

	// 레벨업 이미지 초기 숨김
	if (LevelUpImage)
	{
		LevelUpImage->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UOfficeEmployeeListCardWidget::NativeDestruct()
{
	Super::NativeDestruct();

	OnClicked().RemoveAll(this);
	if (EmployeeManager)
	{
		EmployeeManager->OnEmployeeExperienceChanged.RemoveAll(this);
	}
}

void UOfficeEmployeeListCardWidget::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	// ListView에서 데이터가 설정될 때 호출됨 (스크롤 시 재활용될 때마다)
	if (UEntityCardData* CardData = Cast<UEntityCardData>(ListItemObject))
	{
		SetEmployeeInfo(CardData->EmployeeInfo);
	}
}

void UOfficeEmployeeListCardWidget::SetEmployeeInfo(const FEmployeeInstance& InEmployeeData)
{
	EmployeeData = InEmployeeData;

	// 직원 초상화 로드
	if (EmployeeImage)
	{
		LoadPortraitImage(EmployeeData.EmployeeID);
	}

	// 부서 아이콘 로드
	LoadDepartmentIcon(EmployeeData.Department);

	// 레벨 표시
	if (LevelText)
	{
		LevelText->SetText(FText::FromString(FString::Printf(TEXT("Lv.%d"), EmployeeData.Level)));
	}

	// 직원 이름 + 직급 표시
	if (EmployeeText)
	{
		// 직급 가져오기
		EEmployeeRank Rank = UEmployeeTypeHelper::GetRankFromEnhancementLevel(EmployeeData.EnhancementLevel);
		FString RankString;
		switch (Rank)
		{
		case EEmployeeRank::Intern:           RankString = TEXT("인턴"); break;
		case EEmployeeRank::Assistant:        RankString = TEXT("사원"); break;
		case EEmployeeRank::Associate:        RankString = TEXT("주임"); break;
		case EEmployeeRank::SeniorAssociate:  RankString = TEXT("대리"); break;
		case EEmployeeRank::Manager:          RankString = TEXT("과장"); break;
		case EEmployeeRank::SeniorManager:    RankString = TEXT("차장"); break;
		case EEmployeeRank::Director:         RankString = TEXT("부장"); break;
		case EEmployeeRank::ManagingDirector: RankString = TEXT("이사"); break;
		case EEmployeeRank::ExecutiveDirector:RankString = TEXT("상무"); break;
		case EEmployeeRank::VP:               RankString = TEXT("전무"); break;
		case EEmployeeRank::VicePresident:    RankString = TEXT("부사장"); break;
		case EEmployeeRank::President:        RankString = TEXT("사장"); break;
		case EEmployeeRank::Chairman:         RankString = TEXT("회장"); break;
		default:                              RankString = TEXT(""); break;
		}

		FString DisplayText = FString::Printf(TEXT("%s %s"), *EmployeeData.EmployeeName, *RankString);
		EmployeeText->SetText(FText::FromString(DisplayText));
	}

	// 레벨업 가능 표시 업데이트
	UpdateLevelUpIndicator();

	UE_LOG(LogTemp, Log, TEXT("[OfficeEmployeeListCardWidget] SetEmployeeInfo - ID: %d, Name: %s, Level: %d"),
		EmployeeData.EmployeeID, *EmployeeData.EmployeeName, EmployeeData.Level);
}

void UOfficeEmployeeListCardWidget::LoadDepartmentIcon(EEmployeeDepartment Department)
{
	if (!DepartmentImage)
	{
		return;
	}

	const int32 PrimarySlot = GetPrimaryDisciplineSlot(EmployeeData);
	if (!EmployeeData.DisciplinePoints.IsEmpty())
	{
		UTexture2D* JobIcon = UGlobalUtilFunctions::GetDisciplineIcon(PrimarySlot, EmployeeData.DisciplinePoints.Num());
		DepartmentImage->SetBrushFromTexture(JobIcon, false);
		DepartmentImage->SetVisibility(JobIcon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		return;
	}

	// 부서별 RowName
	FName RowName;
	switch (Department)
	{
	case EEmployeeDepartment::Development:
		RowName = TEXT("Department_Development");
		break;
	case EEmployeeDepartment::Design:
		RowName = TEXT("Department_Design");
		break;
	case EEmployeeDepartment::Sales:
		RowName = TEXT("Department_Sales");
		break;
	case EEmployeeDepartment::HR:
		RowName = TEXT("Department_HR");
		break;
	case EEmployeeDepartment::Management:
		RowName = TEXT("Department_Management");
		break;
	default:
		DepartmentImage->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	// TableManager에서 아이콘 가져오기
	UTableManagerSubsystem* TableManager = GetWorld()->GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (!TableManager)
	{
		DepartmentImage->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	bool bSuccess = false;
	FUIIconData IconData = TableManager->GetUIIconData(RowName, bSuccess);

	if (bSuccess && !IconData.Icon.IsNull())
	{
		UTexture2D* IconTexture = IconData.Icon.LoadSynchronous();
		if (IconTexture)
		{
			DepartmentImage->SetBrushFromTexture(IconTexture);
			DepartmentImage->SetVisibility(ESlateVisibility::Visible);
			return;
		}
	}

	DepartmentImage->SetVisibility(ESlateVisibility::Collapsed);
}

void UOfficeEmployeeListCardWidget::OnButtonClicked()
{
	UE_LOG(LogTemp, Log, TEXT("[OfficeEmployeeListCardWidget] Card clicked - EmployeeID: %d"), EmployeeData.EmployeeID);

	// 델리게이트 브로드캐스트
	OnOfficeEmployeeListCardClicked.Broadcast(EmployeeData.EmployeeID, this);
}

void UOfficeEmployeeListCardWidget::SetSelected(bool bInSelected)
{
	bIsSelected = bInSelected;

	// CommonButtonBase의 선택 스타일 적용
	SetSelectedInternal(bInSelected, false);

	// 선택 테두리 표시/숨김
	if (SelectionBorder)
	{
		SelectionBorder->SetVisibility(bInSelected ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}

	UE_LOG(LogTemp, Log, TEXT("[OfficeEmployeeListCardWidget] SetSelected(%s) - EmployeeID: %d"),
		bInSelected ? TEXT("true") : TEXT("false"), EmployeeData.EmployeeID);
}

void UOfficeEmployeeListCardWidget::LoadPortraitImage(int32 EmployeeID)
{
	if (!EmployeeImage)
	{
		return;
	}

	// 리스트 엔트리는 스크롤 재활용마다 여기로 온다 ― 공용 캐시가 같은 사진의 반복 디코드를 막는다
	UTexture2D* Portrait = UEmployeeRosterCardWidget::GetCachedPortrait(EmployeeID, PortraitDisplaySize);
	if (!Portrait)
	{
		EmployeeImage->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	EmployeeImage->SetBrushFromTexture(Portrait);
	EmployeeImage->SetVisibility(ESlateVisibility::Visible);
}

void UOfficeEmployeeListCardWidget::UpdateLevelUpIndicator()
{
	if (!LevelUpImage)
	{
		return;
	}

	UGameInstance* GI = GetWorld()->GetGameInstance();
	if (!GI)
	{
		LevelUpImage->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	UEmployeeManager* Manager = GI->GetSubsystem<UEmployeeManager>();
	if (!Manager)
	{
		LevelUpImage->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const bool bCanLevelUp = Manager->CanLevelUpEmployee(EmployeeData.EmployeeID);

	if (bCanLevelUp)
	{
		LevelUpImage->SetVisibility(ESlateVisibility::HitTestInvisible);

		// 플로팅 애니메이션 재생 (무한 반복)
		if (LevelUpFloatAnim)
		{
			PlayAnimation(LevelUpFloatAnim, 0.f, 0);
		}
	}
	else
	{
		LevelUpImage->SetVisibility(ESlateVisibility::Collapsed);

		// 애니메이션 중지
		if (LevelUpFloatAnim)
		{
			StopAnimation(LevelUpFloatAnim);
		}
	}
}

void UOfficeEmployeeListCardWidget::HandleEmployeeExperienceChanged(int32 EmployeeID)
{
	if (EmployeeID == EmployeeData.EmployeeID) UpdateLevelUpIndicator();
}
