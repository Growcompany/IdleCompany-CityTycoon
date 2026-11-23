// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Building/TraitDetailPopupWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Cards/ItemCardWidget.h"
#include "CommonButtonBase.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "CommonTextBlock.h"
#include "Engine/GameInstance.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Table/BuildingTraitTable.h"
#include "Table/BuildingTraitSetBonusTable.h"
#include "Enum/BuildingTraitCategory.h"
#include "Enum/BuildingTraitTarget.h"
#include "Enum/LootBoxRarity.h"

UTraitDetailPopupWidget::UTraitDetailPopupWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 등급별 Trait 버튼 스타일 기본 매핑 (CUI_Style_Button_Trait_*). 슬롯(UTraitSlotWidget)과 동일.
	static ConstructorHelpers::FClassFinder<UCommonButtonStyle> CommonF(TEXT("/Game/CompanyGrowth/UI/CommonStyle/Button/Trait/CUI_Style_Button_Trait_Common.CUI_Style_Button_Trait_Common_C"));
	static ConstructorHelpers::FClassFinder<UCommonButtonStyle> UnusualF(TEXT("/Game/CompanyGrowth/UI/CommonStyle/Button/Trait/CUI_Style_Button_Trait_Unusual.CUI_Style_Button_Trait_Unusual_C"));
	static ConstructorHelpers::FClassFinder<UCommonButtonStyle> RareF(TEXT("/Game/CompanyGrowth/UI/CommonStyle/Button/Trait/CUI_Style_Button_Trait_Rare.CUI_Style_Button_Trait_Rare_C"));
	static ConstructorHelpers::FClassFinder<UCommonButtonStyle> EpicF(TEXT("/Game/CompanyGrowth/UI/CommonStyle/Button/Trait/CUI_Style_Button_Trait_Epic.CUI_Style_Button_Trait_Epic_C"));
	static ConstructorHelpers::FClassFinder<UCommonButtonStyle> LegendaryF(TEXT("/Game/CompanyGrowth/UI/CommonStyle/Button/Trait/CUI_Style_Button_Trait_Legendary.CUI_Style_Button_Trait_Legendary_C"));
	static ConstructorHelpers::FClassFinder<UCommonButtonStyle> MythicF(TEXT("/Game/CompanyGrowth/UI/CommonStyle/Button/Trait/CUI_Style_Button_Trait_Mythic.CUI_Style_Button_Trait_Mythic_C"));
	if (CommonF.Succeeded())    RarityStyleMap.Add(ELootBoxRarity::Common,    CommonF.Class);
	if (UnusualF.Succeeded())   RarityStyleMap.Add(ELootBoxRarity::Unusual,   UnusualF.Class);
	if (RareF.Succeeded())      RarityStyleMap.Add(ELootBoxRarity::Rare,      RareF.Class);
	if (EpicF.Succeeded())      RarityStyleMap.Add(ELootBoxRarity::Epic,      EpicF.Class);
	if (LegendaryF.Succeeded()) RarityStyleMap.Add(ELootBoxRarity::Legendary, LegendaryF.Class);
	if (MythicF.Succeeded())    RarityStyleMap.Add(ELootBoxRarity::Mythic,    MythicF.Class);
}

void UTraitDetailPopupWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (EquipButton)   EquipButton->OnClicked().AddUObject(this, &UTraitDetailPopupWidget::HandleEquipClicked);
	if (UnequipButton) UnequipButton->OnClicked().AddUObject(this, &UTraitDetailPopupWidget::HandleUnequipClicked);
	if (UIE_CloseButton) UIE_CloseButton->OnCloseClicked.AddDynamic(this, &UTraitDetailPopupWidget::HandleCloseClicked);
}

void UTraitDetailPopupWidget::NativeDestruct()
{
	if (EquipButton)   EquipButton->OnClicked().RemoveAll(this);
	if (UnequipButton) UnequipButton->OnClicked().RemoveAll(this);
	if (UIE_CloseButton) UIE_CloseButton->OnCloseClicked.RemoveDynamic(this, &UTraitDetailPopupWidget::HandleCloseClicked);

	Super::NativeDestruct();
}

UWidget* UTraitDetailPopupWidget::GetEquipButtonWidget() const
{
	return EquipButton;
}

