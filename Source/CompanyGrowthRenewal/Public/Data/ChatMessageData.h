// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "ChatMessageData.generated.h"

/**
 * 채팅 메시지 데이터
 * - Firebase에서 수신한 메시지를 UE 측에서 관리하는 구조체
 */
USTRUCT(BlueprintType)
struct FChatMessage
{
	GENERATED_BODY()

	// Firebase 문서 ID
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	FString MessageId;

	// 발신자 pid
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	FString SenderId;

	// 발신자 표시 이름
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	FString SenderName;

	// 메시지 내용
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	FString Content;

	// 메시지 생성 시간 (ISO 8601)
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	FString CreatedAt;

	// 채널 ("global", "guild" 등)
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	FString Channel;

	// 발신자 프로필 이미지 (DT_ProfileImage.ImageID). 0 = 기본
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	int32 ProfileImageID = 0;

	// 내가 보내 응답 전에 먼저 띄운 메시지(로컬 에코)의 식별자. 서버에서 받은 메시지는 비어 있다 ―
	// 전송이 실패하면 이 값으로 정확히 그 에코만 거둔다
	UPROPERTY(BlueprintReadOnly, Category = "Chat")
	FString LocalEchoId;
};
