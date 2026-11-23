// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Element/Effects/FloatingNumberWidget.h"

#include "Components/TextBlock.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SkeletalMeshComponent.h"
#include "Enum/WidgetType.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"

float UFloatingNumberWidget::EaseOutBack(float A)
{
	// 0,1 에서 정확히 0,1 / 중간에 1을 넘겨 오버슈트(팝)
	const float C1 = 1.70158f;
	const float C3 = C1 + 1.0f;
	const float T = A - 1.0f;
	return 1.0f + C3 * T * T * T + C1 * T * T;
}

float UFloatingNumberWidget::EaseOutCubic(float A)
{
	const float T = 1.0f - A;
	return 1.0f - T * T * T;
}

UFloatingNumberWidget* UFloatingNumberWidget::Spawn(UUserWidget* Owner, UCanvasPanel* Host, const UWidget& Counter, const FText& Text, FLinearColor Color, int32 Row,
	const FVector2D& Offset)
{
	if (!Owner || !Host) return nullptr;

	// 칩 오른쪽 아래 모서리(절대) → Host 캔버스 로컬 (AbsoluteToLocal 패턴). 칩이 아직 배치 전이면 띄우지 않는다
	const FGeometry& CounterGeo = Counter.GetCachedGeometry();
	const FVector2D CounterSize = CounterGeo.GetLocalSize();
	if (CounterSize.X <= 0.0 || CounterSize.Y <= 0.0) return nullptr;
	const FGeometry CanvasGeo = Host->GetCachedGeometry();
	const FVector2D CounterBottomRight = CanvasGeo.AbsoluteToLocal(CounterGeo.LocalToAbsolute(CounterSize));

	UGameInstance* GI = Owner->GetGameInstance();
	if (!GI) return nullptr;

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) return nullptr;

	TSubclassOf<UUserWidget> WidgetClass = TableMgr->GetWidgetClass(EWidgetType::FloatingNumber);
	if (!WidgetClass)
	{
		// DT_WidgetClass 에 FloatingNumber 미등록 — loud failure (데이터 주도 원칙)
		UE_LOG(LogTemp, Warning, TEXT("[FloatingNumber] EWidgetType::FloatingNumber 클래스 미등록 (DT_WidgetClass 확인)"));
		return nullptr;
	}

	UFloatingNumberWidget* Widget = CreateWidget<UFloatingNumberWidget>(Owner, WidgetClass);
	if (!Widget) return nullptr;

	UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Host->AddChild(Widget));
	Widget->Play(Text, Color);
	if (!CanvasSlot) return Widget;

	float RowPitch = 0.f;
	if (Row > 0)
	{
		Widget->ForceLayoutPrepass();
		RowPitch = static_cast<float>(Widget->GetDesiredSize().Y) + BelowCounterGap;
	}
	// 끝 위치(칩 밑변 + 간격)보다 상승 거리만큼 아래에서 시작한다 ― 다 떠올라도 칩 안 숫자에 닿지 않는다
	CanvasSlot->SetAutoSize(true);
	CanvasSlot->SetAlignment(FVector2D(1.0f, 0.0f));
	CanvasSlot->SetPosition(CounterBottomRight
		+ FVector2D(-CounterRightInset, BelowCounterGap + RiseDistance + Row * RowPitch) + Offset);
	return Widget;
}

