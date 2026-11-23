// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/ChatMessageData.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "HttpModule.h"
#include "ChatManagerSubsystem.generated.h"

/**
 * 채팅 매니저 서브시스템
 * - Firebase Functions REST API를 통해 글로벌 채팅 처리
 * - HTTP 폴링 방식으로 새 메시지 수신 (기본 3초 간격)
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UChatManagerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 새 메시지 수신 델리게이트
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnChatMessagesReceived, const TArray<FChatMessage>&);
	FOnChatMessagesReceived OnMessagesReceived;

	// 폴링 연속 실패 ↔ 복구. 상태가 바뀔 때만 방송 — 조용히 죽은 채팅을 UI에 드러내는 신호
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnChatConnectionChanged, bool);
	FOnChatConnectionChanged OnChatConnectionChanged;

	// 서버가 받지 않은 내 메시지의 로컬 에코를 캐시에서 거뒀다 (FChatMessage::LocalEchoId). 목록을 그린 위젯은 그 줄만 지운다
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnChatLocalEchoRemoved, const FString&);
	FOnChatLocalEchoRemoved OnLocalEchoRemoved;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// 서버 /chat/send 가 받는 본문 상한(UTF-16 코드 단위) ― routes/chat.ts MAX_MESSAGE_LENGTH 와 같아야 한다(한쪽만 고치지 말 것)
	static constexpr int32 MaxMessageLength = 200;

	// 서버의 발신자당 최소 전송 간격 ― routes/chat.ts SEND_INTERVAL_MS 와 같아야 한다. 더 촘촘하면 429 로 버려진다
	static constexpr double MinSendIntervalSeconds = 1.5;

	// 메시지 전송
	UFUNCTION(BlueprintCallable, Category = "Chat")
	void SendMessage(const FString& Content, const FString& Channel = TEXT("global"));

	/** 지금 보내면 서버가 확정적으로 거절하거나 요청 자체를 못 보내는가(길이 초과·미인증·빈도 제한). 거절 사유 문구, 보낼 수 있으면 빈 FText */
	FText GetSendRejectReason(const FString& Content) const;

	// 최근 메시지 수동 조회
	UFUNCTION(BlueprintCallable, Category = "Chat")
	void FetchRecentMessages(const FString& Channel = TEXT("global"), int32 Limit = 50);

	// 폴링 시작. IntervalSeconds 미지정(-1) 시 ini PollIntervalSeconds 사용, 양수면 그 값 우선
	UFUNCTION(BlueprintCallable, Category = "Chat")
	void StartPolling(float IntervalSeconds = -1.0f);

	// 폴링 중지
	UFUNCTION(BlueprintCallable, Category = "Chat")
	void StopPolling();

	UFUNCTION(BlueprintPure, Category = "Chat")
	const TArray<FChatMessage>& GetCachedMessages() const { return CachedMessages; }

	UFUNCTION(BlueprintPure, Category = "Chat")
	bool IsPolling() const { return bIsPolling; }

	// 늦게 생성된 위젯이 현재 연결 상태를 즉시 반영할 수 있게
	UFUNCTION(BlueprintPure, Category = "Chat")
	bool IsConnectionHealthy() const { return bConnectionHealthy; }

private:
	// Firebase Functions 기본 URL (Config에서 로드)
	FString FirebaseBaseUrl;

	// 캐시된 메시지 목록
	UPROPERTY()
	TArray<FChatMessage> CachedMessages;

	// 마지막으로 받은 메시지의 createdAt (폴링 최적화)
	FString LastMessageTimestamp;

	// 폴링 상태
	bool bIsPolling = false;
	FTimerHandle PollingTimerHandle;
	// 조회 응답 대기 중 ― 응답이 폴링 간격보다 늦을 때 같은 커서의 조회가 겹쳐 쌓이지 않게 한다
	bool bFetchInFlight = false;
	FString CurrentPollingChannel = TEXT("global");
	bool bCaptureIsolationEvaluated = false;
	bool bSuppressHttpRequestsForCapture = false;
	bool bCaptureIsolationMarkerLogged = false;

	// 최대 캐시 메시지 수
	int32 MaxCachedMessages = 100;

	// ini에서 읽은 폴링 기본 간격 (StartPolling 인자 기본값으로 사용)
	float ConfigPollIntervalSeconds = 3.0f;

	// 폴링 연속 실패 집계. 일시적 끊김으로 경고가 튀지 않게 임계값을 두고, 상태 전이에만 방송
	int32 ConsecutiveFetchFailures = 0;
	// 첫 조회가 성공하기 전까지는 연결 전으로 본다 ― 로그인 대기 중에 빈 띠가 "대화 없음"처럼 보이지 않게
	bool bConnectionHealthy = false;
	static constexpr int32 FetchFailureThreshold = 3;

	// Firebase idToken 대기 로그를 폴링마다 찍지 않게 하는 1회 래치
	bool bUnauthenticatedLogged = false;

	// Config에서 Firebase URL 로드
	void LoadFirebaseConfig();

	// 인증 준비 상태면 idToken, 아니면 빈 문자열(경고 1회)
	FString AcquireIdTokenOrLogOnce();

	// 전송 요청 발사. LocalEchoId = 이 요청이 확정할 로컬 에코. 반환값은 사용한 URL
	FString DispatchSendRequest(const FString& RequestBody, bool bAllowRetry, const FString& LocalEchoId);

	// 서버 401 → 토큰 갱신/재교환 위임. 재전송을 예약했으면 true(결과는 그 재전송이 정한다), 아니면 호출자가 실패로 끝낸다
	bool HandleAuthRejection(const FString& ResponseBody, const FString& RetryBody, bool bAllowResend, const FString& LocalEchoId);

	// 최종 실패 ― 그 로컬 에코를 거두고(서버가 이미 돌려준 메시지면 남긴다) 실패 사유를 알린다. Code 없음 = DEFAULT 문구
	void FailSentMessage(const FString& LocalEchoId, FName FailureCode);

	// 마지막으로 전송 요청을 내보낸 시각(FPlatformTime) ― 서버 빈도 제한(MinSendIntervalSeconds) 미러
	double LastSendRequestSeconds = -1.0e9;

	// 폴링 타이머 콜백
	void PollMessages();
	bool ShouldSuppressHttpRequests();
	void ProcessChatHttpRequest(const TSharedRef<IHttpRequest, ESPMode::ThreadSafe>& HttpRequest);

	// HTTP 응답 핸들러
	void OnSendMessageResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful,
		const FString& SentBody, bool bAllowResend, const FString& LocalEchoId);
	void OnFetchMessagesResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful);

	// 폴링 성공/실패 집계
	void HandleFetchFailure();
	void HandleFetchSuccess();

	// JSON 응답에서 메시지 배열 파싱
	TArray<FChatMessage> ParseMessagesFromJson(const FString& JsonString);
};
