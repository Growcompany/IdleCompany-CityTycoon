// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Common/CountdownText.h"

#include "CommonTextBlock.h"
#include "Data/GameClockRules.h"
#include "Engine/World.h"
#include "TimerManager.h"

void FCountdownTicker::Start(UWorld* InWorld, UCommonTextBlock* InText, TFunction<int64()> InSecondsProvider,
	const FString& InPrefix)
{
	Stop();

	World = InWorld;
	Text = InText;
	SecondsProvider = MoveTemp(InSecondsProvider);
	Prefix = InPrefix;

	if (InWorld && InText && SecondsProvider)
	{
		// 타이머 관리자는 GameInstance 소유라 맵이 바뀌어도 남는다. 월드가 먼저 사라지면 Stop 이 타이머에 닿지 못하므로,
		// 표시 대상(소유자 트리의 텍스트)에 약하게 묶어 소유자가 수거된 뒤에는 실행되지 않고 관리자에서 빠지게 한다
		InWorld->GetTimerManager().SetTimer(
			Handle, FTimerDelegate::CreateWeakLambda(InText, [this]() { Refresh(); }), 1.0f, true);
	}

	Refresh();
}

void FCountdownTicker::Start(UWorld* InWorld, UCommonTextBlock* InText, TFunction<int64()> InSecondsProvider,
	TFunction<FText(int64)> InFormatter)
{
	Start(InWorld, InText, MoveTemp(InSecondsProvider));
	Formatter = MoveTemp(InFormatter);
	Refresh();
}

void FCountdownTicker::Stop()
{
	if (UWorld* OwningWorld = World.Get())
	{
		OwningWorld->GetTimerManager().ClearTimer(Handle);
	}
	Handle.Invalidate();
	World.Reset();
	Text.Reset();
	SecondsProvider = nullptr;
	Formatter = nullptr;
}

void FCountdownTicker::Refresh() const
{
	UCommonTextBlock* Target = Text.Get();
	if (!Target || !SecondsProvider)
	{
		return;
	}

	if (Formatter)
	{
		Target->SetText(Formatter(SecondsProvider()));
		return;
	}
	Target->SetText(FText::FromString(Prefix + FGameClockRules::FormatCountdown(SecondsProvider())));
}
