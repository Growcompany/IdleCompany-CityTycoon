// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Enum/LootBoxRarity.h"

/**
 * 직원창(홈 · 로스터 타일 · 잠재 드로어 · 장비 슬롯)이 공유하는 표시색/잉크 단일 정의.
 * 전역 등급색 테이블(FLootBoxRarityUtility)은 상점·가챠·도감이 함께 쓰므로 고치지 않는다.
 */
namespace EmployeeRarityDisplay
{
	// 전역 Common 은 무채 회색이라 다크 판에서 "색이 없는" 칸으로 읽힌다 — 이 창에서만 한 톤 올린다
	FORCEINLINE FLinearColor CommonColor()
	{
		return FLinearColor::FromSRGBColor(FColor(0x8F, 0xB4, 0xC9));
	}

	// 창 안 모든 등급 틴트(칩·글로우·림·줄 아웃라인·슬롯 프레임)가 지나는 단일 함수
	FORCEINLINE FLinearColor Color(ELootBoxRarity Rarity)
	{
		return Rarity == ELootBoxRarity::Common ? CommonColor() : FLootBoxRarityUtility::GetRarityColor(Rarity);
	}

	// 전역 표는 sRGB 16진 값을 선형 자리에 그대로 담아 화면에선 한 톤 옅게 나온다(칩·림은 그 옅은 톤에 맞춰져 있다).
	// 연출의 빛·띠처럼 16진 값 그대로의 진한 등급색이 필요한 곳만 이 함수를 쓴다
	FORCEINLINE FLinearColor VividColor(ELootBoxRarity Rarity)
	{
		return Rarity == ELootBoxRarity::Common ? CommonColor() : FLinearColor::FromSRGBColor(FLootBoxRarityUtility::GetRarityColor(Rarity).ToFColor(false));
	}

	// 등급색의 색상은 두고 밝기만 내려 상대 휘도를 MaxLuminance 이하로 맞춘다 ― 밝은 판용 표를 따로 두지 않는다.
	// 선형 RGB 를 한 배율로 줄이면 휘도도 같은 배율로 줄어 목표까지 바로 내릴 수 있다
	FORCEINLINE FLinearColor DimToLuminance(const FLinearColor& Linear, float MaxLuminance)
	{
		const float Luminance = 0.2126f * Linear.R + 0.7152f * Linear.G + 0.0722f * Linear.B;
		const float Scale = Luminance > MaxLuminance ? MaxLuminance / Luminance : 1.f;
		return FLinearColor(Linear.R * Scale, Linear.G * Scale, Linear.B * Scale, 1.f);
	}

	// 밝은 판(휘도 약 0.85) 위 등급 글자 ― 휘도 0.15 이하 = 4.5:1 이상
	FORCEINLINE FLinearColor InkOnLight(ELootBoxRarity Rarity)
	{
		return DimToLuminance(VividColor(Rarity), 0.15f);
	}

	// 흰 글자를 얹는 등급 배지 면 ― 휘도 0.22 이하 = 흰 글자 3.9:1 이상
	FORCEINLINE FLinearColor BadgeFill(ELootBoxRarity Rarity)
	{
		return DimToLuminance(VividColor(Rarity), 0.22f);
	}
}

namespace EmployeeWindowInk
{
	// #ECEEF0 — 본문
	FORCEINLINE FLinearColor Body()
	{
		return FLinearColor::FromSRGBColor(FColor(0xEC, 0xEE, 0xF0));
	}

	// #A7B1BE — 보조/뮤트
	FORCEINLINE FLinearColor Mute()
	{
		return FLinearColor::FromSRGBColor(FColor(0xA7, 0xB1, 0xBE));
	}
}
