#include "UI/Panel/ProfileImagePanelWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "Player/MainMapPlayerController.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Profile/ProfileAvatarTileWidget.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/RankingManagerSubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/ProfileImageData.h"
#include "Enum/WidgetType.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/WrapBox.h"
#include "CommonTextBlock.h"
#include "CommonButtonBase.h"
#include "Groups/CommonButtonGroupBase.h"
#include "Data/GameSaveData.h"
#include "Engine/Texture2D.h"
#include "UI/Panel/InGameLayerWidget.h"

void UProfileImagePanelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();

	TileGroup = NewObject<UCommonButtonGroupBase>(this);
	TileGroup->SetSelectionRequired(true);

	if (UCloseButtonWidget* PanelCloseButton = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.AddDynamic(this, &UProfileImagePanelWidget::OnCloseButtonClicked);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.AddDynamic(this, &UProfileImagePanelWidget::OnBackgroundClicked);
	}
}

void UProfileImagePanelWidget::NativeDestruct()
{
	if (TileGroup)
	{
		TileGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		// 선택 필수인 채로 비우면 엔진이 남은 타일을 재선택한다(선택음 또는 ensure)
		TileGroup->SetSelectionRequired(false);
		TileGroup->RemoveAll();
		TileGroup = nullptr;
	}
	if (UCloseButtonWidget* PanelCloseButton = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.RemoveDynamic(this, &UProfileImagePanelWidget::OnCloseButtonClicked);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UProfileImagePanelWidget::OnBackgroundClicked);
	}

	Super::NativeDestruct();
}

void UProfileImagePanelWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr))
	{
		PC->GoToUIMode();
	}

	BuildTileGrid();
}

void UProfileImagePanelWidget::NativeOnDeactivated()
{
	ClearTiles();

	// 메뉴 체인은 다음 창이 닫힐 때까지 UI 모드를 유지한다 ― 단독 모달이므로 여기서 해제(짝: MenuPanel 은 이어 열 때 생략)
	if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr))
	{
		if (PC->GetCurrentInputMode() == EInputMode::UI)
		{
			PC->GoToNormalMode();
		}
	}
	Super::NativeOnDeactivated();
}

void UProfileImagePanelWidget::ClearTiles()
{
	if (TileGroup)
	{
		TileGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		// 선택 필수인 채로 비우면 엔진이 남은 타일을 하나씩 재선택하므로(선택음) 비우는 동안만 푼다
		TileGroup->SetSelectionRequired(false);
		TileGroup->RemoveAll();
		TileGroup->SetSelectionRequired(true);
	}
	if (ImageCardContainer)
	{
		ImageCardContainer->ClearChildren();
	}
}

void UProfileImagePanelWidget::BuildTileGrid()
{
	if (!ImageCardContainer || !TableMgr || !TileGroup) return;

	// 선택 복원이 저장/업로드를 튀기지 않도록, 델리게이트는 그리드를 다 세운 뒤에 붙인다.
	ClearTiles();

	TSubclassOf<UUserWidget> TileClass = TableMgr->GetWidgetClass(EWidgetType::ProfileAvatarTile);
	if (!TileClass) return;

	int32 CurrentProfileImageID = 0;
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		if (USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData())
		{
			CurrentProfileImageID = SaveData->GameData.ProfileImageID;
		}
	}

	const TArray<FProfileImageData> AllImages = TableMgr->GetAllProfileImages();

	int32 SelectedIndex = INDEX_NONE;
	for (int32 i = 0; i < AllImages.Num(); ++i)
	{
		UProfileAvatarTileWidget* Tile = CreateWidget<UProfileAvatarTileWidget>(this, TileClass);
		if (!Tile) continue;

		Tile->SetProfileImage(AllImages[i]);
		ImageCardContainer->AddChild(Tile);
		TileGroup->AddWidget(Tile);

		if (AllImages[i].ImageID == CurrentProfileImageID)
		{
			SelectedIndex = TileGroup->GetButtonCount() - 1;
		}
	}

	if (SelectedIndex != INDEX_NONE)
	{
		TileGroup->SelectButtonAtIndex(SelectedIndex, /*bAllowSound*/ false);
	}
	TileGroup->OnSelectedButtonBaseChanged.AddDynamic(this, &UProfileImagePanelWidget::OnTileSelectionChanged);

	if (CountText)
	{
		CountText->SetText(FText::AsNumber(AllImages.Num()));
	}
	RefreshPreview(CurrentProfileImageID);

	UE_LOG(LogTemp, Log, TEXT("[ProfileImagePanel] 아바타 타일 %d개 로드"), AllImages.Num());
}

void UProfileImagePanelWidget::OnTileSelectionChanged(UCommonButtonBase* SelectedButton, int32 ButtonIndex)
{
	UProfileAvatarTileWidget* Tile = Cast<UProfileAvatarTileWidget>(SelectedButton);
	if (!Tile) return;

	ApplyProfileImage(Tile->GetImageID());
	RefreshPreview(Tile->GetImageID());
}

void UProfileImagePanelWidget::ApplyProfileImage(int32 ImageID)
{
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		if (USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData())
		{
			SaveData->GameData.ProfileImageID = ImageID;
			SaveMgr->SaveGameData();
		}
	}

	// 다른 플레이어에게도 보이도록 서버 보고로 프로필 미러를 갱신한다(보드에는 다음 재구성 때 반영)
	if (URankingManagerSubsystem* RankingMgr = GetGameInstance()->GetSubsystem<URankingManagerSubsystem>())
	{
		RankingMgr->ReportToServer(/*bForce=*/true);
	}

	if (UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
	{
		if (UInGameLayerWidget* InGameLayer = UIMgr->GetInGameLayer())
		{
			InGameLayer->UpdateProfileImage(ImageID);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[ProfileImagePanel] 프로필 이미지 변경: ID=%d"), ImageID);
}

void UProfileImagePanelWidget::RefreshPreview(int32 ImageID)
{
	bool bFound = false;
	const FProfileImageData ImgData = TableMgr ? TableMgr->GetProfileImageData(ImageID, bFound) : FProfileImageData();

	if (PreviewImage && bFound && !ImgData.Icon.IsNull())
	{
		if (UTexture2D* Tex = ImgData.Icon.LoadSynchronous())
		{
			PreviewImage->SetBrushFromTexture(Tex);
		}
	}

	if (PreviewSubText)
	{
		PreviewSubText->SetText(bFound ? ImgData.DisplayName : FText::GetEmpty());
	}

	if (PreviewNameText)
	{
		FString DisplayName;
		if (const UFirebaseAuthSubsystem* AuthMgr = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			DisplayName = AuthMgr->GetDisplayName();
		}
		PreviewNameText->SetText(FText::FromString(DisplayName.IsEmpty() ? TEXT("Player") : DisplayName));
	}

	if (PreviewLevelText)
	{
		if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
		{
			PreviewLevelText->SetText(FText::AsNumber(SaveMgr->GetHQLevel()));
		}
	}
}

void UProfileImagePanelWidget::OnCloseButtonClicked()
{
	DeactivateWidget();
}

void UProfileImagePanelWidget::OnBackgroundClicked()
{
	DeactivateWidget();
}
