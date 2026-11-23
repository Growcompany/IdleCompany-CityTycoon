#pragma once

namespace CityPlotRules
{
	// 레벨 배치 부지는 인접 게이트를 면제한다 — 되돌릴 때 여기 한 곳만 false 로.
	// 리버워크 39부지는 블록이 촘촘해(최대 대각 간극 4,040) 간극 판정이 성립하지만, 손으로 놓는 부지는
	// 도로를 사이에 두고 5,000 을 넘기 쉽고 그러면 시작 부지 다음부터 전부 도달 불가가 된다.
	// 부지가 소수일 때 확장 병목은 가격 사다리가 맡는다(회사 인수 게이트도 같은 이유로 2026-06-28 제거).
	inline constexpr bool bAuthoredPlotsBypassAdjacency = true;
}