void UTraitDetailPopupWidget::ConfigureForTrait(FName InTraitID, int32 InBuildingIndex, int32 InEquippedSlotIndex)
{
	CurrentTraitID = InTraitID;
	CurrentBuildingIndex = InBuildingIndex;
	CurrentEquippedSlotIndex = InEquippedSlotIndex;

	// 동적 생성(Collapsed) 팝업이라 NativeConstruct 바인딩 타이밍이 불확실 → 매 오픈마다 버튼 바인딩 보장(RemoveAll 로 중복 방지)
	if (EquipButton)   { EquipButton->OnClicked().RemoveAll(this);   EquipButton->OnClicked().AddUObject(this, &UTraitDetailPopupWidget::HandleEquipClicked); }
	if (UnequipButton) { UnequipButton->OnClicked().RemoveAll(this); UnequipButton->OnClicked().AddUObject(this, &UTraitDetailPopupWidget::HandleUnequipClicked); }
	if (UIE_CloseButton) { UIE_CloseButton->OnCloseClicked.RemoveDynamic(this, &UTraitDetailPopupWidget::HandleCloseClicked); UIE_CloseButton->OnCloseClicked.AddDynamic(this, &UTraitDetailPopupWidget::HandleCloseClicked); }

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UBuildingTraitManagerSubsystem* TraitMgr = GI ? GI->GetSubsystem<UBuildingTraitManagerSubsystem>() : nullptr;
	FBuildingTraitTableRow Row;
	if (!TableMgr || !TableMgr->GetBuildingTraitData(InTraitID, Row))
	{
		// 이전 특성 내용이 남아 다른 특성처럼 보이지 않게 비운다
		UE_LOG(LogTemp, Warning, TEXT("[TraitDetailPopup] 특성 '%s' 의 DT_BuildingTrait 행을 찾지 못해 상세를 비운다"), *InTraitID.ToString());
		ClearTraitContent();
		return;
	}

	// 아이콘 = 기존 UIE_TraitCard(UItemCardWidget) 재사용 — 카드가 프레임/그림자 내장, 여기선 SetIcon 만.
	// 행 아이콘이 비었거나 로드에 실패하면 이전 특성의 그림이 남지 않게 그림만 숨긴다
	if (HeaderCard)
	{
		UTexture2D* Tex = Row.Icon.IsNull() ? nullptr : Row.Icon.LoadSynchronous();
		if (Tex)
		{
			HeaderCard->SetIcon(Tex);
		}
		HeaderCard->SetIconVisible(Tex != nullptr);
		HeaderCard->SetItemID(InTraitID);
	}
	// 헤더 카드 배경 = 등급별 Trait 버튼 스타일
	if (HeaderCard)
	{
		if (TSubclassOf<UCommonButtonStyle>* StylePtr = RarityStyleMap.Find(Row.Rarity))
		{
			if (*StylePtr) HeaderCard->SetStyle(*StylePtr);
		}
	}

	// 이름 / 등급 / 분류·분야
	if (NameText) NameText->SetText(Row.DisplayName);
	const FLinearColor RarityColor = FLootBoxRarityUtility::GetRarityColor(Row.Rarity);
	// 런타임 SetColorAndOpacity 는 스타일 UpdateFromStyle 이후라 유지됨
	RarityText->SetText(FText::FromString(FLootBoxRarityUtility::GetKoreanName(Row.Rarity)));
	RarityText->SetColorAndOpacity(FSlateColor(RarityColor));
	ApplyMetaLine(Row.RequiredType);
	if (HeaderGlow)
	{
		HeaderGlow->SetColorAndOpacity(FLinearColor(RarityColor.R, RarityColor.G, RarityColor.B, 0.5f));
	}

	// 효과 = 대상 이름 + 수치(카드 캡션과 같은 함수) / 아래 설명 문장(비면 접음)
	const EBuildingTraitTarget EffectTarget = GetTargetForCategory(Row.Category);
	EffectTargetText->SetText(GetTraitTargetDisplayName(EffectTarget));
	EffectValueText->SetText(FormatTraitEffectValueText(EffectTarget, Row.BaseEffect));
	const FText DetailText = GetTraitTargetDetailText(EffectTarget, Row.BaseEffect);
	EffectDetailText->SetText(DetailText);
	EffectDetailText->SetVisibility(DetailText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	// 모드 분기 (인벤토리 = 장착 / 슬롯 = 해제)
	const bool bEquippedMode = (InEquippedSlotIndex >= 0);

	// 장착 불가 사유 (인벤토리 모드에서만 평가)
	bool bCanEquip = true;
	if (!bEquippedMode && TraitMgr)
	{
		bCanEquip = TraitMgr->CanEquipTraitToBuilding(InBuildingIndex, InTraitID);
	}
	bCurrentCanEquip = bCanEquip;
	if (TargetSlotHintText)
	{
		TargetSlotHintText->SetVisibility(ESlateVisibility::Collapsed);
	}
	const bool bShowRestriction = (!bEquippedMode && !bCanEquip);
	if (RestrictionText)
	{
		RestrictionText->SetText(FText::FromString(TEXT("이 건물 업종에는 장착할 수 없습니다")));
	}
	if (RestrictionSection)
	{
		RestrictionSection->SetVisibility(bShowRestriction ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	else if (RestrictionText)
	{
		RestrictionText->SetVisibility(bShowRestriction ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}

	if (EquipButton)
	{
		EquipButton->SetVisibility(bEquippedMode ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		EquipButton->SetIsEnabled(bCanEquip);
		EquipButton->SetButtonText(bCanEquip
			? FText::FromString(TEXT("장착"))
			: FText::FromString(TEXT("장착 불가")));
	}
	if (UnequipButton)
	{
		UnequipButton->SetVisibility(bEquippedMode ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		UnequipButton->SetButtonText(FText::FromString(TEXT("해제")));
	}

	// 세트 보너스 미리보기
	BuildSetBonusPreview(Row, InBuildingIndex);
}

void UTraitDetailPopupWidget::ClearTraitContent()
{
	if (HeaderCard) HeaderCard->SetIconVisible(false);
	if (HeaderGlow) HeaderGlow->SetColorAndOpacity(FLinearColor::Transparent);
	if (NameText) NameText->SetText(FText::GetEmpty());
	RarityText->SetText(FText::GetEmpty());
	RequirementText->SetVisibility(ESlateVisibility::Collapsed);
	EffectTargetText->SetText(FText::GetEmpty());
	EffectValueText->SetText(FText::GetEmpty());
	EffectDetailText->SetVisibility(ESlateVisibility::Collapsed);
	if (SetBonusSection)   SetBonusSection->SetVisibility(ESlateVisibility::Collapsed);
	else if (SetBonusText) SetBonusText->SetVisibility(ESlateVisibility::Collapsed);
	if (RestrictionSection)   RestrictionSection->SetVisibility(ESlateVisibility::Collapsed);
	else if (RestrictionText) RestrictionText->SetVisibility(ESlateVisibility::Collapsed);
	if (TargetSlotHintText) TargetSlotHintText->SetVisibility(ESlateVisibility::Collapsed);

	// 없는 특성에는 장착/해제할 대상이 없다 — SetEquipTarget 도 장착 버튼을 다시 살리지 않는다
	bCurrentCanEquip = false;
	if (EquipButton)   EquipButton->SetVisibility(ESlateVisibility::Collapsed);
	if (UnequipButton) UnequipButton->SetVisibility(ESlateVisibility::Collapsed);
}

void UTraitDetailPopupWidget::SetEquipTarget(int32 TargetSlotIndex, bool bSwap, bool bNoUnlockedSlot)
{
	if (!EquipButton || !bCurrentCanEquip) return;

	const bool bHasTarget = (TargetSlotIndex != INDEX_NONE);
	EquipButton->SetIsEnabled(bHasTarget);
	if (bHasTarget)
	{
		const FText SlotNo = FText::AsNumber(TargetSlotIndex + 1);
		EquipButton->SetButtonText(bSwap
			? FText::Format(NSLOCTEXT("TraitDetail", "EquipSwap", "{0}번 슬롯과 교체"), SlotNo)
			: FText::Format(NSLOCTEXT("TraitDetail", "EquipTo", "{0}번 슬롯에 장착"), SlotNo));
	}
	else
	{
		EquipButton->SetButtonText(bNoUnlockedSlot
			? NSLOCTEXT("TraitDetail", "EquipNoUnlocked", "슬롯 해금 필요")
			: NSLOCTEXT("TraitDetail", "EquipFull", "빈 슬롯 없음"));
	}

	if (TargetSlotHintText)
	{
		TargetSlotHintText->SetText(bNoUnlockedSlot
			? NSLOCTEXT("TraitDetail", "HintNoUnlocked", "위의 잠긴 칸을 눌러 슬롯을 먼저 해금하세요.")
			: NSLOCTEXT("TraitDetail", "HintFull", "장착 칸이 모두 찼습니다. 바꿀 칸을 먼저 누르세요."));
		TargetSlotHintText->SetVisibility(bHasTarget ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UTraitDetailPopupWidget::ApplyMetaLine(EBuildingTraitRequirement InRequirement)
{
	FText ReqText;
	switch (InRequirement)
	{
	case EBuildingTraitRequirement::Manufacturing: ReqText = FText::FromString(TEXT("제조 전용"));   break;
	case EBuildingTraitRequirement::Project:       ReqText = FText::FromString(TEXT("프로젝트 전용")); break;
	default:                                       ReqText = FText::FromString(TEXT("공통"));         break;
	}
	RequirementText->SetText(ReqText);
	// 3상태 상시 표시 — 침묵하면 "제약 없음"과 "못 봤음"이 구분되지 않는다
	RequirementText->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UTraitDetailPopupWidget::BuildSetBonusPreview(const FBuildingTraitTableRow& Row, int32 BuildingIndex)
{
	auto ShowSetSection = [this](bool bShow)
	{
		const ESlateVisibility V = bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
		if (SetBonusSection)   SetBonusSection->SetVisibility(V);
		else if (SetBonusText) SetBonusText->SetVisibility(V);
	};

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UBuildingTraitManagerSubsystem* TraitMgr = GI ? GI->GetSubsystem<UBuildingTraitManagerSubsystem>() : nullptr;
	if (!TableMgr || !TraitMgr) { ShowSetSection(false); return; }

	// 이 건물에 현재 장착된 같은 분야 개수
	int32 SameCategoryCount = 0;
	for (const FName& Equipped : TraitMgr->GetEquippedTraits(BuildingIndex))
	{
		if (Equipped.IsNone()) continue;
		FBuildingTraitTableRow ER;
		if (TableMgr->GetBuildingTraitData(Equipped, ER) && ER.Category == Row.Category)
		{
			++SameCategoryCount;
		}
	}

	FBuildingTraitSetBonus Bonus2, Bonus3;
	const bool bHas2 = TableMgr->GetBuildingTraitSetBonus(Row.Category, 2, Bonus2);
	const bool bHas3 = TableMgr->GetBuildingTraitSetBonus(Row.Category, 3, Bonus3);
	if (!bHas2 && !bHas3) { ShowSetSection(false); return; }

	// 표시명 SOT = BuildingTraitCategory.h (⚠ UMETA 는 에디터 전용 — 패키징 빌드에서 "Revenue"/"Efficiency" 로 떨어진다)
	const FText CatName = GetBuildingTraitCategoryDisplayName(Row.Category);

	if (SetBonusNameText)
	{
		// 구조화 트리: 세트명 + 진행 도트/카운트 + 2·3세트 행(달성=활성색)
		SetBonusNameText->SetText(FText::Format(NSLOCTEXT("TraitDetail", "SetName", "{0} 세트"), CatName));
		if (SetBonusProgressText)
		{
			SetBonusProgressText->SetText(FText::FromString(
				FString::Printf(TEXT("%d/3"), FMath::Clamp(SameCategoryCount, 0, 3))));
		}

		static const FLinearColor ActiveCol(0.597f, 0.791f, 0.650f);  // #CBE6D3
		static const FLinearColor MutedCol(0.337f, 0.451f, 0.381f);   // #9DB3A6
		auto FillLine = [&](UCommonTextBlock* LineText, bool bHas, int32 Req, const FBuildingTraitSetBonus& Bonus)
		{
			if (!LineText) return;
			if (!bHas) { LineText->SetVisibility(ESlateVisibility::Collapsed); return; }
			LineText->SetVisibility(ESlateVisibility::HitTestInvisible);
			LineText->SetText(FText::FromString(FString::Printf(TEXT("%d세트 %s"), Req,
				*FormatTraitEffectText(GetTargetForCategory(Bonus.Category), Bonus.BonusValue).ToString())));
			LineText->SetColorAndOpacity(FSlateColor(SameCategoryCount >= Req ? ActiveCol : MutedCol));
		};
		FillLine(SetBonus2Text, bHas2, 2, Bonus2);
		FillLine(SetBonus3Text, bHas3, 3, Bonus3);

		UImage* Dots[3] = { SetDot0.Get(), SetDot1.Get(), SetDot2.Get() };
		for (int32 i = 0; i < 3; ++i)
		{
			if (!Dots[i]) continue;
			Dots[i]->SetColorAndOpacity(SameCategoryCount > i
				? FLinearColor(0.275f, 0.521f, 0.347f, 1.0f)   // #8FBF9F 채움
				: FLinearColor(1.0f, 1.0f, 1.0f, 0.16f));      // 미달 = 흰 16%
		}
	}
	else if (SetBonusText)
	{
		// 구 트리 폴백 — 단일 문자열
		FString Out = FString::Printf(TEXT("[세트] %s (현재 %d개 장착)\n"), *CatName.ToString(), SameCategoryCount);
		if (bHas2) Out += FString::Printf(TEXT("2세트: %s\n"), *FormatTraitEffectText(GetTargetForCategory(Bonus2.Category), Bonus2.BonusValue).ToString());
		if (bHas3) Out += FString::Printf(TEXT("3세트: %s\n"), *FormatTraitEffectText(GetTargetForCategory(Bonus3.Category), Bonus3.BonusValue).ToString());
		SetBonusText->SetText(FText::FromString(Out.TrimEnd()));
	}
	ShowSetSection(true);
}

void UTraitDetailPopupWidget::HandleEquipClicked()
{
	OnEquipClicked.ExecuteIfBound(CurrentTraitID);
}

void UTraitDetailPopupWidget::HandleUnequipClicked()
{
	OnUnequipClicked.ExecuteIfBound(CurrentEquippedSlotIndex);
}

void UTraitDetailPopupWidget::HandleCloseClicked()
{
	OnCloseClicked.ExecuteIfBound();
}