UFloatingNumberWidget* UFloatingNumberWidget::SpawnWorld(UUserWidget* WidgetOwner, UCanvasPanel* Host,
	AActor* AnchorActor, const FText& Text, FLinearColor Color)
{
	if (!WidgetOwner || !Host || !IsValid(AnchorActor)) return nullptr;
	UGameInstance* GI = WidgetOwner->GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	TSubclassOf<UUserWidget> WidgetClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::FactoryLaborerArrivalText) : nullptr;
	if (!WidgetClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FloatingNumber] EWidgetType::FactoryLaborerArrivalText 클래스 미등록 (DT_WidgetClass 확인)"));
		return nullptr;
	}

	UFloatingNumberWidget* Widget = CreateWidget<UFloatingNumberWidget>(WidgetOwner, WidgetClass);
	if (!Widget) return nullptr;
	if (UCanvasPanelSlot* CanvasSlot = Host->AddChildToCanvas(Widget))
	{
		CanvasSlot->SetAutoSize(true);
		CanvasSlot->SetAlignment(FVector2D(0.5f, 1.f));
		CanvasSlot->SetZOrder(10);
	}
	Widget->WorldHost = Host;
	Widget->PlayWorld(AnchorActor, Text, Color);
	return Widget;
}

void UFloatingNumberWidget::Play(const FText& Text, FLinearColor Color)
{
	bWorldMode = false;
	Elapsed = 0.f;
	HoldExtension = 0.f;
	MergeElapsed = -1.f;
	bPlaying = true;

	if (NumberText)
	{
		NumberText->SetText(Text);
		NumberText->SetColorAndOpacity(FSlateColor(Color));
	}

	// 첫 틱 전 풀사이즈 1프레임 깜빡임 방지
	FWidgetTransform Init;
	Init.Scale = FVector2D(0.5f, 0.5f);
	SetRenderTransform(Init);
	SetRenderOpacity(1.0f);
}

void UFloatingNumberWidget::Extend(const FText& Text)
{
	if (!IsScreenPlaying()) return;
	if (NumberText)
	{
		NumberText->SetText(Text);
	}
	// 지금부터 다시 원래 불투명 구간만큼 남긴다(페이드 중이었으면 바로 선명해진다)
	HoldExtension = Elapsed;
	MergeElapsed = (Elapsed < PopDuration || USettingsManagerSubsystem::IsReduceMotion(this)) ? -1.f : 0.f;
}

void UFloatingNumberWidget::PlayWorld(AActor* AnchorActor, const FText& Text, FLinearColor Color)
{
	if (!IsValid(AnchorActor)) return;
	bWorldMode = true;
	WorldAnchor = AnchorActor;
	WorldAnchorMesh = AnchorActor->FindComponentByClass<USkeletalMeshComponent>();
	Elapsed = 0.f;
	bPlaying = true;
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (NumberText)
	{
		NumberText->SetText(Text);
		NumberText->SetColorAndOpacity(FSlateColor(Color));
	}
	SetRenderTransformPivot(FVector2D(.5f, .5f));
	SetRenderTransform(FWidgetTransform());
	UpdateWorldPosition();
	SetRenderOpacity(bWorldOnScreen ? 1.f : 0.f);
}

void UFloatingNumberWidget::UpdateWorldPosition()
{
	AActor* AnchorActor = WorldAnchor.Get();
	UCanvasPanel* Host = WorldHost.Get();
	APlayerController* PC = GetOwningPlayer();
	if (!IsValid(AnchorActor) || AnchorActor->IsHidden() || !Host || !PC)
	{
		bWorldOnScreen = false;
		return;
	}

	FVector BoundsOrigin;
	FVector BoundsExtent;
	if (const USkeletalMeshComponent* CharacterMesh = WorldAnchorMesh.Get())
	{
		// Attached particle bounds must not move the label above the character's head.
		BoundsOrigin = CharacterMesh->Bounds.Origin;
		BoundsExtent = CharacterMesh->Bounds.BoxExtent;
	}
	else
	{
		AnchorActor->GetActorBounds(false, BoundsOrigin, BoundsExtent);
	}
	const FVector WorldPosition = BoundsOrigin + FVector(0.f, 0.f, BoundsExtent.Z + 16.f);
	FVector ViewLocation;
	FRotator ViewRotation;
	PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
	if (FVector::DotProduct(ViewRotation.Vector(), WorldPosition - ViewLocation) <= 0.f)
	{
		bWorldOnScreen = false;
		return;
	}
	FVector2D ViewportPosition;
	if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, WorldPosition, ViewportPosition, true))
	{
		bWorldOnScreen = false;
		return;
	}
	const FGeometry ViewportGeometry = UWidgetLayoutLibrary::GetViewportWidgetGeometry(this);
	const FGeometry HostGeometry = Host->GetCachedGeometry();
	const FVector2D ViewportSize = ViewportGeometry.GetLocalSize();
	const FVector2D HostSize = HostGeometry.GetLocalSize();
	const FVector2D HostPosition = HostGeometry.AbsoluteToLocal(ViewportGeometry.LocalToAbsolute(ViewportPosition));
	if (ViewportSize.X <= 0.f || ViewportSize.Y <= 0.f || HostSize.X <= 0.f || HostSize.Y <= 0.f
		|| ViewportPosition.X < 0.f || ViewportPosition.Y < 0.f
		|| ViewportPosition.X > ViewportSize.X || ViewportPosition.Y > ViewportSize.Y
		|| HostPosition.X < 0.f || HostPosition.Y < 0.f
		|| HostPosition.X > HostSize.X || HostPosition.Y > HostSize.Y)
	{
		bWorldOnScreen = false;
		return;
	}
	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
	{
		CanvasSlot->SetPosition(HostPosition);
	}
	bWorldOnScreen = true;
}

void UFloatingNumberWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!bPlaying) return;

	Elapsed += InDeltaTime;
	const float Duration = bWorldMode ? 2.4f : Lifetime + HoldExtension;
	const float T = FMath::Clamp(Elapsed / Duration, 0.f, 1.f);
	if (bWorldMode) UpdateWorldPosition();

	// Pop: 0~PopDuration 동안 0.5 → 1.0 (오버슈트)
	float Scale = 1.0f;
	if (Elapsed < PopDuration && (!bWorldMode || !USettingsManagerSubsystem::IsReduceMotion(this)))
	{
		const float PopA = FMath::Clamp(Elapsed / PopDuration, 0.f, 1.f);
		Scale = FMath::Lerp(0.5f, 1.0f, EaseOutBack(PopA));
	}
	else if (!bWorldMode && MergeElapsed >= 0.f)
	{
		MergeElapsed += InDeltaTime;
		const float DipA = FMath::Clamp(MergeElapsed / MergeDipDuration, 0.f, 1.f);
		Scale = FMath::Lerp(MergeDipScale, 1.0f, EaseOutCubic(DipA));
		if (DipA >= 1.f) MergeElapsed = -1.f;
	}

	// Rise: 원래 수명 동안 Y 0 → -RiseDistance (감속). 미룬 시간에는 다 떠오른 자리에 머문다
	const float RiseT = bWorldMode ? T : FMath::Clamp(Elapsed / Lifetime, 0.f, 1.f);
	const float RiseY = bWorldMode ? (USettingsManagerSubsystem::IsReduceMotion(this) ? 0.f : -18.f * EaseOutCubic(RiseT))
		: -RiseDistance * EaseOutCubic(RiseT);

	FWidgetTransform Xform;
	Xform.Translation = FVector2D(0.f, RiseY);
	Xform.Scale = FVector2D(Scale, Scale);
	Xform.Shear = FVector2D::ZeroVector;
	Xform.Angle = 0.f;
	SetRenderTransform(Xform);

	// Fade: FadeStart~Lifetime (Extend 로 미룬 만큼 뒤로)
	const float FadeAt = bWorldMode ? 1.8f : FadeStart + HoldExtension;
	float Opacity = 1.f;
	if (Elapsed >= FadeAt)
	{
		const float FadeA = FMath::Clamp((Elapsed - FadeAt) / (Duration - FadeAt), 0.f, 1.f);
		Opacity = 1.f - FadeA;
	}
	SetRenderOpacity(bWorldMode && !bWorldOnScreen ? 0.f : Opacity);

	if (T >= 1.0f)
	{
		bPlaying = false;
		RemoveFromParent();
	}
}
